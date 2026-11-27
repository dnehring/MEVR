// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "core/ik/ForearmTwist.hpp"
#include "core/ik/Rigid.hpp"

#include <optional>
#include <span>
#include <string>

// Arm IK on a whole skeleton pose: component-space bone transforms indexed like the skeleton,
// parents before children (UE3's RefSkeleton order). The upper arm stays where the animation put
// it; the elbow and wrist move to reach the target; every bone below the upper arm (forearm twist
// bones, the hand, fingers, props on the hand) keeps its transform relative to the arm segment it
// hangs from, except the forearm's twist bones, which take their share of the roll the hand's new rotation adds about the
// forearm (core/ik/ForearmTwist: the candy-wrapper wrist, research/14 "The forearm's twist"). Engine-agnostic; tested offline.
//
// Adapted from Overlord by Aeka0 (https://github.com/Aeka0/Overlord, GPL-3.0),
// src/client/component/vr/gameplay/hands/pose_solver.hpp: the bend-plane arm orientation
// (orient_arm, arm_plane_normal, arm_segment_frame), the swing-transported elbow pole
// (elbow_pole) and the rigid subtree transfer (transformed). See NOTICE.md.
namespace mevr::ik {

// Bone indices of one arm; -1 = not found.
struct ArmChain {
    int upper = -1;  // upper arm: the shoulder joint
    int fore = -1;   // forearm: the elbow joint
    int hand = -1;   // hand: the wrist joint
    // The forearm's twist bones (children of the forearm beside the hand, named twist or roll: ME's <Side>ElbowTwist1/2);
    // none for a leg or a rig without them.
    forearm_twist::Bones foreTwist;
};

// The arm on `side` (0 left, 1 right): the hand by name (HandSide), then its nearest ancestors
// named like a forearm (elbow, forearm, lowerarm) and an upper arm (shoulder, upperarm, arm),
// skipping twist/roll/swivel helpers. Without such names, the nearest non-helper ancestors. The forearm's twist bones: its
// children named twist or roll (not on the other side) that have no children and aren't the hand's ancestors.
// `parents[i]` is bone i's parent (-1 for the root).
std::optional<ArmChain> FindArmChain(std::span<std::string const> names, std::span<int const> parents, int side);

// The leg on `side` as the same three joints (upper = hip, fore = knee, hand = ankle): the ankle by name (ankle, foot),
// then its nearest ancestors named like a knee (knee, calf, shin, lowerleg) and a hip (hip, thigh, upperleg, upleg),
// skipping helpers (LE1: LeftHip-Swivel, LFIK). Without such names, none: a leg is only posed when it's named as one.
std::optional<ArmChain> FindLegChain(std::span<std::string const> names, std::span<int const> parents, int side);

// Body axes in the pose's space (unit, orthogonal).
struct BodyFrame {
    Vec3 forward{1.0, 0.0, 0.0};
    Vec3 right{0.0, 1.0, 0.0};
    Vec3 up{0.0, 0.0, 1.0};
};

// Overlord's limit on how far an arm may stretch to keep the hand on its controller.
inline constexpr double kMaxArmStretch = 1.25;

struct ArmGoal {
    Vec3 wrist;  // where the hand bone goes
    bool hasRotation = false;
    Quat rotation;  // the hand bone's rotation; without one the hand keeps its pose on the forearm
    // Out of reach, both segments may lengthen by up to this factor so the hand still lands on the
    // target (Overlord's max_arm_stretch_ratio, 1.25). 1: no stretch. Clamped to [1, 1.25].
    double maxStretch = 1.0;
    // The direction the middle joint bends toward (its part across the reach is used); else ElbowPoleDirection. A leg's
    // knee (FindLegChain) takes one: forward and up for a seated leg.
    bool hasPole = false;
    Vec3 pole;
    // The forearm's twist (core/ik/ForearmTwist), with a rotation: the roll the hand adds about the forearm spread along the
    // chain's foreTwist bones (twist.on, the default); off, measured only and the twist bones stay with the forearm.
    forearm_twist::Input twist;
};

struct ArmResult {
    bool ok = false;
    char const* error = nullptr;  // why nothing was written
    bool reached = false;         // false: out of reach, the straight arm points at the target
    Vec3 shoulder;
    Vec3 oldElbow;
    Vec3 oldWrist;
    Vec3 newElbow;
    Vec3 newWrist;
    double upperLength = 0.0;
    double lowerLength = 0.0;
    double stretch = 1.0;  // how much the segments were lengthened (1: not at all)
    int bonesWritten = 0;
    forearm_twist::Result twist;  // the forearm's twist (measured only with a rotation and the thumb side)
};

// The direction (unit, perpendicular to `reach`) the elbow bends toward for a reach direction:
// out to the side and down at rest, swung along with the reach.
Vec3 ElbowPoleDirection(Vec3 reach, BodyFrame const& body, int side);

// Transactional: rewrites the arm chain and every bone below the upper arm, or nothing (`error`
// says why). Bone lengths are kept up to `goal.maxStretch`; a target out of reach beyond that gets a
// straight arm pointing at it.
ArmResult PoseArm(std::span<Transform> pose, std::span<int const> parents, ArmChain const& chain, int side,
    BodyFrame const& body, ArmGoal const& goal);

} // namespace mevr::ik
