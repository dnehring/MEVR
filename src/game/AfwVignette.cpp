// SPDX-License-Identifier: MIT
// ME2's screen-space vignette off under the moving hybrid (game/AfwVignette.hpp).
#include "game/AfwVignette.hpp"

#if defined(MEVR_GAME_LE2) && defined(MEVR_EXPERIMENTAL_AFW)
#include "core/Log.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/Engine.hpp"
#include "engine/SettingsFile.hpp"
#include "game/ConsoleRequest.hpp"
#include "game/WorldDrawn.hpp"

#include <string>

namespace mevr::game::afw_vignette {
namespace {

int gMode = -1;                     // [Stereo] alternateFrameWarp, read once: the renderer reads it at attach
void const* gDoneWorld = nullptr;   // the world the vignette was last turned off in
float gSincePoll = 0.0f;

} // namespace

void Tick(float deltaSeconds) {
    gSincePoll += deltaSeconds;
    if (gSincePoll < 1.0f) return;
    gSincePoll = 0.0f;
    if (gMode < 0) {
        gMode = static_cast<int>(vr::settings_file::Int(L"Stereo", L"alternateFrameWarp", 0, engine::SettingsFile().c_str()));
    }
    if (gMode < 1 || gMode > 5) return;   // every mode warps one eye from another
    void const* const world = engine::World();
    if (world == nullptr || world == gDoneWorld || !world_drawn::Now()) return;
    // `set` writes every live SFXUberPostProcessEffect and the class default, so a chain made later in this world starts
    // without it too. It is not a config property, so nothing is saved. A new world loads its own chain: sent again.
    std::string output;
    if (!console_request::RunCommand("set SFXUberPostProcessEffect EnableVignette False", &output)) return;  // no console yet
    gDoneWorld = world;
    log::Info("afw: the game's vignette off in this world ([Stereo] alternateFrameWarp = {}: screen-space darkening cannot be "
              "warped into the other eye; research/78 \"A moving head\")", gMode);
}

} // namespace mevr::game::afw_vignette
#else
namespace mevr::game::afw_vignette {
void Tick(float) {}
} // namespace mevr::game::afw_vignette
#endif
