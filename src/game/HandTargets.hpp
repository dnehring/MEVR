// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"
#include "engine/XrToUnreal.hpp"

#include <array>
#include <optional>

// Where Shepard's hands (and head) should be: the one place that knows the hand source, so
// swapping it (e.g. for Halcyon's renderer, which owns the camera) touches only this file. Arm IK
// (game/arm_ik) turns these into bone targets.
namespace mevr::game::hand_targets {

enum class Source {
    None,         // nothing to follow: the animation keeps the arms
    Controllers,  // tracked motion controllers
    DesktopTest,  // no headset: arm IK holds the right hand in front of the chest (no positions here)
    HeadOnly,     // fresh first-person head frame, presentation-only torso; no hand targets
};

struct Hand {
    bool valid = false;
    engine::UnrealVector position;  // world, Unreal units: where the hand bone (wrist joint) goes
    bool hasRotation = false;
    ik::Quat rotation;  // world, UE3 axes: the controller's grip orientation
    bool hasAim = false;
    ik::Quat aim;  // world, UE3 axes: the controller's aim orientation (X = where it points, Z = its up)
};

// How tracking space is placed on the body this tick.
enum class Anchor {
    None,
    View,      // first person: the view's own frame (the controllers where the player sees them)
    HeadBone,  // third person: tracking space's origin at Shepard's animated head bone
    Origin,    // no head bone: the origin where the view puts it
};

struct Targets {
    Source source = Source::None;
    std::array<Hand, 2> hands;  // 0 left, 1 right
    // Controllers/HeadOnly: the frame used, and the headset in it.
    Anchor anchor = Anchor::None;
    engine::TrackingFrame body;
    XrPosef head{};                 // the headset, tracking space
    engine::UnrealVector headWorld;  // the headset (the eyes' midpoint) in the world
    double viewToHeadBone = -1.0;    // units between the view and Shepard's head bone (-1: no bone)
    engine::UnrealVector viewFromHeadBone;  // the view minus Shepard's animated head bone (world)
    // What the first-person test compared (ik::AnchorGap: the horizontal distance when the view's height is the player's).
    double anchorGap = -1.0;
    bool viewHeightIsPlayers = false;
};

// Game thread, once per tick: the motion controllers' grip poses, placed in the world through
// game/view_anchor (whichever renderer draws VR); or DesktopTest while the mod says there's no
// headset.
// - Scale: the view's own units per meter (Halcyon's: 50), or [Hands] trackingScale: the scale at
//   which the player sees the world, so a hand lands where the player sees the controller.
// - First person (the view within about 45 units of Shepard's animated head bone, leaving at 75; with
//   `viewHeightIsPlayers`, horizontally: ik::FirstPersonAnchor): the view's own frame. Third person: tracking space's
//   origin (the head at the start or the
//   last recenter) at `animatedHead`, the head bone as the animation left it (not after our spine
//   writes, which move it), so the hands go around Shepard, not the camera, and leaning moves the
//   view, not the hands. Without a head bone, where the view puts the origin.
// - The wrist sits 7 units behind the grip, along the grip's -Z (in Shepard's units).
// `inView`: the view's own frame whatever the head bone (the Mako's seated driver: the hands where the controllers are).
// HeadOnly is opt-in after the caller's ordinary-gameplay/body-ownership gates.
// It additionally requires a fresh host view and rejects held anchors/third person.
// `viewHeightIsPlayers`: the view's height is the player's own head (game/ArmIk: the host's floor lock, or a crouch on foot
// out of cover), so the vertical gap to the animated head is the player's posture, not a third-person camera: only the
// horizontal distance decides (research/29 "The crouch that went third person").
Targets Current(std::optional<engine::UnrealVector> const& animatedHead, bool inView = false, bool allowHeadOnly = false,
    bool viewHeightIsPlayers = false, std::optional<engine::TrackingFrame> const& fixedView = {});
void ResetTracking(); // discard first-person hysteresis on owner/reference-space changes

// Set by the mod every tick: true while there's no headset to follow (our renderer: no VR session;
// the host's: no headset session seen yet). Arm IK then holds the right hand in front of the chest.
void SetDesktopTest(bool on);
bool DesktopTest();

// A tracking-space orientation as a world rotation (its -Z, +X, +Y become UE's X, Y, Z), as the hands' are.
ik::Quat WorldRotation(engine::TrackingFrame const& frame, XrQuaternionf const& orientation);
// Where a hand bone (the wrist) goes for a grip pose (tracking space): the grip in the world, 7 units back.
engine::UnrealVector WristFromGrip(engine::TrackingFrame const& frame, XrPosef const& grip);

char const* Name(Source source);
char const* Name(Anchor anchor);

} // namespace mevr::game::hand_targets
