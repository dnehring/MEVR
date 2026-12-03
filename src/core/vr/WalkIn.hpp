// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/ConversationWorld.hpp"

#include <cstdint>
#include <optional>

// Walk-ins (2026-12-03, research/110): a line's gesture whose root starts the body metres off its pawn and walks it back to the
// pawn (the flat game hides the start behind its cut; ME2 945 of them, ME3 1,626, ME1 170 in the census). In the player's place the
// root lock (ik::inertial::StepRootLock) draws the body where it stood, so the legs stepped on the spot (the owner, 2026-12-03:
// "people who'll do the walking animation but stay in place"). The owner's ask: realistic walks, always to where the scene sends the
// person, never somewhere random; "immersion is key". Each walk-in gets one way when it starts, kept to its end:
//   - Carry: the scene sends the person to a mark (the stage's node for it, or a placement withheld) and the walk is about as long as
//     the way there: the pawn travels from where it stands to the mark in step with the walk's progress while the lock pins the body
//     to the pawn (the usual in-place locomotion: the legs step, the pawn moves), turned so the walk lies along the way, and at the end
//     toward the facing the scene gives the mark. Never past a wall or a closed door, never on a way that passes the player.
//   - Authored: no carry, and neither the person nor where the walk starts is in the player's sight: the lock lets go and the walk
//     plays as the game made it (its jump to the start nobody sees).
//   - Stand: anything else: the body stands as it stood until the walk arrives (held; the face keeps the animation's), and is taken
//     over by Authored as soon as the person and the walk's place are both out of sight.
// Game-independent (adapters: game/SequelContinuity.inc for ME2 and ME3, game/ConversationContinuityLe1.inc for ME1; the pose side
// engine/ScenePose); tools/stage-once-plan.py `walkins` is the same rule over the census, offline. Tests: tests/WalkInTests.cpp.
namespace mevr::vr::conversation_world {

enum class LineWalkInWay : std::uint8_t { Carry, Authored, Stand };
enum class LineWalkInWhy : std::uint8_t {
    Mark,          // Carry: a mark the walk's length reaches
    NoMark,        // no mark: the walk ends where the person stands
    Unseen,        // Authored: out of the player's sight
    NotPawn,       // no pawn ours to move (a stunt actor)
    Blocked,       // a wall or a closed door on the way to the mark
    PastPlayer,    // the way to the mark passes the player
    WayShort,      // the way is much shorter than the walk (the legs would outpace the body)
    WayLong,       // ... much longer (the body would outpace the legs)
    NoCarry,       // an adapter that doesn't carry (ME1 for now: its own walk takes the mark after the walk-in)
    Off,           // worldPoseWalkIn isn't `walk`
};
char const* Name(LineWalkInWay way);
char const* Name(LineWalkInWhy why);

struct LineWalkInLimits {
    bool on = true;            // [Cinematics] worldPoseWalkIn = walk
    double markUnits = 50.0;   // a mark nearer than this to where the person stands is no mark (worldRestageKeepM)
    double minRatio = 0.6;     // worldWalkInRatioMin: the way over the walk's length at least this ...
    double maxRatio = 1.6;     // worldWalkInRatioMax: ... and at most this, or the legs and the travel part company
    double minWalkUnits = 40.0;  // a walk shorter than this is a step: stood
    bool authored = true;      // worldWalkInAuthored: a walk out of the player's sight plays as the game made it
    bool carry = true;         // the adapter carries (ME2, ME3); false: a walk-in a carry would take is stood (NoCarry)
};

struct LineWalkInFacts {
    Vec3 standsAt;               // where the pawn stands (the walk as the game made it ends here)
    std::optional<Vec3> mark;    // where the scene sends the person, when that isn't where it stands
    Vec3 walkFrom;               // where the walk starts in the world as the pawn stands now (the pelvis at the lock's start)
    Vec3 walkTo;                 // ... and where it ends (the pelvis's place before the jump: the lock's anchor)
    bool pawn = true;            // a pawn ours to move (SetLocation)
    bool blocked = false;        // a wall or a closed door between where it stands and the mark (the game's trace)
    bool passesPlayer = false;   // the way to the mark passes the player (WalkPassesPlayer)
    bool personSeen = true;      // the person in the player's sight
    bool startSeen = true;       // where the walk starts in the player's sight
};

struct LineWalkInVerdict {
    LineWalkInWay way = LineWalkInWay::Stand;
    LineWalkInWhy why = LineWalkInWhy::NoMark;
    double walkUnits = 0.0;   // the walk's length (flat)
    double wayUnits = 0.0;    // where it stands to the mark (flat; 0 without one)
    double ratio = 0.0;       // the way over the walk (0 without a mark)
    double turnDeg = 0.0;     // Carry: what turns the walk onto the way (degrees, in the yaw's sense: from +X toward +Y)
};
LineWalkInVerdict JudgeLineWalkIn(LineWalkInFacts const& facts, LineWalkInLimits const& limits = {});

// A Stand re-judged each tick: taken over by Authored once the person and where the walk is now are out of sight.
bool StandBecomesAuthored(bool personSeen, bool walkSeen, LineWalkInLimits const& limits = {});

// The walk's progress from how far its pelvis still is from where it ends: 0 at the start (`startUnits` away), 1 there; never back
// (a pause or a step aside keeps it).
double WalkProgress(double startUnits, double nowUnits, double before);

// A carry at progress `p`: where the pawn stands (from -> to, flat and height alike) ...
Vec3 CarryPlace(Vec3 const& from, Vec3 const& to, double p);
// ... and its facing: from `startYaw` turned onto the way (`turnDeg`) over the first 15 % of the walk, then over its last quarter
// to `endYaw` (the facing the scene gives the mark) when there is one. Degrees.
double CarryYaw(double startYaw, double turnDeg, std::optional<double> endYaw, double p);

// The scene's walk-in tally (the end line, the summary; research/110's measures).
struct LineWalkInTally {
    unsigned walks = 0, carried = 0, authored = 0, stood = 0, standToAuthored = 0;
    unsigned noMark = 0, notPawn = 0, blocked = 0, pastPlayer = 0, wayShort = 0, wayLong = 0, noCarry = 0;
    unsigned arrived = 0, cutShort = 0, refused = 0;  // carries: on the mark; ended early (another line's walk, the scene); SetLocation refused
    double carriedUnits = 0.0;     // the carries' ways together
    double maxArrivalUnits = 0.0;  // the farthest a carry ended from its mark
    double minRatio = 0.0, maxRatio = 0.0;  // the carries' way-over-walk extremes (the legs' slip)
    void Count(LineWalkInVerdict const& v);
    void Ended(bool arrivedOnMark, double arrivalUnits);
};

} // namespace mevr::vr::conversation_world
