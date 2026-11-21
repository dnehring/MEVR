// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"

#include <limits>

// The scene's hands retargeted onto a body the player's head drives (the owner, 2026-11-20, of ME3's Purgatory drink: "He
// needs to actually move his arms, pick up the drink, and bring it up to his face"; research/le2-conversations-in-world.md
// section 14). A scripted animation leans Shepard's head away from where the player's head is; the head drive
// (vr::conversation_world::StepHeadDrive) brings his head back to the player's eyes, so a hand that the animation brings to
// his animated face would end where that face was, not at his face. Each hand's goal is therefore what the hand is near:
//   - near the animated face (the mouth: the eyes' midpoint `mouthDownUnits` below them), the same offset from the DRIVEN
//     head as the animated hand has from the animated head, in the head bone's frame (the glass reaches the mouth, tilted
//     as authored);
//   - away from it (on the bar, reaching, putting down), the place the animation gives (component space: the glass where
//     it stands), as long as the arm reaches it from the driven shoulder; past the reach, the nearest reachable point on
//     the line toward it;
//   - between, a smooth blend by the animated hand's distance from the animated mouth (`nearUnits` all face, `farUnits`
//     all place), the rotation blended the same way, then held within the arm's reach.
// All positions in one space (component space, the writer's unscaled pose). Engine-agnostic; tested offline
// (tests/SceneHandsTests.cpp).
namespace mevr::ik::scene_hands {

struct Settings {
    double nearUnits = 30.0;       // the animated hand this near the animated mouth (or nearer): the face's goal alone
    double farUnits = 45.0;        // ...this far (or further): the animation's place alone
    double mouthDownUnits = 8.0;   // the mouth below the eyes' midpoint
    // The swing between the two goals takes at least this long (seconds, place to face or back): the animation brings the hand
    // from the bar into the face's zone in about 0.25 s, and the two goals stand up to 0.7 m apart (the animated face was a
    // metre ahead), so by distance alone the glass crossed that in a quarter second (Purgatory, 2026-11-20). 0: no limit.
    double swingSeconds = 0.5;
};

// The mouth in the head bone's own frame (Apply(head, result) is the mouth): the eyes' midpoint `downUnits` along `down`
// (unit, the body's down when measured). Without eyes (`haveEyes` false) the head bone itself.
Vec3 MouthInHead(Transform const& head, Vec3 eyesMid, bool haveEyes, Vec3 down, double downUnits);

// How far toward the face an animated hand `distance` from the animated mouth is: 1 at or under `nearUnits`, 0 at or past
// `farUnits`, linear between. Not finite: 0.
double FaceProgress(double distance, Settings const& settings);
// The weight of a progress (smoothstep: continuous, flat at both ends).
double WeightOf(double progress);
// The face's weight for an animated hand `distance` from the animated mouth: WeightOf(FaceProgress(distance)).
double FaceWeight(double distance, Settings const& settings);
// One step of the progress actually used toward `target` (FaceProgress of this frame), at most `dtS / swingSeconds` of the
// way (Settings::swingSeconds; 0 or a non-finite step: at once). A NaN `current` starts at `target`.
double StepProgress(double current, double target, double dtS, double swingSeconds);

// The point at most `reach` from `shoulder` on the line from it toward `target` (`target` itself when within reach).
// `clamped` (optional) says whether it moved.
Vec3 WithinReach(Vec3 shoulder, Vec3 target, double reach, bool* clamped = nullptr);

struct Inputs {
    Transform animatedHead;  // the head bone as the scene's animation left it
    Transform drivenHead;    // ...where the head drive put it
    Vec3 mouthInHead;        // MouthInHead of the animated head
    Transform animatedHand;  // the hand bone as the animation left it
    Vec3 shoulder;           // the arm's upper bone where the head drive put it
    double reach = 0.0;      // the arm's length (upper to fore to hand); 0 or not finite: no reach limit
    // The progress toward the face to use (StepProgress over the frames); NaN: FaceProgress of this frame's distance alone.
    double progress = std::numeric_limits<double>::quiet_NaN();
};

struct Result {
    bool ok = false;           // false: something wasn't finite (keep the animation's hand)
    Transform hand;            // the hand's goal (translation and rotation; scale the animated hand's)
    double faceWeight = 0.0;   // 0 the animation's place, 1 the driven face's (the weight used)
    double targetProgress = 0.0;  // FaceProgress of this frame's distance (what `progress` steps toward)
    double progress = 0.0;        // the progress used (Inputs::progress, else targetProgress)
    double fromMouth = 0.0;    // the animated hand from the animated mouth (units)
    double toDrivenMouth = 0.0;  // the goal from the driven mouth (units)
    bool clamped = false;      // the arm's reach held the goal
    double placeShort = 0.0;   // how far the arm's reach left the hand short of the animation's place (units)
    Vec3 animatedMouth;
    Vec3 drivenMouth;
};

Result Retarget(Inputs const& in, Settings const& settings);

} // namespace mevr::ik::scene_hands
