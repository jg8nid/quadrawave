// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "am_demod.hpp"
#include "demod_bandwidth.hpp"
#include "audio_resampler.hpp"
#include "channel_power.hpp"
#include "carrier_agc.hpp"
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
struct AmDemod::Impl {
    AudioResampler resampler;
    ChannelPower meter;
    CarrierAgc agc;
    DspAgcMode agcMode=DspAgcMode::Off;
    double dcAlpha{}, carrierAlpha{};
    double inputRate{}, channelRate{}, offset{}, bandwidth{};
    unsigned transitionRemaining=0, transitionLength=0;
    IqSample oscillator{1,0}, step{1,0};
    unsigned oscCount=0;
    float dc=0, carrier=0;
    bool initialized=false;
    std::vector<Decimator> stages;
    std::vector<Biquad> channel, previousChannel;
    std::vector<float> intermediate;
};
AmDemod::AmDemod():impl_(std::make_unique<Impl>()) {}
AmDemod::~AmDemod()=default;
void AmDemod::configure(double rate, double offset, double bandwidth) {
    if (!std::isfinite(rate)||!std::isfinite(offset)||!validDemodBandwidth(DemodMode::AM,bandwidth)||
        rate < 16000 || rate > 100e6 ||
        std::abs(offset)+bandwidth/2 > rate*0.5)
        throw std::invalid_argument("AM channel is outside the supported IQ bandwidth");
    auto& s=*impl_;
    s.stages.clear(); s.channel.clear(); s.previousChannel.clear();
    s.transitionRemaining=0; s.inputRate=rate; s.offset=offset; s.bandwidth=bandwidth;
    const auto angle=-2*pi*offset/rate;
    s.step={static_cast<float>(std::cos(angle)),static_cast<float>(std::sin(angle))};
    s.oscillator={1,0}; s.oscCount=0; s.initialized=false;
    while(rate>96000) { s.stages.emplace_back(rate); rate/=2; }
    // 6th order Butterworth, cutoff is half the displayed RF passband.
    for(double q : {0.51763809,0.70710678,1.93185165}) s.channel.emplace_back(rate,bandwidth/2,q);
    s.channelRate=rate;
    s.agc.configure(rate);
    s.meter.configure(rate);
    s.resampler.configure(rate,1);
    s.dcAlpha=1-std::exp(-2*pi*30/rate);
    s.carrierAlpha=1-std::exp(-1/(0.05*rate));
}
void AmDemod::setAudioCorrectionPpm(double ppm) { impl_->resampler.setCorrectionPpm(ppm); }
void AmDemod::setDspAgcMode(DspAgcMode mode) { impl_->agcMode=validDspAgcMode(static_cast<int>(mode))?mode:DspAgcMode::Off; }
double AmDemod::carrierAgcGainDb() const noexcept { return impl_->agc.gainDb(); }
void AmDemod::setBandwidth(double bandwidth) {
    auto& s=*impl_;
    if(!s.resampler.configured()) throw std::logic_error("AM demodulator is not configured");
    if(!validDemodBandwidth(DemodMode::AM,bandwidth) ||
        std::abs(s.offset)+bandwidth/2>s.inputRate*0.5)
        throw std::invalid_argument("AM channel is outside the supported IQ bandwidth");
    if(bandwidth==s.bandwidth) return;
    std::vector<Biquad> next;
    for(double q : {0.51763809,0.70710678,1.93185165}) next.emplace_back(s.channelRate,bandwidth/2,q);
    s.previousChannel=std::move(s.channel);
    s.channel=std::move(next); s.bandwidth=bandwidth;
    s.meter.configure(s.channelRate);
    // Crossfade envelopes rather than complex samples (different filter phases).
    // Keep the mixer, decimator, DC removal and streaming SRC state intact.
    s.transitionLength=std::max(1u,static_cast<unsigned>(s.channelRate*0.01));
    s.transitionRemaining=s.transitionLength;
}
std::optional<double> AmDemod::signalPowerDbfs() const noexcept { return impl_->meter.dbfs(); }
std::span<const float> AmDemod::process(std::span<const IqSample> input) {
    auto& s=*impl_;
    if (!s.resampler.configured()) throw std::logic_error("AM demodulator is not configured");
    s.intermediate.clear();
    beginDemodSignal(s.channelRate);
    for(auto sample:input) {
        sample*=s.oscillator; s.oscillator*=s.step;
        if (++s.oscCount==1024) { s.oscillator/=std::abs(s.oscillator); s.oscCount=0; }
        bool ready=true;
        for(auto& stage:s.stages) if(!stage.run(sample)) { ready=false; break; }
        if(!ready) continue;
        auto previous=sample;
        for(auto& filter:s.channel) sample=filter.run(sample);
        float envelope=std::abs(sample);
        if(s.transitionRemaining) {
            for(auto& filter:s.previousChannel) previous=filter.run(previous);
            const float oldWeight=static_cast<float>(s.transitionRemaining)/static_cast<float>(s.transitionLength);
            envelope=std::lerp(envelope,std::abs(previous),oldWeight);
            if(--s.transitionRemaining==0) s.previousChannel.clear();
        }
        s.meter.observe(static_cast<double>(envelope)*static_cast<double>(envelope));
        observeDemodSignal(envelope);
        if (!std::isfinite(envelope)) throw std::runtime_error("Non-finite AM signal");
        if(!s.initialized) { s.dc=envelope; s.carrier=envelope; s.initialized=true; }
        s.dc+=static_cast<float>(s.dcAlpha)*(envelope-s.dc);
        s.carrier+=static_cast<float>(s.carrierAlpha)*(envelope-s.carrier);
        const auto gain=s.agc.gain(s.carrier,true,s.agcMode,1.0f/std::max(0.02f,s.carrier));
        s.intermediate.push_back(std::clamp((envelope-s.dc)*gain,-2.0f,2.0f));
    }
    return s.resampler.process(s.intermediate);
}
}
