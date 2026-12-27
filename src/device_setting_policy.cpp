// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "device_setting_policy.hpp"
#include <algorithm>
#include <cctype>
#include <string>

namespace qw {
ChangePolicy DeviceSettingPolicy::changePolicy(std::string_view driver,std::string_view key,
                                               bool channelScoped,SettingType type) {
    std::string normalized(driver);
    std::transform(normalized.begin(),normalized.end(),normalized.begin(),
                   [](unsigned char c){return static_cast<char>(std::tolower(c));});
    if(normalized=="rtlsdr" && key=="digital_agc" && !channelScoped && type==SettingType::Boolean)
        return ChangePolicy::Live;
    return ChangePolicy::StoppedOnly;
}
}
