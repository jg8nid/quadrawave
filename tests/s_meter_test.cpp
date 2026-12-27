// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "am_demod.hpp"
#include "test_support.hpp"
int main() {
    qw::AmDemod demod;demod.configure(192000,0,6000);check(!demod.signalPowerDbfs(),"Power available before samples");
    const auto iq=tone(8192,0,192000,0.5f);check(checkOutput(demod,iq)>0,"No AM audio");
    const auto power=demod.signalPowerDbfs();check(power.has_value()&&*power < -5.0&&*power > -7.0,"AM channel power outside expected range");
}
