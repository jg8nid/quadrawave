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
enum class AfFilterType { Butterworth2=0, InverseChebyshev8=1 };
struct AfFilterConfig {
    bool enabled=false;
    int lowHz=50, highHz=4500;
    AfFilterType type=AfFilterType::Butterworth2;
    bool operator==(const AfFilterConfig&) const = default;
};
inline AfFilterConfig normalizedAfFilterConfig(AfFilterConfig config) noexcept {
    config.lowHz=std::clamp(config.lowHz,20,19000);
    config.highHz=std::clamp(config.highHz,config.lowHz+1,20000);
    if(config.type!=AfFilterType::Butterworth2 && config.type!=AfFilterType::InverseChebyshev8)
        config.type=AfFilterType::Butterworth2;
    return config;
}
struct AfFilterCoefficients { double b0=1,b1=0,b2=0,a1=0,a2=0; };
inline AfFilterCoefficients afFilterCoefficients(double hz,bool highpass) noexcept {
    const double w=2*std::numbers::pi*hz/afRate,c=std::cos(w),alpha=std::sin(w)/std::sqrt(2.0),a0=1+alpha;
    const double b0=(highpass?(1+c):(1-c))/(2*a0);
    return {b0,(highpass?-2:2)*b0,b0,-2*c/a0,(1-alpha)/a0};
}
struct AfFilterDesign {
    bool enabled=false;
    unsigned sectionsPerEdge=1;
    std::array<AfFilterCoefficients,4> highpass{},lowpass{};
};
// Design an eighth-order type-II Chebyshev filter as four stable biquads.
// The analog prototype has 60 dB stopband rejection. Pre-warp the requested
// digital frequency so the isolated high- or low-pass edge is exactly -3 dB.
inline std::array<AfFilterCoefficients,4> inverseChebyshev8(double hz,bool highpass) noexcept {
    constexpr int order=8;
    constexpr double stopbandDb=60.0;
    const double rejection=std::pow(10.0,stopbandDb/10.0)-1.0;
    const double mu=std::asinh(std::sqrt(rejection))/order;
    const double edge=1.0/std::cosh(std::acosh(std::sqrt(rejection/(std::pow(10.0,3.0/10.0)-1.0)))/order);
    const double warped=2.0*afRate*std::tan(std::numbers::pi*hz/afRate);
    const double stopbandEdge=highpass?warped*edge:warped/edge;
    const double bilinear=2.0*afRate, reference=highpass?-1.0:1.0;
    std::array<AfFilterCoefficients,4> result;
    for(int i=0;i<4;++i) {
        const int m=-7+2*i;
        const double theta=std::numbers::pi*m/(2*order);
        const std::complex<double> zero(0.0,1.0/std::sin(theta));
        const auto unit=-std::polar(1.0,theta);
        const auto pole=1.0/std::complex<double>(std::sinh(mu)*unit.real(),std::cosh(mu)*unit.imag());
        const auto analogZero=highpass?stopbandEdge/zero:stopbandEdge*zero;
        const auto analogPole=highpass?stopbandEdge/pole:stopbandEdge*pole;
        const auto digitalZero=(bilinear+analogZero)/(bilinear-analogZero);
        const auto digitalPole=(bilinear+analogPole)/(bilinear-analogPole);
        const double b1=-2*digitalZero.real(),b2=std::norm(digitalZero);
        const double a1=-2*digitalPole.real(),a2=std::norm(digitalPole);
        const double gain=(1+a1*reference+a2)/(1+b1*reference+b2);
        result[static_cast<std::size_t>(i)]={gain,gain*b1,gain*b2,a1,a2};
    }
    return result;
}
inline AfFilterDesign designAfFilter(AfFilterConfig config) noexcept {
    config=normalizedAfFilterConfig(config);
    AfFilterDesign result;result.enabled=config.enabled;
    if(config.type==AfFilterType::InverseChebyshev8) {
        result.sectionsPerEdge=4;
        result.highpass=inverseChebyshev8(config.lowHz,true);
        result.lowpass=inverseChebyshev8(config.highHz,false);
    } else {
        result.highpass[0]=afFilterCoefficients(config.lowHz,true);
        result.lowpass[0]=afFilterCoefficients(config.highHz,false);
    }
    return result;
}
inline double afFilterDesignGainDb(const AfFilterDesign& design,double hz) noexcept {
    if(!design.enabled)return 0;
    if(hz<0 || hz>afRate/2.0)return -std::numeric_limits<double>::infinity();
    const auto z=std::polar(1.0,-2*std::numbers::pi*hz/afRate),z2=z*z;
    const auto response=[&](const AfFilterCoefficients& c) {
        return (c.b0+c.b1*z+c.b2*z2)/(1.0+c.a1*z+c.a2*z2);
    };
    std::complex<double> value(1,0);
    for(unsigned i=0;i<design.sectionsPerEdge;++i)value*=response(design.highpass[i])*response(design.lowpass[i]);
    return 20*std::log10(std::abs(value));
}
inline double afFilterGainDb(AfFilterConfig config,double hz) noexcept {return afFilterDesignGainDb(designAfFilter(config),hz);}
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
    };
    struct Path {
        bool enabled=false;
        unsigned sectionsPerEdge=1;
        std::array<Section,4> highpass{},lowpass{};
        explicit Path(AfFilterConfig config={}) : enabled(config.enabled) {
            const auto design=designAfFilter(config);sectionsPerEdge=design.sectionsPerEdge;
            for(unsigned i=0;i<sectionsPerEdge;++i) {highpass[i].coefficients=design.highpass[i];lowpass[i].coefficients=design.lowpass[i];}
        }
        float run(float value,unsigned ch) noexcept {
            if(!enabled)return value;
            double output=value;
            for(unsigned i=0;i<sectionsPerEdge;++i)output=highpass[i].run(output,ch);
            for(unsigned i=0;i<sectionsPerEdge;++i)output=lowpass[i].run(output,ch);
            return static_cast<float>(output);
        }
    };
    AfFilterConfig config_{};Path current_{},previous_{};
    unsigned fade_=0;std::vector<float> output_;
public:
    void reset() noexcept {config_={};current_=Path{};previous_=Path{};fade_=0;}
    std::span<const float> process(std::span<const float> input,unsigned channels,AfFilterConfig config) {
        if(channels<1 || channels>2 || input.size()%channels) return {};
        config=normalizedAfFilterConfig(config);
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
