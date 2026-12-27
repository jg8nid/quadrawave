// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "demodulator.hpp"
#include <memory>

namespace qw {
// AM carrier recovery followed by coherent DSB/SSB product detection.
class EcssDemod final : public Demodulator {
public:
    explicit EcssDemod(EcssSideband sideband);
    ~EcssDemod() override;
    void configure(double rate,double offset,double bandwidth) override;
    void setBandwidth(double bandwidth) override;
    void setAudioCorrectionPpm(double ppm) override;
    void setDspAgcMode(DspAgcMode mode) override;
    double carrierAgcGainDb() const noexcept override;
    void setEcssSideband(EcssSideband sideband) override;
    std::span<const float> process(std::span<const IqSample> input) override;
    std::optional<double> signalPowerDbfs() const noexcept override;
    bool carrierLocked() const noexcept override;
    bool carrierHoldover() const noexcept override;
    double carrierOffsetHz() const noexcept override;
    bool squelchOpen() const noexcept override { return carrierLocked() || carrierHoldover(); }
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
