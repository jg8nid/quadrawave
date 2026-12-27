// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "data_transfer.hpp"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSettings>
#include <QSet>
#include <cmath>
#include <limits>

namespace qw {
namespace {
QString kindName(TransferKind kind) {
    switch(kind) {case TransferKind::Settings:return QStringLiteral("settings");case TransferKind::Bookmarks:return QStringLiteral("bookmarks");case TransferKind::Bands:return QStringLiteral("bands");}
    return {};
}
bool dataKey(const QString& key) {return key==QStringLiteral("bookmarks/categories") || key==QStringLiteral("bookmarks/entries") || key==QStringLiteral("bands/plans");}
QJsonObject encodeSetting(const QVariant& v) {
    if(v.metaType().id()==QMetaType::QByteArray)return {{"type","bytes"},{"value",QString::fromLatin1(v.toByteArray().toBase64())}};
    if(v.metaType().id()==QMetaType::QStringList)return {{"type","strings"},{"value",QJsonArray::fromStringList(v.toStringList())}};
    return {{"type","json"},{"value",QJsonValue::fromVariant(v)}};
}
bool number(const QJsonObject& o,const char* key,qint64& out) {
    const auto v=o.value(QLatin1String(key));
    if(!v.isDouble())return false;
    const double n=v.toDouble();if(!std::isfinite(n)||std::floor(n)!=n||n < -9007199254740991.0 || n > 9007199254740991.0)return false;
    out=static_cast<qint64>(n);return true;
}
bool integer(const QJsonObject& o,const char* key,int& out) {qint64 n=0;if(!number(o,key,n)||n<std::numeric_limits<int>::min()||n>std::numeric_limits<int>::max())return false;out=static_cast<int>(n);return true;}
bool optionalHz(const QJsonObject& o,const char* key,std::optional<qint64>& out) {if(!o.contains(QLatin1String(key)))return true;qint64 n=0;if(!number(o,key,n))return false;out=n;return true;}
}
QJsonObject makeTransferDocument(TransferKind kind) {
    QJsonObject root{{"format","quadrawave"},{"version",1},{"kind",kindName(kind)}};
    QSettings s;
    if(kind==TransferKind::Settings) {
        QJsonObject values;for(const auto& key:s.allKeys())if(!dataKey(key) && key!=QStringLiteral("startup/lastReceiverId"))values.insert(key,encodeSetting(s.value(key)));
        root.insert("settings",values);
    } else if(kind==TransferKind::Bookmarks) {
        const auto store=loadBookmarks();QJsonArray entries;
        for(const auto& b:store.entries)entries.append(QJsonObject{{"name",b.name},{"category",b.category},{"frequency",b.frequency},{"mode",static_cast<int>(b.mode)},{"bandwidth",b.bandwidth},{"sideband",b.sideband},{"deemphasis",b.deemphasis},{"agc",b.agc},{"squelch",b.squelch},{"ssbLowCut",b.ssbLowCut},{"cwPitch",b.cwPitch}});
        root.insert("categories",QJsonArray::fromStringList(store.categories));root.insert("entries",entries);
    } else {
        QJsonArray plans;for(const auto& b:loadBandPlans()) {
            QJsonObject o{{"id",b.id},{"name",b.name},{"low",b.lowHz},{"high",b.highHz},{"step",b.stepHz},{"origin",b.originHz},{"color",b.color.name()},{"priority",b.priority}};
            if(b.initialHz)o.insert("initial",*b.initialHz);
            if(b.lastHz)o.insert("last",*b.lastHz);
            if(b.mode)o.insert("mode",static_cast<int>(*b.mode));
            if(b.bandwidthHz)o.insert("bandwidth",*b.bandwidthHz);
            plans.append(o);
        }root.insert("plans",plans);
    }return root;
}
bool readTransferDocument(const QJsonObject& root,TransferKind kind,TransferData& data) {
    if(root.value("format")!=QStringLiteral("quadrawave")||root.value("version")!=1||root.value("kind")!=kindName(kind))return false;
    TransferData result;
    if(kind==TransferKind::Settings) {
        if(!root.value("settings").isObject())return false;
        const auto values=root.value("settings").toObject();
        for(auto it=values.begin();it!=values.end();++it) {
            if(it.key().isEmpty()||it.key().startsWith('/')||it.key().endsWith('/')||it.key().contains("//")||dataKey(it.key())||it.key()==QStringLiteral("startup/lastReceiverId")||!it.value().isObject())return false;
            const auto o=it.value().toObject();const auto type=o.value("type").toString();const auto v=o.value("value");QVariant value;
            if(type=="bytes") {if(!v.isString())return false;const auto decoded=QByteArray::fromBase64Encoding(v.toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);if(!decoded)return false;value=decoded.decoded;}
            else if(type=="strings") {if(!v.isArray())return false;QStringList strings;for(const auto& x:v.toArray()){if(!x.isString())return false;strings.append(x.toString());}value=strings;}
            else if(type=="json") {if(v.isUndefined()||v.isNull())return false;value=v.toVariant();}
            else return false;
            result.settings.insert(it.key(),value);
        }
    } else if(kind==TransferKind::Bookmarks) {
        if(!root.value("categories").isArray()||!root.value("entries").isArray())return false;
        for(const auto& c:root.value("categories").toArray()) {if(!c.isString()||c.toString().isEmpty()||result.bookmarks.categories.contains(c.toString()))return false;result.bookmarks.categories.append(c.toString());}
        for(const auto& value:root.value("entries").toArray()) {
            if(!value.isObject())return false;
            const auto o=value.toObject();Bookmark b;int mode=0;
            if(!o.value("name").isString()||!o.value("category").isString()||!number(o,"frequency",b.frequency)||!integer(o,"mode",mode)||!integer(o,"bandwidth",b.bandwidth)||!integer(o,"sideband",b.sideband)||!integer(o,"deemphasis",b.deemphasis)||!integer(o,"agc",b.agc)||!integer(o,"squelch",b.squelch)||!integer(o,"ssbLowCut",b.ssbLowCut))return false;
            if(o.contains("cwPitch")&&!integer(o,"cwPitch",b.cwPitch))return false;
            b.name=o.value("name").toString();b.category=o.value("category").toString();b.mode=static_cast<DemodMode>(mode);if(!b.valid())return false;
            if(!b.category.isEmpty()&&!result.bookmarks.categories.contains(b.category))return false;
            result.bookmarks.entries.append(b);
        }
    } else {
        if(!root.value("plans").isArray())return false;
        QSet<QString> ids;
        for(const auto& value:root.value("plans").toArray()) {
            if(!value.isObject())return false;
            const auto o=value.toObject();BandPlan b;int mode=0,width=0;
            if(!o.value("id").isString()||!o.value("name").isString()||!o.value("color").isString()||!number(o,"low",b.lowHz)||!number(o,"high",b.highHz)||!number(o,"step",b.stepHz)||!number(o,"origin",b.originHz)||!integer(o,"priority",b.priority)||!optionalHz(o,"initial",b.initialHz)||!optionalHz(o,"last",b.lastHz))return false;
            b.id=o.value("id").toString();b.name=o.value("name").toString();b.color=QColor(o.value("color").toString());
            if(o.contains("mode")){if(!integer(o,"mode",mode)||mode<0||mode>=static_cast<int>(demodModeCount))return false;b.mode=static_cast<DemodMode>(mode);}
            if(o.contains("bandwidth")){if(!integer(o,"bandwidth",width))return false;b.bandwidthHz=width;}
            if(!b.valid()||ids.contains(b.id))return false;
            ids.insert(b.id);result.bands.append(b);
        }
    }data=std::move(result);return true;
}
bool writeTransferFile(const QString& path,const QJsonObject& document) {QSaveFile file(path);if(!file.open(QIODevice::WriteOnly))return false;const auto bytes=QJsonDocument(document).toJson(QJsonDocument::Indented);return file.write(bytes)==bytes.size()&&file.commit();}
bool readTransferFile(const QString& path,TransferKind kind,TransferData& data) {QFile file(path);if(!file.open(QIODevice::ReadOnly)||file.size()>8*1024*1024)return false;QJsonParseError error;const auto doc=QJsonDocument::fromJson(file.readAll(),&error);return error.error==QJsonParseError::NoError&&doc.isObject()&&readTransferDocument(doc.object(),kind,data);}
bool restoreSettings(const QMap<QString,QVariant>& values) {QSettings s;for(const auto& key:s.allKeys())if(!dataKey(key))s.remove(key);for(auto i=values.begin();i!=values.end();++i)s.setValue(i.key(),i.value());s.sync();return s.status()==QSettings::NoError;}
bool resetSettings(bool removeBookmarks,bool removeBands) {
    QSettings settings;settings.setFallbacksEnabled(false);
    for(const auto& key:settings.allKeys()) {
        const bool bookmarkData=key==QStringLiteral("bookmarks/categories") || key==QStringLiteral("bookmarks/entries");
        const bool bandData=key==QStringLiteral("bands/plans");
        if((bookmarkData && !removeBookmarks) || (bandData && !removeBands)) continue;
        settings.remove(key);
    }
    settings.sync();return settings.status()==QSettings::NoError;
}
BookmarkStore mergeBookmarks(const BookmarkStore& existing,const BookmarkStore& incoming) {auto result=existing;for(const auto& c:incoming.categories)if(!result.categories.contains(c))result.categories.append(c);for(const auto& b:incoming.entries)if(!result.entries.contains(b))result.entries.append(b);return result;}
BandPlans mergeBands(const BandPlans& existing,const BandPlans& incoming) {auto result=existing;for(const auto& b:incoming) {bool found=false;for(const auto& e:result)if(e.id==b.id){found=true;break;}if(!found)result.append(b);}return result;}
}
