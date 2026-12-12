// SPDX-License-Identifier: MIT
// The game's depth of field and bloom off in VR (game/LensEffects.hpp).
#include "game/LensEffects.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/Engine.hpp"
#include "engine/SettingsFile.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string>
#include <unordered_map>

namespace mevr::game::lens_effects {
namespace {

ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gDefaults{"Engine.WorldInfo", "DefaultPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gHighest{"Engine.WorldInfo", "HighestPriorityPostProcessVolume", ue3::kEveryGame};
ue3::FieldRef gNext{"Engine.PostProcessVolume", "NextLowerPriorityVolume", ue3::kEveryGame};
ue3::FieldRef gVolumeSettings{"Engine.PostProcessVolume", "Settings", ue3::kEveryGame};
// FPostProcessSettings' members, found through the world's struct field: the same members at the same offsets in every
// FPostProcessSettings value (a volume's included).
ue3::FieldRef gNear{gDefaults, "DOF_MaxNearBlurAmount"};
ue3::FieldRef gFar{gDefaults, "DOF_MaxFarBlurAmount"};
ue3::FieldRef gBloom{gDefaults, "Bloom_Scale"};

constexpr int kMaxVolumes = 512;   // the volume list's walk stops here (a broken link never loops it)

struct Original {
    float nearBlur = 0, farBlur = 0, bloom = 0;
};

void const* gWorld = nullptr;
std::unordered_map<void*, Original> gOriginals;   // this world's settings values as the game had them, by address
float gSincePoll = 1.0f;
bool gToldFail = false;
int gToldWorld = -1;   // the last world's count logged (one line per world)

struct Want {
    bool dofOff = true;
    bool bloomOff = true;
};

Want ReadWant() {
    std::wstring const path = engine::SettingsFile().wstring();
    return {vr::settings_file::Int(L"Display", L"depthOfField", 0, path.c_str()) == 0,
            vr::settings_file::Int(L"Display", L"bloom", 0, path.c_str()) == 0};
}

// One FPostProcessSettings value: its amounts to zero (the first time this world, its own kept), or back to the kept.
// Returns true if it wrote.
bool Apply(void* settings, Want const& want) {
    float* const nearBlur = gNear.In<float>(settings);
    float* const farBlur = gFar.In<float>(settings);
    float* const bloom = gBloom.In<float>(settings);
    if (nearBlur == nullptr || farBlur == nullptr || bloom == nullptr) return false;
    auto [it, fresh] = gOriginals.try_emplace(settings, Original{*nearBlur, *farBlur, *bloom});
    Original const& o = it->second;
    if (fresh && (!std::isfinite(o.nearBlur) || !std::isfinite(o.farBlur) || !std::isfinite(o.bloom))) {
        gOriginals.erase(it);
        return false;
    }
    bool wrote = false;
    auto put = [&](float* field, float value, char const* tag) {
        if (*field != value) {
            *field = value;
            write_journal::Wrote(tag, field);
            wrote = true;
        }
    };
    put(nearBlur, want.dofOff ? 0.0f : o.nearBlur, "LensEffects.DOF_MaxNearBlurAmount");
    put(farBlur, want.dofOff ? 0.0f : o.farBlur, "LensEffects.DOF_MaxFarBlurAmount");
    put(bloom, want.bloomOff ? 0.0f : o.bloom, "LensEffects.Bloom_Scale");
    return wrote;
}

enum class Override { None, Off, Game };
Override gOverride = Override::None;   // `mevr lens off|game` (the test loop's A/B); `mevr lens settings` ends it

struct Pass {
    bool ran = false;
    Want want;
    int settings = 0;
    int wrote = 0;
    float near0 = 0, far0 = 0, bloom0 = 0;   // the world's default settings as the game had them
    char const* why = "not yet run";
};
Pass gLast;

// One pass over this world's settings; `gLast` says what it found.
void Run(bool vrOn) {
    gLast = {};
    gLast.ran = true;
    void const* const world = engine::World();
    if (world != gWorld) {
        gWorld = world;
        gOriginals.clear();   // the old world's settings are gone with it
        gToldWorld = -1;
    }
    if (world == nullptr) {
        gLast.why = "no world";
        return;
    }
    Want want = ReadWant();
    if (gOverride == Override::Off) want = {true, true};
    if (gOverride == Override::Game || !vrOn) want = {false, false};   // the flat game: the game's own (written back)
    gLast.want = want;
    if (!want.dofOff && !want.bloomOff && gOriginals.empty()) {
        gLast.why = vrOn ? "the game's kept (settings)" : "the game's kept (VR off)";
        return;
    }
    ue3::Object* const controller = player::Controller();
    if (controller == nullptr) {
        gLast.why = "no player controller (a load)";
        return;
    }
    ue3::Object* const* const info = gWorldInfo.In<ue3::Object*>(controller);
    char const* const missing = info == nullptr || *info == nullptr ? "the controller's WorldInfo"
        : gDefaults.Get() == nullptr ? "WorldInfo.DefaultPostProcessSettings"
        : gNear.Get() == nullptr || gFar.Get() == nullptr || gBloom.Get() == nullptr ? "a post-process settings member"
        : nullptr;
    if (missing != nullptr) {
        gLast.why = missing;
        if (!gToldFail) {
            gToldFail = true;
            log::Warn("lens: {} isn't reachable: depth of field and bloom stay the game's", missing);
        }
        return;
    }
    gLast.why = "applied";
    if (void* const defaults = gDefaults.Address(*info)) {
        ++gLast.settings;
        gLast.wrote += Apply(defaults, want) ? 1 : 0;
        if (auto const it = gOriginals.find(defaults); it != gOriginals.end()) {
            gLast.near0 = it->second.nearBlur;
            gLast.far0 = it->second.farBlur;
            gLast.bloom0 = it->second.bloom;
        }
    }
    ue3::Object* const* volume = gHighest.In<ue3::Object*>(*info);
    for (int n = 0; volume != nullptr && *volume != nullptr && n < kMaxVolumes; ++n) {
        if (!ue3::runtime::IsAlive(*volume)) break;
        if (void* const values = gVolumeSettings.Address(*volume)) {
            ++gLast.settings;
            gLast.wrote += Apply(values, want) ? 1 : 0;
        }
        volume = gNext.In<ue3::Object*>(*volume);
    }
    if (gLast.wrote > 0 || gToldWorld < 0) {
        gToldWorld = gLast.settings;
        log::Info("lens: depth of field {}, bloom {} in {} post-process settings of this world ({} changed; the world's "
                  "own: near blur {}, far blur {}, bloom {}; VR: a flat camera's lens effects; [Display] depthOfField / "
                  "bloom = 1 keep the game's)",
                  want.dofOff ? "off" : "the game's", want.bloomOff ? "off" : "the game's", gLast.settings, gLast.wrote,
                  gLast.near0, gLast.far0, gLast.bloom0);
    }
}

bool gVrOn = false;

std::string Status() {
    if (!gLast.ran) return "lens: not yet run";
    return std::format("lens: {} (override {}); depth of field {}, bloom {}; {} post-process settings, {} kept as the game "
                       "had them; the world's own near blur {}, far blur {}, bloom {}",
                       gLast.why, gOverride == Override::Off ? "off" : gOverride == Override::Game ? "game" : "none",
                       gLast.want.dofOff ? "off" : "the game's", gLast.want.bloomOff ? "off" : "the game's",
                       gLast.settings, gOriginals.size(), gLast.near0, gLast.far0, gLast.bloom0);
}

} // namespace

void Tick(float deltaSeconds, bool vrOn) {
    gVrOn = vrOn;
    gSincePoll += deltaSeconds;
    if (gSincePoll < 1.0f) return;
    gSincePoll = 0.0f;
    Run(vrOn);
}

std::string Console(std::string const& sub) {
    if (sub == "off") gOverride = Override::Off;
    else if (sub == "game") gOverride = Override::Game;
    else if (sub == "settings") gOverride = Override::None;
    else if (!sub.empty() && sub != "status") return "mevr lens [off|game|settings|status]";
    if (sub == "off" || sub == "game" || sub == "settings") Run(gVrOn);   // now, on the game thread (the console's)
    return Status();
}

} // namespace mevr::game::lens_effects
