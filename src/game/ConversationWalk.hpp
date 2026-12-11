// SPDX-License-Identifier: MIT
#pragma once

// The walk's guard and its own audit in first-person scenes held in the world, the engine side, one for the three games (lane
// WALK2, 2026-11-30; research/le2-conversations-in-world.md section 23). The rules are the core's (core/vr/WalkGuard: what a step may
// do, unit-tested); this answers what they ask of the level with the engine's own traces, every handle kEveryGame:
//  - the floor under a point: Engine.Actor.Trace straight down, level geometry first, then actors (a lift's floor);
//  - the walls' line: Actor.Trace with actors (a closed door), people (Engine.Pawn) passed; level geometry alone: Actor.FastTrace;
//  - a level trigger's edge: the Engine.Trigger and Engine.TriggerVolume near the circle (a box the leash plus 3 m wide, 400 units
//    up and down), only those an armed Engine.SeqEvent_Touch names as its Originator when the mode is 2 (the script's), each asked
//    Actor.PointCheckComponent with the pawn's cylinder at both ends of the step; gathered per scene at most every 5 s or when the
//    circle moved 3 m.
// Each game's adapter (game/SequelWalk.inc for ME2 and ME3, game/ConversationWalkLe1.inc for ME1) says where the pawn, the drawn
// eyes, the circle and the people are, when the stick walks (cw::DecideWalk) and how a scene is named in its logs. The test switches
// are one set for the three games (one game runs): `mevr convo walkguard [floor|walls|doors|ahead|stepup] on|off`, `mevr convo walktriggers
// all|script|off|auto`. Game thread only; nothing here writes engine memory.

#include "core/vr/WalkGuard.hpp"
#include "ue3/Runtime.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace mevr::game::conversation_walk {

namespace cw = vr::conversation_world;

// The test switches (broken runs and A/Bs; this session only, all on by default).
struct Switches {
    bool guard = true;   // `walkguard on|off`: the whole guard (off: each game's walk before research/97)
    bool floor = true;   // `walkguard floor on|off`: the floor rule (the walk audit's walk-off-ledge broken run)
    bool walls = true;   // `walkguard walls on|off`: the walls' line, both kinds (walk-through-wall)
    bool doors = true;   // `walkguard doors on|off`: the walls' line takes actors (a closed door), or level geometry only
    bool ahead = true;   // `walkguard ahead on|off`: the drop just ahead (lane WALK2's ledge fix; off: the guard before it)
    bool stepUp = true;  // `walkguard stepup on|off`: a rise past 35 units refused (furniture; off: rises judged as drops, 60)
    std::optional<int> triggers;  // `walktriggers all|script|off|auto`: the trigger mode over the game's setting
};
Switches& Test();
// The trigger mode: the test switch, else the game's setting (0 none, 1 every trigger and volume, 2 those the script listens to).
int TriggerMode(int settingMode);

// One step's facts from a game's adapter.
struct Step {
    ue3::Object* tracer = nullptr;      // Shepard's pawn: the traces' actor (its own collision ignored), the triggers' cylinder
    cw::Vec3 anchor;                    // the circle's centre: the triggers are gathered round it
    double reachUnits = 700.0;          // ... this far (the leash plus 3 m)
    std::uint32_t scene = 0;            // the scene the gathered triggers belong to
    int triggerMode = 2;                // TriggerMode(the game's setting)
    bool movesPawn = false;             // the step moves his pawn (a conversation): a trigger's edge refuses it, the audit judges it
    std::optional<cw::Vec3> eyeOffset;  // the drawn eyes from the step's place (flat), when drawn this tick
    bool before = false;                // ME1's walk before the rule (`walkrule old`): the floor of level geometry, no floor refused,
                                        // the walls of level geometry, no drop ahead
    std::string log;                    // the adapter's prefix for the guard's own lines ("conversation world: scene 3:", "convo:")
};

// The guard on one step (`to.z` set to the floor's rise). With the guard off (`walkguard off`) every step walks.
cw::GuardVerdict GuardStep(Step const& step, cw::Vec3 const& from, cw::Vec3& to);

// The walk's own audit (cw::AuditWalkStep): a walked step, and the rest of a stretch where the walk stopped. `trip` logs a rule's first
// trip of the scene the adapter's way (its live audit).
using Trip = std::function<void(char const* rule, std::string const& detail)>;
void AuditStep(cw::WalkStats& w, Step const& step, cw::Vec3 const& from, cw::Vec3 const& to, double atS, Trip const& trip);
void AuditStop(cw::WalkStats& w, Step const& step, double atS, Trip const& trip);

// A refused step into the measures (the first of each kind logged: "<who> the walk stops: <why>").
void NoteRefused(cw::WalkStats& w, cw::GuardVerdict const& verdict, double dt, std::string_view who);
// A held stick into the measures (the first of each hold logged: "<who> the stick is pushed and doesn't walk: <why>").
void NoteHeld(cw::WalkStats& w, cw::WalkHold hold, double dt, std::string_view who);

// How the guard stands, in the scene's walk line: "on", "off", "on, but the floor off".
std::string GuardText();
// The records' `"guard": ..., "guardChecks": {...}` (without braces).
std::string GuardJson(int triggerMode);
// The records' `player.walk` (`ruleOn`: ME1's `rule` field; `circle`: the circle's centre as JSON, or "null").
std::string WalkJson(cw::WalkStats const& w, std::optional<bool> ruleOn, int triggerMode, std::string const& circle, double followedUnits);

// `mevr convo walkguard ...` and `walktriggers ...` (`verb`, the rest in `value`): the shared switches; nullopt for another verb.
// `prefix` starts the answer ("conversation world:", "convo:"); `settingMode` is the game's trigger setting (for the answer).
std::optional<std::string> Console(std::string_view verb, std::string_view value, std::string_view prefix, int settingMode);

// What stands between two places (research/96, start positions against the drawn scene; the walls' line): the first actor or level
// geometry a trace from `from` to `to` meets that is not a pawn (people are walked round; a door, a wall's static mesh, the level's own
// geometry are not), by name, and how far along. Engine.Actor.Trace with bTraceActors, from `tracer` (ignored by its own trace).
struct Blocker {
    std::string name;     // empty: nothing
    double units = -1.0;
};
// `extent` (half sizes): a box swept instead of a line, for "could a person get through": a BlockingVolume stops a pawn's cylinder but
// not a zero-extent line (UE3's defaults), and a doorway's jamb stands within a person's width of the line (research/110: Ashley's
// fallback walk stopped 1.3 m in where the line said clear).
Blocker BlockerBetween(ue3::Object* tracer, ue3::Vector const& from, ue3::Vector const& to,
    std::optional<ue3::Vector> extent = std::nullopt);

// The floor under a point: a trace straight down from 1 m above to 3 m below it, level geometry first, then (`actors`) actors too
// (a lift's floor is an InterpActor). `box`: last, a small box swept down (a floor that blocks only non-zero-extent traces, as the
// pawn's cylinder: ME2's Normandy deck at Samara's, where a line found nothing, lane HEIGHT2). Also the sequels' live audit's
// eye-height rule (research/69 item 50).
std::optional<double> FloorZ(ue3::Object* tracer, cw::Vec3 const& at, bool actors, bool box = false);

// The gathered triggers dropped (a mode changed): gathered again at the next step.
void ForgetTriggers();

// The first trigger whose edge the guard would stop a walk at on the way from `from` to `to` (Shepard's cylinder every 50 units along
// the straight way, the step's trigger mode, gathered round the way itself): a walk-in's mark past one is never reached (Veetor's scene
// at Freedom's Progress, the owner's report of 2026-12-10: the player stopped at the building's line, everyone else inside). None
// with the guard or its triggers off, or for a step that doesn't move the pawn.
std::optional<std::string> GuardedEdgeOnWay(Step const& step, cw::Vec3 const& from, cw::Vec3 const& to);

} // namespace mevr::game::conversation_walk
