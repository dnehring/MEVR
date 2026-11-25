// SPDX-License-Identifier: MIT
#include "core/ik/HandleHold.hpp"

#include "core/ik/HandFrame.hpp"
#include "core/ik/TwoHand.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::ik::handle_hold {

Vec3 FistInHand(Vec3 knuckleInHand, Vec3 palmNormalInHand) {
    return knuckleInHand * kFistAlongKnuckle + palmNormalInHand * (Length(knuckleInHand) * kFistPalmward);
}

Vec3 WristForFist(Vec3 handle, Quat handBone, Vec3 fistInHand) {
    return handle - Rotate(handBone, fistInHand);
}

Quat HandBoneOnAxis(Quat handBone, Quat anatomyInHand, Vec3 axis) {
    // HandFromGrip(grip, trim, anatomy) = grip * trim * anatomyInGrip * conj(anatomy): the drawn grip (grip * trim) is the hand bone
    // times anatomy times conj(anatomyInGrip).
    Quat const anatomyInGrip = FromAxes({1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, {0.0, -1.0, 0.0});
    Quat const drawn = Normalize(handBone * anatomyInHand * Conjugate(anatomyInGrip));
    return HandFromGrip(AlignGripToAxis(drawn, axis), Quat{}, anatomyInHand);
}

Pose Mix(Pose const& free, Pose const& held, double weight) {
    double const w = std::isfinite(weight) ? std::clamp(weight, 0.0, 1.0) : 0.0;
    if (w <= 0.0) return free;
    if (w >= 1.0) return held;
    return {free.wrist + (held.wrist - free.wrist) * w, Slerp(free.rotation, held.rotation, w)};
}

double Blend::Step(double deltaSeconds, bool holding, BlendSettings const& settings) {
    double const dt = std::isfinite(deltaSeconds) ? std::clamp(deltaSeconds, 0.0, 0.25) : 0.0;
    double const span = holding ? settings.inS : settings.outS;
    if (!(span > 1e-4)) {
        clock_ = holding ? 1.0 : 0.0;
    } else {
        clock_ = std::clamp(clock_ + (holding ? dt : -dt) / span, 0.0, 1.0);
    }
    return Weight();
}

double Blend::Weight() const {
    double const t = clock_;
    return t * t * (3.0 - 2.0 * t);
}

} // namespace mevr::ik::handle_hold
