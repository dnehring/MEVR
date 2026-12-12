// SPDX-License-Identifier: MIT
// The game's screen-space vignette off in VR (game/GameVignette.hpp).
#include "game/GameVignette.hpp"

#include "core/Log.hpp"
#include "engine/Engine.hpp"
#include "game/ConsoleRequest.hpp"
#include "game/WorldDrawn.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <cstdint>
#include <cstring>
#include <string>

namespace mevr::game::game_vignette {
namespace {

void const* gWorld = nullptr;   // the world watched
float gWorldSeconds = 0.0f;     // game time since it was first seen
int gSent = 0;                  // the `set` lines sent in it
bool gDone = false;             // nothing more to send in it
float gSincePoll = 0.0f;
int gClearedPasses = 0;         // reflection passes that found EnableVignette on in this world

constexpr float kSilentClockSeconds = 10.0f;   // the sequels: a world whose drawn clock stays silent (below)
constexpr int kSilentClockSends = 3;           // at 10, 20 and 30 s
constexpr int kMaxClearLogsPerWorld = 8;

ue3::FieldRef gGamePlayers{"Engine.Engine", "GamePlayers", ue3::kEveryGame};
ue3::FieldRef gDefaultPostProcess{"Engine.Engine", "DefaultPostProcess", ue3::kEveryGame};
ue3::FieldRef gPlayerPostProcess{"Engine.LocalPlayer", "PlayerPostProcess", ue3::kEveryGame};
ue3::FieldRef gPlayerPostProcessChains{"Engine.LocalPlayer", "PlayerPostProcessChains", ue3::kEveryGame};
ue3::FieldRef gChainEffects{"Engine.PostProcessChain", "Effects", ue3::kEveryGame};
ue3::ClassRef gUberEffect{"Engine.SFXUberPostProcessEffect", ue3::kEveryGame};
ue3::FieldRef gEnableVignette{"Engine.SFXUberPostProcessEffect", "EnableVignette", ue3::kEveryGame};

ue3::Object* ReadObjectAt(ue3::Elements const& elements, std::int32_t index) {
    if (elements.stride != static_cast<std::int32_t>(sizeof(ue3::Object*))) return nullptr;
    void const* const slot = elements.At(index);
    if (slot == nullptr) return nullptr;
    ue3::Object* object = nullptr;
    std::memcpy(&object, slot, sizeof(object));
    return object;
}

// Clears EnableVignette on every live SFXUberPostProcessEffect in `chain`; returns how many were turned off.
int ClearChain(ue3::Object* chain, std::string& firstName) {
    if (chain == nullptr || !ue3::runtime::IsAlive(chain)) return 0;
    std::optional<ue3::Elements> const effects = gChainEffects.ElementsOf(chain, 64);
    if (!effects || effects->stride != static_cast<std::int32_t>(sizeof(ue3::Object*))) return 0;
    int cleared = 0;
    for (std::int32_t i = 0; i < effects->count; ++i) {
        ue3::Object* const effect = ReadObjectAt(*effects, i);
        if (effect == nullptr || !ue3::runtime::IsAlive(effect) || !ue3::IsA(effect, gUberEffect)) continue;
        if (gEnableVignette.ReadBool(effect).value_or(false) && gEnableVignette.WriteBool(effect, false)) {
            if (firstName.empty()) firstName = ue3::runtime::FullName(effect);
            ++cleared;
        }
    }
    return cleared;
}

// Direct reflection pass (every tick while in VR): catches post-process chain rebuilds (ME1's TouchPlayerPostProcessChain
// unconditionally ORs EnableVignette back on when assembling PlayerPostProcess, defeating a one-shot `set` at world load).
void ClearActiveChains() {
    if (!ue3::runtime::Up()) return;
    ue3::Object* const engine = ue3::runtime::GameEngine();
    if (engine == nullptr || !ue3::runtime::IsAlive(engine)) return;
    std::string firstName;
    int cleared = 0;
    cleared += ClearChain(gDefaultPostProcess.Read<ue3::Object*>(engine).value_or(nullptr), firstName);
    if (std::optional<ue3::Elements> const players = gGamePlayers.ElementsOf(engine, 16);
        players && players->stride == static_cast<std::int32_t>(sizeof(ue3::Object*))) {
        for (std::int32_t i = 0; i < players->count; ++i) {
            ue3::Object* const player = ReadObjectAt(*players, i);
            if (player == nullptr || !ue3::runtime::IsAlive(player)) continue;
            cleared += ClearChain(gPlayerPostProcess.Read<ue3::Object*>(player).value_or(nullptr), firstName);
            if (std::optional<ue3::Elements> const chains = gPlayerPostProcessChains.ElementsOf(player, 32);
                chains && chains->stride == static_cast<std::int32_t>(sizeof(ue3::Object*))) {
                for (std::int32_t j = 0; j < chains->count; ++j) {
                    cleared += ClearChain(ReadObjectAt(*chains, j), firstName);
                }
            }
        }
    }
    if (cleared <= 0) return;
    ++gClearedPasses;
    if (gClearedPasses <= kMaxClearLogsPerWorld) {
        log::Info("vignette: cleared EnableVignette on {} effect(s) {} ({})", cleared,
            gSent > 0 || gClearedPasses > 1 ? "after post-process chain rebuild" : "in active post-process chains",
            firstName);
    } else if (gClearedPasses == kMaxClearLogsPerWorld + 1) {
        log::Info("vignette: further EnableVignette re-clears in this world will not be logged");
    }
}

} // namespace

void Tick(float deltaSeconds, bool vrOn) {
    gWorldSeconds += deltaSeconds;
    gSincePoll += deltaSeconds;
    if (!vrOn) return;
    void const* const world = engine::World();
    if (world == nullptr) return;
    if (world != gWorld) {
        gWorld = world;
        gWorldSeconds = 0.0f;
        gSent = 0;
        gDone = false;
        gClearedPasses = 0;
    }
    ClearActiveChains();
    if (gSincePoll < 1.0f) return;
    gSincePoll = 0.0f;
    if (gDone) return;
    bool drawn = true;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    // The sequels send no console line behind a loading screen (gotchas/me2-scale-set-during-load). ME1's mod does not tick
    // world_drawn (Mod.cpp), and there the `set` goes once the console answers. ME3's Citadel hub (the citadel-gameplay
    // fixture, 2026-12-08) never moves the player's LastRenderTime, so its drawn clock stays silent: this `set` is a property
    // write, never a `scale set`, so it goes there after 10 s in the world all the same, again at 20 and 30 s for a chain
    // loaded after the first. Its clock also carries the old world's last draw up to 500 ms into a load (ME3, 2026-12-08: sent
    // 1.5 s after the load began, in the new world), so it counts only 2 s into a world.
    drawn = world_drawn::Now() && gWorldSeconds >= 2.0f;
    if (!drawn && gWorldSeconds < kSilentClockSeconds * static_cast<float>(gSent + 1)) return;
#endif
    // `set` writes every live SFXUberPostProcessEffect and the class default, covering unattached chains too. It is not a
    // config property, so nothing is saved. ClearActiveChains() above catches any later chain rebuild in this world.
    std::string output;
    if (!console_request::RunCommand("set SFXUberPostProcessEffect EnableVignette False", &output)) return;  // no console yet
    if (!gSent++) {
        log::Info("vignette: the game's vignette off in this world ({}; VR: a flat-screen effect that darkens each eye by its "
                  "place on the image; research/78 \"A moving head\")",
                  drawn ? "the world drawn" : "10 s in it, its drawn clock silent");
    }
    gDone = drawn || gSent >= kSilentClockSends;
}

void Shutdown() {
    gWorld = nullptr;
    gWorldSeconds = 0.0f;
    gSent = 0;
    gDone = false;
    gSincePoll = 0.0f;
    gClearedPasses = 0;
    gGamePlayers.Reset();
    gDefaultPostProcess.Reset();
    gPlayerPostProcess.Reset();
    gPlayerPostProcessChains.Reset();
    gChainEffects.Reset();
    gUberEffect.Reset();
    gEnableVignette.Reset();
}

} // namespace mevr::game::game_vignette
