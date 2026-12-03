// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/Traversal.hpp"
#include "game/Traversal.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mevr::ue3 {
struct Object;
}

// Climbing a ladder, the one move driver for every game (research/81 sections 3.2-3.4, T57; the owner's decisions of 2026-11-21,
// "All recommendations"). The game's own ladder action runs: its admission, path, collision, triggers and end. What this module
// adds, game-independent but for the adapter below:
//   - the ladder near the player (the adapter's discovery) and its route: the face, the rungs and the rails
//     (vr::traversal::LadderRoute; the face found by one trace, game/WorldTrace);
//   - the hands on it (vr::traversal::ClimbHands): a light tick when a palm comes onto a rung or rail, a firm click when the grip
//     closes there, two short buzzes when the game refuses;
//   - the start: a grip closing on the ladder asks the game (the adapter's commit: ME3's TryUseLadder, which fires the node's
//     Used event and its OnUse checks); the game picks the end, up or down;
//   - the presentation by `[Traversal] climb` (vr::traversal::Climb): dip (the default) to black at once, the pawn's time dilation
//     raised under the black so the game's climb runs fast, back at the other end; ride the game's climb at its pace; paced by
//     the held hand's pull (vr::traversal::ClimbPace); use (nothing of ours: the game's own start);
//   - the rungs and rails as hand-contact capsules (WorldCapsules), so the drawn hands stop on the ladder.
// Logs `traversal climb:`; status in the traversal block's "climb". Game thread.
namespace mevr::game::traversal::climb {

namespace tv = vr::traversal;

// A ladder the game offers near the pawn: the node the pawn would start from and the other end (the game's LadderDest).
struct Ladder {
    std::uintptr_t id = 0;   // the approach node (stable while its level is loaded)
    tv::Vec3 approach{};     // the approach node's place (Unreal units)
    tv::Vec3 exit{};         // the other node's
    std::optional<double> approachFloor;  // the floors under them (the adapter's trace), if found
    std::optional<double> exitFloor;
    std::string name;        // for the log
};

// What the game's own move is doing (the adapter's read of the pawn's current action).
struct Observed {
    bool requested = false;   // our commit is pending (asked, not started yet)
    bool runs = false;        // a ladder action is the pawn's current one
    tv::Kind kind = tv::Kind::None;
    int stage = -1;           // a procedural move's stage (Sync 0, Start 1, Loop 2, End 3), -1 unknown
    bool ended = false;       // the action has ended (its end or an interruption)
    bool interrupted = false;
    bool recovered = false;   // after the end: walking again, no action, movement not ignored
};

// One game's side. Every pointer may be null (then that part stands down).
struct Adapter {
    char const* game = "";
    // The ladder whose approach node is nearest the pawn within `withinUnits` (flat), at the pawn's level; nullopt: none.
    std::optional<Ladder> (*nearest)(tv::Vec3 pawn, double withinUnits) = nullptr;
    // Every ladder the loaded levels have, for the console's list (approach = the node, exit = its other end).
    std::vector<Ladder> (*all)() = nullptr;
    // Why a climb may not start now (a menu, a scene, not walking, another action...); null: it may.
    char const* (*guard)() = nullptr;
    // The game's own start for this ladder: null when dispatched, else why it refused.
    char const* (*commit)(Ladder const& ladder) = nullptr;
    // Our commit started nothing in time: the adapter forgets its pending request.
    void (*cancel)() = nullptr;
    Observed (*observe)() = nullptr;
    // The pawn's place (Unreal units), the tracer for the face trace.
    std::optional<tv::Vec3> (*pawn)() = nullptr;
    ue3::Object* (*tracer)() = nullptr;
    // The pawn's time dilation for the climb (journalled); restore puts the game's own value back.
    bool (*setPace)(double dilation) = nullptr;
    void (*restorePace)() = nullptr;
};

// `[Traversal]`'s climb keys (read with the rest by game/Traversal; the defaults are the owner's decisions).
tv::ClimbSettings ReadSettings();

// Each mod tick, after the game's adapter has observed this tick. Returns the black over both eyes (0..1) and fills `cue` when a
// ladder is within reach (the "Grip ladder" label at its face); the caller sends the cue.
float Tick(Adapter const& adapter, Link const& link, tv::ClimbSettings const& settings, tv::Settings const& vault, tv::Cue& cue);

// A climb of ours is pending or running, or its dip is still on.
bool Active();
// The ladder rule asks the game's own walk-in and sprint-in starts to stand down (D2 (a)): VR on foot with a climb setting other
// than `use`, a ladder near (fresh within 250 ms).
bool RefuseNativeStart();
bool NativeStartRule();   // the same, without the ladder near (the walk-in's skip: TickJumpDown)

// The rungs and rails near the player as hand-contact capsules (world units), for game/HandContact; empty without a ladder.
struct WorldSegment {
    tv::Vec3 a{};
    tv::Vec3 b{};
    bool rail = false;
};
std::vector<WorldSegment> const& WorldSegments();

std::string StatusJson();
// `mevr traversal climb ...`: status | dip|paced|ride|use|ini | ladders | route [withinM] | reach | grab [left|right]
std::string Command(std::string const& args, Adapter const& adapter, Link const& link);
void Shutdown(Adapter const& adapter);

} // namespace mevr::game::traversal::climb
