// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp_agc.hpp"
#include "carrier_agc.hpp"
#include "demodulator.hpp"
#include "test_support.hpp"
#include <vector>
int main() {
    static_assert(static_cast<int>(qw::DspAgcMode::Off)==0 && static_cast<int>(qw::DspAgcMode::Fast)==1 &&
                  static_cast<int>(qw::DspAgcMode::Middle)==2 && static_cast<int>(qw::DspAgcMode::Slow)==3);
    qw::DspAgc agc;std::vector<float> in(96000,0.05f);
    auto off=agc.process(in,1,qw::DspAgcMode::Off);check(off.size()==in.size()&&off[0]==in[0],"AGC off is not transparent");
    auto out=agc.process(in,1,qw::DspAgcMode::Fast);check(out.size()==in.size()&&std::abs(out.back())>0.05f,"AGC did not raise a weak signal");
    rejects([&]{(void)agc.process(in,3,qw::DspAgcMode::Fast);},"Invalid channel count accepted");
    agc.reset();check(std::abs(agc.gainDb())<1e-6,"AGC reset failed");
    qw::DspAgc fast,middle,slow;
    std::vector<float> weak(9600,0.05f);
    fast.process(weak,1,qw::DspAgcMode::Fast);middle.process(weak,1,qw::DspAgcMode::Middle);slow.process(weak,1,qw::DspAgcMode::Slow);
    check(fast.gainDb()>middle.gainDb() && middle.gainDb()>slow.gainDb(),"Middle gain recovery must be between Fast and Slow");
    fast.reset();middle.reset();slow.reset();
    std::vector<float> settle(480000,0.05f);
    fast.process(settle,1,qw::DspAgcMode::Fast);middle.process(settle,1,qw::DspAgcMode::Middle);slow.process(settle,1,qw::DspAgcMode::Slow);
    std::vector<float> strong(1200,0.8f);
    fast.process(strong,1,qw::DspAgcMode::Fast);middle.process(strong,1,qw::DspAgcMode::Middle);slow.process(strong,1,qw::DspAgcMode::Slow);
    check(fast.gainDb()<middle.gainDb() && middle.gainDb()<slow.gainDb(),"Middle gain reduction must be between Fast and Slow");
    qw::CarrierAgc carrier;carrier.configure(qw::afRate);
    float gain=0;
    for(unsigned i=0;i<qw::afRate*4;++i)gain=carrier.gain(0.2f,true,qw::DspAgcMode::Slow);
    check(gain>2.4f && gain<2.6f,"Carrier AGC failed to settle at the carrier reference");
    const float held=gain;
    for(unsigned i=0;i<qw::afRate;++i)gain=carrier.gain(0.00001f,false,qw::DspAgcMode::Slow);
    check(gain==held,"Carrier AGC must hold its gain when the carrier is unreliable");
    for(unsigned i=0;i<qw::afRate*5;++i)gain=carrier.gain(0.05f,true,qw::DspAgcMode::Slow);
    check(gain>9.5f && gain<10.1f,"Carrier AGC did not recover after a sustained fade");
    for(unsigned i=0;i<qw::afRate;++i)gain=carrier.gain(0.05f,true,qw::DspAgcMode::Off);
    check(std::abs(gain-1)<0.001f,"Carrier AGC off did not return to its fallback gain");
    carrier.configure(qw::afRate);
    for(unsigned i=0;i<qw::afRate*8;++i)gain=carrier.gain(0.01f,true,qw::DspAgcMode::Slow);
    check(gain>49.5f && gain<50.1f,"Carrier AGC did not exceed its old 25x gain limit");
    for(unsigned i=0;i<qw::afRate*8;++i)gain=carrier.gain(0.001f,true,qw::DspAgcMode::Slow);
    check(gain>98.5f && gain<100.0f,"Carrier AGC did not settle at its new 12 dB higher gain limit");
    const float weakHeld=gain;
    for(unsigned i=0;i<qw::afRate;++i)gain=carrier.gain(0.0001f,false,qw::DspAgcMode::Slow);
    check(gain==weakHeld,"Carrier AGC must hold its increased gain when the carrier is unreliable");
}
