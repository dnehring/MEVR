// SPDX-License-Identifier: MIT
#include "core/ik/SeatedBody.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::ik::seated_body {

namespace {

bool Finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

Vec3 Flat(Vec3 v, Vec3 up) {
    return v - up * Dot(v, up);
}

}  // namespace

double SlideBack(double hPoint, double hips, double head, double behind, double maxSlide) {
    // The same arithmetic, in the same order, as PlaceDriver's own (research/47 "Shepard in the seat"): the Mako unchanged.
    double const byHead = -behind - head + hips;
    return std::clamp(byHead, hPoint - maxSlide, hPoint);
}

HipsResult PlaceHips(HipsInput const& in) {
    HipsResult out;
    if (!Finite(in.bottom) || !Finite(in.reference) || !Finite(in.goal) || !Finite(in.up) || !Finite(in.forward)) {
        return out;
    }
    Vec3 const up = Normalize(in.up, {0.0, 0.0, 1.0});
    double const reach = Length(in.reference - in.bottom);
    out.reach = reach;
    if (!(reach > 1e-6)) {
        return out;
    }
    double const tolerance = std::isfinite(in.tolerance) ? std::max(0.0, in.tolerance) : 0.0;
    double const maxRise = std::isfinite(in.maxRise) ? std::max(0.0, in.maxRise) : 0.0;
    Vec3 const toGoal = in.goal - in.bottom;
    double height = Dot(toGoal, up);
    // Above the whole spine (the player half stood up): the hips come up off the seat, as far as the legs allow.
    if (height > reach + tolerance) {
        out.rise = std::min(height - reach, maxRise);
        height -= out.rise;
    }
    // The flat distance from which the spine reaches the goal at this height (0 at or above the reach: straight under it).
    double const wanted = std::sqrt(std::max(0.0, reach * reach - height * height));
    Vec3 const across = Flat(toGoal, up);
    double const flat = Length(across);
    // Within the tolerance of the reach: the hips stay where the seat holds them.
    double const now = std::sqrt(flat * flat + height * height);
    Vec3 move = up * out.rise;
    if (std::abs(now - reach) > tolerance) {
        // The hips go along the line from the head (the body's back when the head is right over them) to the nearest flat
        // distance that is within the tolerance: the band's near or far edge.
        double const lo = std::sqrt(std::max(0.0, (reach - tolerance) * (reach - tolerance) - height * height));
        double const hi = std::sqrt(std::max(0.0, (reach + tolerance) * (reach + tolerance) - height * height));
        double const target = now > reach ? hi : lo;
        Vec3 const fallback = Normalize(Flat(in.forward, up), {1.0, 0.0, 0.0});
        Vec3 const toward = flat > 1e-6 ? across * (1.0 / flat) : fallback;  // from the hips toward the head, flat
        double const along = flat - (std::isfinite(target) ? target : wanted);
        move = move + toward * along;
        out.flat = std::abs(along);
    }
    out.move = move;
    out.gap = Length(in.goal - (in.bottom + move)) - reach;
    out.ok = true;
    return out;
}

char const* LegShapeName(LegShape shape) {
    switch (shape) {
    case LegShape::Chair: return "chair";
    case LegShape::Folded: return "folded";
    case LegShape::Hanging: return "hanging";
    }
    return "?";
}

LegGoal SeatedLeg(LegInput const& in) {
    LegGoal out;
    if (!Finite(in.hip) || !Finite(in.forward) || !Finite(in.up) || !std::isfinite(in.ankleUp) || !(in.thigh > 1e-6) ||
        !(in.shin > 1e-6)) {
        return out;
    }
    Vec3 const up = Normalize(in.up, {0.0, 0.0, 1.0});
    Vec3 const forward = Normalize(Flat(in.forward, up), {1.0, 0.0, 0.0});
    double const thigh = in.thigh;
    double const shin = in.shin;
    double const length = thigh + shin;
    // How far the ankle's place is below the hip (a hip below it is a hip on the floor).
    double const drop = std::max(0.0, Dot(in.hip, up) - in.ankleUp);
    if (drop >= 0.97 * length) {
        // The floor out of reach: the leg hangs nearly straight, the knee and the foot a little ahead.
        out.shape = LegShape::Hanging;
        double const ahead = 0.2 * shin;
        double const down = std::sqrt(std::max(0.0, (0.95 * length) * (0.95 * length) - ahead * ahead));
        out.ankle = in.hip + forward * ahead - up * down;
        out.knee = in.hip + forward * (0.25 * thigh) - up * (0.97 * thigh);
        out.ok = true;
        return out;
    }
    double const below = drop - shin;  // the knee's drop under the hip with the shin straight down
    if (below >= 0.0) {
        // A chair (a high one tilts the thigh down): the shin straight down from the knee to the ankle on the floor.
        out.shape = LegShape::Chair;
        double const tilt = std::min(below, 0.97 * thigh);
        double const ahead = std::sqrt(std::max(0.0, thigh * thigh - tilt * tilt));
        out.knee = in.hip + forward * ahead - up * tilt;
        double const rest = drop - tilt;  // the shin's own drop (== shin unless the thigh's tilt was capped)
        double const foot = std::sqrt(std::max(0.0, shin * shin - rest * rest));
        out.ankle = out.knee + forward * foot - up * rest;
        out.ok = true;
        return out;
    }
    // A low seat, or the floor: the knee up over the hip, the shin down to the floor, ahead of the knee once the knee can't rise
    // that far (a thigh nearly upright).
    out.shape = LegShape::Folded;
    double const rise = std::min(-below, 0.9 * thigh);
    double const ahead = std::sqrt(std::max(0.0, thigh * thigh - rise * rise));
    out.knee = in.hip + forward * ahead + up * rise;
    double const fall = rise + drop;  // the knee to the ankle's height
    double const foot = std::sqrt(std::max(0.0, shin * shin - fall * fall));
    out.ankle = out.knee + forward * foot - up * fall;
    out.ok = true;
    return out;
}

} // namespace mevr::ik::seated_body
