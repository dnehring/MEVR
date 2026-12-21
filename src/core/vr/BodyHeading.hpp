// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Ik.hpp"
#include "core/vr/Controllers.hpp"

#include <openxr/openxr.h>

// Which way the player's body faces, for what stands in front of the body rather than of the eyes (the owner's tester,
// 2026-12-20: the 3D cinema screen "will sometimes start at the current head position instead of the body position", and the
// dialogue wheel "follows vision": both were placed along the head's heading at the moment they appeared). Tracking space
// (OpenXR LOCAL: meters, -Z forward), yaw in ik::BodyYaw's convention (radians, 0 = -Z, + = turned left), the same as
// overlay::HeadingOf. Engine-agnostic; unit-tested (tests/BodyHeadingTests.cpp).
namespace mevr::vr::body_heading {

// The yaw the body turns toward: the head's, pulled halfway toward the hands when both are tracked, at least 0.15 m out from
// the head and no more than 100 degrees from its heading (game/BodyFollow's rule, which calls this).
double FacingYaw(double headYaw, XrVector3f const& head, controllers::State const& controllers);

// The body's heading over time: FacingYaw through ik::BodyYaw, so a glance doesn't turn it (a 0.6 rad deadzone) and it settles
// under a held look (0.5 rad a second).
class Tracker {
public:
    void Update(XrPosef const& head, controllers::State const& controllers, double dtS);
    void Reset() { valid_ = false; }
    bool Valid() const { return valid_; }
    double Yaw() const { return yaw_.Value(); }

private:
    ik::BodyYaw yaw_;
    bool valid_ = false;
};

// Something placed once in front of the body (the dialogue wheel) stays where it is while the head stays within `moveM` of
// where it was placed and the body's heading within `turnRadians` of the heading it was placed along.
struct Placed {
    XrVector3f head{};
    double yaw = 0.0;
    bool valid = false;
};
bool StillPlaced(Placed const& placed, XrVector3f const& head, double yaw, float moveM = 0.35f, double turnRadians = 0.7854);

} // namespace mevr::vr::body_heading
