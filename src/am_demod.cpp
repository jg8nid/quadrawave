#include "am_demod.hpp"
#include <QLibrary>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

// libsamplerate.so.0 public C ABI (SRC_DATA and opaque SRC_STATE).
// Prefer the public header when the development package is installed.
#if __has_include(<samplerate.h>)
#include <samplerate.h>
#else
struct SRC_STATE_tag;
using SRC_STATE = SRC_STATE_tag;
struct SRC_DATA {
    const float* data_in;
    float* data_out;
    long input_frames, output_frames, input_frames_used, output_frames_gen;
    int end_of_input;
    double src_ratio;
};
constexpr int SRC_SINC_FASTEST = 2;
#endif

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
template<typename T> T resolve(QLibrary& lib, const char* name) {
    const auto f = lib.resolve(name);
    if (!f) throw std::runtime_error(std::string("libsamplerate symbol unavailable: ")+name);
    return reinterpret_cast<T>(f);
}
}
struct AmDemod::Impl {
    QLibrary lib{QStringLiteral("samplerate"), 0};
    using New = SRC_STATE*(*)(int,int,int*);
    using Delete = SRC_STATE*(*)(SRC_STATE*);
    using Process = int(*)(SRC_STATE*, SRC_DATA*);
    using Error = const char*(*)(int);
    New create{}; Delete destroy{}; Process convert{}; Error error{};
    SRC_STATE* src{};
    double ratio{}, dcAlpha{}, carrierAlpha{};
    IqSample oscillator{1,0}, step{1,0};
    unsigned oscCount=0;
    float dc=0, carrier=0;
    bool initialized=false;
    std::vector<Decimator> stages;
    std::vector<Biquad> channel;
    std::vector<float> intermediate, output;
    Impl() {
        if (!lib.load()) throw std::runtime_error("libsamplerate.so.0 is unavailable");
        create=resolve<New>(lib,"src_new"); destroy=resolve<Delete>(lib,"src_delete");
        convert=resolve<Process>(lib,"src_process"); error=resolve<Error>(lib,"src_strerror");
    }
    ~Impl() { if (src) destroy(src); }
};
AmDemod::AmDemod():impl_(std::make_unique<Impl>()) {}
AmDemod::~AmDemod()=default;
void AmDemod::configure(double rate, double offset, double bandwidth) {
    if (!std::isfinite(rate)||!std::isfinite(offset)||!std::isfinite(bandwidth)||
        rate < 16000 || rate > 100e6 || bandwidth < 2000 || bandwidth > 12000 ||
        std::abs(offset)+bandwidth/2 > rate*0.5)
        throw std::invalid_argument("AM channel is outside the supported IQ bandwidth");
    auto& s=*impl_;
    if (s.src) { s.destroy(s.src); s.src=nullptr; }
    int err=0; s.src=s.create(SRC_SINC_FASTEST,1,&err);
    if (!s.src) throw std::runtime_error(s.error(err));
    s.stages.clear(); s.channel.clear();
    const auto angle=-2*pi*offset/rate;
    s.step={static_cast<float>(std::cos(angle)),static_cast<float>(std::sin(angle))};
    s.oscillator={1,0}; s.oscCount=0; s.initialized=false;
    while(rate>96000) { s.stages.emplace_back(rate); rate/=2; }
    // 6th order Butterworth, cutoff is half the displayed RF passband.
    for(double q : {0.51763809,0.70710678,1.93185165}) s.channel.emplace_back(rate,bandwidth/2,q);
    s.ratio=afRate/rate;
    s.dcAlpha=1-std::exp(-2*pi*30/rate);
    s.carrierAlpha=1-std::exp(-1/(0.05*rate));
}
std::span<const float> AmDemod::process(std::span<const IqSample> input) {
    auto& s=*impl_;
    if (!s.src) throw std::logic_error("AM demodulator is not configured");
    s.intermediate.clear();
    for(auto sample:input) {
        sample*=s.oscillator; s.oscillator*=s.step;
        if (++s.oscCount==1024) { s.oscillator/=std::abs(s.oscillator); s.oscCount=0; }
        bool ready=true;
        for(auto& stage:s.stages) if(!stage.run(sample)) { ready=false; break; }
        if(!ready) continue;
        for(auto& filter:s.channel) sample=filter.run(sample);
        const float envelope=std::abs(sample);
        if (!std::isfinite(envelope)) throw std::runtime_error("Non-finite AM signal");
        if(!s.initialized) { s.dc=envelope; s.carrier=envelope; s.initialized=true; }
        s.dc+=static_cast<float>(s.dcAlpha)*(envelope-s.dc);
        s.carrier+=static_cast<float>(s.carrierAlpha)*(envelope-s.carrier);
        s.intermediate.push_back(std::clamp((envelope-s.dc)/std::max(0.02f,s.carrier),-2.0f,2.0f));
    }
    s.output.resize(static_cast<std::size_t>(std::ceil(static_cast<double>(s.intermediate.size())*s.ratio))+256);
    if(s.intermediate.empty()) { s.output.clear(); return s.output; }
    SRC_DATA data{};
    data.data_in=s.intermediate.data(); data.data_out=s.output.data();
    data.input_frames=static_cast<long>(s.intermediate.size());
    data.output_frames=static_cast<long>(s.output.size()); data.src_ratio=s.ratio;
    const int err=s.convert(s.src,&data);
    if(err) throw std::runtime_error(s.error(err));
    if(data.input_frames_used!=data.input_frames) throw std::runtime_error("AM resampler output buffer exhausted");
    s.output.resize(static_cast<std::size_t>(data.output_frames_gen));
    return s.output;
}
}
