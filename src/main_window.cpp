// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QSignalBlocker>
#include "main_window.hpp"
#include "main_window_helpers.hpp"
#include "main_window_ui_helpers.hpp"
#include "frequency_edit.hpp"
#include "demod_bandwidth.hpp"
#include "button_text_layout.hpp"
#include "wrapping_button.hpp"
#include "spectrum_widget.hpp"
#include "waterfall_widget.hpp"
#include "s_meter_widget.hpp"
#include "device_profile.hpp"
#include "ui_language.hpp"
#include "window_visibility_toggle.hpp"
#include "af_output.hpp"
#include <QAction>
#include <QActionGroup>
#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QContextMenuEvent>
#include <QFormLayout>
#include <QFrame>
#include <QFileDialog>
#include <QDoubleValidator>
#include <QDockWidget>
#include <QDialog>
#include <QDialogButtonBox>
#include <QIcon>
#include <QGuiApplication>
#include <QScreen>
#include <QInputDialog>
#include <QKeySequence>
#include <QKeyEvent>
#include <QLocale>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSettings>
#include <QMetaObject>
#include <QPushButton>
#include <QToolButton>
#include <QPainter>
#include <QPainterPath>
#include <QStylePainter>
#include <QStyleOptionButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStatusBar>
#include <QButtonGroup>
#include <QSplitter>
#include <QSpinBox>
#include <QTimer>
#include <QTextEdit>
#include <QTextDocument>
#include <QTreeWidget>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <map>
#include <utility>
#include <tuple>

namespace qw {
namespace {
QString q(const std::string& value) { return QString::fromStdString(value); }

}
MainWindow::MainWindow() {
    setWindowTitle(QStringLiteral("Quadrawave"));
#ifdef QUADRAWAVE_SIMULATION
    setWindowTitle(tr("Quadrawave — Simulation (no hardware)"));
#endif
    setWindowIcon(QIcon(QStringLiteral(":/icons/quadrawave.png")));
    const auto* screen=QGuiApplication::primaryScreen();
    const auto available=screen?screen->availableGeometry().size():QSize(1280,960);
    const int initialWidth=available.width()>=1280?1280:qRound(available.width()*.9);
    const int initialHeight=available.height()>=960?960:qRound(available.height()*.9);
    resize(initialWidth,initialHeight);
    auto* file = menuBar()->addMenu(tr("&File"));
    openSigmf_=file->addAction(tr("Open SigMF recording…"));
    openSigmf_->setObjectName(QStringLiteral("openSigmfAction"));
    connect(openSigmf_,&QAction::triggered,this,[this] {
        const auto path=QFileDialog::getOpenFileName(this,tr("Open SigMF recording"),recordingDirectory_,
            tr("SigMF recordings (*.sigmf-meta *.sigmf-data)"));
        if(!path.isEmpty()) send({Operation::OpenSigmf,0,{},path.toStdString()});
    });
    restartSigmf_=file->addAction(tr("Play SigMF recording from beginning"));
    restartSigmf_->setObjectName(QStringLiteral("restartSigmfAction"));
    connect(restartSigmf_,&QAction::triggered,this,[this] { send({Operation::RestartPlayback,0,{},{}}); });
    closeSigmf_=file->addAction(tr("Close SigMF recording"));
    connect(closeSigmf_,&QAction::triggered,this,[this] { send({Operation::Close,0,{},{}}); });
    resumeReceiver_=file->addAction(tr("Resume receiver"));
    resumeReceiver_->setObjectName(QStringLiteral("resumeReceiverAction"));
    connect(resumeReceiver_,&QAction::triggered,this,[this] { send({Operation::ResumeReceiver,0,{},{}}); });
    file->addSeparator();
    setupDataMenu(file);
    file->addSeparator();
    auto* quit = file->addAction(tr("&Quit"));
    connect(quit, &QAction::triggered, this, &QWidget::close);
    auto* viewMenu=menuBar()->addMenu(tr("&View"));
    auto* bookmarksMenu=menuBar()->addMenu(tr("&Bookmarks"));
    addBookmarkAction_=bookmarksMenu->addAction(tr("Bookmark current reception…"));
    addBookmarkAction_->setObjectName(QStringLiteral("addBookmarkAction"));
    manageBookmarksAction_=bookmarksMenu->addAction(tr("Manage bookmarks…"));
    manageBookmarksAction_->setObjectName(QStringLiteral("manageBookmarksAction"));
    connect(addBookmarkAction_,&QAction::triggered,this,&MainWindow::addCurrentBookmark);
    connect(manageBookmarksAction_,&QAction::triggered,this,&MainWindow::manageBookmarks);
    auto* central = new QWidget(this);
    auto* outer = new QVBoxLayout(central);
    setupTuning(central,outer);
    auto* split = new QSplitter(Qt::Horizontal, central);
    split->setObjectName(QStringLiteral("receiverSplit"));
    const auto rf=setupRfDisplay(split,initialHeight);
    auto* spectrumPanel=rf.panel;
    auto* spectrumLayout=rf.layout;
    auto* waterfallPanel=rf.waterfallPanel;
    auto* waterfall=rf.waterfall;
    auto* fftSize=rf.fftSize;
    auto* fftWindow=rf.fftWindow;
    auto* controlScroll = new QScrollArea(split);
    controlScroll->setObjectName(QStringLiteral("receiverControls"));
    controlScroll->setMinimumWidth(300);
    controlScroll->setWidgetResizable(true);
    controlScroll->setFrameShape(QFrame::NoFrame);
    auto* controls = new QWidget(controlScroll);
    auto* controlLayout = new QVBoxLayout(controls);
    controlLayout->setContentsMargins(0,0,0,0);
    controlScroll->setWidget(controls);
    split->addWidget(controlScroll);
    split->setCollapsible(0,false);
    split->setCollapsible(1,false);
    split->setStretchFactor(0,1);
    split->setStretchFactor(1,0);
    split->setSizes({std::max(1,initialWidth-320),300});
    outer->addWidget(split,1);
    connectTuning();
    auto* diagnostics=setupDiagnostics(central);
    auto* waterfallAction=viewMenu->addAction(tr("Show waterfall"));
    waterfallAction->setObjectName(QStringLiteral("showWaterfall")); waterfallAction->setCheckable(true);
    const bool waterfallVisible=QSettings().value(QStringLiteral("waterfall/visible"),true).toBool();
    waterfallAction->setChecked(waterfallVisible); waterfallPanel->setVisible(waterfallVisible); waterfall->setCollecting(waterfallVisible);
    connect(waterfallAction,&QAction::toggled,this,[waterfallPanel,waterfall](bool visible) {
        waterfallPanel->setVisible(visible); waterfall->setCollecting(visible); QSettings().setValue(QStringLiteral("waterfall/visible"),visible);
    });
    auto* diagnosticsAction=viewMenu->addAction(tr("Diagnostics…"));
    diagnosticsAction->setObjectName(QStringLiteral("showDiagnostics"));
    connect(diagnosticsAction,&QAction::triggered,this,[diagnostics] {
        if(diagnostics->isMinimized()) diagnostics->showNormal();
        else diagnostics->show();
        diagnostics->raise();diagnostics->activateWindow();
    });
    auto* fontMenu=viewMenu->addMenu(tr("Font size"));
    auto* fontActions=new QActionGroup(this);
    fontActions->setExclusive(true);
    const auto baseFont=font();
    const auto applyFont=[this,baseFont](int reduction) {
        auto adjusted=baseFont;
        if(reduction>0) {
            if(adjusted.pointSizeF()>0) adjusted.setPointSizeF(std::max(1.0,adjusted.pointSizeF()-reduction));
            else if(adjusted.pixelSize()>0) adjusted.setPixelSize(std::max(1,adjusted.pixelSize()-reduction));
        }
        setFont(adjusted);
    };
    QSettings fontSettings;
    const int savedFontStep=fontSettings.value(QStringLiteral("view/fontSizeStep"),fontSettings.value(QStringLiteral("view/smallFont"),false).toBool()?1:0).toInt();
    const int fontStep=std::clamp(savedFontStep,0,2);
    for(const auto& [label,step,name]:std::initializer_list<std::tuple<QString,int,const char*>>{
        {tr("Standard"),0,"fontSizeStandard"},{tr("Small"),1,"fontSizeSmall"},{tr("Extra small"),2,"fontSizeExtraSmall"}}) {
        auto* action=fontMenu->addAction(label);
        action->setObjectName(QString::fromLatin1(name));
        action->setCheckable(true);fontActions->addAction(action);action->setChecked(step==fontStep);
        connect(action,&QAction::triggered,this,[applyFont,step]{applyFont(step);QSettings settings;settings.setValue(QStringLiteral("view/fontSizeStep"),step);settings.setValue(QStringLiteral("view/smallFont"),step>0);});
    }
    applyFont(fontStep);
    viewMenu->addSeparator();
    setS9_=viewMenu->addAction(tr("Set S9 reference…"));
    setS9_->setObjectName(QStringLiteral("setS9Reference"));
    clearS9_=viewMenu->addAction(tr("Clear S9 reference"));
    clearS9_->setObjectName(QStringLiteral("clearS9Reference"));
    connect(setS9_,&QAction::triggered,this,[this] {
        if(!sMeter_->reading()) return;
        const auto revision=meterReferenceRevision_;
        bool ok=false;
        const double reference=QInputDialog::getDouble(this,tr("S9 reference"),
            tr("Measured dBFS for a known S9 input (fixed receiver gain):"),
            std::clamp(sMeter_->reference().value_or(*sMeter_->reading()),-150.,0.),-150,0,1,&ok);
        if(ok && opened_ && !busy_ && revision==meterReferenceRevision_) sMeter_->setReference(reference);
        refreshControls();
    });
    connect(clearS9_,&QAction::triggered,this,[this] {sMeter_->setReference({}); refreshControls();});
    setupDemodControls(controls,controlLayout,file);
    auto startDemodSpectrum=setupDemodSpectrum(controls,controlLayout,viewMenu,available.height());
    setupBookmarks(bookmarksMenu);
    connect(startDemod_,&QPushButton::clicked,this,&MainWindow::submitDemod);
    connect(stopDemod_,&QPushButton::clicked,this,[this] { send({Operation::StopDemod,0,{},{}}); });
    setupRecordingControls(spectrumPanel,spectrumLayout);
    controlLayout->addStretch(0);
    // Device settings are an independent, non-modal dock (not a second receiver).
    mainError_ = new QLabel(central);
    mainError_->setObjectName(QStringLiteral("mainDeviceError"));
    mainError_->setWordWrap(true); mainError_->setTextFormat(Qt::PlainText);
    mainError_->setTextInteractionFlags(Qt::TextSelectableByMouse); mainError_->hide();
    outer->addWidget(mainError_);
    setCentralWidget(central);

    setupDeviceSettings(file);
    rigControl_=new RigControl([this](const RigRequest& request){ return rigRequest(request); },this);
    setupRigMenu();
    setupLanguageMenu();
    auto* helpMenu=menuBar()->addMenu(tr("&Help"));
    helpMenu->setObjectName(QStringLiteral("helpMenu"));
    auto* aboutAction=helpMenu->addAction(tr("About Quadrawave"));
    aboutAction->setObjectName(QStringLiteral("aboutQuadrawaveAction"));
    connect(aboutAction,&QAction::triggered,this,[this] {
        auto* box=new QMessageBox(QMessageBox::Information,tr("About Quadrawave"),{},QMessageBox::Ok,this);
        box->setObjectName(QStringLiteral("aboutQuadrawaveDialog"));
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setTextFormat(Qt::RichText);
        box->setText(QStringLiteral("<h3>Quadrawave</h3><p>%1<br>%2</p><p>%3<br>%4</p><p><a href=\"https://github.com/jg8nid/quadrawave\">https://github.com/jg8nid/quadrawave</a></p>")
            .arg(tr("Version %1").arg(QCoreApplication::applicationVersion()).toHtmlEscaped(),
                 tr("Software-defined radio receiver.").toHtmlEscaped(),
                 QStringLiteral("Copyright © 2026 Mitsuyasu Ichimura (JG8NID)"),
                 tr("Licensed under GNU GPL version 3 or later.").toHtmlEscaped()));
        box->open();
    });
    auto* aboutQtAction=helpMenu->addAction(tr("About Qt"));
    aboutQtAction->setObjectName(QStringLiteral("aboutQtAction"));
    connect(aboutQtAction,&QAction::triggered,this,[this]{QMessageBox::aboutQt(this,tr("About Qt"));});
    deviceStatus_ = new QLabel(tr("No receiver attached"), this);
    deviceStatus_->setObjectName(QStringLiteral("deviceConnectionStatus"));
    deviceStatus_->setTextFormat(Qt::PlainText);
    deviceStatus_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    statusBar()->addPermanentWidget(deviceStatus_, 1);
    streamSummary_=new QLabel(this);
    streamSummary_->setObjectName(QStringLiteral("streamSummary"));
    streamSummary_->setTextFormat(Qt::PlainText);
    statusBar()->addPermanentWidget(streamSummary_);
    setupPlaybackControls();
    worker_ = std::make_unique<DeviceWorker>([this](Reply reply) {
        // Queue a copyable value to the GUI event loop; never access widgets here.
        QMetaObject::invokeMethod(this, [this, reply = std::move(reply)]() mutable { receive(std::move(reply)); }, Qt::QueuedConnection);
    });
    worker_->setAfFilter({afFilterEnabled_->isChecked(),afFilterLow_->value(),afFilterHigh_->value(),static_cast<AfFilterType>(afFilterType_->currentData().toInt())});
    startDemodSpectrum();
    const auto updateFft=[this,fftSize,fftWindow] {
        const SpectrumConfig config{static_cast<std::size_t>(fftSize->currentData().toInt()),
                                     static_cast<SpectrumWindow>(fftWindow->currentData().toInt())};
        worker_->setSpectrumConfig(config);
        spectrumWidget_->setFrame({});
        QSettings settings;
        settings.setValue(QStringLiteral("fft/size"),static_cast<int>(config.size));
        settings.setValue(QStringLiteral("fft/window"),static_cast<int>(config.window));
    };
    connect(fftSize,&QComboBox::currentIndexChanged,this,updateFft);
    connect(fftWindow,&QComboBox::currentIndexChanged,this,updateFft);
    updateFft();
    for(std::size_t index=0;index<demodModeCount;++index) {
        const auto mode=static_cast<DemodMode>(index);
        worker_->setDspAgc(mode,savedDspAgc(mode));
    }
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &MainWindow::renderStreamStatus);
    timer->start(250);
    auto* meterTimer=new QTimer(this);
    connect(meterTimer,&QTimer::timeout,this,[this] {
        const auto state=worker_->streamStatus();
        sMeter_->setReading(!busy_ && state.active && state.demodRequested && state.demod.active && state.demod.error.empty()
            ?state.demod.signalPowerDbfs:std::nullopt);
        setS9_->setEnabled(!busy_ && sMeter_->reading().has_value());
        clearS9_->setEnabled(sMeter_->reference().has_value());
    });
    meterTimer->start(100);
    auto* spectrumTimer=new QTimer(this);
    connect(spectrumTimer,&QTimer::timeout,this,[this,fftSize,fftWindow] {
        auto frame=worker_->spectrumFrame();
        const SpectrumConfig requested{static_cast<std::size_t>(fftSize->currentData().toInt()),static_cast<SpectrumWindow>(fftWindow->currentData().toInt())};
        if(!opened_ || !tuningState_ || !tuningState_->centerHz ||
           (frame && (frame->centerHz!=*tuningState_->centerHz ||
            !deviceSnapshot_ || deviceSnapshot_->tuning.sampleRateHz!=frame->sampleRateHz || frame->config!=requested))) frame.reset();
        spectrumWidget_->setFrame(std::move(frame));
    });
    spectrumTimer->setTimerType(Qt::PreciseTimer);
    spectrumTimer->start(16);
    renderStreamStatus();
    renderSettings(std::nullopt);
    renderTuning(std::nullopt);
    {
        QSettings settings;
        const auto savedMode=settings.value(QStringLiteral("demod/mode"),static_cast<int>(DemodMode::AM)).toInt();
        if(savedMode>=0 && savedMode<static_cast<int>(demodModeCount)) setConfiguredMode(static_cast<DemodMode>(savedMode));
        const auto widthSetting=[&](const char* key,int fallback,DemodMode mode){const auto [low,high]=demodBandwidthRange(mode);return std::clamp(settings.value(QLatin1String(key),fallback).toInt(),low,high);};
        lastAmBandwidth_=widthSetting("demod/amBandwidth",lastAmBandwidth_,DemodMode::AM);
        lastEcssBandwidth_=widthSetting("demod/ecssBandwidth",lastEcssBandwidth_,DemodMode::ECSS);
        lastSsbBandwidth_=widthSetting("demod/ssbBandwidth",lastSsbBandwidth_,DemodMode::USB);
        lastNbfmBandwidth_=widthSetting("demod/nbfmBandwidth",lastNbfmBandwidth_,DemodMode::NBFM);
        lastFmBandwidth_=widthSetting("demod/fmBandwidth",lastFmBandwidth_,DemodMode::BroadcastFmMono);
        lastCwBandwidth_=widthSetting("demod/cwBandwidth",lastCwBandwidth_,DemodMode::CW);
        const int width=settings.value(QStringLiteral("demod/bandwidth"),amBandwidth_->currentData()).toInt();
        if(validDemodBandwidth(configuredMode_,width))selectDemod(configuredMode_,width);
        const int side=ecssSideband_->findData(settings.value(QStringLiteral("demod/ecssSideband"),0));if(side>=0)ecssSideband_->setCurrentIndex(side);
        {const QSignalBlocker block(ssbLowCut_);ssbLowCut_->setValue(std::clamp(settings.value(QStringLiteral("demod/ssbLowCut"),settings.contains(QStringLiteral("demod/ssbBandwidth"))?300:static_cast<int>(ssbLowCutHz)).toInt(),50,1000));}
        syncSsbCutControls();
        const int deemphasis=fmDeemphasis_->findData(settings.value(QStringLiteral("demod/deemphasis"),50));if(deemphasis>=0)fmDeemphasis_->setCurrentIndex(deemphasis);
        volume_->setValue(std::clamp(settings.value(QStringLiteral("audio/volume"),-12).toInt(),mutedVolume,0));
        squelch_->setValue(std::clamp(settings.value(QStringLiteral("demod/squelch"),0).toInt(),0,100));
        worker_->setVolume(afGain(volume_->value()));worker_->setSquelch(squelch_->value()/100.0);worker_->setCwPitch(cwPitch_->value());
    }
    notice_->setText(tr("Select Scan to discover available receivers. No IQ stream is started."));
    refreshControls();
    statusBar()->showMessage(tr("Ready"));
    autoAttachId_=QSettings().value(QStringLiteral("startup/lastReceiverId")).toString();
    if(!autoAttachId_.isEmpty()) send({Operation::Scan,0,{},{}});
}
void MainWindow::refreshAudioSinks() {
    QSettings settings;
    const bool hasBackend=platformAfAvailable();
    const auto previous = audioSink_->currentIndex()>=0 ? audioSink_->currentData().toString()
        : settings.value(QStringLiteral("audio/sink"),hasBackend?QStringLiteral("default"):QStringLiteral("null")).toString();
    audioSink_->clear();
    if(hasBackend) audioSink_->addItem(tr("System default"),QStringLiteral("default"));
    audioSink_->addItem(tr("Null (discard audio)"),QStringLiteral("null"));
    for(const auto& device:enumerateAfDevices()) audioSink_->addItem(q(device.name),q(device.id));
    if(!hasBackend) { audioSink_->setCurrentIndex(audioSink_->findData(QStringLiteral("null"))); return; }
    int index=audioSink_->findData(previous);
    if(index<0) { audioSink_->addItem(tr("%1 (unavailable)").arg(previous),previous); index=audioSink_->count()-1; }
    audioSink_->setCurrentIndex(index);
}
MainWindow::~MainWindow() {
    if(!importedSettings_ && !pendingReset_)saveCurrentSettings();
    rigControl_->stop();
    worker_.reset(); // Finish recording and release hardware before a language restart.
    if(importedSettings_ && !restoreSettings(*importedSettings_))
        QMessageBox::critical(nullptr,tr("Import"),tr("Could not save the imported settings."));
    if(pendingReset_ && !resetSettings(pendingReset_->bookmarks,pendingReset_->bands))
        QMessageBox::critical(nullptr,tr("Reset all settings"),tr("Could not reset the settings. Some data may not have been reset."));
}
void MainWindow::saveCurrentSettings() {
    QSettings settings;
    const auto currentWidth=amBandwidth_->currentData().toInt();
    if(isFm(configuredMode_))lastFmBandwidth_=currentWidth;
    else if(isSsb(configuredMode_))lastSsbBandwidth_=currentWidth;
    else if(configuredMode_==DemodMode::NBFM)lastNbfmBandwidth_=currentWidth;
    else if(configuredMode_==DemodMode::ECSS)lastEcssBandwidth_=currentWidth;
    else if(configuredMode_==DemodMode::CW)lastCwBandwidth_=currentWidth;
    else lastAmBandwidth_=currentWidth;
    settings.setValue(QStringLiteral("demod/amBandwidth"),lastAmBandwidth_);
    settings.setValue(QStringLiteral("demod/ecssBandwidth"),lastEcssBandwidth_);
    settings.setValue(QStringLiteral("demod/ssbBandwidth"),lastSsbBandwidth_);
    settings.setValue(QStringLiteral("demod/nbfmBandwidth"),lastNbfmBandwidth_);
    settings.setValue(QStringLiteral("demod/fmBandwidth"),lastFmBandwidth_);
    settings.setValue(QStringLiteral("demod/cwBandwidth"),lastCwBandwidth_);
    settings.setValue(QStringLiteral("demod/cwPitch"),cwPitch_->value());
    settings.setValue(QStringLiteral("demod/mode"),static_cast<int>(configuredMode_));
    settings.setValue(QStringLiteral("demod/bandwidth"),amBandwidth_->currentData());
    settings.setValue(QStringLiteral("demod/ecssSideband"),ecssSideband_->currentData());
    settings.setValue(QStringLiteral("demod/ssbLowCut"),ssbLowCut_->value());
    settings.setValue(QStringLiteral("demod/deemphasis"),fmDeemphasis_->currentData());
    settings.setValue(QStringLiteral("demod/squelch"),squelch_->value());
    settings.setValue(QStringLiteral("audio/volume"),volume_->value());
    if(opened_ && deviceSnapshot_ && !deviceSnapshot_->playback && !attachedProfileId_.isEmpty())
        settings.setValue(QStringLiteral("startup/lastReceiverId"),attachedProfileId_);
    else settings.remove(QStringLiteral("startup/lastReceiverId"));
    settings.sync();
}
void MainWindow::send(Command command) {
    if (busy_) return;
    if(command.operation==Operation::OpenSigmf && deviceSnapshot_ && !deviceSnapshot_->playback &&
       !saveDeviceProfile(*deviceSnapshot_,attachedProfileId_.toStdString(),tuningState_?tuningState_->receiveHz:std::nullopt)) {
        mainError_->setText(tr("Could not save the receiver settings profile."));mainError_->show();return;
    }
    if(command.operation==Operation::Tune || command.operation==Operation::CenterOnReceive || command.operation==Operation::Open || command.operation==Operation::ResumeReceiver ||
       command.operation==Operation::StartDemod || command.operation==Operation::SetDemodBandwidth || command.operation==Operation::SetEcssSideband) {
        command.offsetMode=static_cast<OffsetMode>(iqOffsetMode_->currentData().toInt());command.fixedOffsetHz=iqOffsetFixed_->value();
        if(command.operation==Operation::Tune && pendingBookmarkTune_) {
            const auto& b=*pendingBookmarkTune_;
            command.bookmarkTune=true;command.mode=b.mode;command.bandwidthHz=b.bandwidth;command.ssbLowCut=b.ssbLowCut;
            command.ecssSideband=static_cast<EcssSideband>(b.sideband);command.deemphasisUs=b.deemphasis;
        } else if(command.operation!=Operation::StartDemod && command.operation!=Operation::SetDemodBandwidth && command.operation!=Operation::SetEcssSideband) {
            command.mode=configuredMode_;command.bandwidthHz=amBandwidth_->currentData().toDouble();command.ssbLowCut=ssbLowCut_->value();
            command.ecssSideband=static_cast<EcssSideband>(ecssSideband_->currentData().toInt());
        }
        if(command.operation==Operation::SetDemodBandwidth) {command.mode=configuredMode_;command.ecssSideband=static_cast<EcssSideband>(ecssSideband_->currentData().toInt());}
    }
    if(command.operation==Operation::Write) {
        auto* focused=qobject_cast<QSlider*>(QApplication::focusWidget());
        const QString restore=focused && scroll_->isAncestorOf(focused) && focused->objectName()==q(command.id)
            ?focused->objectName():QString{};
        scroll_->setProperty("pendingGainSliderFocus",restore);
    }
    // ADC-relative reference is not valid after hardware settings change.
    if(command.operation==Operation::Open ||
       command.operation==Operation::Close || command.operation==Operation::SelectChannel ||
       command.operation==Operation::Write) { sMeter_->setReference({}); ++meterReferenceRevision_; }
    sMeter_->setReading({});
    pendingOperation_=command.operation;
    if(command.operation==Operation::StartRecording || command.operation==Operation::StartAudioRecording) {
        auto& details=command.operation==Operation::StartAudioRecording?audioDetails_:iqDetails_;
        details.started=QDateTime::currentDateTime();details.timer.start();details.elapsedMs=0;details.running=false;details.startFailed=false;details.error.clear();
        details.format=command.operation==Operation::StartAudioRecording?audioRecordingFormat_->currentText():recordingFormat_->currentText();
    }
    busy_ = true; refreshControls();
    mainError_->hide();
    statusBar()->showMessage(tr("Working…"));
    worker_->submit(std::move(command));
}
void MainWindow::refreshControls() {
    if(!demodRunning_) updateSpectrumPassband();
    setS9_->setEnabled(!busy_ && sMeter_->reading().has_value());
    clearS9_->setEnabled(sMeter_->reference().has_value());
    const bool playback=deviceSnapshot_ && deviceSnapshot_->playback;
    const bool recordingBusy = recordingPhase_ == RecordingPhase::Recording || recordingPhase_ == RecordingPhase::Finalizing;
    const bool audioRecordingBusy=audioRecordingPhase_==RecordingPhase::Recording || audioRecordingPhase_==RecordingPhase::Finalizing;
    openSigmf_->setEnabled(!busy_ && !playback && !recordingBusy && !audioRecordingBusy);
    restartSigmf_->setEnabled(!busy_ && playback);
    resumeReceiver_->setEnabled(!busy_ && (playback || !opened_) && canResumeReceiver_ && !audioRecordingBusy);
    closeSigmf_->setEnabled(!busy_ && playback);
    scan_->setEnabled(!busy_ && !opened_);
    devices_->setEnabled(!busy_ && !opened_);
    open_->setEnabled(!busy_ && !opened_ && devices_->currentIndex() >= 0);
    close_->setEnabled(!busy_ && opened_);
    if (scroll_->widget()) scroll_->widget()->setEnabled(!busy_);
    chooseRecordingDir_->setEnabled(!busy_ && !recordingBusy);
    recordingFormat_->setEnabled(!busy_ && !recordingBusy);
    startRecording_->setEnabled(!busy_ && streaming_ && !playback && !recordingBusy && !recordingDirectory_.isEmpty());
    stopRecording_->setEnabled(!busy_ && recordingPhase_ == RecordingPhase::Recording);
    chooseAudioRecordingDir_->setEnabled(!busy_ && !audioRecordingBusy);
    audioRecordingFormat_->setEnabled(!busy_ && !audioRecordingBusy);
    startAudioRecording_->setEnabled(!busy_ && !audioRecordingBusy && !audioRecordingDirectory_.isEmpty() && worker_ && worker_->streamStatus().demod.active);
    stopAudioRecording_->setEnabled(!busy_ && audioRecordingPhase_==RecordingPhase::Recording);
    for(const auto& pair: {std::pair{"detailStartAudioRecording",startAudioRecording_},std::pair{"detailStopAudioRecording",stopAudioRecording_},
                           std::pair{"detailStartIqRecording",startRecording_},std::pair{"detailStopIqRecording",stopRecording_}})
        findChild<QPushButton*>(QString::fromLatin1(pair.first))->setEnabled(pair.second->isEnabled());
    for (auto* control : stoppedOnlyControls_) control->setEnabled(!recordingBusy && !control->property("settingReadOnly").toBool());
    startDemod_->setEnabled(!busy_ && (streaming_ || (playback && playbackEnded_)) && !demodRunning_);
    stopDemod_->setEnabled(!busy_ && demodRunning_);
    audioSink_->setEnabled(!busy_);
    scanAudio_->setEnabled(!busy_);
    amBandwidth_->setEnabled(!busy_);
    for(auto* button:modeButtons_->buttons()) button->setEnabled(!busy_);
    demodLayout_->setRowVisible(wfmVariant_->parentWidget(),isFm(configuredMode_));
    demodLayout_->setRowVisible(ssbSidebandRow_->parentWidget(),isSsb(configuredMode_));
    demodLayout_->setRowVisible(ssbLowCut_->parentWidget(),isSsb(configuredMode_));
    demodLayout_->setRowVisible(ssbHighCut_->parentWidget(),isSsb(configuredMode_));
    demodLayout_->setRowVisible(amBandwidth_->parentWidget(),!isSsb(configuredMode_) && configuredMode_!=DemodMode::CW);
    demodLayout_->setRowVisible(cwBandwidth_->parentWidget(),configuredMode_==DemodMode::CW);
    demodLayout_->setRowVisible(cwPitch_->parentWidget(),configuredMode_==DemodMode::CW);
    demodLayout_->setRowVisible(fmDeemphasis_->parentWidget(),isFm(configuredMode_));
    demodLayout_->setRowVisible(ecssSidebandGroup_,configuredMode_==DemodMode::ECSS);
    demodLayout_->setRowVisible(squelchRow_->parentWidget(),configuredMode_==DemodMode::NBFM);
    wfmVariant_->setEnabled(!busy_);
    ssbSidebandRow_->setEnabled(!busy_);
    const bool bandwidthEditable=!busy_ || pendingOperation_==Operation::SetDemodBandwidth;
    ssbLowCut_->setEnabled(bandwidthEditable);
    ssbHighCut_->setEnabled(bandwidthEditable);
    cwBandwidth_->setEnabled(bandwidthEditable);cwPitch_->setEnabled(!busy_);
    spectrumWidget_->setPassbandEditingEnabled(!busy_ && opened_);
    ecssSidebandRow_->setEnabled(!busy_ && configuredMode_==DemodMode::ECSS);
    bandwidthLabel_->setText(configuredMode_==DemodMode::ECSS?tr("RF bandwidth (DSB equivalent)"):tr("RF bandwidth"));
    fmDeemphasis_->setEnabled(!busy_ && isFm(configuredMode_));
    volume_->setEnabled(!busy_);
    if(dspAgc_) dspAgc_->setEnabled(!busy_);
    if(squelch_) squelch_->setEnabled(!busy_ && configuredMode_==DemodMode::NBFM);

    const bool tuneAvailable = opened_ && !busy_ && tuningState_ && (tuningState_->centerHz || tuningState_->centerTunable);
    const auto stepHz=receiveFrequency_->frequency();
    const auto active=std::find_if(bands_.begin(),bands_.end(),[&](const BandPlan& b){return b.id==activeBandId_ && stepHz && b.contains(*stepHz);});
    const auto* stepBand=active!=bands_.end()?&*active:stepHz?bandAt(bands_,*stepHz):nullptr;
    bandStepDown_->setEnabled(tuneAvailable && stepBand && stepHz && stepBandFrequency(*stepBand,*stepHz,-1).has_value());
    bandStepUp_->setEnabled(tuneAvailable && stepBand && stepHz && stepBandFrequency(*stepBand,*stepHz,1).has_value());
    addBookmarkAction_->setEnabled(tuneAvailable && tuningState_->receiveHz.has_value());
    manageBookmarksAction_->setEnabled(!busy_);
    const auto* selectedBookmark=bookmarkList_->currentItem();
    editBookmarkButton_->setEnabled(!busy_ && selectedBookmark && selectedBookmark->parent());
    bandCombo_->setEnabled(tuneAvailable && !bands_.isEmpty()); editBands_->setEnabled(!busy_);
    receiveFrequency_->setEnabled(tuneAvailable);
    tune_->setEnabled(tuneAvailable && receiveFrequency_->hasAcceptableInput());
    iqOffsetMode_->setEnabled(!busy_);iqOffsetFixed_->setEnabled(!busy_ && iqOffsetMode_->currentData().toInt()==static_cast<int>(OffsetMode::Fixed));
    static_cast<WrappingButton*>(centerOnReceive_)->setWrappingText(iqOffsetMode_->currentData().toInt()==static_cast<int>(OffsetMode::Off)?tr("Clear frequency offset"):tr("Apply IQ frequency offset"));
    centerOnReceive_->setEnabled(tuneAvailable && !recordingBusy && tuningState_->centerTunable && tuningState_->receiveHz && tuningState_->centerHz &&
        (iqOffsetMode_->currentData().toInt()!=static_cast<int>(OffsetMode::Off) || *tuningState_->receiveHz != *tuningState_->centerHz));
}
void MainWindow::receive(Reply reply) {
    const auto operation=pendingOperation_;
    const auto bandQsy=std::exchange(pendingBandQsy_,std::nullopt);
    const auto bookmarkTune=std::exchange(pendingBookmarkTune_,std::nullopt);
    canResumeReceiver_=reply.canResumeReceiver;
    if(operation && (*operation==Operation::OpenSigmf || *operation==Operation::ResumeReceiver) && reply.error.empty()) {
        sMeter_->setReference({});++meterReferenceRevision_;
    }
    if(bandQsy && reply.error.empty()) explicitBandId_=bandQsy->id;
    // Persist read-back values on the GUI side, not in the IQ driver loop.
    if (reply.device && reply.saveProfile) {
        const auto autoEnabled=[](const Snapshot& s){return std::any_of(s.settings.begin(),s.settings.end(),[](const Setting& v){return v.id=="agc" && (v.value=="true" || v.value=="1");});};
        bool saved=true;
        if(deviceSnapshot_ && attachedProfileId_==q(reply.profileId) && deviceSnapshot_->channel==reply.device->channel && !autoEnabled(*deviceSnapshot_) && autoEnabled(*reply.device))
            saved=saveDeviceProfile(*deviceSnapshot_,reply.profileId,tuningState_?tuningState_->receiveHz:std::nullopt);
        if(saved) saved=saveDeviceProfile(*reply.device,reply.profileId,reply.tuning?reply.tuning->receiveHz:std::nullopt);
        if(!saved) reply.error = tr("Could not save the receiver settings profile.").toStdString();
    }
    const int selected = devices_->currentIndex();
    devices_->clear();
    for (const auto& device : reply.devices) devices_->addItem(q(device.label));
    if (selected >= 0 && selected < devices_->count()) devices_->setCurrentIndex(selected);
    const bool newerBandwidth=demodBandwidthTextEditing_ || (pendingDemodBandwidth_ && pendingDemodBandwidth_->mode==configuredMode_);
    if(reply.ssbLowCut && !newerBandwidth) {const QSignalBlocker block(ssbLowCut_);ssbLowCut_->setValue(static_cast<int>(*reply.ssbLowCut));}
    if(reply.ecssSideband)ecssSideband_->setCurrentIndex(ecssSideband_->findData(static_cast<int>(*reply.ecssSideband)));
    if(reply.demodMode && reply.demodBandwidthHz && !newerBandwidth)selectDemod(*reply.demodMode,static_cast<int>(*reply.demodBandwidthHz));
    if(reply.fmDeemphasisUs) {
        const int index=fmDeemphasis_->findData(static_cast<int>(*reply.fmDeemphasisUs));
        if(index>=0) fmDeemphasis_->setCurrentIndex(index);
    }
    if(reply.afSink) {
        const int index=audioSink_->findData(q(*reply.afSink));
        if(index>=0) audioSink_->setCurrentIndex(index);
    }
    deviceSnapshot_=reply.device;
    opened_ = reply.device.has_value();
    attachedProfileId_=opened_?q(reply.profileId):QString{};
    renderSettings(reply.device);
    renderTuning(reply.tuning);
    busy_ = false;pendingOperation_.reset();
    if(!reply.error.empty() && operation && (*operation==Operation::StartRecording || *operation==Operation::StopRecording || *operation==Operation::StartAudioRecording || *operation==Operation::StopAudioRecording)) {
        const bool audio=*operation==Operation::StartAudioRecording || *operation==Operation::StopAudioRecording;
        if(*operation==Operation::StartRecording || *operation==Operation::StartAudioRecording) (audio?audioDetails_:iqDetails_).startFailed=true;
        showRecordingError(audio,translateBackendMessage(q(reply.error)));
    }
    renderStreamStatus(); refreshControls();
    if(operation && *operation==Operation::Write) {
        const QString name=scroll_->property("pendingGainSliderFocus").toString();
        scroll_->setProperty("pendingGainSliderFocus",QVariant());
        const auto* focus=QApplication::focusWidget();
        const bool noOtherFocus=!focus || focus==deviceDock_ || focus==scroll_ || focus==scroll_->viewport();
        if(!name.isEmpty() && deviceDock_->isVisible() && deviceDock_->isActiveWindow() && noOtherFocus) {
            if(auto* slider=scroll_->findChild<QSlider*>(name);slider && slider->isEnabled())slider->setFocus(Qt::OtherFocusReason);
        }
    }
    QString message;
    if (!reply.error.empty()) message = tr("Error: %1").arg(translateBackendMessage(q(reply.error)));
    if (opened_) {
        if (!message.isEmpty()) message += '\n';
        message += reply.device->playback ? tr("Attached: %1. Recorded IQ center and sample rate are fixed.").arg(q(reply.device->deviceName))
            : tr("Attached: %1. Settings are applied automatically and read back from the driver.").arg(q(reply.device->deviceName));
        for (const auto& warning : reply.device->warnings) message += '\n' + translateBackendMessage(q(warning));
    } else if (message.isEmpty()) {
        message = reply.devices.empty() ? tr("No receivers found. Check installed SoapySDR modules and device access.") : tr("Select a receiver and click Attach.");
    }
    notice_->setText(message);
    // Device errors and connection state remain visible when the dock is hidden.
    mainError_->setText(reply.error.empty() ? QString{} : tr("Device error: %1").arg(translateBackendMessage(q(reply.error))));
    mainError_->setVisible(!reply.error.empty());
    if(reply.error.empty() && reply.device) for(const auto& warning:reply.device->warnings)
        if(warning.starts_with("IQ offset not applied:")) {mainError_->setText(translateBackendMessage(q(warning)));mainError_->show();break;}
    QString connection = opened_ ? q(reply.device->deviceName) : tr("No receiver attached");
    if (opened_ && reply.device->tuning.sampleRateHz && std::isfinite(*reply.device->tuning.sampleRateHz) && *reply.device->tuning.sampleRateHz > 0) {
        connection += QStringLiteral(" · ") + fixedDecimal(*reply.device->tuning.sampleRateHz / 1e6) + QStringLiteral(" MS/s");
    }
    deviceStatus_->setText(connection);
    deviceStatus_->setToolTip(connection);
    statusBar()->showMessage(reply.error.empty() ? tr("Ready") : tr("Device operation failed"));
    if(rigControl_) rigControl_->complete(reply.error.empty()?0:-1);
    if(bookmarkTune && reply.error.empty() && opened_) applyBookmarkSettings(*bookmarkTune);
    if(bandQsy && reply.error.empty() && opened_) applyBandMode(*bandQsy);
    if(!autoAttachId_.isEmpty()) {
        const auto wanted=std::exchange(autoAttachId_,QString{});
        if(reply.error.empty() && !opened_) {
            const auto matches=[&](const DeviceInfo& device) { return q(device.profileId)==wanted; };
            if(std::count_if(reply.devices.begin(),reply.devices.end(),matches)==1) {
                const auto index=std::distance(reply.devices.begin(),std::find_if(reply.devices.begin(),reply.devices.end(),matches));
                devices_->setCurrentIndex(static_cast<int>(index));
                send({Operation::Open,static_cast<std::size_t>(index),{},{}});
                return;
            }
            mainError_->setText(tr("The previous receiver was not found. Attach a receiver manually."));
            mainError_->show();
        }
    }
    // Only a successful physical attach starts demodulation, never playback,
    // stream restarts, tuning, or a later change of this preference.
    if(operation && (*operation==Operation::Open || *operation==Operation::ResumeReceiver) && reply.error.empty() && opened_ &&
       reply.device && !reply.device->playback && autoStartDemod_->isChecked()) {
        const bool restoreFailed=std::any_of(reply.device->warnings.begin(),reply.device->warnings.end(),[](const std::string& warning) {
            return warning.starts_with("Restore ") || warning.starts_with("Saved IQ center") || warning.starts_with("IQ offset not applied:");
        });
        if(restoreFailed) {
            mainError_->setText(tr("Automatic demodulation was not started because receiver settings could not be fully restored."));
            mainError_->show();
        } else if(streaming_ && !demodRunning_) submitDemod();
    }
    if(!busy_ && pendingDemodBandwidth_ && !demodBandwidthTimer_->isActive())applyPendingDemodBandwidth();
}
void MainWindow::renderStreamStatus() {
    if (!worker_) return;
    const auto state = worker_->streamStatus();
    const auto dbfs=[](double value) {
        return value>0 && std::isfinite(value)?QString::number(20*std::log10(value),'f',1):QStringLiteral("−∞");
    };
    const bool levelReady=state.active && state.iqLevelAvailable;
    iqLevel_->setText(tr("IQ RMS %1 · Peak %2 dBFS")
        .arg(levelReady?dbfs(state.rms):QStringLiteral("—"),levelReady?dbfs(state.iqPeak):QStringLiteral("—")));
    streaming_ = state.active;
    playbackEnded_=state.playbackEnded;
    renderRecordingStatus(state);
    demodRunning_=state.demodRequested && state.demod.error.empty();
    updateSpectrumPassband(demodRunning_ && state.demod.active?&state.demod:nullptr);
    if(!state.demod.error.empty()) demodStatus_->setText(tr("Demodulation error: %1").arg(translateBackendMessage(q(state.demod.error))));
    else if(state.demod.active) {
        QString message;
        if(state.demod.mode==DemodMode::AM) message=tr("AM · 48 kHz mono");
        else if(state.demod.mode==DemodMode::CW) message=tr("CW · 48 kHz mono");
        else if(state.demod.mode==DemodMode::ECSS) message=tr("ECSS · %1 · %2 · PLL offset %3 Hz")
            .arg(state.demod.ecssSideband==EcssSideband::Both?QStringLiteral("DSB"):state.demod.ecssSideband==EcssSideband::Upper?QStringLiteral("USB"):QStringLiteral("LSB"))
            .arg(state.demod.carrierLocked?tr("Carrier locked"):state.demod.carrierHoldover?tr("Carrier lock lost · free-running"):tr("Carrier search · muted"))
            .arg(state.demod.carrierOffsetHz,0,'f',1);
        else if(state.demod.mode==DemodMode::NBFM) message=tr("NFM · 48 kHz mono · %1 · %2 dBFS")
            .arg(state.demod.squelchOpen?tr("Squelch open"):tr("Squelch closed"))
            .arg(state.demod.channelPowerDbfs,0,'f',1);
        else if(state.demod.mode==DemodMode::USB) message=tr("USB · 48 kHz mono");
        else if(state.demod.mode==DemodMode::LSB) message=tr("LSB · 48 kHz mono");
        else if(state.demod.mode==DemodMode::BroadcastFmMono) message=tr("WFM · 48 kHz mono");
        else if(state.demod.pilotLocked) message=tr("WFM · 48 kHz stereo · 19 kHz pilot detected");
        else message=tr("WFM · 19 kHz pilot not detected · mono fallback");
        QString summary;
        if(state.demod.mode==DemodMode::ECSS)
            summary=(state.demod.carrierLocked?tr("Carrier locked"):state.demod.carrierHoldover?tr("Carrier lock lost · free-running"):tr("Carrier search · muted"))
                +QStringLiteral("\n")+tr("PLL offset %1 Hz").arg(state.demod.carrierOffsetHz,0,'f',1);
        else if(state.demod.mode==DemodMode::NBFM)
            summary=(state.demod.squelchOpen?tr("Squelch open"):tr("Squelch closed"))
                +QStringLiteral("\n")+QStringLiteral("%1 dBFS").arg(state.demod.channelPowerDbfs,0,'f',1);
        else if(state.demod.mode==DemodMode::BroadcastFmStereo)
            summary=state.demod.pilotLocked?tr("Stereo")+QStringLiteral("\n")+tr("19 kHz pilot detected")
                :tr("19 kHz pilot not detected")+QStringLiteral("\n")+tr("Mono fallback");
        demodSummary_->setText(summary);
        if(isFm(state.demod.mode)) message+=tr(" · De-emphasis %1 µs").arg(state.demod.fmDeemphasisUs);
        message+=tr(" · %1 frames · AF RMS %2 · drops %3")
            .arg(static_cast<qulonglong>(state.demod.frames)).arg(state.demod.rms,0,'f',3)
            .arg(static_cast<qulonglong>(state.demod.dropped));
        if(state.demod.dspAgcMode!=DspAgcMode::Off)
            message+=tr(" · DSP AGC %1 dB").arg(state.demod.dspAgcGainDb,0,'f',1);
        if(state.demod.sroActive) message+=tr(" · SRO %1 ppm · AF queue %2 ms · underruns %3")
            .arg(state.demod.sroPpm,0,'f',1).arg(state.demod.afQueueMs,0,'f',1).arg(static_cast<qulonglong>(state.demod.afUnderruns));
        else if(state.demod.sink!=nullSink && state.demod.audioError.empty() && !state.demod.audioSwitching)
            message+=tr(" · AF buffering · queue %1 ms · underruns %2")
                .arg(state.demod.afQueueMs,0,'f',1).arg(static_cast<qulonglong>(state.demod.afUnderruns));
        if(!state.demod.audioError.empty()) {
            const auto error=tr(" · AF output error: %1").arg(q(state.demod.audioError));
            message+=error; const auto detail=tr("AF output error: %1").arg(q(state.demod.audioError));
            demodSummary_->setText(demodSummary_->text().isEmpty()?detail:demodSummary_->text()+QStringLiteral("\n")+detail);
        } else if(state.demod.audioSwitching) {
            const auto switching=tr(" · Switching AF output…");
            message+=switching; const auto detail=tr("Switching AF output…");
            demodSummary_->setText(demodSummary_->text().isEmpty()?detail:demodSummary_->text()+QStringLiteral("\n")+detail);
        }
        demodStatus_->setText(message);
    }
    else if(demodRunning_) demodStatus_->setText(tr("Starting demodulation…"));
    else demodStatus_->setText(tr("Demodulation stopped"));
    if(!state.demod.active || !state.demod.error.empty()) demodSummary_->setText(demodStatus_->text());
    // Keep the status row reserved so the controls below do not jump.
    if (!state.error.empty()) iqStatus_->setText(tr("Stream error: %1").arg(translateBackendMessage(q(state.error))));
    else if (state.playbackEnded) iqStatus_->setText(tr("SigMF playback finished — restart from the File menu"));
    else if (state.active && deviceSnapshot_ && deviceSnapshot_->playback) {
        const auto rate=deviceSnapshot_->tuning.sampleRateHz.value_or(1.);
        iqStatus_->setText(tr("Playing SigMF · %1 / %2 s").arg(static_cast<double>(state.received)/rate,0,'f',1)
            .arg(static_cast<double>(deviceSnapshot_->playbackSamples)/rate,0,'f',1));
    }
    else if (state.active) iqStatus_->setText(tr("Receiving CF32 IQ — automatic while receiver is attached"));
    else iqStatus_->setText(tr("Stopped"));
    updatePlaybackControls(state);
    streamSummary_->setText(!state.error.empty() || state.playbackEnded ? iqStatus_->text()
        : (deviceSnapshot_ && deviceSnapshot_->playback) ? QString() : state.active ? tr("IQ receiving") : tr("Stopped"));
    streamSummary_->setToolTip(iqStatus_->text());
    iqCounters_->setText(tr("Received: %1 · Consumed: %2 · IQ RMS: %3\n"
                           "Rate (recent): %4 MS/s · Average: %5 MS/s · Elapsed: %6 s\n"
                           "Queue drops (samples): %7 · Hardware overflows: %8 · Corruptions: %9\n"
                           "Timeouts: %10 · Zero reads: %11")
        .arg(QLocale().toString(static_cast<qulonglong>(state.received)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.consumed)))
        .arg(state.rms, 0, 'f', 4)
        .arg(state.measuredRate / 1e6, 0, 'f', 3)
        .arg(state.averageRate / 1e6, 0, 'f', 6)
        .arg(state.elapsedSeconds, 0, 'f', 3)
        .arg(QLocale().toString(static_cast<qulonglong>(state.queueDropped)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.overflows)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.corruptions)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.timeouts)))
        .arg(QLocale().toString(static_cast<qulonglong>(state.zeroReads))));
    refreshControls();
}

}
