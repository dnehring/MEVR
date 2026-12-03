// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace mevr::ue3 {
struct Object;
}

// ME2's Biotic Charge as the hand casts it (research/86 section 9.10 point 5, research/88 section 14; docs/systems/powers.md).
// The game's own check (SFXPowerScript_BioticCharge.CanStartPower) says a refusal only through Shepard's "no target" line; this
// module says which part of it refused, holds the lock's target as the game's selection while that check runs (inside the
// cast's call, or a moment later), and puts the hit where the dash lands:
//   - the check takes the selection's target, wants it hostile (BioPawn.IsHostile), drawn within the last 0.5 s
//     (Actor.LastRenderTime), chargeable (BioPawn.CanBeBioticCharged) and with a place to land beside it (ValidateTarget's three
//     tries), then a clear line from the camera (CameraCache.POV) to its head or its chest;
//   - the hit: the game moves Shepard at TeleportDelay (0.867 s) and hits at ImpactDelay (1.1 to 1.8 s by distance), when its
//     projectile arrives; [PowerWheel] chargeImpactOnArrival (on by default) moves the hit and the end of the slow motion to
//     just after the move, where our dash lands the view.
// The other games: nothing (ME1 has no Charge; ME3's has its own script, game/Le3Powers).
namespace mevr::game::biotic_charge {

// [PowerWheel] chargeImpactOnArrival (game/PowerWheel's settings).
void Configure(bool impactOnArrival);
// Game thread, each tick: the handlers go on the Charge's functions once its class is in memory (checked each second).
void Tick();
// Around game/PowerWheel's ActivatePower call for a target power: the lock's target, so the Charge's check finds it however late
// it runs (within 1.5 s).
void BeforeCast(ue3::Object* controller, ue3::Object* target);
// After that call: nullopt if the Charge's check didn't run inside it (another power, or it runs later), else its verdict: empty
// when it admitted the cast, else why it refused.
std::optional<std::string> AfterCast();
void LogStats();
// `mevr powerwheel charge [impact on|off]`.
std::string Command(std::string_view args);
void Shutdown();

} // namespace mevr::game::biotic_charge
