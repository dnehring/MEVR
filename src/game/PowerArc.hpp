// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/PowerArc.hpp"
#include "engine/XrToUnreal.hpp"

#include <string>

namespace mevr::ue3 {
struct Object;
}

// The bolt's way round cover, in the games (research/86 section 10.10; core/vr/PowerArc; the owner, 2026-11-24: "focus on
// automatic"). At each push or biotic gesture that casts an aimed power at a locked (or sought) enemy, game/PowerWheel asks Find
// for the way from the palm to the enemy's chest: the straight line if nothing of the level is in it (one trace), else the
// gentlest clear arc round, over or hooking in behind the cover (Engine.Actor.Trace from the player's pawn, with actors, the
// target not counted, a 12-unit box for the projectile's size). The bolt (game/PowerVfx) draws that way on every game. On ME2
// and ME3 the game's own projectile flies it too: Fly arms this module for the projectile the player's cast spawns next (ME2's
// BioActivePower.SpawnProjectile, ME3's SFXPowerCustomAction.ReleaseProjectilePower, within 4 m of the player and 1.5 s of the
// cast); its own seeking is switched off for its flight (ME2's SFXProjectile_Power_Seeking.AcquiredTarget, ME3's
// SFXProjectile_PowerCustomAction_Seeking.bSeekingEnabled: their Tick would set Velocity toward the target each tick), and each
// tick its Velocity takes it along the arc at its own MaxSpeed (core Steer: from wherever it is, onto the curve, then straight at
// the target's chest past the curve's end), so it touches the enemy and goes off there. At the curve's end a flight that hasn't
// gone off is handed back: a target's gets its seeking back as it was (the game's own arrival), a place's projectile its own
// Explode there. ME1 flies nothing of the game's: the arc is the bolt's only. [PowerWheel] arc (1 by default), arcOver,
// arcMaxBendM. Logs `power arc:` (and each cast's target 1.2 s later); snapshot `"mod"."powerArc"`. Game thread.
namespace mevr::game::power_arc {

struct Plan {
    bool found = false;           // a clear way (straight or round)
    vr::power_arc::Arc arc;       // in world units
    int traces = 0;
    int tried = 0;
    bool gaveUp = false;
    double ms = 0.0;              // the search's time on the game thread
    std::string Describe() const; // "straight", "round to the left (bend 0.32), 14 traces in 0.3 ms", "no clear way (...)"
};

// [PowerWheel] arc* (game/PowerWheel's RefreshSettings).
void Configure(vr::power_arc::Settings const& settings);
vr::power_arc::Settings const& Current();

// The way from `from` to `to` for a cast at `target` (null: a place), traced from `pawn`. `prefer`: the hand's push direction
// (world), the side it leans to tried first.
Plan Find(ue3::Object* pawn, engine::UnrealVector const& from, engine::UnrealVector const& to, ue3::Object* target,
    engine::UnrealVector const& prefer);

// An accepted cast flies `plan` (a curved one: the sequels' projectile is steered; a straight one: nothing to do).
void Fly(Plan const& plan, ue3::Object* target, std::string const& power);

// The last push's seek with nothing locked, as game/PowerWheel logged it (StatusJson's "lastSeek", for the fixtures:
// tools/power-arc-cover.ps1).
void NoteSeek(std::string const& line);

// `mevr powerwheel arc find [maxM]` (tests): points round the player every 15 degrees from 4 m out to maxM, at `from`'s height and
// 0.6 m lower, hidden from `from` and 0.5 m round it (and 0.4 m higher: a head), not buried, a floor below; of those (30 at most) the one with the gentlest way
// round: "find: yaw Y deg, the point (x, y, z) D m out behind cover: <the way>", else what was found.
std::string FindBehindCover(ue3::Object* pawn, engine::UnrealVector const& from, double maxM);

// `mevr powerwheel arc force <left|right|over> <bend> | off` (tests): every way planned is that curve when its pieces are clear,
// even where the straight line is (the steering checked without cover); else the search as usual.
std::string Force(std::string const& side, float bend);

bool TryStartup();      // the sequels' spawn and hit handlers (before the hooks go in)
bool WatchesGame();     // the spawns and hits come through script calls (EnsureCallFunctionHook)
void Tick(double deltaSeconds);
std::string StatusJson();
void LogStats();
void Shutdown();

}  // namespace mevr::game::power_arc
