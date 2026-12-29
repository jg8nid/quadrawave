// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "main_window_helpers.hpp"
#include "main_window_ui_helpers.hpp"
#include "frequency_edit.hpp"
#include "s_meter_widget.hpp"
#include "spectrum_widget.hpp"
#include "waterfall_widget.hpp"
#include "wrapping_button.hpp"
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace qw {
namespace {
// The popup's list retains its own arrow-key navigation; only a closed
// spectrum combo redirects arrows to the frequency step controls.
class SpectrumComboBox final : public QComboBox {
public:
    explicit SpectrumComboBox(QWidget* parent):QComboBox(parent) {}
    std::function<void(int)> stepRequested;
protected:
    void keyPressEvent(QKeyEvent* event) override {
        if(stepRequested && event->modifiers()==Qt::NoModifier && (event->key()==Qt::Key_Up || event->key()==Qt::Key_Down)) {
            stepRequested(event->key()==Qt::Key_Up?1:-1);event->accept();return;
        }
        QComboBox::keyPressEvent(event);
    }
};
} // namespace

MainWindow::RfDisplay MainWindow::setupRfDisplay(QSplitter* split,int initialHeight) {
    auto* spectrumPanel = new QWidget(split);
    auto* spectrumLayout = new QVBoxLayout(spectrumPanel);
    spectrumLayout->setContentsMargins(0,0,0,0);
    auto* fftControls=new QHBoxLayout;
    auto* fftSize=new SpectrumComboBox(spectrumPanel);
    fftSize->setObjectName(QStringLiteral("fftSize"));
    for(std::size_t n=spectrumSize;n<=maxSpectrumSize;n*=2)
        fftSize->addItem(QString::number(static_cast<qulonglong>(n)),static_cast<int>(n));
    auto* fftWindow=new SpectrumComboBox(spectrumPanel);
    fftWindow->setObjectName(QStringLiteral("fftWindow"));
    fftWindow->addItem(tr("Rectangular"),static_cast<int>(SpectrumWindow::Rectangular));
    fftWindow->addItem(tr("Hann"),static_cast<int>(SpectrumWindow::Hann));
    fftWindow->addItem(tr("Hamming"),static_cast<int>(SpectrumWindow::Hamming));
    fftWindow->addItem(tr("Blackman"),static_cast<int>(SpectrumWindow::Blackman));
    fftWindow->addItem(tr("Blackman-Harris"),static_cast<int>(SpectrumWindow::BlackmanHarris));
    fftWindow->addItem(tr("Flat-top"),static_cast<int>(SpectrumWindow::FlatTop));
    auto* fftZoom=new SpectrumComboBox(spectrumPanel);
    fftZoom->setObjectName(QStringLiteral("fftZoom"));
    for(int factor=1;factor<=256;factor*=2)
        fftZoom->addItem(QStringLiteral("×%1").arg(factor),factor);
    fftZoom->addItem(tr("Entire band"),0);
    for(auto* combo:{fftSize,fftWindow,fftZoom}) combo->stepRequested=[this](int direction){if(receiveFrequency_->stepRequested)receiveFrequency_->stepRequested(direction);};
    QSettings fftSettings;
    const auto savedIndex=[&fftSettings](QComboBox* combo,const QString& key,int fallback) {
        int index=combo->findData(fftSettings.value(key,fallback).toInt());
        if(index<0) index=combo->findData(fallback);
        combo->setCurrentIndex(index);
    };
    savedIndex(fftSize,QStringLiteral("fft/size"),static_cast<int>(spectrumSize));
    savedIndex(fftWindow,QStringLiteral("fft/window"),static_cast<int>(SpectrumWindow::Hann));
    savedIndex(fftZoom,QStringLiteral("fft/zoom"),1);
    fftControls->addWidget(new QLabel(tr("FFT points"),spectrumPanel)); fftControls->addWidget(fftSize);
    fftControls->addWidget(new QLabel(tr("Window"),spectrumPanel)); fftControls->addWidget(fftWindow);
    fftControls->addWidget(new QLabel(tr("Zoom"),spectrumPanel)); fftControls->addWidget(fftZoom);
    auto* centerSpectrum=new WrappingButton(tr("Center on receive frequency"),spectrumPanel);
    centerSpectrum->setObjectName(QStringLiteral("centerSpectrumButton"));
    centerSpectrum->setMaximumWidth(140);
    centerSpectrum->setToolTip(tr("Center the spectrum and waterfall on the receive frequency"));
    fftControls->addWidget(centerSpectrum);
    bandCombo_=new QComboBox(spectrumPanel);bandCombo_->setObjectName(QStringLiteral("bandSelect"));
    bandCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);bandCombo_->setMinimumContentsLength(6);
    bandCombo_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    editBands_=new QPushButton(tr("Edit bands…"),spectrumPanel);editBands_->setObjectName(QStringLiteral("editBands"));
    fftControls->addWidget(new QLabel(tr("Band"),spectrumPanel));fftControls->addWidget(bandCombo_,1);fftControls->addWidget(editBands_);
    fftControls->setObjectName(QStringLiteral("fftControls"));centerRowContents(fftControls);
    spectrumLayout->addLayout(fftControls);
    auto* displaySplit=new QSplitter(Qt::Vertical,spectrumPanel);
    displaySplit->setObjectName(QStringLiteral("spectrumWaterfallSplit"));
    spectrumWidget_ = new SpectrumWidget(displaySplit);
    spectrumWidget_->setObjectName(QStringLiteral("spectrumWidget"));
    connect(centerSpectrum,&QPushButton::clicked,this,[this] {
        const auto result=spectrumWidget_->centerViewOnReceive();
        if(result==SpectrumWidget::CenterResult::Centered) return;
        QString message;
        if(result==SpectrumWidget::CenterResult::NoSignal)
            message=tr("The receive frequency or IQ spectrum is not available yet.");
        else if(result==SpectrumWidget::CenterResult::EntireBandView)
            message=tr("The entire-band view cannot be shifted. Select a zoom factor first.");
        else
            message=tr("The receive frequency cannot be centered at this zoom within the sampled IQ bandwidth. Increase the zoom or change the IQ frequency offset.");
        QMessageBox::information(this,tr("Center spectrum"),message);
    });
    bands_=loadBandPlans();rebuildBandCombo();
    connect(editBands_,&QPushButton::clicked,this,[this]{
        if(busy_) return;
        if(auto result=editBandPlans(this,bands_)) {
            if(!saveBandPlans(*result)) {QMessageBox::warning(this,tr("Band plans"),tr("Could not save band plans."));return;}
            bands_=std::move(*result);rebuildBandCombo();syncActiveBand();refreshControls();
        }
    });
    connect(bandCombo_,&QComboBox::activated,this,[this](int index){qsyBand(bandCombo_->itemData(index).toString());});
    displaySplit->addWidget(spectrumWidget_);
    auto* waterfallPanel=new QWidget(displaySplit);
    auto* waterfallLayout=new QVBoxLayout(waterfallPanel);
    waterfallLayout->setContentsMargins(0,0,0,0);
    auto* waterfallControls=new QHBoxLayout;
    auto* palette=new QComboBox(waterfallPanel);
    palette->setObjectName(QStringLiteral("waterfallPalette"));
    palette->addItem(tr("Classic"),static_cast<int>(WaterfallPalette::Classic));
    palette->addItem(tr("Thermal"),static_cast<int>(WaterfallPalette::Thermal));
    palette->addItem(tr("Grayscale"),static_cast<int>(WaterfallPalette::Grayscale));
    savedIndex(palette,QStringLiteral("waterfall/palette"),0);
    auto* waterfallLow=new QSpinBox(waterfallPanel); waterfallLow->setObjectName(QStringLiteral("waterfallLow"));
    auto* waterfallHigh=new QSpinBox(waterfallPanel); waterfallHigh->setObjectName(QStringLiteral("waterfallHigh"));
    waterfallLow->setRange(-150,9); waterfallHigh->setRange(-149,10);
    waterfallLow->setValue(std::clamp(fftSettings.value(QStringLiteral("waterfall/low"),-100).toInt(),-150,9));
    waterfallHigh->setValue(std::clamp(fftSettings.value(QStringLiteral("waterfall/high"),-35).toInt(),waterfallLow->value()+1,10));
    waterfallLow->setMaximum(waterfallHigh->value()-1); waterfallHigh->setMinimum(waterfallLow->value()+1);
    waterfallLow->setToolTip(tr("Waterfall minimum level (dBFS/bin)")); waterfallHigh->setToolTip(tr("Waterfall maximum level (dBFS/bin)"));
    auto* speed=new QComboBox(waterfallPanel); speed->setObjectName(QStringLiteral("waterfallSpeed"));
    for(int n:{5,10,15}) speed->addItem(QString::number(n),n);
    savedIndex(speed,QStringLiteral("waterfall/speed"),15);
    waterfallControls->addWidget(palette);
    waterfallControls->addWidget(new QLabel(tr("Min dB"),waterfallPanel)); waterfallControls->addWidget(waterfallLow);
    waterfallControls->addWidget(new QLabel(tr("Max dB"),waterfallPanel)); waterfallControls->addWidget(waterfallHigh);
    waterfallControls->addWidget(new QLabel(tr("Rows/s"),waterfallPanel)); waterfallControls->addWidget(speed);
    waterfallControls->addStretch();
    waterfallControls->setObjectName(QStringLiteral("waterfallControls"));centerRowContents(waterfallControls);
    waterfallLayout->addLayout(waterfallControls);
    auto* waterfall=new WaterfallWidget(spectrumWidget_,waterfallPanel);
    waterfall->setObjectName(QStringLiteral("waterfallWidget"));
    waterfallLayout->addWidget(waterfall,1);
    const auto waterfallSettings=[waterfall,palette,waterfallLow,waterfallHigh,speed] {
        waterfallLow->setMaximum(waterfallHigh->value()-1); waterfallHigh->setMinimum(waterfallLow->value()+1);
        waterfall->setLevels(waterfallLow->value(),waterfallHigh->value());
        waterfall->setPalette(static_cast<WaterfallPalette>(palette->currentData().toInt()));
        waterfall->setRowsPerSecond(speed->currentData().toInt());
        QSettings s; s.setValue(QStringLiteral("waterfall/low"),waterfallLow->value()); s.setValue(QStringLiteral("waterfall/high"),waterfallHigh->value());
        s.setValue(QStringLiteral("waterfall/palette"),palette->currentData()); s.setValue(QStringLiteral("waterfall/speed"),speed->currentData());
    };
    connect(waterfallLow,&QSpinBox::valueChanged,this,waterfallSettings); connect(waterfallHigh,&QSpinBox::valueChanged,this,waterfallSettings);
    connect(palette,&QComboBox::currentIndexChanged,this,waterfallSettings); connect(speed,&QComboBox::currentIndexChanged,this,waterfallSettings);
    waterfallSettings();
    displaySplit->addWidget(waterfallPanel);
    displaySplit->setChildrenCollapsible(false);
    // Give the space freed by the merged control row to the spectrum.
    displaySplit->setStretchFactor(0,1); displaySplit->setStretchFactor(1,0);
    const auto savedSplit=fftSettings.value(QStringLiteral("waterfall/splitter")).toByteArray();
    if(savedSplit.isEmpty() || !displaySplit->restoreState(savedSplit)) displaySplit->setSizes({220,std::max(200,initialHeight-392)});
    connect(displaySplit,&QSplitter::splitterMoved,this,[displaySplit] {QSettings().setValue(QStringLiteral("waterfall/splitter"),displaySplit->saveState());});
    spectrumLayout->addWidget(displaySplit,1);
    spectrumWidget_->setZoomFactor(fftZoom->currentData().toInt());
    connect(fftZoom,&QComboBox::currentIndexChanged,this,[this,fftZoom] {
        if(fftZoom->currentData().toInt()==0) {
            applyBandView();
            if(!spectrumWidget_->bandViewActive()) {const QSignalBlocker blocker(fftZoom);fftZoom->setCurrentIndex(fftZoom->findData(1));}
        } else spectrumWidget_->setZoomFactor(fftZoom->currentData().toInt());
    });
    connect(spectrumWidget_,&SpectrumWidget::zoomChanged,this,[fftZoom](int factor) {
        const QSignalBlocker blocker(fftZoom);
        fftZoom->setCurrentIndex(fftZoom->findData(factor));
        if(factor>0) QSettings().setValue(QStringLiteral("fft/zoom"),factor);
    });
    split->addWidget(spectrumPanel);
    return {spectrumPanel,spectrumLayout,waterfallPanel,waterfall,fftSize,fftWindow};
}
} // namespace qw
