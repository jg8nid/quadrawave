// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "device_profile.hpp"
#include <QCryptographicHash>
#include <QSettings>
#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <limits>

namespace qw {
namespace {
QString root(const std::string& id) {
    return QStringLiteral("receivers/") +
        QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromStdString(id), QCryptographicHash::Sha256).toHex());
}
QString channelKey(const std::string& id, std::size_t channel) {
    return root(id) + QStringLiteral("/channel_%1").arg(static_cast<qulonglong>(channel));
}
bool allowed(const Setting& setting) {
    return setting.presentation == Presentation::SampleRate || setting.presentation == Presentation::Bandwidth ||
        setting.presentation == Presentation::Gain || setting.id == "antenna" || setting.id == "agc" ||
        setting.id.starts_with("device:") || setting.id.starts_with("channel:") || setting.id == "app:allowHfTuning" || setting.id == "app:autoDirectSampling" || setting.id == "app:directSamplingThreshold" || setting.id == "app:directSamplingInput";
}
bool validValue(const Setting& setting,const QString& value) {
    if(setting.type==SettingType::Choice)
        return std::any_of(setting.choices.begin(),setting.choices.end(),[&](const Choice& c){return QString::fromStdString(c.value)==value;});
    if(setting.type==SettingType::Boolean) return value=="true"||value=="false"||value=="0"||value=="1";
    if(setting.type==SettingType::Integer || setting.type==SettingType::Real) {
        bool ok=false;const double number=value.toDouble(&ok);if(!ok || !std::isfinite(number))return false;
        if(setting.type==SettingType::Integer && std::floor(number)!=number)return false;
        return setting.ranges.empty()||std::any_of(setting.ranges.begin(),setting.ranges.end(),[&](const Range& r){return number>=r.minimum&&number<=r.maximum;});
    }
    return true;
}
}
std::optional<std::size_t> savedChannel(const std::string& id) {
    if (id.empty()) return {};
    QSettings settings;
    bool ok = false;
    const auto ch = settings.value(root(id) + QStringLiteral("/selectedChannel")).toULongLong(&ok);
    if (!ok || ch > std::numeric_limits<std::size_t>::max()) return {};
    return static_cast<std::size_t>(ch);
}
std::optional<double> savedReceiveFrequency(const std::string& id,std::size_t channel) {
    if(id.empty())return {};
    const auto stored=QSettings().value(channelKey(id,channel)).toMap();
    bool ok=false;const auto hz=stored.value(QStringLiteral("receiveHz")).toDouble(&ok);
    return ok && std::isfinite(hz) && hz>=0?std::optional<double>(hz):std::nullopt;
}
void restoreDeviceProfile(Backend& backend, Snapshot& snapshot, const std::string& id) {
    if (id.empty()) return;
    QSettings settings;
    const auto stored = settings.value(channelKey(id, snapshot.channel)).toMap();
    if (stored.isEmpty()) return;
    const auto values = stored.value(QStringLiteral("settings")).toMap();
    auto apply = [&](const Setting& setting) {
        const auto key = QString::fromStdString(setting.id);
        if (!allowed(setting) || !setting.editable || !values.contains(key)) return;
        const auto saved=values.value(key).toString();
        if(!validValue(setting,saved)) {snapshot.warnings.push_back("Restore " + setting.label + ": saved value is not supported");return;}
        const auto value = saved.toStdString();
        if (value == setting.value) return;
        try { backend.write(setting.id, value); }
        catch (const std::exception& e) { snapshot.warnings.push_back("Restore " + setting.label + ": " + e.what()); }
        catch (...) { snapshot.warnings.push_back("Restore " + setting.label + ": failed"); }
    };
    auto refresh = [&] {
        auto warnings = std::move(snapshot.warnings);
        snapshot = backend.snapshot();
        snapshot.warnings.insert(snapshot.warnings.end(), warnings.begin(), warnings.end());
    };
    for (const auto& setting : snapshot.settings) if (setting.id == "app:allowHfTuning" || setting.id == "app:directSamplingThreshold" || setting.id == "app:directSamplingInput") apply(setting);
    for (const auto& setting : snapshot.settings) if (setting.id == "app:autoDirectSampling") apply(setting);
    refresh();
    for (auto presentation : {Presentation::SampleRate, Presentation::Bandwidth}) {
        for (const auto& setting : snapshot.settings) if (setting.presentation == presentation) apply(setting);
        refresh();
    }
    // Only settings currently exposed by the same receiver can be replayed.
    for(const auto& setting:snapshot.settings)
        if(setting.id.starts_with("device:") || setting.id.starts_with("channel:")) apply(setting);
    refresh();
    for (const auto& setting : snapshot.settings) if (setting.id == "antenna") apply(setting);
    refresh();
    bool ok = false;
    const auto center = stored.value(QStringLiteral("centerHz")).toDouble(&ok);
    if (ok && std::isfinite(center) && (!snapshot.tuning.centerHz || *snapshot.tuning.centerHz != center)) {
        // Consult the newly selected device's published range, not a stale request.
        const bool supported = std::any_of(snapshot.tuning.centerRanges.begin(), snapshot.tuning.centerRanges.end(),
            [center](const Range& r) { return center >= r.minimum && center <= r.maximum; });
        if (supported) {
            try { backend.setCenterFrequency(center); }
            catch (const std::exception& e) { snapshot.warnings.push_back(std::string("Restore IQ center: ") + e.what()); }
            catch (...) { snapshot.warnings.push_back("Restore IQ center: failed"); }
        } else snapshot.warnings.push_back("Saved IQ center is outside the available range");
    }
    refresh();
    const auto agc = std::find_if(snapshot.settings.begin(), snapshot.settings.end(), [](const Setting& s) { return s.id == "agc"; });
    const bool automatic = agc != snapshot.settings.end() &&
        values.value(QStringLiteral("agc"), QString::fromStdString(agc->value)).toString() == QStringLiteral("true");
    if (agc != snapshot.settings.end()) { apply(*agc); refresh(); }
    // Overall gain first, then individual stages. Do not fight enabled AGC.
    const bool actualAutomatic = std::any_of(snapshot.settings.begin(), snapshot.settings.end(),
        [](const Setting& s) { return s.id == "agc" && s.value == "true"; });
    if (!automatic && !actualAutomatic) {
        for (const auto& setting : snapshot.settings) if (setting.id == "gain") apply(setting);
        refresh();
        for (const auto& setting : snapshot.settings)
            if (setting.presentation == Presentation::Gain && setting.id != "gain") apply(setting);
    }
}
bool saveDeviceProfile(const Snapshot& snapshot, const std::string& id,std::optional<double> receiveHz) {
    if (id.empty()) return true;
    QSettings settings;
    const auto previous=settings.value(channelKey(id,snapshot.channel)).toMap().value(QStringLiteral("settings")).toMap();
    const bool automatic=std::any_of(snapshot.settings.begin(),snapshot.settings.end(),[](const Setting& s){return s.id=="agc" && (s.value=="true"||s.value=="1");});
    QVariantMap values;
    for (const auto& s : snapshot.settings)
        if (allowed(s)) {
            const auto key=QString::fromStdString(s.id);
            if(!s.editable || (automatic && s.presentation==Presentation::Gain)) {
                if(previous.contains(key)) values.insert(key,previous.value(key));
            } else values.insert(key, QString::fromStdString(s.value));
        }
    QVariantMap profile{{QStringLiteral("settings"), values}};
    if (snapshot.tuning.centerHz && std::isfinite(*snapshot.tuning.centerHz))
        profile.insert(QStringLiteral("centerHz"), *snapshot.tuning.centerHz);
    if(receiveHz && std::isfinite(*receiveHz) && *receiveHz>=0)profile.insert(QStringLiteral("receiveHz"),*receiveHz);
    settings.setValue(channelKey(id, snapshot.channel), profile);
    settings.setValue(root(id) + QStringLiteral("/selectedChannel"), static_cast<qulonglong>(snapshot.channel));
    settings.sync();
    return settings.status() == QSettings::NoError;
}
void restoreManualGain(Backend& backend,Snapshot& snapshot,const std::string& id) {
    if(id.empty())return;
    const auto values=QSettings().value(channelKey(id,snapshot.channel)).toMap().value(QStringLiteral("settings")).toMap();
    for(int pass=0;pass<2;++pass) {
        for(const auto& setting:snapshot.settings) {
            if(setting.presentation!=Presentation::Gain || (setting.id=="gain")!=(pass==0))continue;
            const auto key=QString::fromStdString(setting.id);
            if(!values.contains(key))continue;
            const auto saved=values.value(key).toString();
            if(!validValue(setting,saved)) {snapshot.warnings.push_back("Restore " + setting.label + ": saved value is not supported");continue;}
            try {backend.write(setting.id,saved.toStdString());}
            catch(const std::exception& e) {snapshot.warnings.push_back("Restore " + setting.label + ": " + e.what());}
            catch(...) {snapshot.warnings.push_back("Restore " + setting.label + ": failed");}
        }
        if(pass==0) backend.refreshLiveSettings(snapshot);
    }
}
}
