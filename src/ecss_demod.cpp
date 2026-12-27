// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ecss_demod.hpp"
#include "demod_bandwidth.hpp"
#include "audio_resampler.hpp"
#include "channel_power.hpp"
#include "carrier_agc.hpp"
#include <algorithm>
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

struct EcssDemod::Impl {
    explicit Impl(EcssSideband selected):sideband(selected) {}
    EcssSideband sideband;
    AudioResampler resampler;
    ChannelPower meter;
    CarrierAgc agc;
    DspAgcMode agcMode=DspAgcMode::Off;
    double inputRate{},rate{},offset{},bandwidth{};
    IqSample mixer{1,0},mixStep{1,0},sideOsc{1,0},sideStep{1,0};
    unsigned mixCount=0,sideCount=0;
    std::vector<Decimator> stages;
    std::vector<Biquad> filters,meterFilters;
    std::vector<float> intermediate;
    // A narrow carrier-only loop; the audio channel is filtered separately.
    IqSample coarse1{},coarse2{},previousCoarse{},correlation{},carrier1{},carrier2{};
    double phase=0,frequency=0,coarseAlpha=0,carrierAlpha=0,trackingCarrierAlpha=0,metricAlpha=0;
    double kp=0,ki=0,trackKp=0,trackKi=0,correlationAlpha=0,power=0,phaseQuality=0,fade=0;
    unsigned acquisition=0,good=0,bad=0,holdSamples=0,carrierReturn=0;
    bool locked=false,holdover=false;
    double heldFrequency=0;
    float dc=0,dcAlpha=0;
    void rebuildFilter() {
        const double sign=sideband==EcssSideband::Upper?1:sideband==EcssSideband::Lower?-1:0;
        const double cutoff=sign==0?bandwidth/2:bandwidth/4;
        const double angle=-2*pi*sign*cutoff/rate;
        sideStep=std::polar(1.0f,static_cast<float>(angle)); sideOsc={1,0}; sideCount=0;
        filters.clear();
        // Measure the DSB-equivalent RF channel before the carrier is
        // removed, independent of the chosen audio sideband or PLL lock.
        meterFilters.clear();
        for(int k=0;k<5;++k)
            meterFilters.emplace_back(rate,bandwidth/2,1/(2*std::cos((2*k+1)*pi/20)));
        meter.configure(rate);
        for(int k=0;k<5;++k) filters.emplace_back(rate,cutoff,1/(2*std::cos((2*k+1)*pi/20)));
    }
};
EcssDemod::EcssDemod(EcssSideband sideband):impl_(std::make_unique<Impl>(sideband)) {}
EcssDemod::~EcssDemod()=default;
void EcssDemod::configure(double rate,double offset,double bandwidth) {
    if(!std::isfinite(rate)||rate<16000||rate>100e6||!std::isfinite(offset)||
        !validDemodBandwidth(DemodMode::ECSS,bandwidth)||
        !passbandFits(DemodMode::ECSS,offset,bandwidth,rate/2))
        throw std::invalid_argument("ECSS channel is outside the supported IQ bandwidth");
    auto& s=*impl_;
    s.inputRate=rate; s.offset=offset;
    s.mixer={1,0}; s.mixCount=0; s.mixStep=std::polar(1.f,static_cast<float>(-2*pi*offset/rate));
    s.stages.clear();
    while(rate>96000) { s.stages.emplace_back(rate); rate/=2; }
    s.rate=rate; s.bandwidth=bandwidth;
    s.agc.configure(rate);
    s.resampler.configure(rate,1);
    s.coarse1=s.coarse2=s.previousCoarse=s.correlation=s.carrier1=s.carrier2={};
    s.phase=s.frequency=s.power=s.phaseQuality=s.fade=0;
    s.acquisition=s.good=s.bad=s.holdSamples=s.carrierReturn=0;
    s.locked=s.holdover=false; s.heldFrequency=0; s.dc=0;
    s.coarseAlpha=-std::expm1(-2*pi*350/rate);
    s.carrierAlpha=-std::expm1(-2*pi*65/rate);
    s.trackingCarrierAlpha=-std::expm1(-2*pi*35/rate);
    s.metricAlpha=-std::expm1(-1/(0.04*rate));
    s.correlationAlpha=-std::expm1(-1/(0.015*rate));
    const double wn=2*pi*8/rate, trackingWn=2*pi*2.5/rate;
    s.kp=1.41421356*wn; s.ki=wn*wn;
    s.trackKp=1.41421356*trackingWn; s.trackKi=trackingWn*trackingWn;
    s.dcAlpha=static_cast<float>(-std::expm1(-2*pi*30/rate));
    s.rebuildFilter();
}
void EcssDemod::setAudioCorrectionPpm(double ppm) { impl_->resampler.setCorrectionPpm(ppm); }
void EcssDemod::setDspAgcMode(DspAgcMode mode) { impl_->agcMode=validDspAgcMode(static_cast<int>(mode))?mode:DspAgcMode::Off; }
double EcssDemod::carrierAgcGainDb() const noexcept { return impl_->agc.gainDb(); }
void EcssDemod::setBandwidth(double bandwidth) {
    auto& s=*impl_;
    if(!s.resampler.configured()) throw std::logic_error("ECSS demodulator is not configured");
    if(!validDemodBandwidth(DemodMode::ECSS,bandwidth)||
        !passbandFits(DemodMode::ECSS,s.offset,bandwidth,s.inputRate/2))
        throw std::invalid_argument("ECSS channel is outside the supported IQ bandwidth");
    if(bandwidth!=s.bandwidth) { s.bandwidth=bandwidth; s.rebuildFilter(); s.fade=0; }
}
void EcssDemod::setEcssSideband(EcssSideband sideband) {
    auto& s=*impl_;
    if(sideband==s.sideband) return;
    s.sideband=sideband;
    if(s.resampler.configured()) { s.rebuildFilter(); s.fade=0; }
}
bool EcssDemod::carrierLocked() const noexcept { return impl_->locked; }
bool EcssDemod::carrierHoldover() const noexcept { return impl_->holdover; }
double EcssDemod::carrierOffsetHz() const noexcept {
    return impl_->frequency*impl_->rate/(2*pi);
}
std::optional<double> EcssDemod::signalPowerDbfs() const noexcept { return impl_->meter.dbfs(); }
std::span<const float> EcssDemod::process(std::span<const IqSample> input) {
    auto& s=*impl_;
    if(!s.resampler.configured()) throw std::logic_error("ECSS demodulator is not configured");
    s.intermediate.clear();
    const double limit=2*pi*300/s.rate;
    const auto dwell=static_cast<unsigned>(0.08*s.rate);
    const auto lossDwell=static_cast<unsigned>(0.25*s.rate);
    const auto unlockDwell=static_cast<unsigned>(0.05*s.rate);
    const auto holdLength=static_cast<unsigned>(1.0*s.rate);
    const auto returnDwell=static_cast<unsigned>(0.02*s.rate);
    beginDemodSignal(s.rate);
    for(auto sample:input) {
        sample*=s.mixer; s.mixer*=s.mixStep;
        if(++s.mixCount==1024) { s.mixer/=std::abs(s.mixer); s.mixCount=0; }
        bool ready=true;
        for(auto& stage:s.stages) if(!stage.run(sample)) { ready=false; break; }
        if(!ready) continue;
        if(!std::isfinite(std::norm(sample))) throw std::runtime_error("Non-finite ECSS signal");
        auto measured=sample;
        for(auto& filter:s.meterFilters) measured=filter.run(measured);
        s.meter.observe(std::norm(measured));
        // Compare carrier strength with power in the selected RF channel.
        // Out-of-band stations must not cause a valid carrier to be rejected.
        s.power+=s.metricAlpha*(static_cast<double>(std::norm(measured))-s.power);
        // Estimate initial residual frequency from a narrow-band carrier.
        s.coarse1+=static_cast<float>(s.coarseAlpha)*(sample-s.coarse1);
        s.coarse2+=static_cast<float>(s.coarseAlpha)*(s.coarse1-s.coarse2);
        s.correlation+=static_cast<float>(s.correlationAlpha)*(s.coarse2*std::conj(s.previousCoarse)-s.correlation);
        s.previousCoarse=s.coarse2;
        if(s.acquisition<dwell) {
            if(++s.acquisition==dwell && std::abs(s.correlation)>1e-12f)
                s.frequency=std::clamp(static_cast<double>(std::arg(s.correlation)),-limit,limit);
        }
        // Second-order PLL. Carrier extraction follows the NCO so steady-state
        // phase is not biased by the frequency-dependent coarse filter delay.
        auto baseband=sample*std::polar(1.f,static_cast<float>(-s.phase));
        // Keep acquisition wide for large carrier offsets; once locked, a
        // narrower filter reduces near-carrier modulation and interference.
        const auto alpha=s.locked?s.trackingCarrierAlpha:s.carrierAlpha;
        s.carrier1+=static_cast<float>(alpha)*(baseband-s.carrier1);
        s.carrier2+=static_cast<float>(alpha)*(s.carrier1-s.carrier2);
        const double magnitude=std::abs(s.carrier2);
        const double error=std::arg(s.carrier2);
        s.phaseQuality+=s.metricAlpha*(std::cos(error)-s.phaseQuality);
        const bool present=magnitude>1e-5 && magnitude*magnitude>0.01*s.power;
        const bool retain=magnitude>1e-5 && magnitude*magnitude>0.004*s.power && s.phaseQuality>0.70 &&
            std::abs(s.frequency)<limit*0.999;
        const bool valid=s.acquisition>=dwell && present && s.phaseQuality>0.93 &&
            std::abs(s.frequency)<limit*0.999;
        if(s.locked) {
            if(valid) s.heldFrequency=s.frequency;
            if(retain) s.bad=0;
            else {
                // Freeze immediately, but debounce the visible loss of lock.
                s.frequency=s.heldFrequency;
                if(++s.bad>=unlockDwell) {
                    s.locked=false; s.holdover=true;
                    s.holdSamples=s.carrierReturn=s.good=s.bad=0;
                }
            }
        }
        if(s.holdover) {
            ++s.holdSamples;
            if(present) { if(s.carrierReturn<returnDwell) ++s.carrierReturn; }
            else { s.carrierReturn=0; s.frequency=s.heldFrequency; }
        }
        // Permit the PLL to pull back into phase when a carrier has actually
        // returned for 20 ms, but keep AF open until lock or holdover expiry.
        const bool track=s.acquisition>=dwell &&
            (s.holdover?s.carrierReturn>=returnDwell:s.locked?retain:present);
        if(track) {
            const double ki=s.locked?s.trackKi:s.ki, kp=s.locked?s.trackKp:s.kp;
            s.frequency=std::clamp(s.frequency+ki*error,-limit,limit);
            s.phase=std::remainder(s.phase+s.frequency+kp*error,2*pi);
        } else s.phase=std::remainder(s.phase+s.frequency,2*pi);
        if(valid && (!s.holdover || s.carrierReturn>=returnDwell)) {
            s.bad=0; if(s.good<dwell) ++s.good;
            if(s.good==dwell) {
                s.locked=true; s.holdover=false;
                s.heldFrequency=s.frequency;
                s.holdSamples=s.carrierReturn=0;
            }
        } else s.good=0;
        if(s.holdover && s.holdSamples>=holdLength) {
            // A prolonged loss now enters the normal muted acquisition.
            s.holdover=false; s.frequency=s.heldFrequency;
            s.acquisition=s.good=s.bad=s.holdSamples=s.carrierReturn=0;
            s.phaseQuality=0;
        } else if(!s.locked && !s.holdover && !valid) {
            if(s.bad<lossDwell) ++s.bad;
            if(s.bad==lossDwell && s.acquisition>=dwell) {
                s.acquisition=s.bad=0; s.phaseQuality=0;
            }
        }
        // Remove carrier before the sideband-selective channel filter.
        baseband-=s.carrier2;
        baseband*=s.sideOsc;
        for(auto& filter:s.filters) baseband=filter.run(baseband);
        const float audio=std::real(baseband*std::conj(s.sideOsc))*(s.sideband==EcssSideband::Both?1.f:2.f);
        s.sideOsc*=s.sideStep;
        if(++s.sideCount==1024) { s.sideOsc/=std::abs(s.sideOsc); s.sideCount=0; }
        observeDemodSignal(audio);
        s.dc+=s.dcAlpha*(audio-s.dc);
        s.fade=std::clamp(s.fade+((s.locked||s.holdover)?1:-1)/(0.01*s.rate),0.,1.);
        const auto gain=s.agc.gain(static_cast<float>(magnitude),s.locked && retain,s.agcMode);
        s.intermediate.push_back(static_cast<float>(s.fade)*(audio-s.dc)*gain);
    }
    return s.resampler.process(s.intermediate);
}
}
