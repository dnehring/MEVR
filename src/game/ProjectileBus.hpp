// SPDX-License-Identifier: MIT
#pragma once

#include "ue3/Types.hpp"

#include <cstdint>

// Shared game-thread projectile lifecycle bus (LE2 BioActivePower.SpawnProjectile +
// SFXProjectile_Power.Explode; LE3 SFXPowerCustomAction.ReleaseProjectilePower +
// SFXProjectile_PowerCustomAction.Explode). Owns the ProcessEvent + CallFunction post-handlers
// once and fans out spawned / exploded events to listeners (PowerArc, PowerVfxBolt), avoiding
// duplicate hook registrations and duplicate player-distance computations.
namespace mevr::game::projectile_bus {

using SpawnListener = void (*)(ue3::Object* projectile, double distanceMeters);
using ExplodeListener = void (*)(ue3::Object* projectile);

// Installs the ProcessEvent + CallFunction post-handlers once (idempotent). Returns true if spawn hook installed.
bool TryStartup();
bool Hooked();
char const* SpawnFunctionPath();
char const* ExplodeFunctionPath();
bool ExplodeHooked();

void AddSpawnListener(SpawnListener listener);
void AddExplodeListener(ExplodeListener listener);
void Shutdown();

} // namespace mevr::game::projectile_bus
