// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "iq_stream.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>

namespace qw {
// RMS is complex magnitude; peak is the largest absolute I or Q component.
// Both use 1.0 as full scale. The peak is held for one second.
class IqLevelMeter {
public:
    using Clock = std::chrono::steady_clock;
    struct Reading { double rms, peak; };
    void add(std::span<const IqSample> samples) noexcept {
        for(const auto& sample:samples) {
            const double i=sample.real(),q=sample.imag();
            if(!std::isfinite(i) || !std::isfinite(q)) continue;
            power_+=i*i+q*q;
            peak_=std::max({peak_,std::abs(i),std::abs(q)});
            ++count_;
        }
    }
    std::optional<Reading> take(Clock::time_point now) noexcept {
        if(!count_) return {};
        if(!heldUntil_ || now>=*heldUntil_ || peak_>=heldPeak_) {
            heldPeak_=peak_;
            heldUntil_=now+std::chrono::seconds(1);
        }
        const Reading result{std::sqrt(power_/static_cast<double>(count_)),heldPeak_};
        power_=peak_=0;count_=0;
        return result;
    }
private:
    double power_=0,peak_=0,heldPeak_=0;
    std::size_t count_=0;
    std::optional<Clock::time_point> heldUntil_;
};
}
