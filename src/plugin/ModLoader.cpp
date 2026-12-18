// SPDX-License-Identifier: MIT
#include "plugin/ModLoader.hpp"
#include "plugin/Renderer.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "engine/GameAdapter.hpp"
#include "mod/ModApi.hpp"
#include "core/vr/CameraDiagnostic.hpp"
#include "core/vr/SceneCaptureScope.hpp"
#include "plugin/CrashBreadcrumbs.hpp"
#include "plugin/PresentHook.hpp"
#if defined(MEVR_WITH_HALCYON)
#include "plugin/UiWorldFigure.hpp"
#endif
#if defined(MEVR_WITH_HALCYON_LE2)
#include "plugin/IndexEdit.hpp"
#endif
#include "plugin/ProcessEventHook.hpp"
#include "engine/SettingsFile.hpp"

#if defined(MEVR_WITH_HALCYON_LE2)
#include "plugin/MotionBlurGuard.hpp"
#include "plugin/SkycarControls.hpp"
#include "halcyon/le2/engine_probe.h"
#include "engine/SkycabInstalled.hpp"
#include "plugin/FirewalkerDriver.hpp"
#endif
#if defined(MEVR_WITH_HALCYON_LE3)
#include "plugin/HalcyonLe3.hpp"
#include "plugin/MotionBlurGuard.hpp"
#include "core/vr/ConversationWorld.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/Sights.hpp"
#include "core/vr/ScopeCapture.hpp"
#include "plugin/Vignette.hpp"
#include "core/vr/AimRay.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/Floor.hpp"
#include "core/vr/HostView.hpp"
#include "plugin/FloorLock.hpp"
#include "plugin/PadMerge.hpp"
#include "plugin/TestLoop.hpp"
#include "plugin/XrHost.hpp"
#endif
#if defined(MEVR_WITH_HALCYON_LE2)
#include "core/vr/ConversationWorld.hpp"  // v33 for the sequels' first-person conversations (T49)
#endif
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
#include "core/vr/AimRay.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/Floor.hpp"
#include "core/vr/Handedness.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/HudPieces.hpp"
#include "core/vr/InteractLabel.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/SquadPlace.hpp"
#include "core/vr/SquadPowerWheel.hpp"
#include "core/vr/SquadMenu.hpp"
#include "core/vr/Sights.hpp"
#include "core/vr/ScopeCapture.hpp"
#include "plugin/FloorLock.hpp"
#include "plugin/PadMerge.hpp"
#include "plugin/RenderLevers.hpp"
#include "plugin/TestLoop.hpp"
#include "plugin/Vignette.hpp"
#include "plugin/XrHost.hpp"
#include "plugin/Voice.hpp"
#include "plugin/VoiceModel.hpp"
#endif
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
#include "core/vr/Spectator.hpp"  // the streamer view, every host (research/49)
#include "core/vr/Traversal.hpp"
#include "core/vr/VfxBolt.hpp"
#include "core/vr/VfxDash.hpp"
#include "plugin/TraversalCue.hpp"
#include "plugin/Vfx.hpp"
#endif
#if (defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)) && defined(MEVR_WITH_MAIN_MENU)
#include "core/vr/Calibration.hpp"
#include "plugin/Thespian.hpp"
#include "core/vr/WorldUi.hpp"
#include "plugin/Calibration.hpp"
#include "plugin/GamePointer.hpp"
#include "plugin/MainMenu.hpp"
#include "plugin/WorldUi.hpp"
#endif
#if defined(MEVR_WITH_HALCYON)
#include "core/vr/Calibration.hpp"
#include "core/vr/Floor.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/HudPieces.hpp"
#include "core/vr/MakoControls.hpp"
#include "core/vr/InteractLabel.hpp"
#include "core/vr/Thespian.hpp"
#if defined(MEVR_WITH_MAIN_MENU)
#include "plugin/Thespian.hpp"
#endif
#include "core/vr/ScopeCapture.hpp"
#include "core/vr/GalaxyHologram.hpp"
#include "core/vr/GalaxyMap.hpp"
#include "core/vr/WorldUi.hpp"
#include "core/vr/SquadMenu.hpp"
#include "core/vr/ConversationWorld.hpp"
#include "plugin/Calibration.hpp"
#include "plugin/FloorLock.hpp"
#include "plugin/GamePointer.hpp"
#include "plugin/Halcyon.hpp"
#include "plugin/MotionBlurGuard.hpp"
#include "plugin/TestLoop.hpp"
#include "plugin/Voice.hpp"
#include "plugin/WorldUi.hpp"
#include "plugin/VoiceModel.hpp"
#include "core/vr/Voice.hpp"
#if defined(MEVR_WITH_MAIN_MENU)
#include "plugin/MainMenu.hpp"
#endif
#endif

#include "core/vr/GalaxyHologram.hpp"
#if !defined(MEVR_MONOLITHIC)
#include "core/ShadowGenerations.hpp"  // the hot reload's kept generations (development builds only)
#include <iterator>
#include <optional>
#include <vector>
#endif

#include <Windows.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace mevr::host {
namespace {

std::atomic<bool> gProcessExiting{false};
// Why the current mod generation must stay loaded when it's unloaded, if it must.
std::mutex gKeepMutex;
std::string gKeepReason;

void KeepModLoaded(char const* reason) {
    log::Error("the mod's code must stay loaded: {}", reason != nullptr ? reason : "(no reason given)");
    std::lock_guard lock(gKeepMutex);
    if (gKeepReason.empty()) {
        gKeepReason = reason != nullptr ? reason : "unknown";
    }
}

std::string TakeKeepReason() {
    std::lock_guard lock(gKeepMutex);
    return std::exchange(gKeepReason, {});
}

#if defined(MEVR_MONOLITHIC)
constexpr auto* kHostLog = static_cast<void (*)(char const*, char const*)>(nullptr);  // one log already
#else
void HostLog(char const* level, char const* message) {
    log::Write(level, message);
}
constexpr auto* kHostLog = &HostLog;
#endif

// The mod's ProcessEvent callback. Clearing it waits for calls still inside it, except once the
// process is exiting; a call that doesn't leave in time keeps the mod loaded.
void HostSetProcessEventCallback(ProcessEventCallback callback) {
    bool const exiting = gProcessExiting.load();
    if (!process_event::SetCallback(callback, exiting ? 0 : process_event::kDrainWaitMs) && !exiting) {
        KeepModLoaded("a thread was still inside the mod's ProcessEvent callback");
    }
}
bool HostProcessExiting() {
    return gProcessExiting.load();
}
void HostKeepLoaded(char const* reason) {
    KeepModLoaded(reason);
}
// v18, every game: the crash breadcrumbs (plugin/CrashBreadcrumbs).
HostServices WithCrashBreadcrumbs(HostServices services) {
    services.recordWrite = &crash::RecordWrite;
    services.beginScriptCall = &crash::BeginScriptCall;
    services.endScriptCall = &crash::EndScriptCall;
    return services;
}

// The base every host gives (every game): its version, its log, the ProcessEvent callback, the exit flag, staying loaded.
HostServices BaseServices() {
    HostServices services;
    services.version = kHostServicesVersion;
    services.log = kHostLog;
    services.setProcessEventCallback = &HostSetProcessEventCallback;
    services.processExiting = &HostProcessExiting;
    services.keepLoaded = &HostKeepLoaded;
    services.servicesSize = static_cast<std::uint32_t>(sizeof(HostServices));
    return services;
}

#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
// What a host with Halcyon's renderer gives (docs/le2-continuation-plan.md M2.5): the controllers, the view
// each frame (core/vr/HostView, published by the renderer's bridge), hand aim and the aim ray, the snapshots' status, the
// controllers' vibration and the floor (plugin/XrHost). The renderer owns VR: a mod given `controllers` stands its own down.
void HostControllers(vr::controllers::State* out) {
    *out = vr::controllers::Latest(UINT64_MAX);  // raw sample: the mod ages it itself
}
void HostView(vr::host_view::State* out) {
    *out = vr::host_view::Latest(UINT64_MAX);  // raw sample: the mod ages it itself
}
void HostSetHandAim(bool on) {
    renderer::SetModHandAim(on);
}
void HostSetAimRay(vr::aim_ray::Ray const* ray) {
    vr::aim_ray::Publish(ray != nullptr ? *ray : vr::aim_ray::Ray{});
}
bool HostStatusWanted() {
    return testloop::ModStatusWanted();
}
void HostSetStatus(char const* json) {
    testloop::SetModStatus(json);
}
// The mod asks by role (the gun hand is `right`, core/vr/Handedness): with the gun in the left hand the controller is the other.
void HostHapticPulse(int hand, float seconds, float amplitude) {
    xr_host::RequestHaptic(vr::handedness::PhysicalOfRole(hand), seconds, amplitude);
}
void HostHapticPulseHz(int hand, float seconds, float amplitude, float frequencyHz) {
    xr_host::RequestHaptic(vr::handedness::PhysicalOfRole(hand), seconds, amplitude, frequencyHz);
}
void HostHapticContinuous(int hand, float amplitude, float frequencyHz, float seconds) {
    xr_host::RequestContinuousHaptic(vr::handedness::PhysicalOfRole(hand), amplitude, frequencyHz, seconds);
}
// v49: the mod's wish for the gun hand (research/89), published with the next sample while fresh.
void HostSetGunHand(int gunInLeft) {
    vr::handedness::SetWish(gunInLeft != 0, GetTickCount64());
}
void HostFloor(vr::floor::State* out) {
    xr_host::Floor(out);
}
HostServices WithRenderer(HostServices services) {
    services.controllers = &HostControllers;
    services.view = &HostView;
    services.setHandAim = &HostSetHandAim;
    services.controllerStateSize = static_cast<std::uint32_t>(sizeof(vr::controllers::State));
    services.viewStateSize = static_cast<std::uint32_t>(sizeof(vr::host_view::State));
    services.aimRaySize = static_cast<std::uint32_t>(sizeof(vr::aim_ray::Ray));
    services.setAimRay = &HostSetAimRay;
    services.statusWanted = &HostStatusWanted;
    services.setStatus = &HostSetStatus;
    services.hapticPulse = &HostHapticPulse;
    services.hapticPulseHz = &HostHapticPulseHz;
    services.hapticContinuous = &HostHapticContinuous;
    services.setGunHand = &HostSetGunHand;
    services.floorStateSize = static_cast<std::uint32_t>(sizeof(vr::floor::State));
    services.floor = &HostFloor;
    // The game's crosshair hidden while the hand reticle stands in for it (game/ScreenReticle; both renderers' layers ask).
    if (renderer::Capabilities().screenReticleHide) {
        services.hideScreenReticle = &mevr::host::renderer::ScreenReticleHidden;
    }
    services.secondEyeIsReplay = &render_levers::SecondEyeIsReplay;  // v43: false where sharePass stands down
    return services;
}
// v17: the comfort vignette's darkness (plugin/Vignette, a quad of ours on either renderer).
void HostSetVignette(float amount) {
    vignette::SetTarget(amount);
}
HostServices WithVignette(HostServices services) {
    services.setVignette = &HostSetVignette;
    return services;
}
void HostSetSight(vr::sights::Sight const* sight) {
    if (sight != nullptr) {
        vr::sights::Publish(*sight);
    } else {
        vr::sights::Reset();
    }
}
std::uint32_t HostSightView() {
    return vr::sights::LatestView();
}
HostServices WithSights(HostServices services) {
    services.sightSize = static_cast<std::uint32_t>(sizeof(vr::sights::Sight));
    services.setSight = &HostSetSight;
    services.sightView = &HostSightView;
    return services;
}
HostServices WithPowerWheel(HostServices services) {
    services.powerWheelSize = static_cast<std::uint32_t>(sizeof(vr::power_wheel::View));
    services.setPowerWheel = [](vr::power_wheel::View const* view) {
        vr::power_wheel::Publish(view != nullptr ? *view : vr::power_wheel::View{});
    };
    services.powerLockSize = static_cast<std::uint32_t>(sizeof(vr::power_wheel::LockView));
    services.setPowerLock = [](vr::power_wheel::LockView const* view) {
        vr::power_wheel::PublishLock(view != nullptr ? *view : vr::power_wheel::LockView{});
    };
    return services;
}
// The pad mapping with the mod's flags (plugin/PadMerge, both hosts): v7 the support grip and the flags it carries (the
// holsters', the squad's, comfort's ...), v9 the right grip's report, v11 the left grip's.
void HostSetSupportGrip(float distanceMeters, float acquireMeters, float releaseMeters, std::uint32_t flags) {
    pad_merge::SetSupportGrip(distanceMeters, acquireMeters, releaseMeters, flags);
}
bool HostSupportGripHeld() {
    return pad_merge::SupportGripHeld();
}
std::uint32_t HostRightGripFree() {
    return pad_merge::RightGripFree();
}
std::uint32_t HostLeftGripAway() {
    return pad_merge::LeftGripAway();
}
// v22: HUD pieces on the body (game/HudPieces; plugin/HudPieceLayers, research/41), where the renderer's HUD panel takes
// the gameplay HUD (renderer::Capabilities().hudPieces: every game's since lane BETA12 gave ME3 its bands).
void HostSetHudPieces(vr::hud_pieces::Pieces const* pieces) {
    if (pieces != nullptr) {
        vr::hud_pieces::Publish(*pieces);
    } else {
        vr::hud_pieces::Reset();
    }
}
HostServices WithHudPieces(HostServices services) {
    // Every host's overlays also read the same publication for the omni-tool's wrist tap: Shepard's drawn arms (the target on
    // his forearm, his fingertip) and whether a gun is out (plugin/MenusLe2; lane OMN1, research/57 section 10).
    if (!renderer::Capabilities().hudPieces) {
        return services;
    }
    services.hudPiecesSize = static_cast<std::uint32_t>(sizeof(vr::hud_pieces::Pieces));
    services.setHudPieces = &HostSetHudPieces;
    return services;
}
// v36: the pawn's floor for the floor lock (game/Player's sample; plugin/FloorLock on both hosts, research/58).
HostServices WithFloorLock(HostServices services) {
    services.floorLockSampleSize = static_cast<std::uint32_t>(sizeof(vr::floor_lock::PawnSample));
    services.setFloorLockSample = &floor_lock::SetPawn;
    return services;
}
HostServices WithPadMerge(HostServices services) {
    services.setSupportGrip = &HostSetSupportGrip;
    services.supportGripHeld = &HostSupportGripHeld;
    services.rightGripFree = &HostRightGripFree;
    services.leftGripAway = &HostLeftGripAway;
    return services;
}
// Forgetting what the mod set in the renderer's services: hand aim off (the renderer's own aim back), no aim ray, no
// vibration, the vignette faded out, the pad mapping without the mod's flags (no two-handed grip, no grip kept).
void ForgetRendererModState() {
    pad_merge::ForgetSupportGrip();
    floor_lock::SetPawn(nullptr);
    vr::hud_pieces::Reset();  // the weapon panel back on the HUD (the wrist piece needs no mod)
    vr::interact::Reset();
#if defined(MEVR_WITH_HALCYON_LE3)
    halcyon_le3::SetTraversalPresentation(nullptr);
#endif
    vr::sights::Reset();
    vignette::Forget();
    renderer::SetModHandAim(false);
    vr::aim_ray::Reset();
    xr_host::ForgetHaptics();
    traversal_cue::Forget();  // every Halcyon host draws its blink (LE1's: a knockdown's dip, research/76 section 10.2)
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    vr::scope_capture::Reset();  // the scope's picture goes back to the eye copy (LE1's: ForgetLe1ModState)
#endif
}
#endif

#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
// v40: the shared traversal cue and blink on every Halcyon host (LE1's since lane NAS3: a knockdown's dip; it has no traversal).
HostServices WithTraversal(HostServices services) {
    services.traversalCueSize = static_cast<std::uint32_t>(sizeof(vr::traversal::Cue));
    services.setTraversal = &traversal_cue::Set;
    return services;
}
#endif

#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || (defined(MEVR_WITH_HALCYON_LE3) && defined(MEVR_WITH_MAIN_MENU))
void HostSetVoiceListen(int on) {
    host::voice::SetListen(on);
}
bool HostTakeVoiceLine(vr::voice::Line* out) {
    return host::voice::TakeLine(out);
}
void HostVoiceState(vr::voice::State* out) {
    host::voice::GetState(out);
}
void HostSetVoiceKeyterms(char const* terms) {
    host::voice::SetKeyterms(terms);
}
void HostVoiceCommand(char const* line) {
    host::voice::Command(line);
}
std::uint32_t HostAskVoiceModel(char const* prefix, char const* rest, char const* gbnf) {
    return host::voice_model::Ask(prefix, rest, gbnf);
}
bool HostTakeVoiceModelAnswer(std::uint32_t* id, char* text, std::uint32_t capacity, std::uint32_t* ms) {
    return host::voice_model::TakeAnswer(id, text, capacity, ms);
}
HostServices WithVoice(HostServices services) {
    services.voiceLineSize = static_cast<std::uint32_t>(sizeof(vr::voice::Line));  // v31: voice orders (research/54)
    services.voiceStateSize = static_cast<std::uint32_t>(sizeof(vr::voice::State));
    services.setVoiceListen = &HostSetVoiceListen;
    services.takeVoiceLine = &HostTakeVoiceLine;
    services.voiceState = &HostVoiceState;
    services.setVoiceKeyterms = &HostSetVoiceKeyterms;
    services.voiceCommand = &HostVoiceCommand;
    services.askVoiceModel = &HostAskVoiceModel;
    services.takeVoiceModelAnswer = &HostTakeVoiceModelAnswer;
    return services;
}
#endif

#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
// v26: the galaxy hologram (core/vr/GalaxyHologram, plugin/GalaxyHologram, research/51 section 8).
void HostSetGalaxyHologram(vr::galaxy_holo::Scene const* scene) {
    if (scene != nullptr) {
        vr::galaxy_holo::Publish(*scene);
    } else {
        vr::galaxy_holo::Forget();
    }
}
bool HostTakeGalaxyPick(std::uint32_t* id) {
    auto const pick = vr::galaxy_holo::TakePick();
    if (pick && id != nullptr) {
        *id = *pick;
    }
    return pick.has_value();
}
HostServices WithGalaxyHologram(HostServices services) {
    services.galaxyHologramSize = static_cast<std::uint32_t>(sizeof(vr::galaxy_holo::Scene));
    services.setGalaxyHologram = &HostSetGalaxyHologram;
    services.takeGalaxyPick = &HostTakeGalaxyPick;
    return services;
}
#endif

#if defined(MEVR_WITH_HALCYON)
void HostSetWheelPanel(vr::squad_menu::wheel::Panel const* panel) {
    if (panel != nullptr) {
        vr::squad_menu::wheel::PublishPanel(*panel);
    } else {
        vr::squad_menu::wheel::ResetPanel();
    }
}
void HostCalibration(vr::calibration::HostState* out) {
    calibration::HostStateOut(out);
}
std::uint32_t HostMainMenu() {
#if defined(MEVR_WITH_MAIN_MENU)
    return main_menu::ModFlags();
#else
    return 0;
#endif
}
// v19: our main menu's Game menu and Holster buttons, done by the mod on the game thread (game/GameMenuRequest).
std::uint32_t HostTakeGameMenuRequest() {
#if defined(MEVR_WITH_MAIN_MENU)
    return static_cast<std::uint32_t>(main_menu::TakeGameRequest());
#else
    return 0;
#endif
}
HostServices WithGameMenuRequest(HostServices services) {
    services.takeGameMenuRequest = &HostTakeGameMenuRequest;
    return services;
}
#endif
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
// v20: the scope's real zoomed render (game/ScopeCapture, plugin/ScopeCaptureSource, research/39), every game's host.
void HostSetScopeCapture(vr::scope_capture::Capture const* capture) {
    if (capture != nullptr) {
        vr::scope_capture::Publish(*capture);
    } else {
        vr::scope_capture::Reset();
    }
}
HostServices WithScopeCapture(HostServices services) {
    services.scopeCaptureSize = static_cast<std::uint32_t>(sizeof(vr::scope_capture::Capture));
    services.setScopeCapture = &HostSetScopeCapture;
    return services;
}
// v24: the spectator camera, the streamer view (game/Spectator, plugin/Spectator, research/49), every game's host since 2026-11-23;
// v47: the eyes' fields for its fovDeg = auto.
void HostSetSpectator(vr::spectator::Frame const* frame) {
    if (frame != nullptr) {
        vr::spectator::Publish(*frame);
    } else {
        vr::spectator::Reset();
    }
}
bool HostEyeFovs(XrFovf* leftRight) {
    auto const fovs = vr::spectator::EyeFovs();
    if (leftRight == nullptr || !fovs) {
        return false;
    }
    leftRight[0] = fovs->first;
    leftRight[1] = fovs->second;
    return true;
}
HostServices WithSpectator(HostServices services) {
    services.spectatorSize = static_cast<std::uint32_t>(sizeof(vr::spectator::Frame));
    services.setSpectator = &HostSetSpectator;
    services.eyeFovs = &HostEyeFovs;
    return services;
}
#endif
#if defined(MEVR_WITH_HALCYON)
void HostSetInteractLabel(vr::interact::Label const* label) {
    if (label != nullptr) {
        vr::interact::Publish(*label);
    } else {
        vr::interact::Reset();
    }
}
HostServices WithInteractLabel(HostServices services) {
    services.interactLabelSize = static_cast<std::uint32_t>(sizeof(vr::interact::Label));
    services.setInteractLabel = &HostSetInteractLabel;
    return services;
}
// v23: physical Mako controls (game/MakoControls, plugin/HalcyonOverlays, research/46).
void HostSetMakoControls(vr::mako_controls::View const* view) {
    if (view != nullptr) {
        vr::mako_controls::Publish(*view);
    } else {
        vr::mako_controls::Reset();
    }
}
HostServices WithMakoControls(HostServices services) {
    services.makoControlsSize = static_cast<std::uint32_t>(sizeof(vr::mako_controls::View));
    services.setMakoControls = &HostSetMakoControls;
    return services;
}
// v25: the galaxy map as a hologram (game/GalaxyMap, research/51).
void HostSetGalaxyMap(vr::galaxy_map::View const* view) {
    if (view != nullptr) {
        vr::galaxy_map::Publish(*view);
    } else {
        vr::galaxy_map::Reset();
    }
}
// v27: the game's screens in the room (core/vr/WorldUi, plugin/WorldUi, research/53).
void HostSetWorldUi(vr::world_ui::State const* state) {
    world_ui::Publish(state);
}
std::uint32_t HostTakeGameUiRequest() {
#if defined(MEVR_WITH_MAIN_MENU)
    return main_menu::TakeGameRequestValue();
#else
    return 0;
#endif
}
HostServices WithWorldUi(HostServices services) {
    services.worldUiSize = static_cast<std::uint32_t>(sizeof(vr::world_ui::State));
    services.setWorldUi = &HostSetWorldUi;
    services.takeGameUiRequest = &HostTakeGameUiRequest;
    services.reserveWorldUi = &world_ui::Reserve;
    services.logWorldUiStats = &world_ui::LogStats;
    return services;
}
HostServices WithGalaxyMap(HostServices services) {
    services.galaxyMapSize = static_cast<std::uint32_t>(sizeof(vr::galaxy_map::View));
    services.setGalaxyMap = &HostSetGalaxyMap;
    return services;
}
std::uint32_t HostTakeGuiEvents(std::uint8_t* events, std::uint32_t capacity) {
    return host::game_pointer::TakeGuiEvents(events, capacity);
}
void HostSetConversationWorld(vr::conversation_world::State const* state) {
    if (state != nullptr && state->size == sizeof(vr::conversation_world::State)) {
        vr::conversation_world::Publish(*state);
    } else {
        vr::conversation_world::Reset();
    }
}
HostServices WithLe1ExtraUi(HostServices services) {
    services.publishCameraOffset = [](double forward, double right, double up) {
        vr::camera_diagnostic::gCameraDiagnostic.Publish(forward, right, up, GetTickCount64());
    };
    services.takeGuiEvents = &HostTakeGuiEvents;  // v30: the game pointer's input as GuiKey events (research/57 section 6)
    services.conversationWorldSize = static_cast<std::uint32_t>(sizeof(vr::conversation_world::State));  // v33 (research/59)
    services.setConversationWorld = &HostSetConversationWorld;
    services.motionBlurProtected = &motion_blur_guard::ProtectsGameplay;
#if defined(MEVR_WITH_MAIN_MENU)
    services.thespianPanelSize = static_cast<std::uint32_t>(sizeof(vr::thespian::Panel));  // v39: Thespian mode's panel (research/70)
    services.setThespian = &thespian::SetPanel;
#endif
    return services;
}
// LE1's host modules' own services (the wheel panel, the calibration, our main menu): LE1's host only until the modules
// come over to LE2 (M3, M4).
HostServices WithLe1Modules(HostServices services) {
    services.wheelPanelSize = static_cast<std::uint32_t>(sizeof(vr::squad_menu::wheel::Panel));
    services.setWheelPanel = &HostSetWheelPanel;
    services.calibrationStateSize = static_cast<std::uint32_t>(sizeof(vr::calibration::HostState));
    services.calibration = &HostCalibration;
    services.mainMenu = &HostMainMenu;
    services.blankedCaptureSize = static_cast<std::uint32_t>(sizeof(vr::scene_capture::BlankedTarget));
    services.setBlankedCaptures = &ui_world_figure::SetBlankedCaptures;
    return services;
}
// A mod that's gone can't aim: the wheel panel settings go, the pad mapping forgets the two-handed grip
// (the grip holding the gun, the game's wheel's controls), the scope, prompt, HUD pieces, Mako controls, spectator and the
// game's screens go back to the renderer's own (ForgetRendererModState: Halcyon's head aim back, no reticle, no vibration).
void ForgetLe1ModState() {
    vr::camera_diagnostic::gCameraDiagnostic.Reset();
    vr::squad_menu::wheel::ResetPanel();
    vr::scope_capture::Reset();  // the scope's picture goes back to the eye copy
    vr::interact::Reset();  // no prompt at the object without the mod
    vr::mako_controls::Reset();  // no lever or stick without the mod
    vr::spectator::Reset();      // the desktop window gets Halcyon's mirror back
    world_ui::Forget();         // the game's screens and pending ownership go back to Halcyon's panel
    ui_world_figure::SetBlankedCaptures(nullptr, 0);
}
#endif

#if (defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)) && defined(MEVR_WITH_MAIN_MENU)
// LE2 (M4, research/le2-menus.md): our main menu and the guided calibration, as LE1's WithLe1Modules and
// WithGameMenuRequest give them: v15 the calibration's state, v16 the menu's state, v19 its Game menu and Holster buttons.
void HostCalibration(vr::calibration::HostState* out) {
    calibration::HostStateOut(out);
}
std::uint32_t HostMainMenu() {
    return main_menu::ModFlags();
}
std::uint32_t HostTakeGameMenuRequest() {
    return static_cast<std::uint32_t>(main_menu::TakeGameRequest());
}
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
// M4.3 (research/le2-menus.md "ME2's screens on the wrist"; ME3: research/le3-native-gui.md "The game's screens on ME3"): the
// game's screens on the wrist, as LE1's WithWorldUi gives them (v27 setWorldUi, v34 reserveWorldUi, the rail's requests with
// their origin).
void HostSetWorldUi(vr::world_ui::State const* state) {
    world_ui::Publish(state);
}
std::uint32_t HostTakeGameUiRequest() {
    return main_menu::TakeGameRequestValue();
}
#endif
// The game pointer's input as the game's own GUI events (v30, research/57 section 6), on both sequels: the mod's
// game/GuiCursor translates the shared queue into each game's BioGuiEvents (ME3: research/le3-native-gui.md) and polls it
// only while its native GuiKey contract is ready, so a missing consumer keeps GamePointer's SendInput fallback.
std::uint32_t HostTakeGuiEvents(std::uint8_t* events, std::uint32_t capacity) {
    return game_pointer::TakeGuiEvents(events, capacity);
}
HostServices WithMenus(HostServices services) {
    services.calibrationStateSize = static_cast<std::uint32_t>(sizeof(vr::calibration::HostState));
    services.calibration = &HostCalibration;
    services.mainMenu = &HostMainMenu;
    services.takeGameMenuRequest = &HostTakeGameMenuRequest;
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    services.worldUiSize = static_cast<std::uint32_t>(sizeof(vr::world_ui::State));
    services.setWorldUi = &HostSetWorldUi;
    services.takeGameUiRequest = &HostTakeGameUiRequest;
    services.reserveWorldUi = &world_ui::Reserve;
    services.logWorldUiStats = &world_ui::LogStats;
#endif
    services.takeGuiEvents = &HostTakeGuiEvents;
    services.setGameMenuOffers = &main_menu::NoteGameMenuOffers;  // v44: whether the top bar's Leave would act (research/28)
    return services;
}
#endif

// One builder for every game's host (docs/le2-continuation-plan.md M2.5): the base, the crash breadcrumbs, the renderer's
// services where Halcyon's renderer (either game's) is in the host, and LE1's host modules' where they are linked. A module
// that comes over to LE2 moves its With* out of the LE1-only list.
HostServices BuildServices() {
    HostServices services = WithCrashBreadcrumbs(BaseServices());
    if (engine::DevelopmentEngineProbe()) return services;
#if defined(MEVR_WITH_HALCYON_LE3)
    // Shared layers now consume these publications. Native/headset acceptance remains separate.
    services = WithGalaxyHologram(services);
    services.motionBlurProtected = &motion_blur_guard::ProtectsGameplay;
    services = WithTraversal(WithFloorLock(WithHudPieces(WithPadMerge(WithSights(WithVignette(WithRenderer(services)))))));
#if defined(MEVR_WITH_MAIN_MENU)
    services = WithVoice(services);
#endif
    services.traversalPresentationSize = static_cast<std::uint32_t>(sizeof(vr::traversal::Presentation));
    services.setTraversalPresentation = &halcyon_le3::SetTraversalPresentation;
    services.thespianInputBlocked = &halcyon_le3::ThespianInputBlocked;
    // The scope's zoomed render (game/ScopeCapture): the mod's own scene capture, sampled by SightLayers; else the eye tap.
    services = WithScopeCapture(services);
#endif
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2)
    services = WithVoice(WithFloorLock(WithHudPieces(WithPadMerge(WithSights(WithVignette(WithRenderer(services)))))));  // both renderers' modules
#endif
#if defined(MEVR_WITH_HALCYON)
    services = WithTraversal(services);  // LE1: the blink only (a knockdown's dip); the sequels add it below
#endif
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    services = WithPowerWheel(WithSpectator(services));  // the streamer view on every game (research/49, 2026-11-23)
    services.squadPlaceSize = static_cast<std::uint32_t>(sizeof(vr::squad_place::View));
    services.setSquadPlace = [](vr::squad_place::View const* view) {
        vr::squad_place::Publish(view != nullptr && view->size == sizeof(vr::squad_place::View) ? *view : vr::squad_place::View{});
    };
    // v51: the squad's power wheel at the right hand (core/vr/SquadPowerWheel), drawn on squad placement's canvas.
    services.squadPowerWheelSize = static_cast<std::uint32_t>(sizeof(vr::squad_power_wheel::View));
    services.setSquadPowerWheel = [](vr::squad_power_wheel::View const* view) {
        vr::squad_power_wheel::Publish(
            view != nullptr && view->size == sizeof(vr::squad_power_wheel::View) ? *view : vr::squad_power_wheel::View{});
    };
    services.vfxSize = static_cast<std::uint32_t>(sizeof(vr::vfx::DashEvent));   // v45: the power VFX (research/86 section 9.7)
    services.setVfx = &vfx::Set;
    services.vfxHandSize = static_cast<std::uint32_t>(sizeof(vr::vfx::HandEvent));   // v46: the biotic hand (research/88 section 7)
    services.setVfxHand = &vfx::SetHand;
    services.vfxBoltSize = static_cast<std::uint32_t>(sizeof(vr::vfx::bolt::Event));  // v48: the bolt (research/86 section 10.7)
    services.setVfxBolt = &vfx::SetBolt;
    services.armShellPointSize = static_cast<std::uint32_t>(sizeof(vr::vfx::ShellPoint));  // v52: the arm's shell (research/106 section 9)
    services.setArmShell = &vfx::SetArmShell;
#endif
#if defined(MEVR_WITH_HALCYON_LE2)
    services.motionBlurProtected = &motion_blur_guard::ProtectsGameplay;  // the menu-return reapply stands down while it protects
    if (engine::SkycabInstalled()) {
        services.findIndexBuffer = &index_edit::Find;   // v53: the skycab's hidden triangles (game/SkycarHide, research/130)
        services.editIndexBuffer = &index_edit::Queue;
        services.copyVertexBuffer = &index_edit::Copy;   // v54: the console's faces in our material (game/SkycarRestyle, research/130 5g)
        services.armVertexFill = &index_edit::ArmFill;
        services.vertexFillsDone = &index_edit::Fills;
    }
    services.setSkycarTaxi = &ME2VR::EngineProbe::SetAttachedSkycar;
    services.setSkycarCinematicMenu = &skycar::SetCinematicMenu;
    services.readSkycarSeat = [](vr::skycar_seat::Frame* frame) {
        return firewalker_driver::Read(frame) || skycar::ReadDriverSeat(frame);
    };
    services = WithTraversal(services);
    services = WithGalaxyHologram(services);  // the galaxy map over the CIC's projector (game/GalaxyProjectorFlow, the shared host)
    services = WithScopeCapture(services);    // the scope's zoomed render (game/ScopeCapture), as LE1's and LE3's
#endif
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    services.interactLabelSize = static_cast<std::uint32_t>(sizeof(vr::interact::Label));
    services.setInteractLabel = [](vr::interact::Label const* label) {
        if (label != nullptr && label->size == sizeof(vr::interact::Label)) vr::interact::Publish(*label);
        else vr::interact::Reset();
    };
#endif
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    // v33's conversations in the world (ME1's research/59): the sequels' T49 (ME3 the owner's 2026-11-19 slice, ME2 lane FPC); the
    // renderer reads it through MevrSeams::ConversationInWorld and WorldViewHoldBegin (plugin/WorldUi).
    services.conversationWorldSize = static_cast<std::uint32_t>(sizeof(vr::conversation_world::State));
    services.setConversationWorld = [](vr::conversation_world::State const* state) {
        if (state != nullptr && state->size == sizeof(vr::conversation_world::State)) vr::conversation_world::Publish(*state);
        else vr::conversation_world::Reset();
    };
#endif
#if defined(MEVR_WITH_HALCYON)
    services = WithLe1ExtraUi(WithWorldUi(WithGalaxyHologram(WithGalaxyMap(WithMakoControls(
        WithInteractLabel(WithScopeCapture(WithGameMenuRequest(WithLe1Modules(services)))))))));
#endif
#if (defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)) && defined(MEVR_WITH_MAIN_MENU)
    services = WithMenus(services);  // our main menu and the calibration on LE2 (M4)
    services.thespianPanelSize = static_cast<std::uint32_t>(sizeof(vr::thespian::Panel));
    services.setThespian = &thespian::SetPanel;
#endif
    return services;
}
HostServices gServices{};
bool gServicesBuilt = false;

HostServices const& EnsureServices() {
    if (!gServicesBuilt) {
        gServices = BuildServices();
        gServicesBuilt = true;
    }
    return gServices;
}

void ForgetModState() {
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || (defined(MEVR_WITH_HALCYON_LE3) && defined(MEVR_WITH_MAIN_MENU))
    host::voice::SetListen(0); // also release a crashed/unloaded mod's microphone claim
#endif
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    ForgetRendererModState();
    vr::power_wheel::Publish({});
    vr::power_wheel::PublishLock({});
    vr::squad_place::Publish({});
    vr::squad_power_wheel::Publish({});
    vr::spectator::Reset();
    vr::galaxy_holo::Forget();
    vr::conversation_world::Reset();  // a conversation shown in the world by the mod that unloaded
    vfx::Set(nullptr);
    vfx::SetHand(nullptr);
    vfx::SetBolt(nullptr);
    vfx::SetArmShell(nullptr, nullptr, 0);
#endif
#if defined(MEVR_WITH_HALCYON)
    ForgetLe1ModState();
    vr::galaxy_map::Reset();
#if defined(MEVR_WITH_MAIN_MENU)
    thespian::SetPanel(nullptr);
#endif
#endif
#if defined(MEVR_WITH_HALCYON_LE2)
    ME2VR::EngineProbe::SetAttachedSkycar(0);
    skycar::SetCinematicMenu(false);
#endif
#if (defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)) && defined(MEVR_WITH_MAIN_MENU)
    world_ui::Forget();  // ME2's screens and pending ownership go back to Halcyon's flat panel (M4.3)
    main_menu::NoteGameMenuOffers(0);
    thespian::SetPanel(nullptr);
#endif
}
loader::spi::Interface* gSpi = nullptr;

} // namespace

void SetProcessExiting() {
    gProcessExiting.store(true);
}

void StopWorkersForUnload() {
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || (defined(MEVR_WITH_HALCYON_LE3) && defined(MEVR_WITH_MAIN_MENU))
    host::voice::Shutdown();  // its capture and worker threads, before the DLLs unload
    host::voice_model::Shutdown();
#endif
}

void SignalStopForDetach() {
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || (defined(MEVR_WITH_HALCYON_LE3) && defined(MEVR_WITH_MAIN_MENU))
    host::voice::SignalStop();
    host::voice_model::SignalStop();
#endif
}

bool ProcessExiting() {
    return gProcessExiting.load();
}

#if defined(MEVR_MONOLITHIC)

namespace {
bool gModActive = false;
}

void Start(loader::spi::Interface* spi) {
    gSpi = spi;
    gModActive = MevrModStartup(gSpi, &EnsureServices());
    if (gModActive) {
        present::SetCallback(&MevrModOnPresent);
    }
}

void Tick(float deltaSeconds) {
    if (gModActive) {
        MevrModTick(deltaSeconds);
    }
}

void Stop() {
    if (gModActive) {
        present::SetCallback(nullptr);
        MevrModShutdown();
        gModActive = false;
    }
    ForgetModState();
    (void)TakeKeepReason();  // nothing to unload: host and mod are one module
}

#else // hot reload

namespace {

namespace fs = std::filesystem;

constexpr double kPollSeconds = 0.5;

struct LoadedMod {
    HMODULE module = nullptr;
    fs::path shadowPath;  // the generation's image, in its own folder (core/ShadowGenerations.hpp)
    MevrModTickFn tick = nullptr;
    MevrModShutdownFn shutdown = nullptr;
    MevrModPrepareUnloadFn prepareUnload = nullptr; // optional: old generations have no preflight
};

LoadedMod gMod;
fs::path gSourcePath;
fs::path gShadowDir;
FILETIME gLoadedStamp{};
FILETIME gPendingStamp{};
bool gHavePending = false;
double gPollTimer = 0.0;
unsigned gGeneration = 0;
bool gUnloadDeferred = false;
std::string gLaunchStamp = "00000000-000000";  // the host's start, local time: each generation's folder name
// A generation's PDB the first copy couldn't take (the linker's PDB still held): asked again each poll for 30 s.
struct PendingPdb {
    fs::path from;
    fs::path to;
    double secondsLeft = 0.0;
};
std::optional<PendingPdb> gPendingPdb;

fs::path HostDirectory() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&HostDirectory), &self);
    wchar_t buffer[MAX_PATH]{};
    GetModuleFileNameW(self, buffer, MAX_PATH);
    return fs::path(buffer).parent_path();
}

fs::path ResolveSourcePath() {
    fs::path const dir = HostDirectory();
    fs::path const pointer = dir / (MEVR_GAME_NAME_W L"MEVR.modpath");
    std::ifstream in(pointer);
    std::string line;
    if (in && std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (!line.empty()) {
            return fs::path(std::u8string(line.begin(), line.end()));
        }
    }
    return dir / (MEVR_GAME_NAME_W L"MEVR_mod.dll");
}

bool ReadStamp(FILETIME& out) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(gSourcePath.c_str(), GetFileExInfoStandard, &data)) {
        return false;
    }
    out = data.ftLastWriteTime;
    return true;
}

bool SameStamp(FILETIME const& a, FILETIME const& b) {
    return CompareFileTime(&a, &b) == 0;
}

// Keeps a module mapped until the process ends, whatever FreeLibrary calls follow.
void Pin(HMODULE module) {
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(module), &pinned)) {
        log::Warn("pinning the old mod DLL failed (error {}); it stays loaded anyway (never freed)", GetLastError());
    }
}

// The crash reports' text (their module column names a generation's image): what the shadow cleanup keeps.
std::string CrashReportsText() {
    std::string text;
    for (wchar_t const* name : {L"crash-breadcrumbs.txt", L"crash-breadcrumbs.prev.txt", L"crash-firstchance.txt",
             L"crash-firstchance.prev.txt", L"crash-exit.txt", L"crash-exit.prev.txt"}) {
        std::ifstream in(gShadowDir.parent_path() / name, std::ios::binary);
        if (in) {
            text.append(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            text.push_back('\n');
        }
    }
    return text;
}

// Keeps the newest generations of this game and every one a crash report names; an older host's flat shadow copies
// (`<GAME>MEVR_mod.<N>.dll`, any game) go. Folders still mapped (a pinned generation, another running game's) fail to go
// and are skipped.
void PruneShadowDirectory() {
    std::error_code ec;
    fs::create_directories(gShadowDir, ec);
    std::vector<std::string> folders;
    for (auto const& entry : fs::directory_iterator(gShadowDir, ec)) {
        std::error_code entryEc;
        if (entry.is_directory(entryEc)) {
            folders.push_back(ini::Utf8(entry.path().filename()));
        } else {
            fs::remove(entry.path(), entryEc);  // leftovers of the flat layout; locked ones are skipped
        }
    }
    std::string const crashText = CrashReportsText();
    unsigned removed = 0;
    for (std::string const& name : shadow::ToRemove(folders, MEVR_GAME_NAME_A, crashText)) {
        std::error_code removeEc;
        if (fs::remove_all(gShadowDir / name, removeEc) != static_cast<std::uintmax_t>(-1) && !removeEc) {
            ++removed;
        }
    }
    if (removed > 0) {
        log::Info("hot reload: {} older mod generation(s) removed from {} (kept: the newest {} and any a crash report names)",
            removed, ini::Utf8(gShadowDir), shadow::kKeepGenerations);
    }
}

// The generation's PDB beside its image, under the name the image's CodeView record gives, and generation.txt.
void KeepSymbols(fs::path const& folder, fs::path const& image) {
    std::vector<std::uint8_t> bytes;
    {
        std::ifstream in(image, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    std::optional<shadow::CodeView> const cv = shadow::ReadCodeView(bytes);
    std::string note;
    std::string const pdbName = cv ? shadow::FileNameOf(cv->pdb) : std::string();
    if (pdbName.empty()) {
        note = "the image names no PDB";
    } else {
        fs::path const from = gSourcePath.parent_path() / fs::path(std::u8string(pdbName.begin(), pdbName.end()));
        fs::path const to = folder / from.filename();
        if (CopyFileW(from.c_str(), to.c_str(), FALSE)) {
            note = std::format("with its PDB {} ({})", pdbName, shadow::StoreKey(*cv));
        } else {
            DWORD const error = GetLastError();
            note = std::format("its PDB {} ({}) not copied yet (error {}): asked again for 30 s", pdbName,
                shadow::StoreKey(*cv), error);
            gPendingPdb = PendingPdb{from, to, 30.0};
        }
    }
    std::ofstream info(folder / L"generation.txt", std::ios::binary);
    info << "generation " << gGeneration << "\nlaunch " << gLaunchStamp << "\nprocess " << GetCurrentProcessId()
         << "\nsource " << ini::Utf8(gSourcePath) << "\nimage " << ini::Utf8(image.filename()) << "\npdb "
         << (pdbName.empty() ? std::string("(none)") : pdbName) << "\nkey " << (cv ? shadow::StoreKey(*cv) : std::string("(none)"))
         << "\n";
    log::Info("hot reload: generation {} kept in {} {}", gGeneration, ini::Utf8(folder), note);
}

void RetryPendingPdb(double seconds) {
    if (!gPendingPdb) {
        return;
    }
    if (CopyFileW(gPendingPdb->from.c_str(), gPendingPdb->to.c_str(), FALSE)) {
        log::Info("hot reload: the PDB {} kept beside its generation", ini::Utf8(gPendingPdb->to));
        gPendingPdb.reset();
        return;
    }
    gPendingPdb->secondsLeft -= seconds;
    if (gPendingPdb->secondsLeft <= 0.0) {
        log::Warn("hot reload: the PDB {} was never copied (error {}): this generation's frames won't resolve",
            ini::Utf8(gPendingPdb->from), GetLastError());
        gPendingPdb.reset();
    }
}

bool Unload() {
    if (gMod.module == nullptr) {
        return true;
    }
    // A refusal leaves all callbacks, state and ticks intact. Pinning after shutdown is
    // different: it keeps code mapped but cannot retry an owned game-state restoration.
    if (!gProcessExiting.load() && gMod.prepareUnload != nullptr && !gMod.prepareUnload()) {
        if (!gUnloadDeferred) log::Warn("mod reload deferred: current generation has pending native restoration");
        gUnloadDeferred = true;
        return false;
    }
    gUnloadDeferred = false;
    // Waits for the render thread to leave the mod's present callback.
    present::SetCallback(nullptr);
    if (gMod.shutdown != nullptr) {
        gMod.shutdown();
    }
    ForgetModState();
    // The mod clears its ProcessEvent callback in its shutdown; make sure (an older or half-started
    // mod), since nothing may call into the DLL once it's freed.
    HostSetProcessEventCallback(nullptr);
    std::string const keepReason = TakeKeepReason();
    if (gProcessExiting.load()) {
        // Windows unloads it with the process. Freeing it now could pull code out from under a
        // thread that's still in a hook and never gets to leave.
        log::Info("mod shut down for exit; its DLL stays mapped");
    } else if (!keepReason.empty()) {
        Pin(gMod.module);
        log::Error("mod generation {} STAYS LOADED (pinned, not unloaded): {}. Its hooks may still run its code; "
                   "restart the game when convenient", gGeneration, keepReason);
        // The shadow copy is locked while mapped; the next session's cleanup removes it.
    } else {
        // The generation's folder stays for crash triage (its image and PDB); PruneShadowDirectory bounds them.
        FreeLibrary(gMod.module);
    }
    gMod = {};
    return true;
}

enum class LoadResult { Loaded, CopyFailed, Failed };

// Copies the DLL so the original stays writable for the next build, then loads the copy. Each generation in a folder
// of its own with its PDB (core/ShadowGenerations.hpp), kept after it unloads.
LoadResult Load() {
    std::string const name = shadow::GenerationName(MEVR_GAME_NAME_A, gLaunchStamp, ++gGeneration);
    fs::path const folder = gShadowDir / name;
    fs::path const shadow = folder / (name + ".dll");
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (!CopyFileW(gSourcePath.c_str(), shadow.c_str(), FALSE)) {
        fs::remove_all(folder, ec);
        return LoadResult::CopyFailed;  // usually the linker still writing; retry next poll
    }

    HMODULE const module = LoadLibraryW(shadow.c_str());
    if (module == nullptr) {
        log::Error("LoadLibrary failed for {} (error {})", ini::Utf8(shadow), GetLastError());
        fs::remove_all(folder, ec);
        return LoadResult::Failed;
    }
    auto const startup = reinterpret_cast<MevrModStartupFn>(GetProcAddress(module, "MevrModStartup"));
    auto const tick = reinterpret_cast<MevrModTickFn>(GetProcAddress(module, "MevrModTick"));
    auto const shutdown = reinterpret_cast<MevrModShutdownFn>(GetProcAddress(module, "MevrModShutdown"));
    auto const onPresent = reinterpret_cast<MevrModOnPresentFn>(GetProcAddress(module, "MevrModOnPresent"));
    auto const prepareUnload = reinterpret_cast<MevrModPrepareUnloadFn>(GetProcAddress(module, "MevrModPrepareUnload"));
    if (startup == nullptr || tick == nullptr || shutdown == nullptr || onPresent == nullptr) {
        log::Error("mod DLL is missing its entry points");
        FreeLibrary(module);
        return LoadResult::Failed;
    }
    if (!startup(gSpi, &EnsureServices())) {
        log::Error("mod startup failed; cleaning up partial registration and waiting for a new build");
        ForgetModState();
        HostSetProcessEventCallback(nullptr);
        std::string const keepReason = TakeKeepReason();
        if (gProcessExiting.load()) {
            log::Info("mod startup failed during exit; its DLL stays mapped");
        } else if (!keepReason.empty()) {
            Pin(module);
            log::Error("failed mod generation {} STAYS LOADED (pinned): {}", gGeneration, keepReason);
        } else {
            FreeLibrary(module);
            fs::remove_all(folder, ec);
        }
        return LoadResult::Failed;
    }
    gMod = {module, shadow, tick, shutdown, prepareUnload};
    present::SetCallback(onPresent);
    log::Info("mod generation {} loaded from {}", gGeneration, ini::Utf8(gSourcePath));
    KeepSymbols(folder, shadow);
    PruneShadowDirectory();
    return LoadResult::Loaded;
}

void CheckForNewBuild() {
    FILETIME stamp{};
    if (!ReadStamp(stamp) || SameStamp(stamp, gLoadedStamp)) {
        gHavePending = false;
        return;
    }
    // Wait until the file has been unchanged for one poll so we don't copy a half-written DLL.
    if (!gHavePending || !SameStamp(stamp, gPendingStamp)) {
        gPendingStamp = stamp;
        gHavePending = true;
        return;
    }
    if (!Unload()) return; // keep the source stamp pending; the existing poll retries
    log::Info("new mod build detected; reloading");
    LoadResult const result = Load();
    if (result == LoadResult::CopyFailed) {
        return;  // stamp not recorded, so the next poll retries
    }
    gLoadedStamp = stamp;
    gHavePending = false;
}

} // namespace

void Start(loader::spi::Interface* spi) {
    gSpi = spi;
    (void)EnsureServices();
    gSourcePath = ResolveSourcePath();

    wchar_t localAppData[MAX_PATH]{};
    DWORD const localLen = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
    gShadowDir = (localLen > 0 && localLen < MAX_PATH ? fs::path(localAppData) : HostDirectory()) / L"MEVR" / L"shadow";
    SYSTEMTIME now{};
    GetLocalTime(&now);
    gLaunchStamp = std::format("{:04}{:02}{:02}-{:02}{:02}{:02}", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
        now.wSecond);
    PruneShadowDirectory();

    log::Info("hot reload: watching {}", ini::Utf8(gSourcePath));
    FILETIME stamp{};
    if (!ReadStamp(stamp)) {
        log::Warn("mod DLL not found yet; it will load when it appears");
        return;
    }
    if (Load() != LoadResult::CopyFailed) {
        gLoadedStamp = stamp;
    }
}

void Tick(float deltaSeconds) {
    gPollTimer += deltaSeconds;
    if (gPollTimer >= kPollSeconds) {
        RetryPendingPdb(gPollTimer);
        gPollTimer = 0.0;
        CheckForNewBuild();
    }
    if (gMod.tick != nullptr) {
        gMod.tick(deltaSeconds);
    }
}

void Stop() {
    Unload();
}

#endif

} // namespace mevr::host
