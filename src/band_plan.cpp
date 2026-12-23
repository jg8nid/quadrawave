#include "band_plan.hpp"
#include <QCoreApplication>
#include <QSettings>
#include <QVariantMap>
#include <QUuid>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QComboBox>
#include <QSpinBox>
#include <QPushButton>
#include <QColorDialog>
#include <QMessageBox>
#include <QLabel>
#include <QPixmap>
#include <QIcon>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace qw {
namespace {
QString id() {return QUuid::createUuid().toString(QUuid::WithoutBraces);}
std::pair<int,int> widthRange(DemodMode mode) {
    if(mode==DemodMode::CW) return {100,1000};
    if(isFm(mode)) return {150000,250000};
    if(isSsb(mode)) return {1500,4000};
    if(mode==DemodMode::NBFM) return {8000,25000};
    return {2000,12000};
}
std::optional<qint64> integer(const QVariant& v) {
    bool ok=false; const auto n=v.toString().toLongLong(&ok); return ok?std::optional<qint64>(n):std::nullopt;
}
QString text(std::optional<qint64> value) {return value?QString::number(*value):QString{};}
std::optional<BandPlan> editOne(QWidget* parent,BandPlan b) {
    QDialog dlg(parent); dlg.setWindowTitle(QCoreApplication::translate("BandPlan","Band settings")); dlg.setObjectName(QStringLiteral("bandEditor"));
    QVBoxLayout layout(&dlg); QFormLayout form; layout.addLayout(&form);
    const auto field=[&](const char* key,const QString& label,const QString& value){auto* w=new QLineEdit(value,&dlg); w->setObjectName(QString::fromLatin1(key)); form.addRow(label,w); return w;};
    auto* name=field("bandName",QCoreApplication::translate("BandPlan","Name"),b.name);
    auto* lo=field("bandLow",QCoreApplication::translate("BandPlan","Lower frequency (Hz)"),QString::number(b.lowHz));
    auto* hi=field("bandHigh",QCoreApplication::translate("BandPlan","Upper frequency (Hz)"),QString::number(b.highHz));
    auto* step=field("bandStep",QCoreApplication::translate("BandPlan","Step (Hz)"),QString::number(b.stepHz));
    auto* origin=field("bandOrigin",QCoreApplication::translate("BandPlan","Step origin (Hz)"),QString::number(b.originHz));
    auto* initial=field("bandInitial",QCoreApplication::translate("BandPlan","Initial frequency (Hz, optional)"),text(b.initialHz));
    auto* mode=new QComboBox(&dlg); mode->setObjectName(QStringLiteral("bandMode"));
    mode->addItem(QCoreApplication::translate("BandPlan","Keep current mode"),-1);
    for(const auto& [m,label]:std::initializer_list<std::pair<DemodMode,const char*>>{{DemodMode::AM,"AM"},{DemodMode::ECSS,"ECSS"},{DemodMode::CW,"CW"},{DemodMode::USB,"USB"},{DemodMode::LSB,"LSB"},{DemodMode::NBFM,"NFM"},{DemodMode::BroadcastFmMono,QT_TRANSLATE_NOOP("BandPlan","WFM mono")},{DemodMode::BroadcastFmStereo,QT_TRANSLATE_NOOP("BandPlan","WFM stereo")}}) mode->addItem(QCoreApplication::translate("BandPlan",label),static_cast<int>(m));
    mode->setCurrentIndex(mode->findData(b.mode?static_cast<int>(*b.mode):-1)); form.addRow(QCoreApplication::translate("BandPlan","Initial mode"),mode);
    auto* bw=field("bandBandwidth",QCoreApplication::translate("BandPlan","RF bandwidth (Hz, optional)"),b.bandwidthHz?QString::number(*b.bandwidthHz):QString{});
    bw->setEnabled(mode->currentData().toInt()>=0);
    QObject::connect(mode,&QComboBox::currentIndexChanged,&dlg,[=]{bw->setEnabled(mode->currentData().toInt()>=0);});
    auto* color=field("bandColor",QCoreApplication::translate("BandPlan","Display color"),b.color.name());
    auto* pick=new QPushButton(QCoreApplication::translate("BandPlan","Choose color…"),&dlg); form.addRow(QString{},pick);
    QObject::connect(pick,&QPushButton::clicked,&dlg,[&]{const auto chosen=QColorDialog::getColor(QColor(color->text()),&dlg); if(chosen.isValid()) color->setText(chosen.name());});
    auto* priority=new QSpinBox(&dlg); priority->setObjectName(QStringLiteral("bandPriority")); priority->setRange(-999,999); priority->setValue(b.priority); form.addRow(QCoreApplication::translate("BandPlan","Overlap priority"),priority);
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dlg); layout.addWidget(&buttons);
    QObject::connect(&buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    QObject::connect(&buttons,&QDialogButtonBox::accepted,&dlg,[&]{
        auto candidate=b; candidate.name=name->text().trimmed();
        const auto l=integer(lo->text()),h=integer(hi->text()),s=integer(step->text()),o=integer(origin->text());
        auto i=integer(initial->text()); const auto width=integer(bw->text());
        bool ok=l&&h&&s&&o&&(initial->text().trimmed().isEmpty()||i.has_value());
        if(ok) {candidate.lowHz=*l;candidate.highHz=*h;candidate.stepHz=*s;candidate.originHz=*o;candidate.initialHz=i;}
        const int m=mode->currentData().toInt(); candidate.mode=m>=0?std::optional<DemodMode>(static_cast<DemodMode>(m)):std::nullopt;
        candidate.bandwidthHz.reset();
        if(candidate.mode && !bw->text().trimmed().isEmpty()) {if(!width || *width<1 || *width>250000) ok=false; else candidate.bandwidthHz=static_cast<int>(*width);}
        candidate.color=QColor(color->text());candidate.priority=priority->value();
        if(candidate.lastHz && !candidate.contains(*candidate.lastHz)) candidate.lastHz.reset();
        if(!ok || !candidate.valid()) {QMessageBox::warning(&dlg,QCoreApplication::translate("BandPlan","Invalid band"),QCoreApplication::translate("BandPlan","Enter a name, ordered frequencies, a positive step, a valid color and a bandwidth supported by the selected mode. Optional frequencies must be inside the band.")); return;}
        b=std::move(candidate); dlg.accept();
    });
    if(dlg.exec()==QDialog::Accepted) return b;
    return {};
}
}
bool BandPlan::valid() const {
    if(id.isEmpty() || name.trimmed().isEmpty() || lowHz<0 || highHz<=lowHz || highHz>maxBandHz || stepHz<=0 || stepHz>maxBandHz || originHz<0 || originHz>maxBandHz || !color.isValid() || (initialHz&&!contains(*initialHz)) || (lastHz&&!contains(*lastHz))) return false;
    if(mode && (static_cast<int>(*mode)<0 || static_cast<std::size_t>(*mode)>=demodModeCount)) return false;
    if(bandwidthHz) {if(!mode) return false; const auto [lo,hi]=widthRange(*mode); if(*bandwidthHz<lo || *bandwidthHz>hi) return false;}
    return true;
}
qint64 BandPlan::targetHz() const {
    if(lastHz && contains(*lastHz)) return *lastHz;
    if(initialHz && contains(*initialHz)) return *initialHz;
    const auto mid=lowHz+(highHz-lowHz)/2;
    const auto snapped=originHz+static_cast<qint64>(std::llround(static_cast<double>(mid-originHz)/static_cast<double>(stepHz)))*stepHz;
    return contains(snapped)?snapped:mid;
}
const BandPlan* bandAt(const BandPlans& bands,qint64 hz) {
    const BandPlan* result=nullptr;
    for(const auto& b:bands) if(b.contains(hz) && (!result || b.priority>result->priority)) result=&b;
    return result;
}
namespace {
qint64 floorDiv(qint64 n,qint64 d) {const auto q=n/d,r=n%d;return q-(r<0?1:0);}
}
std::optional<qint64> snapBandFrequency(const BandPlan& b,qint64 hz) {
    if(!b.valid() || !b.contains(hz)) return {};
    const auto first=-floorDiv(b.originHz-b.lowHz,b.stepHz);
    const auto last=floorDiv(b.highHz-b.originHz,b.stepHz);
    if(first>last) return {};
    const auto k=floorDiv(hz-b.originHz,b.stepHz);
    const auto rem=hz-b.originHz-k*b.stepHz;
    const auto nearest=k+(rem>=b.stepHz-rem?1:0);
    return b.originHz+std::clamp(nearest,first,last)*b.stepHz;
}
std::optional<qint64> stepBandFrequency(const BandPlan& b,qint64 hz,int direction) {
    if(!b.valid() || !b.contains(hz) || !direction) return {};
    const auto k=floorDiv(hz-b.originHz,b.stepHz);
    const auto rem=hz-b.originHz-k*b.stepHz;
    const auto target=b.originHz+(direction>0?k+1:k-(rem==0?1:0))*b.stepHz;
    return b.contains(target)?std::optional<qint64>(target):std::nullopt;
}
BandPlans loadBandPlans() {
    BandPlans bands;
    for(const auto& item:QSettings().value(QStringLiteral("bands/plans")).toList()) {
        const auto m=item.toMap(); BandPlan b;
        b.id=m.value("id").toString(); b.name=m.value("name").toString();
        b.lowHz=integer(m.value("low")).value_or(-1); b.highHz=integer(m.value("high")).value_or(-1);
        b.stepHz=integer(m.value("step")).value_or(0); b.originHz=integer(m.value("origin")).value_or(-1);
        b.initialHz=integer(m.value("initial"));b.lastHz=integer(m.value("last"));
        const auto mode=integer(m.value("mode")); if(mode && *mode>=0 && *mode<static_cast<qint64>(demodModeCount)) b.mode=static_cast<DemodMode>(*mode);
        else if(mode && *mode!=-1) continue;
        const auto width=integer(m.value("bandwidth")); if(width && *width>0 && *width<=250000) b.bandwidthHz=static_cast<int>(*width); else if(width) continue;
        b.color=QColor(m.value("color").toString()); b.priority=m.value("priority").toInt();
        if(b.valid() && std::none_of(bands.begin(),bands.end(),[&](const BandPlan& x){return x.id==b.id;})) bands.append(std::move(b));
    }
    return bands;
}
bool saveBandPlans(const BandPlans& bands) {
    QVariantList list;
    for(const auto& b:bands) {
        if(!b.valid()) return false;
        QVariantMap m{{"id",b.id},{"name",b.name},{"low",b.lowHz},{"high",b.highHz},{"step",b.stepHz},{"origin",b.originHz},{"color",b.color.name()},{"priority",b.priority}};
        if(b.initialHz) m.insert("initial",*b.initialHz);
        if(b.lastHz) m.insert("last",*b.lastHz);
        if(b.mode) m.insert("mode",static_cast<int>(*b.mode));
        if(b.bandwidthHz) m.insert("bandwidth",*b.bandwidthHz);
        list.append(m);
    }
    QSettings s;s.setValue(QStringLiteral("bands/plans"),list);s.sync();return s.status()==QSettings::NoError;
}
std::optional<BandPlans> editBandPlans(QWidget* parent,const BandPlans& bands) {
    auto working=bands; QDialog dlg(parent); dlg.setObjectName(QStringLiteral("bandPlanDialog")); dlg.setWindowTitle(QCoreApplication::translate("BandPlan","Band plans")); dlg.resize(540,340);
    QVBoxLayout layout(&dlg); auto* list=new QListWidget(&dlg); list->setObjectName(QStringLiteral("bandPlanList")); layout.addWidget(list);
    const auto refresh=[&](const QString& selected){list->clear();QVector<int> order;for(int i=0;i<working.size();++i)order.append(i);std::stable_sort(order.begin(),order.end(),[&](int a,int b){return std::tie(working[a].lowHz,working[a].highHz)<std::tie(working[b].lowHz,working[b].highHz);});for(int i:order) {const auto& b=working[i];auto* item=new QListWidgetItem(QStringLiteral("%1  ·  %2 – %3 Hz").arg(b.name).arg(b.lowHz).arg(b.highHz),list);item->setData(Qt::UserRole,b.id);QPixmap swatch(14,14);swatch.fill(b.color);item->setIcon(QIcon(swatch));if(b.id==selected)list->setCurrentItem(item);}if(!list->currentItem()&&list->count())list->setCurrentRow(0);};
    const auto index=[&]{if(!list->currentItem())return -1;const auto id=list->currentItem()->data(Qt::UserRole).toString();for(int i=0;i<working.size();++i)if(working[i].id==id)return i;return -1;};
    refresh({}); QHBoxLayout row; layout.addLayout(&row);
    auto* add=new QPushButton(QCoreApplication::translate("BandPlan","Add"),&dlg);add->setObjectName(QStringLiteral("addBand"));auto* edit=new QPushButton(QCoreApplication::translate("BandPlan","Edit"),&dlg);auto* remove=new QPushButton(QCoreApplication::translate("BandPlan","Delete"),&dlg);row.addWidget(add);row.addWidget(edit);row.addWidget(remove);row.addStretch();
    QObject::connect(add,&QPushButton::clicked,&dlg,[&]{BandPlan b;b.id=id();b.highHz=1000000;if(auto v=editOne(&dlg,b)){working.append(*v);refresh(v->id);}});
    const auto editSelected=[&]{const int r=index();if(r>=0&&r<working.size()) if(auto v=editOne(&dlg,working[r])){working[r]=*v;refresh(v->id);}};
    QObject::connect(edit,&QPushButton::clicked,&dlg,editSelected);QObject::connect(list,&QListWidget::itemDoubleClicked,&dlg,[&]{editSelected();});
    QObject::connect(remove,&QPushButton::clicked,&dlg,[&]{const int r=index();if(r>=0&&r<working.size()){working.removeAt(r);refresh({});}});
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dlg);layout.addWidget(&buttons);QObject::connect(&buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);QObject::connect(&buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    if(dlg.exec()==QDialog::Accepted) return working;
    return {};
}
}
