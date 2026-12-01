// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/SquadPowerWheel.hpp"
#include "game/GamepadMapping.hpp"

#include <string>
#include <string_view>

// The squad's power wheel at the right hand, every game (core/vr/SquadPowerWheel; the owner, 2026-12-01). It replaces the game's
// own power wheel on the right stick click (game/Holsters' toggle asks it open and closed): on foot in VR with a squadmate who has
// a power, the click opens it at the right palm, fixed in the room, facing the eyes, and the game pauses as under the game's own
// wheel (game/MenuPause's pause, held for it); the first squadmate's powers down its left side and the second's down its right,
// each named at its top corner (each game's own roster, game/PowerWheel's SquadRoster); the right hand's travel toward a tile,
// or the right stick's direction, lights it, and Shepard's targeting is lent to the lit power (game/PowerWheel's Lend: the left
// hand points, else the gun's target, else the automatic pick; its marker shows the squadmate's power); A orders it at what the
// marker shows (game/SquadOrders' GivePower, each game's own power order), the game runs again and the wheel closes; a refused
// order (cooling down, nothing marked) keeps it open with a red flash and a buzz. The click again, a menu, or leaving foot closes
// it with nothing ordered. While it's open A and the right stick are its own (gamepad::Options::squadPowers), the left-hand power
// wheel, squad placement and Shepard's casts stand down. The host draws it (HostServices v51, setSquadPowerWheel). Game thread.
namespace mevr::game::squad_power_wheel {

struct Link {
    void (*publish)(vr::squad_power_wheel::View const* view) = nullptr;  // v51; null: an older host (the wheel works undrawn)
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;
    bool menuOpen = false;  // our menu or the omni-tool's rail has the hands
};

// Game thread, each tick after the power wheel's (its lent targeting is this tick's).
void Tick(double deltaSeconds, Link const& link);
// The right stick click (game/Holsters, gamepad::PowerHoldFromStickClick's toggle): open it at the next tick (refused there if it
// can't open), or close it with nothing ordered.
void AskOpen();
void AskClose();
// Open now (the left-hand power wheel, placement and Shepard's casts stand down; game/comfort stops turning).
bool IsOpen();
// Neither open nor asked open: the click's toggle may forget its open state (the next click opens again).
bool Idle();
// A and the right stick are the wheel's while it's open (gamepad::Options::squadPowers).
void AdjustPad(gamepad::Options& options);
// `mevr squadpowers [open|close|hand <x> <y>|pick <n>|stick <x> <y>|a|roster|status]`: the wheel without tracked controllers.
std::string Console(std::string_view args);
std::string StatusJson();
void LogStats();
void Shutdown(Link const& link);

}  // namespace mevr::game::squad_power_wheel
