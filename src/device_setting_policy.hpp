#pragma once
#include "device_backend.hpp"
#include <QJsonObject>
#include <QString>
#include <string_view>

namespace qw {
// Only explicitly documented device-specific live controls are admitted.
// Standard receiver controls are classified independently by the backend.
class DeviceSettingPolicy {
public:
    static QString defaultPath();
    static QString resolvePath(const QString& userPath, const QString& installedPath, const QString& developmentPath);
    static DeviceSettingPolicy load(const QString& path);
    [[nodiscard]] ChangePolicy changePolicy(std::string_view driver, std::string_view key,
                                            bool channelScoped, SettingType type) const;
    [[nodiscard]] const std::string& warning() const noexcept { return warning_; }
private:
    QJsonObject drivers_;
    std::string warning_;
};
}
