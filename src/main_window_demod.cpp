// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "main_window_helpers.hpp"
#include "main_window_ui_helpers.hpp"
#include "demod_bandwidth.hpp"
#include "spectrum_widget.hpp"
#include "wrapping_button.hpp"
#include <QButtonGroup>
#include <QComboBox>
#include <QCoreApplication>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <initializer_list>
#include <tuple>
#include <utility>
#include <vector>

namespace qw {
void MainWindow::setupDemodControls(QWidget* controls,QVBoxLayout* controlLayout,QMenu* file) {
    auto* amGroup = new MeasuredDemodGroup(tr("Demodulation"), controls);
    amGroup->setObjectName(QStringLiteral("demodGroup"));
    amGroup->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Maximum);
    auto* amLayout = new QFormLayout(amGroup);
    amLayout->setObjectName(QStringLiteral("demodForm"));
    amLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    amLayout->setVerticalSpacing(3);
    // Each control gets its own form so its label width does not affect other rows.
    const auto addDemodField=[amGroup,amLayout](QWidget* label,QWidget* field) {
        auto* group=new CompactFormGroup(amGroup);
        auto policy=QSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
        policy.setHeightForWidth(true);group->setSizePolicy(policy);
        auto* form=new QFormLayout(group);
        form->setContentsMargins(0,0,0,0);form->setVerticalSpacing(3);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(amLayout->fieldGrowthPolicy());
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        form->addRow(label,field);centerFormFields(form);
        group->heightChanged=[amGroup]{amGroup->scheduleMeasurement();};
        amLayout->addRow(group);
    };
    const auto addDemodRow=[amGroup,addDemodField](const QString& text,QWidget* field) {
        addDemodField(new QLabel(text,amGroup),field);
    };
    modeButtons_=new QButtonGroup(amGroup);
    auto* modeRows=new QGridLayout;
    int modeIndex=0;
    int modeButtonWidth=0;
    for(const auto& [mode,label,name]:std::initializer_list<std::tuple<DemodMode,QString,const char*>>{
        {DemodMode::AM,tr("AM"),"modeAm"},{DemodMode::ECSS,tr("ECSS"),"modeEcss"},
        {DemodMode::CW,QStringLiteral("CW"),"modeCw"},{DemodMode::USB,tr("SSB"),"modeSsb"},{DemodMode::NBFM,tr("NFM"),"modeNfm"},
        {DemodMode::BroadcastFmMono,tr("WFM"),"modeWfm"}}) {
        auto* button=new QPushButton(label,amGroup);
        button->setCheckable(true);
        button->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        modeButtonWidth=std::max(modeButtonWidth,button->sizeHint().width());
        button->setObjectName(QString::fromLatin1(name));
        modeButtons_->addButton(button,static_cast<int>(mode));
        modeRows->addWidget(button,modeIndex/3,modeIndex%3);
        ++modeIndex;
    }
    for(int column=0;column<3;++column) {
        modeRows->setColumnMinimumWidth(column,modeButtonWidth);
        modeRows->setColumnStretch(column,1);
    }
    modeButtons_->button(static_cast<int>(DemodMode::AM))->setChecked(true);
    amLayout->addRow(modeRows);
    wfmVariant_=new QComboBox(amGroup);
    wfmVariant_->setObjectName(QStringLiteral("wfmVariant"));
    wfmVariant_->addItem(tr("Mono"),static_cast<int>(DemodMode::BroadcastFmMono));
    wfmVariant_->addItem(tr("Stereo"),static_cast<int>(DemodMode::BroadcastFmStereo));
    addDemodRow(tr("FM audio"),wfmVariant_);
    ssbVariant_=new QComboBox(amGroup);
    ssbVariant_->setObjectName(QStringLiteral("ssbVariant"));
    ssbVariant_->addItem(tr("USB"),static_cast<int>(DemodMode::USB));
    ssbVariant_->addItem(tr("LSB"),static_cast<int>(DemodMode::LSB));
    ssbVariant_->hide();
    ssbSidebandRow_=new QWidget(amGroup);ssbSidebandRow_->setObjectName(QStringLiteral("ssbSidebandRow"));
    auto* ssbButtonsLayout=new QHBoxLayout(ssbSidebandRow_);ssbButtonsLayout->setContentsMargins(0,0,0,0);ssbButtonsLayout->setSpacing(4);
    auto* ssbButtons=new QButtonGroup(ssbSidebandRow_);
    for(const auto mode:{DemodMode::LSB,DemodMode::USB}) {
        const int i=ssbVariant_->findData(static_cast<int>(mode));
        auto* button=new SidebandButton(ssbVariant_->itemText(i),ssbSidebandRow_);button->setCheckable(true);
        button->setObjectName(mode==DemodMode::USB?QStringLiteral("ssbUsbButton"):QStringLiteral("ssbLsbButton"));
        ssbButtons->addButton(button,i);ssbButtonsLayout->addWidget(button,1);
    }
    ssbButtons->button(ssbVariant_->currentIndex())->setChecked(true);
    connect(ssbVariant_,&QComboBox::currentIndexChanged,this,[ssbButtons](int index){if(auto* button=ssbButtons->button(index))button->setChecked(true);});
    addDemodRow(tr("Sideband"),ssbSidebandRow_);
    ssbLowCut_=new QSpinBox(amGroup);ssbLowCut_->setObjectName(QStringLiteral("ssbLowCut"));
    ssbLowCut_->setRange(50,1000);ssbLowCut_->setSingleStep(50);ssbLowCut_->setSuffix(tr(" Hz"));ssbLowCut_->setValue(static_cast<int>(ssbLowCutHz));
    ssbLowCut_->setKeyboardTracking(false);
    addDemodRow(tr("Low cut frequency"),ssbLowCut_);
    ssbHighCut_=new QSpinBox(amGroup);ssbHighCut_->setObjectName(QStringLiteral("ssbHighCut"));
    {const auto [minimum,maximum]=demodBandwidthRange(DemodMode::USB);ssbHighCut_->setRange(ssbLowCut_->minimum()+minimum,ssbLowCut_->maximum()+maximum);}
    ssbHighCut_->setSingleStep(50);ssbHighCut_->setSuffix(tr(" Hz"));ssbHighCut_->setValue(static_cast<int>(ssbLowCutHz)+defaultSsbBandwidthHz);
    ssbHighCut_->setKeyboardTracking(false);
    addDemodRow(tr("High cut frequency"),ssbHighCut_);
    cwBandwidth_=new QSpinBox(amGroup);cwBandwidth_->setObjectName(QStringLiteral("cwBandwidth"));
    {const auto [minimum,maximum]=demodBandwidthRange(DemodMode::CW);cwBandwidth_->setRange(minimum,maximum);}
    cwBandwidth_->setSingleStep(50);cwBandwidth_->setSuffix(tr(" Hz"));cwBandwidth_->setValue(500);
    cwBandwidth_->setKeyboardTracking(false);
    addDemodRow(tr("CW bandwidth"),cwBandwidth_);
    cwPitch_=new QSpinBox(amGroup);cwPitch_->setObjectName(QStringLiteral("cwPitch"));cwPitch_->setRange(cwPitchMinimum,cwPitchMaximum);cwPitch_->setSingleStep(10);cwPitch_->setSuffix(tr(" Hz"));cwPitch_->setValue(std::clamp(QSettings().value(QStringLiteral("demod/cwPitch"),800).toInt(),cwPitchMinimum,cwPitchMaximum));
    addDemodRow(tr("CW sidetone"),cwPitch_);
    connect(cwPitch_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int value){QSettings().setValue(QStringLiteral("demod/cwPitch"),value);if(worker_)worker_->setCwPitch(value);});
    demodLayout_=amLayout;
    fmDeemphasis_=new QComboBox(amGroup);
    fmDeemphasis_->setObjectName(QStringLiteral("fmDeemphasis"));
    fmDeemphasis_->addItem(tr("50 µs"),50); fmDeemphasis_->addItem(tr("75 µs"),75);
    addDemodRow(tr("FM de-emphasis"),fmDeemphasis_);
    connect(fmDeemphasis_,&QComboBox::activated,this,[this] {
        if(demodRunning_ && isFm(configuredMode_)) {
            Command command{Operation::SetFmDeemphasis,0,{},{}};
            command.deemphasisUs=fmDeemphasis_->currentData().toDouble();
            send(std::move(command));
        }
    });
    ecssSideband_=new QComboBox(amGroup);
    ecssSideband_->setObjectName(QStringLiteral("ecssSideband"));
    ecssSideband_->addItem(QStringLiteral("DSB"),static_cast<int>(EcssSideband::Both));
    ecssSideband_->addItem(QStringLiteral("USB"),static_cast<int>(EcssSideband::Upper));
    ecssSideband_->addItem(QStringLiteral("LSB"),static_cast<int>(EcssSideband::Lower));
    ecssSideband_->hide();
    ecssSidebandGroup_=new QWidget(amGroup);ecssSidebandGroup_->setObjectName(QStringLiteral("ecssSidebandGroup"));
    ecssSidebandGroup_->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    auto* ecssSidebandLayout=new QFormLayout(ecssSidebandGroup_);
    ecssSidebandLayout->setContentsMargins(0,0,0,0);ecssSidebandLayout->setVerticalSpacing(3);
    ecssSidebandLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    ecssSidebandLayout->setLabelAlignment(Qt::AlignVCenter);
    ecssSidebandRow_=new QWidget(ecssSidebandGroup_);ecssSidebandRow_->setObjectName(QStringLiteral("ecssSidebandRow"));
    ecssSidebandRow_->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    auto* ecssButtonsLayout=new QHBoxLayout(ecssSidebandRow_);ecssButtonsLayout->setContentsMargins(0,0,0,0);ecssButtonsLayout->setSpacing(4);
    auto* ecssButtons=new QButtonGroup(ecssSidebandRow_);
    for(const auto sideband:{EcssSideband::Lower,EcssSideband::Upper,EcssSideband::Both}) {
        const int i=ecssSideband_->findData(static_cast<int>(sideband));
        auto* button=new SidebandButton(ecssSideband_->itemText(i),ecssSidebandRow_);button->setCheckable(true);
        button->setObjectName(QStringLiteral("ecss%1Button").arg(ecssSideband_->itemText(i)));
        ecssButtons->addButton(button,i);ecssButtonsLayout->addWidget(button,1);
    }
    ecssButtons->button(ecssSideband_->currentIndex())->setChecked(true);
    ecssSidebandLayout->addRow(tr("Sideband"),ecssSidebandRow_);centerFormFields(ecssSidebandLayout);
    amLayout->addRow(ecssSidebandGroup_);
    connect(ecssButtons,&QButtonGroup::idClicked,this,[this](int index) {
        ecssSideband_->setCurrentIndex(index);
        if(demodRunning_ && configuredMode_==DemodMode::ECSS) {
            Command command{Operation::SetEcssSideband,0,{},{}};
            command.ecssSideband=static_cast<EcssSideband>(ecssSideband_->currentData().toInt());
            send(std::move(command));
        }
    });
    connect(ecssSideband_,&QComboBox::currentIndexChanged,this,[this,ecssButtons](int index) {
        if(auto* button=ecssButtons->button(index))button->setChecked(true);
        if(amBandwidth_ && !demodRunning_) updateSpectrumPassband();
    });
    auto* bandwidthGroup=new CompactFormGroup(amGroup);bandwidthGroup->setObjectName(QStringLiteral("demodBandwidthGroup"));
    auto bandwidthPolicy=QSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
    bandwidthPolicy.setHeightForWidth(true);bandwidthGroup->setSizePolicy(bandwidthPolicy);
    auto* bandwidthLayout=new QFormLayout(bandwidthGroup);bandwidthLayout->setObjectName(QStringLiteral("demodBandwidthForm"));
    bandwidthLayout->setContentsMargins(0,0,0,0);bandwidthLayout->setVerticalSpacing(3);
    bandwidthLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    bandwidthLayout->setFieldGrowthPolicy(amLayout->fieldGrowthPolicy());
    amBandwidth_ = new QComboBox(bandwidthGroup);
    amBandwidth_->setObjectName(QStringLiteral("amBandwidth"));
    for(int bw : demodBandwidthPresets(DemodMode::AM))
        amBandwidth_->addItem(tr("%1 kHz").arg(bw/1000),bw);
    amBandwidth_->setCurrentIndex(amBandwidth_->findData(defaultAmBandwidthHz));
    bandwidthLabel_=new QLabel(tr("RF bandwidth"),bandwidthGroup);
    bandwidthLayout->addRow(bandwidthLabel_,amBandwidth_);centerFormFields(bandwidthLayout);
    amLayout->addRow(bandwidthGroup);
    const auto changeMode=[this](DemodMode mode) {
        if(mode==configuredMode_) return;
        setConfiguredMode(mode);
        if(demodRunning_) submitDemod();
    };
    connect(modeButtons_,&QButtonGroup::idClicked,this,[this,changeMode](int id) {
        auto mode=static_cast<DemodMode>(id);
        if(isFm(mode)) mode=static_cast<DemodMode>(wfmVariant_->currentData().toInt());
        if(isSsb(mode)) mode=static_cast<DemodMode>(ssbVariant_->currentData().toInt());
        changeMode(mode);
    });
    connect(wfmVariant_,&QComboBox::activated,this,[this,changeMode] {
        changeMode(static_cast<DemodMode>(wfmVariant_->currentData().toInt()));
    });
    connect(ssbButtons,&QButtonGroup::idClicked,this,[this,changeMode](int index) {
        ssbVariant_->setCurrentIndex(index);
        changeMode(static_cast<DemodMode>(ssbVariant_->currentData().toInt()));
    });
    auto* audioGroup=new QGroupBox(tr("AF output"),controls);
    audioGroup->setObjectName(QStringLiteral("audioGroup"));
    audioGroup->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Maximum);
    auto* audioLayout=new QFormLayout(audioGroup);
    audioLayout->setObjectName(QStringLiteral("audioForm"));
    audioLayout->setRowWrapPolicy(QFormLayout::WrapLongRows);
    audioSink_ = new QComboBox(audioGroup);
    audioSink_->setObjectName(QStringLiteral("audioSink"));
    audioSink_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    audioSink_->setMinimumContentsLength(18);
    audioSink_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    scanAudio_ = new WrappingButton(tr("Rescan audio outputs"),audioGroup);
    scanAudio_->setObjectName(QStringLiteral("rescanAudioOutputs"));
    audioLayout->addRow(audioSink_);
    audioLayout->addRow(scanAudio_);
    refreshAudioSinks();
    setupAfFilter(file);
    connect(scanAudio_,&QPushButton::clicked,this,&MainWindow::refreshAudioSinks);
    connect(audioSink_, &QComboBox::activated, this, [this] {
        QSettings settings; settings.setValue(QStringLiteral("audio/sink"),audioSink_->currentData());
        if(demodRunning_) send({Operation::SetAfSink,0,{},audioSink_->currentData().toString().toStdString()});
    });
    connect(amBandwidth_, &QComboBox::activated, this,[this] {
        if(demodRunning_) {
            Command command{Operation::SetDemodBandwidth,0,{},{}};
            command.bandwidthHz=amBandwidth_->currentData().toDouble();
            command.ssbLowCut=ssbLowCut_->value();
            send(std::move(command));
        }
    });
    demodBandwidthTimer_=new QTimer(this);demodBandwidthTimer_->setObjectName(QStringLiteral("demodBandwidthApplyTimer"));demodBandwidthTimer_->setSingleShot(true);demodBandwidthTimer_->setInterval(250);
    connect(demodBandwidthTimer_,&QTimer::timeout,this,&MainWindow::applyPendingDemodBandwidth);
    connect(cwBandwidth_,qOverload<int>(&QSpinBox::valueChanged),this,[this]{
        if(configuredMode_!=DemodMode::CW)return;
        const int width=cwBandwidth_->value();
        {const QSignalBlocker block(amBandwidth_);amBandwidth_->setCurrentIndex(bandwidthIndex(amBandwidth_,width,tr("%1 kHz").arg(fixedDecimal(width/1000.0))));}
        scheduleDemodBandwidth();
    });
    connect(ssbLowCut_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int low){
        if(!isSsb(configuredMode_))return;
        const auto [minimum,maximum]=demodBandwidthRange(DemodMode::USB);
        const int high=std::clamp(ssbHighCut_->value(),low+minimum,low+maximum);
        updateSsbCutWidth(high-low);
        scheduleDemodBandwidth();
    });
    connect(ssbHighCut_,qOverload<int>(&QSpinBox::valueChanged),this,[this](int high){
        if(isSsb(configuredMode_)) {updateSsbCutWidth(high-ssbLowCut_->value());scheduleDemodBandwidth();}
    });
    const auto applyTypedBandwidth=[this](QSpinBox* spin,bool cw) {
        auto* edit=spin->findChild<QLineEdit*>();
        auto* timer=new QTimer(spin);timer->setSingleShot(true);timer->setInterval(300);
        connect(edit,&QLineEdit::textEdited,this,[this,timer]{demodBandwidthTextEditing_=true;timer->start();});
        connect(timer,&QTimer::timeout,this,[this,spin,edit,cw] {
            if((cw?configuredMode_==DemodMode::CW:isSsb(configuredMode_)) && edit->hasAcceptableInput()) {
                demodBandwidthTextEditing_=false;spin->interpretText();
            }
        });
        connect(spin,&QSpinBox::editingFinished,this,[this,timer]{timer->stop();demodBandwidthTextEditing_=false;});
    };
    applyTypedBandwidth(ssbLowCut_,false);applyTypedBandwidth(ssbHighCut_,false);applyTypedBandwidth(cwBandwidth_,true);
    connect(spectrumWidget_,&SpectrumWidget::passbandEdited,this,[this](int bandwidth,int lowCut){
        if(busy_)return;
        demodBandwidthTimer_->stop();pendingDemodBandwidth_.reset();
        {const QSignalBlocker a(amBandwidth_),b(ssbLowCut_);const int i=bandwidthIndex(amBandwidth_,bandwidth,tr("%1 kHz").arg(fixedDecimal(bandwidth/1000.0)));amBandwidth_->setCurrentIndex(i);ssbLowCut_->setValue(lowCut);}
        if(configuredMode_==DemodMode::CW){const QSignalBlocker block(cwBandwidth_);cwBandwidth_->setValue(bandwidth);}
        syncSsbCutControls();
        if(demodRunning_) {Command command{Operation::SetDemodBandwidth,0,{},{}};command.bandwidthHz=bandwidth;command.ssbLowCut=lowCut;send(std::move(command));}
        else updateSpectrumPassband();
    });
    connect(amBandwidth_,&QComboBox::currentIndexChanged,this,[this] {
        syncSsbCutControls();
        if(!demodRunning_) updateSpectrumPassband();
    });
    dspAgc_=new QComboBox(amGroup);
    dspAgc_->setObjectName(QStringLiteral("dspAgc"));
    dspAgc_->addItem(tr("Off"),static_cast<int>(DspAgcMode::Off));
    dspAgc_->addItem(tr("Fast"),static_cast<int>(DspAgcMode::Fast));
    dspAgc_->addItem(tr("Middle"),static_cast<int>(DspAgcMode::Middle));
    dspAgc_->addItem(tr("Slow"),static_cast<int>(DspAgcMode::Slow));
    dspAgc_->setCurrentIndex(dspAgc_->findData(static_cast<int>(savedDspAgc(configuredMode_))));
    dspAgc_->setToolTip(tr("AM and ECSS use carrier-controlled audio gain; other modes use audio-level AGC. Independent of hardware AGC and AF volume."));
    addDemodRow(tr("AGC"),dspAgc_);
    connect(dspAgc_,&QComboBox::currentIndexChanged,this,[this] {
        const auto mode=static_cast<DspAgcMode>(dspAgc_->currentData().toInt());
        QSettings().setValue(dspAgcKey(configuredMode_),static_cast<int>(mode));
        if(worker_) worker_->setDspAgc(configuredMode_,mode);
    });
    volume_ = new QSlider(Qt::Horizontal,audioGroup);
    volume_->setObjectName(QStringLiteral("afVolume"));
    volume_->setRange(mutedVolume,0); volume_->setValue(-12);
    auto* volumeValue = new QLabel(afVolumeText(volume_->value()),audioGroup);
    volumeValue->setObjectName(QStringLiteral("afVolumeValue"));
    volumeValue->setMinimumWidth(76);
    volumeValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* volumeRow = new QHBoxLayout;
    volumeRow->addWidget(volume_,1);
    volumeRow->addWidget(volumeValue);
    volumeRow->setObjectName(QStringLiteral("volumeRow"));centerRowContents(volumeRow);
    audioLayout->addRow(tr("AF volume"),volumeRow);
    volume_->setToolTip(tr("AF gain relative to unity (0 dB); leftmost position mutes audio."));
    squelch_=new QSlider(Qt::Horizontal,amGroup);
    squelch_->setObjectName(QStringLiteral("squelch"));
    squelch_->setRange(0,100);
    auto* sqlValue=new QLabel(tr("Off"),amGroup);
    sqlValue->setObjectName(QStringLiteral("squelchValue"));
    auto* sqlRow=new QHBoxLayout;
    sqlRow->addWidget(squelch_,1); sqlRow->addWidget(sqlValue);
    sqlRow->setObjectName(QStringLiteral("squelchRowLayout"));centerRowContents(sqlRow);
    squelchRow_=new QWidget(amGroup);squelchRow_->setObjectName(QStringLiteral("squelchRow"));
    sqlRow->setContentsMargins(0,0,0,0);
    squelchRow_->setLayout(sqlRow);
    addDemodRow(tr("Squelch"),squelchRow_);
    connect(squelch_,&QSlider::valueChanged,this,[this,sqlValue](int value) {
        sqlValue->setText(value==0?tr("Off"):QStringLiteral("%1 dBFS").arg(value-100));
        if(worker_) worker_->setSquelch(value/100.0);
    });
    auto* amButtonRow=new QWidget(amGroup);
    auto* amButtons = new QHBoxLayout(amButtonRow);amButtons->setContentsMargins(0,0,0,0);amButtons->setSpacing(4);
    startDemod_ = new WrappingButton(tr("Start"),amGroup);
    startDemod_->setObjectName(QStringLiteral("startDemodButton"));
    startDemod_->setAccessibleName(tr("Start demodulation"));
    stopDemod_ = new WrappingButton(tr("Stop"),amGroup);
    stopDemod_->setObjectName(QStringLiteral("stopDemodButton"));
    stopDemod_->setAccessibleName(tr("Stop demodulation"));
    amButtons->addWidget(startDemod_,1);amButtons->addWidget(stopDemod_,1);centerRowContents(amButtons);
    demodSummary_=new QLabel(tr("Demodulation stopped"),amGroup);
    demodSummary_->setObjectName(QStringLiteral("demodSummary"));
    demodSummary_->setWordWrap(true);
    demodSummary_->setTextFormat(Qt::PlainText);
    demodSummary_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    demodSummary_->setMinimumHeight(2*demodSummary_->fontMetrics().lineSpacing());
    auto* demodActionLabel=new QLabel(QCoreApplication::translate("DemodControls","Demodulation"),amGroup);
    demodActionLabel->setObjectName(QStringLiteral("demodActionLabel"));
    addDemodField(demodActionLabel,amButtonRow);
    amLayout->addRow(demodSummary_);
    centerFormFields(amLayout);centerFormFields(audioLayout);
    // Measure size hints in a hidden mirror; the active controls are untouched.
    auto* wfmMirror=new QGroupBox(tr("Demodulation"),controls);
    wfmMirror->setObjectName(QStringLiteral("demodWfmSizeMirror"));wfmMirror->hide();
    auto* mirrorLayout=new QFormLayout(wfmMirror);
    mirrorLayout->setRowWrapPolicy(amLayout->rowWrapPolicy());
    mirrorLayout->setFieldGrowthPolicy(amLayout->fieldGrowthPolicy());
    mirrorLayout->setLabelAlignment(amLayout->labelAlignment());
    mirrorLayout->setHorizontalSpacing(amLayout->horizontalSpacing());mirrorLayout->setVerticalSpacing(amLayout->verticalSpacing());
    mirrorLayout->setContentsMargins(amLayout->contentsMargins());
    std::vector<std::pair<QWidget*,const QWidget*>> sizingRows;
    for(int row=0;row<amLayout->rowCount();++row) {
        auto* field=amLayout->itemAt(row,QFormLayout::FieldRole);
        if(!field)field=amLayout->itemAt(row,QFormLayout::SpanningRole);
        if(!field)continue;
        auto* fieldProxy=new FormSizeProxy(field,wfmMirror);
        if(auto* label=amLayout->itemAt(row,QFormLayout::LabelRole))mirrorLayout->addRow(new FormSizeProxy(label,wfmMirror),fieldProxy);
        else mirrorLayout->addRow(fieldProxy);
        sizingRows.emplace_back(fieldProxy,field->widget());
    }
    amGroup->refreshMeasurement=[amGroup,wfmMirror,mirrorLayout,sizingRows,bandwidthGroup,this] {
        demodSummary_->setMinimumHeight(2*demodSummary_->fontMetrics().lineSpacing());
        wfmMirror->setFont(amGroup->font());
        const int width=std::max(1,amGroup->width());int desired=0;
        for(const auto mode:{DemodMode::AM,DemodMode::ECSS,DemodMode::USB,DemodMode::CW,DemodMode::NBFM,DemodMode::BroadcastFmStereo}) {
            for(const auto& [proxy,widget]:sizingRows) {
                bool visible=true;
                if(widget==wfmVariant_->parentWidget() || widget==fmDeemphasis_->parentWidget())visible=isFm(mode);
                else if(widget==ssbSidebandRow_->parentWidget() || widget==ssbLowCut_->parentWidget() || widget==ssbHighCut_->parentWidget())visible=isSsb(mode);
                else if(widget==cwBandwidth_->parentWidget() || widget==cwPitch_->parentWidget())visible=mode==DemodMode::CW;
                else if(widget==ecssSidebandGroup_)visible=mode==DemodMode::ECSS;
                else if(widget==squelchRow_->parentWidget())visible=mode==DemodMode::NBFM;
                else if(widget==bandwidthGroup)visible=!isSsb(mode) && mode!=DemodMode::CW;
                mirrorLayout->setRowVisible(proxy,visible);
            }
            mirrorLayout->invalidate();wfmMirror->updateGeometry();
            const int decoration=std::max(0,wfmMirror->sizeHint().height()-mirrorLayout->sizeHint().height());
            const int formHeight=mirrorLayout->hasHeightForWidth()?mirrorLayout->heightForWidth(width):mirrorLayout->sizeHint().height();
            desired=std::max(desired,std::max(wfmMirror->sizeHint().height(),formHeight+decoration));
        }
        if(desired>0 && desired!=amGroup->minimumHeight())amGroup->setMinimumHeight(desired);
    };
    bandwidthGroup->heightChanged=[amGroup]{amGroup->scheduleMeasurement();};
    amGroup->scheduleMeasurement();
    controlLayout->addWidget(amGroup);
    controlLayout->addWidget(audioGroup);
    connect(volume_, &QSlider::valueChanged,this,[this,volumeValue](int value) {
        volumeValue->setText(afVolumeText(value));
        if(worker_) worker_->setVolume(afGain(value));
    });
}
void MainWindow::updateSpectrumPassband(const DemodStatus* applied) {
    if(applied) spectrumWidget_->setReceivePassband(applied->mode,applied->bandwidthHz,applied->ecssSideband,applied->ssbLowCut);
    else spectrumWidget_->setReceivePassband(configuredMode_,amBandwidth_->currentData().toDouble(),
        static_cast<EcssSideband>(ecssSideband_->currentData().toInt()),ssbLowCut_?ssbLowCut_->value():ssbLowCutHz);
}
void MainWindow::syncSsbCutControls() {
    if(!ssbHighCut_ || !ssbLowCut_ || !amBandwidth_ || !isSsb(configuredMode_))return;
    const int low=ssbLowCut_->value();
    const QSignalBlocker block(ssbHighCut_);
    const auto [minimum,maximum]=demodBandwidthRange(DemodMode::USB);
    ssbHighCut_->setRange(low+minimum,low+maximum);
    ssbHighCut_->setValue(low+amBandwidth_->currentData().toInt());
}
void MainWindow::updateSsbCutWidth(int width) {
    const auto [minimum,maximum]=demodBandwidthRange(DemodMode::USB);
    width=std::clamp(width,minimum,maximum);
    {const QSignalBlocker block(amBandwidth_);amBandwidth_->setCurrentIndex(bandwidthIndex(amBandwidth_,width,tr("%1 kHz").arg(fixedDecimal(width/1000.0))));}
    syncSsbCutControls();
    if(!demodRunning_)updateSpectrumPassband();
}
void MainWindow::scheduleDemodBandwidth() {
    if(!demodRunning_ && !busy_) {updateSpectrumPassband();return;}
    pendingDemodBandwidth_=PendingDemodBandwidth{configuredMode_,amBandwidth_->currentData().toInt(),ssbLowCut_->value()};
    demodBandwidthTimer_->start();
}
void MainWindow::applyPendingDemodBandwidth() {
    if(!pendingDemodBandwidth_ || busy_)return;
    const auto pending=std::exchange(pendingDemodBandwidth_,std::nullopt);
    if(!demodRunning_ || pending->mode!=configuredMode_)return;
    Command command{Operation::SetDemodBandwidth,0,{},{}};
    command.bandwidthHz=pending->width;command.ssbLowCut=pending->lowCut;
    send(std::move(command));
}
Command MainWindow::demodCommand(DemodMode mode,double bandwidth) const {
    Command command{Operation::StartDemod,0,{},audioSink_->currentData().toString().toStdString()};
    command.bandwidthHz=bandwidth; command.mode=mode;
    command.volume=afGain(volume_->value());
    command.deemphasisUs=fmDeemphasis_->currentData().toDouble();
    command.ecssSideband=static_cast<EcssSideband>(ecssSideband_->currentData().toInt());
    command.ssbLowCut=ssbLowCut_->value();
    return command;
}
void MainWindow::submitDemod() {
    QSettings settings; settings.setValue(QStringLiteral("audio/sink"),audioSink_->currentData());
    send(demodCommand(configuredMode_,amBandwidth_->currentData().toDouble()));
}
void MainWindow::setConfiguredMode(DemodMode mode) {
    const auto family=isFm(mode)?DemodMode::BroadcastFmMono:isSsb(mode)?DemodMode::USB:mode;
    modeButtons_->button(static_cast<int>(family))->setChecked(true);
    if(isFm(mode)) wfmVariant_->setCurrentIndex(wfmVariant_->findData(static_cast<int>(mode)));
    if(isSsb(mode)) ssbVariant_->setCurrentIndex(ssbVariant_->findData(static_cast<int>(mode)));
    if(mode==configuredMode_) return;
    if(demodBandwidthTimer_)demodBandwidthTimer_->stop();
    pendingDemodBandwidth_.reset();
    demodBandwidthTextEditing_=false;
    if(isFm(configuredMode_)) lastFmBandwidth_=amBandwidth_->currentData().toInt();
    else if(isSsb(configuredMode_)) lastSsbBandwidth_=amBandwidth_->currentData().toInt();
    else if(configuredMode_==DemodMode::NBFM) lastNbfmBandwidth_=amBandwidth_->currentData().toInt();
    else if(configuredMode_==DemodMode::ECSS) lastEcssBandwidth_=amBandwidth_->currentData().toInt();
    else if(configuredMode_==DemodMode::CW) lastCwBandwidth_=amBandwidth_->currentData().toInt();
    else lastAmBandwidth_=amBandwidth_->currentData().toInt();
    configuredMode_=mode;
    if(afFilterEnabled_)loadAfFilterSettings();
    if(dspAgc_) {
        const QSignalBlocker agcBlock(dspAgc_);
        dspAgc_->setCurrentIndex(dspAgc_->findData(static_cast<int>(savedDspAgc(configuredMode_))));
    }
    const QSignalBlocker block(amBandwidth_);
    amBandwidth_->clear();
    const auto restoreWidth=[this](int width) {
        const int index=bandwidthIndex(amBandwidth_,width,tr("%1 kHz").arg(fixedDecimal(width/1000.0)));
        amBandwidth_->setCurrentIndex(index);
    };
    if(isFm(configuredMode_)) {
        for(int bw:demodBandwidthPresets(configuredMode_)) amBandwidth_->addItem(tr("%1 kHz").arg(bw/1000),bw);
        restoreWidth(lastFmBandwidth_);
    } else if(configuredMode_==DemodMode::NBFM) {
        for(int bw:demodBandwidthPresets(configuredMode_)) amBandwidth_->addItem(tr("%1 kHz").arg(fixedDecimal(bw/1000.0)),bw);
        restoreWidth(lastNbfmBandwidth_);
    } else if(isSsb(configuredMode_)) {
        for(int bw:demodBandwidthPresets(configuredMode_)) amBandwidth_->addItem(tr("%1 kHz").arg(fixedDecimal(bw/1000.0)),bw);
        restoreWidth(lastSsbBandwidth_);
    } else if(configuredMode_==DemodMode::CW) {
        for(int bw:demodBandwidthPresets(configuredMode_))amBandwidth_->addItem(tr("%1 Hz").arg(bw),bw);
        restoreWidth(lastCwBandwidth_);{const QSignalBlocker cwBlock(cwBandwidth_);cwBandwidth_->setValue(lastCwBandwidth_);}
    } else {
        for(int bw:demodBandwidthPresets(configuredMode_)) amBandwidth_->addItem(tr("%1 kHz").arg(bw/1000),bw);
        restoreWidth(configuredMode_==DemodMode::ECSS?lastEcssBandwidth_:lastAmBandwidth_);
    }
    syncSsbCutControls();
    refreshControls();
}

void MainWindow::selectDemod(DemodMode mode,int bandwidth) {
    setConfiguredMode(mode);
    const int index=bandwidthIndex(amBandwidth_,bandwidth,tr("%1 kHz").arg(fixedDecimal(bandwidth/1000.0)));
    amBandwidth_->setCurrentIndex(index);
    if(mode==DemodMode::CW){const QSignalBlocker block(cwBandwidth_);cwBandwidth_->setValue(bandwidth);}
    syncSsbCutControls();
}
} // namespace qw
