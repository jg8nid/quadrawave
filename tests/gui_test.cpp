// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "bookmarks.hpp"
#include "band_plan.hpp"
#include "button_text_layout.hpp"
#include "adaptive_flow_layout.hpp"
#include "demod_bandwidth.hpp"
#include "data_transfer.hpp"
#include "ui_language.hpp"
#include "am_demod.hpp"
#include "ecss_demod.hpp"
#include "cw_demod.hpp"
#include "ssb_demod.hpp"
#include "fm_demod.hpp"
#include "spectrum_widget.hpp"
#include "waterfall_widget.hpp"
#include <QAction>
#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QCheckBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QPushButton>
#include <QProgressBar>
#include <QPointer>
#include <QToolButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QSlider>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QStyleOptionComboBox>
#include <QStatusBar>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QInputDialog>
#include <QContextMenuEvent>
#include <QTranslator>
#include <QDir>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QDialog>
#include <QDockWidget>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QTextEdit>
#include <QTextDocument>
#include <QtEndian>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTreeWidget>
#include <QHeaderView>
#include <QTest>
#include <tuple>
#include <limits>
#include <numbers>
#include <bit>
#include <cmath>
#include <thread>

struct AutoSamplingState {
    std::atomic<bool> direct{true};
    std::atomic<double> center{23950000};
    std::atomic<int> starts{0};
    std::atomic<bool> present{true};
    bool identifiable=false;
};
class AutoSamplingTestBackend final : public qw::Backend {
    std::shared_ptr<AutoSamplingState> state_;
public:
    explicit AutoSamplingTestBackend(std::shared_ptr<AutoSamplingState> state):state_(std::move(state)) {}
    std::vector<qw::DeviceInfo> scan() override {
        if(!state_->present.load())return {};
        return {{"Automatic sampling test",state_->identifiable?"test:unique":""}};
    }
    void open(std::size_t) override {}
    void close() override {}
    void selectChannel(std::size_t) override {}
    qw::Snapshot snapshot() override {
        qw::Snapshot s;s.deviceName="Automatic sampling test";s.channelCount=1;
        s.tuning.centerHz=state_->center.load();s.tuning.sampleRateHz=1000000;s.tuning.bandwidthHz=1000000;
        s.tuning.centerRanges={{0,200000000,0}};return s;
    }
    void write(const std::string&,const std::string&) override {throw std::logic_error("Not supported");}
    void refreshLiveSettings(qw::Snapshot&) override {}
    void setCenterFrequency(double hz) override {state_->center=hz;}
    void setCenterForReceive(double center,double receive) override {state_->center=center;state_->direct=receive<24000000;}
    bool receiveModeNeedsRetune(double hz) const override {return state_->direct.load()!=(hz<24000000);}
    qw::TuningCapabilities tuningCapabilitiesForReceive(const qw::TuningCapabilities& caps,double hz) const override {
        auto result=caps;if(hz>=24000000)result.centerRanges={{24000000,200000000,0}};return result;
    }
    void startStream() override {++state_->starts;}
    qw::ReadResult readStream(std::span<qw::IqSample> samples) override {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        const auto count=std::min<std::size_t>(samples.size(),1024);
        std::fill_n(samples.begin(),count,qw::IqSample{0.1f,0});return {qw::ReadKind::Samples,count};
    }
    void stopStream() override {}
};

// Models a stationary RF carrier: its IQ frequency changes when the tuner retunes.
class FixedCarrierBackend final : public qw::Backend {
    double center_=100000000, phase_=0;
public:
    static constexpr double station=100000000, rate=256000;
    std::vector<qw::DeviceInfo> scan() override { return {{"Fixed carrier", ""}}; }
    void open(std::size_t) override {}
    void close() override {}
    void selectChannel(std::size_t) override {}
    qw::Snapshot snapshot() override {
        qw::Snapshot s;s.deviceName="Fixed carrier";s.channelCount=1;
        s.tuning.centerHz=center_;s.tuning.sampleRateHz=rate;s.tuning.centerRanges={{100000,200000000,0}};return s;
    }
    void write(const std::string&,const std::string&) override {}
    void refreshLiveSettings(qw::Snapshot&) override {}
    void setCenterFrequency(double hz) override {center_=hz;}
    void startStream() override {phase_=0;}
    void stopStream() override {}
    qw::ReadResult readStream(std::span<qw::IqSample> samples) override {
        constexpr std::size_t count=1024;
        const double step=2*std::numbers::pi*(station-center_+5)/rate;
        for(std::size_t i=0;i<count;++i) {
            samples[i]=std::polar(0.25f,static_cast<float>(phase_));
            phase_=std::remainder(phase_+step,2*std::numbers::pi);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
        return {qw::ReadKind::Samples,count};
    }
};

// Reconstructed smoke tests. The older Git version is retained in tests/legacy;
// it describes an earlier GUI and must be updated before it can be run again.
class GuiTest : public QObject {
    Q_OBJECT
    QTemporaryDir config_;
private slots:
    void initTestCase() {
        QVERIFY(config_.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("QuadrawaveTest"));
        QCoreApplication::setApplicationName(QStringLiteral("QuadrawaveTest"));
        QCoreApplication::setApplicationVersion(QStringLiteral("test-version"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,config_.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,config_.path()+QStringLiteral("/system"));
    }
    void init() {QSettings settings;settings.clear();settings.sync();}
    void recordingDetailsAndDefaultDirectories() {
        qw::MainWindow window;window.show();
        for(const auto* name:{"iqRecordingDirectory","audioRecordingDirectory"}) {
            auto* text=window.findChild<QTextEdit*>(name);QVERIFY(text);
            QCOMPARE(text->toPlainText(),QDir::toNativeSeparators(QDir::homePath()));
        }
        auto* mainStart=window.findChild<QPushButton*>("startRecordingButton");
        auto* mainStop=window.findChild<QPushButton*>("stopRecordingButton");
        auto* start=window.findChild<QPushButton*>("detailStartIqRecording");
        auto* stop=window.findChild<QPushButton*>("detailStopIqRecording");
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        QVERIFY(mainStart&&mainStop&&start&&stop&&scan&&open);
        QCOMPARE(start->isEnabled(),mainStart->isEnabled());QCOMPARE(stop->isEnabled(),mainStop->isEnabled());
        // Use a temporary directory rather than writing test recordings to the home directory.
        QTemporaryDir dir;QVERIFY(dir.isValid());
        QSettings().setValue(QStringLiteral("sigmf/directory"),dir.path());
        QSettings().setValue(QStringLiteral("audioRecording/directory"),dir.path());
        // The directory is loaded at construction; exercise the buttons in a new window.
        qw::MainWindow recorder;recorder.show();
        scan=recorder.findChild<QPushButton*>("scanButton");open=recorder.findChild<QPushButton*>("openButton");
        start=recorder.findChild<QPushButton*>("detailStartIqRecording");stop=recorder.findChild<QPushButton*>("detailStopIqRecording");
        mainStart=recorder.findChild<QPushButton*>("startRecordingButton");mainStop=recorder.findChild<QPushButton*>("stopRecordingButton");
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();
        QTRY_VERIFY(start->isEnabled());QCOMPARE(start->isEnabled(),mainStart->isEnabled());
        start->click();QTRY_VERIFY(stop->isEnabled());QCOMPARE(stop->isEnabled(),mainStop->isEnabled());
        auto* dialog=recorder.findChild<QDialog*>("iqRecordingDetails");QVERIFY(dialog);dialog->close();
        QVERIFY(mainStop->isEnabled());mainStop->click();QTRY_VERIFY(start->isEnabled());
        auto* demod=recorder.findChild<QPushButton*>("startDemodButton");
        auto* sink=recorder.findChild<QComboBox*>("audioSink");
        auto* audioStart=recorder.findChild<QPushButton*>("detailStartAudioRecording");
        auto* audioStop=recorder.findChild<QPushButton*>("detailStopAudioRecording");
        auto* audioMainStop=recorder.findChild<QPushButton*>("stopAudioRecordingButton");
        QVERIFY(demod&&sink&&audioStart&&audioStop&&audioMainStop);sink->setCurrentIndex(sink->findData("null"));
        QTRY_VERIFY(demod->isEnabled());demod->click();QTRY_VERIFY(audioStart->isEnabled());
        audioStart->click();QTRY_VERIFY(audioStop->isEnabled());QCOMPARE(audioStop->isEnabled(),audioMainStop->isEnabled());
        recorder.findChild<QDialog*>("audioRecordingDetails")->close();QVERIFY(audioMainStop->isEnabled());
        audioStop->click();QTRY_VERIFY(audioStart->isEnabled());
    }
    void sigmfAutomaticRepeat() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto base=dir.filePath(QStringLiteral("loop"));
        QFile meta(base+QStringLiteral(".sigmf-meta"));QVERIFY(meta.open(QIODevice::WriteOnly));
        meta.write(R"({"global":{"core:datatype":"ci8","core:sample_rate":48000},"captures":[{"core:sample_start":0,"core:frequency":7100000}]})");meta.close();
        QFile data(base+QStringLiteral(".sigmf-data"));QVERIFY(data.open(QIODevice::WriteOnly));
        QCOMPARE(data.write(QByteArray(48000,'\0')),qint64(48000));data.close();
        std::optional<qw::Reply> reply;QObject receiver;
        qw::DeviceWorker worker([&](qw::Reply result) {QMetaObject::invokeMethod(&receiver,[&reply,result=std::move(result)]() mutable {reply=std::move(result);},Qt::QueuedConnection);});
        worker.setPlaybackRepeat(true);
        worker.submit({qw::Operation::OpenSigmf,0,{},(base+QStringLiteral(".sigmf-meta")).toStdString()});
        QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        reply.reset();qw::Command start{qw::Operation::StartDemod,0,{},"null"};start.mode=qw::DemodMode::AM;start.bandwidthHz=10000;
        worker.submit(start);QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        QTRY_VERIFY(worker.streamStatus().demod.active);
        reply.reset();worker.submit({qw::Operation::StartAudioRecording,0,{},dir.path().toStdString()});
        QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        QTest::qWait(1300);QVERIFY(worker.streamStatus().active);QVERIFY(worker.streamStatus().demodRequested);QVERIFY(!worker.streamStatus().playbackEnded);
        QCOMPARE(worker.streamStatus().audioRecording.phase,qw::RecordingPhase::Recording);
        worker.setPlaybackRepeat(false);QTRY_VERIFY_WITH_TIMEOUT(worker.streamStatus().playbackEnded,3000);
        QCOMPARE(worker.streamStatus().received,std::uint64_t(24000));
        QCOMPARE(worker.streamStatus().audioRecording.phase,qw::RecordingPhase::Completed);
    }
    void backendErrorTranslations() {
        const QString source = QStringLiteral("No DC-free offset fits the IQ band and receiver tuning range");
        const QString vendor = QStringLiteral("vendor driver: opaque failure 42");
        QCOMPARE(qw::translateBackendMessage(source), source);
        const auto directory = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for (const auto* language : {"ja", "de", "fr"}) {
            QTranslator translator;
            if (!translator.load(QDir(directory).filePath(QStringLiteral("quadrawave_") + QLatin1String(language) + QStringLiteral(".qm")))) continue;
            const auto translated = translator.translate("BackendErrors", source.toUtf8().constData());
            QVERIFY2(!translated.isEmpty() && translated != source, language);
            QCoreApplication::installTranslator(&translator);
            const auto actual = qw::translateBackendMessage(source);
            const auto unknown = qw::translateBackendMessage(vendor);
            const auto combined = qw::translateBackendMessage(QStringLiteral("IQ offset not applied: ") + source + QLatin1Char('\n') + vendor);
            QCoreApplication::removeTranslator(&translator);
            QCOMPARE(actual, translated);
            QCOMPARE(unknown, vendor);
            QVERIFY2(combined.contains(translated), language);
            QVERIFY2(combined.endsWith(vendor), language);
            QVERIFY2(!combined.startsWith(QStringLiteral("IQ offset not applied")), language);
        }
    }
    void controls() {
        qw::MainWindow window;
        const auto menus=window.menuBar()->actions();
        QVERIFY(menus.size()>=6);
        QCOMPARE(menus[0]->text(),QStringLiteral("&File"));
        QCOMPARE(menus[1]->text(),QStringLiteral("&View"));
        QCOMPARE(menus[2]->text(),QStringLiteral("&Bookmarks"));
        QCOMPARE(menus[3]->text(),QStringLiteral("&Remote control"));
        QCOMPARE(menus[4]->text(),QStringLiteral("&Language"));
        QCOMPARE(menus[5]->text(),QStringLiteral("&Help"));
        auto* about=window.findChild<QAction*>("aboutQuadrawaveAction");
        QVERIFY(about && window.findChild<QAction*>("aboutQtAction"));
        about->trigger();
        auto* aboutDialog=window.findChild<QMessageBox*>("aboutQuadrawaveDialog");
        QVERIFY(aboutDialog);
        QVERIFY(aboutDialog->text().contains(QStringLiteral("test-version")));
        QVERIFY(aboutDialog->text().contains(QStringLiteral("https://github.com/jg8nid/quadrawave")));
        aboutDialog->accept();
        auto* side=window.findChild<QComboBox*>("ecssSideband");
        auto* mode=window.findChild<QComboBox*>("iqOffsetMode");
        auto* apply=window.findChild<QPushButton*>("centerOnReceiveButton");
        QVERIFY(side&&mode&&apply);QCOMPARE(side->count(),3);
        QCOMPARE(side->itemText(0),QStringLiteral("DSB"));QCOMPARE(side->itemText(1),QStringLiteral("USB"));QCOMPARE(side->itemText(2),QStringLiteral("LSB"));
        QCOMPARE(mode->currentData().toInt(),static_cast<int>(qw::OffsetMode::Auto));
        QCOMPARE(apply->text(),QStringLiteral("Apply IQ frequency offset"));
        mode->setCurrentIndex(mode->findData(static_cast<int>(qw::OffsetMode::Auto)));
        QCOMPARE(apply->text(),QStringLiteral("Apply IQ frequency offset"));
        mode->setCurrentIndex(mode->findData(static_cast<int>(qw::OffsetMode::Off)));
        QCOMPARE(apply->text(),QStringLiteral("Clear frequency offset"));
        for(const auto* name:{"exportSettings","exportBookmarks","exportBands","importSettings","importBookmarks","importBands"})QVERIFY(window.findChild<QAction*>(name));
    }
    void iqOffsetDefaultAndPersistence() {
        const auto key=QStringLiteral("tuning/offsetMode");
        for(const auto mode:{qw::OffsetMode::Off,qw::OffsetMode::Auto,qw::OffsetMode::Fixed}) {
            QSettings().setValue(key,static_cast<int>(mode));
            qw::MainWindow window;
            auto* combo=window.findChild<QComboBox*>("iqOffsetMode");QVERIFY(combo);
            QCOMPARE(combo->currentData().toInt(),static_cast<int>(mode));
        }
        QSettings().remove(key);
        qw::MainWindow window;
        auto* combo=window.findChild<QComboBox*>("iqOffsetMode");QVERIFY(combo);
        QCOMPARE(combo->currentData().toInt(),static_cast<int>(qw::OffsetMode::Auto));
    }
    void hamlibSsbHighCut() {
        QSettings().setValue(QStringLiteral("rigctl/port"),0);
        QSettings().setValue(QStringLiteral("tuning/offsetMode"),static_cast<int>(qw::OffsetMode::Off));
        QSettings().setValue(QStringLiteral("audio/sink"),QStringLiteral("null"));
        qw::MainWindow window;window.show();
        auto* action=window.findChild<QAction*>("rigControlAction");QVERIFY(action);action->setChecked(true);
        auto* listener=window.findChild<QTcpServer*>("rigControlListener");QVERIFY(listener);QVERIFY(listener->isListening());
        QTcpSocket socket;socket.connectToHost(QHostAddress::LocalHost,listener->serverPort());
        QTRY_COMPARE(socket.state(),QAbstractSocket::ConnectedState);
        const auto send=[&](const char* command){socket.write(command);socket.flush();};
        auto* low=window.findChild<QSpinBox*>("ssbLowCut");auto* high=window.findChild<QSpinBox*>("ssbHighCut");QVERIFY(low&&high);
        low->setValue(300);
        send("M USB 0\n");QTRY_VERIFY(socket.canReadLine());QCOMPARE(socket.readLine(),QByteArray("RPRT 0\n"));
        QCOMPARE(low->value(),50);QCOMPARE(high->value(),3000);
        low->setValue(300);
        send("M USB 3000\n");QTRY_VERIFY(socket.canReadLine());QCOMPARE(socket.readLine(),QByteArray("RPRT 0\n"));
        QCOMPARE(low->value(),50);QCOMPARE(high->value(),3000);
        send("m\n");QTRY_VERIFY(socket.canReadLine());QCOMPARE(socket.readLine(),QByteArray("USB\n"));
        QTRY_VERIFY(socket.canReadLine());QCOMPARE(socket.readLine(),QByteArray("3000\n"));
        send("M USB 1500\n");QTRY_VERIFY(socket.canReadLine());QCOMPARE(socket.readLine(),QByteArray("RPRT -1\n"));
        QCOMPARE(low->value(),50);QCOMPARE(high->value(),3000);
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* attach=window.findChild<QPushButton*>("openButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        QVERIFY(scan&&attach&&start&&stop);QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(attach->isEnabled());attach->click();QTRY_VERIFY(start->isEnabled());
        start->click();QTRY_VERIFY(stop->isEnabled());
        low->setValue(300);high->setValue(3250);QTest::qWait(600);QTRY_VERIFY(stop->isEnabled());
        QCOMPARE(low->value(),300);QCOMPARE(high->value(),3250);
        send("M USB 3250\n");QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),10000);QCOMPARE(socket.readLine(),QByteArray("RPRT 0\n"));
        QTRY_COMPARE(low->value(),50);QTRY_COMPARE(high->value(),3250);
        send("m\n");QTRY_VERIFY(socket.canReadLine());QCOMPARE(socket.readLine(),QByteArray("USB\n"));
        QTRY_VERIFY(socket.canReadLine());QCOMPARE(socket.readLine(),QByteArray("3250\n"));
        send("M LSB 3000\n");QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),10000);QCOMPARE(socket.readLine(),QByteArray("RPRT 0\n"));
        QTRY_COMPARE(low->value(),50);QTRY_COMPARE(high->value(),3000);
        low->setValue(300);high->setValue(3250);QTest::qWait(600);QTRY_VERIFY(stop->isEnabled());
        QCOMPARE(low->value(),300);QCOMPARE(high->value(),3250);
        send("M LSB -1\n");QTRY_VERIFY(socket.canReadLine());QCOMPARE(socket.readLine(),QByteArray("RPRT 0\n"));
        QCOMPARE(low->value(),300);QCOMPARE(high->value(),3250);
        send("M LSB 0\n");QTRY_VERIFY_WITH_TIMEOUT(socket.canReadLine(),10000);QCOMPARE(socket.readLine(),QByteArray("RPRT 0\n"));
        QTRY_COMPARE(low->value(),50);QTRY_COMPARE(high->value(),3000);
    }
    void sidebandButtonsAndBandwidth() {
        QSettings().setValue(QStringLiteral("audio/sink"),QStringLiteral("null"));
        qw::MainWindow window;window.resize(1280,960);window.show();
        auto* ecss=window.findChild<QPushButton*>("modeEcss");auto* ssb=window.findChild<QPushButton*>("modeSsb");auto* cw=window.findChild<QPushButton*>("modeCw");
        auto* dsb=window.findChild<QPushButton*>("ecssDSBButton");auto* ecssUsb=window.findChild<QPushButton*>("ecssUSBButton");auto* ecssLsb=window.findChild<QPushButton*>("ecssLSBButton");
        auto* usb=window.findChild<QPushButton*>("ssbUsbButton");auto* lsb=window.findChild<QPushButton*>("ssbLsbButton");
        auto* side=window.findChild<QComboBox*>("ecssSideband");auto* variant=window.findChild<QComboBox*>("ssbVariant");
        auto* low=window.findChild<QSpinBox*>("ssbLowCut");auto* high=window.findChild<QSpinBox*>("ssbHighCut");auto* cwWidth=window.findChild<QSpinBox*>("cwBandwidth");
        auto* timer=window.findChild<QTimer*>("demodBandwidthApplyTimer");auto* spectrum=window.findChild<qw::SpectrumWidget*>("spectrumWidget");
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* attach=window.findChild<QPushButton*>("openButton");auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* status=window.findChild<QLabel*>("demodStatus");
        QVERIFY(ecss&&ssb&&cw&&dsb&&ecssUsb&&ecssLsb&&usb&&lsb&&side&&variant&&low&&high&&cwWidth&&timer&&spectrum&&scan&&attach&&start&&stop&&status);
        QVERIFY(!side->isVisible()&&!variant->isVisible());
        ecss->click();QVERIFY(dsb->isVisible()&&ecssUsb->isVisible()&&ecssLsb->isVisible());QVERIFY(dsb->isChecked());
        QTRY_VERIFY(ecssLsb->x()<ecssUsb->x() && ecssUsb->x()<dsb->x());
        ecssLsb->click();QVERIFY(ecssLsb->isChecked());QCOMPARE(side->currentData().toInt(),static_cast<int>(qw::EcssSideband::Lower));
        side->setCurrentIndex(side->findData(static_cast<int>(qw::EcssSideband::Upper)));QVERIFY(ecssUsb->isChecked());
        ssb->click();QVERIFY(usb->isVisible()&&lsb->isVisible());QVERIFY(usb->isChecked());
        QTRY_VERIFY(lsb->x()<usb->x());
        lsb->click();QVERIFY(lsb->isChecked());QCOMPARE(variant->currentData().toInt(),static_cast<int>(qw::DemodMode::LSB));
        usb->click();QVERIFY(usb->isChecked());
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(attach->isEnabled());attach->click();QTRY_VERIFY(start->isEnabled());
        start->click();QTRY_VERIFY(stop->isEnabled());QTRY_VERIFY(status->text().startsWith(QStringLiteral("USB ·")));
        high->setValue(3200);QVERIFY(timer->isActive());timer->stop();QVERIFY(QMetaObject::invokeMethod(timer,"timeout",Qt::DirectConnection));
        QVERIFY(high->isEnabled()&&low->isEnabled());low->setValue(200);high->setValue(3500);
        QTRY_VERIFY_WITH_TIMEOUT(spectrum->receivePassband() && std::abs(spectrum->receivePassband()->second-spectrum->receivePassband()->first-3300)<0.1,10000);
        QCOMPARE(low->value(),200);QCOMPARE(high->value(),3500);
        auto* highEdit=high->findChild<QLineEdit*>();QVERIFY(highEdit);window.activateWindow();QTRY_COMPARE(QApplication::activeWindow(),static_cast<QWidget*>(&window));highEdit->setFocus();QVERIFY(highEdit->hasFocus());highEdit->selectAll();QTest::keyClicks(highEdit,"3450");
        QTRY_VERIFY_WITH_TIMEOUT(spectrum->receivePassband() && std::abs(spectrum->receivePassband()->second-spectrum->receivePassband()->first-3250)<0.1,10000);
        QCOMPARE(high->value(),3450);QVERIFY(highEdit->hasFocus());
        QTRY_VERIFY(cw->isEnabled());cw->click();QTRY_VERIFY(status->text().startsWith(QStringLiteral("CW ·")));QTRY_VERIFY(stop->isEnabled());
        cwWidth->setValue(450);QVERIFY(timer->isActive());timer->stop();QVERIFY(QMetaObject::invokeMethod(timer,"timeout",Qt::DirectConnection));
        QVERIFY(cwWidth->isEnabled());cwWidth->setValue(750);
        QTRY_VERIFY_WITH_TIMEOUT(spectrum->receivePassband() && std::abs(spectrum->receivePassband()->second-spectrum->receivePassband()->first-750)<0.1,10000);
        QCOMPARE(cwWidth->value(),750);
        QTRY_VERIFY(ecss->isEnabled());ecss->click();QTRY_VERIFY(status->text().startsWith(QStringLiteral("ECSS ·")));
        QTRY_VERIFY(ecssLsb->isEnabled());ecssLsb->click();QTRY_VERIFY(status->text().startsWith(QStringLiteral("ECSS · LSB ·")));
        QVERIFY(ecssLsb->isChecked());
        QTRY_VERIFY(stop->isEnabled());stop->click();QTRY_VERIFY(start->isEnabled());
    }
    void deviceSettingsWindow() {
        qw::MainWindow window;window.show();
        auto* action=window.findChild<QAction*>("deviceSettingsAction");
        auto* dock=window.findChild<QDockWidget*>("deviceSettingsDock");
        QVERIFY(action&&dock);QVERIFY(action->isCheckable());QVERIFY(action->icon().isNull());
        QCOMPARE(action->shortcut(),QKeySequence(QStringLiteral("Ctrl+D")));QVERIFY(!dock->isVisible());
        action->trigger();QTRY_VERIFY(dock->isVisible());QVERIFY(action->isChecked());
        action->trigger();QTRY_VERIFY(!dock->isVisible());QVERIFY(!action->isChecked());
        action->trigger();QTRY_VERIFY(dock->isVisible());dock->showMinimized();QTRY_VERIFY(dock->isMinimized());
        action->trigger();QTRY_VERIFY(!dock->isMinimized());QVERIFY(dock->isVisible());QVERIFY(action->isChecked());
        dock->showMinimized();QTRY_VERIFY(dock->isMinimized());dock->close();QVERIFY(!dock->isVisible());QVERIFY(!action->isChecked());
        window.activateWindow();QTRY_COMPARE(QApplication::activeWindow(),static_cast<QWidget*>(&window));
        QTest::keyClick(&window,Qt::Key_D,Qt::ControlModifier);QTRY_VERIFY(dock->isVisible());
        dock->activateWindow();QTRY_COMPARE(QApplication::activeWindow(),static_cast<QWidget*>(dock));
        QTest::keyClick(dock,Qt::Key_D,Qt::ControlModifier);QTRY_VERIFY(!dock->isVisible());
    }
    void diagnosticsWindow() {
        qw::MainWindow window;window.resize(1280,960);window.show();
        auto* action=window.findChild<QAction*>("showDiagnostics");auto* dialog=window.findChild<QDialog*>("diagnosticsWindow");
        auto* waterfall=window.findChild<qw::WaterfallWidget*>("waterfallWidget");
        auto* status=window.findChild<QLabel*>("iqStreamStatus");auto* counters=window.findChild<QLabel*>("iqCounters");
        QVERIFY(action&&dialog&&waterfall&&status&&counters);QVERIFY(!action->isCheckable());QVERIFY(!dialog->isModal());
        QCoreApplication::processEvents();const int height=waterfall->height();QVERIFY(!dialog->isVisible());
        action->trigger();QTRY_VERIFY(dialog->isVisible());QCoreApplication::processEvents();
        QCOMPARE(waterfall->height(),height);QVERIFY(window.isEnabled());
        action->trigger();QVERIFY(dialog->isVisible());dialog->close();QVERIFY(!dialog->isVisible());
        action->trigger();QTRY_VERIFY(dialog->isVisible());
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* detach=window.findChild<QPushButton*>("closeButton");QVERIFY(scan&&open&&detach);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();
        QTRY_VERIFY(status->text().contains(QStringLiteral("Receiving")));dialog->close();
        QTest::qWait(300);QVERIFY(detach->isEnabled());QVERIFY(status->text().contains(QStringLiteral("Receiving")));
    }
    void adaptiveControlRows() {
        QWidget panel;auto* flow=new qw::AdaptiveFlowLayout(&panel);
        auto* first=new QPushButton(QStringLiteral("One"),&panel);
        auto* second=new QPushButton(QStringLiteral("Two"),&panel);
        auto* third=new QPushButton(QStringLiteral("Three"),&panel);
        flow->addWidget(first);flow->addWidget(second);flow->addWidget(third);
        panel.resize(500,200);panel.show();QCoreApplication::processEvents();
        QCOMPARE(first->y(),third->y());
        const int wideHeight=flow->heightForWidth(500);
        second->setText(QStringLiteral("A much longer translated button label"));
        panel.resize(240,200);QCoreApplication::processEvents();
        QVERIFY(flow->heightForWidth(240)>wideHeight);
        QVERIFY(third->y()>first->y());
        for(auto* button:{first,second,third}) {
            QVERIFY(button->geometry().right()<panel.width());
            QVERIFY(button->width()>=button->minimumSizeHint().width());
        }
        third->hide();QCoreApplication::processEvents();
        const int hiddenHeight=flow->heightForWidth(240);
        third->show();QCoreApplication::processEvents();
        QVERIFY(flow->heightForWidth(240)>hiddenHeight);
        panel.resize(700,200);QCoreApplication::processEvents();QCOMPARE(first->y(),third->y());

        qw::MainWindow window;window.resize(1280,960);window.show();
        auto* start=window.findChild<QPushButton*>("startRecordingButton");
        auto* stop=window.findChild<QPushButton*>("stopRecordingButton");
        auto* details=window.findChild<QPushButton*>("iqRecordingDetailsButton");
        QVERIFY(start&&stop&&details);auto* group=start->parentWidget();
        QVERIFY(dynamic_cast<qw::AdaptiveFlowLayout*>(group->layout()));
        start->setText(QStringLiteral("Start a recording with an unusually long translated label"));
        QTRY_VERIFY_WITH_TIMEOUT(details->y()>start->y(),2000);
        for(auto* button:{start,stop,details}) {
            QVERIFY(button->geometry().bottom()<group->height());
            QVERIFY(button->geometry().right()<group->width());
        }
        auto* fftOptions=window.findChild<QFormLayout*>("demodWindowOptions");
        auto* fftDc=window.findChild<QCheckBox*>("demodFftWindowDc");
        QVERIFY(fftOptions&&fftDc);
        fftDc->setText(QStringLiteral("Remove a particularly long translated DC component"));
        fftOptions->invalidate();
        QVERIFY(fftOptions->hasHeightForWidth());
        QVERIFY(fftOptions->heightForWidth(500)>fftOptions->heightForWidth(1100));
    }
    void demodFftOptionsFit() {
        const auto directory=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for(const auto* language:{"en","ja","de","fr"}) {
            QSettings().setValue(QStringLiteral("demodFft/visible"),true);
            QTranslator translator;
            if(QString::fromLatin1(language)!=QStringLiteral("en")) {
                QVERIFY2(translator.load(QDir(directory).filePath(QStringLiteral("quadrawave_")+QLatin1String(language)+QStringLiteral(".qm"))),language);
                QCoreApplication::installTranslator(&translator);
            }
            {
                qw::MainWindow window;window.resize(1280,960);window.show();
                auto* split=window.findChild<QSplitter*>("receiverSplit");auto* scroll=window.findChild<QScrollArea*>("receiverControls");
                auto* options=window.findChild<QWidget*>("demodFftOptions");auto* dc=window.findChild<QCheckBox*>("demodFftDc");
                auto* limit=window.findChild<QComboBox*>("demodFftLimit");auto* wfm=window.findChild<QPushButton*>("modeWfm");auto* am=window.findChild<QPushButton*>("modeAm");
                QVERIFY(split&&scroll&&options&&dc&&limit&&wfm&&am);split->setSizes({950,300});wfm->click();
                QTRY_VERIFY_WITH_TIMEOUT(dc->isVisible()&&limit->isVisible(),2000);
                QTRY_COMPARE_WITH_TIMEOUT(scroll->horizontalScrollBar()->maximum(),0,2000);
                QTRY_VERIFY_WITH_TIMEOUT(dc->width()>=dc->sizeHint().width() && limit->width()>=limit->minimumSizeHint().width(),2000);
                QTRY_VERIFY_WITH_TIMEOUT(dc->geometry().bottom()<options->height() && limit->geometry().bottom()<options->height(),2000);
                window.resize(1600,960);split->setSizes({1100,500});
                QTRY_VERIFY_WITH_TIMEOUT(std::abs(dc->geometry().center().y()-limit->geometry().center().y())<=1,2000);
                am->click();QTRY_VERIFY_WITH_TIMEOUT(!limit->isVisible()&&dc->isVisible(),2000);
            }
            if(QString::fromLatin1(language)!=QStringLiteral("en"))QCoreApplication::removeTranslator(&translator);
        }
    }
    void demodFftControls() {
        QSettings settings;settings.setValue(QStringLiteral("demodFft/visible"),false);
        settings.setValue(QStringLiteral("audio/sink"),QStringLiteral("null"));
        qw::MainWindow window;window.resize(1280,960);window.show();
        auto* toggle=window.findChild<QToolButton*>("demodFftToggle");auto* panel=window.findChild<QWidget*>("demodFftPanel");
        auto* graph=window.findChild<QWidget*>("demodFftPlot");auto* dc=window.findChild<QCheckBox*>("demodFftDc");
        auto* limit=window.findChild<QComboBox*>("demodFftLimit");QVERIFY(toggle&&panel&&graph&&dc&&limit);
        QVERIFY(!toggle->isChecked());QVERIFY(!panel->isVisible());QVERIFY(!dc->isChecked());
        toggle->click();QTRY_VERIFY(panel->isVisible());dc->setChecked(true);QVERIFY(QSettings().value(QStringLiteral("demodFft/removeDc")).toBool());
        auto* wfm=window.findChild<QPushButton*>("modeWfm");auto* am=window.findChild<QPushButton*>("modeAm");QVERIFY(wfm&&am);
        wfm->click();QTRY_VERIFY(limit->isVisible());QCOMPARE(limit->currentData().toInt(),16000);QVERIFY(limit->findData(60000)>=0);
        am->click();QTRY_VERIFY(!limit->isVisible());
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(start->isEnabled());start->click();
        QTRY_VERIFY(stop->isEnabled());QTRY_VERIFY_WITH_TIMEOUT(graph->property("spectrumReady").toBool(),10000);
        toggle->click();QVERIFY(!panel->isVisible());QVERIFY(stop->isEnabled());
        toggle->click();QTRY_VERIFY_WITH_TIMEOUT(graph->property("spectrumReady").toBool(),10000);
        stop->click();QTRY_VERIFY(start->isEnabled());QTRY_VERIFY(!graph->property("spectrumReady").toBool());
    }
    void demodSpectrumWindow() {
        QSettings settings;settings.setValue(QStringLiteral("demodFft/visible"),false);
        settings.setValue(QStringLiteral("audio/sink"),QStringLiteral("null"));
        qw::MainWindow window;window.show();
        auto* action=window.findChild<QAction*>("demodSpectrumWindowAction");
        auto* dialog=window.findChild<QDialog*>("demodSpectrumWindow");
        auto* wide=window.findChild<QWidget*>("demodFftWindowPlot");auto* pane=window.findChild<QWidget*>("demodFftPlot");
        auto* toggle=window.findChild<QToolButton*>("demodFftToggle");auto* panel=window.findChild<QWidget*>("demodFftPanel");
        auto* dc=window.findChild<QCheckBox*>("demodFftDc");auto* wideDc=window.findChild<QCheckBox*>("demodFftWindowDc");
        auto* limit=window.findChild<QComboBox*>("demodFftWindowLimit");
        QVERIFY(action&&dialog&&wide&&pane&&toggle&&panel&&dc&&wideDc&&limit);
        QCOMPARE(limit->currentData().toInt(),0);
        QVERIFY(action->isCheckable());QCOMPARE(action->shortcut(),QKeySequence(QStringLiteral("Ctrl+F")));
        QVERIFY(!dialog->isVisible() && !panel->isVisible());action->trigger();QTRY_VERIFY(dialog->isVisible());QVERIFY(!panel->isVisible());
        QTRY_COMPARE(wide->property("displayMaxHz").toDouble(),qw::afRate/2.0);
        const int cursorX=42+(wide->width()-50)/2;
        const auto moveCursor=[wide](const QPoint& point) {
            QMouseEvent event(QEvent::MouseMove,QPointF(point),QPointF(wide->mapToGlobal(point)),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(wide,&event);
        };
        moveCursor(QPoint(cursorX,wide->height()/2));
        const double ratio=static_cast<double>(cursorX-42)/(wide->width()-50);
        QTRY_VERIFY(wide->property("cursorFrequencyHz").isValid());
        QVERIFY(std::abs(wide->property("cursorFrequencyHz").toDouble()-ratio*qw::afRate/2.0)<0.01);
        limit->setCurrentIndex(limit->findData(3000));
        QTRY_VERIFY(std::abs(wide->property("cursorFrequencyHz").toDouble()-ratio*3000)<0.01);
        moveCursor(QPoint(5,5));QTRY_VERIFY(!wide->property("cursorFrequencyHz").isValid());
        moveCursor(QPoint(cursorX,wide->height()/2));QTRY_VERIFY(wide->property("cursorFrequencyHz").isValid());
        QEvent leave(QEvent::Leave);QApplication::sendEvent(wide,&leave);QVERIFY(!wide->property("cursorFrequencyHz").isValid());
        limit->setCurrentIndex(limit->findData(0));QTRY_COMPARE(wide->property("displayMaxHz").toDouble(),qw::afRate/2.0);
        wideDc->setChecked(true);QVERIFY(dc->isChecked());dc->setChecked(false);QVERIFY(!wideDc->isChecked());
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* attach=window.findChild<QPushButton*>("openButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* cw=window.findChild<QPushButton*>("modeCw");QVERIFY(scan&&attach&&start&&stop&&cw);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(attach->isEnabled());attach->click();
        QTRY_VERIFY(start->isEnabled());cw->click();start->click();QTRY_VERIFY(stop->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(wide->property("spectrumReady").toBool(),10000);
        QCOMPARE(wide->property("displayMaxHz").toDouble(),qw::afRate/2.0);
        QVERIFY(wide->property("fftAvailableHz").toDouble()>0);
        QVERIFY(wide->property("fftAvailableHz").toDouble()<wide->property("displayMaxHz").toDouble());
        moveCursor(QPoint(42+3*(wide->width()-50)/4,wide->height()/2));
        QTRY_VERIFY(wide->property("cursorFrequencyHz").toDouble()>wide->property("fftAvailableHz").toDouble());
        for(int hz:{3000,6000,12000}) {
            const int index=limit->findData(hz);QVERIFY(index>=0);limit->setCurrentIndex(index);
            QTRY_COMPARE(wide->property("displayMaxHz").toDouble(),static_cast<double>(hz));
            QCOMPARE(settings.value(QStringLiteral("demodFftWindow/maxHz")).toInt(),hz);
        }
        limit->setCurrentIndex(limit->findData(0));QTRY_COMPARE(wide->property("displayMaxHz").toDouble(),qw::afRate/2.0);
        toggle->click();QTRY_VERIFY(panel->isVisible());QTRY_VERIFY_WITH_TIMEOUT(pane->property("spectrumReady").toBool(),10000);
        const double paneMax=pane->property("displayMaxHz").toDouble();
        limit->setCurrentIndex(limit->findData(3000));QTRY_COMPARE(wide->property("displayMaxHz").toDouble(),3000.0);
        QCOMPARE(pane->property("displayMaxHz").toDouble(),paneMax);
        toggle->click();QVERIFY(!panel->isVisible());QVERIFY(dialog->isVisible());
        stop->click();QTRY_VERIFY(start->isEnabled());QTRY_VERIFY(!wide->property("spectrumReady").toBool());
        auto* wfm=window.findChild<QPushButton*>("modeWfm");auto* paneLimit=window.findChild<QComboBox*>("demodFftLimit");
        QVERIFY(wfm&&paneLimit);wfm->click();QTRY_COMPARE(limit->currentData().toInt(),16000);
        for(int hz:{16000,24000,60000,100000})QVERIFY(limit->findData(hz)>=0);
        QCOMPARE(limit->count(),4);QCOMPARE(settings.value(QStringLiteral("demodFftWindow/maxHz")).toInt(),3000);
        start->click();QTRY_VERIFY(stop->isEnabled());QTRY_VERIFY_WITH_TIMEOUT(wide->property("spectrumReady").toBool(),10000);
        limit->setCurrentIndex(limit->findData(100000));QTRY_COMPARE(wide->property("displayMaxHz").toDouble(),100000.0);
        QVERIFY(wide->property("fftAvailableHz").toDouble()>=100000.0);
        QCOMPARE(settings.value(QStringLiteral("demodFftWindow/wfmMaxHz")).toInt(),100000);
        toggle->click();QTRY_VERIFY(panel->isVisible());paneLimit->setCurrentIndex(paneLimit->findData(60000));
        QTRY_COMPARE(pane->property("displayMaxHz").toDouble(),60000.0);QCOMPARE(wide->property("displayMaxHz").toDouble(),100000.0);
        toggle->click();QVERIFY(!panel->isVisible());stop->click();QTRY_VERIFY(start->isEnabled());
        cw->click();QTRY_COMPARE(limit->currentData().toInt(),3000);wfm->click();QTRY_COMPARE(limit->currentData().toInt(),100000);
        cw->click();QTRY_COMPARE(limit->currentData().toInt(),3000);
        dialog->close();QTRY_VERIFY(!action->isChecked());QVERIFY(!panel->isVisible());
        action->trigger();QTRY_VERIFY(dialog->isVisible());action->trigger();QTRY_VERIFY(!dialog->isVisible());
        qw::MainWindow restored;auto* restoredLimit=restored.findChild<QComboBox*>("demodFftWindowLimit");
        QVERIFY(restoredLimit);QCOMPARE(restoredLimit->currentData().toInt(),3000);
    }
    void demodSpectrumLimitText() {
        const auto directory=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for(const auto* language:{"en","ja","de","fr"}) {
            QTranslator translator;
            if(QString::fromLatin1(language)!=QStringLiteral("en")) {
                QVERIFY2(translator.load(QDir(directory).filePath(QStringLiteral("quadrawave_")+QLatin1String(language)+QStringLiteral(".qm"))),language);
                QCoreApplication::installTranslator(&translator);
            }
            {
                qw::MainWindow window;window.show();
                auto* action=window.findChild<QAction*>("demodSpectrumWindowAction");auto* limit=window.findChild<QComboBox*>("demodFftWindowLimit");
                auto* wfm=window.findChild<QPushButton*>("modeWfm");auto* am=window.findChild<QPushButton*>("modeAm");
                QVERIFY(action&&limit&&wfm&&am);wfm->click();QTRY_VERIFY(limit->findData(100000)>=0);action->trigger();
                am->click();QTRY_VERIFY(limit->findData(0)>=0);limit->setCurrentIndex(limit->findData(0));
                const auto textFits=[limit] {
                    QStyleOptionComboBox option;option.initFrom(limit);option.rect=limit->rect();option.currentText=limit->currentText();
                    option.editable=limit->isEditable();option.frame=limit->hasFrame();
                    const auto field=limit->style()->subControlRect(QStyle::CC_ComboBox,&option,QStyle::SC_ComboBoxEditField,limit);
                    return field.width()>=limit->fontMetrics().horizontalAdvance(limit->currentText());
                };
                QTRY_VERIFY_WITH_TIMEOUT(textFits(),2000);
                limit->showPopup();QTRY_VERIFY(limit->view()->isVisible());
                int longest=0;for(int i=0;i<limit->count();++i)longest=std::max(longest,limit->fontMetrics().horizontalAdvance(limit->itemText(i)));
                QTRY_VERIFY_WITH_TIMEOUT(limit->view()->viewport()->width()>=longest,2000);limit->hidePopup();
                QFont larger=window.font();larger.setPointSizeF(std::max(12.0,larger.pointSizeF()*1.3));window.setFont(larger);
                QTRY_VERIFY_WITH_TIMEOUT(textFits(),2000);
                limit->showPopup();QTRY_VERIFY(limit->view()->isVisible());
                longest=0;for(int i=0;i<limit->count();++i)longest=std::max(longest,limit->fontMetrics().horizontalAdvance(limit->itemText(i)));
                QTRY_VERIFY_WITH_TIMEOUT(limit->view()->viewport()->width()>=longest,2000);limit->hidePopup();
            }
            if(QString::fromLatin1(language)!=QStringLiteral("en"))QCoreApplication::removeTranslator(&translator);
        }
    }
    void demodFftLevelControls() {
        QSettings().setValue(QStringLiteral("demodFft/visible"),true);
        {
            qw::MainWindow window;window.resize(1280,960);window.show();
            auto* graph=window.findChild<QWidget*>("demodFftPlot");QVERIFY(graph);
            const auto invoke=[&](const char* name,int value) {
                QTimer::singleShot(0,&window,[&,name,value] {
                    auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());QVERIFY(menu);
                    QCOMPARE(menu->actions().at(0)->objectName(),QStringLiteral("demodFftLevelMaximum"));
                    QCOMPARE(menu->actions().at(1)->objectName(),QStringLiteral("demodFftLevelMinimum"));
                    auto* action=menu->findChild<QAction*>(name);QVERIFY(action);
                    if(value!=999)QTimer::singleShot(0,&window,[value]{auto* dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);dialog->setIntValue(value);dialog->accept();});
                    QTest::mouseClick(menu,Qt::LeftButton,Qt::NoModifier,menu->actionGeometry(action).center());
                });
                const QPoint point(2,15);QContextMenuEvent event(QContextMenuEvent::Mouse,point,graph->mapToGlobal(point));QApplication::sendEvent(graph,&event);
            };
            invoke("demodFftLevelMaximum",10);invoke("demodFftLevelMinimum",-90);
            QCOMPARE(graph->property("levelHigh").toInt(),10);QCOMPARE(graph->property("levelLow").toInt(),-90);
        }
        qw::MainWindow window;window.show();auto* graph=window.findChild<QWidget*>("demodFftPlot");QVERIFY(graph);
        QCOMPARE(graph->property("levelHigh").toInt(),10);QCOMPARE(graph->property("levelLow").toInt(),-90);
        QTimer::singleShot(0,&window,[&] {auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());QVERIFY(menu);auto* reset=menu->findChild<QAction*>("demodFftLevelReset");QVERIFY(reset);QTest::mouseClick(menu,Qt::LeftButton,Qt::NoModifier,menu->actionGeometry(reset).center());});
        const QPoint point(2,15);QContextMenuEvent event(QContextMenuEvent::Mouse,point,graph->mapToGlobal(point));QApplication::sendEvent(graph,&event);
        QCOMPARE(graph->property("levelHigh").toInt(),0);QCOMPARE(graph->property("levelLow").toInt(),-120);
    }
    void demodLayoutSizing() {
        QSettings().setValue(QStringLiteral("demodFft/visible"),true);
        qw::MainWindow window;window.resize(1280,1050);window.show();
        auto* group=window.findChild<QGroupBox*>("demodGroup");auto* audio=window.findChild<QGroupBox*>("audioGroup");
        auto* graph=window.findChild<QWidget*>("demodFftPlot");QVERIFY(group&&audio&&graph);
        auto* form=window.findChild<QFormLayout*>("demodForm");auto* mirror=window.findChild<QGroupBox*>("demodWfmSizeMirror");
        QVERIFY(form&&mirror);auto* mirrorForm=qobject_cast<QFormLayout*>(mirror->layout());QVERIFY(mirrorForm);
        auto* agc=window.findChild<QComboBox*>("dspAgc");QVERIFY(agc);
        auto* agcForm=qobject_cast<QFormLayout*>(agc->parentWidget()->layout());QVERIFY(agcForm);
        auto* agcLabel=qobject_cast<QLabel*>(agcForm->labelForField(agc));QVERIFY(agcLabel);QCOMPARE(agcLabel->text(),QStringLiteral("AGC"));
        QCOMPARE(form->verticalSpacing(),3);QCOMPARE(mirrorForm->verticalSpacing(),form->verticalSpacing());
        auto* wfm=window.findChild<QPushButton*>("modeWfm");auto* am=window.findChild<QPushButton*>("modeAm");
        auto* ssb=window.findChild<QPushButton*>("modeSsb");auto* cw=window.findChild<QPushButton*>("modeCw");auto* ecss=window.findChild<QPushButton*>("modeEcss");QVERIFY(wfm&&am&&ssb&&cw&&ecss);
        QCOMPARE(am->width(),ssb->width());QCOMPARE(am->width(),wfm->width());
        wfm->click();QTest::qWait(250);const int y=audio->y();const int groupHeight=group->height();
        for(auto* button:{am,ecss,ssb,cw,wfm}) {button->click();QTest::qWait(150);QCOMPARE(group->height(),groupHeight);QCOMPARE(audio->y(),y);QVERIFY(agcLabel->isVisible());QCOMPARE(agcLabel->text(),QStringLiteral("AGC"));}
        const int oldHeight=graph->height();window.resize(1280,1200);QCoreApplication::processEvents();QVERIFY(graph->height()>oldHeight);
    }
    void waterfallHistoryCapacity() {
        // A large FFT must retain enough rows for the original 430-pixel
        // viewport, even though 256 rows already consume 64 MiB.
        QVERIFY(qw::WaterfallWidget::historyCapacity(262144,430)>=430);
        QCOMPARE(qw::WaterfallWidget::historyCapacity(8192,430),std::size_t{600});
        // Extremely tall views remain bounded; the painter fills the view by
        // scaling the available rows when this limit is reached.
        QCOMPARE(qw::WaterfallWidget::historyCapacity(262144,2000),std::size_t{1024});
        QCOMPARE(qw::WaterfallWidget::historyCapacity(0,430),std::size_t{0});
    }
    void automaticDemodulationOnAttach() {
        QSettings settings;settings.setValue(QStringLiteral("audio/sink"),QStringLiteral("null"));
        {
            qw::MainWindow window;window.show();
            auto* option=window.findChild<QAction*>("autoStartDemodAction");
            auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
            auto* close=window.findChild<QPushButton*>("closeButton");auto* start=window.findChild<QPushButton*>("startDemodButton");
            auto* stop=window.findChild<QPushButton*>("stopDemodButton");
            QVERIFY(option&&scan&&open&&close&&start&&stop);QVERIFY(!option->isChecked());
            QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();
            QTRY_VERIFY(start->isEnabled());QVERIFY(!stop->isEnabled());
            option->setChecked(true);QTest::qWait(400);QVERIFY(start->isEnabled());QVERIFY(!stop->isEnabled());
            close->click();QTRY_VERIFY(open->isEnabled());open->click();
            QTRY_VERIFY(stop->isEnabled());QVERIFY(!start->isEnabled());
            stop->click();QTRY_VERIFY(start->isEnabled());QTest::qWait(400);QVERIFY(!stop->isEnabled());
            close->click();QTRY_VERIFY(open->isEnabled());
        }
        {
            qw::MainWindow restored;auto* option=restored.findChild<QAction*>("autoStartDemodAction");
            QVERIFY(option && option->isChecked());
        }
        settings.setValue(QStringLiteral("startup/lastReceiverId"),QStringLiteral("sim:tunable"));
        settings.setValue(QStringLiteral("demod/mode"),static_cast<int>(qw::DemodMode::NBFM));
        settings.setValue(QStringLiteral("demod/bandwidth"),12500);
        {
            qw::MainWindow restored;restored.show();
            auto* stop=restored.findChild<QPushButton*>("stopDemodButton");
            QTRY_VERIFY_WITH_TIMEOUT(stop->isEnabled(),10000);
            QVERIFY(restored.findChild<QPushButton*>("modeNfm")->isChecked());
        }
    }
    void automaticDemodulationSkipsFailedRestore() {
        const auto key=QStringLiteral("receivers/")+QString::fromLatin1(QCryptographicHash::hash(QByteArrayLiteral("sim:tunable"),QCryptographicHash::Sha256).toHex())+QStringLiteral("/channel_0");
        QSettings settings;settings.setValue(QStringLiteral("audio/sink"),QStringLiteral("null"));
        settings.setValue(QStringLiteral("demod/autoStartOnAttach"),true);
        settings.setValue(key,QVariantMap{{QStringLiteral("settings"),QVariantMap{{QStringLiteral("rate"),QStringLiteral("invalid")}}}});
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* error=window.findChild<QLabel*>("mainDeviceError");QVERIFY(scan&&open&&start&&stop&&error);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();
        QTRY_VERIFY(start->isEnabled());QVERIFY(!stop->isEnabled());
        QVERIFY(error->isVisible());QVERIFY(error->text().contains(QStringLiteral("could not be fully restored")));
        start->click();QTRY_VERIFY(stop->isEnabled());
    }
    void demodAfFilterOverlay() {
        QSettings().setValue(QStringLiteral("demodFft/visible"),true);
        qw::MainWindow window;window.show();
        auto* graph=window.findChild<QWidget*>("demodFftPlot");auto* enabled=window.findChild<QCheckBox*>("afFilterEnabled");
        auto* low=window.findChild<QSpinBox*>("afFilterLow");auto* high=window.findChild<QSpinBox*>("afFilterHigh");
        auto* type=window.findChild<QComboBox*>("afFilterType");
        auto* am=window.findChild<QPushButton*>("modeAm");auto* nfm=window.findChild<QPushButton*>("modeNfm");auto* wfm=window.findChild<QPushButton*>("modeWfm");
        auto* windowAction=window.findChild<QAction*>("demodSpectrumWindowAction");
        auto* windowGraph=window.findChild<QWidget*>("demodFftWindowPlot");
        QVERIFY(graph&&enabled&&low&&high&&type&&am&&nfm&&wfm&&windowAction&&windowGraph);
        windowAction->trigger();
        QTRY_VERIFY(!graph->property("afFilterOverlayVisible").toBool());
        enabled->setChecked(true);low->setValue(100);high->setValue(3000);
        QTRY_VERIFY(graph->property("afFilterOverlayVisible").toBool());
        QTRY_VERIFY(windowGraph->property("afFilterOverlayVisible").toBool());
        QTRY_COMPARE(graph->property("afFilterOverlayLow").toInt(),100);
        QTRY_COMPARE(graph->property("afFilterOverlayHigh").toInt(),3000);
        type->setCurrentIndex(type->findData(static_cast<int>(qw::AfFilterType::InverseChebyshev8)));
        QTRY_COMPARE(graph->property("afFilterOverlayType").toInt(),static_cast<int>(qw::AfFilterType::InverseChebyshev8));
        QTRY_COMPARE(windowGraph->property("afFilterOverlayType").toInt(),static_cast<int>(qw::AfFilterType::InverseChebyshev8));
        nfm->click();enabled->setChecked(true);QTRY_VERIFY(graph->property("afFilterOverlayVisible").toBool());
        wfm->click();enabled->setChecked(true);QTRY_VERIFY(!graph->property("afFilterOverlayVisible").toBool());
        QTRY_VERIFY(!windowGraph->property("afFilterOverlayVisible").toBool());
        am->click();QTRY_VERIFY(graph->property("afFilterOverlayVisible").toBool());
        QTRY_VERIFY(windowGraph->property("afFilterOverlayVisible").toBool());
        enabled->setChecked(false);QTRY_VERIFY(!graph->property("afFilterOverlayVisible").toBool());
        QTRY_VERIFY(!windowGraph->property("afFilterOverlayVisible").toBool());
    }
    void afFilterWindowShortcut() {
        qw::MainWindow window;window.show();
        auto* action=window.findChild<QAction*>("afFilterAction");auto* dialog=window.findChild<QDialog*>("afFilterDialog");
        auto* low=window.findChild<QSpinBox*>("afFilterLow");QVERIFY(action&&dialog&&low);
        window.activateWindow();QTRY_COMPARE(QApplication::activeWindow(),static_cast<QWidget*>(&window));
        QTest::keyClick(&window,Qt::Key_L,Qt::ControlModifier);QTRY_VERIFY(dialog->isVisible());QVERIFY(action->isChecked());
        auto* edit=low->findChild<QLineEdit*>();QVERIFY(edit);dialog->activateWindow();QTRY_COMPARE(QApplication::activeWindow(),static_cast<QWidget*>(dialog));edit->setFocus();
        QTest::keyClick(edit,Qt::Key_A,Qt::ControlModifier);QVERIFY(edit->hasSelectedText());
        QTest::keyClick(edit,Qt::Key_L,Qt::ControlModifier);QTRY_VERIFY(!dialog->isVisible());QVERIFY(!action->isChecked());
    }
    void afFilterSettings() {
        {
            qw::MainWindow window;auto* action=window.findChild<QAction*>("afFilterAction");auto* dialog=window.findChild<QDialog*>("afFilterDialog");
            auto* enabled=window.findChild<QCheckBox*>("afFilterEnabled");auto* low=window.findChild<QSpinBox*>("afFilterLow");auto* high=window.findChild<QSpinBox*>("afFilterHigh");
            auto* type=window.findChild<QComboBox*>("afFilterType");
            auto* lowSlider=window.findChild<QSlider*>("afFilterLowSlider");auto* highSlider=window.findChild<QSlider*>("afFilterHighSlider");
            auto* wfm=window.findChild<QPushButton*>("modeWfm");auto* am=window.findChild<QPushButton*>("modeAm");auto* cw=window.findChild<QPushButton*>("modeCw");
            auto* agc=window.findChild<QComboBox*>("dspAgc");QVERIFY(action&&dialog&&enabled&&low&&high&&type&&lowSlider&&highSlider&&wfm&&am&&cw&&agc);
            QVERIFY(!enabled->isChecked());QCOMPARE(low->value(),50);QCOMPARE(high->value(),4500);
            QCOMPARE(type->currentData().toInt(),static_cast<int>(qw::AfFilterType::Butterworth2));
            QCOMPARE(action->shortcut(),QKeySequence(QStringLiteral("Ctrl+L")));QVERIFY(action->isCheckable());
            action->trigger();QVERIFY(dialog->isVisible());QVERIFY(action->isChecked());enabled->setChecked(true);
            action->trigger();QVERIFY(!dialog->isVisible());QVERIFY(!action->isChecked());QVERIFY(enabled->isChecked());
            action->trigger();QVERIFY(dialog->isVisible());dialog->showMinimized();QTRY_VERIFY(dialog->isMinimized());
            action->trigger();QTRY_VERIFY(!dialog->isMinimized());QVERIFY(dialog->isVisible());QVERIFY(action->isChecked());
            dialog->close();QVERIFY(!action->isChecked());action->trigger();QVERIFY(dialog->isVisible());
            type->setCurrentIndex(type->findData(static_cast<int>(qw::AfFilterType::InverseChebyshev8)));
            lowSlider->setValue(500);QVERIFY(low->value()>50);highSlider->setValue(0);QCOMPARE(high->value(),low->value()+1);
            low->setValue(100);high->setValue(4000);const int lowPosition=lowSlider->value(),highPosition=highSlider->value();
            wfm->click();QVERIFY(!enabled->isChecked());QCOMPARE(high->value(),15000);QCOMPARE(type->currentData().toInt(),static_cast<int>(qw::AfFilterType::Butterworth2));
            am->click();QVERIFY(enabled->isChecked());QCOMPARE(low->value(),100);QCOMPARE(high->value(),4000);QCOMPARE(type->currentData().toInt(),static_cast<int>(qw::AfFilterType::InverseChebyshev8));
            QCOMPARE(lowSlider->value(),lowPosition);QCOMPARE(highSlider->value(),highPosition);
            cw->click();QCOMPARE(agc->currentData().toInt(),static_cast<int>(qw::DspAgcMode::Fast));
        }
        QSettings().setValue(QStringLiteral("demod/mode"),static_cast<int>(qw::DemodMode::AM));
        qw::MainWindow restored;QVERIFY(restored.findChild<QCheckBox*>("afFilterEnabled")->isChecked());
        QCOMPARE(restored.findChild<QSpinBox*>("afFilterLow")->value(),100);QCOMPARE(restored.findChild<QSpinBox*>("afFilterHigh")->value(),4000);
        QCOMPARE(restored.findChild<QComboBox*>("afFilterType")->currentData().toInt(),static_cast<int>(qw::AfFilterType::InverseChebyshev8));
    }
    void defaultDemodFilters() {
        {
            qw::MainWindow window;
            auto* am=window.findChild<QPushButton*>("modeAm");
            auto* ecss=window.findChild<QPushButton*>("modeEcss");
            auto* ssb=window.findChild<QPushButton*>("modeSsb");
            auto* wfm=window.findChild<QPushButton*>("modeWfm");
            auto* width=window.findChild<QComboBox*>("amBandwidth");
            auto* low=window.findChild<QSpinBox*>("ssbLowCut");
            auto* high=window.findChild<QSpinBox*>("ssbHighCut");
            QVERIFY(am&&ecss&&ssb&&wfm&&width&&low&&high);
            QCOMPARE(width->currentData().toInt(),10000);
            ecss->click();QCOMPARE(width->currentData().toInt(),10000);
            ssb->click();QCOMPARE(low->value(),50);QCOMPARE(high->value(),3000);
            QCOMPARE(width->currentData().toInt(),2950);
            wfm->click();QCOMPARE(width->currentData().toInt(),150000);
            am->click();QCOMPARE(width->currentData().toInt(),10000);
        }
        QSettings settings;
        settings.setValue("demod/mode",static_cast<int>(qw::DemodMode::AM));
        settings.setValue("demod/bandwidth",6000);
        settings.setValue("demod/amBandwidth",6000);
        settings.sync();
        {
            qw::MainWindow restored;
            QCOMPARE(restored.findChild<QComboBox*>("amBandwidth")->currentData().toInt(),6000);
        }
        settings.setValue("demod/mode",static_cast<int>(qw::DemodMode::BroadcastFmMono));
        settings.setValue("demod/bandwidth",200000);
        settings.setValue("demod/fmBandwidth",200000);
        settings.sync();
        qw::MainWindow restoredWfm;
        QCOMPARE(restoredWfm.findChild<QComboBox*>("amBandwidth")->currentData().toInt(),200000);
    }
    void demodBandwidthBoundaries() {
        struct TestCase {qw::DemodMode mode;int minimum,maximum;};
        const TestCase cases[]{
            {qw::DemodMode::AM,2000,12000},{qw::DemodMode::ECSS,2000,12000},
            {qw::DemodMode::CW,100,1000},{qw::DemodMode::USB,1500,4000},
            {qw::DemodMode::LSB,1500,4000},{qw::DemodMode::NBFM,8000,25000},
            {qw::DemodMode::BroadcastFmMono,150000,250000},{qw::DemodMode::BroadcastFmStereo,150000,250000}};
        for(const auto& c:cases) {
            QCOMPARE(qw::demodBandwidthRange(c.mode),(std::pair{c.minimum,c.maximum}));
            qw::Bookmark bookmark;bookmark.name="Test";bookmark.frequency=7100000;bookmark.mode=c.mode;
            qw::BandPlan band;band.id="test";band.name="Test";band.lowHz=7000000;band.highHz=7200000;band.mode=c.mode;
            for(int width:{c.minimum-1,c.minimum,c.maximum,c.maximum+1}) {
                const bool expected=width>=c.minimum && width<=c.maximum;
                QCOMPARE(qw::validDemodBandwidth(c.mode,width),expected);
                bookmark.bandwidth=width;band.bandwidthHz=width;
                QCOMPARE(bookmark.valid(),expected);QCOMPARE(band.valid(),expected);
            }
            QVERIFY(!qw::validDemodBandwidth(c.mode,std::numeric_limits<double>::quiet_NaN()));
            QVERIFY(!qw::validDemodBandwidth(c.mode,std::numeric_limits<double>::infinity()));
            std::unique_ptr<qw::Demodulator> demod;
            switch(c.mode) {
            case qw::DemodMode::AM:demod=std::make_unique<qw::AmDemod>();break;
            case qw::DemodMode::ECSS:demod=std::make_unique<qw::EcssDemod>(qw::EcssSideband::Both);break;
            case qw::DemodMode::CW:demod=std::make_unique<qw::CwDemod>();break;
            case qw::DemodMode::USB:demod=std::make_unique<qw::SsbDemod>(true);break;
            case qw::DemodMode::LSB:demod=std::make_unique<qw::SsbDemod>(false);break;
            case qw::DemodMode::NBFM:demod=std::make_unique<qw::NbfmDemod>();break;
            case qw::DemodMode::BroadcastFmMono:demod=std::make_unique<qw::FmDemod>(false);break;
            case qw::DemodMode::BroadcastFmStereo:demod=std::make_unique<qw::FmDemod>(true);break;
            }
            QVERIFY(demod);
            QVERIFY_EXCEPTION_THROWN(demod->configure(1000000,0,c.minimum-1),std::invalid_argument);
            demod->configure(1000000,0,c.minimum);
            demod->setBandwidth(c.maximum);
            QVERIFY_EXCEPTION_THROWN(demod->setBandwidth(c.maximum+1),std::invalid_argument);
        }
        QCOMPARE(qw::rigFilterRows(),QStringLiteral(
            "0x1 10000\n0x1 2000\n0x1 12000\n0x2 500\n0x2 100\n0x2 1000\n"
            "0xc 3000\n0xc 1550\n0xc 4050\n0x20 12500\n0x20 8000\n0x20 25000\n"
            "0x40 150000\n0x40 150000\n0x40 250000\n"));
        qw::Bookmark current;current.name="Test";current.frequency=7100000;
        QStringList categories;bool editorChecked=false;
        QTimer::singleShot(0,this,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* mode=dialog->findChild<QComboBox*>("bookmarkMode");auto* width=dialog->findChild<QSpinBox*>("bookmarkBandwidth");
            auto* presets=dialog->findChild<QComboBox*>("bookmarkBandwidthPreset");
            if(!mode||!width||!presets) {dialog->reject();return;}
            editorChecked=true;
            for(const auto& c:cases) {
                const int index=mode->findData(static_cast<int>(c.mode));
                if(index<0) {editorChecked=false;break;}
                mode->setCurrentIndex(index);
                if(width->minimum()!=c.minimum || width->maximum()!=c.maximum) {editorChecked=false;break;}
                const auto expected=qw::demodBandwidthPresets(c.mode);
                for(int value:expected) if(presets->findData(value)<0)editorChecked=false;
            }
            dialog->reject();
        });
        QVERIFY(!qw::addBookmarkDialog(nullptr,current,categories));QVERIFY(editorChecked);
    }
    // Restored from the historical GUI suite: preference persistence,
    // restart prompting, and safe catalog discovery.
    void languagePreference() {
        QSettings settings;
        QCOMPARE(qw::readUiLanguage(settings),QStringLiteral("system"));
        QVERIFY(!qw::writeUiLanguage(settings,QStringLiteral("../other")));
        {
            qw::MainWindow window;window.show();
            auto* menu=window.findChild<QMenu*>("languageMenu");QVERIFY(menu);
            auto* system=menu->findChild<QAction*>("language:system");auto* english=menu->findChild<QAction*>("language:en");
            QVERIFY(system&&english&&system->isChecked());
            for(const auto& code:qw::catalogLanguages(qw::translationsDirectory()))
                QVERIFY(menu->findChild<QAction*>(QStringLiteral("language:")+code));
            QSignalSpy restart(&window,&qw::MainWindow::restartRequested);
            english->trigger();QCOMPARE(qw::readUiLanguage(settings),QStringLiteral("en"));QVERIFY(english->isChecked());
            auto* notice=window.findChild<QMessageBox*>("languageNotice");QVERIFY(notice);
            QCOMPARE(notice->windowTitle(),QStringLiteral("Restart required"));notice->done(QMessageBox::No);
            QCOMPARE(restart.count(),0);
        }
        {
            qw::MainWindow restored;auto* english=restored.findChild<QAction*>("language:en");QVERIFY(english&&english->isChecked());
        }
        QTemporaryDir catalogs;QVERIFY(catalogs.isValid());
        for(const auto& name:{QStringLiteral("quadrawave_fr.qm"),QStringLiteral("quadrawave_zh_CN.qm"),QStringLiteral("quadrawave_en.qm"),QStringLiteral("quadrawave_invalid!.qm"),QStringLiteral("other_ja.qm")}) {
            QFile file(catalogs.filePath(name));QVERIFY(file.open(QIODevice::WriteOnly));
        }
        QCOMPARE(qw::catalogLanguages(catalogs.path()),(QStringList{QStringLiteral("fr"),QStringLiteral("zh_CN")}));
        QTranslator translator;
        QVERIFY(!qw::loadUiTranslation(translator,QStringLiteral("en"),catalogs.path()));
        QVERIFY(!qw::loadUiTranslation(translator,QStringLiteral("../ja"),catalogs.path()));
    }
    void buttonWordWrapping() {
        const QFont font=QApplication::font();
        const QFontMetricsF metrics(font);
        QTextLayout words(QStringLiteral("alpha beta gamma"),font);
        const auto width=std::max({metrics.horizontalAdvance(QStringLiteral("alpha")),metrics.horizontalAdvance(QStringLiteral("beta")),metrics.horizontalAdvance(QStringLiteral("gamma"))})+1;
        qw::layoutButtonText(words,width);
        QCOMPARE(words.lineCount(),3);
        for(int i=0;i<words.lineCount();++i) {
            const auto line=words.lineAt(i);
            QCOMPARE(words.text().mid(line.textStart(),line.textLength()).trimmed(),QStringList({"alpha","beta","gamma"})[i]);
        }
        QTextLayout longWord(QStringLiteral("Donaudampfschifffahrt"),font);
        qw::layoutButtonText(longWord,width);
        QVERIFY(longWord.lineCount()>1);
        for(int i=0;i<longWord.lineCount();++i)QVERIFY(longWord.lineAt(i).naturalTextWidth()<=width+0.01);
    }
    void sigmfPlaybackProgressControls() {
        QTemporaryDir dir;QVERIFY(dir.isValid());const auto base=dir.filePath(QStringLiteral("progress_")+QString(100,QLatin1Char('W')));
        QFile meta(base+QStringLiteral(".sigmf-meta"));QVERIFY(meta.open(QIODevice::WriteOnly));
        meta.write(R"({"global":{"core:datatype":"ci8","core:sample_rate":48000},"captures":[{"core:sample_start":0,"core:frequency":7100000}]})");meta.close();
        QFile data(base+QStringLiteral(".sigmf-data"));QVERIFY(data.open(QIODevice::WriteOnly));
        QCOMPARE(data.write(QByteArray(96000,'\0')),qint64(96000));data.close();
        qw::MainWindow window;window.resize(1280,960);window.show();
        auto* open=window.findChild<QAction*>("openSigmfAction");
        auto* bar=window.findChild<QProgressBar*>("sigmfPlaybackProgress");
        auto* repeat=window.findChild<QCheckBox*>("sigmfPlaybackRepeat");
        QVERIFY(open&&bar&&repeat);QVERIFY(!bar->isVisible());QVERIFY(!repeat->isChecked());
        repeat->setChecked(true);
        QTimer::singleShot(0,&window,[&] {
            auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if(dialog) {dialog->selectFile(base+QStringLiteral(".sigmf-meta"));QMetaObject::invokeMethod(dialog,"accept",Qt::DirectConnection);}
        });
        open->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(bar->isVisible(),5000);
        QTRY_COMPARE(bar->width(),440);
        auto* device=window.findChild<QLabel*>("deviceConnectionStatus");
        auto* summary=window.findChild<QLabel*>("streamSummary");
        QVERIFY(device&&summary);
        QVERIFY(device->text().contains(QString(100,QLatin1Char('W'))));
        QCOMPARE(device->toolTip(),device->text());
        QCoreApplication::processEvents();
        QCOMPARE(window.width(),1280);
        QVERIFY(device->geometry().right()<bar->parentWidget()->geometry().left());
        QVERIFY(bar->geometry().right()<repeat->geometry().left());
        QTRY_VERIFY_WITH_TIMEOUT(bar->value()>0,5000);
        QVERIFY(bar->text().contains(QLatin1Char('/')));
        QTest::qWait(1200);QTRY_VERIFY(bar->value()<bar->maximum());
        repeat->setChecked(false);QTRY_COMPARE_WITH_TIMEOUT(bar->value(),bar->maximum(),5000);
        QTRY_VERIFY(!summary->text().isEmpty());
        QCoreApplication::processEvents();
        QVERIFY(summary->geometry().right()<bar->parentWidget()->geometry().left());
        QVERIFY(bar->width()>=150 && bar->width()<=440);
        window.resize(800,960);QCoreApplication::processEvents();
        QVERIFY(bar->width()>=150 && bar->width()<440);
        const auto translations=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for(const auto* language:{"ja","de","fr"}) {
            QTranslator translator;
            QVERIFY(translator.load(QDir(translations).filePath(QStringLiteral("quadrawave_")+QLatin1String(language)+QStringLiteral(".qm"))));
            summary->setText(translator.translate("qw::MainWindow","SigMF playback finished — restart from the File menu"));
            repeat->setText(translator.translate("qw::MainWindow","Repeat"));
            window.statusBar()->layout()->activate();
            QVERIFY2(summary->geometry().right()<bar->parentWidget()->geometry().left(),language);
            QVERIFY2(bar->geometry().right()<repeat->geometry().left(),language);
            QVERIFY2(bar->parentWidget()->geometry().right()<window.statusBar()->width(),language);
        }
    }
    void rfSpectrumCursorLine() {
        qw::SpectrumWidget spectrum;spectrum.resize(600,300);
        auto frame=std::make_shared<qw::SpectrumFrame>();frame->centerHz=7100000;frame->sampleRateHz=100000;frame->dbfs.resize(256,-80);
        spectrum.setFrame(frame);spectrum.show();QCoreApplication::processEvents();
        const auto plot=spectrum.plotRect();const QPoint point(qRound(plot.left()+plot.width()*0.37),qRound(plot.center().y()));
        QEvent leave(QEvent::Leave);QApplication::sendEvent(&spectrum,&leave);
        const auto before=spectrum.grab().toImage();
        QMouseEvent move(QEvent::MouseMove,QPointF(point),QPointF(spectrum.mapToGlobal(point)),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(&spectrum,&move);QVERIFY(spectrum.pointerFrequency().has_value());
        const auto after=spectrum.grab().toImage();int changed=0;
        for(int y=static_cast<int>(std::ceil(plot.top()))+2;y<static_cast<int>(std::floor(plot.bottom()))-2;++y)
            if(before.pixel(point.x(),y)!=after.pixel(point.x(),y))++changed;
        QVERIFY(changed>plot.height()/4);
        QApplication::sendEvent(&spectrum,&leave);QVERIFY(!spectrum.pointerFrequency().has_value());
        QCOMPARE(spectrum.grab().toImage().pixel(point.x(),point.y()),before.pixel(point.x(),point.y()));
    }
    void rfSpectrumFrequencyTicks() {
        qw::SpectrumWidget spectrum;spectrum.resize(900,300);
        auto frame=std::make_shared<qw::SpectrumFrame>();frame->centerHz=7100000;frame->sampleRateHz=200000;frame->dbfs.resize(256,-80);
        spectrum.setFrame(frame);spectrum.setReceiveFrequency(7100000);
        qw::BandPlan band;band.id="coarse";band.name="Test";band.lowHz=7000000;band.highHz=7200000;band.originHz=7000000;band.stepHz=5000;
        const auto check=[&](qint64 base,qint64 origin,int decimals,double rx) {
            const auto ticks=spectrum.frequencyTicks();
            QVERIFY(!ticks.isEmpty());
            int rxCount=0;
            for(int i=0;i<ticks.size();++i) {
                const auto& tick=ticks[i];
                QVERIFY(tick.rect.left()>=0 && tick.rect.right()<=spectrum.width());
                QCOMPARE(tick.label.section('.',1).size(),decimals);
                QCOMPARE(tick.label,QString::number(tick.hz/1e6,'f',decimals));
                QVERIFY(!tick.label.contains(QStringLiteral("≈")));
                QCOMPARE((std::llround(tick.hz)-origin)%base,0);
                if(tick.receive) {++rxCount;QCOMPARE(tick.hz,rx);}
                if(i) {
                    QVERIFY(ticks[i-1].hz<tick.hz);
                    QVERIFY(ticks[i-1].rect.right()+7.9<=tick.rect.left());
                }
            }
            QCOMPARE(rxCount,1);
        };
        spectrum.setBandPlans({band});spectrum.setActiveBandId(band.id);
        check(5000,band.originHz,3,7100000);
        band.stepHz=9000;spectrum.setBandPlans({band});spectrum.setReceiveFrequency(7108000);
        check(9000,band.originHz,3,7108000);
        band.stepHz=12500;spectrum.setBandPlans({band});spectrum.setReceiveFrequency(7112500);
        check(12500,band.originHz,4,7112500);
        band.stepHz=6250;spectrum.setBandPlans({band});spectrum.setReceiveFrequency(7106250);
        check(6250,band.originHz,5,7106250);
        band.stepHz=12500;spectrum.setBandPlans({band});spectrum.setReceiveFrequency(7112500);
        spectrum.setZoomFactor(4);spectrum.resize(330,300);
        check(12500,band.originHz,4,7112500);
        band.stepHz=2500;spectrum.setBandPlans({band});spectrum.setReceiveFrequency(7112500);
        check(1000,0,3,7112000);
        spectrum.setReceiveFrequency(7113000);
        auto overlapping=band;overlapping.id="other";overlapping.stepHz=12500;overlapping.priority=10;
        spectrum.setBandPlans({band,overlapping});
        check(1000,0,3,7113000); // Explicit active band wins the overlap.
        spectrum.setActiveBandId(overlapping.id);
        check(12500,overlapping.originHz,4,7112500);
        spectrum.setBandPlans({});spectrum.setReceiveFrequency(7113250);
        check(1000,0,3,7113000);
        const auto ticks=spectrum.frequencyTicks();
        const auto rx=std::find_if(ticks.begin(),ticks.end(),[](const auto& tick){return tick.receive;});
        QVERIFY(rx!=ticks.end());QCOMPARE(rx->label,QStringLiteral("7.113"));
        spectrum.setReceiveFrequency(7113750);
        check(1000,0,3,7113000);
        // Do not place a lower tick outside the visible axis at high zoom.
        spectrum.setBandView(std::pair{7113700.,7113900.});
        QVERIFY(spectrum.frequencyTicks().isEmpty());
        spectrum.setBandView(std::pair{7113700.,7115000.});
        const auto edgeTicks=spectrum.frequencyTicks();
        QVERIFY(!edgeTicks.isEmpty());
        for(const auto& tick:edgeTicks) {QVERIFY(!tick.receive);QVERIFY(tick.hz>=7113700. && tick.hz<=7115000.);}
        spectrum.setBandView(std::pair{7112500.,7115000.});
        check(1000,0,3,7113000);
        spectrum.setReceiveFrequency(7114000);
        check(1000,0,3,7114000);
        spectrum.setReceiveFrequency({});
        for(const auto& tick:spectrum.frequencyTicks()) QVERIFY(!tick.receive);
    }
    void centerSpectrum() {
        qw::SpectrumWidget spectrum;
        using Result=qw::SpectrumWidget::CenterResult;
        QCOMPARE(spectrum.centerViewOnReceive(),Result::NoSignal);
        auto frame=std::make_shared<qw::SpectrumFrame>();
        frame->centerHz=1000;frame->sampleRateHz=1000;frame->dbfs.resize(32,-60);
        spectrum.setFrame(frame);spectrum.setReceiveFrequency(1100);spectrum.setZoomFactor(2);
        spectrum.panByPixels(20);
        QSignalSpy changed(&spectrum,&qw::SpectrumWidget::viewChanged);
        QCOMPARE(spectrum.centerViewOnReceive(),Result::Centered);
        QCOMPARE(changed.count(),1);
        auto visible=spectrum.visibleBand();QVERIFY(visible);
        QCOMPARE((visible->first+visible->second)/2,1100.0);
        spectrum.setReceiveFrequency(1450);
        const auto before=spectrum.visibleBand();
        QCOMPARE(spectrum.centerViewOnReceive(),Result::OutsideSampledBand);
        QVERIFY(spectrum.visibleBand()==before);
        spectrum.setZoomFactor(1);
        QCOMPARE(spectrum.centerViewOnReceive(),Result::OutsideSampledBand);
        spectrum.setBandView(std::pair{800.,1200.});
        QCOMPARE(spectrum.centerViewOnReceive(),Result::EntireBandView);
        spectrum.setReceiveFrequency(1000);
        QCOMPARE(spectrum.centerViewOnReceive(),Result::Centered);
        qw::MainWindow window;
        auto* button=window.findChild<QPushButton*>("centerSpectrumButton");QVERIFY(button);
        QCOMPARE(button->text(),QStringLiteral("Center on receive frequency"));
        bool shown=false;
        QTimer::singleShot(0,&window,[&shown] {
            auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if(box) {shown=box->text().contains(QStringLiteral("not available"));box->accept();}
        });
        button->click();QVERIFY(shown);
    }
    void bookmarkList() {
        qw::Bookmark a;a.name="Later";a.category="Shortwave";a.frequency=7200000;
        qw::Bookmark b=a;b.name="Earlier";b.frequency=7100000;
        qw::Bookmark c=a;c.name="FM";c.category="FM";c.frequency=80000000;
        qw::Bookmark d=a;d.name="AM";d.category="Mediumwave";d.frequency=567000;
        qw::Bookmark e=a;e.name="Other";e.category.clear();e.frequency=14000000;
        qw::BookmarkStore store;store.categories={"Empty","FM","Shortwave","Mediumwave"};store.entries={a,b,c,d,e};QVERIFY(qw::saveBookmarks(store));
        qw::MainWindow window;window.resize(1280,960);window.show();auto* list=window.findChild<QTreeWidget*>("bookmarkList");QVERIFY(list);
        auto* bookmarkWindow=window.findChild<QDialog*>("bookmarkWindow");QVERIFY(bookmarkWindow);
        QVERIFY(!bookmarkWindow->isVisible());QVERIFY(!bookmarkWindow->isModal());
        QVERIFY(!window.findChild<QPushButton*>("showBookmarkButton"));
        auto* show=window.findChild<QAction*>("showBookmarkList");QVERIFY(show);
        QVERIFY(show->isCheckable());
        QCOMPARE(show->shortcut(),QKeySequence(QStringLiteral("Ctrl+B")));
        window.activateWindow();QTRY_COMPARE(QApplication::activeWindow(),static_cast<QWidget*>(&window));
        QTest::keyClick(&window,Qt::Key_B,Qt::ControlModifier);
        QTRY_VERIFY(bookmarkWindow->isVisible());QVERIFY(show->isChecked());QVERIFY(window.isEnabled());
        bookmarkWindow->activateWindow();QTRY_COMPARE(QApplication::activeWindow(),static_cast<QWidget*>(bookmarkWindow));
        QTest::keyClick(bookmarkWindow,Qt::Key_B,Qt::ControlModifier);QTRY_VERIFY(!bookmarkWindow->isVisible());QVERIFY(!show->isChecked());
        show->trigger();QTRY_VERIFY(bookmarkWindow->isVisible());bookmarkWindow->showMinimized();QTRY_VERIFY(bookmarkWindow->isMinimized());
        show->trigger();QTRY_VERIFY(!bookmarkWindow->isMinimized());QVERIFY(bookmarkWindow->isVisible());QVERIFY(show->isChecked());
        bookmarkWindow->close();QVERIFY(!bookmarkWindow->isVisible());QVERIFY(!show->isChecked());
        window.findChild<QAction*>("showBookmarkList")->trigger();QTRY_VERIFY(bookmarkWindow->isVisible());
        QCoreApplication::processEvents();
        QCOMPARE(list->headerItem()->text(1),QStringLiteral("Hz"));
        QCOMPARE(list->headerItem()->toolTip(1),QStringLiteral("Frequency (Hz)"));
        QCOMPARE(list->header()->sectionResizeMode(0),QHeaderView::Stretch);
        QCOMPARE(list->header()->sectionResizeMode(1),QHeaderView::ResizeToContents);
        const int digitsWidth=list->fontMetrics().horizontalAdvance(QStringLiteral("80000000"));
        QVERIFY(list->header()->sectionSize(1)>=digitsWidth);
        QVERIFY(list->header()->sectionSize(1)<=digitsWidth+24);
        QVERIFY(list->header()->sectionSize(0)>list->header()->sectionSize(1));
        QCOMPARE(list->topLevelItemCount(),5);
        QCOMPARE(list->topLevelItem(0)->text(0),QStringLiteral("Mediumwave"));
        QCOMPARE(list->topLevelItem(1)->text(0),QStringLiteral("Shortwave"));
        QCOMPARE(list->topLevelItem(2)->text(0),QStringLiteral("Uncategorized"));
        QCOMPARE(list->topLevelItem(3)->text(0),QStringLiteral("FM"));
        QCOMPARE(list->topLevelItem(4)->text(0),QStringLiteral("Empty"));
        auto* group=list->topLevelItem(1);QCOMPARE(group->childCount(),2);
        QCOMPARE(group->child(0)->text(0),QStringLiteral("Earlier"));QCOMPARE(group->child(1)->text(0),QStringLiteral("Later"));
        QCOMPARE(group->child(0)->data(0,Qt::UserRole).toInt(),1);
        QVERIFY(group->child(0)->toolTip(0).contains(QStringLiteral("7100000")));
        bool dialogChecked=false;
        QTimer::singleShot(0,&window,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;
            auto* tree=dialog->findChild<QTreeWidget*>("bookmarksTree");auto* details=dialog->findChild<QLabel*>("bookmarkDetails");
            if(tree&&details) {
                dialogChecked=tree->headerItem()->text(1)==QStringLiteral("Hz") &&
                    tree->header()->sectionResizeMode(0)==QHeaderView::Stretch &&
                    tree->header()->sectionResizeMode(1)==QHeaderView::ResizeToContents &&
                    tree->topLevelItemCount()==list->topLevelItemCount();
                for(int i=0;i<tree->topLevelItemCount();++i) {
                    auto* category=tree->topLevelItem(i);
                    dialogChecked=dialogChecked && list->topLevelItem(i) &&
                        category->text(0)==list->topLevelItem(i)->text(0);
                    for(int j=0;j<category->childCount();++j)if(category->child(j)->text(0)==QStringLiteral("Earlier")) {
                        tree->setCurrentItem(category->child(j));
                        dialogChecked=dialogChecked && details->text().contains(QStringLiteral("7100000")) &&
                            !details->text().contains(QStringLiteral("ECSS sideband"));
                    }
                }
            }
            dialog->reject();
        });
        (void)qw::manageBookmarksDialog(&window,store);QVERIFY(dialogChecked);
        auto withoutUncategorized=store;withoutUncategorized.entries.removeLast();
        QVERIFY(!qw::bookmarkCategories(withoutUncategorized).contains(QString{}));
        auto large=c;large.name=QStringLiteral("Very long frequency");large.frequency=999999999999999LL;store.entries.append(large);
        QVERIFY(qw::saveBookmarks(store));
        qw::MainWindow largeWindow;largeWindow.resize(1280,960);largeWindow.show();
        auto* largeList=largeWindow.findChild<QTreeWidget*>("bookmarkList");QVERIFY(largeList);largeWindow.findChild<QAction*>("showBookmarkList")->trigger();QCoreApplication::processEvents();
        const int wideDigits=largeList->fontMetrics().horizontalAdvance(QStringLiteral("999999999999999"));
        QVERIFY(largeList->header()->sectionSize(1)>=wideDigits);
        QVERIFY(largeList->header()->sectionSize(1)<=wideDigits+24);
    }
    void bookmarkModeDetails() {
        const qw::DemodMode modes[]{qw::DemodMode::AM,qw::DemodMode::ECSS,qw::DemodMode::CW,
            qw::DemodMode::USB,qw::DemodMode::LSB,qw::DemodMode::NBFM,
            qw::DemodMode::BroadcastFmMono,qw::DemodMode::BroadcastFmStereo};
        for(const auto mode:modes) {
            qw::Bookmark bookmark;bookmark.name="Station";bookmark.frequency=7100000;bookmark.mode=mode;
            const auto text=qw::bookmarkDetails(bookmark);
            QVERIFY(text.contains(QStringLiteral("Frequency: 7100000 Hz")));
            QVERIFY(text.contains(QStringLiteral("RF bandwidth:")));QVERIFY(text.contains(QStringLiteral("DSP AGC:")));
            QCOMPARE(text.contains(QStringLiteral("ECSS sideband:")),mode==qw::DemodMode::ECSS);
            QCOMPARE(text.contains(QStringLiteral("WFM de-emphasis:")),qw::isFm(mode));
            QCOMPARE(text.contains(QStringLiteral("Squelch:")),mode==qw::DemodMode::NBFM);
            QCOMPARE(text.contains(QStringLiteral("CW sidetone:")),mode==qw::DemodMode::CW);
            QCOMPARE(text.contains(QStringLiteral("SSB low cut:")),qw::isSsb(mode));
            QCOMPARE(text.contains(QStringLiteral("SSB high cut:")),qw::isSsb(mode));
        }
        const auto directory=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for(const auto* language:{"ja","de","fr"}) {
            QTranslator translator;
            if(!translator.load(QDir(directory).filePath(QStringLiteral("quadrawave_")+QLatin1String(language)+QStringLiteral(".qm"))))continue;
            for(const auto* source:{"Frequency: %1 Hz","Mode: %1","RF bandwidth: %1 Hz","ECSS sideband: %1","WFM de-emphasis: %1 µs","DSP AGC: %1","Squelch: %1%"}) {
                const auto translated=translator.translate("Bookmarks",source);
                QVERIFY2(!translated.isEmpty() && translated.contains(QStringLiteral("%1")),language);
            }
        }
    }
    void middleAgcPersistenceAndBookmarks() {
        QCOMPARE(static_cast<int>(qw::DspAgcMode::Middle),2);
        QCOMPARE(static_cast<int>(qw::DspAgcMode::Slow),3);
        QSettings settings;settings.setValue(QStringLiteral("dspAgc/am"),3);
        {
            qw::MainWindow window;auto* agc=window.findChild<QComboBox*>("dspAgc");QVERIFY(agc);
            QCOMPARE(agc->count(),4);
            QCOMPARE(agc->itemText(0),QStringLiteral("Off"));QCOMPARE(agc->itemText(1),QStringLiteral("Fast"));
            QCOMPARE(agc->itemText(2),QStringLiteral("Middle"));QCOMPARE(agc->itemText(3),QStringLiteral("Slow"));
            QCOMPARE(agc->currentData().toInt(),3);
            agc->setCurrentIndex(agc->findData(static_cast<int>(qw::DspAgcMode::Middle)));
            QCOMPARE(settings.value(QStringLiteral("dspAgc/am")).toInt(),2);
        }
        {
            qw::MainWindow restored;auto* agc=restored.findChild<QComboBox*>("dspAgc");QVERIFY(agc);
            QCOMPARE(agc->currentData().toInt(),2);
        }
        qw::TransferData exportedSettings;
        QVERIFY(qw::readTransferDocument(qw::makeTransferDocument(qw::TransferKind::Settings),qw::TransferKind::Settings,exportedSettings));
        QCOMPARE(exportedSettings.settings.value(QStringLiteral("dspAgc/am")).toInt(),2);
        qw::Bookmark slow;slow.name="Slow";slow.frequency=7100000;slow.agc=3;QVERIFY(slow.valid());
        auto middle=slow;middle.name="Middle";middle.agc=2;QVERIFY(middle.valid());
        QVERIFY(qw::bookmarkDetails(slow).contains(QStringLiteral("DSP AGC: Slow")));
        QVERIFY(qw::bookmarkDetails(middle).contains(QStringLiteral("DSP AGC: Middle")));
        qw::BookmarkStore store;store.entries={slow,middle};QVERIFY(qw::saveBookmarks(store));
        const auto loaded=qw::loadBookmarks();QCOMPARE(loaded.entries.size(),2);QCOMPARE(loaded.entries[0].agc,3);QCOMPARE(loaded.entries[1].agc,2);
        qw::TransferData data;QVERIFY(qw::readTransferDocument(qw::makeTransferDocument(qw::TransferKind::Bookmarks),qw::TransferKind::Bookmarks,data));
        QCOMPARE(data.bookmarks.entries.size(),2);QCOMPARE(data.bookmarks.entries[0].agc,3);QCOMPARE(data.bookmarks.entries[1].agc,2);
        QStringList categories;bool optionsCorrect=false;
        QTimer::singleShot(0,this,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;
            auto* agc=dialog->findChild<QComboBox*>("bookmarkAgc");
            if(agc) {
                optionsCorrect=agc->count()==4 && agc->itemText(2)==QStringLiteral("Middle") && agc->itemText(3)==QStringLiteral("Slow");
                agc->setCurrentIndex(agc->findData(2));
            }
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        const auto edited=qw::addBookmarkDialog(nullptr,slow,categories);
        QVERIFY(optionsCorrect&&edited);QCOMPARE(edited->agc,2);
        const auto directory=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for(const auto* language:{"ja","de","fr"}) {
            QTranslator translator;
            if(!translator.load(QDir(directory).filePath(QStringLiteral("quadrawave_")+QLatin1String(language)+QStringLiteral(".qm"))))continue;
            QVERIFY2(!translator.translate("Bookmarks","Middle").isEmpty(),language);
            QVERIFY2(!translator.translate("qw::MainWindow","Middle").isEmpty(),language);
        }
    }
    void middleAgcInActiveDemodulation() {
        std::optional<qw::Reply> reply;QObject receiver;
        qw::DeviceWorker worker([&](qw::Reply result) {
            QMetaObject::invokeMethod(&receiver,[&reply,result=std::move(result)]() mutable {reply=std::move(result);},Qt::QueuedConnection);
        });
        worker.setDspAgc(qw::DemodMode::AM,qw::DspAgcMode::Middle);
        worker.submit({qw::Operation::Scan});QTRY_VERIFY(reply.has_value());
        reply.reset();worker.submit({qw::Operation::Open,0});QTRY_VERIFY(reply&&reply->device);
        reply.reset();qw::Command start{qw::Operation::StartDemod,0,{},"null"};start.mode=qw::DemodMode::AM;start.bandwidthHz=6000;
        worker.submit(std::move(start));QTRY_VERIFY(reply&&reply->error.empty());
        QTRY_VERIFY(worker.streamStatus().demod.active);
        QTRY_COMPARE(worker.streamStatus().demod.dspAgcMode,qw::DspAgcMode::Middle);
        worker.setDspAgc(qw::DemodMode::AM,qw::DspAgcMode::Slow);
        QTRY_COMPARE(worker.streamStatus().demod.dspAgcMode,qw::DspAgcMode::Slow);
    }
    void ecssCarrierSurvivesIqOffsetToggle() {
        std::optional<qw::Reply> reply;QObject receiver;
        qw::DeviceWorker worker([&](qw::Reply result) {
            QMetaObject::invokeMethod(&receiver,[&reply,result=std::move(result)]() mutable {reply=std::move(result);},Qt::QueuedConnection);
        },{},[]{return std::make_unique<FixedCarrierBackend>();});
        worker.submit({qw::Operation::Scan});QTRY_VERIFY(reply.has_value());
        reply.reset();worker.submit({qw::Operation::Open,0});QTRY_VERIFY(reply && reply->device);
        reply.reset();qw::Command start{qw::Operation::StartDemod,0,{},"null"};
        start.mode=qw::DemodMode::ECSS;start.bandwidthHz=10000;
        worker.submit(start);QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        QTRY_VERIFY_WITH_TIMEOUT(worker.streamStatus().demod.carrierLocked,10000);
        for(const auto mode:{qw::OffsetMode::Auto,qw::OffsetMode::Off}) {
            reply.reset();qw::Command apply{qw::Operation::CenterOnReceive};apply.offsetMode=mode;
            worker.submit(apply);QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
            QVERIFY(reply->tuning && reply->tuning->receiveHz && reply->tuning->centerHz);
            QCOMPARE(*reply->tuning->receiveHz,FixedCarrierBackend::station);
            if(mode==qw::OffsetMode::Auto)QVERIFY(std::abs(*reply->tuning->centerHz-FixedCarrierBackend::station)>5000);
            else QCOMPARE(*reply->tuning->centerHz,FixedCarrierBackend::station);
            QTRY_VERIFY_WITH_TIMEOUT(worker.streamStatus().demod.active && worker.streamStatus().demod.carrierLocked,10000);
            QVERIFY(std::abs(worker.streamStatus().demod.carrierOffsetHz-5)<3);
        }
    }
    void autoSamplingBoundaryAndRecording() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        auto state=std::make_shared<AutoSamplingState>();std::optional<qw::Reply> reply;QObject receiver;
        qw::DeviceWorker worker([&](qw::Reply result) {
            QMetaObject::invokeMethod(&receiver,[&reply,result=std::move(result)]() mutable {reply=std::move(result);},Qt::QueuedConnection);
        },{},[state]{return std::make_unique<AutoSamplingTestBackend>(state);});
        worker.submit({qw::Operation::Scan});QTRY_VERIFY(reply.has_value());
        reply.reset();worker.submit({qw::Operation::Open,0});QTRY_VERIFY(reply && reply->device);
        QTRY_VERIFY(worker.streamStatus().received>0);
        reply.reset();worker.submit({qw::Operation::StartRecording,0,{},dir.path().toStdString()});
        QTRY_VERIFY(reply && reply->error.empty());QTRY_COMPARE(worker.streamStatus().recording.phase,qw::RecordingPhase::Recording);
        qw::Command tune{qw::Operation::Tune};tune.receiveHz=24010000;tune.offsetMode=qw::OffsetMode::Auto;
        const int startsBefore=state->starts.load();reply.reset();worker.submit(tune);
        QTRY_VERIFY(reply.has_value());QVERIFY(!reply->error.empty());
        QCOMPARE(worker.streamStatus().recording.phase,qw::RecordingPhase::Recording);
        QVERIFY(state->direct.load());QCOMPARE(state->starts.load(),startsBefore);
        reply.reset();worker.submit({qw::Operation::StopRecording});QTRY_VERIFY(reply && reply->error.empty());
        QTRY_COMPARE(worker.streamStatus().recording.phase,qw::RecordingPhase::Completed);
        reply.reset();worker.submit(tune);QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        QVERIFY(!state->direct.load());QVERIFY(state->center.load()>=24000000);
        QVERIFY(reply->tuning && reply->tuning->receiveHz==24010000);
        tune.receiveHz=23990000;reply.reset();worker.submit(tune);
        QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        QVERIFY(state->direct.load());QVERIFY(reply->tuning && reply->tuning->receiveHz==23990000);
    }
    void sigmfMenuAvailability() {
        qw::MainWindow window;window.show();
        auto* resume=window.findChild<QAction*>("resumeReceiverAction");auto* openFile=window.findChild<QAction*>("openSigmfAction");
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* attach=window.findChild<QPushButton*>("openButton");
        QVERIFY(resume&&openFile&&scan&&attach);QVERIFY(!resume->isEnabled());QVERIFY(openFile->isEnabled());
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(attach->isEnabled());attach->click();
        QTRY_VERIFY(openFile->isEnabled());QVERIFY(!resume->isEnabled());
    }
    void sigmfSwitchFromAttachedReceiver() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto base=dir.filePath(QStringLiteral("switch-test"));
        QFile meta(base+QStringLiteral(".sigmf-meta"));QVERIFY(meta.open(QIODevice::WriteOnly));
        meta.write(R"({"global":{"core:datatype":"ci8","core:sample_rate":192000},"captures":[{"core:sample_start":0,"core:frequency":6055000}]})");meta.close();
        QFile data(base+QStringLiteral(".sigmf-data"));QVERIFY(data.open(QIODevice::WriteOnly));
        const QByteArray samples(192000*2*2,'\0');QCOMPARE(data.write(samples),static_cast<qint64>(samples.size()));data.close();
        std::optional<qw::Reply> reply;QObject receiver;
        qw::DeviceWorker worker([&](qw::Reply result) {
            QMetaObject::invokeMethod(&receiver,[&reply,result=std::move(result)]() mutable {reply=std::move(result);},Qt::QueuedConnection);
        });
        worker.submit({qw::Operation::Scan});QTRY_VERIFY(reply && !reply->devices.empty());
        reply.reset();worker.submit({qw::Operation::Open,0});QTRY_VERIFY(reply && reply->device && !reply->device->playback);
        QTRY_VERIFY(worker.streamStatus().active);
        reply.reset();qw::Command originalTune{qw::Operation::Tune};originalTune.receiveHz=100050000;worker.submit(originalTune);
        QTRY_VERIFY(reply && reply->error.empty() && reply->tuning);QCOMPARE(*reply->tuning->receiveHz,100050000.0);
        reply.reset();worker.submit({qw::Operation::OpenSigmf,0,{},dir.filePath("missing.sigmf-meta").toStdString()});
        QTRY_VERIFY(reply.has_value());QVERIFY(!reply->error.empty());QVERIFY(reply->device && !reply->device->playback);QVERIFY(worker.streamStatus().active);
        reply.reset();worker.submit({qw::Operation::StartRecording,0,{},dir.path().toStdString()});
        QTRY_VERIFY(reply && reply->error.empty());QTRY_COMPARE(worker.streamStatus().recording.phase,qw::RecordingPhase::Recording);
        reply.reset();worker.submit({qw::Operation::OpenSigmf,0,{},(base+QStringLiteral(".sigmf-meta")).toStdString()});
        QTRY_VERIFY(reply.has_value());QVERIFY(!reply->error.empty());QVERIFY(reply->device && !reply->device->playback);
        QCOMPARE(worker.streamStatus().recording.phase,qw::RecordingPhase::Recording);
        reply.reset();worker.submit({qw::Operation::StopRecording});QTRY_VERIFY(reply && reply->error.empty());
        QTRY_COMPARE_WITH_TIMEOUT(worker.streamStatus().recording.phase,qw::RecordingPhase::Completed,5000);
        reply.reset();qw::Command demod{qw::Operation::StartDemod,0,{},"null"};demod.mode=qw::DemodMode::AM;demod.bandwidthHz=10000;
        worker.submit(demod);QTRY_VERIFY(reply && reply->error.empty());QTRY_VERIFY(worker.streamStatus().demod.active);
        reply.reset();worker.submit({qw::Operation::StartAudioRecording,0,{},dir.path().toStdString()});
        QTRY_VERIFY(reply && reply->error.empty());QTRY_COMPARE(worker.streamStatus().audioRecording.phase,qw::RecordingPhase::Recording);
        reply.reset();worker.submit({qw::Operation::OpenSigmf,0,{},(base+QStringLiteral(".sigmf-meta")).toStdString()});
        QTRY_VERIFY(reply.has_value());QVERIFY(!reply->error.empty());QVERIFY(reply->device && !reply->device->playback);
        QCOMPARE(worker.streamStatus().audioRecording.phase,qw::RecordingPhase::Recording);
        reply.reset();worker.submit({qw::Operation::StopAudioRecording});QTRY_VERIFY(reply && reply->error.empty());
        QTRY_COMPARE_WITH_TIMEOUT(worker.streamStatus().audioRecording.phase,qw::RecordingPhase::Completed,5000);
        reply.reset();worker.submit({qw::Operation::OpenSigmf,0,{},(base+QStringLiteral(".sigmf-meta")).toStdString()});
        QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());QVERIFY(reply->device && reply->device->playback && reply->canResumeReceiver);
        QTRY_VERIFY(worker.streamStatus().active);
        QTRY_VERIFY_WITH_TIMEOUT(worker.streamStatus().playbackEnded,5000);
        QVERIFY(!worker.streamStatus().active);
        reply.reset();worker.submit({qw::Operation::ResumeReceiver});QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        QVERIFY(reply->device && !reply->device->playback);QVERIFY(reply->tuning && reply->tuning->receiveHz);
        QCOMPARE(*reply->tuning->receiveHz,100050000.0);QVERIFY(!reply->canResumeReceiver);QTRY_VERIFY(worker.streamStatus().active);
        reply.reset();worker.submit({qw::Operation::OpenSigmf,0,{},(base+QStringLiteral(".sigmf-meta")).toStdString()});
        QTRY_VERIFY(reply && reply->device && reply->device->playback && reply->canResumeReceiver);
        reply.reset();worker.submit({qw::Operation::Close});QTRY_VERIFY(reply.has_value());
        QVERIFY(reply->error.empty());QVERIFY(!reply->device);QVERIFY(reply->canResumeReceiver);QVERIFY(!worker.streamStatus().active);
        reply.reset();worker.submit({qw::Operation::ResumeReceiver});QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        QVERIFY(reply->device && !reply->device->playback && !reply->canResumeReceiver);QVERIFY(reply->tuning && reply->tuning->receiveHz);
        QCOMPARE(*reply->tuning->receiveHz,100050000.0);QTRY_VERIFY(worker.streamStatus().active);
        auto state=std::make_shared<AutoSamplingState>();state->identifiable=true;
        std::optional<qw::Reply> missingReply;
        qw::DeviceWorker missingWorker([&](qw::Reply result) {
            QMetaObject::invokeMethod(&receiver,[&missingReply,result=std::move(result)]() mutable {missingReply=std::move(result);},Qt::QueuedConnection);
        },{},[state]{return std::make_unique<AutoSamplingTestBackend>(state);});
        missingWorker.submit({qw::Operation::Scan});QTRY_VERIFY(missingReply && !missingReply->devices.empty());
        missingReply.reset();missingWorker.submit({qw::Operation::Open,0});QTRY_VERIFY(missingReply && missingReply->device);
        missingReply.reset();missingWorker.submit({qw::Operation::OpenSigmf,0,{},(base+QStringLiteral(".sigmf-meta")).toStdString()});
        QTRY_VERIFY(missingReply && missingReply->device && missingReply->device->playback && missingReply->canResumeReceiver);
        state->present=false;
        missingReply.reset();missingWorker.submit({qw::Operation::ResumeReceiver});QTRY_VERIFY(missingReply.has_value());
        QVERIFY(!missingReply->error.empty());QVERIFY(missingReply->device && missingReply->device->playback);
        QVERIFY(missingWorker.streamStatus().active);
        missingReply.reset();missingWorker.submit({qw::Operation::Close});QTRY_VERIFY(missingReply.has_value());
        QVERIFY(!missingReply->device && missingReply->canResumeReceiver);
        missingReply.reset();missingWorker.submit({qw::Operation::ResumeReceiver});QTRY_VERIFY(missingReply.has_value());
        QVERIFY(!missingReply->error.empty());QVERIFY(!missingReply->device && missingReply->canResumeReceiver);
    }
    void sigmfPlaybackIgnoresHardwareOffset() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto base=dir.filePath(QStringLiteral("offset-test"));
        QFile meta(base+QStringLiteral(".sigmf-meta"));QVERIFY(meta.open(QIODevice::WriteOnly));
        meta.write(R"({"global":{"core:datatype":"ci8","core:sample_rate":192000},"captures":[{"core:sample_start":0,"core:frequency":6055000}]})");meta.close();
        QFile data(base+QStringLiteral(".sigmf-data"));QVERIFY(data.open(QIODevice::WriteOnly));
        const QByteArray samples(192000*2*15,'\0');QCOMPARE(data.write(samples),static_cast<qint64>(samples.size()));data.close();
        std::optional<qw::Reply> reply;QObject receiver;
        qw::DeviceWorker worker([&](qw::Reply result) {
            QMetaObject::invokeMethod(&receiver,[&reply,result=std::move(result)]() mutable {reply=std::move(result);},Qt::QueuedConnection);
        });
        worker.submit({qw::Operation::OpenSigmf,0,{},(base+QStringLiteral(".sigmf-meta")).toStdString()});
        QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());QVERIFY(reply->device && reply->device->playback && !reply->canResumeReceiver);
        reply.reset();worker.submit({qw::Operation::ResumeReceiver});QTRY_VERIFY(reply.has_value());QVERIFY(!reply->error.empty());
        QVERIFY(reply->device && reply->device->playback);QVERIFY(worker.streamStatus().active);
        reply.reset();qw::Command start{qw::Operation::StartDemod,0,{},"null"};
        start.mode=qw::DemodMode::ECSS;start.bandwidthHz=10000;start.offsetMode=qw::OffsetMode::Auto;
        worker.submit(start);QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        reply.reset();qw::Command tune{qw::Operation::Tune};tune.receiveHz=6055500;tune.mode=qw::DemodMode::ECSS;
        tune.bandwidthHz=10000;tune.offsetMode=qw::OffsetMode::Auto;
        worker.submit(tune);QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        QVERIFY(reply->tuning && reply->tuning->receiveHz==6055500);
        reply.reset();qw::Command side{qw::Operation::SetEcssSideband};
        side.ecssSideband=qw::EcssSideband::Upper;side.offsetMode=qw::OffsetMode::Auto;
        worker.submit(side);QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        reply.reset();qw::Command width{qw::Operation::SetDemodBandwidth};
        width.bandwidthHz=8000;width.offsetMode=qw::OffsetMode::Auto;
        worker.submit(width);QTRY_VERIFY(reply.has_value());QVERIFY2(reply->error.empty(),reply->error.c_str());
        reply.reset();tune.receiveHz=6200000;
        worker.submit(tune);QTRY_VERIFY(reply.has_value());QVERIFY(!reply->error.empty());
    }
    void transferRoundTrip() {
        qw::Bookmark b;b.name="Station";b.frequency=7100000;b.mode=qw::DemodMode::USB;b.bandwidth=2700;b.ssbLowCut=100;
        qw::BookmarkStore store;store.entries={b};QVERIFY(qw::saveBookmarks(store));QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto path=dir.filePath("bookmarks.json");QVERIFY(qw::writeTransferFile(path,qw::makeTransferDocument(qw::TransferKind::Bookmarks)));
        qw::TransferData data;QVERIFY(qw::readTransferFile(path,qw::TransferKind::Bookmarks,data));QCOMPARE(data.bookmarks.entries.size(),1);QVERIFY(data.bookmarks.entries[0]==b);
        QVERIFY(!qw::readTransferFile(path,qw::TransferKind::Bands,data));QCOMPARE(qw::loadBookmarks().entries.size(),1);
    }
    void sampleBandPlanImport() {
        qw::MainWindow window;window.show();
        auto* region1=window.findChild<QAction*>("importSampleRegion1");
        auto* region2=window.findChild<QAction*>("importSampleRegion2");
        auto* region3=window.findChild<QAction*>("importSampleRegion3");
        QVERIFY(region1&&region2&&region3);
        qw::BandPlan custom;custom.id=QStringLiteral("custom-id");custom.name=QStringLiteral("Custom");custom.lowHz=1000;custom.highHz=2000;custom.stepHz=100;custom.originHz=0;
        QVERIFY(qw::saveBandPlans({custom}));
        const auto import=[&](QAction* action,QMessageBox::ButtonRole role) {
            bool found=false;
            QTimer::singleShot(0,&window,[&] {
                auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if(!box || box->objectName()!=QStringLiteral("importChoice")) {if(box)box->reject();return;}
                for(auto* button:box->buttons())if(box->buttonRole(button)==role) {found=true;button->click();return;}
                box->reject();
            });
            action->trigger();return found;
        };
        QVERIFY(import(region1,QMessageBox::RejectRole));
        QCOMPARE(qw::loadBandPlans().size(),1);
        QVERIFY(import(region1,QMessageBox::AcceptRole));
        const int added=qw::loadBandPlans().size();QVERIFY(added>1);
        QVERIFY(import(region1,QMessageBox::AcceptRole));QCOMPARE(qw::loadBandPlans().size(),added);
        QVERIFY(import(region2,QMessageBox::DestructiveRole));
        auto bands=qw::loadBandPlans();QCOMPARE(bands.size(),34);
        QVERIFY(std::any_of(bands.cbegin(),bands.cend(),[](const auto& b){return b.name==QStringLiteral("1.25m HAM") && b.lowHz==220000000 && b.highHz==225000000;}));
        QVERIFY(std::none_of(bands.cbegin(),bands.cend(),[](const auto& b){return b.id==QStringLiteral("custom-id");}));
        QVERIFY(import(region3,QMessageBox::DestructiveRole));bands=qw::loadBandPlans();QCOMPARE(bands.size(),33);
        QVERIFY(std::none_of(bands.cbegin(),bands.cend(),[](const auto& b){return b.name==QStringLiteral("1.25m HAM");}));
    }
    void resetAllSettings() {
        for(const auto& [accept,removeBookmarks,removeBands]:std::initializer_list<std::tuple<bool,bool,bool>>{
                {false,false,false},{true,false,false},{true,true,false},{true,false,true},{true,true,true}}) {
            QSettings settings;settings.clear();
            settings.setValue("test/setting",42);settings.setValue("devices/test/channel",3);
            settings.setValue("bookmarks/categories",QStringList{"kept"});settings.setValue("bookmarks/entries",QVariantList{QStringLiteral("entry")});
            settings.setValue("bands/plans",QVariantList{QStringLiteral("band")});settings.sync();
            bool dialogSeen=false,unchecked=false;
            {
                qw::MainWindow window;window.show();QSignalSpy restart(&window,&qw::MainWindow::restartRequested);
                auto* action=window.findChild<QAction*>("resetAllAction");QVERIFY(action);
                QTimer::singleShot(0,&window,[&] {
                    auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if(!dialog || dialog->objectName()!=QStringLiteral("resetAllDialog"))return;
                    auto* bookmarks=dialog->findChild<QCheckBox*>("resetBookmarks");auto* bands=dialog->findChild<QCheckBox*>("resetBands");
                    if(!bookmarks || !bands)return;
                    dialogSeen=true;unchecked=!bookmarks->isChecked() && !bands->isChecked();
                    bookmarks->setChecked(removeBookmarks);bands->setChecked(removeBands);
                    if(accept)dialog->accept();else dialog->reject();
                });
                action->trigger();QVERIFY(dialogSeen);QVERIFY(unchecked);QCOMPARE(restart.count(),accept?1:0);
                QVERIFY(settings.contains("test/setting")); // reset occurs after the receiver and window shut down
            }
            settings.sync();
            QCOMPARE(settings.contains("test/setting"),!accept);
            QCOMPARE(settings.contains("devices/test/channel"),!accept);
            QCOMPARE(settings.contains("bookmarks/categories"),!accept || !removeBookmarks);
            QCOMPARE(settings.contains("bookmarks/entries"),!accept || !removeBookmarks);
            QCOMPARE(settings.contains("bands/plans"),!accept || !removeBands);
        }
    }
    void cwMode() {
        {
            qw::MainWindow window;window.show();
            auto* cw=window.findChild<QPushButton*>("modeCw");auto* ecss=window.findChild<QPushButton*>("modeEcss");auto* ssb=window.findChild<QPushButton*>("modeSsb");
            auto* width=window.findChild<QSpinBox*>("cwBandwidth");auto* pitch=window.findChild<QSpinBox*>("cwPitch");
            auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");auto* sink=window.findChild<QComboBox*>("audioSink");
            QVERIFY(cw&&ecss&&ssb&&width&&pitch&&scan&&open&&start&&stop&&sink);
            QVERIFY(ecss->x()<cw->x());QCOMPARE(ecss->y(),cw->y());QVERIFY(ssb->y()>cw->y());cw->click();QCOMPARE(width->value(),500);QCOMPARE(pitch->value(),800);
            QCOMPARE(width->minimum(),100);QCOMPARE(width->maximum(),1000);QCOMPARE(pitch->minimum(),500);QCOMPARE(pitch->maximum(),1000);
            QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(start->isEnabled());
            sink->setCurrentIndex(sink->findData("null"));start->click();QTRY_VERIFY(stop->isEnabled());
            auto* frequency=window.findChild<QLineEdit*>("receiveFrequency");QVERIFY(frequency);const auto before=frequency->text();
            pitch->setValue(950);QCOMPARE(frequency->text(),before);
            width->setValue(135);QMetaObject::invokeMethod(width,"editingFinished");QTRY_VERIFY(stop->isEnabled());QCOMPARE(width->value(),135);
            stop->click();QTRY_VERIFY(start->isEnabled());
        }
        QSettings settings;QCOMPARE(settings.value("demod/cwBandwidth").toInt(),135);QCOMPARE(settings.value("demod/cwPitch").toInt(),950);
        qw::MainWindow restored;QCOMPARE(restored.findChild<QSpinBox*>("cwBandwidth")->value(),135);QCOMPARE(restored.findChild<QSpinBox*>("cwPitch")->value(),950);
    }
    void layoutAndFontSize() {
        {
            qw::MainWindow window;window.show();
            auto* split=window.findChild<QSplitter*>("receiverSplit");
            auto* controls=window.findChild<QScrollArea*>("receiverControls");
            auto* small=window.findChild<QAction*>("fontSizeSmall");
            auto* standard=window.findChild<QAction*>("fontSizeStandard");
            auto* extraSmall=window.findChild<QAction*>("fontSizeExtraSmall");
            auto* frequency=window.findChild<QLineEdit*>("receiveFrequency");
            auto* meter=window.findChild<QWidget*>("sMeter");
            QVERIFY(split&&controls&&small&&standard&&extraSmall&&frequency&&meter);
            const auto normalFont=window.font();const auto frequencyFont=frequency->font();const auto meterFont=meter->font();
            small->trigger();QVERIFY(small->isChecked());QVERIFY(window.font().pointSizeF()<normalFont.pointSizeF());
            const auto smallFont=window.font();extraSmall->trigger();QVERIFY(extraSmall->isChecked());
            QVERIFY(window.font().pointSizeF()<smallFont.pointSizeF());QCOMPARE(QSettings().value("view/fontSizeStep").toInt(),2);
            QCOMPARE(frequency->font(),frequencyFont);QCOMPARE(meter->font(),meterFont);
            split->setSizes({1000,300});QCoreApplication::processEvents();
            QVERIFY(controls->width()<=305);QVERIFY(controls->width()>=300);
            QTRY_COMPARE(controls->horizontalScrollBar()->maximum(),0);
            QCOMPARE(QSettings().value("view/smallFont").toBool(),true);
            standard->trigger();QCOMPARE(window.font(),normalFont);
            small->trigger();
        }
        qw::MainWindow restored;
        QVERIFY(restored.findChild<QAction*>("fontSizeSmall")->isChecked());
        QSettings().remove(QStringLiteral("view/fontSizeStep"));
        qw::MainWindow legacy;
        QVERIFY(legacy.findChild<QAction*>("fontSizeSmall")->isChecked());
        legacy.findChild<QAction*>("fontSizeExtraSmall")->trigger();
        qw::MainWindow extraRestored;
        QVERIFY(extraRestored.findChild<QAction*>("fontSizeExtraSmall")->isChecked());
    }
    void compactControls() {
        qw::MainWindow window;window.resize(1280,960);window.show();
        auto* split=window.findChild<QSplitter*>("receiverSplit");auto* controls=window.findChild<QScrollArea*>("receiverControls");
        auto* tune=window.findChild<QPushButton*>("tuneButton");auto* offset=window.findChild<QPushButton*>("centerOnReceiveButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* demodLabel=window.findChild<QLabel*>("demodActionLabel");
        auto* rescan=window.findChild<QPushButton*>("rescanAudioOutputs");auto* summary=window.findChild<QLabel*>("demodSummary");
        QVERIFY(split&&controls&&tune&&offset&&start&&stop&&demodLabel&&rescan&&summary);
        split->setSizes({950,300});
        rescan->setText(QStringLiteral("Audioausgabegeräte erneut suchen und aktualisieren"));
        QCoreApplication::processEvents();
        QVERIFY(offset->y()>tune->y());QCOMPARE(stop->y(),start->y());QVERIFY(stop->x()>start->x());
        QCOMPARE(demodLabel->text(),QStringLiteral("Demodulation"));QCOMPARE(start->text(),QStringLiteral("Start"));QCOMPARE(stop->text(),QStringLiteral("Stop"));
        QCOMPARE(start->accessibleName(),QStringLiteral("Start demodulation"));QCOMPARE(stop->accessibleName(),QStringLiteral("Stop demodulation"));
        QTRY_VERIFY(start->height()>=start->heightForWidth(start->width()));QTRY_VERIFY(stop->height()>=stop->heightForWidth(stop->width()));
        QVERIFY(rescan->hasHeightForWidth());QVERIFY(rescan->heightForWidth(100)>rescan->heightForWidth(300));
        QCOMPARE(summary->sizePolicy().horizontalPolicy(),QSizePolicy::Ignored);
        QTRY_COMPARE(controls->horizontalScrollBar()->maximum(),0);
        for(const auto* name:{"tuningRow","offsetRow","fftControls","waterfallControls","volumeRow","squelchRowLayout","audioFormatRow"}) {
            auto* row=window.findChild<QHBoxLayout*>(name);QVERIFY2(row,name);
            for(int i=0;i<row->count();++i) {
                auto* item=row->itemAt(i);if(item->spacerItem())continue;
                QVERIFY2(item->alignment().testFlag(Qt::AlignVCenter),name);
            }
        }
        for(const auto& pair:std::initializer_list<std::pair<const char*,const char*>>{{"startAudioRecordingButton","stopAudioRecordingButton"},{"startRecordingButton","stopRecordingButton"}}) {
            auto* first=window.findChild<QPushButton*>(pair.first);auto* second=window.findChild<QPushButton*>(pair.second);
            QVERIFY(first&&second);QVERIFY(second->x()>first->x());
        }
        for(const auto* name:{"demodForm","audioForm"}) {
            auto* form=window.findChild<QFormLayout*>(name);QVERIFY2(form,name);
            QVERIFY2(form->labelAlignment().testFlag(Qt::AlignVCenter),name);
            for(int i=0;i<form->rowCount();++i) {
                auto* label=form->itemAt(i,QFormLayout::LabelRole);auto* field=form->itemAt(i,QFormLayout::FieldRole);
                if(label&&field)if(auto* text=qobject_cast<QLabel*>(label->widget()))QVERIFY2(text->alignment().testFlag(Qt::AlignVCenter),name);
            }
        }
        auto* form=window.findChild<QFormLayout*>("demodForm");auto* bandwidth=window.findChild<QComboBox*>("amBandwidth");
        auto* bandwidthForm=window.findChild<QFormLayout*>("demodBandwidthForm");
        QVERIFY(form&&bandwidth&&bandwidthForm);auto* label=bandwidthForm->labelForField(bandwidth);QVERIFY(label);
        auto* tuningRow=window.findChild<QHBoxLayout*>("tuningRow");QVERIFY(tuningRow);
        auto* frequencyLabel=tuningRow->itemAt(0)->widget();auto* frequency=window.findChild<QLineEdit*>("receiveFrequency");
        QVERIFY(frequencyLabel&&frequency);
        QVERIFY(std::abs(frequencyLabel->mapTo(&window,frequencyLabel->rect().center()).y()-frequency->mapTo(&window,frequency->rect().center()).y())<=1);
        auto* iqCenter=window.findChild<QLabel*>("centerFrequency");auto* dspOffset=window.findChild<QLabel*>("dspOffset");
        QVERIFY(iqCenter&&dspOffset);
        auto* offsetCaption=window.findChild<QLabel*>("frequencyOffsetLabel");QVERIFY(offsetCaption);
        QCOMPARE(offsetCaption->text(),QStringLiteral("IQ frequency offset"));
        const int statusGap=dspOffset->geometry().top()-iqCenter->geometry().bottom()-1;
        QVERIFY(statusGap>=0 && statusGap<=6);
        auto* statusPanel=window.findChild<QWidget*>("tuningFrequencyStatus");QVERIFY(statusPanel);
        const int buttonsRight=std::max(tune->mapTo(&window,tune->rect().topRight()).x(),offset->mapTo(&window,offset->rect().topRight()).x());
        const int statusLeft=statusPanel->mapTo(&window,QPoint()).x();
        QVERIFY2(statusLeft-buttonsRight>=0 && statusLeft-buttonsRight<=12,qPrintable(QString::number(statusLeft-buttonsRight)));
        const int labelCenter=label->mapTo(&window,label->rect().center()).y();
        const int fieldCenter=bandwidth->mapTo(&window,bandwidth->rect().center()).y();
        QVERIFY(std::abs(labelCenter-fieldCenter)<=1);
        bandwidth->setMinimumHeight(70);
        bandwidthForm->invalidate();bandwidthForm->activate();form->invalidate();form->activate();
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(label->mapTo(&window,label->rect().center()).y()-bandwidth->mapTo(&window,bandwidth->rect().center()).y())<=1,2000);
    }
    void translatedCompactControls() {
        const auto directory=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for(const auto* language:{"en","ja","de","fr"}) {
            QTranslator translator;
            if(QString::fromLatin1(language)!=QStringLiteral("en")) {
                QVERIFY2(translator.load(QDir(directory).filePath(QStringLiteral("quadrawave_")+QLatin1String(language)+QStringLiteral(".qm"))),language);
                QCoreApplication::installTranslator(&translator);
            }
            {
                qw::MainWindow window;window.resize(1280,960);window.show();
                auto* split=window.findChild<QSplitter*>("receiverSplit");auto* controls=window.findChild<QScrollArea*>("receiverControls");
                auto* meter=window.findChild<QWidget*>("sMeter");auto* frequency=window.findChild<QLineEdit*>("receiveFrequency");
                auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
                auto* offset=window.findChild<QPushButton*>("centerOnReceiveButton");auto* offsetMode=window.findChild<QComboBox*>("iqOffsetMode");
                auto* statusPanel=window.findChild<QWidget*>("tuningFrequencyStatus");auto* tune=window.findChild<QPushButton*>("tuneButton");
                auto* center=window.findChild<QPushButton*>("centerSpectrumButton");
                QVERIFY(split&&controls&&meter&&frequency&&start&&stop&&offset&&offsetMode&&statusPanel&&tune);
                QVERIFY(center&&center->hasHeightForWidth());
                split->setSizes({950,300});QCoreApplication::processEvents();
                QTRY_VERIFY_WITH_TIMEOUT(center->height()>=center->heightForWidth(center->width()),2000);
                const auto meterRect=QRect(meter->mapTo(&window,QPoint()),meter->size());
                const auto frequencyRect=QRect(frequency->mapTo(&window,QPoint()),frequency->size());
                QVERIFY2(meterRect.top()<frequencyRect.bottom() && frequencyRect.top()<meterRect.bottom(),language);
                const int buttonsRight=std::max(tune->mapTo(&window,tune->rect().topRight()).x(),offset->mapTo(&window,offset->rect().topRight()).x());
                const int statusLeft=statusPanel->mapTo(&window,QPoint()).x();
                QVERIFY2(statusLeft-buttonsRight>=0 && statusLeft-buttonsRight<=12,qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(language)).arg(statusLeft-buttonsRight)));
                QCOMPARE(stop->y(),start->y());QVERIFY2(stop->x()>start->x(),language);
                QTRY_VERIFY_WITH_TIMEOUT(start->height()>=start->heightForWidth(start->width()),2000);
                QTRY_VERIFY_WITH_TIMEOUT(stop->height()>=stop->heightForWidth(stop->width()),2000);
                QTRY_COMPARE_WITH_TIMEOUT(controls->horizontalScrollBar()->maximum(),0,2000);
                auto* record=window.findChild<QPushButton*>("startRecordingButton");QVERIFY(record);
                QTRY_VERIFY_WITH_TIMEOUT(record->height()>=record->heightForWidth(record->width()),2000);
                QVERIFY(offset->hasHeightForWidth());
                QTRY_VERIFY_WITH_TIMEOUT(offset->height()>=offset->heightForWidth(offset->width()),2000);
                offsetMode->setCurrentIndex(offsetMode->findData(static_cast<int>(qw::OffsetMode::Auto)));
                QTRY_VERIFY_WITH_TIMEOUT(offset->height()>=offset->heightForWidth(offset->width()),2000);
                auto* extraSmall=window.findChild<QAction*>("fontSizeExtraSmall");QVERIFY(extraSmall);extraSmall->trigger();QVERIFY(extraSmall->isChecked());
                for(const auto* modeName:{"modeAm","modeEcss","modeSsb","modeCw","modeNfm","modeWfm"}) {
                    auto* mode=window.findChild<QPushButton*>(modeName);QVERIFY(mode);mode->click();QTest::qWait(50);
                    QTRY_COMPARE_WITH_TIMEOUT(controls->horizontalScrollBar()->maximum(),0,2000);
                    for(const auto* fieldName:{"wfmVariant","fmDeemphasis","ssbSidebandRow","ssbLowCut","ssbHighCut","cwBandwidth","cwPitch","ecssSidebandRow","amBandwidth","dspAgc","squelchRow"}) {
                        auto* field=window.findChild<QWidget*>(fieldName);QVERIFY(field);
                        if(!field->isVisible())continue;
                        auto* rowForm=qobject_cast<QFormLayout*>(field->parentWidget()->layout());QVERIFY(rowForm);
                        auto* rowLabel=rowForm->labelForField(field);QVERIFY(rowLabel);
                        QTRY_VERIFY_WITH_TIMEOUT(rowLabel->isVisible(),2000);
                        const int gap=field->geometry().left()-rowLabel->geometry().right()-1;
                        if(field->geometry().top()<=rowLabel->geometry().bottom()) {
                            QVERIFY2(gap>=0 && gap<=rowForm->horizontalSpacing()+1,fieldName);
                            QVERIFY2(rowLabel->width()<=rowLabel->sizeHint().width()+1,qPrintable(QStringLiteral("%1: width %2, hint %3").arg(QLatin1String(fieldName)).arg(rowLabel->width()).arg(rowLabel->sizeHint().width())));
                        } else QVERIFY(field->geometry().top()>rowLabel->geometry().bottom());
                        QVERIFY(field->geometry().bottom()<field->parentWidget()->height());
                    }
                }
            }
            if(QString::fromLatin1(language)!=QStringLiteral("en"))QCoreApplication::removeTranslator(&translator);
        }
    }
    void compactSidebandButtons() {
        const auto directory=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for(const auto* language:{"en","ja","de","fr"}) {
            QTranslator translator;
            if(QString::fromLatin1(language)!=QStringLiteral("en")) {
                QVERIFY2(translator.load(QDir(directory).filePath(QStringLiteral("quadrawave_")+QLatin1String(language)+QStringLiteral(".qm"))),language);
                QCoreApplication::installTranslator(&translator);
            }
            {
                qw::MainWindow window;window.resize(1280,960);window.show();
                auto* split=window.findChild<QSplitter*>("receiverSplit");auto* form=window.findChild<QFormLayout*>("demodForm");
                auto* mode=window.findChild<QPushButton*>("modeSsb");auto* row=window.findChild<QWidget*>("ssbSidebandRow");
                auto* usb=window.findChild<QPushButton*>("ssbUsbButton");auto* lsb=window.findChild<QPushButton*>("ssbLsbButton");
                QVERIFY(split&&form&&mode&&row&&usb&&lsb);split->setSizes({950,300});mode->click();QCoreApplication::processEvents();
                auto* sidebandForm=qobject_cast<QFormLayout*>(row->parentWidget()->layout());QVERIFY(sidebandForm);
                auto* label=sidebandForm->labelForField(row);QVERIFY(label);
                QPushButton reference(QStringLiteral("USB"),&window);reference.setCheckable(true);
                QCOMPARE(usb->sizeHint().height(),reference.sizeHint().height());
                for(auto* button:{usb,lsb}) {
                    QVERIFY(button->minimumSizeHint().width()>=button->fontMetrics().horizontalAdvance(button->text())+8);
                    QVERIFY(button->width()>=button->fontMetrics().horizontalAdvance(button->text())+8);
                }
                int maxLabel=0;
                for(int i=0;i<sidebandForm->rowCount();++i) {
                    auto* item=sidebandForm->itemAt(i,QFormLayout::LabelRole);
                    if(item&&item->widget()&&item->widget()->isVisible())maxLabel=std::max(maxLabel,item->sizeHint().width());
                }
                const auto margins=sidebandForm->contentsMargins();
                const int available=sidebandForm->geometry().width()-margins.left()-margins.right();
                if(maxLabel+row->minimumSizeHint().width()+12<=available) {
                    QTRY_VERIFY_WITH_TIMEOUT(std::abs(label->mapTo(&window,label->rect().center()).y()-row->mapTo(&window,row->rect().center()).y())<=1,2000);
                }
                usb->click();QVERIFY(usb->isChecked());lsb->click();QVERIFY(lsb->isChecked());
                auto* ecss=window.findChild<QPushButton*>("modeEcss");QVERIFY(ecss);ecss->click();
                auto* ecssGroup=window.findChild<QWidget*>("ecssSidebandGroup");auto* ecssRow=window.findChild<QWidget*>("ecssSidebandRow");
                QVERIFY(ecssGroup&&ecssRow);auto* ecssForm=qobject_cast<QFormLayout*>(ecssGroup->layout());QVERIFY(ecssForm);
                auto* ecssLabel=qobject_cast<QLabel*>(ecssForm->labelForField(ecssRow));QVERIFY(ecssLabel);
                QVERIFY(ecssLabel->alignment().testFlag(Qt::AlignVCenter));
                QTRY_VERIFY_WITH_TIMEOUT(ecssRow->isVisible()&&ecssLabel->isVisible(),2000);
                QCoreApplication::processEvents();
                const int ecssAvailable=ecssGroup->width()-ecssForm->contentsMargins().left()-ecssForm->contentsMargins().right();
                if(ecssLabel->sizeHint().width()+ecssRow->minimumSizeHint().width()+12<=ecssAvailable) {
                    QTRY_VERIFY_WITH_TIMEOUT(std::abs(ecssLabel->mapTo(&window,ecssLabel->rect().center()).y()-ecssRow->mapTo(&window,ecssRow->rect().center()).y())<=1,2000);
                    auto* dsb=window.findChild<QPushButton*>("ecssDSBButton");QVERIFY(dsb);
                    QTRY_VERIFY_WITH_TIMEOUT(std::abs(ecssLabel->mapTo(&window,ecssLabel->rect().center()).y()-dsb->mapTo(&window,dsb->rect().center()).y())<=1,2000);
                } else {
                    const int gap=ecssRow->mapTo(&window,QPoint()).y()-(ecssLabel->mapTo(&window,QPoint()).y()+ecssLabel->height());
                    QVERIFY2(gap>=0 && gap<=ecssForm->verticalSpacing(),language);
                }
                for(const auto* name:{"ecssDSBButton","ecssUSBButton","ecssLSBButton"}) {
                    auto* button=window.findChild<QPushButton*>(name);QVERIFY(button&&button->isVisible());
                    QVERIFY(button->width()>=button->fontMetrics().horizontalAdvance(button->text())+8);
                }
                mode->click();QVERIFY(row->isVisible());
                if(QString::fromLatin1(language)==QStringLiteral("en")) {
                    QFont larger=window.font();larger.setPointSizeF(std::max(12.0,larger.pointSizeF()*1.3));window.setFont(larger);
                    QTRY_VERIFY_WITH_TIMEOUT(usb->width()>=usb->fontMetrics().horizontalAdvance(usb->text())+8,2000);
                }
            }
            if(QString::fromLatin1(language)!=QStringLiteral("en"))QCoreApplication::removeTranslator(&translator);
        }
    }
    void ecssBandwidthSpacing() {
        const auto directory=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for(const auto* language:{"en","ja","de","fr"}) {
            QTranslator translator;
            if(QString::fromLatin1(language)!=QStringLiteral("en")) {
                QVERIFY2(translator.load(QDir(directory).filePath(QStringLiteral("quadrawave_")+QLatin1String(language)+QStringLiteral(".qm"))),language);
                QCoreApplication::installTranslator(&translator);
            }
            {
                qw::MainWindow window;window.resize(1280,960);window.show();
                auto* mode=window.findChild<QPushButton*>("modeEcss");auto* group=window.findChild<QWidget*>("demodBandwidthGroup");
                auto* form=window.findChild<QFormLayout*>("demodBandwidthForm");auto* bandwidth=window.findChild<QComboBox*>("amBandwidth");
                auto* outer=window.findChild<QFormLayout*>("demodForm");auto* agc=window.findChild<QComboBox*>("dspAgc");
                QVERIFY(mode&&group&&form&&bandwidth&&outer&&agc);mode->click();QCoreApplication::processEvents();
                auto* label=form->labelForField(bandwidth);QVERIFY(label&&label->isVisible()&&bandwidth->isVisible());
                QTRY_VERIFY_WITH_TIMEOUT(bandwidth->height()>=bandwidth->sizeHint().height(),2000);
                const auto nextGap=[&] {return agc->mapTo(&window,QPoint()).y()-(bandwidth->mapTo(&window,QPoint()).y()+bandwidth->height());};
                QTRY_VERIFY_WITH_TIMEOUT(nextGap()>=0 && nextGap()<=outer->verticalSpacing()+1,2000);
                group->setFixedWidth(label->sizeHint().width()+2);group->updateGeometry();form->invalidate();form->activate();
                QTRY_VERIFY_WITH_TIMEOUT(bandwidth->height()>=bandwidth->sizeHint().height(),2000);
                QVERIFY(label->height()>=label->fontMetrics().height());
                const auto labelTop=label->mapTo(&window,QPoint()).y();const auto fieldTop=bandwidth->mapTo(&window,QPoint()).y();
                QVERIFY2(fieldTop>=labelTop+label->height(),language);
                const int gap=fieldTop-(labelTop+label->height());
                QVERIFY2(gap>=0 && gap<=form->verticalSpacing(),qPrintable(QStringLiteral("%1: gap %2").arg(QLatin1String(language)).arg(gap)));
                QVERIFY2(label->geometry().bottom()<group->height() && bandwidth->geometry().bottom()<group->height(),language);
                QTRY_VERIFY_WITH_TIMEOUT(nextGap()>=0 && nextGap()<=outer->verticalSpacing()+1,2000);
            }
            if(QString::fromLatin1(language)!=QStringLiteral("en"))QCoreApplication::removeTranslator(&translator);
        }
    }
    void demodStatusLines() {
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* summary=window.findChild<QLabel*>("demodSummary");auto* sink=window.findChild<QComboBox*>("audioSink");
        auto* ecss=window.findChild<QPushButton*>("modeEcss");auto* nfm=window.findChild<QPushButton*>("modeNfm");auto* wfm=window.findChild<QPushButton*>("modeWfm");
        auto* variant=window.findChild<QComboBox*>("wfmVariant");QVERIFY(scan&&open&&start&&stop&&summary&&sink&&ecss&&nfm&&wfm&&variant);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(start->isEnabled());
        sink->setCurrentIndex(sink->findData("null"));ecss->click();start->click();
        QTRY_VERIFY(summary->text().contains(QStringLiteral("\nPLL offset")));
        QTRY_VERIFY(nfm->isEnabled());nfm->click();
        QTRY_VERIFY(summary->text().contains(QStringLiteral("Squelch")) && summary->text().contains(QStringLiteral("\n")));
        auto* diagnostics=window.findChild<QLabel*>("demodStatus");QVERIFY(diagnostics);
        QTRY_VERIFY(diagnostics->text().startsWith(QStringLiteral("NFM ·")));
        QTRY_VERIFY(wfm->isEnabled());variant->setCurrentIndex(variant->findData(static_cast<int>(qw::DemodMode::BroadcastFmStereo)));wfm->click();
        QTRY_VERIFY(summary->text().contains(QStringLiteral("19 kHz")) && summary->text().contains(QStringLiteral("\n")));
        QTRY_VERIFY(diagnostics->text().startsWith(QStringLiteral("WFM ·")));
        QTRY_VERIFY(stop->isEnabled());stop->click();
    }
    void spectrumLevelsAndBandLayout() {
        {
            qw::MainWindow window;window.show();QCoreApplication::processEvents();
            auto* spectrum=window.findChild<qw::SpectrumWidget*>("spectrumWidget");
            auto* fft=window.findChild<QComboBox*>("fftSize");auto* band=window.findChild<QComboBox*>("bandSelect");
            auto* edit=window.findChild<QPushButton*>("editBands");
            QVERIFY(spectrum&&fft&&band&&edit);
            QCOMPARE(fft->y(),band->y());QCOMPARE(band->y(),edit->y());QVERIFY(band->x()>fft->x());
            QCOMPARE(spectrum->levelRange(),(std::pair<int,int>{-120,0}));
            spectrum->setLevelRange(-90,-20);QCOMPARE(spectrum->levelRange(),(std::pair<int,int>{-90,-20}));
            spectrum->setLevelRange(-10,-20);QCOMPARE(spectrum->levelRange(),(std::pair<int,int>{-90,-20}));
        }
        {
            qw::MainWindow window;window.show();QCoreApplication::processEvents();
            auto* spectrum=window.findChild<qw::SpectrumWidget*>("spectrumWidget");QVERIFY(spectrum);
            QCOMPARE(spectrum->levelRange(),(std::pair<int,int>{-90,-20}));
            const auto invokeAxis=[&](const char* name,int value) {
                QTimer::singleShot(0,&window,[&,name,value] {
                    auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());QVERIFY(menu);
                    QCOMPARE(menu->actions().at(0)->objectName(),QStringLiteral("spectrumLevelMaximum"));
                    QCOMPARE(menu->actions().at(1)->objectName(),QStringLiteral("spectrumLevelMinimum"));
                    auto* action=menu->findChild<QAction*>(name);QVERIFY(action);
                    if(value!=999) QTimer::singleShot(0,&window,[value] {
                        auto* dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());QVERIFY(dialog);
                        dialog->setIntValue(value);dialog->accept();
                    });
                    QTest::mouseClick(menu,Qt::LeftButton,Qt::NoModifier,menu->actionGeometry(action).center());
                });
                const QPoint pos(2,static_cast<int>(spectrum->plotRect().top()+8));
                QContextMenuEvent event(QContextMenuEvent::Mouse,pos,spectrum->mapToGlobal(pos));
                QApplication::sendEvent(spectrum,&event);
            };
            invokeAxis("spectrumLevelMinimum",-110);QCOMPARE(spectrum->levelRange(),(std::pair<int,int>{-110,-20}));
            invokeAxis("spectrumLevelMaximum",10);QCOMPARE(spectrum->levelRange(),(std::pair<int,int>{-110,10}));
            invokeAxis("spectrumLevelReset",999);QCOMPARE(spectrum->levelRange(),(std::pair<int,int>{-120,0}));
        }
        QCOMPARE(QSettings().value("fft/levelLow").toInt(),-120);
        QCOMPARE(QSettings().value("fft/levelHigh").toInt(),0);
    }
    void cwBookmark() {
        qw::Bookmark b;b.name="CW";b.frequency=7030000;b.mode=qw::DemodMode::CW;b.bandwidth=100;b.cwPitch=950;QVERIFY(b.valid());
        qw::BookmarkStore store;store.entries={b};QVERIFY(qw::saveBookmarks(store));QVERIFY(qw::loadBookmarks().entries[0]==b);
        qw::TransferData data;QVERIFY(qw::readTransferDocument(qw::makeTransferDocument(qw::TransferKind::Bookmarks),qw::TransferKind::Bookmarks,data));QVERIFY(data.bookmarks.entries[0]==b);
        auto old=qw::makeTransferDocument(qw::TransferKind::Bookmarks);auto entries=old.value("entries").toArray();auto entry=entries[0].toObject();entry.remove("cwPitch");entries[0]=entry;old.insert("entries",entries);
        QVERIFY(qw::readTransferDocument(old,qw::TransferKind::Bookmarks,data));QCOMPARE(data.bookmarks.entries[0].cwPitch,800);
        QStringList categories;bool pitchChecked=false;
        QTimer::singleShot(0,this,[&]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;
            auto* pitch=dialog->findChild<QComboBox*>("bookmarkCwPitch");
            pitch->setEditText(QStringLiteral("1001"));pitchChecked=!pitch->lineEdit()->hasAcceptableInput();
            pitch->setEditText(QStringLiteral("650"));pitchChecked=pitchChecked && pitch->lineEdit()->hasAcceptableInput();
            dialog->findChild<QSpinBox*>("bookmarkBandwidth")->setValue(200);dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();});
        const auto edited=qw::addBookmarkDialog(nullptr,b,categories);QVERIFY(pitchChecked);QVERIFY(edited);QCOMPARE(edited->bandwidth,200);QCOMPARE(edited->cwPitch,650);
        qw::BandPlan band;band.id="cw";band.name="CW";band.lowHz=7000000;band.highHz=7100000;band.originHz=7000000;band.mode=qw::DemodMode::CW;band.bandwidthHz=100;QVERIFY(band.valid());
    }
    void bookmarkBandwidthPresets() {
        qw::Bookmark b;b.name="Custom";b.frequency=7100000;b.mode=qw::DemodMode::AM;b.bandwidth=6250;
        QStringList categories;bool checked=false;
        QTimer::singleShot(0,this,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;
            auto* mode=dialog->findChild<QComboBox*>("bookmarkMode");auto* preset=dialog->findChild<QComboBox*>("bookmarkBandwidthPreset");
            if(!mode || !preset){dialog->reject();return;}
            checked=preset->currentData().toInt()==6250 && preset->findData(6250)>=0;
            mode->setCurrentIndex(mode->findData(static_cast<int>(qw::DemodMode::NBFM)));
            checked=checked && preset->currentData().toInt()==12500;
            preset->setCurrentIndex(preset->findData(20000));
            mode->setCurrentIndex(mode->findData(static_cast<int>(qw::DemodMode::AM)));
            checked=checked && preset->currentData().toInt()==6250;
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        const auto edited=qw::addBookmarkDialog(nullptr,b,categories);QVERIFY(checked);QVERIFY(edited);QCOMPARE(edited->bandwidth,6250);
    }
    void receiverLifecycle() {
        qw::MainWindow window;window.show();auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* close=window.findChild<QPushButton*>("closeButton");auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* sink=window.findChild<QComboBox*>("audioSink");QVERIFY(scan&&open&&close&&start&&stop&&sink);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(start->isEnabled());
        sink->setCurrentIndex(sink->findData(QStringLiteral("null")));start->click();QTRY_VERIFY(stop->isEnabled());
        auto* settingsAction=window.findChild<QAction*>("deviceSettingsAction");auto* dock=window.findChild<QDockWidget*>("deviceSettingsDock");
        QVERIFY(settingsAction&&dock);settingsAction->trigger();QTRY_VERIFY(dock->isVisible());dock->close();
        QTest::qWait(300);QVERIFY(stop->isEnabled());QVERIFY(close->isEnabled());
        stop->click();QTRY_VERIFY(start->isEnabled());QTRY_VERIFY(close->isEnabled());close->click();QTRY_VERIFY(scan->isEnabled());
    }
    // Restore the old worker lifecycle check for live writes and failed writes.
    void liveWritePolicy() {
        std::optional<qw::Reply> reply;
        QObject receiver;
        qw::DeviceWorker worker([&](qw::Reply result) {
            QMetaObject::invokeMethod(&receiver,[&reply,result=std::move(result)]() mutable {reply=std::move(result);},Qt::QueuedConnection);
        });
        worker.submit({qw::Operation::Scan});QTRY_VERIFY(reply.has_value());
        reply.reset();worker.submit({qw::Operation::Open,0});QTRY_VERIFY(reply&&reply->device);
        QTRY_VERIFY(worker.streamStatus().received>0);
        reply.reset();worker.submit({qw::Operation::Write,0,"rate","2000000"});
        QTRY_VERIFY(reply&&reply->error.empty());QCOMPARE(reply->device->tuning.sampleRateHz.value(),2000000.0);
        QVERIFY(worker.streamStatus().active);const auto before=worker.streamStatus().received;
        reply.reset();worker.submit({qw::Operation::Write,0,"gain","999"});
        QTRY_VERIFY(reply&&!reply->error.empty());QVERIFY(worker.streamStatus().active);
        reply.reset();worker.submit({qw::Operation::Write,0,"gain","6"});
        QTRY_VERIFY(reply&&reply->error.empty());QVERIFY(worker.streamStatus().active);
        QTRY_VERIFY(worker.streamStatus().received>before);
        reply.reset();worker.submit({qw::Operation::Close});QTRY_VERIFY(reply&&reply->error.empty());
        const auto final=worker.streamStatus();QVERIFY(!final.active);QVERIFY(final.received>before);
        QCOMPARE(final.consumed+final.queueDropped,final.received);
        QVERIFY(final.elapsedSeconds>0);QVERIFY(final.averageRate>0);
        QCOMPARE(final.averageRate,static_cast<double>(final.received)/final.elapsedSeconds);
        QTest::qWait(100);const auto held=worker.streamStatus();
        QCOMPARE(held.elapsedSeconds,final.elapsedSeconds);QCOMPARE(held.averageRate,final.averageRate);
    }
    void recordingLiveGainAndBlockedRate() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        std::optional<qw::Reply> reply;QObject receiver;
        qw::DeviceWorker worker([&](qw::Reply result) {
            QMetaObject::invokeMethod(&receiver,[&reply,result=std::move(result)]() mutable {reply=std::move(result);},Qt::QueuedConnection);
        });
        worker.submit({qw::Operation::Scan});QTRY_VERIFY(reply.has_value());
        reply.reset();worker.submit({qw::Operation::Open,0});QTRY_VERIFY(reply&&reply->device);
        QTRY_VERIFY(worker.streamStatus().received>0);
        reply.reset();worker.submit({qw::Operation::StartRecording,0,{},dir.path().toStdString()});
        QTRY_VERIFY(reply&&reply->error.empty());QTRY_COMPARE(worker.streamStatus().recording.phase,qw::RecordingPhase::Recording);
        QTest::qWait(120); // Capture the original simulated gain before changing it.
        reply.reset();worker.submit({qw::Operation::Write,0,"rate","2000000"});
        QTRY_VERIFY(reply&&!reply->error.empty());
        QCOMPARE(worker.streamStatus().recording.phase,qw::RecordingPhase::Recording);
        reply.reset();worker.submit({qw::Operation::Write,0,"gain","6"});
        QTRY_VERIFY(reply&&reply->error.empty());
        reply.reset();worker.submit({qw::Operation::Write,0,"device:digital_agc","true"});
        QTRY_VERIFY(reply&&reply->error.empty());
        QCOMPARE(worker.streamStatus().recording.phase,qw::RecordingPhase::Recording);
        reply.reset();worker.submit({qw::Operation::Write,0,"device:example","true"});
        QTRY_VERIFY(reply&&!reply->error.empty());
        QCOMPARE(worker.streamStatus().recording.phase,qw::RecordingPhase::Recording);
        QTRY_VERIFY_WITH_TIMEOUT(worker.streamStatus().rms>0.55,5000);
        reply.reset();worker.submit({qw::Operation::StopRecording});QTRY_VERIFY(reply&&reply->error.empty());
        QTRY_COMPARE_WITH_TIMEOUT(worker.streamStatus().recording.phase,qw::RecordingPhase::Completed,5000);
        QVERIFY(worker.streamStatus().active);
        const auto base=QString::fromStdString(worker.streamStatus().recording.basePath);
        QFile data(base+QStringLiteral(".sigmf-data"));QVERIFY(data.open(QIODevice::ReadOnly));QVERIFY(data.size()>16);
        const auto magnitude=[](const QByteArray& sample) {
            const float i=std::bit_cast<float>(qFromLittleEndian<quint32>(sample.constData()));
            const float q=std::bit_cast<float>(qFromLittleEndian<quint32>(sample.constData()+4));
            return std::hypot(i,q);
        };
        const auto first=data.read(8);QCOMPARE(first.size(),8);QVERIFY(data.seek(data.size()-8));const auto last=data.read(8);QCOMPARE(last.size(),8);
        QVERIFY(std::abs(magnitude(first)-0.5f)<0.0001f);
        QVERIFY(std::abs(magnitude(last)-0.561009f)<0.0001f);
    }
    void gainSliderKeyboardFocus() {
        qw::MainWindow window;window.show();
        auto* action=window.findChild<QAction*>("deviceSettingsAction");auto* dock=window.findChild<QDockWidget*>("deviceSettingsDock");
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");auto* close=window.findChild<QPushButton*>("closeButton");
        QVERIFY(action&&dock&&scan&&open&&close);action->trigger();
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(close->isEnabled());
        auto* slider=window.findChild<QSlider*>("gain");QVERIFY(slider&&slider->isEnabled());
        dock->activateWindow();QTRY_COMPARE(QApplication::activeWindow(),static_cast<QWidget*>(dock));slider->setFocus();QVERIFY(slider->hasFocus());
        const auto step=[&](Qt::Key key,const QString& expected) {
            QPointer<QSlider> previous=window.findChild<QSlider*>("gain");QVERIFY(previous&&previous->hasFocus());
            QTest::keyClick(previous,key);QTRY_VERIFY_WITH_TIMEOUT(previous.isNull(),5000);
            auto* current=window.findChild<QSlider*>("gain");QVERIFY(current);
            QTRY_VERIFY_WITH_TIMEOUT(current->hasFocus(),2000);
            QCOMPARE(window.findChild<QLabel*>("value:gain")->text(),expected);
        };
        step(Qt::Key_Right,QStringLiteral("5.5 dB"));step(Qt::Key_Up,QStringLiteral("6 dB"));step(Qt::Key_Left,QStringLiteral("5.5 dB"));step(Qt::Key_Down,QStringLiteral("5 dB"));
        slider=window.findChild<QSlider*>("gain");QVERIFY(slider&&slider->hasFocus());
        QPointer<QSlider> beforeClick=slider;
        QTest::mouseClick(slider,Qt::LeftButton,Qt::NoModifier,QPoint(slider->width()-3,slider->height()/2));
        QTRY_VERIFY_WITH_TIMEOUT(beforeClick.isNull(),5000);
        slider=window.findChild<QSlider*>("gain");QVERIFY(slider);QTRY_VERIFY_WITH_TIMEOUT(slider->hasFocus(),2000);
        const int afterClick=slider->value();QVERIFY(afterClick>slider->minimum());
        QPointer<QSlider> afterMouse=slider;QTest::keyClick(slider,Qt::Key_Left);QTRY_VERIFY_WITH_TIMEOUT(afterMouse.isNull(),5000);
        slider=window.findChild<QSlider*>("gain");QVERIFY(slider);QCOMPARE(slider->value(),afterClick-1);QTRY_VERIFY(slider->hasFocus());
        slider=window.findChild<QSlider*>("gain");QVERIFY(slider&&slider->hasFocus());
        auto* timer=slider->parentWidget()->findChild<QTimer*>();QVERIFY(timer);
        QPointer<QSlider> previous=slider;slider->setValue(slider->value()+1);timer->stop();
        QVERIFY(QMetaObject::invokeMethod(timer,"timeout",Qt::DirectConnection));
        window.activateWindow();QTRY_COMPARE(QApplication::activeWindow(),static_cast<QWidget*>(&window));
        QTRY_VERIFY_WITH_TIMEOUT(previous.isNull(),5000);
        auto* current=window.findChild<QSlider*>("gain");QVERIFY(current);QVERIFY(!current->hasFocus());
        QCOMPARE(QApplication::activeWindow(),static_cast<QWidget*>(&window));
    }
    void automaticGainRestoresManual() {
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* close=window.findChild<QPushButton*>("closeButton");
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(close->isEnabled());
        QTRY_VERIFY(window.findChild<QCheckBox*>("agc"));
        QCOMPARE(window.findChild<QLabel*>("value:gain")->text(),QStringLiteral("5 dB"));
        window.findChild<QCheckBox*>("agc")->click();
        QTRY_COMPARE(window.findChild<QLabel*>("value:gain")->text(),QStringLiteral("-2 dB"));
        QTRY_VERIFY(close->isEnabled());close->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(close->isEnabled());
        QTRY_VERIFY(window.findChild<QCheckBox*>("agc") && window.findChild<QCheckBox*>("agc")->isChecked());
        window.findChild<QCheckBox*>("agc")->click();
        QTRY_COMPARE(window.findChild<QLabel*>("value:gain")->text(),QStringLiteral("5 dB"));
        QCOMPARE(window.findChild<QLabel*>("value:gain:tuner")->text(),QStringLiteral("0 dB"));
    }
    void receiverChannelProfile() {
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* close=window.findChild<QPushButton*>("closeButton");QVERIFY(scan&&open&&close);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(close->isEnabled());
        auto* channel=window.findChild<QComboBox*>("channelSelector");QVERIFY(channel&&channel->count()>1);
        channel->setCurrentIndex(1);QMetaObject::invokeMethod(channel,"activated",Qt::DirectConnection,Q_ARG(int,1));
        QTRY_VERIFY(close->isEnabled());QTRY_VERIFY(window.findChild<QComboBox*>("channelSelector")->currentIndex()==1);
        auto* rate=window.findChild<QComboBox*>("rate");QVERIFY(rate);const int fast=rate->findData("2000000");QVERIFY(fast>=0);
        rate->setCurrentIndex(fast);QMetaObject::invokeMethod(rate,"activated",Qt::DirectConnection,Q_ARG(int,fast));
        QTRY_VERIFY(close->isEnabled());QTRY_COMPARE(window.findChild<QComboBox*>("rate")->currentData().toString(),QStringLiteral("2000000"));
        close->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(close->isEnabled());
        QCOMPARE(window.findChild<QComboBox*>("channelSelector")->currentIndex(),1);
        QCOMPARE(window.findChild<QComboBox*>("rate")->currentData().toString(),QStringLiteral("2000000"));
    }
    void smallFixedIqOffset() {
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* apply=window.findChild<QPushButton*>("centerOnReceiveButton");auto* mode=window.findChild<QComboBox*>("iqOffsetMode");
        auto* fixed=window.findChild<QSpinBox*>("iqOffsetFixed");auto* bandwidth=window.findChild<QComboBox*>("amBandwidth");
        auto* actual=window.findChild<QLabel*>("dspOffset");QVERIFY(scan&&open&&apply&&mode&&fixed&&bandwidth&&actual);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(actual->text()!=QStringLiteral("—"));
        const int bw=bandwidth->findData(8000);QVERIFY(bw>=0);bandwidth->setCurrentIndex(bw);
        mode->setCurrentIndex(mode->findData(static_cast<int>(qw::OffsetMode::Fixed)));fixed->setValue(8000);
        QTRY_VERIFY(apply->isEnabled());apply->click();QTRY_COMPARE_WITH_TIMEOUT(actual->text(),QStringLiteral("+8 kHz"),5000);
        QVERIFY(!window.findChild<QLabel*>("mainDeviceError")->isVisible());
    }
    void iqInputLevel() {
        qw::MainWindow window;window.show();
        auto* level=window.findChild<QLabel*>("iqInputLevel");auto* scan=window.findChild<QPushButton*>("scanButton");
        auto* open=window.findChild<QPushButton*>("openButton");auto* close=window.findChild<QPushButton*>("closeButton");
        QVERIFY(level&&scan&&open&&close);QVERIFY(level->text().contains(QStringLiteral("—")));
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();
        QTRY_VERIFY_WITH_TIMEOUT(level->text().contains(QStringLiteral("-6.0")),5000);
        QVERIFY(level->text().contains(QStringLiteral("Peak -6.0 dBFS")));
        QTRY_VERIFY(close->isEnabled());close->click();
        QTRY_VERIFY_WITH_TIMEOUT(level->text().contains(QStringLiteral("—")),5000);
    }
    void bookmarkFromWideFmAtLowRate() {
        qw::Bookmark bookmark;bookmark.name="AM station";bookmark.category="AM";bookmark.frequency=101000000;bookmark.mode=qw::DemodMode::AM;bookmark.bandwidth=6000;
        qw::BookmarkStore store;store.categories={"AM"};store.entries={bookmark};QVERIFY(qw::saveBookmarks(store));
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* offset=window.findChild<QComboBox*>("iqOffsetMode");auto* sink=window.findChild<QComboBox*>("audioSink");
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(start->isEnabled());
        sink->setCurrentIndex(sink->findData("null"));offset->setCurrentIndex(offset->findData(static_cast<int>(qw::OffsetMode::Auto)));
        window.findChild<QPushButton*>("modeWfm")->click();start->click();QTRY_VERIFY(stop->isEnabled());
        auto* rate=window.findChild<QComboBox*>("rate");QVERIFY(rate);const int low=rate->findData("250000");QVERIFY(low>=0);
        rate->setCurrentIndex(low);QMetaObject::invokeMethod(rate,"activated",Qt::DirectConnection,Q_ARG(int,low));
        QTRY_VERIFY(window.findChild<QComboBox*>("rate") && window.findChild<QComboBox*>("rate")->currentData().toString()=="250000");
        QTRY_VERIFY(window.findChild<QPushButton*>("modeWfm")->isEnabled());
        auto* list=window.findChild<QTreeWidget*>("bookmarkList");QVERIFY(list && list->topLevelItemCount());
        auto* item=list->topLevelItem(0)->child(0);QVERIFY(item);
        QMetaObject::invokeMethod(list,"itemClicked",Qt::DirectConnection,Q_ARG(QTreeWidgetItem*,item),Q_ARG(int,0));
        QTRY_VERIFY(window.findChild<QPushButton*>("modeAm")->isChecked());
        QTRY_VERIFY(stop->isEnabled());
        QVERIFY(window.findChild<QLineEdit*>("receiveFrequency")->text().contains(QStringLiteral("101")));
        QVERIFY(!window.findChild<QLabel*>("mainDeviceError")->isVisible());
    }
    void iqRecordingDirectoryOpensOnce() {
        qw::MainWindow window;window.show();
        auto* choose=window.findChild<QPushButton*>("chooseRecordingDirectory");QVERIFY(choose);
        int opened=0;QTimer closer;
        connect(&closer,&QTimer::timeout,&window,[&] {
            if(auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {++opened;dialog->reject();}
        });
        closer.start(20);choose->click();closer.stop();
        QCOMPARE(opened,1);
    }
    void iqRecordingFormat() {
        QTemporaryDir dir;QVERIFY(dir.isValid());QSettings().setValue(QStringLiteral("sigmf/directory"),dir.path());
        {
            qw::MainWindow window;window.show();
            auto* format=window.findChild<QComboBox*>("iqRecordingFormat");auto* scan=window.findChild<QPushButton*>("scanButton");
            auto* open=window.findChild<QPushButton*>("openButton");auto* start=window.findChild<QPushButton*>("startRecordingButton");auto* stop=window.findChild<QPushButton*>("stopRecordingButton");
            QVERIFY(format&&scan&&open&&start&&stop);QCOMPARE(format->count(),3);QCOMPARE(format->currentText(),QStringLiteral("CF32"));
            format->setCurrentIndex(format->findData(static_cast<int>(qw::IqRecordingFormat::Ci8)));
            QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(start->isEnabled());
            start->click();QTRY_VERIFY(stop->isEnabled());QVERIFY(!format->isEnabled());
            QTest::qWait(100);stop->click();
            QTRY_VERIFY_WITH_TIMEOUT(!QDir(dir.path()).entryList({QStringLiteral("*.sigmf-meta")},QDir::Files).isEmpty(),5000);
            const auto filename=QDir(dir.path()).entryList({QStringLiteral("*.sigmf-meta")},QDir::Files).first();
            QFile meta(QDir(dir.path()).filePath(filename));QVERIFY(meta.open(QIODevice::ReadOnly));
            QCOMPARE(QJsonDocument::fromJson(meta.readAll()).object().value("global").toObject().value("core:datatype").toString(),QStringLiteral("ci8"));
        }
        qw::MainWindow restored;QCOMPARE(restored.findChild<QComboBox*>("iqRecordingFormat")->currentData().toInt(),static_cast<int>(qw::IqRecordingFormat::Ci8));
    }
    // Restores the historical recording lifecycle and error isolation checks.
    void recordingFinalizesAndFailureKeepsIqRunning() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        QSettings settings;settings.setValue(QStringLiteral("sigmf/directory"),dir.path());
        {
            qw::MainWindow window;window.show();
            auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
            auto* close=window.findChild<QPushButton*>("closeButton");auto* record=window.findChild<QPushButton*>("startRecordingButton");
            auto* stop=window.findChild<QPushButton*>("stopRecordingButton");auto* iq=window.findChild<QLabel*>("iqStreamStatus");
            QVERIFY(scan&&open&&close&&record&&stop&&iq);
            QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(record->isEnabled());
            record->click();QTRY_VERIFY(stop->isEnabled());QTest::qWait(100);
            QTRY_VERIFY(close->isEnabled());close->click();QTRY_VERIFY(open->isEnabled());
            QTRY_COMPARE(QDir(dir.path()).entryList({QStringLiteral("*.sigmf-meta")},QDir::Files).size(),1);
            QCOMPARE(QDir(dir.path()).entryList({QStringLiteral("*.sigmf-data")},QDir::Files).size(),1);
            QVERIFY(iq->text().contains(QStringLiteral("Stopped")));
        }
        const auto missing=dir.filePath(QStringLiteral("missing"));
        settings.setValue(QStringLiteral("sigmf/directory"),missing);
        {
            qw::MainWindow window;window.show();
            auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
            auto* record=window.findChild<QPushButton*>("startRecordingButton");auto* status=window.findChild<QTextEdit*>("recordingStatus");
            auto* iq=window.findChild<QLabel*>("iqStreamStatus");QVERIFY(scan&&open&&record&&status&&iq);
            QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(record->isEnabled());
            record->click();QTRY_VERIFY_WITH_TIMEOUT(status->toPlainText().contains(QStringLiteral("Recording stopped with error")),5000);
            QTRY_VERIFY(window.findChild<QMessageBox*>("iqRecordingErrorPopup"));
            QTRY_VERIFY(iq->text().contains(QStringLiteral("Receiving")));
        }
    }
    void audioRecordingFollowsVolume() {
        // The simulated carrier is always 10 kHz above its IQ center.
        // Keep the known center for this audio-level test.
        QSettings().setValue(QStringLiteral("tuning/offsetMode"),static_cast<int>(qw::OffsetMode::Off));
        QTemporaryDir dir;QVERIFY(dir.isValid());QSettings().setValue(QStringLiteral("audioRecording/directory"),dir.path());
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* tune=window.findChild<QPushButton*>("tuneButton");auto* frequency=window.findChild<QLineEdit*>("receiveFrequency");
        auto* ssb=window.findChild<QPushButton*>("modeSsb");auto* agc=window.findChild<QComboBox*>("dspAgc");
        auto* demod=window.findChild<QPushButton*>("startDemodButton");auto* stopDemod=window.findChild<QPushButton*>("stopDemodButton");
        auto* start=window.findChild<QPushButton*>("startAudioRecordingButton");auto* stop=window.findChild<QPushButton*>("stopAudioRecordingButton");
        auto* volume=window.findChild<QSlider*>("afVolume");auto* sink=window.findChild<QComboBox*>("audioSink");
        QVERIFY(scan&&open&&tune&&frequency&&ssb&&agc&&demod&&stopDemod&&start&&stop&&volume&&sink);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(tune->isEnabled());
        ssb->click();agc->setCurrentIndex(agc->findData(static_cast<int>(qw::DspAgcMode::Off)));
        frequency->setText(QStringLiteral("100009000"));tune->click();QTRY_VERIFY(demod->isEnabled());
        sink->setCurrentIndex(sink->findData("null"));demod->click();QTRY_VERIFY(stopDemod->isEnabled());
        volume->setValue(volume->minimum());QTRY_VERIFY(start->isEnabled());start->click();QTRY_VERIFY(stop->isEnabled());
        auto names=QDir(dir.path()).entryList({QStringLiteral("*.wav")},QDir::Files,QDir::Name);QCOMPARE(names.size(),1);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(QDir(dir.path()).filePath(names[0])).size()>2048,10000);
        stop->click();QTRY_VERIFY(start->isEnabled());
        QFile silent(QDir(dir.path()).filePath(names[0]));QVERIFY(silent.open(QIODevice::ReadOnly));const auto muted=silent.readAll().mid(44);
        QVERIFY(muted.size()>1000);QVERIFY(std::all_of(muted.begin(),muted.end(),[](char c){return c==0;}));
        volume->setValue(0);start->click();QTRY_VERIFY(stop->isEnabled());
        names=QDir(dir.path()).entryList({QStringLiteral("*.wav")},QDir::Files,QDir::Name);QCOMPARE(names.size(),2);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(QDir(dir.path()).filePath(names[1])).size()>2048,10000);
        stop->click();QTRY_VERIFY(start->isEnabled());
        QFile audible(QDir(dir.path()).filePath(names[1]));QVERIFY(audible.open(QIODevice::ReadOnly));const auto data=audible.readAll().mid(44);
        QVERIFY2(data.size()>1000,qPrintable(QStringLiteral("recorded size %1: %2, %3").arg(data.size()).arg(names[0],names[1])));QVERIFY(std::any_of(data.begin(),data.end(),[](char c){return c!=0;}));
    }
    void audioRecordingStartFailure() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        QSettings().setValue(QStringLiteral("audioRecording/directory"),dir.filePath(QStringLiteral("missing")));
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* demod=window.findChild<QPushButton*>("startDemodButton");auto* start=window.findChild<QPushButton*>("startAudioRecordingButton");
        auto* status=window.findChild<QTextEdit*>("audioRecordingStatus");
        auto* sink=window.findChild<QComboBox*>("audioSink");QVERIFY(scan&&open&&demod&&start&&status&&sink);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();
        sink->setCurrentIndex(sink->findData("null"));QTRY_VERIFY(demod->isEnabled());demod->click();
        QTRY_VERIFY(start->isEnabled());start->click();
        QTRY_VERIFY(window.findChild<QMessageBox*>("audioRecordingErrorPopup"));
        QTRY_VERIFY(status->toPlainText().contains(QStringLiteral("directory does not exist")));
        QTest::qWait(600);
        QCOMPARE(window.findChildren<QMessageBox*>("audioRecordingErrorPopup").size(),1);
    }
    void recordingDoesNotExpandPane() {
        QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto path=dir.filePath(QString(180,QLatin1Char('x')));QVERIFY(QDir().mkpath(path));
        QSettings settings;settings.setValue(QStringLiteral("sigmf/directory"),path);settings.setValue(QStringLiteral("audioRecording/directory"),path);
        qw::MainWindow window;window.resize(1280,960);window.show();
        auto* split=window.findChild<QSplitter*>("receiverSplit");auto* pane=window.findChild<QScrollArea*>("receiverControls");
        auto* iqDir=window.findChild<QTextEdit*>("iqRecordingDirectory");auto* afDir=window.findChild<QTextEdit*>("audioRecordingDirectory");
        auto* iqStatus=window.findChild<QTextEdit*>("recordingStatus");auto* afStatus=window.findChild<QTextEdit*>("audioRecordingStatus");
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* startIq=window.findChild<QPushButton*>("startRecordingButton");auto* stopIq=window.findChild<QPushButton*>("stopRecordingButton");
        auto* startDemod=window.findChild<QPushButton*>("startDemodButton");auto* stopDemod=window.findChild<QPushButton*>("stopDemodButton");
        auto* startAf=window.findChild<QPushButton*>("startAudioRecordingButton");auto* stopAf=window.findChild<QPushButton*>("stopAudioRecordingButton");
        auto* sink=window.findChild<QComboBox*>("audioSink");
        auto* openSigmf=window.findChild<QAction*>("openSigmfAction");
        QVERIFY(split&&pane&&iqDir&&afDir&&iqStatus&&afStatus&&scan&&open&&startIq&&stopIq&&startDemod&&stopDemod&&startAf&&stopAf&&sink&&openSigmf);
        split->setSizes({950,300});QCoreApplication::processEvents();
        const int originalWidth=pane->width();QVERIFY(originalWidth<=305);
        QCOMPARE(iqDir->toPlainText(),QDir::toNativeSeparators(path));QCOMPARE(afDir->toPlainText(),QDir::toNativeSeparators(path));
        window.findChild<QPushButton*>("iqRecordingDetailsButton")->click();
        window.findChild<QPushButton*>("audioRecordingDetailsButton")->click();
        QCoreApplication::processEvents();
        QVERIFY(iqDir->height()>iqDir->fontMetrics().height());QVERIFY(afDir->height()>afDir->fontMetrics().height());
        QTRY_COMPARE(pane->horizontalScrollBar()->maximum(),0);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(startIq->isEnabled());
        QVERIFY(openSigmf->isEnabled());
        startIq->click();QTRY_VERIFY(stopIq->isEnabled());
        QVERIFY(!openSigmf->isEnabled());
        QVERIFY(window.findChild<QLabel*>("iqRecordingIndicator")->isVisible());
        QVERIFY(!window.findChild<QPushButton*>("chooseRecordingDirectory")->isEnabled());
        auto* iqDialog=window.findChild<QDialog*>("iqRecordingDetails");
        auto* iqButtons=window.findChild<QDialogButtonBox*>("iqRecordingDetailsButtons");QVERIFY(iqDialog&&iqButtons&&iqButtons->button(QDialogButtonBox::Ok));
        iqButtons->button(QDialogButtonBox::Ok)->click();QVERIFY(!iqDialog->isVisible());QVERIFY(stopIq->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(iqStatus->toPlainText().contains(path),5000);
        for(const auto* field:{"Started:","Directory:","File:","File size:","Elapsed:","Format:"})
            QVERIFY2(iqStatus->toPlainText().contains(QString::fromLatin1(field)),field);
        QVERIFY(iqStatus->height()>iqStatus->fontMetrics().height()*2);
        QCOMPARE(pane->width(),originalWidth);QCOMPARE(pane->horizontalScrollBar()->maximum(),0);
        sink->setCurrentIndex(sink->findData("null"));QTRY_VERIFY(startDemod->isEnabled());startDemod->click();QTRY_VERIFY(stopDemod->isEnabled());
        QTRY_VERIFY(startAf->isEnabled());startAf->click();QTRY_VERIFY(stopAf->isEnabled());
        auto* fftToggle=window.findChild<QToolButton*>("demodFftToggle");auto* fft=window.findChild<QWidget*>("demodFftPlot");
        QVERIFY(fftToggle&&fft);if(!fftToggle->isChecked())fftToggle->click();
        QTRY_VERIFY_WITH_TIMEOUT(fft->property("spectrumReady").toBool(),10000);QVERIFY(stopAf->isEnabled());QVERIFY(stopIq->isEnabled());
        auto* dc=window.findChild<QCheckBox*>("demodFftDc");QVERIFY(dc);dc->setChecked(!dc->isChecked());
        QTRY_VERIFY_WITH_TIMEOUT(fft->property("spectrumReady").toBool(),10000);QVERIFY(stopAf->isEnabled());QVERIFY(stopIq->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(afStatus->toPlainText().contains(path),5000);
        QVERIFY(window.findChild<QLabel*>("audioRecordingIndicator")->isVisible());
        QVERIFY(!window.findChild<QComboBox*>("audioRecordingFormat")->isEnabled());
        QVERIFY(afStatus->toPlainText().contains(QStringLiteral("Started:")));
        QVERIFY(afStatus->toPlainText().contains(QStringLiteral("Directory:")));
        QVERIFY(afStatus->toPlainText().contains(QStringLiteral("File:")));
        QVERIFY(afStatus->toPlainText().contains(QStringLiteral("File size:")));
        QVERIFY(afStatus->toPlainText().contains(QStringLiteral("Elapsed:")));
        QVERIFY(afStatus->toPlainText().contains(QStringLiteral("Format:")));
        QVERIFY(afStatus->height()>afStatus->fontMetrics().height()*2);
        auto* afDialog=window.findChild<QDialog*>("audioRecordingDetails");
        auto* afButtons=window.findChild<QDialogButtonBox*>("audioRecordingDetailsButtons");QVERIFY(afDialog&&afButtons&&afButtons->button(QDialogButtonBox::Ok));
        afButtons->button(QDialogButtonBox::Ok)->click();QVERIFY(!afDialog->isVisible());QVERIFY(stopAf->isEnabled());
        QCOMPARE(pane->width(),originalWidth);QCOMPARE(pane->horizontalScrollBar()->maximum(),0);
        stopAf->click();QTRY_VERIFY(startAf->isEnabled());stopIq->click();QTRY_VERIFY(startIq->isEnabled());
        QTRY_VERIFY(openSigmf->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(afStatus->toPlainText().contains(QStringLiteral("Recording saved")),5000);
        QTRY_VERIFY_WITH_TIMEOUT(iqStatus->toPlainText().contains(QStringLiteral("Recording saved")),5000);
        QCOMPARE(pane->width(),originalWidth);QCOMPARE(pane->horizontalScrollBar()->maximum(),0);
    }
};
QTEST_MAIN(GuiTest)
#include "gui_test.moc"
