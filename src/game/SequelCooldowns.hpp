// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

namespace mevr::ue3 {
struct Object;
}

// Individual power cooldowns on ME2 and ME3, as ME1 has them (research/107; docs/trilogy-plan.md T44; the owner, 2026-12-02:
// "fully adopt the idea of individual cooldowns like Mass Effect 1 has", Shepard only: the squad keeps the game's shared
// cooldown). Casting one power starts only that power's recharge, its own length as the game computes it; the others stay
// ready. The game stays the authority (docs/trilogy-plan.md rule 18): no cooldown value is written, only the per-power bit the
// game itself uses to choose between its shared and its per-power path.
//   ME2: SFXPower.UsesSharedCooldown is cleared on every power instance of the player's SFXPowerManager (each tick: a load or an
//        evolution makes new ones with the class default); the game's natives then route each power's cooldown to its own
//        BioPower timer, which the engine already ticks. Turned off, the bits are set back.
//   ME3: SFXPowerManager.SetSharedCooldown, the one script function that copies the cast power's length into every shared power,
//        is bracketed (a CallFunction scoped handler, game/ZoomedShots' pattern): for the call only, the other powers' bits are
//        cleared, so the game's own loop writes the calling power alone; a reset (SetSharedCooldown(0.0): Throw's evolution, the
//        Sentinel passive) is made again with every bit as the game has it, except the caller's own refund (ResetPowerCooldown).
//        Every other reader of the bit (Cloak's break on a cast, Adrenaline Rush, the squad's AI, the HUD) sees the game's own.
// [PowerWheel] individualCooldowns = 1 (default; LE1 ignores it: its cooldowns are individual by nature). Game thread only.
namespace mevr::game::sequel_cooldowns {

// LE3: resolves the names and registers the bracket (before the CallFunction hook goes in); LE2: resolves the names. False on
// ME1, before the layer is up, or when a name is missing (logged once: the powers keep their shared cooldown).
bool TryStartup();
// [PowerWheel] individualCooldowns, from game/PowerWheel's settings read (once a second).
void Configure(bool individual);
// Each tick (game/PowerWheel's tick), with the player's BioPawn or null: LE2 clears the bits of new instances, or sets them back
// when turned off; LE3 nothing (the bracket acts inside the game's call).
void Tick(ue3::Object* playerPawn);
// The player's powers recharge on their own now (the setting or `mevr cooldowns on|off`, and the game's names found; on ME3 the
// CallFunction hook in): game/PowerWheel's wrist ring and "ready again" go per gesture then.
bool Individual();
// ME3: the bracket needs the CallFunction hook (the mod installs it when this says so).
bool WantsScriptHook();
// `mevr cooldowns [status|on|off|auto]`: status per player power (its bit, remaining and total; ME2 also its BioPower's timer and
// the manager's shared one; ME3 the bracket's counts and last caller); on and off override the setting for the session.
std::string Console(std::string_view args);
// The mod unloads (game thread): ME2's cleared bits set back unless the process is exiting.
void Shutdown(bool exiting);

} // namespace mevr::game::sequel_cooldowns
