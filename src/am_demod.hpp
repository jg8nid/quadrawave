// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "demodulator.hpp"
#include <memory>
#include <span>
#include <vector>

namespace qw {
// Stateful complex downconversion, anti-alias decimation, channel filtering,
// AM envelope/DC rejection, carrier normalization and streaming audio SRC.
class AmDemod final : public Demodulator {
public:
    AmDemod();
    ~AmDemod() override;
    AmDemod(const AmDemod&) = delete;
    AmDemod& operator=(const AmDemod&) = delete;
    void configure(double sampleRate, double offset, double bandwidth) override;
    void setBandwidth(double bandwidth) override;
    void setAudioCorrectionPpm(double ppm) override;
    void setDspAgcMode(DspAgcMode mode) override;
    double carrierAgcGainDb() const noexcept override;
    std::span<const float> process(std::span<const IqSample> input) override;
    std::optional<double> signalPowerDbfs() const noexcept override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
