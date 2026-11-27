// SPDX-License-Identifier: MIT
#include "core/ik/ForearmTwist.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::ik::forearm_twist {
namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kTwoPi = 2.0 * std::numbers::pi;

bool Finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

Vec3 Off(Vec3 v, Vec3 axis) {
    return v - axis * Dot(v, axis);
}

// The hand's angle on its forearm: its thumb side against the neutral, about the forearm (elbow to wrist). NaN if unmeasurable.
double HandAngle(Arm const& arm, Vec3 neutralInForearm, Vec3 thumbInHand) {
    Vec3 const along = arm.hand.translation - arm.forearm.translation;
    if (!(Length(along) > 1e-6)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    Vec3 const axis = Normalize(along);
    Vec3 const neutral = Rotate(Normalize(arm.forearm.rotation), neutralInForearm);
    Vec3 const thumb = Rotate(Normalize(arm.hand.rotation), thumbInHand);
    return SignedAngleAbout(neutral, thumb, axis);
}

} // namespace

double TwistAngle(Quat q, Vec3 axis) {
    q = Normalize(q);
    if (q.w < 0.0) {
        q = {-q.x, -q.y, -q.z, -q.w};
    }
    double const along = q.x * axis.x + q.y * axis.y + q.z * axis.z;
    double angle = 2.0 * std::atan2(along, q.w);
    if (angle <= -kPi) {
        angle += kTwoPi;
    } else if (angle > kPi) {
        angle -= kTwoPi;
    }
    return angle;
}

double SignedAngleAbout(Vec3 from, Vec3 to, Vec3 axis) {
    Vec3 const a = Off(from, axis);
    Vec3 const b = Off(to, axis);
    double const la = Length(a);
    double const lb = Length(b);
    // Nearly along the axis (under about 3 degrees off it): no direction to speak of.
    if (!(la > 1e-9) || !(lb > 1e-9) || la < 0.05 * Length(from) || lb < 0.05 * Length(to)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return std::atan2(Dot(Cross(a, b), axis), Dot(a, b));
}

double Unwrap(double angle, double previous) {
    if (!std::isfinite(previous) || !std::isfinite(angle)) {
        return angle;
    }
    return angle + kTwoPi * std::round((previous - angle) / kTwoPi);
}

double Share(int k, int count, double nearWrist) {
    if (count <= 0 || k < 0 || k >= count || !std::isfinite(nearWrist)) {
        return 0.0;
    }
    return std::clamp(nearWrist, 0.0, 1.0) * static_cast<double>(k + 1) / static_cast<double>(count);
}

Quat AboutAxis(Vec3 axis, double angle) {
    double const s = std::sin(angle * 0.5);
    return Normalize(Quat{axis.x * s, axis.y * s, axis.z * s, std::cos(angle * 0.5)});
}

std::optional<Vec3> NeutralInForearm(Vec3 shoulder, Transform const& forearm, Vec3 wrist) {
    Vec3 const along = wrist - forearm.translation;
    Vec3 const back = shoulder - forearm.translation;
    if (!(Length(along) > 1e-6) || !(Length(back) > 1e-6)) {
        return std::nullopt;
    }
    Vec3 const axis = Normalize(along);
    Vec3 const toward = Off(back, axis);
    if (!(Length(toward) > kMinBendSine * Length(back))) {
        return std::nullopt;
    }
    return Rotate(Conjugate(Normalize(forearm.rotation)), Normalize(toward));
}

Result Spread(Arm const& animated, Arm const& solved, std::span<Transform> twist, Input const& input,
    std::span<Transform const> animatedTwist) {
    Result result;
    Vec3 const along0 = animated.hand.translation - animated.forearm.translation;
    if (!(Length(along0) > 1e-6) || !(Length(solved.hand.translation - solved.forearm.translation) > 1e-6)) {
        result.why = "the forearm has no length";
        return result;
    }
    Quat const fore0 = Normalize(animated.forearm.rotation);
    Quat const fore1 = Normalize(solved.forearm.rotation);
    Vec3 const local = Rotate(Conjugate(fore0), Normalize(along0));  // the forearm's axis in its bone's axes (carried rigidly)
    // The roll added: the twist about the forearm of the change from the animated hand to the solved one, both in their
    // forearm's axes (swing-twist; a bend of the wrist is swing and adds nothing).
    Quat const rel0 = Conjugate(fore0) * Normalize(animated.hand.rotation);
    Quat const rel1 = Conjugate(fore1) * Normalize(solved.hand.rotation);
    double const principal = TwistAngle(rel1 * Conjugate(rel0), local);
    result.measured = true;
    result.added = Unwrap(principal, input.previous);
    if (std::abs(result.added) > kMaxUnwrapped) {
        result.added = principal;  // wrap back rather than wind on
    }
    // Diagnostics: each hand's angle from the neutral grip (the thumb side against the inside of the elbow's bend).
    if (input.hasThumb && Finite(input.thumbInHand) && Length(input.thumbInHand) > 1e-6) {
        std::optional<Vec3> neutral = NeutralInForearm(solved.shoulder, solved.forearm, solved.hand.translation);
        if (!neutral) {
            neutral = NeutralInForearm(animated.shoulder, animated.forearm, animated.hand.translation);
        }
        if (neutral) {
            Vec3 const thumb = Normalize(input.thumbInHand);
            double const before = HandAngle(animated, *neutral, thumb);
            double const now = HandAngle(solved, *neutral, thumb);
            if (std::isfinite(before) && std::isfinite(now)) {
                result.hasAngles = true;
                result.animated = before;
                result.hand = now;
            }
        }
    }
    int const count = std::clamp(static_cast<int>(twist.size()), 0, kMaxBones);
    result.bones = count;
    {
        result.animatedHandTwist = TwistAngle(Conjugate(fore0) * Normalize(animated.hand.rotation), local);
        for (int k = 0; k < std::min(count, static_cast<int>(animatedTwist.size())); ++k) {
            result.animatedBoneTwist[static_cast<std::size_t>(k)] =
                TwistAngle(Conjugate(fore0) * Normalize(animatedTwist[static_cast<std::size_t>(k)].rotation), local);
        }
    }
    result.atWrist = result.added;
    if (!input.on) {
        result.why = "off";  // measured only ([Hands] forearmTwist = 0): the whole roll at the wrist
        return result;
    }
    if (count == 0) {
        result.why = "no twist bones";
        return result;
    }
    Vec3 const along = solved.hand.translation - solved.forearm.translation;
    if (!(Length(along) > 1e-6)) {
        result.why = "the forearm has no length";
        return result;
    }
    Vec3 const axis = Normalize(along);
    double const spread = std::clamp(result.added, -kMaxSpread, kMaxSpread);
    for (int k = 0; k < count; ++k) {
        double const given = input.shares[static_cast<std::size_t>(k)];
        double const share = std::isfinite(given) ? std::clamp(given, 0.0, 1.0) : Share(k, count, input.nearWrist);
        double const angle = share * spread;
        result.share[static_cast<std::size_t>(k)] = share;
        result.turned[static_cast<std::size_t>(k)] = angle;
        Transform& bone = twist[static_cast<std::size_t>(k)];
        bone.rotation = Normalize(AboutAxis(axis, angle) * Normalize(bone.rotation));
    }
    result.atWrist = result.added - result.turned[static_cast<std::size_t>(count - 1)];
    result.applied = true;
    return result;
}

Bones Ordered(Bones const& bones, std::span<Transform const> pose, Vec3 elbow, Vec3 wrist) {
    struct Placed {
        int index;
        double along;
    };
    std::array<Placed, kMaxBones> placed{};
    int count = 0;
    Vec3 const forearm = wrist - elbow;
    double const length = Length(forearm);
    Vec3 const axis = length > 1e-6 ? forearm * (1.0 / length) : Vec3{};
    int const given = std::clamp(bones.count, 0, kMaxBones);
    for (int k = 0; k < given; ++k) {
        int const index = bones.index[static_cast<std::size_t>(k)];
        if (index < 0 || index >= static_cast<int>(pose.size())) {
            continue;
        }
        placed[static_cast<std::size_t>(count++)] = {index, Dot(pose[static_cast<std::size_t>(index)].translation - elbow, axis)};
    }
    std::stable_sort(placed.begin(), placed.begin() + count, [](Placed const& a, Placed const& b) {
        if (a.along != b.along) {
            return a.along < b.along;
        }
        return a.index < b.index;
    });
    Bones ordered;
    ordered.count = count;
    for (int k = 0; k < count; ++k) {
        ordered.index[static_cast<std::size_t>(k)] = placed[static_cast<std::size_t>(k)].index;
    }
    return ordered;
}

} // namespace mevr::ik::forearm_twist
