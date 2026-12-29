// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "window_visibility_toggle.hpp"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <algorithm>
#include <cmath>

namespace qw {
namespace {
constexpr int afSliderSteps=1000;
int afSliderPosition(int hz,int minimum,int maximum) {
    const double fraction=std::log(static_cast<double>(std::clamp(hz,minimum,maximum))/minimum)/std::log(static_cast<double>(maximum)/minimum);
    return std::clamp(static_cast<int>(std::lround(fraction*afSliderSteps)),0,afSliderSteps);
}
int afSliderFrequency(int position,int minimum,int maximum) {
    const double fraction=static_cast<double>(std::clamp(position,0,afSliderSteps))/afSliderSteps;
    return std::clamp(static_cast<int>(std::lround(minimum*std::exp(fraction*std::log(static_cast<double>(maximum)/minimum)))),minimum,maximum);
}
} // namespace

void MainWindow::setupAfFilter(QMenu* file) {
    auto* afFilterDialog=new QDialog(this);afFilterDialog->setObjectName(QStringLiteral("afFilterDialog"));
    afFilterDialog->setWindowTitle(tr("AF filter settings"));afFilterDialog->resize(500,200);
    auto* afFilterLayout=new QFormLayout(afFilterDialog);
    afFilterLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    afFilterMode_=new QLabel(afFilterDialog);afFilterMode_->setObjectName(QStringLiteral("afFilterMode"));afFilterLayout->addRow(afFilterMode_);
    afFilterEnabled_=new QCheckBox(tr("Enable AF filter"),afFilterDialog);afFilterEnabled_->setObjectName(QStringLiteral("afFilterEnabled"));
    afFilterType_=new QComboBox(afFilterDialog);afFilterType_->setObjectName(QStringLiteral("afFilterType"));
    afFilterType_->addItem(tr("Butterworth (2nd order)"),static_cast<int>(AfFilterType::Butterworth2));
    afFilterType_->addItem(tr("Inverse Chebyshev (8th order)"),static_cast<int>(AfFilterType::InverseChebyshev8));
    afFilterType_->setToolTip(tr("Each cutoff is the -3 dB point of its individual filter. The inverse Chebyshev stopband attenuation is 60 dB."));
    afFilterLow_=new QSpinBox(afFilterDialog);afFilterLow_->setObjectName(QStringLiteral("afFilterLow"));afFilterLow_->setRange(20,19000);afFilterLow_->setSuffix(tr(" Hz"));
    afFilterHigh_=new QSpinBox(afFilterDialog);afFilterHigh_->setObjectName(QStringLiteral("afFilterHigh"));afFilterHigh_->setRange(21,20000);afFilterHigh_->setSuffix(tr(" Hz"));
    const auto addAfSlider=[this,afFilterDialog,afFilterLayout](const QString& label,const char* name,QSpinBox* value,int minimum,int maximum) {
        auto* row=new QWidget(afFilterDialog);auto* layout=new QHBoxLayout(row);layout->setContentsMargins(0,0,0,0);
        auto* slider=new QSlider(Qt::Horizontal,row);slider->setObjectName(QString::fromLatin1(name));slider->setAccessibleName(label);
        slider->setRange(0,afSliderSteps);slider->setSingleStep(1);slider->setPageStep(50);
        layout->addWidget(slider,1);layout->addWidget(value);afFilterLayout->addRow(label,row);
        connect(slider,&QSlider::valueChanged,this,[slider,value,minimum,maximum](int position) {
            value->setValue(afSliderFrequency(position,minimum,maximum));
            const QSignalBlocker block(slider);slider->setValue(afSliderPosition(value->value(),minimum,maximum));
        });
        connect(value,qOverload<int>(&QSpinBox::valueChanged),this,[slider,minimum,maximum](int hz) {
            const QSignalBlocker block(slider);slider->setValue(afSliderPosition(hz,minimum,maximum));
        });
        return slider;
    };
    afFilterLayout->addRow(afFilterEnabled_);
    afFilterLayout->addRow(tr("Filter type"),afFilterType_);
    afFilterLowSlider_=addAfSlider(tr("Low cut frequency"),"afFilterLowSlider",afFilterLow_,20,19000);
    afFilterHighSlider_=addAfSlider(tr("High cut frequency"),"afFilterHighSlider",afFilterHigh_,21,20000);
    auto* afFilterAction=new QAction(tr("AF filter settings"),this);afFilterAction->setObjectName(QStringLiteral("afFilterAction"));
    file->insertAction(openSigmf_,afFilterAction);
    new WindowVisibilityToggle(afFilterAction,afFilterDialog,QKeySequence(QStringLiteral("Ctrl+L")));
    connect(afFilterEnabled_,&QCheckBox::toggled,this,[this]{saveAfFilterSettings();});
    connect(afFilterType_,&QComboBox::currentIndexChanged,this,[this]{saveAfFilterSettings();});
    connect(afFilterLow_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int value){afFilterHigh_->setMinimum(value+1);saveAfFilterSettings();});
    connect(afFilterHigh_,qOverload<int>(&QSpinBox::valueChanged),this,[this]{saveAfFilterSettings();});
    loadAfFilterSettings();
}

void MainWindow::loadAfFilterSettings() {
    const auto key=QStringLiteral("afFilter/%1/").arg(static_cast<int>(configuredMode_));QSettings settings;
    QString modeName;
    switch(configuredMode_) {
    case DemodMode::AM:modeName=QStringLiteral("AM");break;
    case DemodMode::ECSS:modeName=QStringLiteral("ECSS");break;
    case DemodMode::USB:modeName=QStringLiteral("USB");break;
    case DemodMode::LSB:modeName=QStringLiteral("LSB");break;
    case DemodMode::CW:modeName=QStringLiteral("CW");break;
    case DemodMode::NBFM:modeName=QStringLiteral("NFM");break;
    case DemodMode::BroadcastFmMono:modeName=QStringLiteral("WFM · ")+tr("Mono");break;
    case DemodMode::BroadcastFmStereo:modeName=QStringLiteral("WFM · ")+tr("Stereo");break;
    }
    afFilterMode_->setText(tr("Mode: %1").arg(modeName));
    const int defaultLow=configuredMode_==DemodMode::NBFM?300:50;
    const int defaultHigh=isFm(configuredMode_)?15000:configuredMode_==DemodMode::AM || configuredMode_==DemodMode::ECSS?4500:3000;
    const QSignalBlocker a(afFilterEnabled_),b(afFilterLow_),c(afFilterHigh_),d(afFilterType_);
    const int low=std::clamp(settings.value(key+QStringLiteral("low"),defaultLow).toInt(),20,19000);
    const int high=std::clamp(settings.value(key+QStringLiteral("high"),defaultHigh).toInt(),low+1,20000);
    afFilterLow_->setValue(low);afFilterHigh_->setMinimum(low+1);afFilterHigh_->setValue(high);
    {const QSignalBlocker lowBlock(afFilterLowSlider_),highBlock(afFilterHighSlider_);
     afFilterLowSlider_->setValue(afSliderPosition(low,20,19000));afFilterHighSlider_->setValue(afSliderPosition(high,21,20000));}
    afFilterEnabled_->setChecked(settings.value(key+QStringLiteral("enabled"),false).toBool());
    const int type=afFilterType_->findData(settings.value(key+QStringLiteral("type"),static_cast<int>(AfFilterType::Butterworth2)).toInt());
    afFilterType_->setCurrentIndex(type>=0?type:0);
    if(worker_)worker_->setAfFilter({afFilterEnabled_->isChecked(),low,high,static_cast<AfFilterType>(afFilterType_->currentData().toInt())});
}
void MainWindow::saveAfFilterSettings() {
    const auto key=QStringLiteral("afFilter/%1/").arg(static_cast<int>(configuredMode_));QSettings settings;
    settings.setValue(key+QStringLiteral("enabled"),afFilterEnabled_->isChecked());
    settings.setValue(key+QStringLiteral("low"),afFilterLow_->value());settings.setValue(key+QStringLiteral("high"),afFilterHigh_->value());
    settings.setValue(key+QStringLiteral("type"),afFilterType_->currentData());
    if(worker_)worker_->setAfFilter({afFilterEnabled_->isChecked(),afFilterLow_->value(),afFilterHigh_->value(),static_cast<AfFilterType>(afFilterType_->currentData().toInt())});
}
} // namespace qw
