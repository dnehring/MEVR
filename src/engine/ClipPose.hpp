// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Clip.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mevr::ue3 {
struct Object;
}

// Our generated clips played on a body (tools/motion/README.md): engine/BonePose's UpdateSkelPose hook calls AfterPose right
// after the engine composed the body's pose (and before the hair stage, which then reacts to it). The clip's mapped bones
// take the clip's local rotations, the root its height and sway; every other bone (face, fingers, twists, hair) keeps the
// game's animation, and the game's bone lengths stay. Matched by bone name per mesh; a body missing a mapped bone is
// refused. Game thread; inside SEH; journalled ("ClipPose.bones"). Every game. Mod side.
namespace mevr::engine::clip_pose {

// From the next pose update on; `rate` 1 is the clip's speed; `startSeconds` into its loop (a switch between runs at the same
// point of the stride: ik::clip::SecondsAtPhase). It blends in over 0.4 s from the clip before on the same body, kept at the
// new clip's gait phase while it fades when both have one, else from the game's pose. Stop: the body is the game's again at
// once; Release: faded back to the game's pose over 0.4 s, then stopped (a Play before then takes over).
void Play(ue3::Object* body, std::shared_ptr<ik::clip::Clip const> clip, double rate, double startSeconds = 0.0);
void Stop();
void Release();
// The playing clip's rate from now on, its time kept (the movement driver's stride matched to the speed).
void SetRate(double rate);
// Scrub and hold: the clip's time set to `seconds` into its loop, and its rate (0 holds that pose).
void Seek(double seconds, double rate);
// A stance under the game's aim (tools/motion/README.md "Aim stances", core/ik/Stance): only the clip's bones named in `play`
// take the clip (empty: all of them), each bone in `keep` keeps the rotation the game composed for it in component space (the
// upper body on the game's aim, the gun where the AI points it), `turnBone` turns `turnDeg` about up (the bladed hips; + to her
// right) and `twistBone` `twistShare` of that, both faded in and out with the clip. With `alignFrom` and `alignTo` (a left and
// a right bone each), the turn is counted from where the clip's `alignFrom` line lies onto the game's `alignTo` line (the hips
// laid on the game's shoulders: its armed poses turn the body toward the aim, away from the pawn's facing). For the clip
// playing and later plays until Stop (or a SetStance({})).
struct Stance {
    std::vector<std::string> play;
    std::vector<std::string> keep;
    std::string turnBone;
    double turnDeg = 0.0;
    std::string twistBone;
    double twistShare = 0.0;
    std::string alignFrom[2];
    std::string alignTo[2];
    // The upper body ours, the gun the game's (core/ik/Stance Grip): `chestBone` turned so the clip's `alignTo` line (the
    // shoulders) lies on the game's, then each arm (shoulder, elbow, wrist bones) reaches the game's hand by two-bone IK, the
    // hands moved with `gripAnchor` (the upper chest).
    std::string chestBone;
    std::string arms[2][3];
    std::string gripAnchor;
};
void SetStance(Stance stance);
// Slow motion for footage (`mevr anim slowmo`): the clip's step time multiplied by `scale`.
void SetTimeScale(double scale);
bool Wants(ue3::Object const* component);
void AfterPose(ue3::Object* component, float deltaTime);

struct Stats {
    ue3::Object* body = nullptr;
    std::string clip;
    double seconds = 0.0;
    std::uint64_t calls = 0;
    std::uint64_t written = 0;
    char const* lastReject = nullptr;
    int mappedFound = 0;
    bool broken = false;
    bool releasing = false;
    double rate = 1.0;
    double turnDeg = 0.0;  // a stance's hips turned this frame (its alignment and bladed turn, weighted)
    double chestTurnDeg = 0.0;  // ...and its chest laid on the game's shoulders
    double gripMiss = 0.0;      // the worst distance a hand fell short of the game's gun (game units)
    ik::Vec3 rootBefore;   // the Root bone in component space as the engine posed it, last call
    ik::Vec3 rootAfter;    // ...and as the clip set it
    ik::Vec3 pelvisBefore; // the clip's first mapped bone (Pelvis) as the engine posed it
};
Stats GetStats();

} // namespace mevr::engine::clip_pose
