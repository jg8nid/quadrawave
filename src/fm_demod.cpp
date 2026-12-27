// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fm_demod.hpp"
#include "demod_bandwidth.hpp"
#include "audio_resampler.hpp"
#include "channel_power.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace qw {
namespace {
constexpr double pi=std::numbers::pi;
// Same filter topology for real audio and complex IQ.
template<typename T> struct Biquad {
    float b0{},b1{},b2{},a1{},a2{};
    T z1{},z2{};
    Biquad(double rate,double cutoff,double q) {
        const double w=2*pi*cutoff/rate,c=std::cos(w),a=std::sin(w)/(2*q);
        b0=static_cast<float>((1-c)/(2*(1+a))); b1=2*b0; b2=b0;
        a1=static_cast<float>(-2*c/(1+a)); a2=static_cast<float>((1-a)/(1+a));
    }
    T run(T x) { const T y=b0*x+z1; z1=b1*x-a1*y+z2; z2=b2*x-a2*y; return y; }
};
template<typename T> std::vector<Biquad<T>> lowpass(double rate,double cutoff,unsigned order) {
    std::vector<Biquad<T>> filters;
    for(unsigned n=0;n<order/2;++n)
        filters.emplace_back(rate,cutoff,1/(2*std::cos(pi*static_cast<double>(2*n+1)/(2*order))));
    return filters;
}
template<typename T> T filter(std::vector<Biquad<T>>& stages,T value) {
    for(auto& stage:stages) value=stage.run(value);
    return value;
}
struct Decimator {
    std::vector<Biquad<IqSample>> stages;
    bool phase=false;
    explicit Decimator(double rate):stages(lowpass<IqSample>(rate,rate*0.20,6)) {}
    bool run(IqSample& x) { x=filter(stages,x); phase=!phase; return !phase; }
};
float alpha(double hz,double rate) { return static_cast<float>(1-std::exp(-2*pi*hz/rate)); }
}
struct FmDemod::Impl {
    bool stereo, locked=false;
    double deemphasisUs, inputRate=0, offset=0, rate=0, bandwidth=0;
    AudioResampler resampler;
    ChannelPower meter;
    std::vector<Decimator> decimators;
    std::vector<Biquad<IqSample>> rf, oldRf;
    std::vector<Biquad<float>> sumFilter,diffFilter;
    std::vector<float> intermediate;
    IqSample oscillator{1,0},step{1,0}, previous{},pilotOsc{1,0},pilotStep{1,0};
    IqSample pilotWide{},pilot1{},pilot2{};
    unsigned oscCount=0,pilotCount=0, rfFade=0,rfFadeLength=0, good=0,bad=0;
    bool havePrevious=false;
    float discriminatorScale=0, dc=0, dcAlpha=0, wideAlpha=0,narrowAlpha=0,noiseAlpha=0;
    float noise=0, blend=0, blendAlpha=0,deAlpha=0,left=0,right=0;
    explicit Impl(bool stereo_,double us):stereo(stereo_),deemphasisUs(us) {
        if(us!=50 && us!=75) throw std::invalid_argument("FM de-emphasis must be 50 or 75 us");
    }
    void validate(double input,double shift,double width) const {
        if(!std::isfinite(input)||!std::isfinite(shift)||!validDemodBandwidth(DemodMode::BroadcastFmMono,width)||
            input<200000 || input>100e6 ||
            std::abs(shift)+width/2>input/2)
            throw std::invalid_argument("BC FM channel is outside the supported IQ bandwidth");
    }
    float recoverStereo(float mpx) {
        const auto mixed=mpx*std::conj(pilotOsc);
        pilotWide+=wideAlpha*(mixed-pilotWide);
        pilot1+=narrowAlpha*(mixed-pilot1);
        pilot2+=narrowAlpha*(pilot1-pilot2);
        const float power=std::norm(pilot2);
        noise+=noiseAlpha*(std::norm(pilotWide-pilot2)-noise);
        const float threshold=locked?0.0075f:0.0125f; // coherent half-amplitude
        const bool goodPilot=power>threshold*threshold && power>(locked?2.0f:4.0f)*noise;
        if(goodPilot) {
            bad=0;
            if(!locked && ++good>=static_cast<unsigned>(rate*0.15)) { locked=true; good=0; }
        } else {
            good=0;
            if(locked && ++bad>=static_cast<unsigned>(rate*0.08)) { locked=false; bad=0; }
        }
        // ITU pilot phase: positive difference crosses zero with positive
        // slope at each pilot zero. For a cosine-referenced analytic pilot,
        // the required 38 kHz carrier is -imag(pilot^2).
        const auto pilot=pilot2*pilotOsc;
        const float carrier=power>1e-10f ? -std::imag(pilot*pilot)/power : 0;
        pilotOsc*=pilotStep;
        if(++pilotCount==1024) { pilotOsc/=std::abs(pilotOsc); pilotCount=0; }
        blend+=blendAlpha*((locked?1.0f:0.0f)-blend);
        if(!locked && blend<0.0001f) blend=0;
        return filter(diffFilter,2*mpx*carrier)*blend;
    }
};
FmDemod::FmDemod(bool stereo,double deemphasisUs):impl_(std::make_unique<Impl>(stereo,deemphasisUs)) {}
FmDemod::~FmDemod()=default;
unsigned FmDemod::channels() const noexcept { return impl_->stereo?2u:1u; }
bool FmDemod::pilotLocked() const noexcept { return impl_->locked; }
void FmDemod::configure(double rate,double offset,double bandwidth) {
    auto& s=*impl_;
    s.validate(rate,offset,bandwidth);
    s.inputRate=rate; s.offset=offset; s.bandwidth=bandwidth;
    s.decimators.clear(); s.oldRf.clear(); s.rfFade=0;
    // Keep sufficient rate for the widest selectable passband and 53 kHz MPX.
    while(rate>640000 && rate/2>=350000) { s.decimators.emplace_back(rate); rate/=2; }
    s.rate=rate;
    s.meter.configure(rate);
    s.rf=lowpass<IqSample>(rate,bandwidth/2,6);
    s.sumFilter=lowpass<float>(rate,15000,10);
    s.diffFilter=lowpass<float>(rate,15000,10);
    s.oscillator={1,0}; s.step=std::polar(1.0f,static_cast<float>(-2*pi*offset/s.inputRate));
    s.pilotOsc={1,0}; s.pilotStep=std::polar(1.0f,static_cast<float>(2*pi*19000/rate));
    s.oscCount=s.pilotCount=s.good=s.bad=0;
    s.havePrevious=s.locked=false; s.previous=s.pilotWide=s.pilot1=s.pilot2={};
    s.noise=s.dc=s.blend=s.left=s.right=0;
    s.discriminatorScale=static_cast<float>(rate/(2*pi*75000));
    s.dcAlpha=alpha(20,rate);
    s.wideAlpha=alpha(180,rate); s.narrowAlpha=alpha(45,rate);
    s.noiseAlpha=alpha(10,rate); s.blendAlpha=alpha(8,rate);
    setFmDeemphasis(s.deemphasisUs);
    s.resampler.configure(rate,channels());
}
void FmDemod::setFmDeemphasis(double us) {
    if(us!=50 && us!=75) throw std::invalid_argument("FM de-emphasis must be 50 or 75 us");
    auto& s=*impl_;
    s.deemphasisUs=us;
    // Keep both filter histories, the pilot PLL, and the SRC state intact.
    // The new time constant applies from the next sample on both channels.
    if(s.rate>0) s.deAlpha=static_cast<float>(-std::expm1(-1/(s.rate*us*1e-6)));
}
void FmDemod::setAudioCorrectionPpm(double ppm) { impl_->resampler.setCorrectionPpm(ppm); }
void FmDemod::setBandwidth(double bandwidth) {
    auto& s=*impl_;
    if(!s.resampler.configured()) throw std::logic_error("FM demodulator is not configured");
    s.validate(s.inputRate,s.offset,bandwidth);
    if(bandwidth==s.bandwidth) return;
    auto next=lowpass<IqSample>(s.rate,bandwidth/2,6);
    s.oldRf=std::move(s.rf); s.rf=std::move(next); s.bandwidth=bandwidth;
    s.meter.configure(s.rate);
    s.rfFadeLength=std::max(1u,static_cast<unsigned>(s.rate*0.01)); s.rfFade=s.rfFadeLength;
}
std::optional<double> FmDemod::signalPowerDbfs() const noexcept { return impl_->meter.dbfs(); }
std::span<const float> FmDemod::process(std::span<const IqSample> input) {
    auto& s=*impl_;
    if(!s.resampler.configured()) throw std::logic_error("FM demodulator is not configured");
    s.intermediate.clear();
    beginDemodSignal(s.rate);
    for(auto sample:input) {
        sample*=s.oscillator; s.oscillator*=s.step;
        if(++s.oscCount==1024) { s.oscillator/=std::abs(s.oscillator); s.oscCount=0; }
        bool ready=true;
        for(auto& stage:s.decimators) if(!stage.run(sample)) { ready=false; break; }
        if(!ready) continue;
        auto old=sample;
        sample=filter(s.rf,sample);
        if(s.rfFade) {
            old=filter(s.oldRf,old);
            const float weight=static_cast<float>(s.rfFade)/static_cast<float>(s.rfFadeLength);
            sample=sample*(1-weight)+old*weight;
            if(--s.rfFade==0) s.oldRf.clear();
        }
        s.meter.observe(std::norm(sample));
        float mpx=0;
        if(s.havePrevious) {
            const auto product=sample*std::conj(s.previous);
            mpx=std::atan2(product.imag(),product.real())*s.discriminatorScale;
        }
        s.previous=sample; s.havePrevious=true;
        if(!std::isfinite(mpx)) throw std::runtime_error("Non-finite FM signal");
        observeDemodSignal(mpx);
        s.dc+=s.dcAlpha*(mpx-s.dc); mpx-=s.dc;
        const float sum=filter(s.sumFilter,mpx);
        const float diff=s.stereo?s.recoverStereo(mpx):0;
        s.left+=s.deAlpha*(sum+diff-s.left);
        s.intermediate.push_back(std::clamp(s.left,-2.0f,2.0f));
        if(s.stereo) {
            s.right+=s.deAlpha*(sum-diff-s.right);
            s.intermediate.push_back(std::clamp(s.right,-2.0f,2.0f));
        }
    }
    return s.resampler.process(s.intermediate);
}

struct NbfmDemod::Impl {
    AudioResampler resampler;
    ChannelPower meter;
    double inputRate=0, rate=0, offset=0, width=0, squelch=0;
    float power=0, powerAlpha=0, highpass=0, hpAlpha=0, de=0, deAlpha=0, fade=0, fadeAlpha=0, scale=0;
    bool open=true, havePrevious=false;
    unsigned count=0, below=0;
    IqSample osc{1,0}, step{1,0}, previous{};
    std::vector<Decimator> decimators;
    std::vector<Biquad<IqSample>> rf;
    std::vector<Biquad<float>> af;
    std::vector<float> intermediate;
    void validate(double input,double shift,double bw) const {
        if(!std::isfinite(input)||!std::isfinite(shift)||!validDemodBandwidth(DemodMode::NBFM,bw)||
           input<32000||input>100e6||std::abs(shift)+bw/2>input/2)
            throw std::invalid_argument("NBFM channel is outside the supported IQ bandwidth");
    }
};
NbfmDemod::NbfmDemod():impl_(std::make_unique<Impl>()) {}
NbfmDemod::~NbfmDemod()=default;
void NbfmDemod::configure(double rate,double offset,double bandwidth) {
    auto& s=*impl_;
    s.validate(rate,offset,bandwidth);
    s.inputRate=rate; s.offset=offset; s.width=0;
    s.decimators.clear();
    s.osc={1,0}; s.step=std::polar(1.0f,static_cast<float>(-2*pi*offset/rate));
    while(rate>96000) { s.decimators.emplace_back(rate); rate/=2; }
    s.rate=rate; s.resampler.configure(rate,1);
    s.af=lowpass<float>(rate,3000,6);
    s.hpAlpha=alpha(300,rate); s.powerAlpha=alpha(15,rate);
    // Conventional voice de-emphasis (fixed 300 us for this implementation).
    s.deAlpha=static_cast<float>(1-std::exp(-1/(rate*300e-6)));
    s.fadeAlpha=alpha(80,rate);
    s.count=s.below=0; s.power=s.highpass=s.de=s.fade=0;
    s.havePrevious=false; s.open=s.squelch==0;
    setBandwidth(bandwidth);
}
void NbfmDemod::setAudioCorrectionPpm(double ppm) { impl_->resampler.setCorrectionPpm(ppm); }
void NbfmDemod::setBandwidth(double bandwidth) {
    auto& s=*impl_;
    s.validate(s.inputRate,s.offset,bandwidth);
    if(s.width==bandwidth) return;
    s.rf=lowpass<IqSample>(s.rate,bandwidth/2,6);
    s.width=bandwidth;
    const double deviation=bandwidth<=12500?2500:5000;
    s.scale=static_cast<float>(s.rate/(2*pi*deviation));
    s.meter.configure(s.rate);
    s.havePrevious=false; s.power=0; s.below=0; s.open=s.squelch==0;
}
void NbfmDemod::setSquelch(double level) {
    if(!std::isfinite(level)||level<0||level>1) throw std::invalid_argument("Invalid squelch level");
    auto& s=*impl_;
    if(s.squelch==level) return;
    s.squelch=level; s.below=0; s.open=level==0;
}
bool NbfmDemod::squelchOpen() const noexcept { return impl_->open; }
double NbfmDemod::channelPowerDbfs() const noexcept {
    return 10*std::log10(std::max(1e-12,static_cast<double>(impl_->power)));
}
std::optional<double> NbfmDemod::signalPowerDbfs() const noexcept { return impl_->meter.dbfs(); }
std::span<const float> NbfmDemod::process(std::span<const IqSample> input) {
    auto& s=*impl_;
    if(!s.resampler.configured()) throw std::logic_error("NBFM demodulator is not configured");
    s.intermediate.clear();
    const float threshold=static_cast<float>(std::pow(10.0,(-100+100*s.squelch)/10));
    const auto hang=static_cast<unsigned>(s.rate*0.15);
    beginDemodSignal(s.rate);
    for(auto sample:input) {
        sample*=s.osc; s.osc*=s.step;
        if(++s.count==1024) { s.osc/=std::abs(s.osc); s.count=0; }
        bool ready=true;
        for(auto& stage:s.decimators) if(!stage.run(sample)) { ready=false; break; }
        if(!ready) continue;
        sample=filter(s.rf,sample);
        const auto power=std::norm(sample);
        s.meter.observe(power);
        s.power+=s.powerAlpha*(power-s.power);
        if(s.squelch==0) s.open=true;
        else if(!s.open) { if(s.power>=threshold) { s.open=true; s.below=0; } }
        else if(s.power>=threshold*0.501187f) s.below=0;
        else if(++s.below>=hang) { s.open=false; s.below=0; }
        float value=0;
        if(s.havePrevious) {
            const auto p=sample*std::conj(s.previous);
            value=std::atan2(p.imag(),p.real())*s.scale;
        }
        s.previous=sample; s.havePrevious=true;
        if(!std::isfinite(value)) throw std::runtime_error("Non-finite NBFM signal");
        observeDemodSignal(value);
        s.highpass+=s.hpAlpha*(value-s.highpass);
        s.de+=s.deAlpha*(value-s.highpass-s.de);
        const float audio=filter(s.af,s.de);
        s.fade+=s.fadeAlpha*((s.open?1.0f:0.0f)-s.fade);
        if(!s.open && s.fade<0.0001f) s.fade=0;
        s.intermediate.push_back(std::clamp(audio,-2.0f,2.0f)*s.fade);
    }
    return s.resampler.process(s.intermediate);
}
}
