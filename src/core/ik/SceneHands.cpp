// SPDX-License-Identifier: MIT
#include "core/ik/SceneHands.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::ik::scene_hands {
namespace {

bool Finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool Finite(Quat q) {
    return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w);
}

bool Finite(Transform const& t) {
    return Finite(t.translation) && Finite(t.rotation) && std::isfinite(t.scale) && t.scale > 1e-9;
}

// A normalized lerp from `a` (t = 0) to `b` (t = 1), the short way round: continuous in t, enough for a blend of a few
// tens of degrees between two goals of the same hand.
Quat Blend(Quat a, Quat b, double t) {
    a = Normalize(a);
    b = Normalize(b);
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0) {
        b = {-b.x, -b.y, -b.z, -b.w};
    }
    return Normalize(Quat{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t});
}

} // namespace

Vec3 MouthInHead(Transform const& head, Vec3 eyesMid, bool haveEyes, Vec3 down, double downUnits) {
    if (!haveEyes || !Finite(eyesMid) || !Finite(head)) {
        return {};
    }
    Vec3 const d = Finite(down) && Length(down) > 1e-9 ? Normalize(down) : Vec3{0.0, 0.0, -1.0};
    Vec3 const mouth = eyesMid + d * (std::isfinite(downUnits) ? downUnits : 0.0);
    // Into the head bone's frame: undo the translation, the rotation and the scale.
    return Rotate(Conjugate(Normalize(head.rotation)), mouth - head.translation) * (1.0 / head.scale);
}

double FaceProgress(double distance, Settings const& settings) {
    if (!std::isfinite(distance)) {
        return 0.0;
    }
    double const nearU = settings.nearUnits;
    double const farU = std::max(settings.farUnits, nearU + 1e-6);
    if (distance <= nearU) {
        return 1.0;
    }
    if (distance >= farU) {
        return 0.0;
    }
    return (farU - distance) / (farU - nearU);
}

double WeightOf(double progress) {
    double const t = std::isfinite(progress) ? std::clamp(progress, 0.0, 1.0) : 0.0;
    return t * t * (3.0 - 2.0 * t);
}

double FaceWeight(double distance, Settings const& settings) {
    return WeightOf(FaceProgress(distance, settings));
}

double StepProgress(double current, double target, double dtS, double swingSeconds) {
    target = std::isfinite(target) ? std::clamp(target, 0.0, 1.0) : 0.0;
    if (!std::isfinite(current) || !std::isfinite(swingSeconds) || swingSeconds <= 0.0 || !std::isfinite(dtS) || dtS < 0.0) {
        return target;
    }
    double const most = dtS / swingSeconds;
    return current + std::clamp(target - current, -most, most);
}

Vec3 WithinReach(Vec3 shoulder, Vec3 target, double reach, bool* clamped) {
    if (clamped != nullptr) {
        *clamped = false;
    }
    if (!std::isfinite(reach) || reach <= 0.0) {
        return target;
    }
    Vec3 const to = target - shoulder;
    double const length = Length(to);
    if (length <= reach) {
        return target;
    }
    if (clamped != nullptr) {
        *clamped = true;
    }
    return shoulder + to * (reach / length);
}

Result Retarget(Inputs const& in, Settings const& settings) {
    Result out;
    if (!Finite(in.animatedHead) || !Finite(in.drivenHead) || !Finite(in.animatedHand) || !Finite(in.mouthInHead) ||
        !Finite(in.shoulder)) {
        return out;
    }
    out.animatedMouth = Apply(in.animatedHead, in.mouthInHead);
    out.drivenMouth = Apply(in.drivenHead, in.mouthInHead);
    out.fromMouth = Length(in.animatedHand.translation - out.animatedMouth);
    out.targetProgress = FaceProgress(out.fromMouth, settings);
    out.progress = std::isfinite(in.progress) ? std::clamp(in.progress, 0.0, 1.0) : out.targetProgress;
    out.faceWeight = WeightOf(out.progress);

    // The face's goal: the animated hand's place in the animated head's frame, carried to the driven head.
    Transform const face = Compose(Relative(in.animatedHand, in.animatedHead), in.drivenHead);
    // The animation's place, within the arm's reach from the driven shoulder.
    bool placeClamped = false;
    Vec3 const place = WithinReach(in.shoulder, in.animatedHand.translation, in.reach, &placeClamped);

    double const w = out.faceWeight;
    Vec3 const blended = place + (face.translation - place) * w;
    bool finalClamped = false;
    out.hand.translation = WithinReach(in.shoulder, blended, in.reach, &finalClamped);
    out.hand.rotation = Blend(in.animatedHand.rotation, face.rotation, w);
    out.hand.scale = in.animatedHand.scale;
    out.clamped = finalClamped || (placeClamped && w < 1.0);
    out.placeShort = Length(in.animatedHand.translation - place);
    out.toDrivenMouth = Length(out.hand.translation - out.drivenMouth);
    out.ok = Finite(out.hand.translation) && Finite(out.hand.rotation);
    return out;
}

} // namespace mevr::ik::scene_hands
