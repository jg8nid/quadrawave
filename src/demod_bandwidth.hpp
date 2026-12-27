// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "iq_stream.hpp"
#include <utility>
#include <array>
#include <span>

namespace qw {
// Presets used by receiver controls and bookmark editing. Supported values are
// continuous within demodBandwidthRange; presets are not a validation whitelist.
inline constexpr std::array amBandwidthPresets{2000,3000,4000,5000,6000,8000,9000,10000,12000};
inline constexpr std::array nbfmBandwidthPresets{8000,10000,12000,12500,15000,20000,25000};
inline constexpr std::array wfmBandwidthPresets{150000,180000,200000,220000,250000};
inline constexpr std::array ssbBandwidthPresets{1500,1800,2100,2400,2700,3000,3300,4000};
inline constexpr std::array cwBandwidthPresets{100,200,300,400,500,600,700,800,900,1000};
inline constexpr std::array cwPitchPresets{500,600,700,800,900,1000};
inline constexpr int cwPitchMinimum=500, cwPitchMaximum=1000;
constexpr std::span<const int> demodBandwidthPresets(DemodMode mode) noexcept {
    switch(mode) {
    case DemodMode::CW:return cwBandwidthPresets;
    case DemodMode::USB:case DemodMode::LSB:return ssbBandwidthPresets;
    case DemodMode::NBFM:return nbfmBandwidthPresets;
    case DemodMode::BroadcastFmMono:case DemodMode::BroadcastFmStereo:return wfmBandwidthPresets;
    case DemodMode::AM:case DemodMode::ECSS:return amBandwidthPresets;
    }
    return amBandwidthPresets;
}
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
