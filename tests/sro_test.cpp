// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sro_controller.hpp"
#include "test_support.hpp"
int main() {
    qw::SroController s;check(s.update(qw::SroController::targetSeconds,0.1)==0,"SRO should be neutral at target");
    for(int i=0;i<100;++i)s.update(0,0.1);check(s.ppm()>0&&s.ppm()<=qw::SroController::maxPpm,"SRO correction for low queue");
    s.reset();for(int i=0;i<100;++i)s.update(0.2,0.1);check(s.ppm()<0&&s.ppm()>=-qw::SroController::maxPpm,"SRO correction for high queue");
    s.reset();check(s.ppm()==0,"SRO reset");
}
