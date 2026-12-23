// SPDX-License-Identifier: MIT
#pragma once

#include <string>

namespace mevr::ue3 {
struct Object;
}

// ME3's targeting laser (research/136): the heavy weapon that marks the Reaper for the fleet at the end of Priority: Rannoch
// (BioD_Gth002_310OnFoot; the tower's, BioD_Gth002_210Tower, is the same weapon). While its trigger is held the weapon's own Tick
// traces the middle of the game's view and moves the mark there; the script then asks whether the mark is within 12 m of the
// Reaper's core. The game's view keeps level in VR, so neither the hand nor the head could put the mark on the core.
// - The mark ([TargetLaser] handAim): after that Tick, where the held gun points (game/hand_aim's own line, the sight's with it).
// - A little easier than the flat game ([TargetLaser] easier; the owner, 2026-12-23: "probably make it a little easier for VR"),
//   by the fight's own two numbers: the core's radius (coreScale) and how fast the Reaper's beam turns after Shepard (turnScale).
//   Everything else is the game's: the lock's time, the beam's speed, its instant death, the rounds.
// - It stays in the hand (Is; game/HeavyLoot, game/Holsters): the game marks this one weapon as never tossed (bTossOnWeaponSwitch
//   false) and the mission can't go on without it, so a let-go neither drops it nor puts it on the back, and no slot swaps it.
// ME3 only: the module and its callers are inside MEVR_GAME_LE3. Game thread.
namespace mevr::game::target_laser {

// Each mod tick, after game/hand_aim.
void Tick();

// This weapon is the mission's targeting laser.
bool Is(ue3::Object* weapon);

std::string StatusJson();
void LogStats();
// `mevr laser [status | aim on|off|auto | easier on|off|auto]`.
std::string Command(std::string const& arguments);
void Shutdown();

} // namespace mevr::game::target_laser
