// SPDX-License-Identifier: MIT
#include "game/ProjectileBus.hpp"

#include "engine/CallFunction.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace mevr::game::projectile_bus {
namespace {

#if defined(MEVR_GAME_LE2)
ue3::FunctionRef gSpawnFn{"SFXGame.BioActivePower.SpawnProjectile", ue3::kEveryGame};
ue3::FunctionRef gExplodeFn{"SFXGame.SFXProjectile_Power.Explode", ue3::kEveryGame};
#elif defined(MEVR_GAME_LE3)
ue3::FunctionRef gSpawnFn{"SFXGame.SFXPowerCustomAction.ReleaseProjectilePower", ue3::kEveryGame};
ue3::FunctionRef gExplodeFn{"SFXGame.SFXProjectile_PowerCustomAction.Explode", ue3::kEveryGame};
#endif
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
ue3::FieldRef gSpawnReturn{gSpawnFn, "ReturnValue"};
#endif

bool gHooked = false;
bool gExplodeHooked = false;
std::vector<SpawnListener> gSpawnListeners;
std::vector<ExplodeListener> gExplodeListeners;

void DispatchSpawn(ue3::Object* projectile) {
    if (projectile == nullptr || gSpawnListeners.empty()) {
        return;
    }
    ue3::Object* const pawn = player::Pawn(player::Controller());
    auto const at = player::Location(projectile);
    auto const me = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    double distanceM = 1e9;
    if (at && me) {
        double const dx = at->x - me->x, dy = at->y - me->y, dz = at->z - me->z;
        distanceM = std::sqrt(dx * dx + dy * dy + dz * dz) / engine::kUnitsPerMeter;
    }
    for (SpawnListener const fn : gSpawnListeners) {
        fn(projectile, distanceM);
    }
}

void DispatchExplode(ue3::Object* context) {
    if (context == nullptr || gExplodeListeners.empty()) {
        return;
    }
    for (ExplodeListener const fn : gExplodeListeners) {
        fn(context);
    }
}

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
void OnSpawnEvent(ue3::Object*, ue3::Function*, void* parms, void*) {
    ue3::Object** const p = parms != nullptr ? gSpawnReturn.In<ue3::Object*>(parms) : nullptr;
    DispatchSpawn(p != nullptr ? *p : nullptr);
}

void OnSpawnCall(ue3::Object*, ue3::Function*, void* result) {
    DispatchSpawn(result != nullptr ? *static_cast<ue3::Object**>(result) : nullptr);
}

void OnExplodeCall(ue3::Object* context, ue3::Function*, void*) {
    DispatchExplode(context);
}

void OnExplodeEvent(ue3::Object* context, ue3::Function*, void*, void*) {
    DispatchExplode(context);
}
#endif

} // namespace

bool TryStartup() {
    if (gHooked) {
        return true;
    }
    if (!ue3::runtime::Up()) {
        return false;
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    ue3::Function* const spawn = gSpawnFn.Get();
    ue3::Function* const explode = gExplodeFn.Get();
    if (spawn == nullptr) {
        return false;
    }
    engine::process_event::AddPostHandler(spawn, &OnSpawnEvent);
    engine::call_function::AddPostHandler(spawn, &OnSpawnCall);
    if (explode != nullptr) {
        engine::process_event::AddPostHandler(explode, &OnExplodeEvent);
        engine::call_function::AddPostHandler(explode, &OnExplodeCall);
        gExplodeHooked = true;
    }
    gHooked = true;
    return true;
#else
    return false;
#endif
}

bool Hooked() { return gHooked; }
bool ExplodeHooked() { return gExplodeHooked; }

char const* SpawnFunctionPath() {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return gSpawnFn.Path();
#else
    return "";
#endif
}

char const* ExplodeFunctionPath() {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return gExplodeFn.Path();
#else
    return "";
#endif
}

void AddSpawnListener(SpawnListener listener) {
    if (listener == nullptr) return;
    if (std::find(gSpawnListeners.begin(), gSpawnListeners.end(), listener) == gSpawnListeners.end()) {
        gSpawnListeners.push_back(listener);
    }
}

void AddExplodeListener(ExplodeListener listener) {
    if (listener == nullptr) return;
    if (std::find(gExplodeListeners.begin(), gExplodeListeners.end(), listener) == gExplodeListeners.end()) {
        gExplodeListeners.push_back(listener);
    }
}

void Shutdown() {
    gSpawnListeners.clear();
    gExplodeListeners.clear();
    gHooked = false;
    gExplodeHooked = false;
}

} // namespace mevr::game::projectile_bus
