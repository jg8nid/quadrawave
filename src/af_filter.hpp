// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "demodulator.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

namespace qw {
inline void applyAfVolume(std::span<const float> input,float gain,std::vector<float>& output) {
    output.resize(input.size());
    for(std::size_t i=0;i<input.size();++i)output[i]=std::clamp(input[i]*gain,-1.0f,1.0f);
}
struct AfFilterConfig {
    bool enabled=false;
    int lowHz=50, highHz=4500;
    bool operator==(const AfFilterConfig&) const = default;
};
struct AfFilterCoefficients {
    double b0=1,b1=0,b2=0,a1=0,a2=0;
};
inline AfFilterCoefficients afFilterCoefficients(double hz,bool highpass) noexcept {
    const double w=2*std::numbers::pi*hz/afRate,c=std::cos(w),alpha=std::sin(w)/std::sqrt(2.0),a0=1+alpha;
    const double b0=(highpass?(1+c):(1-c))/(2*a0);
    return {b0,(highpass?-2:2)*b0,b0,-2*c/a0,(1-alpha)/a0};
}
inline double afFilterGainDb(const AfFilterCoefficients& highpass,const AfFilterCoefficients& lowpass,double hz) noexcept {
    if(hz<=0 || hz>=afRate/2.0)return -std::numeric_limits<double>::infinity();
    const auto z=std::polar(1.0,-2*std::numbers::pi*hz/afRate),z2=z*z;
    const auto response=[&](const AfFilterCoefficients& c) {
        return (c.b0+c.b1*z+c.b2*z2)/(1.0+c.a1*z+c.a2*z2);
    };
    return 20*std::log10(std::abs(response(highpass)*response(lowpass)));
}
inline double afFilterGainDb(AfFilterConfig config,double hz) noexcept {
    if(!config.enabled)return 0;
    config.lowHz=std::clamp(config.lowHz,20,19000);config.highHz=std::clamp(config.highHz,config.lowHz+1,20000);
    return afFilterGainDb(afFilterCoefficients(config.lowHz,true),afFilterCoefficients(config.highHz,false),hz);
}
// Stereo channels share coefficients, but have independent histories. A short
// crossfade prevents a discontinuity when bypass or cutoff settings change.
class AfFilter {
    struct Section {
        AfFilterCoefficients coefficients;
        std::array<double,2> z1{},z2{};
        double run(double x,unsigned ch) noexcept {
            const auto& c=coefficients;
            const double y=c.b0*x+z1[ch];z1[ch]=c.b1*x-c.a1*y+z2[ch];z2[ch]=c.b2*x-c.a2*y;return y;
        }
        void configure(double hz,bool highpass) noexcept {
            coefficients=afFilterCoefficients(hz,highpass);
        }
    };
    struct Path {
        bool enabled=false;Section high,low;
        explicit Path(AfFilterConfig config={}) : enabled(config.enabled) {
            high.configure(config.lowHz,true);low.configure(config.highHz,false);
        }
        float run(float value,unsigned ch) noexcept {return enabled?static_cast<float>(low.run(high.run(value,ch),ch)):value;}
    };
    AfFilterConfig config_{};Path current_{},previous_{};
    unsigned fade_=0;std::vector<float> output_;
public:
    void reset() noexcept {config_={};current_=Path{};previous_=Path{};fade_=0;}
    std::span<const float> process(std::span<const float> input,unsigned channels,AfFilterConfig config) {
        if(channels<1 || channels>2 || input.size()%channels) return {};
        config.lowHz=std::clamp(config.lowHz,20,19000);config.highHz=std::clamp(config.highHz,config.lowHz+1,20000);
        if(config!=config_) {previous_=current_;current_=Path(config);config_=config;fade_=960;}
        output_.resize(input.size());
        for(std::size_t i=0;i<input.size();i+=channels) {
            const double mix=fade_?1.0-static_cast<double>(fade_)/960.0:1.0;
            for(unsigned ch=0;ch<channels;++ch) {
                const float sample=input[i+ch],value=current_.run(sample,ch);
                output_[i+ch]=fade_?static_cast<float>(static_cast<double>(previous_.run(sample,ch))*(1.0-mix)+static_cast<double>(value)*mix):value;
            }
            if(fade_)--fade_;
        }
        return output_;
    }
};
}
