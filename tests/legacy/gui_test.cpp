// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "main_window.hpp"
#include "sigmf_recorder.hpp"
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QtEndian>
#include <bit>
#include <cmath>
#include "ui_language.hpp"
#include <QAction>
#include <QFile>
#include <QMenu>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QCheckBox>
#include <QDockWidget>
#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QSlider>
#include <QPushButton>
#include <QTest>

class GuiTest : public QObject {
    Q_OBJECT
    QTemporaryDir config_;
private slots:
    void initTestCase() {
        QVERIFY(config_.isValid());
        QCoreApplication::setOrganizationName(QStringLiteral("QuadrawaveTest"));
        QCoreApplication::setApplicationName(QStringLiteral("QuadrawaveTest"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config_.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, config_.path() + QStringLiteral("/system"));
    }
    void init() { QSettings settings; settings.clear(); settings.sync(); }
    void languagePreference() {
        QSettings settings;
        QCOMPARE(qw::readUiLanguage(settings), QStringLiteral("system"));
        QVERIFY(!qw::writeUiLanguage(settings, QStringLiteral("../other")));
        {
            qw::MainWindow window;
            auto* menu = window.findChild<QMenu*>("languageMenu");
            QVERIFY(menu);
            auto* system = menu->findChild<QAction*>("language:system");
            auto* english = menu->findChild<QAction*>("language:en");
            QVERIFY(system && english && system->isChecked());
            for (const auto& code : qw::catalogLanguages(qw::translationsDirectory()))
                QVERIFY(menu->findChild<QAction*>(QStringLiteral("language:") + code));
            english->trigger();
            QCOMPARE(qw::readUiLanguage(settings), QStringLiteral("en"));
            QVERIFY(english->isChecked());
            auto* notice = window.findChild<QMessageBox*>("languageNotice");
            QVERIFY(notice);
            QCOMPARE(notice->windowTitle(), QStringLiteral("Restart required"));
            notice->accept();
        }
        {
            qw::MainWindow window;
            QVERIFY(window.findChild<QAction*>("language:en")->isChecked());
        }
        QVERIFY(qw::writeUiLanguage(settings, QStringLiteral("ja")));
        {
            qw::MainWindow window;
            auto* japanese = window.findChild<QAction*>("language:ja");
            QVERIFY(japanese && japanese->isChecked());
            window.findChild<QAction*>("language:system")->trigger();
            QCOMPARE(qw::readUiLanguage(settings), QStringLiteral("system"));
            auto* notice = window.findChild<QMessageBox*>("languageNotice");
            QVERIFY(notice);
            notice->accept();
            // If a catalog is present, reselecting startup language cancels
            // the pending change. If absent, the disabled entry is not selectable.
            if (japanese->isEnabled()) {
                japanese->trigger();
                QCOMPARE(qw::readUiLanguage(settings), QStringLiteral("ja"));
                // Let the closed notice be deleted before inspecting the new one.
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                notice = window.findChild<QMessageBox*>("languageNotice");
                QVERIFY(notice);
                QVERIFY(notice->text().contains(QStringLiteral("No restart")));
                notice->accept();
            }
        }
        QVERIFY(qw::writeUiLanguage(settings, QStringLiteral("system")));
        QTemporaryDir catalogs;
        QVERIFY(catalogs.isValid());
        for (const auto& filename : {QStringLiteral("quadrawave_fr.qm"), QStringLiteral("quadrawave_zh_CN.qm"),
                                     QStringLiteral("quadrawave_en.qm"), QStringLiteral("quadrawave_invalid!.qm"),
                                     QStringLiteral("other_ja.qm")}) {
            QFile file(catalogs.filePath(filename));
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        QCOMPARE(qw::catalogLanguages(catalogs.path()), (QStringList{QStringLiteral("fr"), QStringLiteral("zh_CN")}));
        QTranslator translator;
        QVERIFY(!qw::loadUiTranslation(translator, QStringLiteral("en"), catalogs.path()));
        QVERIFY(!qw::loadUiTranslation(translator, QStringLiteral("ja"), catalogs.path()));
        QVERIFY(!qw::loadUiTranslation(translator, QStringLiteral("../ja"), catalogs.path()));
    }
    void sigmfFiles() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        qw::SigmfRecorder recorder(dir.path().toStdString(), "Test receiver", 2048000, 50e6);
        qw::IqBlock block;
        block.count = 2;
        block.samples[0] = {0.25f, -0.5f};
        block.samples[1] = {-0.75f, 1.0f};
        recorder.enqueue(block);
        recorder.finish();
        recorder.join();
        const auto state = recorder.status();
        QCOMPARE(state.phase, qw::RecordingPhase::Completed);
        QCOMPARE(state.samples, std::uint64_t{2});
        const auto base = QString::fromStdString(state.basePath);
        QFile data(base + QStringLiteral(".sigmf-data"));
        QVERIFY(data.open(QIODevice::ReadOnly));
        const auto bytes = data.readAll();
        QCOMPARE(bytes.size(), 16);
        QCOMPARE(qFromLittleEndian<quint32>(bytes.constData()), std::bit_cast<quint32>(0.25f));
        QCOMPARE(qFromLittleEndian<quint32>(bytes.constData() + 4), std::bit_cast<quint32>(-0.5f));
        QCOMPARE(qFromLittleEndian<quint32>(bytes.constData() + 8), std::bit_cast<quint32>(-0.75f));
        QCOMPARE(qFromLittleEndian<quint32>(bytes.constData() + 12), std::bit_cast<quint32>(1.0f));
        QFile meta(base + QStringLiteral(".sigmf-meta"));
        QVERIFY(meta.open(QIODevice::ReadOnly));
        const auto doc = QJsonDocument::fromJson(meta.readAll()).object();
        const auto global = doc.value("global").toObject();
        QCOMPARE(global.value("core:datatype").toString(), QStringLiteral("cf32_le"));
        QCOMPARE(global.value("core:sample_rate").toDouble(), 2048000.0);
        QCOMPARE(global.value("core:hw").toString(), QStringLiteral("Test receiver"));
        QCOMPARE(doc.value("captures").toArray().at(0).toObject().value("core:frequency").toDouble(), 50e6);
        QCOMPARE(doc.value("captures").toArray().at(0).toObject().value("core:sample_start").toInt(), 0);
        QVERIFY(!QFileInfo::exists(base + QStringLiteral(".sigmf-data.part")));
        qw::SigmfRecorder interrupted(dir.path().toStdString(), "Test", 2048000, 50e6);
        block.hardwareTimeNs = 1000;
        interrupted.enqueue(block);
        block.hardwareTimeNs = 10000000; // Gap: retain only the contiguous prefix.
        interrupted.enqueue(block);
        interrupted.join();
        const auto aborted = interrupted.status();
        QCOMPARE(aborted.phase, qw::RecordingPhase::Failed);
        QCOMPARE(aborted.samples, std::uint64_t{2});
        QVERIFY(!aborted.error.empty());
        QFile gapMeta(QString::fromStdString(aborted.basePath) + QStringLiteral(".sigmf-meta"));
        QVERIFY(gapMeta.open(QIODevice::ReadOnly));
        QVERIFY(gapMeta.readAll().contains("Hardware timestamp discontinuity"));
        qw::SigmfRecorder failed(dir.filePath("nonexistent").toStdString(), "Test", 2048000, 50e6);
        failed.finish();
        failed.join();
        QCOMPARE(failed.status().phase, qw::RecordingPhase::Failed);
    }
    void automaticIqRecording() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QSettings settings;
        settings.setValue(QStringLiteral("sigmf/directory"), directory.path());
        qw::MainWindow window;
        auto* scan = window.findChild<QPushButton*>("scanButton");
        auto* open = window.findChild<QPushButton*>("openButton");
        auto* record = window.findChild<QPushButton*>("startRecordingButton");
        auto* stopRecord = window.findChild<QPushButton*>("stopRecordingButton");
        auto* status = window.findChild<QLabel*>("recordingStatus");
        auto* iq=window.findChild<QLabel*>("iqStreamStatus");
        QVERIFY(!window.findChild<QPushButton*>("startIqButton"));
        QVERIFY(!window.findChild<QPushButton*>("stopIqButton"));
        scan->click(); QTRY_VERIFY(open->isEnabled()); open->click();
        QTRY_VERIFY(record->isEnabled());
        QTRY_VERIFY(iq->text().contains("Receiving"));
        record->click(); QTRY_VERIFY(stopRecord->isEnabled());
        QTest::qWait(350); stopRecord->click();
        QTRY_VERIFY(status->text().contains("Recording saved"));
        QVERIFY(iq->text().contains("Receiving"));
        QCOMPARE(QDir(directory.path()).entryList({"*.sigmf-meta"}, QDir::Files).size(),1);
        QTemporaryDir missing;
        QVERIFY(missing.isValid());
        settings.setValue(QStringLiteral("sigmf/directory"),missing.path());
        QVERIFY(missing.remove());
        qw::MainWindow other;
        other.findChild<QPushButton*>("scanButton")->click();
        QTRY_VERIFY(other.findChild<QPushButton*>("openButton")->isEnabled());
        other.findChild<QPushButton*>("openButton")->click();
        auto* otherRecord=other.findChild<QPushButton*>("startRecordingButton");
        QTRY_VERIFY(otherRecord->isEnabled()); otherRecord->click();
        QTRY_VERIFY(other.findChild<QLabel*>("recordingStatus")->text().contains("Recording stopped with error"));
        QVERIFY(other.findChild<QLabel*>("iqStreamStatus")->text().contains("Receiving"));
    }
    void receiverProfile() {
        {
            qw::MainWindow window;
            auto* scan = window.findChild<QPushButton*>("scanButton");
            auto* open = window.findChild<QPushButton*>("openButton");
            auto* close = window.findChild<QPushButton*>("closeButton");
            scan->click();
            QTRY_VERIFY(open->isEnabled());
            open->click();
            QTRY_VERIFY(close->isEnabled());
            // Choose another channel before setting its profile.
            auto* channel = window.findChild<QComboBox*>("channelSelector");
            channel->setCurrentIndex(1);
            channel->activated(1);
            QTRY_VERIFY(close->isEnabled());
            auto* rate = window.findChild<QComboBox*>("rate");
            rate->setCurrentIndex(1);
            window.findChild<QPushButton*>("apply:rate")->click();
            QTRY_VERIFY(close->isEnabled());
            auto* gain = window.findChild<QSlider*>("gain");
            gain->setValue(gain->value() + 4);
            window.findChild<QPushButton*>("apply:gain")->click();
            QTRY_VERIFY(close->isEnabled());
            auto* deviceSpecific = window.findChild<QCheckBox*>("device:example");
            deviceSpecific->setChecked(true);
            window.findChild<QPushButton*>("apply:device:example")->click();
            QTRY_VERIFY(close->isEnabled());
            window.findChild<QLineEdit*>("receiveFrequency")->setText(QStringLiteral("77"));
            window.findChild<QPushButton*>("tuneButton")->click();
            QTRY_VERIFY(close->isEnabled());
        }
        {
            qw::MainWindow window;
            auto* scan = window.findChild<QPushButton*>("scanButton");
            auto* open = window.findChild<QPushButton*>("openButton");
            auto* close = window.findChild<QPushButton*>("closeButton");
            scan->click();
            QTRY_VERIFY(open->isEnabled());
            open->click();
            QTRY_VERIFY(close->isEnabled());
            QCOMPARE(window.findChild<QComboBox*>("channelSelector")->currentIndex(), 1);
            QCOMPARE(window.findChild<QComboBox*>("rate")->currentData().toString(), QStringLiteral("2000000"));
            QCOMPARE(window.findChild<QLabel*>("value:gain")->text(), QStringLiteral("7 dB"));
            QCOMPARE(window.findChild<QLabel*>("centerFrequency")->text(), QStringLiteral("77 MHz"));
            QVERIFY(!window.findChild<QCheckBox*>("device:example")->isChecked());
            QVERIFY(window.findChild<QLabel*>("iqStreamStatus")->text().contains("Receiving"));
            auto* agc = window.findChild<QCheckBox*>("agc");
            agc->setChecked(true);
            window.findChild<QPushButton*>("apply:agc")->click();
            QTRY_VERIFY(close->isEnabled());
            close->click();
            QTRY_VERIFY(open->isEnabled());
            open->click();
            QTRY_VERIFY(close->isEnabled());
            QVERIFY(window.findChild<QCheckBox*>("agc")->isChecked());
            close->click();
            QTRY_VERIFY(open->isEnabled());
            window.findChild<QComboBox*>("deviceList")->setCurrentIndex(1);
            open->click();
            QTRY_VERIFY(close->isEnabled());
            QCOMPARE(window.findChild<QLabel*>("centerFrequency")->text(), QStringLiteral("10 MHz"));
            QVERIFY(!window.findChild<QCheckBox*>("agc")->isChecked());
            QCOMPARE(window.findChild<QComboBox*>("rate")->currentData().toString(), QStringLiteral("1000000"));
        }
    }
    void recordingLifecycle() {
        QTemporaryDir recordDir;
        QVERIFY(recordDir.isValid());
        QSettings settings;
        settings.setValue(QStringLiteral("sigmf/directory"), recordDir.path());
        qw::MainWindow window;
        auto* close = window.findChild<QPushButton*>("closeButton");
        auto* iq = window.findChild<QLabel*>("iqStreamStatus");
        auto* record = window.findChild<QPushButton*>("startRecordingButton");
        auto* stopRecord = window.findChild<QPushButton*>("stopRecordingButton");
        auto* status = window.findChild<QLabel*>("recordingStatus");
        auto* scan = window.findChild<QPushButton*>("scanButton");
        auto* open = window.findChild<QPushButton*>("openButton");
        QVERIFY(close && iq && record && stopRecord && status && scan && open);
        QVERIFY(!record->isEnabled());
        scan->click();
        QTRY_VERIFY(open->isEnabled());
        open->click();
        QTRY_VERIFY(record->isEnabled());
        record->click();
        QTRY_VERIFY(stopRecord->isEnabled());
        auto* gain = window.findChild<QSlider*>("gain");
        QVERIFY(gain && gain->isEnabled());
        QVERIFY(!window.findChild<QComboBox*>("rate")->isEnabled());
        QVERIFY(!window.findChild<QComboBox*>("channelSelector")->isEnabled());
        QVERIFY(window.findChild<QPushButton*>("tuneButton")->isEnabled());
        QTest::qWait(350); // Record the original 0.5-amplitude signal first.
        gain->setValue(gain->value() + 2);
        window.findChild<QPushButton*>("apply:gain")->click();
        QTRY_VERIFY(stopRecord->isEnabled());
        QCOMPARE(window.findChild<QLabel*>("value:gain")->text(), QStringLiteral("6 dB"));
        auto* stage = window.findChild<QSlider*>("gain:tuner");
        QVERIFY(stage && stage->isEnabled());
        stage->setValue(stage->value() + 1);
        window.findChild<QPushButton*>("apply:gain:tuner")->click();
        QTRY_VERIFY(stopRecord->isEnabled());
        auto* agc = window.findChild<QCheckBox*>("agc");
        QVERIFY(agc && agc->isEnabled());
        agc->setChecked(true);
        window.findChild<QPushButton*>("apply:agc")->click();
        QTRY_VERIFY(stopRecord->isEnabled());
        QVERIFY(window.findChild<QCheckBox*>("agc")->isChecked());
        QTRY_VERIFY(window.findChild<QLabel*>("iqCounters")->text().contains(QStringLiteral("IQ RMS: 0.5610")));
        stopRecord->click();
        QTRY_VERIFY(status->text().contains(QStringLiteral("Recording saved")));
        QVERIFY(iq->text().contains("Receiving"));
        QVERIFY(window.findChild<QSlider*>("gain")->isEnabled());
        const auto files = QDir(recordDir.path()).entryList({QStringLiteral("*.sigmf-data")}, QDir::Files);
        QCOMPARE(files.size(), 1);
        QFile data(QDir(recordDir.path()).filePath(files.first()));
        QVERIFY(data.open(QIODevice::ReadOnly));
        QVERIFY(data.size() > 16 && data.size() % 8 == 0);
        const auto amplitude = [](const QByteArray& sample) {
            const float i = std::bit_cast<float>(qFromLittleEndian<quint32>(sample.constData()));
            const float q = std::bit_cast<float>(qFromLittleEndian<quint32>(sample.constData() + 4));
            return std::hypot(i, q);
        };
        const auto before = data.read(8);
        QCOMPARE(before.size(), 8);
        QVERIFY(data.seek(data.size() - 8));
        const auto after = data.read(8);
        QCOMPARE(after.size(), 8);
        QVERIFY(std::abs(amplitude(before) - 0.5f) < 0.0001f);
        QVERIFY(std::abs(amplitude(after) - 0.561009f) < 0.0001f);
        data.close();
        record->click();
        QTRY_VERIFY(stopRecord->isEnabled());
        QTest::qWait(150);
        close->click(); // also finalizes recording
        QTRY_VERIFY(open->isEnabled());
        QCOMPARE(QDir(recordDir.path()).entryList({QStringLiteral("*.sigmf-meta")}, QDir::Files).size(), 2);
        settings.remove(QStringLiteral("sigmf/directory"));
    }
    void iqLifecycle() {
        qw::MainWindow window;
        auto* status=window.findChild<QLabel*>("iqStreamStatus");
        auto* counters=window.findChild<QLabel*>("iqCounters");
        auto* scan=window.findChild<QPushButton*>("scanButton");
        auto* open=window.findChild<QPushButton*>("openButton");
        auto* close=window.findChild<QPushButton*>("closeButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");
        auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        QVERIFY(!start->isEnabled() && !stop->isEnabled());
        scan->click(); QTRY_VERIFY(open->isEnabled()); open->click();
        QTRY_VERIFY(start->isEnabled());
        QVERIFY(!stop->isEnabled());
        QTRY_VERIFY(counters->text().contains("IQ RMS: 0.5000"));
        QVERIFY(status->text().contains("Receiving"));
        auto* audio=window.findChild<QComboBox*>("audioSink");
        audio->setCurrentIndex(audio->findData("null"));
        auto* frequency=window.findChild<QLineEdit*>("receiveFrequency");
        frequency->setText("100.01"); window.findChild<QPushButton*>("tuneButton")->click();
        QTRY_VERIFY(start->isEnabled()); start->click();
        QTRY_VERIFY(stop->isEnabled());
        QTRY_VERIFY(window.findChild<QLabel*>("demodStatus")->text().contains("48 kHz mono"));
        QVERIFY(!audio->isEnabled());
        auto* gain=window.findChild<QSlider*>("gain");
        gain->setValue(gain->value()+2);
        window.findChild<QPushButton*>("apply:gain")->click();
        QTRY_VERIFY(stop->isEnabled());
        QTRY_VERIFY(counters->text().contains("IQ RMS: 0.5610"));
        stop->click(); QTRY_VERIFY(start->isEnabled());
        QVERIFY(status->text().contains("Receiving"));
        close->click(); QTRY_VERIFY(scan->isEnabled());
        QVERIFY(!start->isEnabled()); QVERIFY(status->text().startsWith("Stopped"));
        const auto finalCounters=counters->text();
        QTest::qWait(350); QCOMPARE(counters->text(),finalCounters);
        open->click(); QTRY_VERIFY(start->isEnabled()); QVERIFY(!stop->isEnabled());
    }
    void liveWritePolicy() {
        std::optional<qw::Reply> reply;
        QObject receiver;
        qw::DeviceWorker worker([&](qw::Reply result) {
            QMetaObject::invokeMethod(&receiver, [&reply, result = std::move(result)]() mutable {
                reply = std::move(result);
            }, Qt::QueuedConnection);
        });
        worker.submit({qw::Operation::Scan});
        QTRY_VERIFY(reply.has_value());
        reply.reset();
        worker.submit({qw::Operation::Open, 0});
        QTRY_VERIFY(reply && reply->device);
        QTRY_VERIFY(worker.streamStatus().received > 0);

        reply.reset();
        worker.submit({qw::Operation::Write, 0, "rate", "2000000"});
        QTRY_VERIFY(reply && reply->error.empty());
        QCOMPARE(reply->device->tuning.sampleRateHz.value(), 2000000.0);
        QVERIFY(worker.streamStatus().active);
        const auto before=worker.streamStatus().received;
        reply.reset();
        worker.submit({qw::Operation::Write, 0, "gain", "999"});
        QTRY_VERIFY(reply && !reply->error.empty());
        QVERIFY(worker.streamStatus().active);
        reply.reset();
        worker.submit({qw::Operation::Write, 0, "gain", "6"});
        QTRY_VERIFY(reply && reply->error.empty());
        QVERIFY(worker.streamStatus().active);
        QTRY_VERIFY(worker.streamStatus().received > before);
        reply.reset();
        worker.submit({qw::Operation::Close});
        QTRY_VERIFY(reply && reply->error.empty());
        const auto final = worker.streamStatus();
        QVERIFY(!final.active);
        QVERIFY(final.received > before);
        QCOMPARE(final.consumed + final.queueDropped, final.received);
        QVERIFY(final.elapsedSeconds > 0);
        QVERIFY(final.averageRate > 0);
        QCOMPARE(final.averageRate, static_cast<double>(final.received) / final.elapsedSeconds);
        QCOMPARE(final.timeouts, std::uint64_t{0});
        QCOMPARE(final.zeroReads, std::uint64_t{0});
        QTest::qWait(300);
        const auto held = worker.streamStatus();
        QCOMPARE(held.elapsedSeconds, final.elapsedSeconds);
        QCOMPARE(held.averageRate, final.averageRate);
    }
    void receiverLifecycle() {
        qw::MainWindow window;
        window.show();
        auto* dock = window.findChild<QDockWidget*>("deviceSettingsDock");
        auto* action = window.findChild<QAction*>("deviceSettingsAction");
        auto* connection = window.findChild<QLabel*>("deviceConnectionStatus");
        auto* error = window.findChild<QLabel*>("mainDeviceError");
        QVERIFY(dock && action && connection && error);
        QVERIFY(dock->isHidden());
        QVERIFY(!action->isChecked());
        QCOMPARE(connection->text(), QStringLiteral("No receiver open"));
        action->trigger();
        QTRY_VERIFY(dock->isVisible());
        QVERIFY(action->isChecked());
        QCOMPARE(window.dockWidgetArea(dock), Qt::RightDockWidgetArea);
        auto* scan = window.findChild<QPushButton*>("scanButton");
        auto* open = window.findChild<QPushButton*>("openButton");
        auto* close = window.findChild<QPushButton*>("closeButton");
        QVERIFY(scan && open && close);
        QVERIFY(!open->isEnabled());
        scan->click();
        QTRY_VERIFY(open->isEnabled());
        open->click();
        QTRY_VERIFY(close->isEnabled());
        QVERIFY(!scan->isEnabled());
        auto* frequency = window.findChild<QLineEdit*>("receiveFrequency");
        QVERIFY(frequency);
        QCOMPARE(frequency->text(), QStringLiteral("100"));
        QVERIFY(!window.findChild<QLineEdit*>("frequency"));
        auto* center = window.findChild<QLabel*>("centerFrequency");
        auto* offset = window.findChild<QLabel*>("dspOffset");
        auto* tune = window.findChild<QPushButton*>("tuneButton");
        auto* recenter = window.findChild<QPushButton*>("centerOnReceiveButton");
        QVERIFY(center && offset && tune && recenter);
        QCOMPARE(center->text(), QStringLiteral("100 MHz"));
        QVERIFY(connection->text().contains(QStringLiteral("1 MS/s")));
        action->trigger();
        QTRY_VERIFY(dock->isHidden());
        QVERIFY(tune->isEnabled());
        // In-band tuning must not change the device center frequency.
        frequency->setText(QStringLiteral("100.1"));
        tune->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(center->text(), QStringLiteral("100 MHz"));
        QCOMPARE(offset->text(), QStringLiteral("+100 kHz"));
        QVERIFY(recenter->isEnabled());
        recenter->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(center->text(), QStringLiteral("100.1 MHz"));
        QCOMPARE(offset->text(), QStringLiteral("0 kHz"));
        // Out-of-band frequency should trigger a hardware center change.
        frequency->setText(QStringLiteral("7.123456"));
        tune->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(frequency->text(), QStringLiteral("7.123456"));
        QCOMPARE(center->text(), QStringLiteral("7.123456 MHz"));
        QCOMPARE(offset->text(), QStringLiteral("0 kHz"));
        frequency->setText(QStringLiteral("999"));
        tune->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(frequency->text(), QStringLiteral("7.123456"));
        QCOMPARE(center->text(), QStringLiteral("7.123456 MHz"));
        QVERIFY(error->isVisible());
        QVERIFY(connection->text().contains(QStringLiteral("Simulated tunable receiver")));
        action->trigger();
        QTRY_VERIFY(dock->isVisible());
        QVERIFY(close->isEnabled());
        dock->setFloating(true);
        QTRY_VERIFY(dock->isFloating());
        QVERIFY(dock->isVisible());
        dock->close();
        QTRY_VERIFY(dock->isHidden());
        QVERIFY(!action->isChecked());
        QCOMPARE(frequency->text(), QStringLiteral("7.123456"));
        QVERIFY(tune->isEnabled());
        action->trigger();
        QTRY_VERIFY(dock->isVisible());
        dock->setFloating(false);
        QTRY_VERIFY(!dock->isFloating());
        QVERIFY(close->isEnabled());
        auto* setting = window.findChild<QCheckBox*>("device:example");
        QVERIFY(setting && !setting->isChecked());
        setting->setChecked(true);
        window.findChild<QPushButton*>("apply:device:example")->click();
        QTRY_VERIFY(close->isEnabled());
        QVERIFY(window.findChild<QCheckBox*>("device:example")->isChecked());
        auto* rate = window.findChild<QComboBox*>("rate");
        QVERIFY(rate);
        QCOMPARE(rate->currentText(), QStringLiteral("1"));
        QVERIFY(!rate->isEditable());
        rate->setCurrentIndex(1);
        window.findChild<QPushButton*>("apply:rate")->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(window.findChild<QComboBox*>("rate")->currentData().toString(), QStringLiteral("2000000"));
        QCOMPARE(window.findChild<QComboBox*>("rate")->currentText(), QStringLiteral("2"));
        QVERIFY(connection->text().contains(QStringLiteral("2 MS/s")));
        QVERIFY(!error->isVisible());
        auto* wideRate = window.findChild<QComboBox*>("wideRate");
        QVERIFY(wideRate && wideRate->isEditable());
        QCOMPARE(wideRate->currentText(), QStringLiteral("1.25"));
        wideRate->setEditText(QStringLiteral("2.048"));
        window.findChild<QPushButton*>("apply:wideRate")->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(window.findChild<QComboBox*>("wideRate")->currentText(), QStringLiteral("2.048"));
        auto* gain = window.findChild<QSlider*>("gain");
        QVERIFY(gain);
        QCOMPARE(window.findChild<QLabel*>("value:gain")->text(), QStringLiteral("5 dB"));
        gain->setValue(gain->value() + 1);
        QCOMPARE(window.findChild<QLabel*>("value:gain")->text(), QStringLiteral("5.5 dB"));
        window.findChild<QPushButton*>("apply:gain")->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(window.findChild<QLabel*>("value:gain")->text(), QStringLiteral("5.5 dB"));
        auto* tuner = window.findChild<QSlider*>("gain:tuner");
        QVERIFY(tuner);
        tuner->setValue(123);
        QCOMPARE(window.findChild<QLabel*>("value:gain:tuner")->text(), QStringLiteral("12.3 dB"));
        auto* channel = window.findChild<QComboBox*>("channelSelector");
        QVERIFY(channel);
        channel->setCurrentIndex(1);
        channel->activated(1);
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(window.findChild<QComboBox*>("channelSelector")->currentIndex(), 1);
        close->click();
        QTRY_VERIFY(scan->isEnabled());
        QVERIFY(!close->isEnabled());
        QVERIFY(!frequency->isEnabled());
        QVERIFY(frequency->text().isEmpty());
        QCOMPARE(connection->text(), QStringLiteral("No receiver open"));
        // A fixed-center receiver can tune in-band without a tuner/LO but
        // must reject an out-of-band request without changing its state.
        auto* deviceList = window.findChild<QComboBox*>("deviceList");
        QVERIFY(deviceList);
        deviceList->setCurrentIndex(1);
        open->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(center->text(), QStringLiteral("10 MHz"));
        frequency->setText(QStringLiteral("9.8"));
        tune->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(center->text(), QStringLiteral("10 MHz"));
        QCOMPARE(offset->text(), QStringLiteral("-200 kHz"));
        QVERIFY(!recenter->isEnabled());
        frequency->setText(QStringLiteral("12"));
        tune->click();
        QTRY_VERIFY(close->isEnabled());
        QCOMPARE(frequency->text(), QStringLiteral("9.8"));
        QCOMPARE(center->text(), QStringLiteral("10 MHz"));
        QCOMPARE(offset->text(), QStringLiteral("-200 kHz"));
    }
};
QTEST_MAIN(GuiTest)
#include "gui_test.moc"
