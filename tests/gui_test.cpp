#include "main_window.hpp"
#include "bookmarks.hpp"
#include "band_plan.hpp"
#include "data_transfer.hpp"
#include "spectrum_widget.hpp"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QRadioButton>
#include <QScrollArea>
#include <QSplitter>
#include <QLineEdit>
#include <QMenu>
#include <QInputDialog>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QTimer>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QTest>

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
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,config_.path());
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,config_.path()+QStringLiteral("/system"));
    }
    void init() {QSettings settings;settings.clear();settings.sync();}
    void controls() {
        qw::MainWindow window;
        auto* side=window.findChild<QComboBox*>("ecssSideband");
        auto* mode=window.findChild<QComboBox*>("iqOffsetMode");
        auto* apply=window.findChild<QPushButton*>("centerOnReceiveButton");
        QVERIFY(side&&mode&&apply);QCOMPARE(side->count(),3);
        QCOMPARE(side->itemText(0),QStringLiteral("DSB"));QCOMPARE(side->itemText(1),QStringLiteral("USB"));QCOMPARE(side->itemText(2),QStringLiteral("LSB"));
        QCOMPARE(apply->text(),QStringLiteral("Clear frequency offset"));
        mode->setCurrentIndex(mode->findData(static_cast<int>(qw::OffsetMode::Auto)));
        QCOMPARE(apply->text(),QStringLiteral("Apply IQ frequency offset"));
        mode->setCurrentIndex(mode->findData(static_cast<int>(qw::OffsetMode::Off)));
        QCOMPARE(apply->text(),QStringLiteral("Clear frequency offset"));
        for(const auto* name:{"exportSettings","exportBookmarks","exportBands","importSettings","importBookmarks","importBands"})QVERIFY(window.findChild<QAction*>(name));
    }
    void bookmarkList() {
        qw::Bookmark a;a.name="Later";a.category="Shortwave";a.frequency=7200000;
        qw::Bookmark b=a;b.name="Earlier";b.frequency=7100000;
        qw::BookmarkStore store;store.categories={"Shortwave"};store.entries={a,b};QVERIFY(qw::saveBookmarks(store));
        qw::MainWindow window;auto* list=window.findChild<QTreeWidget*>("bookmarkList");QVERIFY(list);
        QCOMPARE(list->topLevelItemCount(),1);auto* group=list->topLevelItem(0);QCOMPARE(group->childCount(),2);
        QCOMPARE(group->child(0)->text(0),QStringLiteral("Earlier"));QCOMPARE(group->child(1)->text(0),QStringLiteral("Later"));
        QVERIFY(group->child(0)->toolTip(0).contains(QStringLiteral("7100000")));
    }
    void transferRoundTrip() {
        qw::Bookmark b;b.name="Station";b.frequency=7100000;b.mode=qw::DemodMode::USB;b.bandwidth=2700;b.ssbLowCut=100;
        qw::BookmarkStore store;store.entries={b};QVERIFY(qw::saveBookmarks(store));QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto path=dir.filePath("bookmarks.json");QVERIFY(qw::writeTransferFile(path,qw::makeTransferDocument(qw::TransferKind::Bookmarks)));
        qw::TransferData data;QVERIFY(qw::readTransferFile(path,qw::TransferKind::Bookmarks,data));QCOMPARE(data.bookmarks.entries.size(),1);QVERIFY(data.bookmarks.entries[0]==b);
        QVERIFY(!qw::readTransferFile(path,qw::TransferKind::Bands,data));QCOMPARE(qw::loadBookmarks().entries.size(),1);
    }
    void cwMode() {
        {
            qw::MainWindow window;window.show();
            auto* cw=window.findChild<QRadioButton*>("modeCw");auto* ecss=window.findChild<QRadioButton*>("modeEcss");auto* ssb=window.findChild<QRadioButton*>("modeSsb");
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
            auto* frequency=window.findChild<QLineEdit*>("receiveFrequency");
            auto* meter=window.findChild<QWidget*>("sMeter");
            QVERIFY(split&&controls&&small&&standard&&frequency&&meter);
            const auto normalFont=window.font();const auto frequencyFont=frequency->font();const auto meterFont=meter->font();
            small->trigger();QVERIFY(small->isChecked());QVERIFY(window.font().pointSizeF()<normalFont.pointSizeF());
            QCOMPARE(frequency->font(),frequencyFont);QCOMPARE(meter->font(),meterFont);
            split->setSizes({1000,300});QCoreApplication::processEvents();
            QVERIFY(controls->width()<=305);QVERIFY(controls->width()>=300);
            QCOMPARE(QSettings().value("view/smallFont").toBool(),true);
            standard->trigger();QCOMPARE(window.font(),normalFont);
            small->trigger();
        }
        qw::MainWindow restored;
        QVERIFY(restored.findChild<QAction*>("fontSizeSmall")->isChecked());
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
        QStringList categories;QTimer::singleShot(0,this,[]{auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dialog)return;dialog->findChild<QSpinBox*>("bookmarkBandwidth")->setValue(200);dialog->findChild<QSpinBox*>("bookmarkCwPitch")->setValue(650);dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();});
        const auto edited=qw::addBookmarkDialog(nullptr,b,categories);QVERIFY(edited);QCOMPARE(edited->bandwidth,200);QCOMPARE(edited->cwPitch,650);
        qw::BandPlan band;band.id="cw";band.name="CW";band.lowHz=7000000;band.highHz=7100000;band.originHz=7000000;band.mode=qw::DemodMode::CW;band.bandwidthHz=100;QVERIFY(band.valid());
    }
    void receiverLifecycle() {
        qw::MainWindow window;window.show();auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* close=window.findChild<QPushButton*>("closeButton");auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* sink=window.findChild<QComboBox*>("audioSink");QVERIFY(scan&&open&&close&&start&&stop&&sink);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(start->isEnabled());
        sink->setCurrentIndex(sink->findData(QStringLiteral("null")));start->click();QTRY_VERIFY(stop->isEnabled());
        stop->click();QTRY_VERIFY(start->isEnabled());QTRY_VERIFY(close->isEnabled());close->click();QTRY_VERIFY(scan->isEnabled());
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
    void bookmarkFromWideFmAtLowRate() {
        qw::Bookmark bookmark;bookmark.name="AM station";bookmark.category="AM";bookmark.frequency=101000000;bookmark.mode=qw::DemodMode::AM;bookmark.bandwidth=6000;
        qw::BookmarkStore store;store.categories={"AM"};store.entries={bookmark};QVERIFY(qw::saveBookmarks(store));
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* offset=window.findChild<QComboBox*>("iqOffsetMode");auto* sink=window.findChild<QComboBox*>("audioSink");
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(start->isEnabled());
        sink->setCurrentIndex(sink->findData("null"));offset->setCurrentIndex(offset->findData(static_cast<int>(qw::OffsetMode::Auto)));
        window.findChild<QRadioButton*>("modeWfm")->click();start->click();QTRY_VERIFY(stop->isEnabled());
        auto* rate=window.findChild<QComboBox*>("rate");QVERIFY(rate);const int low=rate->findData("250000");QVERIFY(low>=0);
        rate->setCurrentIndex(low);QMetaObject::invokeMethod(rate,"activated",Qt::DirectConnection,Q_ARG(int,low));
        QTRY_VERIFY(window.findChild<QComboBox*>("rate") && window.findChild<QComboBox*>("rate")->currentData().toString()=="250000");
        QTRY_VERIFY(window.findChild<QRadioButton*>("modeWfm")->isEnabled());
        auto* list=window.findChild<QTreeWidget*>("bookmarkList");QVERIFY(list && list->topLevelItemCount());
        auto* item=list->topLevelItem(0)->child(0);QVERIFY(item);
        QMetaObject::invokeMethod(list,"itemClicked",Qt::DirectConnection,Q_ARG(QTreeWidgetItem*,item),Q_ARG(int,0));
        QTRY_VERIFY(window.findChild<QRadioButton*>("modeAm")->isChecked());
        QTRY_VERIFY(stop->isEnabled());
        QVERIFY(window.findChild<QLineEdit*>("receiveFrequency")->text().contains(QStringLiteral("101")));
        QVERIFY(!window.findChild<QLabel*>("mainDeviceError")->isVisible());
    }
};
QTEST_MAIN(GuiTest)
#include "gui_test.moc"
