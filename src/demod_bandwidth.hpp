#pragma once
#include "iq_stream.hpp"
#include <utility>

namespace qw {
// Supported receive bandwidth in Hz, shared by DSP, UI, bookmarks and rig control.
// AM is the fallback for an unrecognized mode, matching the existing UI behavior;
// callers accepting external mode values must validate the mode separately.
constexpr std::pair<int,int> demodBandwidthRange(DemodMode mode) noexcept {
    switch(mode) {
    case DemodMode::CW: return {100,1000};
    case DemodMode::BroadcastFmMono:
    case DemodMode::BroadcastFmStereo: return {150000,250000};
    case DemodMode::USB:
    case DemodMode::LSB: return {1500,4000};
    case DemodMode::NBFM: return {8000,25000};
    case DemodMode::AM:
    case DemodMode::ECSS: return {2000,12000};
    }
    return {2000,12000};
}
constexpr bool validDemodBandwidth(DemodMode mode,double bandwidth) noexcept {
    const auto [low,high]=demodBandwidthRange(mode);
    return bandwidth>=low && bandwidth<=high;
}
}
