// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cmath>
#include <complex>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>
#include "iq_stream.hpp"
inline void check(bool condition,const char* message) {if(!condition)throw std::runtime_error(message);}
template<class F> void rejects(F f,const char* message) {try {f();} catch(const std::exception&) {return;}throw std::runtime_error(message);}
inline std::vector<qw::IqSample> tone(std::size_t count,double hz,double rate,float amplitude=0.5f) {
    std::vector<qw::IqSample> samples(count);for(std::size_t i=0;i<count;++i)samples[i]=std::polar(amplitude,static_cast<float>(2*std::numbers::pi*hz*static_cast<double>(i)/rate));return samples;
}
template<class D> std::size_t checkOutput(D& demod,const std::vector<qw::IqSample>& iq,int blocks=12) {
    std::size_t count=0;for(int i=0;i<blocks;++i) {auto out=demod.process(iq);for(float v:out)check(std::isfinite(v),"Non-finite audio sample");
        check(!demod.demodSignal().empty() && demod.demodSignalRate()>0,"Demodulation observation missing");
        for(float v:demod.demodSignal())check(std::isfinite(v),"Non-finite demodulation observation");count+=out.size();}return count;
}
