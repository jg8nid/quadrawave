// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ssb_demod.hpp"
#include "demod_bandwidth.hpp"
#include "audio_resampler.hpp"
#include "channel_power.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace qw {
namespace {
constexpr double pi = std::numbers::pi;
// Direct-form-II transposed Butterworth sections. Applied at progressively
// lower rates so filtering a multi-MHz input does not require a huge FIR.
struct Biquad {
    float b0{}, b1{}, b2{}, a1{}, a2{};
    IqSample z1{}, z2{};
    Biquad(double rate, double cutoff, double q) {
        const double w = 2*pi*cutoff/rate, c = std::cos(w), a = std::sin(w)/(2*q);
        b0=static_cast<float>((1-c)/(2*(1+a))); b1=2*b0; b2=b0;
        a1=static_cast<float>(-2*c/(1+a)); a2=static_cast<float>((1-a)/(1+a));
    }
    IqSample run(IqSample x) {
        const auto y = b0*x+z1;
        z1=b1*x-a1*y+z2; z2=b2*x-a2*y;
        return y;
    }
};
struct Decimator {
    // 4th order Butterworth before /2. Final channel LPF runs at <=96 kS/s.
    Biquad a,b;
    bool phase = false;
    explicit Decimator(double rate):a(rate,rate*0.15,0.5411961),b(rate,rate*0.15,1.306563) {}
    bool run(IqSample& x) {
        x=b.run(a.run(x)); phase=!phase; return !phase;
    }
};
}

struct SsbDemod::Impl {
    explicit Impl(bool upper): sign(upper?1.0:-1.0) {}
    const double sign;
    AudioResampler resampler;
    ChannelPower meter;
    double inputRate{}, channelRate{}, offset{}, bandwidth{},lowCut=ssbLowCutHz;
    IqSample oscillator{1,0}, step{1,0}, sideOsc{1,0}, sideStep{1,0};
    unsigned oscCount=0, sideCount=0;
    float dc=0, dcAlpha=0;
    std::vector<Decimator> stages;
    std::vector<Biquad> filters;
    std::vector<float> intermediate;
};
SsbDemod::SsbDemod(bool upper):impl_(std::make_unique<Impl>(upper)) {}
SsbDemod::~SsbDemod()=default;
void SsbDemod::configureWithSsbLowCut(double rate,double offset,double bandwidth,double lowCut) {
    if(!std::isfinite(lowCut)||lowCut<50||lowCut>1000)throw std::invalid_argument("Invalid SSB low cut");
    impl_->lowCut=lowCut;configure(rate,offset,bandwidth);
}
void SsbDemod::configure(double rate,double offset,double bandwidth) {
    auto& s=*impl_;
    if(!std::isfinite(rate)||rate<16000||rate>100e6||!std::isfinite(offset)||
       !validDemodBandwidth(DemodMode::USB,bandwidth)||
       !passbandFits(s.sign>0?DemodMode::USB:DemodMode::LSB,offset,bandwidth,rate/2,s.lowCut))
        throw std::invalid_argument("SSB channel is outside the supported IQ bandwidth");
    s.inputRate=rate; s.offset=offset; s.bandwidth=0;
    s.oscillator={1,0}; s.oscCount=0;
    const double angle=-2*pi*offset/rate;
    s.step={static_cast<float>(std::cos(angle)),static_cast<float>(std::sin(angle))};
    s.stages.clear();
    while(rate>96000) { s.stages.emplace_back(rate); rate/=2; }
    s.channelRate=rate;
    s.dc=0; s.dcAlpha=static_cast<float>(-std::expm1(-2*pi*30/rate));
    s.resampler.configure(rate,1);
    setBandwidth(bandwidth);
}
void SsbDemod::setAudioCorrectionPpm(double ppm) { impl_->resampler.setCorrectionPpm(ppm); }
void SsbDemod::setBandwidth(double bandwidth) {
    auto& s=*impl_;
    if(!s.resampler.configured()) throw std::logic_error("SSB demodulator is not configured");
    if(!validDemodBandwidth(DemodMode::USB,bandwidth)||
       !passbandFits(s.sign>0?DemodMode::USB:DemodMode::LSB,s.offset,bandwidth,s.inputRate/2,s.lowCut))
        throw std::invalid_argument("SSB channel is outside the supported IQ bandwidth");
    if(s.bandwidth==bandwidth) return;
    s.bandwidth=bandwidth;
    s.meter.configure(s.channelRate);
    // Shift the selected sideband to DC, low-pass, then restore its AF frequencies.
    const double angle=-2*pi*s.sign*(s.lowCut+bandwidth/2)/s.channelRate;
    s.sideStep={static_cast<float>(std::cos(angle)),static_cast<float>(std::sin(angle))};
    s.sideOsc={1,0}; s.sideCount=0;
    s.filters.clear();
    // Tenth-order Butterworth channel filter, applied only after decimation.
    for(int k=0;k<5;++k)
        s.filters.emplace_back(s.channelRate,bandwidth/2,1/(2*std::cos((2*k+1)*pi/20)));
}
void SsbDemod::setSsbLowCut(double hz) {
    auto& s=*impl_;
    if(!std::isfinite(hz)||hz<50||hz>1000)throw std::invalid_argument("Invalid SSB low cut");
    if(s.lowCut==hz)return;
    if(s.resampler.configured() && !passbandFits(s.sign>0?DemodMode::USB:DemodMode::LSB,s.offset,s.bandwidth,s.inputRate/2,hz))
        throw std::invalid_argument("SSB channel is outside the supported IQ bandwidth");
    s.lowCut=hz;
    if(s.resampler.configured()) {const double width=s.bandwidth;s.bandwidth=0;setBandwidth(width);}
}
void SsbDemod::setSsbPassband(double bandwidth,double lowCut) {
    auto& s=*impl_;
    if(!s.resampler.configured() || !std::isfinite(lowCut) || lowCut<50 || lowCut>1000 ||
       !validDemodBandwidth(DemodMode::USB,bandwidth) ||
       !passbandFits(s.sign>0?DemodMode::USB:DemodMode::LSB,s.offset,bandwidth,s.inputRate/2,lowCut))
        throw std::invalid_argument("SSB channel is outside the supported IQ bandwidth");
    if(s.lowCut==lowCut && s.bandwidth==bandwidth)return;
    s.lowCut=lowCut;s.bandwidth=0;setBandwidth(bandwidth);
}
std::optional<double> SsbDemod::signalPowerDbfs() const noexcept { return impl_->meter.dbfs(); }
std::span<const float> SsbDemod::process(std::span<const IqSample> input) {
    auto& s=*impl_;
    if(!s.resampler.configured()) throw std::logic_error("SSB demodulator is not configured");
    s.intermediate.clear();
    beginDemodSignal(s.channelRate);
    for(auto sample:input) {
        sample*=s.oscillator; s.oscillator*=s.step;
        if(++s.oscCount==1024) { s.oscillator/=std::abs(s.oscillator); s.oscCount=0; }
        bool ready=true;
        for(auto& stage:s.stages) if(!stage.run(sample)) { ready=false; break; }
        if(!ready) continue;
        sample*=s.sideOsc;
        for(auto& filter:s.filters) sample=filter.run(sample);
        s.meter.observe(std::norm(sample));
        const float audio=2*std::real(sample*std::conj(s.sideOsc));
        observeDemodSignal(audio);
        if(!std::isfinite(audio)) throw std::runtime_error("Non-finite SSB signal");
        s.dc+=s.dcAlpha*(audio-s.dc);
        s.intermediate.push_back(audio-s.dc);
        s.sideOsc*=s.sideStep;
        if(++s.sideCount==1024) { s.sideOsc/=std::abs(s.sideOsc); s.sideCount=0; }
    }
    return s.resampler.process(s.intermediate);
}
}
