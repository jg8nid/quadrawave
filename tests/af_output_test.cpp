// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "af_output.hpp"
#include "af_filter.hpp"
#include "test_support.hpp"
#include <atomic>
#include <chrono>
#include <thread>
struct Sink : qw::AfSink {
    std::atomic<int>& opened;explicit Sink(std::atomic<int>& n):opened(n){}
    void open(const std::string&,unsigned,const std::function<bool()>&) override {++opened;}
    void poll() override {} std::size_t writableBytes() override {return 4096;}
    void write(std::span<const char>) override {} std::uint64_t underruns() const noexcept override {return 0;}
};
int main() {
    rejects([]{qw::AfOutput invalid(qw::nullSink,3);},"Invalid channel count accepted");
    std::atomic<int> opened=0;qw::AfOutput output(qw::nullSink,2,[&]{return std::make_unique<Sink>(opened);});
    std::vector<float> samples(200,0.2f);output.enqueue(samples,1);check(output.status().frames==100,"AF stereo frame count");
    rejects([&]{output.enqueue(std::span<const float>(samples).first(1),1);},"Incomplete stereo frame accepted");
    std::vector<float> source{0.8f,-0.8f},scaled;
    qw::applyAfVolume(source,0.5f,scaled);check(std::abs(scaled[0]-0.4f)<1e-6f && std::abs(scaled[1]+0.4f)<1e-6f,"AF volume incorrect");
    qw::applyAfVolume(source,0.0f,scaled);check(scaled[0]==0 && scaled[1]==0,"Mute must silence recording signal");
    qw::AfFilter filter;std::vector<float> stereo(48000*2);
    for(std::size_t i=0;i<48000;++i)stereo[2*i]=static_cast<float>(std::sin(2*std::numbers::pi*1000*static_cast<double>(i)/48000));
    const auto filtered=filter.process(stereo,2,{true,100,3000});double power=0;
    for(std::size_t i=4000;i<filtered.size();i+=2) {power+=filtered[i]*filtered[i];check(filtered[i+1]==0,"Stereo filter leaked between channels");}
    check(power>10000,"AF filter rejected passband");
    const auto passbandMeasured=10*std::log10(power/23000.0);
    check(std::abs(passbandMeasured-qw::afFilterGainDb({true,100,3000},1000))<0.1,"AF response display disagrees with passband filtering");
    std::vector<float> highTone(48000);for(std::size_t i=0;i<highTone.size();++i)highTone[i]=static_cast<float>(std::sin(2*std::numbers::pi*10000*static_cast<double>(i)/48000));
    qw::AfFilter rejectFilter;const auto rejected=rejectFilter.process(highTone,1,{true,100,3000});double rejectedPower=0;
    for(std::size_t i=2000;i<rejected.size();++i)rejectedPower+=rejected[i]*rejected[i];
    check(rejectedPower<500,"AF filter failed to attenuate stopband");
    const auto stopbandMeasured=10*std::log10(rejectedPower/23000.0);
    check(std::abs(stopbandMeasured-qw::afFilterGainDb({true,100,3000},10000))<0.1,"AF response display disagrees with stopband filtering");
    check(qw::afFilterGainDb({false,100,3000},0)==0,"AF bypass response must be unity");
    check(std::isinf(qw::afFilterGainDb({true,100,3000},0)),"AF high-pass must reject DC");
    const qw::AfFilterConfig inverse{true,100,3000,qw::AfFilterType::InverseChebyshev8};
    check(std::abs(qw::afFilterGainDb(inverse,100)+3.0)<0.05,"Inverse Chebyshev low edge is not -3 dB");
    check(std::abs(qw::afFilterGainDb(inverse,3000)+3.0)<0.05,"Inverse Chebyshev high edge is not -3 dB");
    check(std::abs(qw::afFilterGainDb(inverse,4000)+34.647)<0.15,"Inverse Chebyshev transition response is incorrect");
    check(qw::afFilterGainDb(inverse,5000)<-59.9,"Inverse Chebyshev stopband rejection is insufficient");
    check(qw::afFilterGainDb(inverse,4000)<qw::afFilterGainDb({true,100,3000},4000)-20,"Inverse Chebyshev should be steeper than the current filter");
    for(const int cutoff:{20,50,100,3000,19000,20000})for(const bool highpass:{false,true}) {
        qw::AfFilterDesign edge;edge.enabled=true;edge.sectionsPerEdge=4;
        if(highpass)edge.highpass=qw::inverseChebyshev8(cutoff,true);else edge.lowpass=qw::inverseChebyshev8(cutoff,false);
        check(std::abs(qw::afFilterDesignGainDb(edge,cutoff)+3.0)<0.03,"Inverse Chebyshev edge is inaccurate");
        for(const auto& section:(highpass?edge.highpass:edge.lowpass)) {
            const auto root=std::sqrt(std::complex<double>(section.a1*section.a1-4*section.a2,0));
            check(std::abs((-section.a1+root)/2.0)<1 && std::abs((-section.a1-root)/2.0)<1,"Inverse Chebyshev pole is unstable");
        }
    }
    qw::AfFilter inverseFilter;std::vector<float> transitionTone(48000);
    for(std::size_t i=0;i<transitionTone.size();++i)transitionTone[i]=static_cast<float>(std::sin(2*std::numbers::pi*4000*static_cast<double>(i)/48000));
    const auto transitionOutput=inverseFilter.process(transitionTone,1,inverse);double transitionPower=0;
    for(std::size_t i=4000;i<transitionOutput.size();++i)transitionPower+=transitionOutput[i]*transitionOutput[i];
    check(std::abs(10*std::log10(transitionPower/22000.0)-qw::afFilterGainDb(inverse,4000))<0.15,"Inverse Chebyshev display and output disagree");
    for(const auto& [low,high]:{std::pair{20,21},std::pair{20,20000},std::pair{18999,19000}}) {
        const qw::AfFilterConfig extreme{true,low,high,qw::AfFilterType::InverseChebyshev8};
        qw::AfFilter stable;const auto out=stable.process(transitionTone,1,extreme);
        for(float sample:out)check(std::isfinite(sample) && std::abs(sample)<10,"Inverse Chebyshev became unstable at an extreme setting");
    }
    qw::AfFilter inverseStereo;const auto stereoOutput=inverseStereo.process(stereo,2,inverse);
    for(std::size_t i=1;i<stereoOutput.size();i+=2)check(stereoOutput[i]==0,"Inverse Chebyshev leaked between stereo channels");
    auto bypass=filter.process(stereo,2,{false,100,3000});check(std::abs(bypass[bypass.size()-2]-stereo[stereo.size()-2])<1e-6,"AF bypass failed");
    output.setSink("mock");for(int i=0;i<100&&opened.load()==0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(5));
    check(opened.load()>0,"AF sink did not open");output.setSink(qw::nullSink);
}
