#include "bookmarks.hpp"
#include <QCoreApplication>
#include <QSettings>
#include <QVariantMap>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QTreeWidget>
#include <QPushButton>
#include <QInputDialog>
#include <QMessageBox>
#include <QSpinBox>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <algorithm>

namespace qw {
QStringList bookmarkCategories(const BookmarkStore& store) {
    auto groups=store.categories;
    std::stable_sort(groups.begin(),groups.end(),[](const QString& a,const QString& b){return QString::localeAwareCompare(a,b)<0;});
    groups.removeAll(QString{});groups.prepend(QString{});return groups;
}
QVector<int> bookmarkIndexes(const BookmarkStore& store,const QString& category) {
    QVector<int> result;
    for(int i=0;i<store.entries.size();++i) if(store.entries[i].category==category) result.append(i);
    std::stable_sort(result.begin(),result.end(),[&](int a,int b){return store.entries[a].frequency<store.entries[b].frequency;});
    return result;
}
QString bookmarkDetails(const Bookmark& b) {
    QString mode;
    switch(b.mode) {
    case DemodMode::AM:mode=QStringLiteral("AM");break;
    case DemodMode::ECSS:mode=QStringLiteral("ECSS");break;
    case DemodMode::CW:mode=QStringLiteral("CW");break;
    case DemodMode::USB:mode=QStringLiteral("USB");break;
    case DemodMode::LSB:mode=QStringLiteral("LSB");break;
    case DemodMode::NBFM:mode=QStringLiteral("NFM");break;
    case DemodMode::BroadcastFmMono:mode=QCoreApplication::translate("Bookmarks","WFM mono");break;
    case DemodMode::BroadcastFmStereo:mode=QCoreApplication::translate("Bookmarks","WFM stereo");break;
    }
    const QStringList sides{QStringLiteral("DSB"),QStringLiteral("USB"),QStringLiteral("LSB")};
    const QStringList agcs{QCoreApplication::translate("Bookmarks","Off"),QCoreApplication::translate("Bookmarks","Fast"),QCoreApplication::translate("Bookmarks","Slow")};
    auto details=QCoreApplication::translate("Bookmarks","Frequency: %1 Hz\nMode: %2\nRF bandwidth: %3 Hz\nECSS sideband: %4\nWFM de-emphasis: %5 µs\nDSP AGC: %6\nSquelch: %7%").arg(b.frequency).arg(mode).arg(b.bandwidth).arg(sides.value(b.sideband)).arg(b.deemphasis).arg(agcs.value(b.agc)).arg(b.squelch);
    if(isSsb(b.mode))details+=QStringLiteral("\n")+QCoreApplication::translate("Bookmarks","SSB low cut: %1 Hz").arg(b.ssbLowCut)+QStringLiteral("\n")+QCoreApplication::translate("Bookmarks","SSB high cut: %1 Hz").arg(b.ssbLowCut+b.bandwidth);
    if(b.mode==DemodMode::CW)details+=QStringLiteral("\n")+QCoreApplication::translate("Bookmarks","CW sidetone: %1 Hz").arg(b.cwPitch);
    return details;
}
bool Bookmark::valid() const {
    const auto m=static_cast<int>(mode);
    if(name.trimmed().isEmpty()||frequency<0||frequency>999999999999999LL||m<0||m>=static_cast<int>(demodModeCount)||sideband<0||sideband>2||(deemphasis!=50&&deemphasis!=75)||agc<0||agc>2||squelch<0||squelch>100||ssbLowCut<50||ssbLowCut>1000||cwPitch<500||cwPitch>1000) return false;
    if(mode==DemodMode::CW)return bandwidth>=100&&bandwidth<=1000;
    if(isFm(mode)) return bandwidth>=150000&&bandwidth<=250000;
    if(isSsb(mode)) return bandwidth>=1500&&bandwidth<=4000;
    if(mode==DemodMode::NBFM) return bandwidth>=8000&&bandwidth<=25000;
    return bandwidth>=2000&&bandwidth<=12000;
}
BookmarkStore loadBookmarks() {
    QSettings s;BookmarkStore store;store.categories=s.value(QStringLiteral("bookmarks/categories")).toStringList();
    store.categories.removeDuplicates();
    for(const auto& v:s.value(QStringLiteral("bookmarks/entries")).toList()) {
        const auto m=v.toMap();Bookmark b;bool ok=false;
        b.name=m.value("name").toString();b.category=m.value("category").toString();
        b.frequency=m.value("frequency").toLongLong(&ok);if(!ok) continue;
        const int mode=m.value("mode",-1).toInt(&ok);if(!ok||mode<0||mode>=static_cast<int>(demodModeCount)) continue;b.mode=static_cast<DemodMode>(mode);
        b.bandwidth=m.value("bandwidth").toInt();b.sideband=m.value("sideband").toInt();b.deemphasis=m.value("deemphasis",50).toInt();b.agc=m.value("agc").toInt();b.squelch=m.value("squelch").toInt();
        b.ssbLowCut=m.value("ssbLowCut",300).toInt();
        b.cwPitch=m.value("cwPitch",800).toInt();
        if(b.valid()) {store.entries.append(b);if(!b.category.isEmpty()&&!store.categories.contains(b.category))store.categories.append(b.category);}
    }
    store.categories.removeAll(QString{});return store;
}
bool saveBookmarks(const BookmarkStore& store) {
    QVariantList list;for(const auto& b:store.entries) {if(!b.valid())return false;list.append(QVariantMap{{"name",b.name},{"category",b.category},{"frequency",b.frequency},{"mode",static_cast<int>(b.mode)},{"bandwidth",b.bandwidth},{"sideband",b.sideband},{"deemphasis",b.deemphasis},{"agc",b.agc},{"squelch",b.squelch},{"ssbLowCut",b.ssbLowCut},{"cwPitch",b.cwPitch}});}
    QSettings s;s.setValue(QStringLiteral("bookmarks/categories"),store.categories);s.setValue(QStringLiteral("bookmarks/entries"),list);s.sync();return s.status()==QSettings::NoError;
}
std::optional<Bookmark> addBookmarkDialog(QWidget* parent,const Bookmark& current,QStringList& categories) {
    QDialog dialog(parent);dialog.setObjectName("bookmarkEditor");dialog.setWindowTitle(QCoreApplication::translate("Bookmarks","Bookmark"));dialog.resize(520,dialog.sizeHint().height());
    QVBoxLayout layout(&dialog);QFormLayout form;form.setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);layout.addLayout(&form);
    QLineEdit name(current.name,&dialog);name.setObjectName("bookmarkName");form.addRow(QCoreApplication::translate("Bookmarks","Name"),&name);
    QComboBox category(&dialog);category.setObjectName("bookmarkCategory");category.setEditable(true);category.setMinimumContentsLength(24);category.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);category.setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);category.addItem(QString{});category.addItems(categories);category.setCurrentText(current.category);form.addRow(QCoreApplication::translate("Bookmarks","Category (type to create)"),&category);
    QLineEdit frequency(QString::number(current.frequency),&dialog);frequency.setObjectName("bookmarkFrequency");
    frequency.setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{1,15}")),&frequency));form.addRow(QCoreApplication::translate("Bookmarks","Frequency (Hz)"),&frequency);
    QComboBox mode(&dialog);mode.setObjectName("bookmarkMode");
    for(const auto& [m,label]:std::initializer_list<std::pair<DemodMode,const char*>>{{DemodMode::AM,QT_TRANSLATE_NOOP("Bookmarks","AM")},{DemodMode::ECSS,QT_TRANSLATE_NOOP("Bookmarks","ECSS")},{DemodMode::CW,QT_TRANSLATE_NOOP("Bookmarks","CW")},{DemodMode::USB,QT_TRANSLATE_NOOP("Bookmarks","USB")},{DemodMode::LSB,QT_TRANSLATE_NOOP("Bookmarks","LSB")},{DemodMode::NBFM,QT_TRANSLATE_NOOP("Bookmarks","NFM")},{DemodMode::BroadcastFmMono,QT_TRANSLATE_NOOP("Bookmarks","WFM mono")},{DemodMode::BroadcastFmStereo,QT_TRANSLATE_NOOP("Bookmarks","WFM stereo")}})mode.addItem(QCoreApplication::translate("Bookmarks",label),static_cast<int>(m));
    mode.setCurrentIndex(mode.findData(static_cast<int>(current.mode)));form.addRow(QCoreApplication::translate("Bookmarks","Mode"),&mode);
    QSpinBox bandwidth(&dialog);bandwidth.setObjectName("bookmarkBandwidth");bandwidth.setRange(100,250000);bandwidth.setValue(current.bandwidth);bandwidth.setSuffix(QCoreApplication::translate("Bookmarks"," Hz"));form.addRow(QCoreApplication::translate("Bookmarks","RF bandwidth"),&bandwidth);
    QSpinBox pitch(&dialog);pitch.setObjectName("bookmarkCwPitch");pitch.setRange(500,1000);pitch.setSingleStep(10);pitch.setValue(current.cwPitch);pitch.setSuffix(QCoreApplication::translate("Bookmarks"," Hz"));form.addRow(QCoreApplication::translate("Bookmarks","CW sidetone"),&pitch);
    QSpinBox low(&dialog),high(&dialog);low.setObjectName("bookmarkSsbLowCut");high.setObjectName("bookmarkSsbHighCut");low.setRange(50,1000);low.setSingleStep(50);low.setValue(current.ssbLowCut);high.setRange(1550,5000);high.setSingleStep(50);high.setValue(current.ssbLowCut+(isSsb(current.mode)?current.bandwidth:2400));low.setSuffix(QCoreApplication::translate("Bookmarks"," Hz"));high.setSuffix(QCoreApplication::translate("Bookmarks"," Hz"));form.addRow(QCoreApplication::translate("Bookmarks","Low cut frequency"),&low);form.addRow(QCoreApplication::translate("Bookmarks","High cut frequency"),&high);
    QComboBox side(&dialog);side.setObjectName("bookmarkEcssSideband");side.addItem(QStringLiteral("DSB"),0);side.addItem(QStringLiteral("USB"),1);side.addItem(QStringLiteral("LSB"),2);side.setCurrentIndex(side.findData(current.sideband));form.addRow(QCoreApplication::translate("Bookmarks","ECSS sideband"),&side);
    QComboBox deemphasis(&dialog);deemphasis.setObjectName("bookmarkDeemphasis");deemphasis.addItem(QStringLiteral("50 µs"),50);deemphasis.addItem(QStringLiteral("75 µs"),75);deemphasis.setCurrentIndex(deemphasis.findData(current.deemphasis));form.addRow(QCoreApplication::translate("Bookmarks","WFM de-emphasis"),&deemphasis);
    QComboBox agc(&dialog);agc.setObjectName("bookmarkAgc");agc.addItem(QCoreApplication::translate("Bookmarks","Off"),0);agc.addItem(QCoreApplication::translate("Bookmarks","Fast"),1);agc.addItem(QCoreApplication::translate("Bookmarks","Slow"),2);agc.setCurrentIndex(agc.findData(current.agc));form.addRow(QCoreApplication::translate("Bookmarks","DSP AGC"),&agc);
    QSpinBox squelch(&dialog);squelch.setObjectName("bookmarkSquelch");squelch.setRange(0,100);squelch.setSuffix(QStringLiteral(" %"));squelch.setValue(current.squelch);form.addRow(QCoreApplication::translate("Bookmarks","Squelch"),&squelch);
    const auto updateHigh=[&]{const QSignalBlocker block(high);high.setRange(low.value()+1500,low.value()+4000);high.setValue(low.value()+bandwidth.value());};
    const auto updateMode=[&]{const auto m=static_cast<DemodMode>(mode.currentData().toInt());const int lo=isFm(m)?150000:isSsb(m)?1500:m==DemodMode::NBFM?8000:m==DemodMode::CW?100:2000;const int hi=isFm(m)?250000:isSsb(m)?4000:m==DemodMode::NBFM?25000:m==DemodMode::CW?1000:12000;bandwidth.setRange(lo,hi);form.setRowVisible(&bandwidth,!isSsb(m));form.setRowVisible(&pitch,m==DemodMode::CW);form.setRowVisible(&low,isSsb(m));form.setRowVisible(&high,isSsb(m));form.setRowVisible(&side,m==DemodMode::ECSS);form.setRowVisible(&deemphasis,isFm(m));form.setRowVisible(&squelch,m==DemodMode::NBFM);updateHigh();};
    auto previousMode=current.mode;
    QObject::connect(&mode,&QComboBox::currentIndexChanged,&dialog,[&]{
        const auto next=static_cast<DemodMode>(mode.currentData().toInt());
        const bool newCw=next==DemodMode::CW && previousMode!=DemodMode::CW;
        updateMode();if(newCw)bandwidth.setValue(500);previousMode=next;
    });
    QObject::connect(&low,qOverload<int>(&QSpinBox::valueChanged),&dialog,[&](int v){const int upper=std::clamp(high.value(),v+1500,v+4000);{const QSignalBlocker block(bandwidth);bandwidth.setValue(upper-v);}updateHigh();});
    QObject::connect(&high,qOverload<int>(&QSpinBox::valueChanged),&dialog,[&](int v){const QSignalBlocker block(bandwidth);bandwidth.setValue(v-low.value());});
    updateMode();
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);layout.addWidget(&buttons);
    QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(&buttons,&QDialogButtonBox::accepted,&dialog,[&]{bool ok=false;const auto hz=frequency.text().toLongLong(&ok);auto b=current;b.name=name.text().trimmed();b.category=category.currentText().trimmed();b.frequency=hz;b.mode=static_cast<DemodMode>(mode.currentData().toInt());b.bandwidth=bandwidth.value();b.cwPitch=pitch.value();b.ssbLowCut=low.value();b.sideband=side.currentData().toInt();b.deemphasis=deemphasis.currentData().toInt();b.agc=agc.currentData().toInt();b.squelch=squelch.value();if(!ok||!b.valid()){QMessageBox::warning(&dialog,QCoreApplication::translate("Bookmarks","Bookmark"),QCoreApplication::translate("Bookmarks","Enter a valid name, frequency and supported filter settings."));return;}dialog.accept();});
    if(dialog.exec()!=QDialog::Accepted)return {};
    auto result=current;result.name=name.text().trimmed();result.category=category.currentText().trimmed();result.frequency=frequency.text().toLongLong();result.mode=static_cast<DemodMode>(mode.currentData().toInt());result.bandwidth=bandwidth.value();result.cwPitch=pitch.value();result.ssbLowCut=low.value();result.sideband=side.currentData().toInt();result.deemphasis=deemphasis.currentData().toInt();result.agc=agc.currentData().toInt();result.squelch=squelch.value();
    if(!result.category.isEmpty()&&!categories.contains(result.category))categories.append(result.category);
    return result;
}
std::optional<Bookmark> manageBookmarksDialog(QWidget* parent,BookmarkStore& store) {
    auto working=store;std::optional<Bookmark> selected;QDialog dialog(parent);dialog.setObjectName("bookmarksDialog");dialog.setWindowTitle(QCoreApplication::translate("Bookmarks","Bookmarks"));dialog.resize(560,400);QVBoxLayout layout(&dialog);
    QTreeWidget tree(&dialog);tree.setObjectName("bookmarksTree");tree.setHeaderLabels({QCoreApplication::translate("Bookmarks","Name"),QCoreApplication::translate("Bookmarks","Frequency (Hz)")});layout.addWidget(&tree);
    QLabel details(&dialog);details.setObjectName("bookmarkDetails");details.setTextFormat(Qt::PlainText);details.setWordWrap(true);details.setText(QCoreApplication::translate("Bookmarks","Select a bookmark to view its settings."));layout.addWidget(&details);
    const auto refresh=[&]{tree.clear();for(const auto& category:bookmarkCategories(working)){auto* group=new QTreeWidgetItem(&tree,{category.isEmpty()?QCoreApplication::translate("Bookmarks","Uncategorized"):category});group->setData(0,Qt::UserRole,-1);group->setData(0,Qt::UserRole+1,category);for(const int i:bookmarkIndexes(working,category)){const auto& b=working.entries[i];auto* item=new QTreeWidgetItem(group,{b.name,QString::number(b.frequency)});item->setData(0,Qt::UserRole,i);}group->setExpanded(true);}};
    refresh();QHBoxLayout actions;layout.addLayout(&actions);
    QPushButton open(QCoreApplication::translate("Bookmarks","Recall"),&dialog),edit(QCoreApplication::translate("Bookmarks","Edit"),&dialog),remove(QCoreApplication::translate("Bookmarks","Delete"),&dialog),newCategory(QCoreApplication::translate("Bookmarks","New category"),&dialog),renameCategory(QCoreApplication::translate("Bookmarks","Rename category"),&dialog);open.setObjectName("recallBookmark");edit.setObjectName("editBookmark");remove.setObjectName("deleteBookmark");newCategory.setObjectName("newBookmarkCategory");renameCategory.setObjectName("renameBookmarkCategory");for(auto* b:{&open,&edit,&remove,&newCategory,&renameCategory})actions.addWidget(b);
    const auto index=[&]{auto* item=tree.currentItem();return item?item->data(0,Qt::UserRole).toInt():-1;};
    QObject::connect(&tree,&QTreeWidget::currentItemChanged,&dialog,[&]{const int i=index();details.setText(i>=0&&i<working.entries.size()?bookmarkDetails(working.entries[i]):QCoreApplication::translate("Bookmarks","Select a bookmark to view its settings."));});
    const auto recall=[&]{const int i=index();if(i<0||i>=working.entries.size())return;selected=working.entries[i];dialog.accept();};
    QObject::connect(&open,&QPushButton::clicked,&dialog,recall);QObject::connect(&tree,&QTreeWidget::itemDoubleClicked,&dialog,[&](QTreeWidgetItem*,int){recall();});
    QObject::connect(&edit,&QPushButton::clicked,&dialog,[&]{const int i=index();if(i<0||i>=working.entries.size())return;if(auto b=addBookmarkDialog(&dialog,working.entries[i],working.categories)){working.entries[i]=*b;refresh();}});
    QObject::connect(&newCategory,&QPushButton::clicked,&dialog,[&]{bool ok=false;auto name=QInputDialog::getText(&dialog,QCoreApplication::translate("Bookmarks","New category"),QCoreApplication::translate("Bookmarks","Category name"),QLineEdit::Normal,{},&ok).trimmed();if(ok&&!name.isEmpty()&&!working.categories.contains(name)){working.categories.append(name);refresh();}});
    QObject::connect(&renameCategory,&QPushButton::clicked,&dialog,[&]{auto* item=tree.currentItem();if(!item||index()>=0)return;const auto old=item->data(0,Qt::UserRole+1).toString();if(old.isEmpty())return;bool ok=false;const auto name=QInputDialog::getText(&dialog,QCoreApplication::translate("Bookmarks","Rename category"),QCoreApplication::translate("Bookmarks","Category name"),QLineEdit::Normal,old,&ok).trimmed();if(!ok||name.isEmpty()||working.categories.contains(name))return;working.categories[working.categories.indexOf(old)]=name;for(auto& b:working.entries)if(b.category==old)b.category=name;refresh();});
    QObject::connect(&remove,&QPushButton::clicked,&dialog,[&]{auto* item=tree.currentItem();if(!item)return;const int i=index();if(i>=0&&i<working.entries.size()){working.entries.removeAt(i);refresh();return;}const auto c=item->data(0,Qt::UserRole+1).toString();if(c.isEmpty())return;working.categories.removeAll(c);for(auto& b:working.entries)if(b.category==c)b.category.clear();refresh();});
    QDialogButtonBox buttons(QDialogButtonBox::Save|QDialogButtonBox::Cancel,&dialog);layout.addWidget(&buttons);QObject::connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()!=QDialog::Accepted)return {};
    if(!saveBookmarks(working)){QMessageBox::warning(parent,QCoreApplication::translate("Bookmarks","Bookmarks"),QCoreApplication::translate("Bookmarks","Could not save bookmarks."));return {};}
    store=working;return selected;
}
}
