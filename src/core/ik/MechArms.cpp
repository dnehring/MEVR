// SPDX-License-Identifier: MIT
#include "core/ik/MechArms.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace mevr::ik::mech_arms {
namespace {

constexpr Vec3 kAhead{1.0, 0.0, 0.0};
constexpr double kNearTarget = 500.0;  // the barrel never crosses its eyes on something closer (units)

bool In(int bone, std::size_t count) { return bone >= 0 && static_cast<std::size_t>(bone) < count; }
Transform const& At(std::span<Transform const> pose, int bone) { return pose[static_cast<std::size_t>(bone)]; }

// `t` moved with a segment turned by `delta` about `from`, now at `to`.
Transform Carried(Transform const& t, Vec3 from, Vec3 to, Quat delta) {
    Transform out = t;
    out.translation = to + Rotate(delta, t.translation - from);
    out.rotation = Normalize(delta * t.rotation);
    return out;
}

// Every bone at or below `root` (parents come before their children).
void MarkBelow(std::span<int const> parents, int root, std::vector<char>& marked) {
    marked.assign(parents.size(), 0);
    marked[static_cast<std::size_t>(root)] = 1;
    for (std::size_t i = static_cast<std::size_t>(root) + 1; i < parents.size(); ++i) {
        int const p = parents[i];
        if (p >= 0 && marked[static_cast<std::size_t>(p)]) marked[i] = 1;
    }
}

bool Finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

}  // namespace

std::optional<Arm> Measure(std::span<Transform const> rest, Bones const& bones) {
    std::size_t const n = rest.size();
    if (!In(bones.chain.upper, n) || !In(bones.chain.fore, n) || !In(bones.chain.hand, n) || !In(bones.tool, n)) return std::nullopt;
    Arm arm;
    arm.bones = bones;
    arm.upper = Length(At(rest, bones.chain.fore).translation - At(rest, bones.chain.upper).translation);
    arm.fore = Length(At(rest, bones.chain.hand).translation - At(rest, bones.chain.fore).translation);
    Vec3 const points = Rotate(At(rest, bones.tool).rotation, bones.axis);
    if (!(arm.upper > 1.0) || !(arm.fore > 1.0) || !(Length(points) > 1e-3)) return std::nullopt;
    Quat const straight = FromTo(Normalize(points), kAhead);
    arm.level = Normalize(straight * At(rest, bones.cannon ? bones.chain.fore : bones.chain.hand).rotation);
    return arm;
}

Vec3 Seat::Step(Vec3 head, double slack) {
    Vec3 const away = head - at_;
    double const length = Length(away);
    if (!have_ || length > 2.0 * slack) {
        at_ = head;
        have_ = true;
    } else if (length > slack) {
        at_ = head - away * (slack / length);
    }
    return at_;
}

Vec3 HandSeen(Vec3 seat, Vec3 hand, double scale, int side, double hull) {
    Vec3 out = (hand - seat) * scale;
    // The cockpit's flank ends about a metre ahead of the seat: the hull's keep-out eases off over the last half of it.
    double const past = std::clamp((out.x - 40.0) / 60.0, 0.0, 1.0);
    double const eased = past * past * (3.0 - 2.0 * past);
    double const outside = side == 0 ? std::min(out.y, -hull) : std::max(out.y, hull);
    out.y = outside + (out.y - outside) * eased;
    return seat + out;
}

Vec3 WithinReach(Vec3 shoulder, Vec3 hand, double reach) {
    Vec3 const out = hand - shoulder;
    double const length = Length(out);
    double const most = reach * 0.985;
    return length > most ? shoulder + out * (most / length) : hand;
}

Vec3 WithinCone(Vec3 direction, double degrees) {
    Vec3 const d = Normalize(direction, kAhead);
    double const most = degrees * std::numbers::pi / 180.0;
    double const angle = std::acos(std::clamp(d.x, -1.0, 1.0));
    if (angle <= most) return d;
    Vec3 const across = Normalize(Vec3{0.0, d.y, d.z}, Vec3{0.0, 0.0, 1.0});
    return kAhead * std::cos(most) + across * std::sin(most);
}

Posed Pose(std::span<Transform> pose, std::span<int const> parents, Arm const& arm, Goal const& goal) {
    Posed out;
    std::size_t const n = pose.size();
    ArmChain const& chain = arm.bones.chain;
    if (parents.size() != n || !In(chain.upper, n) || !In(chain.fore, n) || !In(chain.hand, n) || !In(arm.bones.tool, n) ||
        !Finite(goal.hand)) {
        return out;
    }
    Vec3 const shoulder = At(pose, chain.upper).translation;
    double const outward = arm.bones.side == 0 ? -1.0 : 1.0;
    if (!arm.bones.cannon) {
        ArmGoal to;
        to.wrist = goal.hand;
        to.hasRotation = true;
        to.rotation = Normalize(goal.controller * arm.level);
        to.maxStretch = 1.0;
        to.hasPole = true;
        to.pole = Vec3{-0.45, 0.55 * outward, -0.7};  // the elbow behind, outside and below, as the machine's own
        ArmResult const posed = PoseArm(pose, parents, chain, arm.bones.side, {}, to);
        if (!posed.ok) return out;
        out.elbow = At(pose, chain.fore).translation;
    } else {
        Transform const fore = At(pose, chain.fore);
        Transform const tool = Relative(At(pose, arm.bones.tool), fore);  // the barrel as the game's animation has it on the forearm
        Vec3 const barrel = Normalize(Rotate(tool.rotation, arm.bones.axis));
        Vec3 const muzzle = Apply(tool, arm.bones.muzzle);
        Vec3 const wrist = Relative(At(pose, chain.hand), fore).translation;
        double const upper = Length(fore.translation - shoulder);
        if (!(upper > 1.0)) return out;
        Quat const level = Normalize(goal.controller * arm.level);
        Vec3 aim = Normalize(Rotate(goal.controller, kAhead));
        Quat rotation = level;
        Vec3 elbow = fore.translation;
        // The barrel leaves from beside the eyes: a few rounds settle its line on the target from where the arm then holds it.
        for (int round = 0; round < 4; ++round) {
            rotation = Normalize(FromTo(Normalize(Rotate(level, barrel)), aim) * level);
            Vec3 toElbow = Normalize(goal.hand - Rotate(rotation, wrist) - shoulder, Vec3{0.0, 0.0, -1.0});
            // The upper arm never folds in through the cockpit: outside of the shoulder, or straight beside it.
            if (toElbow.y * outward < 0.0) toElbow = Normalize(Vec3{toElbow.x, 0.0, toElbow.z}, Vec3{0.0, 0.0, -1.0});
            elbow = shoulder + toElbow * upper;
            if (!goal.target) break;
            Vec3 const from = elbow + Rotate(rotation, muzzle);
            Vec3 line = *goal.target - from;
            if (Length(line) < kNearTarget) line = Normalize(Rotate(goal.controller, kAhead)) * kNearTarget;
            aim = Normalize(line);
        }
        rotation = Normalize(FromTo(Normalize(Rotate(rotation, barrel)), aim) * rotation);
        if (!Finite(elbow)) return out;
        Quat const upperTurn = FromTo(Normalize(fore.translation - shoulder), Normalize(elbow - shoulder));
        Quat const foreTurn = Normalize(rotation * Conjugate(fore.rotation));
        std::vector<char> below;
        std::vector<char> upperBelow;
        MarkBelow(parents, chain.fore, below);
        MarkBelow(parents, chain.upper, upperBelow);
        for (std::size_t i = 0; i < n; ++i) {
            if (below[i]) {
                pose[i] = Carried(pose[i], fore.translation, elbow, foreTurn);
            } else if (upperBelow[i]) {
                pose[i] = Carried(pose[i], shoulder, shoulder, upperTurn);
            }
        }
        out.elbow = elbow;
    }
    Transform const& tool = At(pose, arm.bones.tool);
    out.wrist = At(pose, chain.hand).translation;
    out.muzzle = Apply(tool, arm.bones.muzzle);
    out.direction = Normalize(Rotate(tool.rotation, arm.bones.axis));
    out.ok = true;
    return out;
}

void CloseClaw(std::span<Transform> pose, std::span<int const> parents, Arm const& arm, std::span<int const> fingers, double amount,
    double degrees) {
    std::size_t const n = pose.size();
    if (parents.size() != n || !In(arm.bones.chain.hand, n) || !(amount > 0.0)) return;
    Transform const hand = At(pose, arm.bones.chain.hand);
    Vec3 const along = Normalize(Rotate(hand.rotation, arm.bones.axis));
    double const angle = std::min(amount, 1.0) * degrees * std::numbers::pi / 180.0;
    std::vector<char> below;
    for (int finger : fingers) {
        if (!In(finger, n)) continue;
        Transform const base = At(pose, finger);
        Vec3 const from = base.translation - hand.translation;
        Vec3 const off = from - along * Dot(from, along);  // from the claw's middle line to this finger
        if (!(Length(off) > 1e-3)) continue;
        // Turning about off x along takes `off` toward `along`; inward is the other way.
        Vec3 const axis = Normalize(Cross(along, off * -1.0));
        double const s = std::sin(angle / 2.0);
        Quat const turn{axis.x * s, axis.y * s, axis.z * s, std::cos(angle / 2.0)};
        MarkBelow(parents, finger, below);
        for (std::size_t i = 0; i < n; ++i) {
            if (below[i]) pose[i] = Carried(pose[i], base.translation, base.translation, turn);
        }
    }
}

Lag::Sample Lag::Step(Sample const& hand, double deltaSeconds, double timeConstant) {
    if (!have_ || !(deltaSeconds > 0.0) || deltaSeconds > 0.25 || !(timeConstant > 1e-4)) {
        have_ = true;
        last_ = hand;
        return last_;
    }
    double const w = 1.0 - std::exp(-deltaSeconds / timeConstant);
    last_.position = last_.position + (hand.position - last_.position) * w;
    Quat b = hand.rotation;
    Quat const a = last_.rotation;
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0) b = Quat{-b.x, -b.y, -b.z, -b.w};
    last_.rotation = Normalize(Quat{a.x + (b.x - a.x) * w, a.y + (b.y - a.y) * w, a.z + (b.z - a.z) * w, a.w + (b.w - a.w) * w});
    return last_;
}

} // namespace mevr::ik::mech_arms
