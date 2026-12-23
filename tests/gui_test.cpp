#include "main_window.hpp"
#include "bookmarks.hpp"
#include "band_plan.hpp"
#include "button_text_layout.hpp"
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
#include <QSignalSpy>
#include <QSpinBox>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QInputDialog>
#include <QContextMenuEvent>
#include <QTranslator>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QTextEdit>
#include <QTextDocument>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QTest>
#include <tuple>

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
        const auto menus=window.menuBar()->actions();
        QVERIFY(menus.size()>=5);
        QCOMPARE(menus[0]->text(),QStringLiteral("&File"));
        QCOMPARE(menus[1]->text(),QStringLiteral("&View"));
        QCOMPARE(menus[2]->text(),QStringLiteral("&Bookmarks"));
        QCOMPARE(menus[3]->text(),QStringLiteral("&Remote control"));
        QCOMPARE(menus[4]->text(),QStringLiteral("&Language"));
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
        qw::MainWindow window;auto* list=window.findChild<QTreeWidget*>("bookmarkList");QVERIFY(list);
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
    }
    void transferRoundTrip() {
        qw::Bookmark b;b.name="Station";b.frequency=7100000;b.mode=qw::DemodMode::USB;b.bandwidth=2700;b.ssbLowCut=100;
        qw::BookmarkStore store;store.entries={b};QVERIFY(qw::saveBookmarks(store));QTemporaryDir dir;QVERIFY(dir.isValid());
        const auto path=dir.filePath("bookmarks.json");QVERIFY(qw::writeTransferFile(path,qw::makeTransferDocument(qw::TransferKind::Bookmarks)));
        qw::TransferData data;QVERIFY(qw::readTransferFile(path,qw::TransferKind::Bookmarks,data));QCOMPARE(data.bookmarks.entries.size(),1);QVERIFY(data.bookmarks.entries[0]==b);
        QVERIFY(!qw::readTransferFile(path,qw::TransferKind::Bands,data));QCOMPARE(qw::loadBookmarks().entries.size(),1);
    }
    void resetAllSettings() {
        for(const auto [accept,removeBookmarks,removeBands]:std::initializer_list<std::tuple<bool,bool,bool>>{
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
    void compactControls() {
        qw::MainWindow window;window.resize(1280,960);window.show();
        auto* split=window.findChild<QSplitter*>("receiverSplit");auto* controls=window.findChild<QScrollArea*>("receiverControls");
        auto* tune=window.findChild<QPushButton*>("tuneButton");auto* offset=window.findChild<QPushButton*>("centerOnReceiveButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* rescan=window.findChild<QPushButton*>("rescanAudioOutputs");auto* summary=window.findChild<QLabel*>("demodSummary");
        QVERIFY(split&&controls&&tune&&offset&&start&&stop&&rescan&&summary);
        split->setSizes({950,300});
        rescan->setText(QStringLiteral("Audioausgabegeräte erneut suchen und aktualisieren"));
        QCoreApplication::processEvents();
        QVERIFY(offset->y()>tune->y());QVERIFY(stop->y()>start->y());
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
            QVERIFY(first&&second);QVERIFY(second->y()>first->y());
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
        QVERIFY(form&&bandwidth);auto* label=form->labelForField(bandwidth);QVERIFY(label);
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
        form->invalidate();form->activate();
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(label->mapTo(&window,label->rect().center()).y()-bandwidth->mapTo(&window,bandwidth->rect().center()).y())<=1,2000);
    }
    void translatedCompactControls() {
        const auto directory=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations"));
        for(const auto* language:{"ja","de","fr"}) {
            QTranslator translator;
            if(!translator.load(QDir(directory).filePath(QStringLiteral("quadrawave_")+QLatin1String(language)+QStringLiteral(".qm"))))continue;
            QCoreApplication::installTranslator(&translator);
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
                QVERIFY2(stop->y()>start->y(),language);
                QTRY_COMPARE_WITH_TIMEOUT(controls->horizontalScrollBar()->maximum(),0,2000);
                auto* record=window.findChild<QPushButton*>("startRecordingButton");QVERIFY(record);
                QTRY_VERIFY_WITH_TIMEOUT(record->height()>=record->heightForWidth(record->width()),2000);
                QVERIFY(offset->hasHeightForWidth());
                QTRY_VERIFY_WITH_TIMEOUT(offset->height()>=offset->heightForWidth(offset->width()),2000);
                offsetMode->setCurrentIndex(offsetMode->findData(static_cast<int>(qw::OffsetMode::Auto)));
                QTRY_VERIFY_WITH_TIMEOUT(offset->height()>=offset->heightForWidth(offset->width()),2000);
            }
            QCoreApplication::removeTranslator(&translator);
        }
    }
    void demodStatusLines() {
        qw::MainWindow window;window.show();
        auto* scan=window.findChild<QPushButton*>("scanButton");auto* open=window.findChild<QPushButton*>("openButton");
        auto* start=window.findChild<QPushButton*>("startDemodButton");auto* stop=window.findChild<QPushButton*>("stopDemodButton");
        auto* summary=window.findChild<QLabel*>("demodSummary");auto* sink=window.findChild<QComboBox*>("audioSink");
        auto* ecss=window.findChild<QRadioButton*>("modeEcss");auto* nfm=window.findChild<QRadioButton*>("modeNfm");auto* wfm=window.findChild<QRadioButton*>("modeWfm");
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
        QVERIFY(split&&pane&&iqDir&&afDir&&iqStatus&&afStatus&&scan&&open&&startIq&&stopIq&&startDemod&&stopDemod&&startAf&&stopAf&&sink);
        split->setSizes({950,300});QCoreApplication::processEvents();
        const int originalWidth=pane->width();QVERIFY(originalWidth<=305);
        QCOMPARE(iqDir->toPlainText(),QDir::toNativeSeparators(path));QCOMPARE(afDir->toPlainText(),QDir::toNativeSeparators(path));
        QVERIFY(iqDir->height()>iqDir->fontMetrics().height());QVERIFY(afDir->height()>afDir->fontMetrics().height());
        QTRY_COMPARE(pane->horizontalScrollBar()->maximum(),0);
        QTRY_VERIFY(scan->isEnabled());scan->click();QTRY_VERIFY(open->isEnabled());open->click();QTRY_VERIFY(startIq->isEnabled());
        startIq->click();QTRY_VERIFY(stopIq->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(iqStatus->toPlainText().contains(path),5000);
        QVERIFY(iqStatus->height()>iqStatus->fontMetrics().height()*2);
        QCOMPARE(pane->width(),originalWidth);QCOMPARE(pane->horizontalScrollBar()->maximum(),0);
        sink->setCurrentIndex(sink->findData("null"));QTRY_VERIFY(startDemod->isEnabled());startDemod->click();QTRY_VERIFY(stopDemod->isEnabled());
        QTRY_VERIFY(startAf->isEnabled());startAf->click();QTRY_VERIFY(stopAf->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(afStatus->toPlainText().contains(path),5000);
        QVERIFY(afStatus->height()>afStatus->fontMetrics().height()*2);
        QCOMPARE(pane->width(),originalWidth);QCOMPARE(pane->horizontalScrollBar()->maximum(),0);
        stopAf->click();QTRY_VERIFY(startAf->isEnabled());stopIq->click();QTRY_VERIFY(startIq->isEnabled());
        QCOMPARE(pane->width(),originalWidth);QCOMPARE(pane->horizontalScrollBar()->maximum(),0);
    }
};
QTEST_MAIN(GuiTest)
#include "gui_test.moc"
