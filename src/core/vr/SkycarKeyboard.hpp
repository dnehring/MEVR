// SPDX-License-Identifier: MIT
#pragma once
#include "core/ik/Ik.hpp"
#include <algorithm>
#include <cmath>

namespace mevr::skycar_keyboard {
// Passenger pelvis space, centimetres. U runs to her right, V away from her.
inline ik::Vec3 Key(double u, double v) {
    return {35 + 19*v, (u-.5)*47, 24 + 8*v};
}
struct Phase { double reach, press, u, v; };
inline Phase At(double seconds) {
    // The two reaches and four contacts from the fitted chase's 30-second take.
    double const t = std::fmod(seconds, 30.);
    bool const second = t >= 15;
    double const first = second ? 19.15 : 7.12, last = second ? 19.57 : 7.48;
    auto ease = [](double x) {
        x = std::clamp(x, 0., 1.);
        return x*x*(3.-2.*x);
    };
    double const reach = ease((t-(second ? 18. : 6.))/.85)*ease(((second ? 21.5 : 9.)-t)/.9);
    double const delta = (std::min)(std::abs(t-first), std::abs(t-last));
    double const press = delta < .18 ? .5+.5*std::cos(delta*3.141592653589793/.18) : 0.;
    double const slide = ease((t-first-.08)/(last-first-.16));
    return {reach, press, ((second ? 6.5 : 8.5) + (second ? 2. : -2.)*slide)/12.,
            (second ? 1.5 : 2.5)/5.};
}
}
