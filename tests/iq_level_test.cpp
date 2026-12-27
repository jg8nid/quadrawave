// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "iq_level.hpp"
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
void check(bool ok) { if(!ok) throw std::runtime_error("IQ level test failed"); }
}
int main() {
    qw::IqLevelMeter meter;
    const auto start=qw::IqLevelMeter::Clock::time_point{};
    check(!meter.take(start));
    const std::array<qw::IqSample,2> samples{{{0.6f,0.8f},{0,0}}};
    meter.add(samples);
    const auto first=meter.take(start);check(first.has_value());
    check(std::abs(first->rms-std::sqrt(0.5))<1e-6);
    check(std::abs(first->peak-0.8)<1e-6);
    const std::array<qw::IqSample,2> quiet{{{0.1f,0},{std::numeric_limits<float>::quiet_NaN(),0}}};
    meter.add(quiet);
    const auto held=meter.take(start+std::chrono::milliseconds(500));check(held.has_value());
    check(std::abs(held->rms-0.1)<1e-6 && std::abs(held->peak-0.8)<1e-6);
    meter.add(quiet);
    const auto expired=meter.take(start+std::chrono::milliseconds(1100));check(expired.has_value());
    check(std::abs(expired->peak-0.1)<1e-6);
    const std::array<qw::IqSample,1> zero{{{0,0}}};meter.add(zero);
    const auto silent=meter.take(start+std::chrono::seconds(3));check(silent.has_value());
    check(silent->rms==0 && silent->peak==0);
}
