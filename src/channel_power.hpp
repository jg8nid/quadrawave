// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <algorithm>
#include <cmath>
#include <optional>

namespace qw {
// Linear power detector, referenced to complex IQ amplitude 1. The time
// constants are independent of the channel sample rate and AF processing.
class ChannelPower {
public:
    void configure(double rate) noexcept {
        attack_=-std::expm1(-1/(0.05*rate));
        release_=-std::expm1(-1/(0.30*rate));
        power_=0; valid_=false;
    }
    void observe(double power) noexcept {
        if(!std::isfinite(power) || power<0) return;
        power_+=(power>power_?attack_:release_)*(power-power_);
        valid_=true;
    }
    std::optional<double> dbfs() const noexcept {
        if(!valid_) return {};
        return 10*std::log10(std::max(1e-15,power_));
    }
private:
    double power_=0,attack_=0,release_=0;
    bool valid_=false;
};
}
