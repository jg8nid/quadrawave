#include "device_setting_policy.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QStandardPaths>

namespace qw {
namespace {
QString text(std::string_view value) {
    return QString::fromUtf8(value.data(),static_cast<qsizetype>(value.size()));
}
QString typeName(SettingType type) {
    switch(type) {
    case SettingType::Boolean: return QStringLiteral("boolean");
    case SettingType::Integer: return QStringLiteral("integer");
    case SettingType::Real: return QStringLiteral("real");
    case SettingType::String: return QStringLiteral("string");
    case SettingType::Choice: return QStringLiteral("choice");
    }
    return {};
}
bool knownType(const QString& value) {
    for (auto type : {SettingType::Boolean,SettingType::Integer,SettingType::Real,SettingType::String,SettingType::Choice})
        if(typeName(type)==value) return true;
    return false;
}
}
QString DeviceSettingPolicy::defaultPath() {
    const QDir executable(QCoreApplication::applicationDirPath());
    const auto configRoot=QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const auto userPath=configRoot.isEmpty()?QString{}:QDir(configRoot).filePath(QStringLiteral("Quadrawave/device-settings.json"));
    return resolvePath(userPath,
        executable.filePath(QStringLiteral("../share/quadrawave/device-settings.json")),
        executable.filePath(QStringLiteral("device-settings.json")));
}
QString DeviceSettingPolicy::resolvePath(const QString& userPath,const QString& installedPath,const QString& developmentPath) {
    // A present but unreadable or invalid override must fail closed; do not
    // silently use a more permissive distribution policy instead.
    const auto present=[](const QString& path){const QFileInfo info(path);return info.exists() || info.isSymLink();};
    if(present(userPath))return userPath;
    if(present(installedPath))return installedPath;
    if(present(developmentPath))return developmentPath;
    return installedPath;
}
DeviceSettingPolicy DeviceSettingPolicy::load(const QString& path) {
    DeviceSettingPolicy result;
    auto failure=[&](const QString& error) {
        result.drivers_={};
        result.warning_=(QStringLiteral("Device setting policy: %1: %2; device-specific settings require a stopped recording")
            .arg(path,error)).toStdString();
        return result;
    };
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)) return failure(file.errorString());
    if(file.size()>1024*1024) return failure(QStringLiteral("policy file exceeds 1 MiB"));
    QJsonParseError parse;
    const auto document=QJsonDocument::fromJson(file.readAll(),&parse);
    if(file.error()!=QFileDevice::NoError) return failure(file.errorString());
    if(parse.error!=QJsonParseError::NoError) return failure(parse.errorString());
    if(!document.isObject()) return failure(QStringLiteral("expected a JSON object"));
    const auto root=document.object();
    if(root.value(QStringLiteral("schema_version")).toDouble(-1)!=1 ||
        !root.value(QStringLiteral("drivers")).isObject())
        return failure(QStringLiteral("unsupported schema or missing drivers object"));
    const auto drivers=root.value(QStringLiteral("drivers")).toObject();
    for(auto driver=drivers.constBegin();driver!=drivers.constEnd();++driver) {
        const auto normalized=driver.key().toLower();
        if(normalized.isEmpty() || !driver.value().isObject() || result.drivers_.contains(normalized))
            return failure(QStringLiteral("invalid or duplicate driver: %1").arg(driver.key()));
        const auto scopes=driver.value().toObject();
        for(auto scope=scopes.constBegin();scope!=scopes.constEnd();++scope) {
            if((scope.key()!=QStringLiteral("device") && scope.key()!=QStringLiteral("channel")) ||
                !scope.value().isObject())
                return failure(QStringLiteral("invalid scope: %1/%2").arg(driver.key(),scope.key()));
            const auto settings=scope.value().toObject();
            for(auto setting=settings.constBegin();setting!=settings.constEnd();++setting) {
                const auto entry=setting.value().toObject();
                if(setting.key().isEmpty() || !setting.value().isObject() ||
                    !knownType(entry.value(QStringLiteral("type")).toString()) ||
                    !entry.value(QStringLiteral("live_change")).isBool())
                    return failure(QStringLiteral("invalid entry: %1/%2/%3").arg(driver.key(),scope.key(),setting.key()));
            }
        }
        result.drivers_.insert(normalized,scopes);
    }
    return result;
}
ChangePolicy DeviceSettingPolicy::changePolicy(std::string_view driver,std::string_view key,
                                               bool channelScoped,SettingType type) const {
    const auto entry=drivers_.value(text(driver).toLower()).toObject()
        .value(channelScoped?QStringLiteral("channel"):QStringLiteral("device")).toObject()
        .value(text(key)).toObject();
    if(entry.value(QStringLiteral("type")).toString()==typeName(type) &&
        entry.value(QStringLiteral("live_change")).toBool(false))
        return ChangePolicy::Live;
    return ChangePolicy::StoppedOnly;
}
}
