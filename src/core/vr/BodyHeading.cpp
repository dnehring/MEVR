// SPDX-License-Identifier: MIT
#include "core/vr/BodyHeading.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::vr::body_heading {
namespace {

constexpr double kHandsYawWeight = 0.5;
constexpr double kHandsMinMeters = 0.15;
constexpr double kHandsMaxRadians = 100.0 * 3.14159265358979 / 180.0;

bool Finite(XrVector3f const& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

double FacingYaw(double headYaw, XrVector3f const& head, controllers::State const& controllers) {
    if (!controllers.active || !controllers.left.gripValid || !controllers.right.gripValid) {
        return headYaw;
    }
    XrVector3f const& l = controllers.left.grip.position;
    XrVector3f const& r = controllers.right.grip.position;
    double const dx = 0.5 * (static_cast<double>(l.x) + r.x) - head.x;
    double const dz = 0.5 * (static_cast<double>(l.z) + r.z) - head.z;
    if (!std::isfinite(dx) || !std::isfinite(dz)) {
        return headYaw;
    }
    double const handsYaw = std::atan2(-dx, -dz);  // 0 = -Z, + = left
    double const apart = std::abs(ik::BlendYaw(0.0, handsYaw - headYaw, 1.0));
    if (std::hypot(dx, dz) >= kHandsMinMeters && apart <= kHandsMaxRadians) {
        return ik::BlendYaw(headYaw, handsYaw, kHandsYawWeight);
    }
    return headYaw;
}

void Tracker::Update(XrPosef const& head, controllers::State const& controllers, double dtS) {
    XrQuaternionf const& q = head.orientation;
    if (!Finite(head.position) || !std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w)) {
        return;
    }
    double const headYaw = ik::YawOf(q.x, q.y, q.z, q.w);
    double const facing = FacingYaw(headYaw, head.position, controllers);
    if (!valid_) {
        yaw_.Reset(facing);
        valid_ = true;
        return;
    }
    yaw_.Update(facing, std::isfinite(dtS) ? std::clamp(dtS, 0.0, 0.25) : 0.0);
}

bool StillPlaced(Placed const& placed, XrVector3f const& head, double yaw, float moveM, double turnRadians) {
    if (!placed.valid || !Finite(head) || !std::isfinite(yaw)) {
        return placed.valid;
    }
    float const dx = head.x - placed.head.x;
    float const dy = head.y - placed.head.y;
    float const dz = head.z - placed.head.z;
    bool const close = std::sqrt(dx * dx + dy * dy + dz * dz) <= moveM;
    bool const facing = std::abs(ik::BlendYaw(0.0, yaw - placed.yaw, 1.0)) <= turnRadians;
    return close && facing;
}

} // namespace mevr::vr::body_heading
