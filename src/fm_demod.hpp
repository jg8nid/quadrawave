// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "demodulator.hpp"
#include <memory>
namespace qw {
// Broadcast FM, ±75 kHz nominal deviation. Stereo uses a coherent 19 kHz
// pilot estimate; the fallback retains two equal channels to avoid AF reopening.
class FmDemod final : public Demodulator {
public:
    explicit FmDemod(bool stereo, double deemphasisUs=50);
    ~FmDemod() override;
    void configure(double sampleRate,double offset,double bandwidth) override;
    void setBandwidth(double bandwidth) override;
    void setFmDeemphasis(double us) override;
    void setAudioCorrectionPpm(double ppm) override;
    std::span<const float> process(std::span<const IqSample> input) override;
    std::optional<double> signalPowerDbfs() const noexcept override;
    unsigned channels() const noexcept override;
    bool pilotLocked() const noexcept override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
// Narrowband FM, carrier-power squelch in uncalibrated channel dBFS.
class NbfmDemod final : public Demodulator {
public:
    NbfmDemod();
    ~NbfmDemod() override;
    void configure(double sampleRate,double offset,double bandwidth) override;
    void setBandwidth(double bandwidth) override;
    void setAudioCorrectionPpm(double ppm) override;
    void setSquelch(double level) override;
    std::span<const float> process(std::span<const IqSample> input) override;
    std::optional<double> signalPowerDbfs() const noexcept override;
    bool squelchOpen() const noexcept override;
    double channelPowerDbfs() const noexcept override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
