// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "device_setting_policy.hpp"
#include "test_support.hpp"
int main() {
    using qw::ChangePolicy;
    using qw::DeviceSettingPolicy;
    using qw::SettingType;
    check(DeviceSettingPolicy::changePolicy("RTLSDR","digital_agc",false,SettingType::Boolean)==ChangePolicy::Live,"RTL digital AGC should be live");
    check(DeviceSettingPolicy::changePolicy("rtlsdr","digital_agc",false,SettingType::Boolean)==ChangePolicy::Live,"Driver matching should ignore case");
    check(DeviceSettingPolicy::changePolicy("other","digital_agc",false,SettingType::Boolean)==ChangePolicy::StoppedOnly,"Unknown driver should require stopped recording");
    check(DeviceSettingPolicy::changePolicy("rtlsdr","direct_samp",false,SettingType::Boolean)==ChangePolicy::StoppedOnly,"Unknown setting should require stopped recording");
    check(DeviceSettingPolicy::changePolicy("rtlsdr","digital_agc",true,SettingType::Boolean)==ChangePolicy::StoppedOnly,"Wrong scope should require stopped recording");
    check(DeviceSettingPolicy::changePolicy("rtlsdr","digital_agc",false,SettingType::Integer)==ChangePolicy::StoppedOnly,"Wrong type should require stopped recording");
}
