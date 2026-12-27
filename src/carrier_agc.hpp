// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "iq_stream.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace qw {
// Audio gain driven only by a slowly estimated carrier, never audio power.
class CarrierAgc {
public:
    void configure(double rate) noexcept {
        const auto alpha=[rate](double seconds) {return static_cast<float>(-std::expm1(-1.0/(rate*seconds)));};
        detector_=alpha(0.10f);bypass_=alpha(0.01f);
        attack_={bypass_,alpha(0.005),alpha(0.010),alpha(0.015)};
        release_={bypass_,alpha(0.15),alpha(0.35),alpha(0.80)};
        carrier_=0;gain_=1;haveCarrier_=false;initialized_=false;
    }
    // fallbackGain preserves the demodulator's pre-existing AGC-off behavior.
    float gain(float carrier,bool reliable,DspAgcMode mode,float fallbackGain=1) noexcept {
        const bool usable=reliable && std::isfinite(carrier) && carrier>=0.001f;
        if(usable) {
            if(!haveCarrier_) {carrier_=carrier;haveCarrier_=true;}
            else carrier_+=detector_*(carrier-carrier_);
        }
        if(!initialized_) {gain_=fallbackGain;initialized_=true;}
        float desired=gain_;
        if(mode==DspAgcMode::Off) desired=fallbackGain;
        else if(usable && haveCarrier_) {
            constexpr float targetCarrier=0.5f;
            constexpr float maxGain=25.0f*3.9810717f; // 12 dB above the previous limit
            desired=std::clamp(targetCarrier/std::max(carrier_,targetCarrier/maxGain),0.0630957f,maxGain);
        }
        const auto index=static_cast<std::size_t>(mode);
        const float coefficient=mode==DspAgcMode::Off?bypass_:(desired<gain_?attack_[index]:release_[index]);
        gain_+=coefficient*(desired-gain_);
        return gain_;
    }
    double gainDb() const noexcept {return 20*std::log10(static_cast<double>(gain_));}
private:
    std::array<float,4> attack_{},release_{};
    float detector_=0,bypass_=0,carrier_=0,gain_=1;
    bool haveCarrier_=false,initialized_=false;
};
}
