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
// Keep the tuning row compact on wide screens without imposing its wide
// minimum size on narrow windows (or when the device dock is open).
class TuningHeader final : public QWidget {
public:
    TuningHeader(QWidget* controls, QWidget* status, QWidget* meter, QWidget* parent)
        : QWidget(parent), controls_(controls), status_(status), meter_(meter), grid_(new QGridLayout(this)) {
        grid_->setContentsMargins(0,0,0,0);
        grid_->setSizeConstraint(QLayout::SetNoConstraint);
        arrange(false);
    }
    QSize minimumSizeHint() const override {
        const auto a=minimum(controls_), b=minimum(status_), c=minimum(meter_);
        return {std::max(a.width(),b.width()+grid_->horizontalSpacing()+c.width()),
            wide_?std::max({a.height(),b.height(),c.height()}):a.height()+grid_->verticalSpacing()+std::max(b.height(),c.height())};
    }
    QSize sizeHint() const override {
        auto hint=minimumSizeHint();
        hint.setWidth(std::max(hint.width(),controls_->sizeHint().width()+2*grid_->horizontalSpacing()+status_->sizeHint().width()+meter_->minimumWidth()));
        return hint;
    }
protected:
    bool event(QEvent* event) override {
        const bool result=QWidget::event(event);
        if(event->type()==QEvent::Resize || event->type()==QEvent::LayoutRequest) {
            const bool wide=width()>=minimum(controls_).width()+2*grid_->horizontalSpacing()+minimum(status_).width()+minimum(meter_).width();
            if(wide!=wide_) arrange(wide);
        }
        return result;
    }
private:
    static QSize minimum(QWidget* w) { return w->minimumSizeHint().expandedTo(w->minimumSize()); }
    void arrange(bool wide) {
        grid_->removeWidget(controls_); grid_->removeWidget(status_); grid_->removeWidget(meter_);
        wide_=wide;
        grid_->addWidget(controls_,0,0,1,wide?1:3,wide?Qt::AlignRight:Qt::AlignLeft);
        grid_->addWidget(status_,wide?0:1,wide?1:0,Qt::AlignLeft);
        grid_->addWidget(meter_,wide?0:1,wide?2:1,1,wide?1:2);
        grid_->setColumnStretch(0,0);
        grid_->setColumnStretch(1,0);
        grid_->setColumnStretch(2,1);
        updateGeometry();
    }
    QWidget *controls_, *status_, *meter_;
    QGridLayout* grid_;
    bool wide_=false;
};
} // namespace

void MainWindow::setupTuning(QWidget* central,QVBoxLayout* outer) {
    auto* tuningGroup = new QGroupBox(tr("Tuning"), central);
    auto* tuningLayout = new QVBoxLayout(tuningGroup);
    auto* tuningControls = new QWidget(tuningGroup);
    tuningControls->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
    auto* tuningRow = new QHBoxLayout(tuningControls);
    tuningRow->setContentsMargins(0,0,0,0);
    tuningRow->addWidget(new QLabel(tr("Receive frequency (Hz)"), tuningGroup));
    receiveFrequency_ = new FrequencyEdit(tuningGroup);
    receiveFrequency_->setToolTip(tr("Enter frequency in Hz, or scroll over a digit to tune by that digit."));
    receiveFrequency_->setObjectName(QStringLiteral("receiveFrequency"));
    receiveFrequency_->setAlignment(Qt::AlignRight);
    auto frequencyFont = receiveFrequency_->font();
    frequencyFont.setPointSize(26);
    frequencyFont.setBold(true);
    receiveFrequency_->setFont(frequencyFont);
    const auto sizeFrequencyField=[field=receiveFrequency_] {
        const auto largest=std::max<qint64>(9999999999LL,field->frequency().value_or(0));
        field->setFixedWidth(field->fontMetrics().horizontalAdvance(FrequencyEdit::grouped(largest))+20);
    };
    sizeFrequencyField();
    connect(receiveFrequency_,&QLineEdit::textChanged,receiveFrequency_,sizeFrequencyField);
    tuningRow->addWidget(receiveFrequency_);
    bandStepDown_=new QPushButton(QStringLiteral("−"),tuningGroup);bandStepDown_->setObjectName(QStringLiteral("bandStepDown"));bandStepDown_->setToolTip(tr("Step down in active band"));
    bandStepUp_=new QPushButton(QStringLiteral("+"),tuningGroup);bandStepUp_->setObjectName(QStringLiteral("bandStepUp"));bandStepUp_->setToolTip(tr("Step up in active band"));
    bandStepDown_->setFixedWidth(32);bandStepUp_->setFixedWidth(32);
    auto* stepButtons=new QVBoxLayout;
    stepButtons->setContentsMargins(0,0,0,0);stepButtons->setSpacing(0);
    stepButtons->addWidget(bandStepUp_);stepButtons->addWidget(bandStepDown_);
    tuningRow->addLayout(stepButtons);
    connect(bandStepDown_,&QPushButton::clicked,this,[this]{if(receiveFrequency_->stepRequested)receiveFrequency_->stepRequested(-1);});
    connect(bandStepUp_,&QPushButton::clicked,this,[this]{if(receiveFrequency_->stepRequested)receiveFrequency_->stepRequested(1);});
    tune_ = new QPushButton(tr("Tune"), tuningGroup); tune_->setObjectName(QStringLiteral("tuneButton"));
    centerOnReceive_ = new WrappingButton(tr("Apply IQ frequency offset"), tuningGroup); centerOnReceive_->setObjectName(QStringLiteral("centerOnReceiveButton"));
    auto* tuneButtons=new QVBoxLayout;
    tuneButtons->setContentsMargins(0,0,0,0);
    tuneButtons->addWidget(tune_);tuneButtons->addWidget(centerOnReceive_);
    tuningRow->addLayout(tuneButtons);
    tuningRow->setObjectName(QStringLiteral("tuningRow"));centerRowContents(tuningRow);
    auto* statusPanel = new QWidget(tuningGroup);
    statusPanel->setObjectName(QStringLiteral("tuningFrequencyStatus"));
    statusPanel->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
    auto* statusLayout = new QVBoxLayout(statusPanel);
    statusLayout->setContentsMargins(0,0,0,0);
    auto* freqStatus = new QGridLayout;
    freqStatus->setContentsMargins(0,0,0,0);
    freqStatus->setVerticalSpacing(4);
    freqStatus->addWidget(new QLabel(tr("IQ center"), statusPanel),0,0);
    centerFrequency_ = new QLabel(tuningGroup); centerFrequency_->setObjectName(QStringLiteral("centerFrequency"));
    freqStatus->addWidget(centerFrequency_,0,1);
    auto* offsetCaption=new QLabel(tr("IQ frequency offset"),statusPanel);
    offsetCaption->setObjectName(QStringLiteral("frequencyOffsetLabel"));
    offsetCaption->setToolTip(tr("Receive frequency minus IQ center. Positive values place IQ center below receive frequency."));
    freqStatus->addWidget(offsetCaption,1,0);
    offset_ = new QLabel(tuningGroup); offset_->setObjectName(QStringLiteral("dspOffset"));
    offset_->setToolTip(offsetCaption->toolTip());
    freqStatus->addWidget(offset_,1,1);
    statusLayout->addStretch();statusLayout->addLayout(freqStatus);statusLayout->addStretch();
    sMeter_=new SMeterWidget(tuningGroup);
    sMeter_->setObjectName(QStringLiteral("sMeter"));
    // Keep the meter's title and value at the original size when UI text changes.
    auto meterFont=font();
    if(meterFont.pointSizeF()>0) meterFont.setPointSizeF(meterFont.pointSizeF());
    else if(meterFont.pixelSize()>0) meterFont.setPixelSize(meterFont.pixelSize());
    sMeter_->setFont(meterFont);
    auto* tuningHeader = new TuningHeader(tuningControls,statusPanel,sMeter_,tuningGroup);
    tuningHeader->setObjectName(QStringLiteral("tuningHeader"));
    tuningLayout->addWidget(tuningHeader);
    auto* offsetRow=new QHBoxLayout;
    offsetRow->addWidget(new QLabel(tr("IQ frequency offset"),tuningGroup));
    iqOffsetMode_=new QComboBox(tuningGroup);iqOffsetMode_->setObjectName(QStringLiteral("iqOffsetMode"));
    iqOffsetMode_->addItem(tr("Off"),static_cast<int>(OffsetMode::Off));iqOffsetMode_->addItem(tr("Auto"),static_cast<int>(OffsetMode::Auto));iqOffsetMode_->addItem(tr("Fixed"),static_cast<int>(OffsetMode::Fixed));
    const int defaultOffsetMode=static_cast<int>(OffsetMode::Auto);
    const int savedOffsetMode=iqOffsetMode_->findData(QSettings().value(QStringLiteral("tuning/offsetMode"),defaultOffsetMode).toInt());
    iqOffsetMode_->setCurrentIndex(savedOffsetMode>=0?savedOffsetMode:iqOffsetMode_->findData(defaultOffsetMode));
    iqOffsetFixed_=new QSpinBox(tuningGroup);iqOffsetFixed_->setObjectName(QStringLiteral("iqOffsetFixed"));iqOffsetFixed_->setRange(-10000000,10000000);iqOffsetFixed_->setSingleStep(1000);iqOffsetFixed_->setSuffix(tr(" Hz"));iqOffsetFixed_->setValue(QSettings().value(QStringLiteral("tuning/fixedOffsetHz"),100000).toInt());
    iqOffsetFixed_->setToolTip(tr("Receive frequency minus IQ center. Positive values place IQ center below receive frequency. A small fixed offset may leave the DC artifact inside the passband."));
    iqOffsetFixed_->setEnabled(iqOffsetMode_->currentData().toInt()==static_cast<int>(OffsetMode::Fixed));
    offsetRow->addWidget(iqOffsetMode_);offsetRow->addWidget(iqOffsetFixed_);offsetRow->addStretch();
    iqLevel_=new QLabel(tuningGroup);iqLevel_->setObjectName(QStringLiteral("iqInputLevel"));
    iqLevel_->setToolTip(tr("IQ input over the sampled bandwidth. RMS uses complex magnitude; peak is the largest absolute I or Q component, held for one second. 0 dBFS corresponds to a normalized amplitude of 1. Device scaling may vary; this is not a calibrated ADC measurement."));
    offsetRow->addWidget(iqLevel_);tuningLayout->addLayout(offsetRow);
    offsetRow->setObjectName(QStringLiteral("offsetRow"));centerRowContents(offsetRow);
    connect(iqOffsetMode_,&QComboBox::currentIndexChanged,this,[this]{QSettings().setValue(QStringLiteral("tuning/offsetMode"),iqOffsetMode_->currentData());iqOffsetFixed_->setEnabled(iqOffsetMode_->currentData().toInt()==static_cast<int>(OffsetMode::Fixed) && !busy_);refreshControls();});
    connect(iqOffsetFixed_,&QSpinBox::valueChanged,this,[this](int value){QSettings().setValue(QStringLiteral("tuning/fixedOffsetHz"),value);});
    tuningDetails_ = new QLabel(tuningGroup); tuningDetails_->setObjectName(QStringLiteral("tuningDetails")); tuningDetails_->setWordWrap(true);

    outer->addWidget(tuningGroup);
}

void MainWindow::connectTuning() {
    connect(spectrumWidget_,&SpectrumWidget::frequencySelected,this,[this](double hz) {
        if(!receiveFrequency_->isEnabled()) return;
        const auto clicked=static_cast<qint64>(std::llround(hz));
        const auto chosen=std::find_if(bands_.begin(),bands_.end(),[&](const BandPlan& b){return b.id==explicitBandId_ && b.contains(clicked);});
        const auto* band=chosen!=bands_.end()?&*chosen:bandAt(bands_,clicked);
        if(band) if(const auto snapped=snapBandFrequency(*band,clicked)) hz=static_cast<double>(*snapped);
        receiveFrequency_->setFrequency(hz);
        submitTuning(); // Identical validation, hardware and DSP policy as typed tuning.
    });
    receiveFrequency_->stepRequested=[this](int direction) {
        const auto hz=receiveFrequency_->frequency();if(!hz || !receiveFrequency_->isEnabled())return;
        const auto chosen=std::find_if(bands_.begin(),bands_.end(),[&](const BandPlan& b){return b.id==activeBandId_ && b.contains(*hz);});
        const auto* band=chosen!=bands_.end()?&*chosen:bandAt(bands_,*hz);
        if(!band)return;
        if(const auto next=stepBandFrequency(*band,*hz,direction)) {receiveFrequency_->setFrequency(static_cast<double>(*next));submitTuning();}
    };
    connect(tune_, &QPushButton::clicked, this, &MainWindow::submitTuning);
    connect(receiveFrequency_, &QLineEdit::returnPressed, this, &MainWindow::submitTuning);
    connect(receiveFrequency_, &QLineEdit::textChanged, this, [this] { refreshControls(); });
    connect(centerOnReceive_, &QPushButton::clicked, this, [this] { send({Operation::CenterOnReceive, 0, {}, {}}); });
}

void MainWindow::submitTuning() {
    if (!tune_->isEnabled()) return;
    const auto hz=receiveFrequency_->frequency();
    if(!hz) return;
    send({Operation::Tune, 0, {}, {}, static_cast<double>(*hz)});
}
void MainWindow::renderTuning(const std::optional<TuningState>& state) {
    if(!state || !tuningState_ || state->centerHz!=tuningState_->centerHz) {
        spectrumWidget_->setFrame({});
        sMeter_->setReference({});
        ++meterReferenceRevision_;
    }
    tuningState_ = state;
    receiveFrequency_->setFrequency(state?state->receiveHz:std::nullopt);
    spectrumWidget_->setReceiveFrequency(state?state->receiveHz:std::nullopt);
    syncActiveBand();
    centerFrequency_->setText(state && state->centerHz ? fixedDecimal(*state->centerHz / 1e6) + QStringLiteral(" MHz") : QStringLiteral("—"));
    if (state && state->offsetHz) {
        const auto value = *state->offsetHz / 1000.0;
        offset_->setText((value > 0 ? QStringLiteral("+") : QString{}) + fixedDecimal(value) + QStringLiteral(" kHz"));
    } else offset_->setText(QStringLiteral("—"));
    if (!state) { tuningDetails_->setText(tr("Attach a receiver to tune.")); return; }
    QString details = state->centerTunable ? tr("Tunable IQ center") : tr("Fixed or unreported tuning range");
    if (state->centerHz && state->usableHalfWidthHz) {
        details += tr(" · Estimated usable IQ band: %1 – %2 MHz").arg(fixedDecimal((*state->centerHz - *state->usableHalfWidthHz) / 1e6), fixedDecimal((*state->centerHz + *state->usableHalfWidthHz) / 1e6));
    } else details += tr(" · IQ band unknown");
    switch (state->action) {
    case TuningAction::InBand: details += tr(" · In-band tuning (no device retune)"); break;
    case TuningAction::Retuned: details += tr(" · Device retuned"); break;
    case TuningAction::Synchronized: break;
    }
    tuningDetails_->setText(details);
}
} // namespace qw
