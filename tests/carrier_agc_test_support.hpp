// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "test_support.hpp"
#include "demodulator.hpp"
#include <array>

// At constant carrier, a fivefold change in modulation must remain fivefold.
// With unchanged modulation, a faded carrier should recover to the same level.
template<class D> void checkCarrierAgcDynamics(D& demod) {
    constexpr double rate=96000;
    constexpr std::size_t blockSize=960;
    demod.configure(rate,0,10000);
    demod.setDspAgcMode(qw::DspAgcMode::Slow);
    std::vector<qw::IqSample> iq(blockSize);
    std::array<double,3> power{};std::array<std::size_t,3> counts{};
    for(int block=0;block<1200;++block) {
        const int phase=block/400;
        const double carrier=phase==2?0.05:0.10;
        const double depth=phase==0?0.08:0.40;
        for(std::size_t i=0;i<blockSize;++i) {
            const double t=(static_cast<double>(block)*blockSize+i)/rate;
            const auto amplitude=carrier*(1+depth*std::sin(2*std::numbers::pi*1000*t));
            iq[i]=static_cast<qw::IqSample>(std::polar(amplitude,2*std::numbers::pi*10*t));
        }
        const auto audio=demod.process(iq);
        if(block%400>=300) for(float value:audio) {check(std::isfinite(value),"Non-finite carrier AGC output");power[phase]+=value*value;++counts[phase];}
    }
    for(std::size_t i=0;i<power.size();++i) {check(counts[i]>0,"Missing carrier AGC output");power[i]=std::sqrt(power[i]/counts[i]);}
    check(power[0]>0.001 && power[1]/power[0]>4.4 && power[1]/power[0]<5.6,
          "Carrier AGC must preserve changes in modulation level");
    check(power[2]/power[1]>0.85 && power[2]/power[1]<1.15,
          "Carrier AGC must compensate a sustained carrier fade");
}
