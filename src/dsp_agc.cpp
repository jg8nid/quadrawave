// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp_agc.hpp"
#include "demodulator.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace qw {
namespace {
float smoothing(double seconds) {
    return static_cast<float>(-std::expm1(-1.0/(seconds*afRate)));
}
constexpr float target=0.17782794f; // -15 dBFS RMS
constexpr float maxGain=63.095734f; // +36 dB
constexpr float minGain=0.063095734f; // -24 dB
constexpr float gatePower=1e-6f; // -60 dBFS RMS
constexpr float peakCeiling=.89125094f; // -1 dBFS
}
void DspAgc::reset() noexcept { power_=0; gain_=1; }
double DspAgc::gainDb() const noexcept { return 20*std::log10(static_cast<double>(gain_)); }
std::span<const float> DspAgc::process(std::span<const float> input,unsigned channels,DspAgcMode mode,bool signalPresent) {
    if(channels==0 || channels>2 || input.size()%channels)
        throw std::invalid_argument("Invalid DSP AGC audio frame");
    if(mode==DspAgcMode::Off && gain_==1) { power_=0; return input; }
    const bool enabled=mode!=DspAgcMode::Off;
    const float detect=smoothing(.03);
    const float attack=smoothing(mode==DspAgcMode::Fast?.005:mode==DspAgcMode::Middle?.010:.015);
    const float release=smoothing(mode==DspAgcMode::Fast?.15:mode==DspAgcMode::Middle?.35:.80);
    const float bypass=smoothing(.01);
    output_.resize(input.size());
    for(std::size_t i=0;i<input.size();i+=channels) {
        float power=0,peak=0;
        for(unsigned c=0;c<channels;++c) {
            const float sample=input[i+c];
            if(!std::isfinite(sample)) throw std::runtime_error("Non-finite DSP AGC input");
            power+=sample*sample;
            peak=std::max(peak,std::abs(sample));
        }
        power/=static_cast<float>(channels);
        // Squelch-closed audio must never drive the detector to high gain.
        if(!enabled || !signalPresent) power_=0;
        else power_+=detect*(power-power_);
        float desired=1;
        if(enabled && signalPresent && power_>=gatePower)
            desired=std::clamp(target/std::sqrt(power_),minGain,maxGain);
        const float coefficient=!enabled?bypass:desired<gain_?attack:release;
        gain_+=coefficient*(desired-gain_);
        if(!enabled && std::abs(gain_-1)<.0001f) gain_=1;
        // One gain for both stereo channels, preserving the stereo image.
        // Instantaneous peak protection avoids clipping before manual AF gain.
        const float applied=(enabled || gain_!=1) && peak>0?std::min(gain_,peakCeiling/peak):gain_;
        for(unsigned c=0;c<channels;++c) output_[i+c]=input[i+c]*applied;
    }
    return output_;
}
}
