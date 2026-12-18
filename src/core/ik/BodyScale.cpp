// SPDX-License-Identifier: MIT
#include "core/ik/BodyScale.hpp"
#include "core/ik/Ik.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::ik::body_scale {

bool Scale::Active() const {
    return std::isfinite(s) && s > 0.0 && std::abs(s - 1.0) > kOffWithin;
}

Vec3 Apply(Scale const& scale, Vec3 p) {
    return scale.Active() ? scale.pivot + (p - scale.pivot) * scale.s : p;
}

Vec3 StandingAt(double s, Vec3 p, double floorZ) {
    return {p.x, p.y, floorZ + (p.z - floorZ) * s};
}

Vec3 Unscale(Scale const& scale, Vec3 p) {
    return scale.Active() ? scale.pivot + (p - scale.pivot) * (1.0 / scale.s) : p;
}

Vec3 UnscaleVector(Scale const& scale, Vec3 v) {
    return scale.Active() ? v * (1.0 / scale.s) : v;
}

double UnscaleLength(Scale const& scale, double length) {
    return scale.Active() ? length / scale.s : length;
}

Transform Apply(Scale const& scale, Transform t) {
    if (!scale.Active()) {
        return t;
    }
    t.translation = Apply(scale, t.translation);
    t.scale *= scale.s;
    return t;
}

bool Plausible(double eyeHeight, double unitsPerMeter) {
    return std::isfinite(eyeHeight) && unitsPerMeter > 0.0 && eyeHeight >= kMinEyeM * unitsPerMeter &&
           eyeHeight <= kMaxEyeM * unitsPerMeter;
}

std::optional<double> Factor(double viewEyeHeight, double shepardEyeHeight, double unitsPerMeter) {
    if (!(unitsPerMeter > 0.0) || !Plausible(viewEyeHeight, unitsPerMeter) || !Plausible(shepardEyeHeight, unitsPerMeter)) {
        return std::nullopt;
    }
    return SafeClamp(viewEyeHeight / shepardEyeHeight, kMin, kMax, 1.0);
}

double Approach(double current, double target, double ratePerSecond, double dt) {
    double const step = SafeMax(ratePerSecond, 0.0) * SafeMax(dt, 0.0);
    return current + SafeClamp(target - current, -step, step, 0.0);
}

double Resume(double current, double target, double ratePerSecond, double dt, double idleSeconds, bool fixedTarget) {
    if (fixedTarget && std::isfinite(target) && std::isfinite(idleSeconds) && idleSeconds >= kResumeAfterS) {
        return target;
    }
    return Approach(current, target, ratePerSecond, dt);
}

} // namespace mevr::ik::body_scale
