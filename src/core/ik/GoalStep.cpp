// SPDX-License-Identifier: MIT
#include "core/ik/GoalStep.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::ik {

Step FindStep(StepInput const& in) {
    Step out;
    out.componentMove = Vec3{in.componentNow.m[3][0] - in.componentThen.m[3][0], in.componentNow.m[3][1] - in.componentThen.m[3][1],
        in.componentNow.m[3][2] - in.componentThen.m[3][2]};
    out.anchorMove = in.anchorKnown ? in.anchorNow - in.anchorThen : Vec3{};
    out.componentUnits = Length(out.componentMove);
    out.anchorUnits = Length(out.anchorMove);
    double const units = std::isfinite(in.units) && in.units > 0.0 ? in.units : 1.0;
    out.seen = in.anchorKnown && std::isfinite(out.anchorUnits) && out.anchorUnits > units;
    // Only while the view hangs on the anchor: a held view (a conversation shown in the world, a scripted walk) doesn't go where
    // the bone goes, and an animation's jump of the bone there must not move the hands.
    if (out.seen && in.rule == StepRule::Camera && in.viewOnAnchor) {
        out.toNow = Transform{{}, out.anchorMove, 1.0};
    }
    return out;
}

namespace {

bool FiniteVec(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

Vec3 Origin(Affine const& a) {
    return {a.m[3][0], a.m[3][1], a.m[3][2]};
}

// A rotation's angle times `share`, about the same axis.
Quat Scaled(Quat q, double share) {
    q = Normalize(q);
    if (q.w < 0.0) q = {-q.x, -q.y, -q.z, -q.w};
    double const s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (!(s > 1e-12)) return {};
    double const half = std::atan2(s, q.w) * share;
    double const k = std::sin(half) / s;
    return Normalize({q.x * k, q.y * k, q.z * k, std::cos(half)});
}

} // namespace

std::optional<double> NextYawTurn(double lastTurnDegrees, double remainingDegrees, double share, double remainingBeforeDegrees) {
    if (!std::isfinite(lastTurnDegrees) || !std::isfinite(remainingDegrees)) return std::nullopt;
    // Nothing left after a tick that had some: the turn ended in it (ME3's run: the repeated last partial turn drew the next frame
    // 4-6 cm off).
    if (std::abs(remainingDegrees) < 0.01 && std::isfinite(remainingBeforeDegrees) && std::abs(remainingBeforeDegrees) >= 0.01) return 0.0;
    // Nothing left is otherwise no evidence: ME2's pawn turns with its DesiredRotation kept on its facing (the "facing wanted" +0
    // while it turns), and predicting no turn there drew the strafe's hands 1.8-2.5 cm off; the repeated turn stands then.
    if (std::abs(remainingDegrees) < 0.01 || std::abs(lastTurnDegrees) < 0.01) return std::nullopt;
    double const s = std::isfinite(share) ? std::clamp(share, 0.25, 4.0) : 1.0;
    double const step = (std::min)(std::abs(remainingDegrees), std::abs(lastTurnDegrees) * s);
    return remainingDegrees < 0.0 ? -step : step;
}

double NextTickShare(double lastSeconds, double expectedSeconds) {
    if (!std::isfinite(lastSeconds) || !std::isfinite(expectedSeconds) || !(lastSeconds > 0.0) || !(expectedSeconds > 0.0)) return 1.0;
    return std::clamp(expectedSeconds / lastSeconds, 0.25, 4.0);
}

std::optional<Transform> GoalsInNextFrame(NextFrameInput const& in) {
    // Repeating the last tick. The mesh: its axes turn by T = R R0^-1 again (R the rotation of its LocalToWorld), its origin
    // moves by as much again. The view's head: its place in the mesh's component space, hc = now^-1(h), moves by as much again
    // (dc = hc - before^-1(h0): zero for a view hung on the camera bone, the easing for a floor-locked eye over an eased mesh),
    // so it is drawn at next(hc + dc) whatever the mesh does. Its axes turn by Rv = V V0^-1 again. A goal w = h + p (p in the
    // world, against the view) goes to next(hc + dc) + Rv p; in the next frame's component space, with A the mesh's linear part:
    // g' = hc + dc + (T A)^-1 Rv A (g - hc), a rigid map: the rotation X = R^-1 T^-1 Rv R about hc, then dc. Rotations alike:
    // q' = X q. The mesh's own displacement drops out (the view rides it); only its turn and what moves against it count.
    auto const before = RotationOf(in.componentBefore);
    auto const now = RotationOf(in.componentNow);
    auto const nowInverse = InverseAffine(in.componentNow);
    auto const beforeInverse = InverseAffine(in.componentBefore);
    if (!before || !now || !nowInverse || !beforeInverse) return std::nullopt;
    Vec3 const d = Origin(in.componentNow) - Origin(in.componentBefore);
    Vec3 const dh = in.headNow - in.headBefore;
    Vec3 const hc = TransformPoint(*nowInverse, in.headNow);
    Vec3 dc = hc - TransformPoint(*beforeInverse, in.headBefore);
    if (!FiniteVec(d) || !FiniteVec(dh) || !FiniteVec(hc) || !FiniteVec(dc) || Length(d) > in.maxMove || Length(dh) > in.maxMove ||
        Length(TransformDirection(in.componentNow, dc)) > in.maxMove) {
        return std::nullopt;
    }
    Quat const lastTurn = Normalize(*now * Conjugate(*before));
    Quat const lastViewTurn = Normalize(Normalize(in.viewNow) * Conjugate(Normalize(in.viewBefore)));
    Quat const identity{};
    if (!(AngleBetween(lastTurn, identity) <= in.maxTurnRadians) || !(AngleBetween(lastViewTurn, identity) <= in.maxTurnRadians)) {
        return std::nullopt;
    }
    double const share = std::isfinite(in.scale) ? std::clamp(in.scale, 0.25, 4.0) : 1.0;
    Quat turn = Scaled(lastTurn, share);
    if (in.nextYawRadians && std::isfinite(*in.nextYawRadians) && std::abs(*in.nextYawRadians) <= in.maxTurnRadians) {
        double const half = *in.nextYawRadians / 2.0;
        turn = {0.0, 0.0, std::sin(half), std::cos(half)};
    }
    Quat const viewTurn = Scaled(lastViewTurn, share);
    dc = dc * share;
    Transform out;
    out.rotation = Normalize(Conjugate(turn * *now) * viewTurn * *now);
    out.translation = hc + dc - Rotate(out.rotation, hc);
    out.scale = 1.0;
    if (!FiniteVec(out.translation) || !std::isfinite(out.rotation.w)) return std::nullopt;
    return out;
}

} // namespace mevr::ik
