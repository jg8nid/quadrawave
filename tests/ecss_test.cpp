// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ecss_demod.hpp"
#include "test_support.hpp"
#include "carrier_agc_test_support.hpp"
#include <random>

static void carrierWithAdjacentSignal(bool hasCarrier) {
    constexpr double rate=192000;
    constexpr std::size_t blockSize=1920;
    qw::EcssDemod demod(qw::EcssSideband::Both);
    demod.configure(rate,0,10000);
    std::mt19937 random(7136);
    std::uniform_real_distribution<float> noise(-0.014f,0.014f);
    std::vector<qw::IqSample> samples(blockSize);
    unsigned locked=0;
    for(unsigned block=0;block<400;++block) {
        for(std::size_t i=0;i<samples.size();++i) {
            const double t=(static_cast<double>(block)*blockSize+static_cast<double>(i))/rate;
            auto sample=qw::IqSample(noise(random),noise(random));
            // Strong adjacent signal is outside the 10 kHz ECSS channel.
            sample+=std::polar(0.70f,static_cast<float>(2*std::numbers::pi*20000*t));
            if(hasCarrier) sample+=std::polar(0.035f,static_cast<float>(2*std::numbers::pi*5*t));
            samples[i]=sample;
        }
        (void)demod.process(samples);
        if(block>=200 && demod.carrierLocked()) ++locked;
    }
    if(hasCarrier) check(locked>=190,"Adjacent out-of-band signal prevented ECSS carrier lock");
    else check(locked==0,"Adjacent out-of-band signal caused a false ECSS carrier lock");
}

static void trackingWithNearbyInterference() {
    constexpr double rate=64000;
    constexpr std::size_t blockSize=640;
    qw::EcssDemod demod(qw::EcssSideband::Both);
    demod.configure(rate,0,10000);
    std::vector<qw::IqSample> samples(blockSize);
    unsigned locked=0;
    for(unsigned block=0;block<400;++block) {
        for(std::size_t i=0;i<blockSize;++i) {
            const double t=(static_cast<double>(block)*blockSize+static_cast<double>(i))/rate;
            samples[i]=std::polar(0.05f,static_cast<float>(2*std::numbers::pi*5*t));
            // A nearby interferer appears after the desired carrier has locked.
            if(block>=100) samples[i]+=std::polar(0.08f,static_cast<float>(2*std::numbers::pi*40*t));
        }
        (void)demod.process(samples);
        if(block>=200 && demod.carrierLocked()) ++locked;
    }
    check(locked>=190,"Nearby interference caused ECSS tracking to lose lock");
    check(std::abs(demod.carrierOffsetHz()-5)<2,"ECSS tracked the wrong carrier");
}

static void acquireNearFrequencyLimit(double frequency) {
    constexpr double rate=192000;
    constexpr std::size_t blockSize=1920;
    qw::EcssDemod demod(qw::EcssSideband::Both);
    demod.configure(rate,0,10000);
    std::vector<qw::IqSample> samples(blockSize);
    unsigned locked=0;
    for(unsigned block=0;block<300;++block) {
        for(std::size_t i=0;i<blockSize;++i) {
            const double t=(static_cast<double>(block)*blockSize+static_cast<double>(i))/rate;
            samples[i]=std::polar(0.05f,static_cast<float>(2*std::numbers::pi*frequency*t));
        }
        (void)demod.process(samples);
        if(block>=100 && demod.carrierLocked()) ++locked;
    }
    check(locked>=190,"ECSS failed to acquire near its frequency limit");
    check(std::abs(demod.carrierOffsetHz()-frequency)<2,"ECSS acquired the wrong frequency");
}

static void muteAfterCarrierDisappears() {
    constexpr double rate=96000;
    constexpr std::size_t blockSize=960;
    qw::EcssDemod demod(qw::EcssSideband::Both);
    demod.configure(rate,0,10000);
    std::vector<qw::IqSample> samples(blockSize);
    for(unsigned block=0;block<400;++block) {
        for(std::size_t i=0;i<blockSize;++i) {
            const double t=(static_cast<double>(block)*blockSize+static_cast<double>(i))/rate;
            samples[i]=block<200?std::polar(0.05f,static_cast<float>(2*std::numbers::pi*5*t)):qw::IqSample{};
        }
        (void)demod.process(samples);
        if(block==199)check(demod.carrierLocked(),"ECSS did not lock before carrier removal");
    }
    check(!demod.carrierLocked() && !demod.carrierHoldover(),"ECSS remained open after the carrier disappeared");
}
int main() {
    {qw::EcssDemod demod(qw::EcssSideband::Both);checkCarrierAgcDynamics(demod);}
    for(auto side:{qw::EcssSideband::Both,qw::EcssSideband::Upper,qw::EcssSideband::Lower}) {
        qw::EcssDemod demod(side);demod.configure(192000,0,6000);demod.setEcssSideband(side);
        rejects([&]{demod.setBandwidth(100);},"Invalid ECSS bandwidth accepted");
        std::vector<qw::IqSample> silence(8192);check(checkOutput(demod,silence)>0,"No ECSS output");
        check(!demod.carrierLocked(),"ECSS locked without a carrier");
    }
    carrierWithAdjacentSignal(false);
    carrierWithAdjacentSignal(true);
    trackingWithNearbyInterference();
    acquireNearFrequencyLimit(-295);
    acquireNearFrequencyLimit(295);
    muteAfterCarrierDisappears();
}
