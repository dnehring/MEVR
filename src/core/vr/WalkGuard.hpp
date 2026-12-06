// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/ConversationWorld.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// The walk's guard and the walk's own audit in first-person scenes, one for the three games (lane WALK2, 2026-11-30; research/
// le2-conversations-in-world.md section 23). Until then two copies of it stood in the game modules: game/SequelWalk.inc (ME2 and
// ME3, research/97 and research/98 section 10) and game/ConversationWalkLe1.inc (ME1, lane ME1CONT, research/69 item 49). What a
// step may do is decided here, game-independent and unit-tested (tests/WalkGuardTests.cpp), against what the world answers
// (WalkWorld: the engine side is game/ConversationWalk's, Actor.Trace, Actor.FastTrace, Actor.PointCheckComponent); each game's
// adapter only says where the pawn, the eyes, the circle and the people are.
//
// A step from `from` to `to` (a pawn's places, the centre of its cylinder) is refused, in this order:
//  1. no floor under `to` where there is one under `from` (a trace 100 units above to 300 below, level geometry first, then actors:
//     a lift's floor is an InterpActor); a rise or drop past 60 units (ME1's), or a rise past 35 in one step (furniture: UE3's
//     step height, `stepUpUnits`); no floor under `from` either keeps the step's height
//     (ME2's Normandy deck answered no hit anywhere: the walls judge it);
//  2. a wall or a closed door on the line from `from` to 35 units past `to` (actors too, people passed: cw::KeepClear walks round
//     them), or level geometry alone from `from` to `to` (`walkguard doors off`);
//  3. the edge of a level trigger the step would begin or end a touch of, when the step moves his pawn (the trigger mode's list);
//  4. (lane WALK2, the ledge fix) a drop just ahead: along the floor from `to` to 35 units past it, and, where the drawn eyes stand
//     apart from the pawn (ME1 draws them 0.43 m behind it, ME3 0.3 m ahead), from `to` to the eyes after the step and on 35 units
//     past them: a probe with no floor, or a floor more than 60 units below the last walkable one. Before it the guard judged the
//     floor where the step ends only, so a step stopped with the pawn's centre at a ledge's edge and the eyes over the drop (ME1's
//     Wrex at Fist's: +1.16 m in the live audit's eye-height). Eyes already over a drop (the scene put him there, or he leans) are
//     not judged, so no place traps him; the pawn's own lead still is.
// A step any of 1-3 refuses is refused as before for the same reason; 4 only refuses steps 1-3 let through.
namespace mevr::vr::conversation_world {

// ---- What the walk asks the world ---------------------------------------------------------------------------------------------
struct WalkBlocker {
    std::string name;     // empty: nothing on the line
    double units = -1.0;  // how far from the line's start it stands
};
struct WalkTriggerEdge {
    std::string name;
    bool enters = false;  // the step begins its touch (else ends it)
};
class WalkWorld {
public:
    virtual ~WalkWorld() = default;
    // The floor under `at`: a trace straight down from 100 units above it to 300 below; `actors`: level geometry first, then actors.
    virtual std::optional<double> FloorZ(Vec3 const& at, bool actors) = 0;
    // The first thing on the line that is not a pawn (level geometry and actors: a closed door), people passed.
    virtual WalkBlocker BlockerOnLine(Vec3 const& from, Vec3 const& to) = 0;
    // Level geometry only: true when nothing stands on the line.
    virtual bool LevelLineClear(Vec3 const& from, Vec3 const& to) = 0;
    // The first trigger whose touch a pawn's step from `from` to `to` begins or ends: the guard's list (the trigger mode's), or the
    // triggers the level's script listens to (`scriptOnly`: the audit's).
    virtual std::optional<WalkTriggerEdge> TriggerEdge(Vec3 const& from, Vec3 const& to, bool scriptOnly) = 0;
};

// ---- The guard ------------------------------------------------------------------------------------------------------------------
enum class WalkRefusal : std::uint8_t { NoFloor, Ledge, Wall, Trigger, DropAhead };
inline constexpr int kWalkRefusals = 5;
char const* Name(WalkRefusal refusal);

struct GuardRules {
    bool floor = true;               // the floor judged (`walkguard floor`)
    bool floorActors = true;         // the floor's trace takes actors (a lift); ME1's walk before the rule: level geometry only
    bool noFloorKeepsHeight = true;  // no floor under `from` either: the step keeps its height; else refused (ME1's walk before)
    bool walls = true;               // the walls' line (`walkguard walls`)
    bool doors = true;               // ... actors too, 35 units past the step (else level geometry, from start to end)
    bool triggers = false;           // a trigger's edge refuses the step (it moves his pawn, and the trigger mode isn't 0)
    bool dropAhead = true;           // 4. above (`walkguard ahead`)
    double ledgeUnits = 60.0;        // a rise or drop past this is a ledge (ME1's)
    // A rise past this in one step is a ledge too (UE3's pawn MaxStepHeight, 35): a stair's riser (about 20) is walked, a bench's
    // or a kiosk's top is not (ME3's walk lifted Shepard +0.45 and +0.54 m onto Aria's booth, lane HEIGHT2). 60: before the rule.
    double stepUpUnits = 35.0;
    double aheadUnits = 35.0;        // the walls' line and the drop's probe reach this far past the step
    double probeUnits = 25.0;        // the drop's probes stand at most this far apart (a stair's tread)
    double eyesNearUnits = 5.0;      // eyes nearer the pawn than this: the pawn's own lead covers them
    double eyesFarUnits = 80.0;      // ... further: a view walking apart (not the pawn's eyes)
};
struct GuardVerdict {
    std::optional<WalkRefusal> refused;  // nullopt: the step walks
    std::string which;                   // what refused it (a wall's, a trigger's name, "under the step", "under the eyes")
    bool enters = false;                 // a trigger's edge: the step would begin its touch (else end it)
    bool noFloorHere = false;            // the floor's trace found nothing under `from` (the step kept its height)
};
// `to.z` is set to the floor's rise when the floor is judged. `eyeOffset`: the drawn eyes from `from` (flat; nullopt: not drawn).
GuardVerdict GuardStep(WalkWorld& world, GuardRules const& rules, Vec3 const& from, Vec3& to, std::optional<Vec3> const& eyeOffset);

// Along the floor from `a` (whose floor is `level`) to `b`, probed every `probeUnits` or less at `a`'s height: a probe with no floor,
// or one more than `ledgeUnits` below the last walkable floor (one within `ledgeUnits` of the one before it: stairs and a ramp are
// followed, a table's top is passed over). Returns the drop (units; 300 for no floor) or nullopt.
std::optional<double> DropAlong(WalkWorld& world, bool actors, Vec3 const& a, Vec3 const& b, double level, double ledgeUnits,
    double probeUnits);
// ... along a path of segments (`path[0]`'s floor is `level`), the walkable floor carried from one to the next.
std::optional<double> DropAlong(WalkWorld& world, bool actors, std::span<Vec3 const> path, double level, double ledgeUnits,
    double probeUnits);

// The walking rule's clearance at the drawn eyes (they stand apart from his pawn): cw::KeepClear on the step shifted by `eyeOffset`
// (flat), shifted back. No offset, or one past `farUnits` (a view walking apart): the place's own clearance.
ClearStep KeepClearAtEyes(Vec3 const& place, Vec3 const& next, std::optional<Vec3> const& eyeOffset, std::span<Vec3 const> people,
    double clearUnits, double farUnits = 80.0);

// The drawn eyes from a step's place (flat), for the clearance and the guard: this tick's drawn eyes, else (the host's view missing on
// this tick) the held view plus the head's offset from it as last drawn. ME3's host view is missing on alternate ticks: each such step
// was judged at his pawn, 0.33 m behind the eyes, and the walk crept 4 units nearer every other tick (the refugee leader's eyes 0.37-
// 0.45 m from its owner in every guarded play, research/120).
struct DrawnEyesMemo {
    std::optional<Vec3> headFromHeld;  // the drawn eyes from the held view the last tick they were drawn (flat)
};
std::optional<Vec3> EyesFromPlace(std::optional<Vec3> const& drawn, std::optional<Vec3> const& held, Vec3 const& place,
    DrawnEyesMemo& memo);

// The test stick aimed at a world yaw (`mevr convo walk toward <yaw>`, `walk to <x> <y>`): the stick (x right, y forward) that walks
// that way from the head's yaw (cw::StepPlayer: forward (cos, sin) of the head's yaw, right (-sin, cos)).
std::pair<double, double> StickToward(double worldYawDeg, double headYawDeg);

// ---- The walk's own audit (lane RULES1, research/98 section 10) -----------------------------------------------------------------
// The path the stick walked, judged after the fact and apart from the guard's verdict, so a guard that fails (or one of its checks
// switched off) shows: each stretch of 25 units walked (and the rest of one where the walk stops for 0.2 s), traced end to end.
// walk-through-wall: the line through a wall or a closed door; walk-off-ledge: the floor under its end more than 60 units above or
// below the floor under its start, or none there with one here; walk-across-trigger (a step of his pawn): the edge of a trigger the
// level's script listens to; walk-eyes-over-drop (lane WALK2): the drawn eyes at the stretch's end over a floor more than 60 units
// below the pawn's, or over none. A measure only: nothing here changes where he walks.
struct WalkAudit {
    bool have = false;
    Vec3 from;                 // where the stretch being walked began
    Vec3 last;                 // where the last walked step ended
    double units = 0.0;        // walked since `from`
    std::uint64_t lastMs = 0;  // the last walked step
    unsigned stretches = 0;
    double auditedUnits = 0.0;
    unsigned wall = 0;         // stretches through a wall or a closed door
    unsigned ledge = 0;        // ... off a ledge (or up a rise past 60 units)
    unsigned trigger = 0;      // ... across the edge of a trigger the level's script listens to
    unsigned eyesDrop = 0;     // ... ending with the drawn eyes over a drop
    std::string wallBy;
    std::string triggerBy;
    double ledgeUnits = 0.0;     // the largest drop or rise (300: no floor there)
    double eyesDropUnits = 0.0;  // the largest drop under the eyes (300: no floor there)
    double wallAtS = -1.0;
    double ledgeAtS = -1.0;
    double triggerAtS = -1.0;
    double eyesDropAtS = -1.0;
};
// How the guard stood, for the trips' words.
struct AuditNotes {
    std::string guard = "on";  // "on", "off", "on, its walls off", "on, its doors off"
    bool guardOn = true;
    bool floorOn = true;
    bool aheadOn = true;
    int triggerMode = 2;
};
struct AuditTrip {
    char const* rule = "";
    std::string detail;
};
inline constexpr double kWalkAuditUnits = 25.0;
// One judged stretch: counts it, and appends each rule's first trip of the scene to `trips`.
void JudgeWalkStretch(WalkAudit& audit, WalkWorld& world, Vec3 const& from, Vec3 const& to, std::optional<Vec3> const& eyeOffset,
    bool movesPawn, double atS, AuditNotes const& notes, std::vector<AuditTrip>& trips, double ledgeUnits = 60.0,
    double eyesFarUnits = 80.0);
// One walked step into the audit (stretches judged as they fill; a step that doesn't start where the last ended, the scene having
// moved him, starts a new one). `world` is asked only when a stretch is judged.
void AuditWalkStep(WalkAudit& audit, WalkWorld& world, Vec3 const& from, Vec3 const& to, std::optional<Vec3> const& eyeOffset,
    bool movesPawn, std::uint64_t nowMs, double atS, AuditNotes const& notes, std::vector<AuditTrip>& trips);
// The rest of a stretch where the walk stopped (0.2 s without a step).
void AuditWalkStop(WalkAudit& audit, WalkWorld& world, std::optional<Vec3> const& eyeOffset, bool movesPawn, std::uint64_t nowMs,
    double atS, AuditNotes const& notes, std::vector<AuditTrip>& trips);
// The records' `player.walk.audit`.
std::string WalkAuditJson(WalkAudit const& audit);

// ---- The walk's measures ------------------------------------------------------------------------------------------------------
// Where and why the stick didn't walk in a held scene (research/97): the seconds the player pushed the stick (past 0.3) and it
// walked, and the seconds it was held, by cw::WalkHold and by the guard's refusals (the circle, a person, the floor, a ledge, a
// wall, a trigger's edge, a drop just ahead).
struct WalkStats {
    double heldS = 0.0;       // the scene held in the world
    double wheelUpS = 0.0;    // ... with the wheel up
    double stickS = 0.0;      // the stick pushed
    double walkedS = 0.0;     // ... and the player walked
    double holdS[7] = {};     // ... held by cw::WalkHold (index: the enum)
    double leashS = 0.0;      // ... at the circle's edge, no step left
    double peopleS = 0.0;     // ... a person in the way, no step left
    double refusedS[kWalkRefusals] = {};  // ... refused by the guard (index: WalkRefusal)
    double walkedUnits = 0.0;
    double wheelUpWalkedUnits = 0.0;
    unsigned refusals[kWalkRefusals] = {};
    std::string trigger;      // the first trigger whose edge held a step
    bool logged[7] = {};
    int triggers = -1;        // the trigger mode the scene's last tick walked under (-1: no tick yet)
    WalkAudit audit;
};
// "the wheel is up 1.1 s, a wall 0.1 s" (empty: never held).
std::string HeldText(WalkStats const& w);
// "\"the wheel is up\": 1.10, \"a wall\": 0.14" (the records' `player.walk.held`).
std::string HeldJson(WalkStats const& w);
// The scene's walk line: `head` names the scene ("conversation 3", "conversation 1639 (the rule)"), `guard` and `triggers` how the
// guard stood, `followedUnits` the circle's walk-and-talk (none in a moment).
std::string WalkSummary(WalkStats const& w, std::string const& head, std::string const& guard, std::string const& triggers,
    std::optional<double> followedUnits);
// "none", "the script's", "all".
char const* TriggerModeName(int mode);

} // namespace mevr::vr::conversation_world
