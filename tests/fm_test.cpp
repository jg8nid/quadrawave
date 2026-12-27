// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fm_demod.hpp"
#include "test_support.hpp"
int main() {
    for(bool stereo:{false,true}) {
        qw::FmDemod demod(stereo);check(demod.channels()==(stereo?2u:1u),"FM channel count");
        rejects([&]{demod.configure(96000,0,200000);},"Invalid FM sample rate accepted");
        demod.configure(480000,0,200000);demod.setFmDeemphasis(75);demod.setBandwidth(180000);
        rejects([&]{demod.setFmDeemphasis(42);},"Invalid de-emphasis accepted");
        const auto iq=tone(8192,10000,480000);check(checkOutput(demod,iq)>0,"No FM audio");
    }
    // 19 and 57 kHz must be observable before stereo separation and the 48 kHz audio SRC.
    qw::FmDemod demod(true);constexpr double rate=480000;demod.configure(rate,0,250000);
    std::vector<qw::IqSample> iq(8192);double phase=0;std::size_t sampleIndex=0;
    std::complex<double> sum19{},sum57{};std::size_t captured=0;
    for(int block=0;block<20;++block) {
        for(auto& sample:iq) {
            const double t=static_cast<double>(sampleIndex++)/rate;
            phase+=2*std::numbers::pi*75000/rate*(0.1*std::cos(2*std::numbers::pi*19000*t)+0.1*std::cos(2*std::numbers::pi*57000*t));
            sample=std::polar(0.5f,static_cast<float>(phase));
        }
        demod.process(iq);const auto signal=demod.demodSignal();check(demod.demodSignalRate()==rate,"Wrong FM discriminator sample rate");
        if(block<4)continue;
        for(float value:signal) {
            const double t=static_cast<double>(captured++)/rate;
            sum19+=static_cast<double>(value)*std::polar(1.0,-2*std::numbers::pi*19000*t);
            sum57+=static_cast<double>(value)*std::polar(1.0,-2*std::numbers::pi*57000*t);
        }
    }
    check(std::abs(sum19)/static_cast<double>(captured)>0.025,"19 kHz missing from discriminator signal");
    check(std::abs(sum57)/static_cast<double>(captured)>0.015,"57 kHz missing from discriminator signal");
}
