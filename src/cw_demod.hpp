// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "demodulator.hpp"
#include <memory>
namespace qw {
// The tuned frequency is the carrier; pitch is applied only after filtering.
class CwDemod final : public Demodulator {
public:
    CwDemod();
    ~CwDemod() override;
    void configure(double sampleRate,double offset,double bandwidth) override;
    void setBandwidth(double bandwidth) override;
    void setCwPitch(double pitch) override;
    void setAudioCorrectionPpm(double ppm) override;
    std::span<const float> process(std::span<const IqSample> input) override;
    std::optional<double> signalPowerDbfs() const noexcept override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
