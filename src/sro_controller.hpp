// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <algorithm>
#include <cmath>

namespace qw {
// Queue-fill PLL: positive ppm generates more output frames from the same IQ.
class SroController {
public:
    static constexpr double targetSeconds=.060;
    static constexpr double maxPpm=3000;
    void reset() noexcept { filtered_=targetSeconds; integral_=ppm_=0; }
    double ppm() const noexcept { return ppm_; }
    double update(double queuedSeconds,double dt) noexcept {
        if(!std::isfinite(queuedSeconds)||!std::isfinite(dt)||dt<=0) return ppm_;
        dt=std::min(dt,.5);
        filtered_+=-std::expm1(-dt/2)*(queuedSeconds-filtered_);
        const double error=targetSeconds-filtered_;
        const double nextIntegral=std::clamp(integral_+3000*error*dt,-maxPpm,maxPpm);
        const double requested=50000*error+nextIntegral;
        // Conditional integration prevents windup if the clocks differ too much.
        if(std::abs(requested)<=maxPpm || (requested>maxPpm && error<0) ||
           (requested< -maxPpm && error>0)) integral_=nextIntegral;
        const double desired=std::clamp(50000*error+integral_,-maxPpm,maxPpm);
        ppm_+=std::clamp(desired-ppm_,-500*dt,500*dt);
        return ppm_;
    }
private:
    double filtered_=targetSeconds,integral_=0,ppm_=0;
};
}
