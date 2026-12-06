// SPDX-License-Identifier: MIT
#pragma once

#include "core/Json.hpp"
#include "core/ik/Rigid.hpp"

#include <optional>
#include <string>
#include <vector>

// Our generated animation clips (tools/motion/README.md, the `mevr-clip` format, version 1): loaded once, sampled per
// tick. Game-independent; the engine stage (engine/ClipPose) poses a body with a sample. Only the retarget's mapped bones
// (the clip's `retarget.map`, by name) and the root's position are played; every other bone keeps the game's animation.
namespace mevr::ik::clip {

struct Clip {
    std::string name;
    double fps = 20.0;
    int frames = 0;
    std::vector<std::string> bones;   // the mapped bones' names, in the order of each frame's `locals`
    struct Frame {
        Vec3 root;                     // the Root bone's position in component space, game units
        std::vector<Quat> locals;      // each mapped bone's local rotation (xyzw as the package stores it)
    };
    std::vector<Frame> clip;
    int loopStart = 0;                 // the loop played: [loopStart, loopEnd] frames (the whole clip without one)
    int loopEnd = 0;
    double TravelPerLoop() const;      // horizontal root travel over the loop, game units
    // Which way the loop travels against the body's facing (radians, UE's sense: + to her right; 0 a forward run, pi a
    // backpedal): component space's X is ahead, Y to her right.
    double TravelDirection() const;
    double LoopSeconds() const { return fps > 0.0 ? (loopEnd - loopStart) / fps : 0.0; }
    // A straightened arc (tools/motion generate --curve; the file's loop.turn): the radius the clip was run on, game units,
    // + to her left, - to her right; 0 for a straight clip. The clip itself runs straight; whoever moves the character turns
    // it by YawPerUnit as it goes.
    double turnRadiusUnits = 0.0;
    // Yaw (radians) per game unit run along the arc: UE's yaw turns X toward Y, her right, so a left arc is negative.
    double YawPerUnit() const { return turnRadiusUnits != 0.0 ? -1.0 / turnRadiusUnits : 0.0; }
    // The stride's phase (the file's loop.footfall, tools/motion phase): the loop frame, from its start, where the left foot
    // is mid-stance (-1: not recorded), and the gait cycles the loop holds. Clips with it switch at the same point of the
    // stride (GaitPhase, SecondsAtPhase).
    double leftStanceFrame = -1.0;
    int cycles = 1;
    bool HasPhase() const { return leftStanceFrame >= 0.0; }
};

// The gait phase `seconds` into the loop: 0 at the left foot's mid-stance, 0.5 at the right's, in [0, 1); 0 for a clip
// without a recorded phase.
double GaitPhase(Clip const& clip, double seconds);
// The first time into the loop at that phase (in the loop's first gait cycle).
double SecondsAtPhase(Clip const& clip, double phase);

// From the clip file's JSON. nullopt (and `error`) if it isn't a mevr-clip version 1 or is inconsistent.
std::optional<Clip> Load(json::Value const& file, std::string* error = nullptr);

struct Sample {
    // The root: x, y its offset from the loop's straight line of travel (the sway, the stride's surge; the travel itself is
    // the player's to add), z its height in component space (the bob).
    Vec3 root;
    std::vector<Quat> locals;   // per mapped bone
};
// The pose `seconds` into the loop (looping; rate already applied by the caller), frames slerped.
Sample At(Clip const& clip, double seconds);

} // namespace mevr::ik::clip
