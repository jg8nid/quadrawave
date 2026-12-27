// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <vector>

namespace qw {
struct Range { double minimum; double maximum; double step; };
// All frequencies and bandwidths use Hz. A missing value is not a zero.
struct TuningCapabilities {
    std::optional<double> centerHz, sampleRateHz, bandwidthHz;
    std::vector<Range> centerRanges;
};
enum class TuningAction { Synchronized, InBand, Retuned };
struct TuningState {
    std::optional<double> receiveHz, centerHz, offsetHz, usableHalfWidthHz;
    bool centerTunable = false;
    TuningAction action = TuningAction::Synchronized;
};
struct TuningPlan {
    double receiveHz;
    std::optional<double> newCenterHz; // Absent means no hardware operation.
};
enum class OffsetMode { Off, Auto, Fixed };
struct OffsetPolicy {
    OffsetMode mode=OffsetMode::Off;
    double fixedHz=100000; // receive frequency minus IQ center
    double passbandLowHz=-3000,passbandHighHz=3000;
    double dcGuardHz=5000;
};
// Device-independent frequency policy. It has no Qt or SoapySDR dependency.
// The device worker owns this object and serializes access to it.
class TuningController {
public:
    void synchronize(TuningCapabilities capabilities, bool reset = false);
    [[nodiscard]] TuningPlan plan(double receiveHz, bool forceCenter = false,OffsetPolicy policy={}) const;
    void commit(const TuningPlan& plan,OffsetPolicy policy={});
    [[nodiscard]] const TuningState& state() const noexcept { return state_; }
private:
    [[nodiscard]] bool inBand(double hz) const;
    [[nodiscard]] bool canSetCenter(double hz) const;
    TuningCapabilities capabilities_;
    TuningState state_;
};
}
