// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/ArmPose.hpp"
#include "core/ik/Ik.hpp"
#include "core/ik/Rigid.hpp"

#include <optional>
#include <span>
#include <vector>

// A machine's two arms on the player's hands (ME3's Atlas, research/135 section 4; the owner, 2026-12-22: the cannon follows the
// right hand and shoots where it points, the claw the left): pure math on one skeleton's component-space pose, +X ahead, +Y right,
// +Z up, in the game's units. The mech's hand is seen from the cockpit where the player's own hand is, only further out (HandSeen),
// as far as the arm goes (WithinReach). A claw arm is a two-bone arm with a free wrist (PoseArm); a cannon arm's forearm IS the gun, so
// the forearm takes the aim's direction exactly and the elbow follows. game/AtlasArms is the user. Tested offline.
namespace mevr::ik::mech_arms {

// Which bones an arm is, and where its tool points: `axis` in the bone `tool`'s own axes (the Atlas's bones run along -Y).
struct Bones {
    ArmChain chain;       // shoulder (upper), elbow (fore), wrist (hand)
    int tool = -1;        // the claw's own hand bone, or the cannon on the forearm
    Vec3 axis{0.0, -1.0, 0.0};
    Vec3 muzzle;          // in the tool bone's axes: where shots leave (a cannon)
    int side = 1;         // 0 left, 1 right
    bool cannon = false;  // the forearm is the gun
};

// What a mesh's rest pose says about an arm.
struct Arm {
    Bones bones;
    double upper = 0.0;  // shoulder to elbow
    double fore = 0.0;   // elbow to wrist
    // The steered bone's rotation (the claw's hand, the cannon's forearm) with the tool straight ahead and the hand level: a
    // controller's rotation times this is the bone's.
    Quat level;
    double Reach() const { return upper + fore; }
};
// Nullopt for bones out of range, an arm without length, or a tool with no direction. `rest` is component space.
std::optional<Arm> Measure(std::span<Transform const> rest, Bones const& bones);

// Where the player sits: the head's place when the ride began (tracking space, metres), so the machine's hands hang from the seat and
// leaning looks round them. A head further than `slack` from it (a recenter, another posture) takes it along.
class Seat {
public:
    Vec3 Step(Vec3 head, double slack = 0.25);
    void Reset() { have_ = false; }

private:
    bool have_ = false;
    Vec3 at_;
};

// The mech's hand for the player's: `scale` times as far from the seat in the same direction, so it is seen where the player feels
// the hand. Beside the cockpit it is kept `hull` units outside of the seat's middle line (an arm hanging down doesn't pass through
// the pilot). Component space, units.
Vec3 HandSeen(Vec3 seat, Vec3 hand, double scale, int side, double hull = 90.0);
// The hand kept within the arm's reach of its shoulder, the same way out (never quite straight: that elbow has no side).
Vec3 WithinReach(Vec3 shoulder, Vec3 hand, double reach);

// A direction held within `degrees` of straight ahead (the machine doesn't shoot backwards through its cockpit).
Vec3 WithinCone(Vec3 direction, double degrees);

struct Goal {
    Vec3 hand;                  // the wrist, component space
    Quat controller;            // the hand's rotation in component space (its +X the way it points)
    std::optional<Vec3> target; // a cannon: the point its barrel looks at, component space; else along the controller
};
struct Posed {
    bool ok = false;
    Vec3 elbow;
    Vec3 wrist;
    Vec3 muzzle;     // a cannon's (the tool bone's origin for a claw)
    Vec3 direction;  // where the tool points now
};
// Writes the arm (and every bone below its shoulder) into `pose`. A cannon's elbow keeps outside of its shoulder's inner side.
Posed Pose(std::span<Transform> pose, std::span<int const> parents, Arm const& arm, Goal const& goal);

// The claw's fingers closed by `amount` (0 as posed, 1 closed by `degrees`): each finger's first bone turned toward the hand's
// middle line about the axis across the claw, everything below it carried.
void CloseClaw(std::span<Transform> pose, std::span<int const> parents, Arm const& arm, std::span<int const> fingers, double amount,
    double degrees = 38.0);

// The weight of the machine: a hand followed with a time constant (seconds; 0 follows at once). A gap over a quarter second, or a
// first sample, starts at the hand.
class Lag {
public:
    struct Sample {
        Vec3 position;
        Quat rotation;
    };
    Sample Step(Sample const& hand, double deltaSeconds, double timeConstant);
    void Reset() { have_ = false; }

private:
    bool have_ = false;
    Sample last_;
};

} // namespace mevr::ik::mech_arms
