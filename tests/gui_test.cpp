#include "main_window.hpp"
#include <QAction>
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
private slots:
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
