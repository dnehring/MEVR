// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"

#include <limits>
#include <optional>

// Arm IK's goals across a root-motion step (research/le2-vrik.md "Arm IK across root-motion steps"). The mod computes the
// goals in its tick (after the frame), in the mesh's component space; the next frame's UpdateSkelPose writes them, and only
// then does the game move the actor. ME2's vault composes a pose whose `Camera` bone (and the body with it) is moved back by
// as much as the actor is about to step (1.1-1.5 m), and the actor then steps: the body and the camera stay where they were
// in the world, but goals left in component space rode the step (the arms and the gun drawn 0.4-1.1 m off for a frame, three
// times a vault). Measured on ME2 (2026-11-15): between the goals and the write the component never moved (0.0 units in 3201
// writes); the camera's bone moved 20-113 units in component space at each step, 1-20 units in the frames around them, under
// 1 unit standing. So the goals follow the camera's hook bone (the anchor) from where it stood in the pose they were computed
// from to where it stands in the pose being written, whenever it moved past `units`: past 1 unit every tick of three vaults kept
// both wrists within 0.08 m of the controllers (0.07 standing), past 5 within 0.12, past 20 within 0.21, never 0.70-1.04.
// Engine-agnostic; tested offline.
namespace mevr::ik {

enum class StepRule {
    Off,     // the goals ride the component (as before 2026-11-15)
    Camera,  // the view hangs on the anchor and the anchor moved past `units`: the goals follow its move, staying with the camera
};

struct StepInput {
    StepRule rule = StepRule::Camera;
    double units = 1.0;            // a step: the anchor moved more than this (component units) between the goals and the write
    bool viewOnAnchor = false;     // the view hangs on the anchor (first person on foot, not held): the camera goes where it goes
    bool anchorKnown = false;      // the anchor bone is the same bone in both poses
    Vec3 anchorThen;               // its component-space translation in the goals' pose
    Vec3 anchorNow;                // ...in the pose being written
    Affine componentThen;          // the mesh's LocalToWorld when the goals were computed (diagnostics: how far it moved)
    Affine componentNow;           // ...and at the write
};

struct Step {
    bool seen = false;        // the anchor moved past `units` (whatever the rule and the view)
    double componentUnits = 0.0;
    double anchorUnits = 0.0;
    Vec3 componentMove;       // world
    Vec3 anchorMove;          // component space
    // Component now <- the goals' frame: solve in the goals' frame (each bone composed with the inverse) and compose the written
    // bones with this. Nullopt: write the goals as published (no step, the rule off, the view not on the anchor).
    std::optional<Transform> toNow;
};

Step FindStep(StepInput const& in);

// The goals in the frame the mesh is drawn in (research/84, lane HAND1: the drawn hands' stutter while walking). The goals are
// computed in the mod's tick in the mesh's component space and written by the next frame's pose update, before the game moves
// and turns the actor; the view then follows the actor's move but not its turn (the camera's rotation is the controller's, and
// its place swings with the camera bone about the actor's origin), and not a move the mesh makes on its own (UE3's step-up
// smoothing eases the mesh down while the floor-locked eye stands). Measured on ME1 at 137 fps: a wrist drawn 0.68 cm off its
// controller for every degree the pawn turned in that tick (5.4 cm at a turn's 8 degrees a tick), 1.6-2 cm as a step-up eased;
// 0.00 while walking straight. The fix repeats the last tick: the mesh moves and turns by as much again (as
// ik::stepping::InNextFrame does for the feet) and the view moves and turns by as much again; each goal is put where it stands
// against the predicted view, in the predicted mesh's frame. A constant walk, turn or easing is then drawn exact; what is left
// is the change from one tick to the next (a turn's first and last tick).
struct NextFrameInput {
    Affine componentBefore;  // the mesh's LocalToWorld at the tick before the goals'
    Affine componentNow;     // ...at the goals' tick
    Vec3 headBefore;         // the view's head in the world at both ticks
    Vec3 headNow;
    Quat viewBefore;         // the view's axes (tracking space to world) at both ticks
    Quat viewNow;
    double maxMove = 60.0;          // units a tick (the mesh or the view): past it a teleport or a cut, no prediction
    double maxTurnRadians = 0.35;   // a tick (the mesh or the view; 20 degrees)
    // The next tick's share of the last one's motion: its expected length over the last tick's (a pawn turns and moves at a rate:
    // a 30 ms hitch turned it 8 degrees where the ticks around it turned 2.4, and repeating the hitch's turn drew the next frame
    // 3.5 cm off). Clamped to 0.25..4; 1 repeats the last tick as it was.
    double scale = 1.0;
    // The mesh's turn in the next tick about the world's up (radians, + from X toward Y), when it is known better than the last
    // tick's repeated (NextYawTurn: the pawn turns toward its DesiredRotation and stops there); replaces the repeated turn, unscaled.
    std::optional<double> nextYawRadians;
};

// The pawn's turn in the next tick (degrees), from the last tick's turn and what is left to its DesiredRotation (research/84): a
// pawn turns toward where it wants to face at its rate and stops there, so the tick that ends a turn turns only what is left (ME3's
// run at 600 degrees a second: the repeated 6.6 degrees drew the frame after the turn's end 6 cm off). Turning: the last tick's rate
// times `share`, at most what is left, toward it. Nullopt (the repeated turn) when nothing is left (no evidence: ME2 keeps the
// DesiredRotation on the facing while it turns) or the last tick was still (a turn that begins is not known); nothing left now
// where something was left a tick before (`remainingBeforeDegrees`, NaN unknown): the turn has ended, 0.
std::optional<double> NextYawTurn(double lastTurnDegrees, double remainingDegrees, double share,
    double remainingBeforeDegrees = std::numeric_limits<double>::quiet_NaN());

// The next tick's share of the last tick's motion (NextFrameInput::scale): the expected tick (an average that a hitch moves only a
// little) over the last one. Not finite or not positive: 1.
double NextTickShare(double lastSeconds, double expectedSeconds);

// Component space now -> where a goal riding the view goes in the component space of the frame the mesh is predicted to move to:
// positions through Apply, rotations composed with its rotation (q' = toNext.rotation * q). Nullopt: no prediction (a non-finite
// or non-rigid frame, a move or turn past the limits); the goals as published.
std::optional<Transform> GoalsInNextFrame(NextFrameInput const& in);

} // namespace mevr::ik
