// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cmath>
#include <complex>
#include <numbers>

namespace qw {
// Direct-form-II transposed low-pass section for complex IQ samples. The
// coefficient calculation remains double precision; storage follows Real.
template<typename Real>
struct ComplexBiquad {
    Real b0{},b1{},b2{},a1{},a2{};
    std::complex<Real> z1{},z2{};
    ComplexBiquad(double rate,double cutoff,double q) {
        const double w=2*std::numbers::pi*cutoff/rate,c=std::cos(w),a=std::sin(w)/(2*q);
        b0=static_cast<Real>((1-c)/(2*(1+a)));b1=2*b0;b2=b0;
        a1=static_cast<Real>(-2*c/(1+a));a2=static_cast<Real>((1-a)/(1+a));
    }
    std::complex<Real> run(std::complex<Real> x) {
        const auto y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return y;
    }
};
// Fourth-order Butterworth anti-alias filter followed by decimation by two.
template<typename Real>
struct ComplexDecimator {
    ComplexBiquad<Real> a,b;
    bool phase=false;
    explicit ComplexDecimator(double rate):a(rate,rate*0.15,0.5411961),b(rate,rate*0.15,1.306563) {}
    bool run(std::complex<Real>& x) {x=b.run(a.run(x));phase=!phase;return !phase;}
};
}
