// SPDX-License-Identifier: MIT
#pragma once
#include "game/Traversal.hpp"

namespace mevr::game::traversal::le3 {
// ME3's double A (the vault, the climb up, the step to the slot, the cue; research/81 section 9.5) and the staged requests under it,
// on or off by default. The owner (2026-11-27): on as ME2's once a run has crossed the 18 vault and climb-up places of ME3's first
// hours; on since lane BETA8's run (research/81 section 9.9). This one constant is the flip (Mod.cpp's gTraversalGestures and this
// module's requests start from it); `mevr traversal gestures off` stays the session's off switch, `[Traversal] commit = 0` the
// shared setting's (measure and cue only, as on ME2), `[Traversal] enabled = 0` stands the module down.
inline constexpr bool kDoubleTapByDefault = true;

// Called through the existing Traversal lifecycle/command surface. Register before engine hooks.
bool TryStartup();
void Tick(Link const&, vr::traversal::Settings const&);
bool Moving();
bool FloorMoving();  // Moving, but not an evade (a roll keeps its floor)
bool Stepping();     // the step to a slot walks Shepard there (ME3 builds only)
std::string StatusJson();
std::string Command(std::string const&, Link const&);
void Shutdown();
} // namespace mevr::game::traversal::le3
