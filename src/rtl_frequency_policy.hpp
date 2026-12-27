// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "tuning_controller.hpp"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>

namespace qw {
inline bool isRtlSdrDriver(std::string_view driver) {
    return driver == "RTLSDR" || driver == "rtlsdr";
}
// Work around older SoapyRTLSDR releases that do not advertise V4 HF tuning.
inline void extendRtlHfRange(std::string_view driver, bool enabled, std::vector<Range>& ranges) {
    if (!isRtlSdrDriver(driver) || !enabled || ranges.empty()) return;
    auto lowest = std::min_element(ranges.begin(), ranges.end(),
        [](const Range& a, const Range& b) { return a.minimum < b.minimum; });
    if (std::isfinite(lowest->minimum) && std::isfinite(lowest->maximum) &&
        lowest->minimum > 0 && lowest->maximum > lowest->minimum)
        lowest->minimum = 0;
}
}
