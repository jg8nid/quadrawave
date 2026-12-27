// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "stream_buffer_policy.hpp"
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main() {
    qw::StreamBufferArgument arg{"bufflen","bytes","Number of bytes per buffer, multiples of 512 only.","262144",true};
    const auto choose=[&](double rate,std::size_t bytes=2){return qw::chooseStreamBuffer({arg},rate,bytes);};
    check(choose(250000)->value==32768,"250 kS/s should use approximately 65 ms");
    check(choose(1000000)->value==98304,"1 MS/s should use approximately 49 ms");
    check(choose(2880000)->value==262144,"high rate must respect buffer cap");
    check(choose(250000,4)->value==49152,"native sample size must affect target");
    check(!choose(0)&&!choose(-1)&&!choose(std::numeric_limits<double>::quiet_NaN())&&!choose(250000,0),"invalid rate or format accepted");
    auto unknown=arg;unknown.description="Number of buffers";check(!qw::chooseStreamBuffer({unknown},250000,2),"ambiguous metadata accepted");
    unknown=arg;unknown.description="Bytes per buffer";check(!qw::chooseStreamBuffer({unknown},250000,2),"unreported alignment accepted");
    unknown=arg;unknown.units="samples";check(!qw::chooseStreamBuffer({unknown},250000,2),"mismatched units accepted");
    auto samples=arg;samples.key="packet_samples";samples.units="samples";samples.description="Number of samples per buffer, multiples of 256 only.";samples.defaultValue="131072";
    const auto sampleChoice=qw::chooseStreamBuffer({samples},250000,2);check(sampleChoice&&sampleChoice->value==16384&&sampleChoice->units=="samples","sample-based metadata not honored");
    samples.units="elements";samples.description="Number of elements per buffer, multiples of 256 only.";check(qw::chooseStreamBuffer({samples},250000,2)->value==16384,"element-based metadata not honored");
    unknown=arg;unknown.integer=false;check(!qw::chooseStreamBuffer({unknown},250000,2),"noninteger argument accepted");
    check(!qw::chooseStreamBuffer({arg,arg},250000,2),"ambiguous multiple arguments accepted");
    auto constrained=arg;constrained.minimum=16384;constrained.maximum=65536;constrained.step=16384;
    check(qw::chooseStreamBuffer({constrained},2880000,2)->value==65536,"range not honored");
    constrained.options={"16384","49152"};check(qw::chooseStreamBuffer({constrained},250000,2)->value==16384,"allowed options not honored");
    constrained.options={"1","not-a-number"};check(!qw::chooseStreamBuffer({constrained},250000,2),"invalid options accepted");
    constrained=arg;constrained.defaultValue="8192";check(qw::chooseStreamBuffer({constrained},250000,2)->value==8192,"small default should not be exceeded");
    constrained=arg;constrained.defaultValue="8388608";const auto fast=qw::chooseStreamBuffer({constrained},10000000,4);
    check(fast&&fast->value>262144&&std::abs(static_cast<double>(fast->value)-2000000)<16384,"high-rate target should scale with native format");
    constrained=arg;constrained.minimum=20000000;constrained.maximum=30000000;check(!qw::chooseStreamBuffer({constrained},250000,2),"out-of-policy minimum accepted");
}
