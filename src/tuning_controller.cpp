#include "tuning_controller.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace qw {
namespace {
bool validRange(const Range& r) {
    return std::isfinite(r.minimum) && std::isfinite(r.maximum) && r.minimum <= r.maximum;
}
bool positive(const std::optional<double>& n) { return n && std::isfinite(*n) && *n > 0; }
}
void TuningController::synchronize(TuningCapabilities capabilities, bool reset) {
    const auto oldCenter = state_.centerHz;
    capabilities_ = std::move(capabilities);
    state_.centerHz = capabilities_.centerHz;
    if (state_.centerHz && !std::isfinite(*state_.centerHz)) state_.centerHz.reset();
    state_.usableHalfWidthHz.reset();
    // Conservative planning for a complex IQ stream: reserve 10% of the
    // nominal bandwidth at the two edges. Actual filter response and channel
    // bandwidth will refine this when the DSP/streaming engine is added.
    if (positive(capabilities_.sampleRateHz)) {
        double width = *capabilities_.sampleRateHz;
        if (positive(capabilities_.bandwidthHz)) width = std::min(width, *capabilities_.bandwidthHz);
        state_.usableHalfWidthHz = 0.45 * width;
    }
    state_.centerTunable = false;
    std::optional<double> first;
    for (const auto& range : capabilities_.centerRanges) {
        if (!validRange(range)) continue;
        if (range.maximum > range.minimum || (first && *first != range.minimum)) state_.centerTunable = true;
        if (!first) first = range.minimum;
    }
    if (reset || !state_.receiveHz || !inBand(*state_.receiveHz)) {
        state_.receiveHz = state_.centerHz;
        state_.action = TuningAction::Synchronized;
    } else if (oldCenter != state_.centerHz) state_.action = TuningAction::Synchronized;
    state_.offsetHz = state_.receiveHz && state_.centerHz ? std::optional<double>{*state_.receiveHz - *state_.centerHz} : std::nullopt;
}
bool TuningController::inBand(double hz) const {
    if (!state_.centerHz || !std::isfinite(hz)) return false;
    const double offset = std::abs(hz - *state_.centerHz);
    return offset == 0 || (state_.usableHalfWidthHz && offset <= *state_.usableHalfWidthHz);
}
bool TuningController::canSetCenter(double hz) const {
    return state_.centerTunable && std::any_of(capabilities_.centerRanges.begin(), capabilities_.centerRanges.end(), [hz](const Range& r) {
        return validRange(r) && hz >= r.minimum && hz <= r.maximum;
    });
}
TuningPlan TuningController::plan(double receiveHz, bool forceCenter) const {
    if (!std::isfinite(receiveHz) || receiveHz < 0) throw std::invalid_argument("Enter a finite, non-negative receive frequency");
    if (forceCenter && state_.centerHz && receiveHz == *state_.centerHz) return {receiveHz, std::nullopt};
    if (!forceCenter && inBand(receiveHz)) return {receiveHz, std::nullopt};
    if (!canSetCenter(receiveHz)) throw std::out_of_range(forceCenter ? "The receiver cannot center its IQ band on this frequency" : "Receive frequency is outside the usable IQ band and supported tuning ranges");
    return {receiveHz, receiveHz};
}
void TuningController::commit(const TuningPlan& plan) {
    // Only commit after reading back the real center, not the requested LO.
    if (!inBand(plan.receiveHz)) throw std::runtime_error("Requested receive frequency is outside the read-back IQ band");
    state_.receiveHz = plan.receiveHz;
    state_.offsetHz = plan.receiveHz - *state_.centerHz;
    state_.action = plan.newCenterHz ? TuningAction::Retuned : TuningAction::InBand;
}
}
