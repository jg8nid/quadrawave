// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "device_backend.hpp"
#include <string_view>

namespace qw {
// Unverified device-specific settings require a stopped IQ recording.
class DeviceSettingPolicy {
public:
    [[nodiscard]] static ChangePolicy changePolicy(std::string_view driver, std::string_view key,
                                                   bool channelScoped, SettingType type);
};
}
