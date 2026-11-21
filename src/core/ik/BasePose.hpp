// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/ArmPose.hpp"
#include "core/ik/Rigid.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The player's base pose (research/76 sections 3 and 9; the owner's rule of 2026-11-20: in first person, Shepard's authored
// animation never plays on the body the player sees and is). Arm IK and the body follower pose the body from the pose the
// animation composed; with a base they pose it from a still pose that belongs to the player's body instead: each bone's
// transform in its parent's frame, held per skeleton, put over the animated pose before the solvers run. The AnimTree keeps
// ticking underneath (every notify, every root motion), only the drawn pose changes.
//
// Poses are component-space bone transforms indexed like the skeleton, parents before children (UE3's RefSkeleton order).
// Engine-agnostic; tested offline (tests/BasePoseTests.cpp).
namespace mevr::ik::base_pose {

// What a bone is to the base pose. The weights (Weights) are per group.
enum class Group : std::uint8_t {
    None,   // never touched: outside the body (God, Camera and what hangs off them), or a kept bone and below
    Root,   // the body's root bone (LE1's `Root`): its rotation takes the base by the legs' weight, its place stays animated
    Hips,   // between the body's root and the hips (LE1's `Pelvis`) and what hangs off them but the legs
    Legs,   // each hip and everything below it
    Upper,  // the spine, collars, neck, head and face, and everything else of the body above the hips
    Arms,   // each upper arm down to the hand bone
    Grip,   // below the hand bones (the fingers) and the gun's bones wherever they hang (Prop*, LHIK, RHIK)
};
char const* GroupName(Group group);

struct Skeleton {
    std::vector<std::string> names;  // RefSkeleton names (the gun's bones are told by name)
    std::vector<int> parents;        // -1: a root
    int body = -1;                   // the body's root (LE1 `Root`; game/ArmIk's body_follow::Bones::body)
    std::array<std::optional<ArmChain>, 2> arms;  // left, right
    std::array<std::optional<ArmChain>, 2> legs;  // hip, knee, ankle (FindLegChain)
    std::vector<int> keep;           // never written (the camera hook bones), with everything below them
};

// Each bone's group (indexed like the skeleton). Everything outside `body`'s subtree is None. Empty if `body` is invalid or
// the sizes differ.
std::vector<Group> Classify(Skeleton const& skeleton);

// True for the bones the gun hangs on and the hands' helpers: Prop01, Prop02, LHIK, RHIK (case-insensitive).
bool IsGunBone(std::string const& name);

// The base: each bone's transform in its parent's frame (indexed like the skeleton; a bone without a parent unused).
struct Base {
    std::vector<Transform> relative;
    std::vector<char> valid;  // per bone: relative[i] is set
    bool Empty() const { return relative.empty(); }
};

// Each bone's transform in its parent's frame from a pose (`valid` set for every bone with a parent). Empty if the sizes
// differ or a parent doesn't come before its child.
Base Capture(std::span<Transform const> pose, std::span<int const> parents);

// How much of the base each group takes, 0 (the animation's) .. 1 (the base's).
struct Weights {
    double upper = 1.0;  // Upper and Arms
    double legs = 1.0;   // Root's rotation, Hips and Legs; also how far the base's feet are put on the animated floor
    double grip = 1.0;   // Grip
    // How much of the body's root's place in its parent's frame is the base's (0: the animation's, the slide sets it; 1: a seat's
    // frame holds the body where it sat: research/76 section 11).
    double rootPlace = 0.0;
    // The base's lowest bone put on the animated floor (the legs' weight's share of it). False on a seat (research/76 section 12):
    // the hips stay at the seat's height and the legs reach the floor by leg IK (engine/bone_pose Leg::seated).
    bool feetOnFloor = true;
};

struct Result {
    bool ok = false;
    int firstBone = -1;      // the lowest bone index changed (-1: none)
    int bones = 0;           // bones that took some of the base
    double floorShift = 0.0;  // how far the body went along `up` to put the base's lowest bone on the animated floor
};

// The base over `pose` (in place): each grouped bone's transform in its parent's frame blended from the animated one toward
// the base's by its group's weight (translation and scale linear, rotation the shorter way), composed onto its parent as
// posed, parents first; a None bone keeps its animated transform in its parent's frame (so a None bone hanging off a
// grouped one is carried). Root keeps its animated place in its parent's frame. Then, with the legs' weight above 0, the
// whole body's subtree moves along `up` so that its lowest bone is where the animated pose's lowest bone was (the feet on
// the floor the animation stood on), by that weight. Nothing is written (ok false) if the sizes differ.
Result Apply(std::span<Transform> pose, std::span<int const> parents, std::span<Group const> groups, Base const& base, Weights weights,
    Vec3 up = {0.0, 0.0, 1.0});

// A seat's frame (research/76 Q2 (a), sections 11 and 12): the standing base for every bone, but the body's root's place in its
// parent's frame, which is the seat's (a capture of the pose the game sat him in, held still): where and how high the game seats
// him. Never the game's sitting pose: the hips' turn and the legs are the standing base's until the torso turns the body to the
// player and leg IK sits the legs (Leg::seated). Empty if the sizes differ.
Base Seated(Base const& standing, Base const& seat, std::span<Group const> groups);

// Two transforms blended: translation and scale linear, rotation along the shorter arc. `t` is clamped to 0..1.
Transform Blend(Transform const& a, Transform const& b, double t);

// The base's legs while the pawn moves (the owner, 2026-11-21, holding research/76 Q1): one switch for where the legs below the
// hips come from while the stick walks him: the game's cycle (the default), the base's standing legs, or our procedural steps
// (the owner, 2026-11-21: an option to compare; core/ik/Stepping, research/79).
enum class MovingLegs : std::uint8_t {
    Animation,  // the game's locomotion cycle (today's legs; the default)
    Base,       // the base's standing legs sliding with the pawn (Q1 (c))
    Steps,      // the base's legs, each foot planted and stepping by leg IK (core/ik/Stepping, engine/bone_pose Leg::steps)
};
char const* MovingLegsName(MovingLegs legs);

// The legs' weight from the pawn's ground speed (units/s): 1 standing (under `still`), 0 moving (over `moving`), linear between
// (ME1's TrackViewSpeed numbers, 15 and 60). With MovingLegs::Base and Steps always 1 (Steps: the leg IK places the feet).
double LegsWeight(double groundSpeed, MovingLegs moving, double still = 15.0, double movingSpeed = 60.0);

// Eases `current` toward `target` at `perSecond` (NaN current: the target at once).
double StepWeight(double current, double target, double deltaSeconds, double perSecond = 4.0);

// The base read and written as text, one bone per line: `<name> tx ty tz qx qy qz qw s` (bones without a valid entry left
// out). Parse matches by name against `names` and fails (nullopt) unless at least `minFraction` of the bones with a parent
// were found.
std::string Format(Base const& base, std::span<std::string const> names);
std::optional<Base> Parse(std::string const& text, std::span<std::string const> names, std::span<int const> parents,
    double minFraction = 0.9);

} // namespace mevr::ik::base_pose
