// SPDX-License-Identifier: MIT
// The game's depth of field, bloom and film grain off in VR (game/LensEffects.hpp).
#include "game/LensEffects.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/Engine.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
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
// FPostProcessSettings value (a volume's, a LocalPlayer override's, or a camera mode's ModifyPostProcessSettings out-param).
ue3::FieldRef gNear{gDefaults, "DOF_MaxNearBlurAmount"};
ue3::FieldRef gFar{gDefaults, "DOF_MaxFarBlurAmount"};
ue3::FieldRef gBloom{gDefaults, "Bloom_Scale"};
ue3::FieldRef gPpVignette{gDefaults, "bEnableVignette"};
ue3::FieldRef gPpFilmGrain{gDefaults, "bEnableFilmGrain"};

// Active post-process chains and LocalPlayer overrides (all three games).
ue3::FieldRef gGamePlayers{"Engine.Engine", "GamePlayers", ue3::kEveryGame};
ue3::FieldRef gDefaultPostProcess{"Engine.Engine", "DefaultPostProcess", ue3::kEveryGame};
ue3::FieldRef gPlayerPostProcess{"Engine.LocalPlayer", "PlayerPostProcess", ue3::kEveryGame};
ue3::FieldRef gPlayerPostProcessChains{"Engine.LocalPlayer", "PlayerPostProcessChains", ue3::kEveryGame};
ue3::FieldRef gCurrentPpInfo{"Engine.LocalPlayer", "CurrentPPInfo", ue3::kEveryGame};
ue3::FieldRef gCurrentPpLast{gCurrentPpInfo, "LastSettings"};
ue3::FieldRef gOverridePp{"Engine.LocalPlayer", "PostProcessSettingsOverride", ue3::kEveryGame};
ue3::FieldRef gOverridePpOn{"Engine.LocalPlayer", "bOverridePostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gChainEffects{"Engine.PostProcessChain", "Effects", ue3::kEveryGame};
ue3::ClassRef gUberEffect{"Engine.SFXUberPostProcessEffect", ue3::kEveryGame};
ue3::FieldRef gEnableFilmgrain{"Engine.SFXUberPostProcessEffect", "EnableFilmgrain", ue3::kEveryGame};
ue3::FieldRef gEnableNewFilmGrain{"Engine.UberPostProcessEffect", "EnableNewFilmGrain", ue3::kEveryGame};

// Camera-mode ModifyPostProcessSettings functions (called per frame while that camera mode is active; e.g.,
// BioCameraBehaviorConversation stays active when a vendor shop opens straight from a conversation).
ue3::FunctionRef gFnCameraMode{"SFXGame.SFXCameraMode.ModifyPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gParmCameraMode{gFnCameraMode, "PPSettings"};
ue3::FunctionRef gFnConvoCam{"SFXGame.BioCameraBehaviorConversation.ModifyPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gParmConvoCam{gFnConvoCam, "PPSettings"};
ue3::FunctionRef gFnConvoCamInternal{"SFXGame.BioCameraBehaviorConversation.InternalModifyPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gParmConvoCamInternal{gFnConvoCamInternal, "PPSettings"};
ue3::FunctionRef gFnCameraZoom{"SFXGame.BioCameraZoom.ModifyPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gParmCameraZoom{gFnCameraZoom, "PPSettings"};
#if defined(MEVR_GAME_LE1)
ue3::FunctionRef gFnInterpCam{"SFXGame.SFXCameraMode_Interpolate.ModifyPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gParmInterpCam{gFnInterpCam, "PPSettings"};
ue3::FunctionRef gFnTightAimCam{"SFXGame.SFXCameraMode_TightAim.ModifyPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gParmTightAimCam{gFnTightAimCam, "PPSettings"};
#elif defined(MEVR_GAME_LE2)
ue3::FunctionRef gFnSniperZoomCam{"SFXGame.SFXCameraMode_SniperZoom.ModifyPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gParmSniperZoomCam{gFnSniperZoomCam, "PPSettings"};
#elif defined(MEVR_GAME_LE3)
ue3::FunctionRef gFnTightAimCam{"SFXGame.SFXCameraMode_TightAim.ModifyPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gParmTightAimCam{gFnTightAimCam, "PPSettings"};
ue3::FunctionRef gFnSniperAimCam{"SFXGame.SFXCameraMode_SniperAim.ModifyPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gParmSniperAimCam{gFnSniperAimCam, "PPSettings"};
#endif

struct HookSlot {
    ue3::FunctionRef* fn = nullptr;
    ue3::FieldRef* param = nullptr;
    ue3::Function* resolved = nullptr;
};

#if defined(MEVR_GAME_LE1)
std::array<HookSlot, 6> gHooks{{
    {&gFnCameraMode, &gParmCameraMode, nullptr},
    {&gFnConvoCam, &gParmConvoCam, nullptr},
    {&gFnConvoCamInternal, &gParmConvoCamInternal, nullptr},
    {&gFnCameraZoom, &gParmCameraZoom, nullptr},
    {&gFnInterpCam, &gParmInterpCam, nullptr},
    {&gFnTightAimCam, &gParmTightAimCam, nullptr},
}};
#elif defined(MEVR_GAME_LE2)
std::array<HookSlot, 5> gHooks{{
    {&gFnCameraMode, &gParmCameraMode, nullptr},
    {&gFnConvoCam, &gParmConvoCam, nullptr},
    {&gFnConvoCamInternal, &gParmConvoCamInternal, nullptr},
    {&gFnCameraZoom, &gParmCameraZoom, nullptr},
    {&gFnSniperZoomCam, &gParmSniperZoomCam, nullptr},
}};
#elif defined(MEVR_GAME_LE3)
std::array<HookSlot, 6> gHooks{{
    {&gFnCameraMode, &gParmCameraMode, nullptr},
    {&gFnConvoCam, &gParmConvoCam, nullptr},
    {&gFnConvoCamInternal, &gParmConvoCamInternal, nullptr},
    {&gFnCameraZoom, &gParmCameraZoom, nullptr},
    {&gFnTightAimCam, &gParmTightAimCam, nullptr},
    {&gFnSniperAimCam, &gParmSniperAimCam, nullptr},
}};
#else
std::array<HookSlot, 4> gHooks{{
    {&gFnCameraMode, &gParmCameraMode, nullptr},
    {&gFnConvoCam, &gParmConvoCam, nullptr},
    {&gFnConvoCamInternal, &gParmConvoCamInternal, nullptr},
    {&gFnCameraZoom, &gParmCameraZoom, nullptr},
}};
#endif

constexpr int kMaxVolumes = 512;   // the volume list's walk stops here (a broken link never loops it)
constexpr int kMaxGrainLogsPerWorld = 8;

struct Original {
    ue3::Kept owner;
    float nearBlur = 0, farBlur = 0, bloom = 0;
    bool filmGrain = false;
    bool hasFilmGrain = false;
};

struct GrainOriginal {
    ue3::Kept effect;
    bool filmGrain = false;
    bool newFilmGrain = false;
};

void const* gWorld = nullptr;
std::unordered_map<void*, Original> gOriginals;           // this world's settings values as the game had them, by address
std::unordered_map<void*, GrainOriginal> gGrainOriginals; // active uber effects' original film-grain flags, by address
float gSincePoll = 1.0f;
bool gToldFail = false;
int gToldWorld = -1;       // the last world's count logged (one line per world)
bool gToldCamera = false;      // logged the first camera-mode post-process strip in this world
bool gToldConvoCamera = false; // logged the first BioCameraBehaviorConversation strip in this world
int gGrainLogs = 0;
std::uint64_t gCameraCalls = 0;
std::uint64_t gCameraWrites = 0;
std::uint64_t gGrainClears = 0;
int gHooksInstalled = 0;

struct Want {
    bool dofOff = true;
    bool bloomOff = true;
    bool filmGrainOff = true;
};

enum class Override { None, Off, Game };
Override gOverride = Override::None;   // `mevr lens off|game` (the test loop's A/B); `mevr lens settings` ends it
bool gVrOn = false;
Want gActiveWant{};

Want ReadWant() {
    std::wstring const path = engine::SettingsFile().wstring();
    return {vr::settings_file::Int(L"Display", L"depthOfField", 0, path.c_str()) == 0,
            vr::settings_file::Int(L"Display", L"bloom", 0, path.c_str()) == 0,
            vr::settings_file::Int(L"Display", L"filmGrain", 0, path.c_str()) == 0};
}

Want EffectiveWant(bool vrOn) {
    Want want = ReadWant();
    if (gOverride == Override::Off) want = {true, true, true};
    if (gOverride == Override::Game || !vrOn) want = {false, false, false};  // the flat game: the game's own (written back)
    return want;
}

// One persistent FPostProcessSettings value (WorldInfo or PostProcessVolume): zeroed (keeping the game's original) or restored.
// Returns true if it wrote.
bool Apply(ue3::Object* owner, void* settings, Want const& want) {
    float* const nearBlur = gNear.In<float>(settings);
    float* const farBlur = gFar.In<float>(settings);
    float* const bloom = gBloom.In<float>(settings);
    if (nearBlur == nullptr || farBlur == nullptr || bloom == nullptr) return false;
    std::optional<bool> const fgNow = gPpFilmGrain.ReadBool(settings);
    auto [it, fresh] = gOriginals.try_emplace(settings,
        Original{ue3::Kept{owner}, *nearBlur, *farBlur, *bloom, fgNow.value_or(false), fgNow.has_value()});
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
    if (o.hasFilmGrain) {
        bool const targetFg = want.filmGrainOff ? false : o.filmGrain;
        if (fgNow && *fgNow != targetFg && gPpFilmGrain.WriteBool(settings, targetFg)) {
            wrote = true;
        }
    }
    return wrote;
}

void RestoreOriginal(void* settings, Original const& o) {
    if (settings == nullptr) return;
    if (float* const nearBlur = gNear.In<float>(settings); nearBlur != nullptr && *nearBlur != o.nearBlur) {
        *nearBlur = o.nearBlur;
        write_journal::Wrote("LensEffects.DOF_MaxNearBlurAmount", nearBlur);
    }
    if (float* const farBlur = gFar.In<float>(settings); farBlur != nullptr && *farBlur != o.farBlur) {
        *farBlur = o.farBlur;
        write_journal::Wrote("LensEffects.DOF_MaxFarBlurAmount", farBlur);
    }
    if (float* const bloom = gBloom.In<float>(settings); bloom != nullptr && *bloom != o.bloom) {
        *bloom = o.bloom;
        write_journal::Wrote("LensEffects.Bloom_Scale", bloom);
    }
    if (o.hasFilmGrain) {
        auto const fgNow = gPpFilmGrain.ReadBool(settings);
        if (fgNow && *fgNow != o.filmGrain) {
            (void)gPpFilmGrain.WriteBool(settings, o.filmGrain);
        }
    }
}

// One transient FPostProcessSettings (camera-mode out-param or LocalPlayer's blended/override copy): strips only, never stored
// in gOriginals. Returns true if it wrote, optionally reporting the pre-strip amounts for the first-hit log.
bool StripTransient(void* settings, Want const& want, bool stripVignette, float* prevNear = nullptr, float* prevFar = nullptr,
    float* prevBloom = nullptr, bool* prevGrain = nullptr, bool* prevVignette = nullptr) {
    if (settings == nullptr) return false;
    bool wrote = false;
    if (want.dofOff) {
        if (float* const nearBlur = gNear.In<float>(settings); nearBlur != nullptr && *nearBlur != 0.0f) {
            if (prevNear != nullptr) *prevNear = *nearBlur;
            *nearBlur = 0.0f;
            write_journal::Wrote("LensEffects.Cam.DOF_MaxNearBlurAmount", nearBlur);
            wrote = true;
        }
        if (float* const farBlur = gFar.In<float>(settings); farBlur != nullptr && *farBlur != 0.0f) {
            if (prevFar != nullptr) *prevFar = *farBlur;
            *farBlur = 0.0f;
            write_journal::Wrote("LensEffects.Cam.DOF_MaxFarBlurAmount", farBlur);
            wrote = true;
        }
    }
    if (want.bloomOff) {
        if (float* const bloom = gBloom.In<float>(settings); bloom != nullptr && *bloom != 0.0f) {
            if (prevBloom != nullptr) *prevBloom = *bloom;
            *bloom = 0.0f;
            write_journal::Wrote("LensEffects.Cam.Bloom_Scale", bloom);
            wrote = true;
        }
    }
    if (want.filmGrainOff && gPpFilmGrain.ReadBool(settings).value_or(false)) {
        if (prevGrain != nullptr) *prevGrain = true;
        if (gPpFilmGrain.WriteBool(settings, false)) wrote = true;
    }
    if (stripVignette && gPpVignette.ReadBool(settings).value_or(false)) {
        if (prevVignette != nullptr) *prevVignette = true;
        if (gPpVignette.WriteBool(settings, false)) wrote = true;
    }
    return wrote;
}

void OnModifyPostProcessSettings(ue3::Object* context, ue3::Function* function, void* parms, void* /*result*/) {
    if (!gVrOn || parms == nullptr || function == nullptr) return;
    ++gCameraCalls;
    bool const stripVignette = gOverride != Override::Game;
    if (!gActiveWant.dofOff && !gActiveWant.bloomOff && !gActiveWant.filmGrainOff && !stripVignette) return;
    HookSlot* slot = nullptr;
    for (HookSlot& s : gHooks) {
        if (s.resolved == function) {
            slot = &s;
            break;
        }
    }
    if (slot == nullptr || slot->param == nullptr) return;
    void* const pp = slot->param->Address(parms);
    if (pp == nullptr) return;
    float prevNear = 0.0f, prevFar = 0.0f, prevBloom = 0.0f;
    bool prevGrain = false, prevVignette = false;
    if (!StripTransient(pp, gActiveWant, stripVignette, &prevNear, &prevFar, &prevBloom, &prevGrain, &prevVignette)) return;
    ++gCameraWrites;
    bool const isConvo = slot->fn == &gFnConvoCam || slot->fn == &gFnConvoCamInternal;
    if (!gToldCamera || (isConvo && !gToldConvoCamera)) {
        if (isConvo) gToldConvoCamera = true;
        else gToldCamera = true;
        log::Info("lens: stripped camera-mode post-process on {} (was near blur {}, far blur {}, bloom {}, grain {}, vignette {})",
                  context != nullptr ? ue3::runtime::FullName(context) : std::string("unknown"),
                  prevNear, prevFar, prevBloom, prevGrain ? "on" : "off", prevVignette ? "on" : "off");
    }
}

ue3::Object* ReadObjectAt(ue3::Elements const& elements, std::int32_t index) {
    if (elements.stride != static_cast<std::int32_t>(sizeof(ue3::Object*))) return nullptr;
    void const* const slot = elements.At(index);
    if (slot == nullptr) return nullptr;
    ue3::Object* object = nullptr;
    std::memcpy(&object, slot, sizeof(object));
    return object;
}

int UpdateGrainChain(ue3::Object* chain, bool filmGrainOff, std::string& firstName) {
    if (chain == nullptr || !ue3::runtime::IsAlive(chain)) return 0;
    std::optional<ue3::Elements> const effects = gChainEffects.ElementsOf(chain, 64);
    if (!effects || effects->stride != static_cast<std::int32_t>(sizeof(ue3::Object*))) return 0;
    int changed = 0;
    for (std::int32_t i = 0; i < effects->count; ++i) {
        ue3::Object* const effect = ReadObjectAt(*effects, i);
        if (effect == nullptr || !ue3::runtime::IsAlive(effect) || !ue3::IsA(effect, gUberEffect)) continue;
        bool const fgNow = gEnableFilmgrain.ReadBool(effect).value_or(false);
        bool const nfgNow = gEnableNewFilmGrain.ReadBool(effect).value_or(false);
        auto it = gGrainOriginals.find(effect);
        if (filmGrainOff) {
            if (it == gGrainOriginals.end()) {
                it = gGrainOriginals.emplace(effect, GrainOriginal{ue3::Kept{effect}, fgNow, nfgNow}).first;
            }
            bool wrote = false;
            if (fgNow && gEnableFilmgrain.WriteBool(effect, false)) wrote = true;
            if (nfgNow && gEnableNewFilmGrain.WriteBool(effect, false)) wrote = true;
            if (wrote) {
                if (firstName.empty()) firstName = ue3::runtime::FullName(effect);
                ++changed;
            }
        } else if (it != gGrainOriginals.end()) {
            bool wrote = false;
            if (fgNow != it->second.filmGrain && gEnableFilmgrain.WriteBool(effect, it->second.filmGrain)) wrote = true;
            if (nfgNow != it->second.newFilmGrain && gEnableNewFilmGrain.WriteBool(effect, it->second.newFilmGrain)) wrote = true;
            if (wrote) {
                if (firstName.empty()) firstName = ue3::runtime::FullName(effect);
                ++changed;
            }
        }
    }
    return changed;
}

void UpdateFilmGrainChains(bool filmGrainOff) {
    if (!ue3::runtime::Up()) return;
    if (!filmGrainOff && gGrainOriginals.empty()) return;
    ue3::Object* const engine = ue3::runtime::GameEngine();
    if (engine == nullptr || !ue3::runtime::IsAlive(engine)) return;
    std::string firstName;
    int changed = 0;
    changed += UpdateGrainChain(gDefaultPostProcess.Read<ue3::Object*>(engine).value_or(nullptr), filmGrainOff, firstName);
    if (std::optional<ue3::Elements> const players = gGamePlayers.ElementsOf(engine, 16);
        players && players->stride == static_cast<std::int32_t>(sizeof(ue3::Object*))) {
        for (std::int32_t i = 0; i < players->count; ++i) {
            ue3::Object* const player = ReadObjectAt(*players, i);
            if (player == nullptr || !ue3::runtime::IsAlive(player)) continue;
            changed += UpdateGrainChain(gPlayerPostProcess.Read<ue3::Object*>(player).value_or(nullptr), filmGrainOff, firstName);
            if (std::optional<ue3::Elements> const chains = gPlayerPostProcessChains.ElementsOf(player, 32);
                chains && chains->stride == static_cast<std::int32_t>(sizeof(ue3::Object*))) {
                for (std::int32_t j = 0; j < chains->count; ++j) {
                    changed += UpdateGrainChain(ReadObjectAt(*chains, j), filmGrainOff, firstName);
                }
            }
        }
    }
    if (changed <= 0) return;
    if (filmGrainOff) {
        gGrainClears += static_cast<std::uint64_t>(changed);
        ++gGrainLogs;
        if (gGrainLogs <= kMaxGrainLogsPerWorld) {
            log::Info("lens: cleared film grain on {} effect(s) ({}; [Display] filmGrain = 1 keeps the game's)", changed, firstName);
        } else if (gGrainLogs == kMaxGrainLogsPerWorld + 1) {
            log::Info("lens: further film-grain re-clears in this world will not be logged");
        }
    } else {
        log::Info("lens: restored film grain on {} effect(s) ({})", changed, firstName);
    }
}

void StripLocalPlayerOverrides(Want const& want, bool vrOn) {
    if (!vrOn || !ue3::runtime::Up()) return;
    ue3::Object* const engine = ue3::runtime::GameEngine();
    if (engine == nullptr || !ue3::runtime::IsAlive(engine)) return;
    std::optional<ue3::Elements> const players = gGamePlayers.ElementsOf(engine, 16);
    if (!players || players->stride != static_cast<std::int32_t>(sizeof(ue3::Object*))) return;
    for (std::int32_t i = 0; i < players->count; ++i) {
        ue3::Object* const player = ReadObjectAt(*players, i);
        if (player == nullptr || !ue3::runtime::IsAlive(player)) continue;
        if (void* const ppInfo = gCurrentPpInfo.Address(player)) {
            if (void* const last = gCurrentPpLast.Address(ppInfo)) {
                StripTransient(last, want, true);
            }
        }
        if (gOverridePpOn.ReadBool(player).value_or(false)) {
            if (void* const overrideSettings = gOverridePp.Address(player)) {
                StripTransient(overrideSettings, want, true);
            }
        }
    }
}

struct Pass {
    bool ran = false;
    Want want;
    int settings = 0;
    int wrote = 0;
    float near0 = 0, far0 = 0, bloom0 = 0;   // the world's default settings as the game had them
    char const* why = "not yet run";
};
Pass gLast;

void ResetWorldState(void const* world) {
    gWorld = world;
    gOriginals.clear();   // the old world's settings are gone with it
    gGrainOriginals.clear();
    gToldWorld = -1;
    gToldCamera = false;
    gToldConvoCamera = false;
    gGrainLogs = 0;
}

// One pass over this world's settings; `gLast` says what it found.
void Run(bool vrOn) {
    gLast = {};
    gLast.ran = true;
    void const* const world = engine::World();
    if (world != gWorld) {
        ResetWorldState(world);
    }
    Want const want = EffectiveWant(vrOn);
    gActiveWant = want;
    gLast.want = want;
    if (world == nullptr) {
        gLast.why = "no world";
        return;
    }
    UpdateFilmGrainChains(want.filmGrainOff);
    StripLocalPlayerOverrides(want, vrOn);
    if (!want.dofOff && !want.bloomOff && !want.filmGrainOff && gOriginals.empty()) {
        gLast.why = vrOn ? "the game's kept (settings)" : "the game's kept (VR off)";
        return;
    }
    ue3::Object* const controller = player::Controller();
    if (controller == nullptr) {
        gLast.why = "no player controller (a load)";
        return;
    }
    ue3::Object* const* const info = gWorldInfo.In<ue3::Object*>(controller);
    char const* const missing = info == nullptr || *info == nullptr || !ue3::runtime::IsAlive(*info) ? "the controller's WorldInfo"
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
        gLast.wrote += Apply(*info, defaults, want) ? 1 : 0;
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
            gLast.wrote += Apply(*volume, values, want) ? 1 : 0;
        }
        volume = gNext.In<ue3::Object*>(*volume);
    }
    if (gLast.wrote > 0 || gToldWorld < 0) {
        gToldWorld = gLast.settings;
        log::Info("lens: depth of field {}, bloom {}, film grain {} in {} post-process settings of this world ({} changed; "
                  "camera hooks {}; the world's own: near blur {}, far blur {}, bloom {}; VR: flat-camera lens effects; "
                  "[Display] depthOfField / bloom / filmGrain = 1 keep the game's)",
                  want.dofOff ? "off" : "the game's", want.bloomOff ? "off" : "the game's",
                  want.filmGrainOff ? "off" : "the game's", gLast.settings, gLast.wrote, gHooksInstalled,
                  gLast.near0, gLast.far0, gLast.bloom0);
    }
}

std::string Status() {
    if (!gLast.ran) return "lens: not yet run";
    return std::format("lens: {} (override {}); depth of field {}, bloom {}, film grain {}; {} post-process settings, {} kept as "
                       "the game had them; {} camera hooks ({} calls, {} stripped), {} film-grain clears; the world's own near "
                       "blur {}, far blur {}, bloom {}",
                       gLast.why, gOverride == Override::Off ? "off" : gOverride == Override::Game ? "game" : "none",
                       gLast.want.dofOff ? "off" : "the game's", gLast.want.bloomOff ? "off" : "the game's",
                       gLast.want.filmGrainOff ? "off" : "the game's", gLast.settings, gOriginals.size(),
                       gHooksInstalled, gCameraCalls, gCameraWrites, gGrainClears, gLast.near0, gLast.far0, gLast.bloom0);
}

} // namespace

void TryStartup() {
    gActiveWant = ReadWant();
    gHooksInstalled = 0;
    if (!ue3::runtime::Up()) return;
    for (HookSlot& slot : gHooks) {
        slot.resolved = nullptr;
        ue3::Function* const fn = slot.fn != nullptr ? slot.fn->Get() : nullptr;
        if (fn == nullptr || slot.param == nullptr || slot.param->Get() == nullptr) continue;
        slot.resolved = fn;
        engine::process_event::AddPostHandler(fn, &OnModifyPostProcessSettings);
        ++gHooksInstalled;
    }
    if (gHooksInstalled > 0) {
        log::Info("lens: {} camera-mode ModifyPostProcessSettings handler(s) registered", gHooksInstalled);
    } else {
        log::Warn("lens: no camera-mode ModifyPostProcessSettings functions found: camera-mode DOF/bloom cannot be stripped");
    }
}

void Tick(float deltaSeconds, bool vrOn) {
    gVrOn = vrOn;
    void const* const world = engine::World();
    if (world != gWorld) {
        ResetWorldState(world);
    }
    // Every tick while VR wants film grain off: catches post-process chain rebuilds (ME1's TouchPlayerPostProcessChain on
    // conversation/shop entry & exit) on the tick they happen, matching GameVignette.
    if (vrOn && world != nullptr && gActiveWant.filmGrainOff) {
        UpdateFilmGrainChains(true);
    }
    gSincePoll += deltaSeconds;
    if (gSincePoll < 1.0f) return;
    gSincePoll = 0.0f;
    Run(vrOn);
}

void Shutdown(bool exiting) {
    if (!exiting && ue3::runtime::Up() && gWorld != nullptr && engine::World() == gWorld) {
        for (auto const& [settings, orig] : gOriginals) {
            if (orig.owner.Live() != nullptr) {
                RestoreOriginal(settings, orig);
            }
        }
        for (auto const& [addr, orig] : gGrainOriginals) {
            (void)addr;
            if (ue3::Object* const effect = orig.effect.Live()) {
                if (gEnableFilmgrain.ReadBool(effect).value_or(orig.filmGrain) != orig.filmGrain) {
                    (void)gEnableFilmgrain.WriteBool(effect, orig.filmGrain);
                }
                if (gEnableNewFilmGrain.ReadBool(effect).value_or(orig.newFilmGrain) != orig.newFilmGrain) {
                    (void)gEnableNewFilmGrain.WriteBool(effect, orig.newFilmGrain);
                }
            }
        }
    }
    ResetWorldState(nullptr);
    gOverride = Override::None;
    gSincePoll = 1.0f;
    gToldFail = false;
    gCameraCalls = 0;
    gCameraWrites = 0;
    gGrainClears = 0;
    gHooksInstalled = 0;
    gVrOn = false;
    gLast = {};
    for (HookSlot& slot : gHooks) {
        slot.resolved = nullptr;
        if (slot.fn != nullptr) slot.fn->Reset();
        if (slot.param != nullptr) slot.param->Reset();
    }
    gWorldInfo.Reset();
    gDefaults.Reset();
    gHighest.Reset();
    gNext.Reset();
    gVolumeSettings.Reset();
    gNear.Reset();
    gFar.Reset();
    gBloom.Reset();
    gPpVignette.Reset();
    gPpFilmGrain.Reset();
    gGamePlayers.Reset();
    gDefaultPostProcess.Reset();
    gPlayerPostProcess.Reset();
    gPlayerPostProcessChains.Reset();
    gCurrentPpInfo.Reset();
    gCurrentPpLast.Reset();
    gOverridePp.Reset();
    gOverridePpOn.Reset();
    gChainEffects.Reset();
    gUberEffect.Reset();
    gEnableFilmgrain.Reset();
    gEnableNewFilmGrain.Reset();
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
