// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cw_demod.hpp"
#include "test_support.hpp"
#include <complex>
#include <chrono>
#include <iostream>
#include <numbers>

namespace {
std::pair<double,double> measure(qw::CwDemod& demod,double rate,double carrierOffset,double pitch,double interferenceOffset) {
    constexpr int blockSize=4096,blocks=48;std::vector<qw::IqSample> iq(blockSize);std::vector<float> audio;
    for(int block=0;block<blocks;++block) {
        for(int i=0;i<blockSize;++i) {
            const double t=static_cast<double>(block*blockSize+i)/rate;
            const auto carrier=std::polar(.2,2*std::numbers::pi*carrierOffset*t);
            const auto adjacent=std::polar(.2,2*std::numbers::pi*(carrierOffset+interferenceOffset)*t);
            iq[static_cast<std::size_t>(i)]=static_cast<qw::IqSample>(carrier+adjacent);
        }
        const auto samples=demod.process(iq);check(!demod.demodSignal().empty() && demod.demodSignalRate()>0,"CW observation missing");audio.insert(audio.end(),samples.begin(),samples.end());
    }
    check(audio.size()>15000,"CW audio missing");std::complex<double> wanted{},unwanted{};
    for(std::size_t i=6000;i<audio.size();++i) {
        check(std::isfinite(audio[i]),"Non-finite CW audio");const double t=static_cast<double>(i)/qw::afRate;
        wanted+=static_cast<double>(audio[i])*std::polar(1.0,-2*std::numbers::pi*pitch*t);
        unwanted+=static_cast<double>(audio[i])*std::polar(1.0,-2*std::numbers::pi*(pitch+interferenceOffset)*t);
    }
    return {std::abs(wanted),std::abs(unwanted)};
}
}
int main() {
    qw::CwDemod demod;rejects([&]{demod.configure(192000,0,99);},"CW bandwidth below 100 Hz accepted");
    rejects([&]{demod.setCwPitch(499);},"CW pitch below 500 Hz accepted");
    rejects([&]{demod.setCwPitch(1001);},"CW pitch above 1000 Hz accepted");
    demod.configure(192000,12000,100);const auto narrow=measure(demod,192000,12000,800,500);
    std::cout<<"wanted="<<narrow.first<<" adjacent="<<narrow.second<<'\n';
    check(narrow.first>100,"CW carrier not converted to 800 Hz");check(narrow.second<narrow.first*.03,"CW narrow filter did not reject adjacent signal");
    demod.setBandwidth(500);demod.setCwPitch(500);const auto changed=measure(demod,192000,12000,500,1500);
    check(changed.first>100,"CW pitch update did not produce 500 Hz");
    demod.setCwPitch(1000);demod.setBandwidth(1000);const auto high=measure(demod,192000,12000,1000,2500);
    check(high.first>100,"CW pitch update did not produce 1000 Hz");
    check(demod.signalPowerDbfs().has_value(),"CW signal power unavailable");
    qw::CwDemod wide;wide.configure(2880000,0,100);std::vector<qw::IqSample> wideIq(8192,{.2f,0});
    const auto started=std::chrono::steady_clock::now();std::size_t produced=0;
    for(int i=0;i<90;++i)produced+=wide.process(wideIq).size();
    const auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
    check(produced>10000,"No CW audio at 2.88 MS/s");
    std::cout<<"2.88 MS/s simulated "<<90.*8192/2880000<<" s in "<<elapsed<<" s\n";
}
