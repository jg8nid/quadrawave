// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace qw {
// SoapyRTLSDR before its tick-count fix advances buffer timestamps in bytes
// while its fragment timestamps advance in IQ samples. Track full buffers
// from stream start; never infer the workaround at an unknown boundary.
class RtlTimestampCompat {
public:
    void reset(double rate, bool enabled) { *this = {}; rate_=rate; enabled_=enabled && std::isfinite(rate) && rate>0; }
    // The recorder stops on an overflow/corruption. Start a fresh relative
    // time base for later recordings while retaining the detected workaround.
    void discontinuity() { previousTime_.reset(); havePrevious_=false; bufferSamples_=0; correctionSamples_=0; bufferKnown_=true; }
    bool active() const noexcept { return active_; }
    std::optional<long long> process(std::optional<long long> time, std::size_t count, bool more) {
        if (!enabled_) return time;
        const bool boundary = havePrevious_ && !previousMore_;
        if (boundary) {
            if (active_ && bufferKnown_) correctionSamples_ += bufferSamples_;
            else if (!active_ && bufferKnown_ && previousTime_ && time) {
                const long double delta = static_cast<long double>(*time) - *previousTime_;
                const long double expected = static_cast<long double>(previousCount_) * 1e9L / rate_;
                const long double bugOffset = static_cast<long double>(bufferSamples_) * 1e9L / rate_;
                const long double tolerance = 2e9L / rate_;
                if (std::abs(delta-expected)>tolerance && std::abs(delta-expected-bugOffset)<=tolerance) {
                    active_=true;
                    correctionSamples_ += bufferSamples_;
                }
            }
            bufferSamples_=0;
            bufferKnown_=true;
        }
        bufferSamples_ += count;
        previousTime_=time;
        previousCount_=count;
        previousMore_=more;
        havePrevious_=true;
        if (!time || !active_) return time;
        const long double correction = static_cast<long double>(correctionSamples_) * 1e9L / rate_;
        return static_cast<long long>(std::llround(static_cast<long double>(*time)-correction));
    }
private:
    double rate_=0;
    bool enabled_=false, active_=false, havePrevious_=false, previousMore_=false, bufferKnown_=true;
    std::size_t previousCount_=0;
    std::uint64_t bufferSamples_=0, correctionSamples_=0;
    std::optional<long long> previousTime_;
};
}
