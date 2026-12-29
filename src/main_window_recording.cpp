// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "wrapping_display.hpp"
#include "adaptive_flow_layout.hpp"
#include "ui_language.hpp"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include <utility>

namespace qw {
namespace {
void centerRecordingRow(QHBoxLayout* row) {
    for(int i=0;i<row->count();++i) {
        auto* item=row->itemAt(i);
        if(item->spacerItem())continue;
        item->setAlignment((item->alignment() & ~Qt::Alignment(Qt::AlignVertical_Mask)) | Qt::AlignVCenter);
    }
    row->invalidate();
}
}
void MainWindow::setupRecordingControls(QWidget* spectrumPanel,QVBoxLayout* spectrumLayout) {
    // Recording controls stay below the display; configuration and status are modeless.
    auto* recordingControls=new QWidget(spectrumPanel);
    recordingControls->setObjectName(QStringLiteral("recordingControls"));
    auto* recordingControlsLayout=new QHBoxLayout(recordingControls);
    recordingControlsLayout->setContentsMargins(0,0,0,0);
    auto makeRecordingUi=[&](bool audio) {
        auto* group=new QGroupBox(audio?tr("Audio recording"):tr("SigMF (IQ) recording"),recordingControls);
        auto* row=new AdaptiveFlowLayout(group);
        auto* start=new QPushButton(tr("Start recording"),group);
        auto* stop=new QPushButton(tr("Stop recording"),group);
        auto* detailsButton=new QPushButton(tr("Recording details…"),group);
        auto* indicator=new QLabel(tr("Recording"),group);
        indicator->setObjectName(audio?QStringLiteral("audioRecordingIndicator"):QStringLiteral("iqRecordingIndicator"));
        indicator->setStyleSheet(QStringLiteral("color: #d02020; font-weight: bold;"));
        indicator->hide();
        row->addWidget(start);row->addWidget(stop);row->addWidget(detailsButton);row->addWidget(indicator);
        recordingControlsLayout->addWidget(group,1);
        auto* dialog=new QDialog(this);
        dialog->setObjectName(audio?QStringLiteral("audioRecordingDetails"):QStringLiteral("iqRecordingDetails"));
        dialog->setWindowTitle(audio?tr("Audio recording details"):tr("IQ recording details"));
        dialog->resize(560,360);
        auto* layout=new QVBoxLayout(dialog);
        auto* choose=new QPushButton(tr("Choose directory…"),dialog);
        auto* dir=new WrappingDisplay(audioRecordingDirectory_,dialog);
        auto* format=new QComboBox(dialog);
        auto* formatRow=new QHBoxLayout;
        formatRow->setObjectName(audio?QStringLiteral("audioFormatRow"):QStringLiteral("iqFormatRow"));
        formatRow->addWidget(new QLabel(tr("Format"),dialog));formatRow->addWidget(format,1);centerRecordingRow(formatRow);
        auto* status=new WrappingDisplay(tr("Not recording"),dialog);
        layout->addWidget(choose);layout->addWidget(dir);layout->addLayout(formatRow);layout->addWidget(status);
        auto* controls=new QHBoxLayout;
        auto* detailStart=new QPushButton(tr("Start recording"),dialog);
        auto* detailStop=new QPushButton(tr("Stop recording"),dialog);
        detailStart->setObjectName(audio?QStringLiteral("detailStartAudioRecording"):QStringLiteral("detailStartIqRecording"));
        detailStop->setObjectName(audio?QStringLiteral("detailStopAudioRecording"):QStringLiteral("detailStopIqRecording"));
        controls->addWidget(detailStart);controls->addWidget(detailStop);controls->addStretch();
        layout->addLayout(controls);layout->addStretch();
        connect(detailStart,&QPushButton::clicked,start,&QPushButton::click);
        connect(detailStop,&QPushButton::clicked,stop,&QPushButton::click);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok,dialog);
        buttons->setObjectName(audio?QStringLiteral("audioRecordingDetailsButtons"):QStringLiteral("iqRecordingDetailsButtons"));
        layout->addWidget(buttons);connect(buttons,&QDialogButtonBox::accepted,dialog,&QDialog::accept);
        connect(detailsButton,&QPushButton::clicked,this,[dialog]{dialog->show();dialog->raise();dialog->activateWindow();});
        if(audio) {
            startAudioRecording_=start;stopAudioRecording_=stop;audioRecordingIndicator_=indicator;
            chooseAudioRecordingDir_=choose;audioRecordingDirLabel_=dir;audioRecordingFormat_=format;audioRecordingStatusLabel_=status;
            start->setObjectName(QStringLiteral("startAudioRecordingButton"));stop->setObjectName(QStringLiteral("stopAudioRecordingButton"));
            detailsButton->setObjectName(QStringLiteral("audioRecordingDetailsButton"));
            choose->setObjectName(QStringLiteral("chooseAudioRecordingDirectory"));dir->setObjectName(QStringLiteral("audioRecordingDirectory"));
            format->setObjectName(QStringLiteral("audioRecordingFormat"));status->setObjectName(QStringLiteral("audioRecordingStatus"));
        } else {
            startRecording_=start;stopRecording_=stop;iqRecordingIndicator_=indicator;
            chooseRecordingDir_=choose;recordingDirLabel_=dir;recordingFormat_=format;recordingStatusLabel_=status;
            start->setObjectName(QStringLiteral("startRecordingButton"));stop->setObjectName(QStringLiteral("stopRecordingButton"));
            detailsButton->setObjectName(QStringLiteral("iqRecordingDetailsButton"));
            choose->setObjectName(QStringLiteral("chooseRecordingDirectory"));dir->setObjectName(QStringLiteral("iqRecordingDirectory"));
            format->setObjectName(QStringLiteral("iqRecordingFormat"));status->setObjectName(QStringLiteral("recordingStatus"));
        }
    };
    audioRecordingDirectory_=QSettings().value(QStringLiteral("audioRecording/directory"),QDir::homePath()).toString();
    recordingDirectory_=QSettings().value(QStringLiteral("sigmf/directory"),QDir::homePath()).toString();
    makeRecordingUi(true);makeRecordingUi(false);
    spectrumLayout->addWidget(recordingControls);
    setDisplayText(audioRecordingDirLabel_,audioRecordingDirectory_.isEmpty()?tr("No recording directory selected"):QDir::toNativeSeparators(audioRecordingDirectory_));
    setDisplayText(recordingDirLabel_,recordingDirectory_.isEmpty()?tr("No recording directory selected"):QDir::toNativeSeparators(recordingDirectory_));
    audioRecordingFormat_->addItem(tr("WAV (up to 4 GiB)"),static_cast<int>(AudioFileFormat::Wav));
    audioRecordingFormat_->addItem(tr("RF64 (over 4 GiB)"),static_cast<int>(AudioFileFormat::Rf64));
    const int savedAudioFormat=audioRecordingFormat_->findData(QSettings().value(QStringLiteral("audioRecording/format"),static_cast<int>(AudioFileFormat::Wav)).toInt());
    audioRecordingFormat_->setCurrentIndex(savedAudioFormat>=0?savedAudioFormat:0);
    recordingFormat_->addItem(QStringLiteral("CF32"),static_cast<int>(IqRecordingFormat::Cf32));
    recordingFormat_->addItem(QStringLiteral("CI16"),static_cast<int>(IqRecordingFormat::Ci16));
    recordingFormat_->addItem(QStringLiteral("CI8"),static_cast<int>(IqRecordingFormat::Ci8));
    const int savedIqFormat=recordingFormat_->findData(QSettings().value(QStringLiteral("sigmf/format"),static_cast<int>(IqRecordingFormat::Cf32)).toInt());
    recordingFormat_->setCurrentIndex(savedIqFormat>=0?savedIqFormat:0);
    connect(chooseAudioRecordingDir_,&QPushButton::clicked,this,[this]{const auto dir=QFileDialog::getExistingDirectory(this,tr("Select audio recording directory"),audioRecordingDirectory_);if(dir.isEmpty())return;audioRecordingDirectory_=dir;QSettings().setValue(QStringLiteral("audioRecording/directory"),dir);setDisplayText(audioRecordingDirLabel_,QDir::toNativeSeparators(dir));refreshControls();});
    connect(chooseRecordingDir_,&QPushButton::clicked,this,[this]{const auto dir=QFileDialog::getExistingDirectory(this,tr("Select SigMF recording directory"),recordingDirectory_);if(dir.isEmpty())return;recordingDirectory_=dir;QSettings().setValue(QStringLiteral("sigmf/directory"),dir);setDisplayText(recordingDirLabel_,QDir::toNativeSeparators(dir));refreshControls();});
    connect(audioRecordingFormat_,&QComboBox::currentIndexChanged,this,[this]{QSettings().setValue(QStringLiteral("audioRecording/format"),audioRecordingFormat_->currentData());});
    connect(recordingFormat_,&QComboBox::currentIndexChanged,this,[this]{QSettings().setValue(QStringLiteral("sigmf/format"),recordingFormat_->currentData());});
    connect(startAudioRecording_,&QPushButton::clicked,this,[this]{Command command{Operation::StartAudioRecording,0,{},audioRecordingDirectory_.toStdString()};command.audioFormat=static_cast<AudioFileFormat>(audioRecordingFormat_->currentData().toInt());send(std::move(command));});
    connect(startAudioRecording_,&QPushButton::clicked,this,[this]{auto* dialog=findChild<QDialog*>(QStringLiteral("audioRecordingDetails"));dialog->show();dialog->raise();});
    connect(stopAudioRecording_,&QPushButton::clicked,this,[this]{send({Operation::StopAudioRecording,0,{},{}});});
    connect(startRecording_,&QPushButton::clicked,this,[this]{Command command{Operation::StartRecording,0,{},recordingDirectory_.toStdString()};command.iqFormat=static_cast<IqRecordingFormat>(recordingFormat_->currentData().toInt());send(std::move(command));});
    connect(startRecording_,&QPushButton::clicked,this,[this]{auto* dialog=findChild<QDialog*>(QStringLiteral("iqRecordingDetails"));dialog->show();dialog->raise();});
    connect(stopRecording_,&QPushButton::clicked,this,[this]{send({Operation::StopRecording,0,{},{}});});
}

void MainWindow::showRecordingError(bool audio,const QString& error) {
    auto& details=audio?audioDetails_:iqDetails_;
    details.error=error;
    auto* popup=new QMessageBox(QMessageBox::Warning,audio?tr("Audio recording error"):tr("IQ recording error"),
        tr("Recording failed. Open recording details for more information."),QMessageBox::Ok,this);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setObjectName(audio?QStringLiteral("audioRecordingErrorPopup"):QStringLiteral("iqRecordingErrorPopup"));
    popup->setModal(false);popup->show();
}
void MainWindow::renderRecordingStatus(const StreamStatus& state) {
    const auto& rec = state.recording;
    recordingPhase_ = rec.phase;
    const auto& audioRec=state.audioRecording;audioRecordingPhase_=audioRec.phase;
    const auto updateDetails=[this,&state](bool audio,const RecordingStatus& status,RecordingDetails& details,QLabel* indicator) {
        const auto startOp=audio?Operation::StartAudioRecording:Operation::StartRecording;
        if(busy_ && pendingOperation_ && *pendingOperation_==startOp) return;
        if(details.startFailed) {
            indicator->hide();
            setDisplayText(audio?audioRecordingStatusLabel_:recordingStatusLabel_,tr("Recording stopped with error: %1").arg(details.error));
            return;
        }
        const bool active=status.phase==RecordingPhase::Recording;
        indicator->setVisible(active);
        if(active) {details.running=true;details.elapsedMs=details.timer.isValid()?details.timer.elapsed():0;}
        else if(details.running) {details.elapsedMs=details.timer.isValid()?details.timer.elapsed():details.elapsedMs;details.running=false;}
        if(status.phase==RecordingPhase::Failed && !status.error.empty()) {
            const auto error=translateBackendMessage(QString::fromStdString(status.error));
            if(details.error!=error) showRecordingError(audio,error);
        }
        QString text;
        switch(status.phase) {
        case RecordingPhase::Idle:text=tr("Not recording");break;
        case RecordingPhase::Recording:text=audio?tr("Recording audio"):tr("Recording IQ");break;
        case RecordingPhase::Finalizing:text=tr("Finalizing recording…");break;
        case RecordingPhase::Completed:text=tr("Recording saved");break;
        case RecordingPhase::Failed:text=tr("Recording stopped with error: %1").arg(translateBackendMessage(QString::fromStdString(status.error)));break;
        }
        if(details.started.isValid() && !QString::fromStdString(status.basePath).isEmpty()) {
            const QString base=QString::fromStdString(status.basePath);
            QString path=audio?base:base+QStringLiteral(".sigmf-data.part");
            if(!audio && !QFileInfo::exists(path)) path=base+QStringLiteral(".sigmf-data");
            const QFileInfo file(path);
            const auto seconds=details.elapsedMs/1000;
            const auto elapsed=QStringLiteral("%1:%2:%3").arg(seconds/3600,2,10,QLatin1Char('0')).arg((seconds/60)%60,2,10,QLatin1Char('0')).arg(seconds%60,2,10,QLatin1Char('0'));
            text+=QStringLiteral("\n")+tr("Started: %1").arg(QLocale().toString(details.started,QLocale::ShortFormat));
            text+=QStringLiteral("\n")+tr("Directory: %1").arg(QDir::toNativeSeparators(file.absolutePath()));
            text+=QStringLiteral("\n")+tr("File: %1").arg(file.fileName());
            text+=QStringLiteral("\n")+tr("File size: %1 bytes").arg(QLocale().toString(file.exists()?file.size():0));
            text+=QStringLiteral("\n")+tr("Elapsed: %1").arg(elapsed);
            text+=QStringLiteral("\n")+tr("Format: %1").arg(details.format);
        }
        if(!details.error.isEmpty() && status.phase!=RecordingPhase::Failed) text+=QStringLiteral("\n")+tr("Error: %1").arg(details.error);
        if(!audio && (status.rtlTimestampWorkaround || (state.active && state.rtlTimestampWorkaround)))
            text+=QStringLiteral("\n")+tr("Possible SoapyRTLSDR timestamp bug: compatibility correction is active. Timestamp-only loss detection is not conclusive.");
        setDisplayText(audio?audioRecordingStatusLabel_:recordingStatusLabel_,text);
    };
    updateDetails(true,audioRec,audioDetails_,audioRecordingIndicator_);
    updateDetails(false,rec,iqDetails_,iqRecordingIndicator_);
}
}
