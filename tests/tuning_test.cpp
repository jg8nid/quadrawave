// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tuning_controller.hpp"
#include "rtl_frequency_policy.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <utility>

namespace {
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
template<class F> void rejects(F&& callback, const char* message) {
    try { std::forward<F>(callback)(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void cases() {
    check(qw::isRtlSdrDriver("RTLSDR"), "SoapyRTLSDR's driver key must be recognized");
    check(qw::isRtlSdrDriver("rtlsdr"), "RTL-SDR enumeration driver must be recognized");
    check(!qw::isRtlSdrDriver("other"), "unrelated driver must not be recognized");
    std::vector<qw::Range> rtlRanges{{24e6, 1764e6, 0}};
    qw::extendRtlHfRange("rtlsdr", false, rtlRanges);
    check(rtlRanges[0].minimum == 24e6, "HF override must default to disabled");
    qw::extendRtlHfRange("other", true, rtlRanges);
    check(rtlRanges[0].minimum == 24e6, "HF override must not affect other drivers");
    qw::extendRtlHfRange("RTLSDR", true, rtlRanges);
    check(rtlRanges[0].minimum == 0 && rtlRanges[0].maximum == 1764e6, "HF override must preserve upper limit");
    qw::TuningController hfController;
    hfController.synchronize({100e6, 2e6, std::nullopt, rtlRanges}, true);
    check(hfController.plan(6.055e6).newCenterHz == 6.055e6, "enabled override must allow HF retuning");
    rejects([&] { (void)hfController.plan(1800e6); }, "HF override must not remove upper limit");
    std::vector<qw::Range> fixedRange{{24e6, 24e6, 0}};
    qw::extendRtlHfRange("rtlsdr", true, fixedRange);
    check(fixedRange[0].minimum == 24e6, "fixed frequency must remain fixed");
    qw::TuningController controller;
    qw::TuningCapabilities caps{100e6, 2e6, 1e6, {{50e6, 200e6, 1}}};
    controller.synchronize(caps, true);
    check(controller.state().usableHalfWidthHz == 450e3, "analog bandwidth and guard must constrain IQ band");
    const auto inBand = controller.plan(100.2e6);
    check(!inBand.newCenterHz, "in-band requests must not retune hardware");
    controller.commit(inBand);
    check(controller.state().offsetHz == 200e3, "positive offset");
    const auto retune = controller.plan(99e6);
    check(retune.newCenterHz == 99e6, "out of band request must plan retuning");
    caps.centerHz = 99.001e6;
    controller.synchronize(caps);
    controller.commit(retune);
    check(controller.state().offsetHz == -1000.0, "actual read-back rather than requested center");
    const auto force = controller.plan(99e6, true);
    check(force.newCenterHz == 99e6, "explicit recenter even within usable band");
    rejects([&] { (void)controller.plan(300e6); }, "unsupported frequency accepted");
    caps.sampleRateHz = 1000;
    controller.synchronize(caps);
    check(controller.state().receiveHz == caps.centerHz, "out of band RX reset after sample rate reduction");
    rejects([&] { controller.commit(retune); }, "read-back outside usable band accepted");
    caps = {10e6, 2e6, std::nullopt, {{10e6, 10e6, 0}}};
    controller.synchronize(caps, true);
    check(!controller.state().centerTunable, "fixed device classified as tunable");
    const auto fixed = controller.plan(9.5e6);
    controller.commit(fixed);
    check(!fixed.newCenterHz && controller.state().offsetHz == -500e3, "fixed-band offset");
    rejects([&] { (void)controller.plan(12e6); }, "fixed device permitted out-of-band tune");
    rejects([&] { (void)controller.plan(9.5e6, true); }, "fixed device permitted recenter");
    rejects([&] { (void)controller.plan(std::numeric_limits<double>::infinity()); }, "infinite frequency accepted");
    controller.synchronize({}, true);
    check(!controller.state().centerHz && !controller.state().receiveHz, "unknown center should not imply zero");
    rejects([&] { (void)controller.plan(10e6); }, "unknown center/ranges permitted tune");
    controller.synchronize({100e6, std::nullopt, std::nullopt, {{50e6, 200e6, 1}}}, true);
    check(controller.plan(100.001e6).newCenterHz == 100.001e6, "unknown IQ width should not assume in-band reception");
    controller.synchronize({100e6, 250e3, std::nullopt, {{50e6, 200e6, 1}}}, true);
    qw::OffsetPolicy manual;manual.mode=qw::OffsetMode::Fixed;manual.fixedHz=8000;
    manual.passbandLowHz=-4000;manual.passbandHighHz=4000;
    const auto smallOffset=controller.plan(100e6,true,manual);
    check(smallOffset.newCenterHz==99992000, "8 kHz manual offset should not be rejected by the automatic DC guard");
    controller.synchronize({99992000, 250e3, std::nullopt, {{50e6, 200e6, 1}}});
    controller.commit(smallOffset,manual);
    check(controller.state().offsetHz==8000, "manual offset must use actual center readback");
    manual.passbandLowHz=-100000;manual.passbandHighHz=100000;
    (void)controller.plan(100e6,true,manual);
    manual.fixedHz=20000;
    rejects([&] { (void)controller.plan(100e6,true,manual); }, "manual offset outside usable IQ bandwidth accepted");
    qw::OffsetPolicy automatic;automatic.mode=qw::OffsetMode::Auto;automatic.passbandLowHz=-4000;automatic.passbandHighHz=4000;
    const auto autoPlan=controller.plan(100e6,false,automatic);
    check(autoPlan.newCenterHz.has_value(), "automatic offset must still avoid the DC guard");
}
}
int main() {
    try { cases(); } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
