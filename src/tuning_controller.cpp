// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tuning_controller.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <tuple>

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
TuningPlan TuningController::plan(double receiveHz, bool forceCenter,OffsetPolicy policy) const {
    if (!std::isfinite(receiveHz) || receiveHz < 0) throw std::invalid_argument("Enter a finite, non-negative receive frequency");
    if(policy.mode==OffsetMode::Off) {
        if (forceCenter && state_.centerHz && receiveHz == *state_.centerHz) return {receiveHz, std::nullopt};
        if (!forceCenter && inBand(receiveHz)) return {receiveHz, std::nullopt};
        if (!canSetCenter(receiveHz)) throw std::out_of_range(forceCenter ? "The receiver cannot center its IQ band on this frequency" : "Receive frequency is outside the usable IQ band and supported tuning ranges");
        return {receiveHz, receiveHz};
    }
    if((policy.mode!=OffsetMode::Auto && policy.mode!=OffsetMode::Fixed) || !std::isfinite(policy.fixedHz) ||
       !std::isfinite(policy.passbandLowHz) || !std::isfinite(policy.passbandHighHz) || policy.passbandLowHz>policy.passbandHighHz ||
       !std::isfinite(policy.dcGuardHz) || policy.dcGuardHz<0 || !state_.usableHalfWidthHz)
        throw std::invalid_argument("Invalid offset or unavailable IQ bandwidth");
    const double half=*state_.usableHalfWidthHz;
    const auto valid=[&](double offset) {
        const double lo=offset+policy.passbandLowHz,hi=offset+policy.passbandHighHz;
        return std::isfinite(offset) && lo>=-half && hi<=half &&
            (policy.mode==OffsetMode::Fixed || lo>=policy.dcGuardHz || hi<=-policy.dcGuardHz);
    };
    if(!forceCenter && state_.centerHz && valid(receiveHz-*state_.centerHz))return {receiveHz,std::nullopt};
    if(policy.mode==OffsetMode::Fixed) {
        if(!valid(policy.fixedHz))throw std::out_of_range("Fixed offset does not keep the passband inside the IQ band");
        const double center=receiveHz-policy.fixedHz;
        if(state_.centerHz && center==*state_.centerHz)return {receiveHz,std::nullopt};
        if(!canSetCenter(center))throw std::out_of_range("Offset IQ center is outside the receiver tuning range");
        return {receiveHz,center};
    }
    // Prefer +100 kHz, reduce it when needed, and try the opposite side at
    // receiver limits. Keep the complete passband away from DC and edges.
    const double positiveMin=std::max(0.,policy.dcGuardHz-policy.passbandLowHz),positiveMax=half-policy.passbandHighHz;
    const double negativeMin=std::max(0.,policy.dcGuardHz+policy.passbandHighHz),negativeMax=half+policy.passbandLowHz;
    for(const auto& [min,max,sign]:{std::tuple{positiveMin,positiveMax,1.},std::tuple{negativeMin,negativeMax,-1.}}) {
        if(max<min)continue;
        for(const auto& range:capabilities_.centerRanges) {
            if(!validRange(range))continue;
            const double lo=std::max(min,sign>0?receiveHz-range.maximum:range.minimum-receiveHz);
            const double hi=std::min(max,sign>0?receiveHz-range.minimum:range.maximum-receiveHz);
            if(hi<lo)continue;
            const double offset=sign*std::clamp(100000.,lo,hi),center=receiveHz-offset;
            if(!valid(offset))continue;
            if(state_.centerHz && center==*state_.centerHz)return {receiveHz,std::nullopt};
            if(canSetCenter(center))return {receiveHz,center};
        }
    }
    throw std::out_of_range("No DC-free offset fits the IQ band and receiver tuning range");
}
void TuningController::commit(const TuningPlan& plan,OffsetPolicy policy) {
    // Only commit after reading back the real center, not the requested LO.
    if (!inBand(plan.receiveHz)) throw std::runtime_error("Requested receive frequency is outside the read-back IQ band");
    if(policy.mode!=OffsetMode::Off) {
        if(!state_.centerHz || !state_.usableHalfWidthHz)throw std::runtime_error("Cannot validate read-back IQ offset");
        const double offset=plan.receiveHz-*state_.centerHz;
        const double lo=offset+policy.passbandLowHz,hi=offset+policy.passbandHighHz;
        if(lo< -*state_.usableHalfWidthHz || hi>*state_.usableHalfWidthHz ||
           (policy.mode==OffsetMode::Auto && lo<policy.dcGuardHz && hi> -policy.dcGuardHz))
            throw std::runtime_error("Read-back IQ center does not satisfy the IQ bandwidth or automatic DC guard");
    }
    state_.receiveHz = plan.receiveHz;
    state_.offsetHz = plan.receiveHz - *state_.centerHz;
    state_.action = plan.newCenterHz ? TuningAction::Retuned : TuningAction::InBand;
}
}
