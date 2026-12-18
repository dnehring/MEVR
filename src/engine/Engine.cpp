// SPDX-License-Identifier: MIT
#include "engine/Engine.hpp"

// Every game: through our reflection layer (research/34; LE2's layout since M1, docs/le2-continuation-plan.md; LE3's since
// L3-1). With the layer off there is no world and no object count: nothing falls back to LExSDKv2 (T04).

#include "core/Log.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <atomic>
#include <optional>

namespace mevr::engine {
namespace {

// The path from the GameEngine to the world, frozen by ResolveWorld (game thread) before anything reads it.
// Guarded by gPathLock so ForgetWorld() cannot zero gPath while an off-thread caller (e.g. BonePose) is reading it.
struct WorldPath {
    ue3::Object* engine = nullptr;
    std::uint32_t gamePlayers = 0;  // Engine.Engine.GamePlayers (TArray<LocalPlayer*>)
    std::uint32_t actor = 0;        // Engine.Player.Actor (the player controller)
    std::uint32_t worldInfo = 0;    // Engine.Actor.WorldInfo
    ue3::Class* world = nullptr;    // Engine.World
};
SRWLOCK gPathLock = SRWLOCK_INIT;
WorldPath gPath;
std::atomic<bool> gResolved{false};
bool gToldMissing = false;

void const* Find(char const** how) {
    if (!gResolved.load(std::memory_order_acquire) || !ue3::runtime::Up()) {
        *how = "not resolved";
        return nullptr;
    }
    WorldPath path{};
    AcquireSRWLockShared(&gPathLock);
    bool const ok = gResolved.load(std::memory_order_relaxed) && gPath.engine != nullptr;
    if (ok) {
        path = gPath;
    }
    ReleaseSRWLockShared(&gPathLock);
    if (!ok) {
        *how = "not resolved";
        return nullptr;
    }
    using ue3::Reflection;
    auto const players = Reflection::Read<ue3::TArray<ue3::Object*>>(path.engine, path.gamePlayers);
    ue3::Object* const player = players.Valid(0) ? players.data[0] : nullptr;
    ue3::Object* const controller = player != nullptr ? Reflection::Read<ue3::Object*>(player, path.actor) : nullptr;
    ue3::Object* const worldInfo = controller != nullptr ? Reflection::Read<ue3::Object*>(controller, path.worldInfo) : nullptr;
    if (worldInfo == nullptr) {
        *how = "no player controller";
        return nullptr;
    }
    // An actor's outer is its level, the level's is the world (GWorld).
    if (ue3::Object* const world = ue3::runtime::Get().OuterOfA(worldInfo, path.world)) {
        *how = "WorldInfo's outer World";
        return world;
    }
    *how = "WorldInfo (no World outer)";
    return worldInfo;
}

} // namespace

bool ResolveWorld() {
    if (gResolved.load(std::memory_order_acquire)) {
        return true;
    }
    if (!ue3::runtime::Up()) {
        return false;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* const engine = ue3::runtime::GameEngine();
    std::optional<ue3::PropertyInfo> const players =
        engine != nullptr ? r.PropertyOf(r.ClassOf(engine), "GamePlayers") : std::nullopt;
    std::optional<ue3::PropertyInfo> const actor = r.PropertyOf(r.FindClass("Engine.Player"), "Actor");
    std::optional<ue3::PropertyInfo> const worldInfo = r.PropertyOf(r.FindClass("Engine.Actor"), "WorldInfo");
    ue3::Class* const world = r.FindClass("Engine.World");
    ue3::runtime::FlushNotes();
    char const* missing = engine == nullptr                                         ? "the GameEngine"
        : !players || players->kind != ue3::Kind::Array                             ? "Engine.GamePlayers"
        : !actor || actor->elementSize != static_cast<std::int32_t>(sizeof(void*))  ? "Engine.Player.Actor"
        : !worldInfo || worldInfo->elementSize != static_cast<std::int32_t>(sizeof(void*)) ? "Engine.Actor.WorldInfo"
        : world == nullptr                                                          ? "Engine.World"
                                                                                    : nullptr;
    if (missing != nullptr) {
        if (!gToldMissing) {
            gToldMissing = true;
            log::Warn("world: {} not found: no world identity (arm IK's writes and the weapon's caches go by the mesh's "
                      "owner and the request's age only)", missing);
        }
        return false;
    }
    AcquireSRWLockExclusive(&gPathLock);
    gPath = {engine, static_cast<std::uint32_t>(players->offset), static_cast<std::uint32_t>(actor->offset),
        static_cast<std::uint32_t>(worldInfo->offset), world};
    gResolved.store(true, std::memory_order_release);
    ReleaseSRWLockExclusive(&gPathLock);
    return true;
}

void ForgetWorld() {
    AcquireSRWLockExclusive(&gPathLock);
    gResolved.store(false, std::memory_order_release);
    gPath = {};
    ReleaseSRWLockExclusive(&gPathLock);
    gToldMissing = false;
}

void const* World() {
    char const* how = nullptr;
    return Find(&how);
}

char const* WorldHow() {
    char const* how = nullptr;
    Find(&how);
    return how;
}

std::int32_t ObjectCount() {
    return ue3::runtime::Up() ? ue3::runtime::Get().ObjectCount() : 0;
}

} // namespace mevr::engine
