// SPDX-License-Identifier: MIT
// The game's screen-space vignette off in VR (game/GameVignette.hpp).
#include "game/GameVignette.hpp"

#include "core/Log.hpp"
#include "engine/Engine.hpp"
#include "game/ConsoleRequest.hpp"
#include "game/WorldDrawn.hpp"

#include <string>

namespace mevr::game::game_vignette {
namespace {

void const* gWorld = nullptr;   // the world watched
float gWorldSeconds = 0.0f;     // game time since it was first seen
int gSent = 0;                  // the `set` lines sent in it
bool gDone = false;             // nothing more to send in it
float gSincePoll = 0.0f;

constexpr float kSilentClockSeconds = 10.0f;   // the sequels: a world whose drawn clock stays silent (below)
constexpr int kSilentClockSends = 3;           // at 10, 20 and 30 s

} // namespace

void Tick(float deltaSeconds, bool vrOn) {
    gWorldSeconds += deltaSeconds;
    gSincePoll += deltaSeconds;
    if (gSincePoll < 1.0f) return;
    gSincePoll = 0.0f;
    if (!vrOn) return;
    void const* const world = engine::World();
    if (world == nullptr) return;
    if (world != gWorld) {
        gWorld = world;
        gWorldSeconds = 0.0f;
        gSent = 0;
        gDone = false;
    }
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
    // `set` writes every live SFXUberPostProcessEffect and the class default, so a chain made later in this world starts
    // without it too. It is not a config property, so nothing is saved. A new world loads its own chain: sent again.
    std::string output;
    if (!console_request::RunCommand("set SFXUberPostProcessEffect EnableVignette False", &output)) return;  // no console yet
    if (!gSent++) {
        log::Info("vignette: the game's vignette off in this world ({}; VR: a flat-screen effect that darkens each eye by its "
                  "place on the image; research/78 \"A moving head\")",
                  drawn ? "the world drawn" : "10 s in it, its drawn clock silent");
    }
    gDone = drawn || gSent >= kSilentClockSends;
}

} // namespace mevr::game::game_vignette
