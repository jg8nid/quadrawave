// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cw_demod.hpp"
#include "demod_bandwidth.hpp"
#include "audio_resampler.hpp"
#include "channel_power.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace qw {
namespace {
constexpr double pi=std::numbers::pi;
// Double precision is important for stable 50 Hz cutoff at the channel rate.
struct Biquad {
    double b0,b1,b2,a1,a2;
    std::complex<double> z1{},z2{};
    Biquad(double rate,double cutoff,double q) {
        const double w=2*pi*cutoff/rate,c=std::cos(w),a=std::sin(w)/(2*q);
        b0=(1-c)/(2*(1+a));b1=2*b0;b2=b0;a1=-2*c/(1+a);a2=(1-a)/(1+a);
    }
    std::complex<double> run(std::complex<double> x) {const auto y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return y;}
};
struct Decimator {
    Biquad a,b;bool phase=false;
    explicit Decimator(double rate):a(rate,rate*.15,.5411961),b(rate,rate*.15,1.306563) {}
    bool run(std::complex<double>& x) {x=b.run(a.run(x));phase=!phase;return !phase;}
};
}
struct CwDemod::Impl {
    AudioResampler resampler;ChannelPower meter;
    double inputRate=0,rate=0,offset=0,width=0,pitch=800;
    std::complex<double> mixer{1,0},mixerStep{1,0},audioOsc{1,0},audioStep{1,0};
    unsigned mixerCount=0,audioCount=0;
    std::vector<Decimator> stages;std::vector<Biquad> filters;std::vector<float> audio;
    void pitchStep() {audioStep=std::polar(1.0,2*pi*pitch/rate);}
};
CwDemod::CwDemod():impl_(std::make_unique<Impl>()) {}
CwDemod::~CwDemod()=default;
void CwDemod::configure(double sampleRate,double offset,double bandwidth) {
    if(!std::isfinite(sampleRate)||sampleRate<16000||sampleRate>100e6||!std::isfinite(offset)||
       !validDemodBandwidth(DemodMode::CW,bandwidth)||std::abs(offset)+bandwidth/2>sampleRate/2)
        throw std::invalid_argument("CW channel is outside the supported IQ bandwidth");
    auto& s=*impl_;s.inputRate=sampleRate;s.offset=offset;s.rate=sampleRate;s.width=0;s.stages.clear();
    while(s.rate/2>=12000) {s.stages.emplace_back(s.rate);s.rate/=2;}
    s.mixer={1,0};s.mixerStep=std::polar(1.0,-2*pi*offset/sampleRate);s.audioOsc={1,0};s.pitchStep();s.mixerCount=s.audioCount=0;
    s.resampler.configure(s.rate,1);setBandwidth(bandwidth);
}
void CwDemod::setBandwidth(double bandwidth) {
    auto& s=*impl_;
    if(!s.resampler.configured())throw std::logic_error("CW demodulator is not configured");
    if(!validDemodBandwidth(DemodMode::CW,bandwidth)||std::abs(s.offset)+bandwidth/2>s.inputRate/2)throw std::invalid_argument("Invalid CW bandwidth");
    if(s.width==bandwidth)return;
    std::vector<Biquad> next;for(int k=0;k<4;++k)next.emplace_back(s.rate,bandwidth/2,1/(2*std::cos((2*k+1)*pi/16)));
    s.filters=std::move(next);s.width=bandwidth;s.meter.configure(s.rate);
}
void CwDemod::setCwPitch(double pitch) {
    if(!std::isfinite(pitch)||pitch<500||pitch>1000)throw std::invalid_argument("Invalid CW pitch");
    auto& s=*impl_;if(s.pitch==pitch)return;s.pitch=pitch;if(s.rate>0)s.pitchStep();
}
void CwDemod::setAudioCorrectionPpm(double ppm) {impl_->resampler.setCorrectionPpm(ppm);}
std::optional<double> CwDemod::signalPowerDbfs() const noexcept {return impl_->meter.dbfs();}
std::span<const float> CwDemod::process(std::span<const IqSample> input) {
    auto& s=*impl_;if(!s.resampler.configured())throw std::logic_error("CW demodulator is not configured");s.audio.clear();
    beginDemodSignal(s.rate);
    for(const auto sample:input) {
        std::complex<double> value=static_cast<std::complex<double>>(sample)*s.mixer;s.mixer*=s.mixerStep;
        if(++s.mixerCount==1024){s.mixer/=std::abs(s.mixer);s.mixerCount=0;}
        bool ready=true;for(auto& stage:s.stages)if(!stage.run(value)){ready=false;break;}if(!ready)continue;
        for(auto& filter:s.filters)value=filter.run(value);
        s.meter.observe(std::norm(value));const double audio=2*std::real(value*s.audioOsc);
        observeDemodSignal(static_cast<float>(audio));
        if(!std::isfinite(audio))throw std::runtime_error("Non-finite CW signal");
        s.audio.push_back(static_cast<float>(audio));
        s.audioOsc*=s.audioStep;if(++s.audioCount==1024){s.audioOsc/=std::abs(s.audioOsc);s.audioCount=0;}
    }
    return s.resampler.process(s.audio);
}
}
