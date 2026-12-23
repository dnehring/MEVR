// SPDX-License-Identifier: MIT
#pragma once

#include "ue3/Types.hpp"

#include <optional>

// One shared world trace for every game (research/81 section 3.4): `Engine.Actor.Trace` through ProcessEvent from an actor of
// ours (the player's pawn), with the rules the modules learned one by one. A trace that begins inside a mesh answers its own
// start (STEP2, research/79 section 6.4): that is no hit. Seventeen modules still hold their own copy of the handle and the call;
// new code uses this one, the old copies move here when they are touched. Game thread (it runs UnrealScript's native).
namespace mevr::game::world_trace {

struct Hit {
    ue3::Object* actor = nullptr;  // what was hit (the level's geometry is the WorldInfo)
    ue3::Vector location{};
    ue3::Vector normal{};
};

// The first blocking hit from `from` to `to` (`actors`: actors too, not only the level's geometry). `extent`: a box trace of that
// half size (0: a line). `extraFlags`: Actor.Trace's ExtraTraceFlags (1: as a bullet, a character's own body, not its cylinder). Nullopt: nothing hit, the trace refused, or it began inside something.
std::optional<Hit> Along(ue3::Object* tracer, ue3::Vector from, ue3::Vector to, bool actors = true, ue3::Vector extent = {},
    int extraFlags = 0);

// The floor under `at`: a downward trace from `above` units over it to `below` units under it, a pawn not counted as a floor.
std::optional<double> FloorZ(ue3::Object* tracer, ue3::Vector at, double above = 60.0, double below = 120.0);

// The handles resolved (a ReflectCheck row each: engine/ReflectCheck).
bool Ready();
// Counts since the start: traces asked, hits, traces that began inside something.
struct Stats {
    unsigned traces = 0;
    unsigned hits = 0;
    unsigned inside = 0;
};
Stats Counts();

} // namespace mevr::game::world_trace
