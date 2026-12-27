// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "demodulator.hpp"
#include <memory>
#include <span>
#include <vector>

namespace qw {
// Coherent USB/LSB product detector with asymmetric channel selection.
class SsbDemod final : public Demodulator {
public:
    explicit SsbDemod(bool upper);
    ~SsbDemod() override;
    SsbDemod(const SsbDemod&) = delete;
    SsbDemod& operator=(const SsbDemod&) = delete;
    void configure(double sampleRate, double offset, double bandwidth) override;
    void configureWithSsbLowCut(double sampleRate,double offset,double bandwidth,double lowCut) override;
    void setBandwidth(double bandwidth) override;
    void setSsbLowCut(double hz) override;
    void setSsbPassband(double bandwidth,double lowCut) override;
    void setAudioCorrectionPpm(double ppm) override;
    std::span<const float> process(std::span<const IqSample> input) override;
    std::optional<double> signalPowerDbfs() const noexcept override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
