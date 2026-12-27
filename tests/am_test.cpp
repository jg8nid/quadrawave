// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "am_demod.hpp"
#include "carrier_agc_test_support.hpp"
#include <cmath>
#include <complex>
#include <iostream>
#include <numbers>
#include <vector>
int main() {
    {qw::AmDemod demod;checkCarrierAgcDynamics(demod);}
    // Two arbitrary signed offsets, non-integer decimation/SRC, irregular IQ blocks.
    for (double offset:{127000.0,-197000.0}) {
        constexpr double rate=2048000, tone=1000, pi=std::numbers::pi;
        qw::AmDemod demod;
        demod.configure(rate,offset,6000);
        std::vector<qw::IqSample> iq(7777);
        std::vector<float> af;
        std::size_t count=0;
        for(int block=0;block<130;++block) {
            for(auto& sample:iq) {
                const double t=static_cast<double>(count++)/rate;
                const auto desired=std::polar(0.5*(1+0.5*std::sin(2*pi*tone*t)),2*pi*offset*t);
                const auto interferer=std::polar(0.5*(1+0.8*std::sin(2*pi*2000*t)),2*pi*(offset+25000)*t);
                sample=static_cast<qw::IqSample>(desired+interferer);
            }
            auto output=demod.process(iq);
            af.insert(af.end(), output.begin(),output.end());
        }
        const double expected=static_cast<double>(count)*qw::afRate/rate;
        if(std::abs(static_cast<double>(af.size())-expected)>80 || af.size()<12000) return 1;
        std::complex<double> wanted{},unwanted{};
        double dc=0;
        for(std::size_t i=6000;i<af.size();++i) {
            const double t=static_cast<double>(i)/qw::afRate;
            wanted+=static_cast<double>(af[i])*std::polar(1.0,-2*pi*tone*t);
            unwanted+=static_cast<double>(af[i])*std::polar(1.0,-2*pi*2000*t);
            dc+=af[i];
        }
        const auto n=static_cast<double>(af.size()-6000);
        const double amplitude=2*std::abs(wanted)/n;
        std::cout<<"offset "<<offset<<" frames "<<af.size()<<" wanted "<<amplitude<<" interferer "<<2*std::abs(unwanted)/n<<" DC "<<dc/n<<'\n';
        if(amplitude<0.35 || amplitude>0.65 || std::abs(unwanted)>std::abs(wanted)*0.05 || std::abs(dc/n)>0.03) return 2;
    }
}
