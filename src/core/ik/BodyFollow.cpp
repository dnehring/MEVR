// SPDX-License-Identifier: MIT
#include "core/ik/BodyFollow.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace mevr::ik {
namespace {

double Wrap(double a) {
    if (!std::isfinite(a)) {
        return 0.0;
    }
    double r = std::remainder(a, 2.0 * std::numbers::pi);
    if (r <= -std::numbers::pi) r += 2.0 * std::numbers::pi;
    return r;
}

bool Finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

Vec3 HeadPivot(Vec3 eyes, Quat orientation, NeckModel const& neck) {
    // The head's own axes: +Y up, +Z back (OpenXR).
    return eyes + Rotate(Normalize(orientation), Vec3{0.0, -neck.down, neck.back});
}

char const* Name(FollowAnchor anchor) {
    switch (anchor) {
    case FollowAnchor::Start: return "start";
    case FollowAnchor::Recenter: return "recenter";
    case FollowAnchor::Jump: return "tracking jump";
    case FollowAnchor::None: break;
    }
    return "none";
}

FollowState BodyFollow::Update(FollowInput const& in) {
    FollowState out;
    if (!Finite(in.pivot) || !std::isfinite(in.headYaw) || !std::isfinite(in.facingYaw)) {
        return last_;  // nothing new: keep what was there
    }
    double const dt = std::isfinite(in.deltaSeconds) ? std::max(0.0, in.deltaSeconds) : 0.0;
    Vec3 const flat{in.pivot.x, 0.0, in.pivot.z};
    FollowAnchor anchor = FollowAnchor::None;
    if (!active_) {
        anchor = FollowAnchor::Start;
    } else if (in.haveRecenters && haveRecenters_ && in.recenters != recenters_) {
        anchor = FollowAnchor::Recenter;
    } else if (Length(in.pivot - lastPivot_) > settings_.jumpMeters ||
               std::abs(Wrap(in.headYaw - lastHeadYaw_)) > settings_.jumpRadians) {
        anchor = FollowAnchor::Jump;
    }
    if (anchor != FollowAnchor::None) {
        feet_ = flat;
        yaw_.Reset(in.facingYaw);
        active_ = true;
    } else {
        Vec3 const off = flat - feet_;
        double const distance = Length(off);
        double const radius = std::max(0.0, settings_.leanRadius);
        if (distance > radius) {
            feet_ = flat - off * (radius / distance);  // a step: dragged along at the radius
        } else {
            feet_ = feet_ + off * std::clamp(settings_.settlePerSecond * dt, 0.0, 1.0);
        }
        yaw_.Update(in.facingYaw, dt);
    }
    haveRecenters_ = in.haveRecenters;
    recenters_ = in.recenters;
    lastPivot_ = in.pivot;
    lastHeadYaw_ = in.headYaw;
    out.pivot = in.pivot;
    out.feet = {feet_.x, in.pivot.y, feet_.z};
    out.lean = {in.pivot.x - feet_.x, 0.0, in.pivot.z - feet_.z};
    out.yaw = yaw_.Value();
    out.anchored = anchor;
    last_ = out;
    return out;
}

double AnchorGap(AnchorInput const& in) {
    if (!in.haveHead) {
        return -1.0;
    }
    Vec3 const d = in.viewFromHead;
    double const gap = in.playerHeight ? std::hypot(d.x, d.y) : Length(d);
    return std::isfinite(gap) ? gap : -1.0;
}

bool FirstPersonAnchor(bool wasFirstPerson, AnchorInput const& in, AnchorSettings const& settings) {
    double const gap = AnchorGap(in);
    if (gap < 0.0) {
        return false;
    }
    return gap <= (wasFirstPerson ? settings.leaveUnits : settings.enterUnits);
}

double LegsTurn(double facing, double limit) {
    if (!std::isfinite(facing) || !std::isfinite(limit)) {
        return 0.0;
    }
    double const excess = std::abs(facing) - std::max(0.0, limit);
    return excess > 0.0 ? std::copysign(excess, facing) : 0.0;
}

LegsState LegsFollow::Update(LegsInput const& in) {
    if (!std::isfinite(in.facing)) {
        return last_;  // nothing new: keep what was there
    }
    double const dt = std::isfinite(in.deltaSeconds) ? std::max(0.0, in.deltaSeconds) : 0.0;
    double const speed = std::isfinite(in.speed) ? std::max(0.0, in.speed) : 0.0;
    bool const wasMoving = active_ && moving_;
    moving_ = settings_.on && (speed > settings_.moveSpeed || (wasMoving && speed > settings_.stopSpeed));
    double const target = moving_ ? 1.0 : 0.0;
    double const facing = Wrap(in.facing);
    if (!active_) {
        // Starting over: the weight where it belongs, the facing on its short side.
        weight_ = target;
        facing_ = facing;
        active_ = true;
    } else {
        double const step = std::clamp(settings_.blendPerSecond, 0.0, 1e6) * dt;
        weight_ = target > weight_ ? std::min(target, weight_ + step) : std::max(target, weight_ - step);
        // Continuous: the facing goes on from where it was (past 180 degrees on the side it came from) ...
        facing_ += Wrap(facing - facing_);
        // ... until it is the band past it: then the short side again.
        if (std::abs(facing_) > std::numbers::pi + std::max(0.0, settings_.sideBandRadians)) {
            facing_ = Wrap(facing_);
        }
    }
    LegsState out;
    out.moving = moving_;
    out.started = moving_ && !wasMoving;
    out.weight = weight_;
    out.facing = facing_;
    out.legsTurn = LegsTurn(facing_, settings_.twistLimitRadians);
    out.spineFromLegs = facing_ - out.legsTurn;
    last_ = out;
    return out;
}

} // namespace mevr::ik
