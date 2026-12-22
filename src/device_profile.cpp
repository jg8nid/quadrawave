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
    // Explicit allowlist: don't replay device-specific switches such as bias tee.
    return setting.presentation == Presentation::SampleRate || setting.presentation == Presentation::Bandwidth ||
        setting.presentation == Presentation::Gain || setting.id == "antenna" || setting.id == "agc";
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
void restoreDeviceProfile(Backend& backend, Snapshot& snapshot, const std::string& id) {
    if (id.empty()) return;
    QSettings settings;
    const auto stored = settings.value(channelKey(id, snapshot.channel)).toMap();
    if (stored.isEmpty()) return;
    const auto values = stored.value(QStringLiteral("settings")).toMap();
    auto apply = [&](const Setting& setting) {
        const auto key = QString::fromStdString(setting.id);
        if (!allowed(setting) || !values.contains(key)) return;
        const auto value = values.value(key).toString().toStdString();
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
    for (auto presentation : {Presentation::SampleRate, Presentation::Bandwidth}) {
        for (const auto& setting : snapshot.settings) if (setting.presentation == presentation) apply(setting);
        refresh();
    }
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
bool saveDeviceProfile(const Snapshot& snapshot, const std::string& id) {
    if (id.empty()) return true;
    QSettings settings;
    QVariantMap values;
    for (const auto& s : snapshot.settings)
        if (allowed(s)) values.insert(QString::fromStdString(s.id), QString::fromStdString(s.value));
    QVariantMap profile{{QStringLiteral("settings"), values}};
    if (snapshot.tuning.centerHz && std::isfinite(*snapshot.tuning.centerHz))
        profile.insert(QStringLiteral("centerHz"), *snapshot.tuning.centerHz);
    settings.setValue(channelKey(id, snapshot.channel), profile);
    settings.setValue(root(id) + QStringLiteral("/selectedChannel"), static_cast<qulonglong>(snapshot.channel));
    settings.sync();
    return settings.status() == QSettings::NoError;
}
}
