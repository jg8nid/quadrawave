// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "iq_stream.hpp"
#include <span>
#include <vector>

namespace qw {
// Common AF level AGC (not RF/IF gain), operating on interleaved 48 kHz PCM.
class DspAgc {
public:
    void reset() noexcept;
    std::span<const float> process(std::span<const float> input,unsigned channels,DspAgcMode mode,bool signalPresent=true);
    double gainDb() const noexcept;
private:
    float power_=0, gain_=1;
    std::vector<float> output_;
};
}
