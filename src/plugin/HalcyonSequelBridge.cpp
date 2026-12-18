// SPDX-License-Identifier: MIT
// Our side of the common seams (src/halcyon/MevrSeams.h) for Halcyon's ME2 and ME3 renderers, written once: the OpenXR
// loader, the session's functions for the test loop and the probe, our controller actions, their vibration and the floor on
// Halcyon's session (plugin/XrHost, shared with LE1's bridge), the view each frame for the mod (core/vr/HostView), the
// motion controllers as Xbox pad 0, the 3D cinema screen, the dip from black and the HUD's draws. As LE1's
// (plugin/HalcyonBridge.cpp), whose behaviour is the reference where the two sequels differed by accident.
//
// What a game alone has is behind its adapter (plugin/HalcyonSequelBridge.hpp's `game`), implemented in
// plugin/HalcyonLe2Bridge.cpp and plugin/HalcyonLe3Bridge.cpp. The layer composition is plugin/SequelOverlays.cpp. The
// seams with one answer for all three games are plugin/Seams.cpp's. Separate from plugin/HalcyonLe2.cpp and HalcyonLe3.cpp:
// the OpenXR SDK's headers and Halcyon's xr_types.h define the same names.

#include "plugin/Spectator.hpp"
#include "plugin/HalcyonSequelBridge.hpp"
#include "core/vr/SettingsFile.hpp"

#if defined(MEVR_WITH_HALCYON_LE2)
#include "halcyon/le2/mevr_bridge.h"
#include "plugin/FirewalkerHotas.hpp"
#include "plugin/FirewalkerDriver.hpp"
#include "plugin/SkycarControls.hpp"
#elif defined(MEVR_WITH_HALCYON_LE3)
#include "halcyon/le3/mevr_bridge.h"
#endif

#include "core/DevChannels.hpp"
#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/d3d11/VideoMemory.hpp"
#include "core/vr/ActionCamera.hpp"
#include "core/vr/CombatStance.hpp"
#include "core/vr/ConversationWorld.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/Handedness.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/InteractLabel.hpp"
#include "engine/GameAdapter.hpp"
#include "game/GamepadMapping.hpp"
#include "plugin/Colour.hpp"
#if defined(MEVR_WITH_HALCYON_LE2)
#include "plugin/IndexEdit.hpp"
#endif
#include "plugin/CrashBreadcrumbs.hpp"
#include "plugin/EyeCopy.hpp"
#include "plugin/FloorLock.hpp"
#include "plugin/ConversationUi.hpp"
#include "plugin/HudPieceLayers.hpp"
#include "plugin/MenusLe2.hpp"
#include "plugin/PadMerge.hpp"
#include "plugin/PerfProbe.hpp"
#include "plugin/QuestPacing.hpp"
#include "plugin/RecenterTilt.hpp"
#include "plugin/Renderer.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "plugin/OverlayComposer.hpp"
#include "plugin/Swapchains.hpp"
#include "plugin/TestLoop.hpp"
#include "plugin/TransitionFade.hpp"
#include "plugin/TraversalCue.hpp"
#include "plugin/Vignette.hpp"
#include "plugin/WheelPanel.hpp"
#include "plugin/WorldPanels.hpp"
#include "plugin/XrHost.hpp"
#if defined(MEVR_WITH_MAIN_MENU)
#include "plugin/Thespian.hpp"
#endif

#include <openxr/openxr.h>

#include <d3d11.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace mevr::host::sequel_bridge {
namespace {

bool gToldFirstSync = false;  // Present thread
bool gLoggedView = false;     // Present thread
// The floor lock's last pass (FloorViewTranslation, game thread): the view is published there while it runs.
std::atomic<std::uint64_t> gFloorTranslatedMs{0};
constexpr std::uint64_t kFloorTranslateQuietMs = 100;

std::mutex gPadMutex;  // the packet numbering below and the adapters' pad state
XINPUT_GAMEPAD gLastPad{};
DWORD gPacket = 0;

sequel_cinema::State gScreen;

GalaxyTable gGalaxy;
std::uint64_t gGalaxyRead = 0;

// LE1's ControllerAimActive (plugin/HalcyonBridge.cpp): when the right controller's aim pose was last tracked.
constexpr std::uint64_t kControllerAimHoldMs = 1000;
std::atomic<std::uint64_t> gRightAimTrackedMs{0};
bool gControllerAim = false;  // Present thread: the last answer, for its log line

// The recenter's one log line (research/trilogy-seams.md "One recenter rule"), Present thread: a recenter replaces the app
// space after the frame's controllers were sampled in the old one (OnFrameBegun comes first in every Halcyon), so that
// frame's layers go in the new space with poses of the old; the next OnFrameBegun samples them in the new one. The line
// says how old the sample was and how many engine ticks (the mod's) began in between: what a drop of the controllers at the
// recenter (ME3's rule until 2026-11-16) would have shown the mod as no controllers.
using Clock = std::chrono::steady_clock;
Clock::time_point gSampledAt{};       // the last OnFrameBegun's sample
void* gSampledSpace = nullptr;        // the app space it was located in
bool gRecenterPending = false;
double gRecenterSampleAgeMs = 0.0;    // the sample's age at the recenter
void* gRecenterOldSpace = nullptr;
Clock::time_point gRecenteredAt{};
std::uint64_t gRecenterTicks = 0;     // crash::gGameTicks at the recenter
bool gRecenterHadSample = false;

// ME1's controller recenter on the sequels (T43, 2026-11-27): the right stick double-clicked (game::gamepad::
// RecenterFromStickClick, counted as Halcyon LE1 counts R3), on the sample the controllers are published with (a replay's
// with its inputs; nothing while our menu or the calibration has the controllers, as the game's pad is neutral then on ME1),
// not while Halcyon's own menu is open. The renderers' own double Back stays for a real pad. Present thread.
mevr::game::gamepad::RecenterClick gRecenterClick;
void StepRecenterClick(mevr::vr::controllers::State const& sample) {
    mevr::game::gamepad::RbClickInput click;
    click.click = sample.active && sample.right.stickClick;
    click.otherClick = sample.active && sample.left.stickClick;
    click.enabled = !mevr::host::renderer::OwnMenuOpen();
    click.nowMs = GetTickCount64();
    if (mevr::game::gamepad::RecenterFromStickClick(gRecenterClick, click)) {
        mevr::log::Info("{}: the right stick double-clicked: recenter (ME1's controller recenter)", game::Get().log);
        mevr::host::renderer::RequestRecenter();
    }
}

// The constant eye (MevrSeams::ConstantFpEye; LE1's in plugin/HalcyonBridge.cpp): the settings, read on the game thread
// (RefreshConstantEye), and the explore mode's HookOffset, remembered on the Present thread. (0, 0, 120) until an Explore
// mode is seen: ME1's package default, ME3's Explore (read 2026-11-18 on the Normandy, lane AU5) and ME2's (its measured eye
// with the renderer's explore Offset).
std::atomic<bool> gConstantEyeOn{true};
std::atomic<bool> gCrouchDropOn{false};
// The headset A/B of the first-person eye's distance from Shepard's face (the owner, 2026-11-18: "Need to validate in headset,
// whatever gets us closest to feeling like we are attached to the body"; research/38 "The sequels' eye distance, an A/B"):
// [Hands] eyeTest 0 today's eye (the renderer's explore row: ME2's 24-29 units ahead of Shepard's head bone, ME3's 34), 1
// halfway, 2 about where ME1's sits (3-5 ahead). The explore eye moves back by that many units along Shepard's facing, and
// through the constant eye every standing mode's with it. The menu's Advanced > Tracking row "Eye position (headset test)".
std::atomic<int> gEyeTest{0};
#if defined(MEVR_WITH_HALCYON_LE3)
constexpr double kEyeTestFullBack = 27.0;  // ME3: 29-34 units ahead of the head bone exploring (lanes AU6, AU9) -> about 4
#else
constexpr double kEyeTestFullBack = 25.0;  // ME2: 24-29 ahead (lanes AU6, AU9: 29 on Save 4) -> about 4
#endif
double EyeTestBack(int step) noexcept {
    return step >= 2 ? kEyeTestFullBack : step == 1 ? kEyeTestFullBack / 2.0 : 0.0;
}
// MevrSeams::HideBodyForAction's [Hands] rollHidesBody (1 by default: the owner's "Yes for now"), read with the constant eye's,
// and what it last answered (a log line on each change).
std::atomic<bool> gRollHidesBody{true};
std::atomic<bool> gActionHidden{false};
// MevrSeams::InterpolateDestinationWritten's [Hands] blendFix (1 by default, as LE1's), read with the constant eye's.
std::atomic<bool> gBlendFixOn{true};
std::mutex gConstantEyeMutex;  // the renderer's writers (the active mode, the blend's endpoints, ME2's prewarm)
mevr::vr::combat_stance::Vec gExploreHook{0.0, 0.0, 120.0};
// What was last logged per mode class (the renderer writes every frame, ME2's prewarm every mode): a line only on a change.
struct ConstantEyeLogged {
    char cls[64] = {};
    float hook[3] = {};
    float offset[3] = {};
    bool crouch = false;
};
ConstantEyeLogged gConstantEyeLogged[24];
int gConstantEyeLoggedCount = 0;

// True when this class's values differ from what was last logged for it (and remembers them).
bool ConstantEyeChanged(char const* cls, float const hook[3], float const offset[3], bool crouch) noexcept {
    ConstantEyeLogged* entry = nullptr;
    for (int i = 0; i < gConstantEyeLoggedCount; ++i) {
        if (std::strcmp(gConstantEyeLogged[i].cls, cls) == 0) {
            entry = &gConstantEyeLogged[i];
            break;
        }
    }
    if (entry == nullptr) {
        if (gConstantEyeLoggedCount >= static_cast<int>(std::size(gConstantEyeLogged))) {
            return false;  // more classes than the table holds: the rest go unlogged
        }
        entry = &gConstantEyeLogged[gConstantEyeLoggedCount++];
        strncpy_s(entry->cls, cls, _TRUNCATE);
    } else {
        bool same = entry->crouch == crouch;
        for (int i = 0; i < 3 && same; ++i) {
            same = std::fabs(entry->hook[i] - hook[i]) <= 0.05f && std::fabs(entry->offset[i] - offset[i]) <= 0.05f;
        }
        if (same) {
            return false;
        }
    }
    std::copy(hook, hook + 3, entry->hook);
    std::copy(offset, offset + 3, entry->offset);
    entry->crouch = crouch;
    return true;
}

} // namespace

bool ControllerAimActive() noexcept {
    std::uint64_t const tracked = gRightAimTrackedMs.load(std::memory_order_relaxed);
    bool const on = renderer::ModHandAim() && tracked != 0 && GetTickCount64() - tracked < kControllerAimHoldMs;
    if (on != gControllerAim) {
        gControllerAim = on;
        mevr::log::Info("{}: {}", game::Get().log, on ? "the right controller aims weapons: the hand reticle is on its aim"
                                                : "controller aim stopped: no hand reticle");
    }
    return on;
}

sequel_cinema::State& Screen() noexcept {
    return gScreen;
}

std::mutex& PadMutex() noexcept {
    return gPadMutex;
}

GalaxyTable const& GalaxyTableSettings() noexcept {
    std::uint64_t const now = GetTickCount64();
    if (gGalaxyRead != 0 && now - gGalaxyRead < 1000) {
        return gGalaxy;
    }
    gGalaxyRead = now;
    auto const file = mevr::vr::settings_file::Load(SettingsPath()).file;
    gGalaxy.enabled = ini::GetNumber(file, "Galaxy", "nativeTable").value_or(0) != 0;
    auto number = [&](char const* key, float fallback, float lo, float hi) {
        auto const value = static_cast<float>(ini::GetNumber(file, "Galaxy", key).value_or(fallback));
        return std::isfinite(value) ? std::clamp(value, lo, hi) : fallback;
    };
    gGalaxy.settings.distanceM = number("tableDistanceM", 0.70f, 0.3f, 3.0f);
    gGalaxy.settings.belowM = number("tableBelowM", 0.45f, 0.1f, 1.5f);
    gGalaxy.settings.radiusM = number("tableRadiusM", 0.48f, 0.2f, 1.5f);
    gGalaxy.settings.tiltDeg = number("worldTiltDeg", 35.0f, 0.0f, 80.0f);
    return gGalaxy;
}

void RefreshConstantEye() noexcept {
    std::wstring const& path = SettingsPath();
    bool const on = path.empty() || mevr::vr::settings_file::Int(L"Hands", L"constantEye", 1, path.c_str()) != 0;
    bool const drop = !path.empty() && mevr::vr::settings_file::Int(L"Hands", L"crouchDrop", 0, path.c_str()) != 0;
    static bool logged = false;
    if (!logged || on != gConstantEyeOn.load(std::memory_order_relaxed) || drop != gCrouchDropOn.load(std::memory_order_relaxed)) {
        logged = true;
        mevr::log::Info("constant eye: {} ([Hands] constantEye = {}, research/38 B); a physical crouch {} ([Hands] crouchDrop = {})",
            on ? "on: every standing on-foot camera mode puts the eye where exploring does" : "off: the renderer's per-mode offsets",
            on ? 1 : 0, drop ? "also gets the game's lower crouch camera" : "lowers the view by the real head only", drop ? 1 : 0);
    }
    gConstantEyeOn.store(on, std::memory_order_relaxed);
    gCrouchDropOn.store(drop, std::memory_order_relaxed);
    int const eyeTest = path.empty() ? 0 : std::clamp(static_cast<int>(mevr::vr::settings_file::Int(L"Hands", L"eyeTest", 0, path.c_str())), 0, 2);
    static int loggedEyeTest = -1;
    if (eyeTest != loggedEyeTest) {
        loggedEyeTest = eyeTest;
        char const* const names[] = {"today's", "halfway to ME1's", "about where ME1's sits"};
        mevr::log::Info("constant eye: the first-person eye {} ([Hands] eyeTest = {}: {:.0f} units back toward Shepard's head from the "
                        "renderer's explore eye; the headset A/B, research/38){}", names[eyeTest], eyeTest, EyeTestBack(eyeTest),
            on ? "" : "; the constant eye is off, so it doesn't apply");
    }
    gEyeTest.store(eyeTest, std::memory_order_relaxed);
    gBlendFixOn.store(path.empty() || mevr::vr::settings_file::Int(L"Hands", L"blendFix", 1, path.c_str()) != 0,
        std::memory_order_relaxed);
    bool const rollHides = path.empty() || mevr::vr::settings_file::Int(L"Hands", L"rollHidesBody", 1, path.c_str()) != 0;
    if (rollHides != gRollHidesBody.exchange(rollHides, std::memory_order_relaxed)) {
        mevr::log::Info("roll: Shepard's body is {} while a roll lasts ([Hands] rollHidesBody = {})", rollHides ? "hidden" : "shown",
            rollHides ? 1 : 0);
    }
}

} // namespace mevr::host::sequel_bridge

namespace MevrSeams {

namespace sb = mevr::host::sequel_bridge;

void* StaticXrGetInstanceProcAddr() noexcept {
    return reinterpret_cast<void*>(&xrGetInstanceProcAddr);
}

// The constant eye (research/38 B; LE1's MevrBridge::ConstantFpEye, the same rule in core/vr/CombatStance): each standing
// on-foot mode's Offset is its own HookOffset minus the explore eye, so a draw, aimed fire or a sprint leaves the eye in place.
bool ConstantFpEye(char const* modeClass, float const hookOffset[3], float const exploreOffset[3], float offset[3]) noexcept {
    namespace cs = mevr::vr::combat_stance;
    if (modeClass == nullptr || hookOffset == nullptr || exploreOffset == nullptr || offset == nullptr ||
        !sb::gConstantEyeOn.load(std::memory_order_relaxed)) {
        return false;
    }
    cs::Vec const hook{hookOffset[0], hookOffset[1], hookOffset[2]};
    if (!cs::PlausibleHook(hook)) {
        return false;
    }
    // The mod's physical crouch (kFlagPhysicalCrouch, with the pad options each tick): the crouch modes keep the eye too.
    bool const physicalCrouch = !sb::gCrouchDropOn.load(std::memory_order_relaxed) &&
        (mevr::host::pad_merge::FreshFlags(GetTickCount64()) & mevr::game::gamepad::kFlagPhysicalCrouch) != 0;
    // ME3's action cameras (vr::IsActionCamera: a roll, a melee, a hit reaction, a cover entry) take the explore eye too: the
    // renderer's rows for them (engine_probe.cpp, lane BETA13, T34) keep the view first person, at Shepard's face, through them.
    bool const applies = cs::ConstantEyeApplies(modeClass, "", physicalCrouch) ||
        (mevr::engine::adapter::kActionCameras && mevr::vr::IsActionCamera(modeClass));
    std::lock_guard lock(sb::gConstantEyeMutex);
    if (cs::IsExploreMode(modeClass, "")) {
        sb::gExploreHook = hook;
    }
    cs::Vec eye = cs::ExploreEye(sb::gExploreHook, {exploreOffset[0], exploreOffset[1], exploreOffset[2]});
    eye.x -= sb::EyeTestBack(sb::gEyeTest.load(std::memory_order_relaxed));  // the headset A/B ([Hands] eyeTest)
    cs::Vec const given{offset[0], offset[1], offset[2]};
    cs::Vec const want = applies ? cs::ConstantEyeOffset(hook, eye) : given;
    float const out[3] = {static_cast<float>(want.x), static_cast<float>(want.y), static_cast<float>(want.z)};
    // Once per class and values: the `camera: mode` lines then read the same eye.
    if (sb::ConstantEyeChanged(modeClass, hookOffset, out, physicalCrouch)) {
        auto const v = [](cs::Vec x) { return std::format("({:.1f}, {:.1f}, {:.1f})", x.x, x.y, x.z); };
        mevr::log::Info("constant eye: {}: HookOffset {} -> Offset {}{}: the eye {} from the hook bone, as exploring (the renderer's "
                        "Offset {}){}", modeClass, v(hook), v(want), applies ? "" : " kept (not a standing mode)", v(eye), v(given),
            physicalCrouch ? "; you are physically crouched: only your real head lowers the view" : "");
    }
    if (!applies) {
        return false;
    }
    std::copy(out, out + 3, offset);
    return true;
}

// Shepard's body hidden during a roll (vr::HidesBodyForAction; the owner, 2026-11-18): the renderer's first-person hides take it.
bool HideBodyForAction(char const* modeClass, char const* fromClass, char const* toClass) noexcept {
    bool const hide = modeClass != nullptr && sb::gRollHidesBody.load(std::memory_order_relaxed) &&
        mevr::vr::HidesBodyForAction(modeClass, fromClass != nullptr ? fromClass : "", toClass != nullptr ? toClass : "");
    if (hide != sb::gActionHidden.exchange(hide, std::memory_order_relaxed)) {
        mevr::log::Info("roll: Shepard's body {} ({}{}{})", hide ? "hidden from the eyes" : "shown again",
            modeClass != nullptr ? modeClass : "no camera mode", fromClass != nullptr && *fromClass != 0 ? ", from " : "",
            fromClass != nullptr && *fromClass != 0 ? std::string(fromClass) + " to " + (toClass != nullptr ? toClass : "")
                                                    : std::string());
    }
    return hide;
}

#if defined(MEVR_WITH_HALCYON_LE3)
namespace {
// ME3's SFXCameraMode_Interpolate and SFXCameraMode (LE3 SDK; engine/ReflectCheck's CheckLe3CameraBlend compares each):
// RotationOffset +0x140 (FRotator), LocationOffset +0x14C (FVector), From +0x158, To +0x160, bComplete +0x17C bit 0; a
// mode's m_pov +0x98 (FTPOV: Location, then Rotation +0xC), Offset +0xB4.
constexpr std::uintptr_t kLe3InterpRotationOffset = 0x140;
constexpr std::uintptr_t kLe3InterpLocationOffset = 0x14C;
constexpr std::uintptr_t kLe3InterpFrom = 0x158;
constexpr std::uintptr_t kLe3InterpTo = 0x160;
constexpr std::uintptr_t kLe3InterpComplete = 0x17C;
constexpr std::uintptr_t kLe3ModePovRotation = 0x98 + 0xC;
constexpr std::uintptr_t kLe3ModeOffset = 0xB4;
struct Le3Blend {
    float offset[3] = {};
    float locationOffset[3] = {};
    std::int32_t fromRotation[3] = {};
    std::int32_t rotationOffset[3] = {};
    bool complete = true;
};
bool ReadLe3BlendSEH(std::uintptr_t interp, std::uintptr_t to, Le3Blend* out) noexcept {
    __try {
        if (*reinterpret_cast<std::uintptr_t const volatile*>(interp + kLe3InterpTo) != to) return false;
        std::uintptr_t const from = *reinterpret_cast<std::uintptr_t const volatile*>(interp + kLe3InterpFrom);
        if (from < 0x10000) return false;
        for (int i = 0; i < 3; ++i) {
            out->offset[i] = reinterpret_cast<float const volatile*>(to + kLe3ModeOffset)[i];
            out->locationOffset[i] = reinterpret_cast<float const volatile*>(interp + kLe3InterpLocationOffset)[i];
            out->fromRotation[i] = reinterpret_cast<std::int32_t const volatile*>(from + kLe3ModePovRotation)[i];
            out->rotationOffset[i] = reinterpret_cast<std::int32_t const volatile*>(interp + kLe3InterpRotationOffset)[i];
        }
        out->complete = (*reinterpret_cast<std::uint32_t const volatile*>(interp + kLe3InterpComplete) & 1u) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// Present thread, while the game thread may start a new blend in the same object: write only if the blend is still the
// one read (its destination and stored offset unchanged), matching LE1's HalcyonBridge.
bool WriteLe3LocationOffsetSEH(std::uintptr_t interp, std::uintptr_t to, float const expected[3],
    float const value[3]) noexcept {
    __try {
        if (*reinterpret_cast<std::uintptr_t const volatile*>(interp + kLe3InterpTo) != to) {
            return false;
        }
        volatile float* const at = reinterpret_cast<volatile float*>(interp + kLe3InterpLocationOffset);
        if (at[0] != expected[0] || at[1] != expected[1] || at[2] != expected[2]) {
            return false;
        }
        at[0] = value[0];
        at[1] = value[1];
        at[2] = value[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void const* gLe3BlendLoggedTo = nullptr;
std::uint64_t gLe3BlendCorrections = 0;
} // namespace
#endif

bool InterpolateDestinationWritten(void* interpolateMode, void* toMode, float const before[3]) noexcept {
#if defined(MEVR_WITH_HALCYON_LE3)
    namespace cs = mevr::vr::combat_stance;
    auto const interp = reinterpret_cast<std::uintptr_t>(interpolateMode);
    auto const to = reinterpret_cast<std::uintptr_t>(toMode);
    if (interp < 0x10000 || to < 0x10000 || before == nullptr || !sb::gBlendFixOn.load(std::memory_order_relaxed)) {
        return false;
    }
    Le3Blend blend;
    auto const finite = [](auto const& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); };
    if (!ReadLe3BlendSEH(interp, to, &blend) || blend.complete || !finite(before) || !finite(blend.offset) ||
        !finite(blend.locationOffset)) {
        return false;
    }
    cs::Vec const oldOffset{before[0], before[1], before[2]};
    cs::Vec const newOffset{blend.offset[0], blend.offset[1], blend.offset[2]};
    if (!cs::OffsetMoved(oldOffset, newOffset)) {
        return false;  // nothing written this frame
    }
    // The destination's rotation when the blend started: From's m_pov rotation plus the blend's RotationOffset (LE1's rule).
    std::int32_t const pitch = blend.fromRotation[0] + blend.rotationOffset[0];
    std::int32_t const yaw = blend.fromRotation[1] + blend.rotationOffset[1];
    cs::Vec const stored{blend.locationOffset[0], blend.locationOffset[1], blend.locationOffset[2]};
    cs::Vec const fixed = cs::BlendLocationOffset(stored, pitch, yaw, oldOffset, newOffset);
    float const value[3] = {static_cast<float>(fixed.x), static_cast<float>(fixed.y), static_cast<float>(fixed.z)};
    if (!finite(value) || !WriteLe3LocationOffsetSEH(interp, to, blend.locationOffset, value)) {
        return false;
    }
    void const* const written = reinterpret_cast<std::uint8_t const*>(interp + kLe3InterpLocationOffset);
    mevr::host::crash::RecordWrite("HalcyonSequelBridge.blendLocationOffset", written, static_cast<std::uint32_t>(sizeof(value)),
        mevr::breadcrumbs::FirstBytes(value, sizeof(value)));
    ++gLe3BlendCorrections;
    if (toMode != gLe3BlendLoggedTo) {
        gLe3BlendLoggedTo = toMode;
        auto const v = [](cs::Vec x) { return std::format("({:.1f}, {:.1f}, {:.1f})", x.x, x.y, x.z); };
        mevr::log::Info("camera blend: the renderer wrote the destination's Offset {} -> {} after the blend stored its place; the "
                        "stored LocationOffset {} -> {}: the view stays where it was (it would have jumped {:.0f} units and slid "
                        "back), correction #{}",
            v(oldOffset), v(newOffset), v(stored), v(fixed), std::hypot(fixed.x - stored.x, fixed.y - stored.y, fixed.z - stored.z),
            gLe3BlendCorrections);
    }
    return true;
#else
    (void)interpolateMode;
    (void)toMode;
    (void)before;
    return false;  // ME2's renderer prewarms every mode's Offset before any blend
#endif
}

void WrapSessionFunctions(void** acquireSwapchainImage, void** waitSwapchainImage, void** releaseSwapchainImage,
    void** waitFrame, void** beginFrame, void** endFrame, void** locateViews) noexcept {
    mevr::host::testloop::WrapSessionFunctions(acquireSwapchainImage, releaseSwapchainImage, endFrame, locateViews);
    // The probe's wrappers go outside ours (its xrEndFrame timing includes a snapshot's work), as LE1's.
    mevr::host::perf::WrapFrameFunctions(waitSwapchainImage, waitFrame, beginFrame, endFrame);
    mevr::log::Info("test loop: wrapped {}'s xrAcquireSwapchainImage, xrReleaseSwapchainImage, xrEndFrame and "
                    "xrLocateViews (snapshots, recording, replay)", mevr::host::renderer::Capabilities().name);
}

// The frame-breakdown probe's steps (plugin/PerfProbe): MevrSeams' optional perf group. The pacing module's Present marks go
// first, as in LE1's MevrBridge::PerfPresentBegin/End (plugin/PerfProbeLe1.cpp).
void PerfPresentBegin(ID3D11DeviceContext* context) noexcept {
#if defined(MEVR_WITH_HALCYON_LE2)
    mevr::host::index_edit::Apply(context);  // the mod's queued index buffer edits (v53), before the frame is drawn on
#endif
    mevr::host::quest_pacing::PresentBegin();
    mevr::host::perf::SeamPresentBegin(context);
}
void PerfPresentEnd(ID3D11DeviceContext* context) noexcept {
    mevr::host::quest_pacing::PresentEnd();
    mevr::host::perf::SeamPresentEnd(context);
    mevr::d3d11::video_memory::Frame(context);   // the `video memory:` lines (research/78: ME2's crash after a failed texture)
}

// Frame pacing (plugin/QuestPacing, ME1's module; MevrSeams group 7, T10). The sequels' auto for the early wait is ME1's since
// the owner's answer to docs/trilogy-plan.md question 21 (2026-11-28): early except for a streamed Meta headset, which keeps the
// renderers' own late wait until the owner's Quest run (EarlyFrameWait(true); lane BETA11's A/B, research/94: the late wait
// left the GPU a runtime period behind, so each eye's occlusion reads spun; the early one halves the render thread).
void QuestPacingInit(void* instance, void* getProc, bool refreshEnabled, bool performanceEnabled) noexcept {
    mevr::host::quest_pacing::Init(instance, getProc, refreshEnabled, performanceEnabled);
}
bool EarlyFrameWait() noexcept { return mevr::host::quest_pacing::EarlyFrameWait(true); }
bool FullFrameLoop() noexcept { return mevr::host::quest_pacing::FullFrameLoop(); }
bool QuestPacingEnabled() noexcept { return mevr::host::quest_pacing::Enabled(); }
void QuestPacingNextFrame(bool next) noexcept { mevr::host::quest_pacing::SetNextFramePhase(next); }
void QuestPacingFrame(void* session, int state, bool capped, std::uint64_t level,
    std::int64_t period, bool shouldRender, std::int64_t prediction, unsigned layers, int result) noexcept {
    mevr::host::quest_pacing::Frame(session, state, capped, level, period, shouldRender, prediction, layers, result);
}
void QuestPacingStopped() noexcept { mevr::host::quest_pacing::Stopped(); }
void PerfFirstEyeCaptured(ID3D11DeviceContext* context) noexcept { mevr::host::perf::SeamFirstEyeCaptured(context); }
void PerfDraw() noexcept { mevr::host::perf::NoteDraws(); }

void OnSessionCreated(void* instance, void* session) noexcept {
    auto const xrInstance = static_cast<XrInstance>(instance);
    auto const xrSession = static_cast<XrSession>(session);
    sb::game::SessionCreated(instance, session);
    // Everything of ours that belonged to the old session: its swapchains, its poses, its latches.
    static bool gHadSession = false;
    if (gHadSession) {
        mevr::d3d11::resources::ReleaseAll();
    }
    gHadSession = true;
    mevr::host::overlay_composer::ForgetSession();
    mevr::host::wheel_panel::ForgetSession();
#if defined(MEVR_WITH_MAIN_MENU)
    mevr::host::thespian::ForgetSession();
#endif
    mevr::host::hud_piece_layers::ForgetSession();
    mevr::host::conversation_ui::ForgetSession();
    mevr::vr::interact::Reset();
    mevr::host::world_panels::Recenter();
    mevr::host::testloop::OnSessionCreated(xrSession);
    mevr::host::spectator::OnSessionCreated();  // its swapchain copies went with the old session
    mevr::host::swapchains::OnSessionCreated(xrSession);  // ours went with the old session
    mevr::host::eye_copy::Reset();
    mevr::host::floor_lock::Reset();
    mevr::vr::controllers::Publish({});
    mevr::host::pad_merge::Reset();
    sb::gFloorTranslatedMs.store(0, std::memory_order_relaxed);  // the next OnViewBuilt publishes its view itself
    bool const attached = mevr::host::xr_host::OnSessionCreated(xrInstance, xrSession);
    mevr::log::Info("{}: our controller actions are {} Halcyon's session", sb::game::Get().log,
        attached ? "attached to" : "not available on");
    // The colour correction's per-headset settings and automatic profile (plugin/Colour, research/27), as LE1's bridge.
    {
        XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
        systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XrSystemId system = XR_NULL_SYSTEM_ID;
        XrSystemProperties properties{XR_TYPE_SYSTEM_PROPERTIES};
        XrInstanceProperties runtime{XR_TYPE_INSTANCE_PROPERTIES};
        if (XR_SUCCEEDED(xrGetSystem(xrInstance, &systemInfo, &system)) &&
            XR_SUCCEEDED(xrGetSystemProperties(xrInstance, system, &properties)) &&
            XR_SUCCEEDED(xrGetInstanceProperties(xrInstance, &runtime))) {
            mevr::host::colour::SetHeadset(runtime.runtimeName, properties.systemName, properties.vendorId);
        }
    }
    mevr::host::menus_le2::OnSessionCreated(xrInstance, xrSession);  // our menu and the calibration (M4)
    sb::gToldFirstSync = false;
}

void OnSessionStopped() noexcept {
    sb::game::SessionStopped();
    mevr::host::overlay_composer::ForgetSession();
    mevr::host::wheel_panel::ForgetSession();
#if defined(MEVR_WITH_MAIN_MENU)
    mevr::host::thespian::ForgetSession();
#endif
    mevr::host::hud_piece_layers::ForgetSession();
    mevr::host::conversation_ui::ForgetSession();
    mevr::vr::interact::Reset();
    sb::gScreen = {};
    mevr::host::hud_panel::SetArmed(false);  // no OverlayLayers runs now to disarm it: the UI back to the frame
    mevr::host::vignette::Forget();
    mevr::host::traversal_cue::Forget();
    mevr::host::menus_le2::OnSessionStopped();  // our menu and the calibration close: nobody can see them
    mevr::host::world_panels::Recenter();
    mevr::host::floor_lock::Reset();  // the queued and published views (host_view::Reset)
    mevr::host::eye_copy::Reset();
    mevr::host::xr_host::ForgetHaptics();
    mevr::vr::controllers::Publish({});
    mevr::host::pad_merge::Reset();
    mevr::log::Info("{}: the session stopped", sb::game::Get().log);
}

void OnFrameBegun(void* session, void* space, std::int64_t predictedDisplayTime) noexcept {
    if (session == nullptr) {
        return;
    }
    auto const xrSession = static_cast<XrSession>(session);
    auto const xrSpace = static_cast<XrSpace>(space);
    auto const time = static_cast<XrTime>(predictedDisplayTime);
    mevr::host::world_panels::NoteFrame();  // every frame: a panel (the 3D cinema screen) knows whether it was shown before
    sb::gScreen = {};                       // this frame's CineScreenLayers places it again
    mevr::vr::controllers::State state;
    mevr::host::xr_host::OnFrameBegun(xrSession, xrSpace, time, state);
    bool const focused = mevr::host::xr_host::InputFocused();
    sb::game::FrameBegun(session, space, focused, state.active);
    mevr::vr::controllers::State const live = state;  // the player's own, before a replay's takes its place
    // The test loop records the live sample, or replaces it with a recording's (plugin/TestLoop), as on LE1.
    mevr::host::testloop::OnFrameBegun(xrSession, xrSpace, time, focused, state);
    // Our main menu and the guided calibration take the controllers while they're up (plugin/MenusLe2, M4). An inactive
    // sample is published too: it must replace the last active one (focus lost, a controller unplugged, a replay's end).
    // In role order while the gun is in the left hand (research/89, core/vr/Handedness), as on LE1: the menus took the
    // physical sample.
    bool const gunInLeft = mevr::vr::handedness::Wanted(GetTickCount64());
    mevr::vr::handedness::NotePublished(gunInLeft);
    mevr::vr::controllers::State const published = mevr::host::menus_le2::OnFrameBegun(xrSession, xrSpace, time, live, state, focused);
    sb::StepRecenterClick(published);  // ME1's double-click recenter (T43), on the physical sample, before the roles' order
    mevr::vr::controllers::State const roled = mevr::vr::handedness::ToRoles(published, gunInLeft);
    if (roled.active && roled.right.aimValid) {
        sb::gRightAimTrackedMs.store(GetTickCount64(), std::memory_order_relaxed);  // gun hand in role order (matches LE1)
    }
    mevr::vr::controllers::Publish(roled);
    if (mevr::host::xr_host::InputReady() && !sb::gToldFirstSync) {
        sb::gToldFirstSync = true;
        mevr::log::Info("{}: first controller sync (session {}focused)", sb::game::Get().log, focused ? "" : "not ");
    }
    sb::game::FramePublished();
    sb::Clock::time_point const sampledAt = sb::Clock::now();
    if (sb::gRecenterPending) {
        sb::gRecenterPending = false;
        std::uint64_t const ticks = mevr::host::crash::gGameTicks.load(std::memory_order_relaxed) - sb::gRecenterTicks;
        double const sinceMs = std::chrono::duration<double, std::milli>(sampledAt - sb::gRecenteredAt).count();
        if (sb::gRecenterHadSample) {
            mevr::log::Info("{}: recenter: that frame's controllers had been sampled {:.1f} ms before it, in the old app space "
                            "({}), and its layers went in the new one ({}); the first sample in the new space came {:.1f} ms after "
                            "it, {} engine tick{} later (ticks that would have seen no controllers had the recenter dropped them)",
                sb::game::Get().log, sb::gRecenterSampleAgeMs, sb::gRecenterOldSpace, space, sinceMs, ticks, ticks == 1 ? "" : "s");
        }
    }
    sb::gSampledAt = sampledAt;
    sb::gSampledSpace = space;
}

void OnViewBuilt(bool worldView, bool headLook, bool headAim, int lookYawUU, int lookPitchUU, float const headQ[4],
    float const headP[3], float offsetRightUU, float offsetUpUU, float offsetForwardUU, float unitsPerMeter,
    bool floorWorld) noexcept {
    mevr::vr::host_view::State view;
    view.valid = worldView;
    view.headLook = headLook;
    view.headAim = headAim;
    view.head.orientation = {headQ[0], headQ[1], headQ[2], headQ[3]};
    view.head.position = {headP[0], headP[1], headP[2]};
    // As LE1's: Halcyon's head look yaw is + when the view turns left (its DriveHeadLook takes yawSign -1 of the head's
    // left-positive yaw); ours (UE rotators) + right. Pitch is + up in both.
    view.lookYaw = -lookYawUU;
    view.lookPitch = lookPitchUU;
    view.offsetForward = offsetForwardUU;
    view.offsetRight = offsetRightUU;
    view.offsetUp = offsetUpUU;
    view.unitsPerMeter = unitsPerMeter;
    // The floor lock (plugin/FloorLock, as LE1's): the view goes out from the game thread's ApplyHeadPosition with the
    // pair it rendered (FloorViewTranslation). Where that didn't run lately (the lean off, a VR cine's tracking lock) the
    // view goes out from here, uncorrected, so the mod keeps its view.
    mevr::vr::floor::State floor;
    mevr::host::xr_host::Floor(&floor);
#if defined(MEVR_WITH_HALCYON_LE2)
    if (worldView) ME2VR::EngineProbe::SampleHammerheadSeatHeight(offsetUpUU, unitsPerMeter, floor.sessions, floor.recenters);
#endif
    mevr::host::floor_lock::Queue(view, floor, floorWorld);
    std::uint64_t const now = GetTickCount64();
    if ((!worldView && sb::game::Get().invalidViewAtOnce) ||
        now - sb::gFloorTranslatedMs.load(std::memory_order_relaxed) > sb::kFloorTranslateQuietMs) {
        mevr::vr::host_view::Publish(view, now);
    }
    if (worldView && !sb::gLoggedView) {
        sb::gLoggedView = true;
        mevr::log::Info("{}: first world view: head look yaw {} pitch {} (head aim {}), view offset "
                        "fwd {:.1f} right {:.1f} up {:.1f}, {:.1f} units per meter, head at ({:.2f}, {:.2f}, {:.2f}) m",
            sb::game::Get().log, view.lookYaw, view.lookPitch, headAim ? "on" : "off", offsetForwardUU, offsetRightUU,
            offsetUpUU, unitsPerMeter, headP[0], headP[1], headP[2]);
    }
}

float FloorViewTranslation(bool replay, float rawCameraZ, float rightZ, float upZ, float forwardZ, float* right, float* up,
    float* forward) noexcept {
    sb::gFloorTranslatedMs.store(GetTickCount64(), std::memory_order_relaxed);
    return mevr::host::floor_lock::Translate(replay, rawCameraZ, rightZ, upZ, forwardZ, right, up, forward);
}

void OnRecentered() noexcept {
    // The one recenter rule (research/trilogy-seams.md "One recenter rule", as LE1's HalcyonOverlays): what is placed in the
    // room is placed again and the floor's recenter count goes up (xr_host::NoteRecentered: the mod's body follow and Mako
    // controls re-anchor on it); nothing published is dropped. The next frame's sample is in the new space.
    {
        sb::Clock::time_point const now = sb::Clock::now();
        sb::gRecenterHadSample = sb::gSampledSpace != nullptr;
        sb::gRecenterSampleAgeMs = std::chrono::duration<double, std::milli>(now - sb::gSampledAt).count();
        sb::gRecenterOldSpace = sb::gSampledSpace;
        sb::gRecenteredAt = now;
        sb::gRecenterTicks = mevr::host::crash::gGameTicks.load(std::memory_order_relaxed);
        sb::gRecenterPending = true;
    }
    sb::game::Recentered();
    mevr::host::recenter_tilt::Committed();  // the orientation RecenterOrientation chose is the app space's now
    mevr::host::xr_host::NoteRecentered();
    mevr::host::overlay_composer::Recentered();
    mevr::host::wheel_panel::Recentered();
    mevr::host::hud_panel::Recentered();   // the HUD panel straight ahead again, as LE1's
    mevr::host::world_panels::Recenter();  // the 3D cinema screen placed afresh
    mevr::host::menus_le2::OnRecentered(); // our menu and the calibration placed again (M4)
#if defined(MEVR_WITH_MAIN_MENU)
    mevr::host::thespian::Recentered();
#endif
    mevr::log::Info("{}: recentered", sb::game::Get().log);
}

// ---- ME1's 3D cinema screen (plugin/CineScreen, CinemaBackdrop, WorldPanels; research/52, research/le2-cinema.md) ----------
// (CineScreenWanted and CineScreenFullRate are plugin/Seams.cpp's, the same for every game.)
unsigned CineScreenLayers(const CineScreenFrame& frame, const void** layersOut, unsigned capacity) noexcept {
    return mevr::host::sequel_cinema::Layers(frame, layersOut, capacity, sb::gScreen);
}

const void* TransitionFadeLayer(void* session, void* viewSpace, ID3D11DeviceContext* context, int view) noexcept {
    // ME1's cut inside a scene held in the world (cw::State::cut: a conversation's re-placement, a moment's end that joins
    // Shepard past where he stands): a dip from black when the mod's counter changes (LE1's own seam in plugin/TransitionFade).
    // On foot the armed word's counter (the same one: game/ConversationExit's dip over a removal on foot), as LE1's seam.
    static std::uint32_t lastCut = 0;
    bool cut = false;
    std::optional<std::uint32_t> now;
    if (auto const convo = mevr::vr::conversation_world::Latest(300); convo && convo->active != 0) {
        now = convo->cut;
    } else {
        now = mevr::vr::conversation_world::FootCut();
    }
    if (now && *now != lastCut) {
        cut = lastCut != 0 || *now != 0;
        lastCut = *now;
    }
    return mevr::host::transition_fade::Layer(session, viewSpace, context, view, cut);
}

bool HudPanelDraw(ID3D11DeviceContext* context, void (*draw)(void*), void* user, bool textBatch, bool afterLeftEye) noexcept {
    sb::game::UiDraw(context, afterLeftEye);
    return mevr::host::hud_panel::Redirect(context, draw, user, textBatch, afterLeftEye);
}

DWORD MergeMotionControllers(DWORD index, XINPUT_STATE* state, DWORD result) noexcept {
    if (index != 0 || state == nullptr) {
        return result;
    }
    mevr::vr::controllers::State controllers = mevr::vr::controllers::Latest();
    if (!controllers.active) {
        mevr::host::pad_merge::NoControllers();
    }
    int const mode = mevr::host::renderer::GameMode();
#if defined(MEVR_WITH_HALCYON_LE2)
    // Refresh Hammerhead HOTAS settings outside gPadMutex via SettingsCache::Generation().
    static std::atomic<std::uint64_t> nextHotasCheckMs{0};
    static std::atomic<std::uint64_t> lastHotasGen{0};
    static std::atomic<bool> hotasInitialized{false};
    static bool hotasEnabled = true;
    static mevr::vr::mako_controls::Settings hotasSettings{};
    const auto now = GetTickCount64();
    bool hotasActiveCopy = false;
    mevr::vr::mako_controls::Settings hotasSettingsCopy{};
    if (mode == 4 && controllers.active) {
        std::uint64_t expected = nextHotasCheckMs.load(std::memory_order_relaxed);
        if (now >= expected && nextHotasCheckMs.compare_exchange_strong(expected, now + 1000, std::memory_order_acq_rel)) {
            auto const& path = mevr::host::SettingsPath();
            std::uint64_t const gen = !path.empty() ? mevr::vr::settings_file::Generation(std::filesystem::path(path)) : 0;
            if (!hotasInitialized.load(std::memory_order_acquire) || gen != lastHotasGen.load(std::memory_order_acquire)) {
                bool enabled = true;
                mevr::vr::mako_controls::Settings resp{};
                if (!path.empty()) {
                    auto const loaded = mevr::vr::settings_file::LoadCached(std::filesystem::path(path));
                    enabled = mevr::ini::GetNumber(loaded->file, "Experimental", "HammerheadPhysicalHOTAS").value_or(1) != 0;
                    resp = mevr::host::firewalker_hotas::Response(loaded->file);
                }
                std::lock_guard padLock(sb::gPadMutex);
                hotasEnabled = enabled;
                hotasSettings = resp;
                lastHotasGen.store(gen, std::memory_order_release);
                hotasInitialized.store(true, std::memory_order_release);
            }
        }
    }
#endif
    std::lock_guard lock(sb::gPadMutex);
    bool const kept = sb::game::PadKeeps(mode);
#if defined(MEVR_WITH_HALCYON_LE2)
    static mevr::host::firewalker_hotas::Grips grips;
    std::uintptr_t gripVehicle{};
    hotasActiveCopy = hotasEnabled;
    hotasSettingsCopy = hotasSettings;
    mevr::vr::mako_controls::Seat modelSeat{};
    bool haveModelSeat = false;
    unsigned recenterCount{};
    if (mode == 4 && controllers.active && !mevr::host::renderer::OwnMenuOpen() && !mevr::host::menus_le2::PadWanted()) {
        ME2VR::EngineProbe::HammerheadBasis basis{};
        if (hotasActiveCopy && ME2VR::EngineProbe::GetHammerheadBasis(basis)) {
            const auto view = mevr::vr::host_view::Latest();
            if (view.valid && view.unitsPerMeter > 0.f) {
                modelSeat = mevr::host::firewalker_hotas::GripPositions(basis, view);
                mevr::vr::floor::State floor;
                mevr::host::xr_host::Floor(&floor);
                recenterCount = floor.recenters;
                haveModelSeat = true;
                gripVehicle = basis.vehicle;
            }
        }
    }
    const auto hotas = grips.Sample(controllers, haveModelSeat ? &modelSeat : nullptr, recenterCount, now, hotasSettingsCopy);
    mevr::host::firewalker_driver::Publish(gripVehicle, hotas.leverHeld, hotas.stickHeld);
    const float anchors[] = {modelSeat.leverBase.x, modelSeat.leverBase.y, modelSeat.leverBase.z,
                             modelSeat.stickBase.x, modelSeat.stickBase.y, modelSeat.stickBase.z};
    ME2VR::EngineProbe::ReportHammerheadGrips(haveModelSeat, hotas.leverHeld, hotas.stickHeld,
                                              hotas.throttle, hotas.steer, anchors);
    if (hotas.leverHeld) (controllers.gunInLeft ? controllers.right : controllers.left).squeeze = 0;
    if (hotas.stickHeld) (controllers.gunInLeft ? controllers.left : controllers.right).squeeze = 0;
    const bool skycarAllowed = mode == 4 && !mevr::host::renderer::OwnMenuOpen() && !mevr::host::menus_le2::PadWanted();
    mevr::vr::floor::State skycarFloor{};
    if (skycarAllowed) mevr::host::xr_host::Floor(&skycarFloor);
    const auto skycarSteer = mevr::host::skycar::Steering(controllers, skycarAllowed, skycarFloor.recenters, now);
#endif
    if (!controllers.active && !kept && !mevr::host::menus_le2::PadWanted()) {  // our menu or the calibration has the pad (M4)
#if defined(MEVR_WITH_HALCYON_LE2)
        const float stick = skycarAllowed && result == ERROR_SUCCESS ? static_cast<float>(state->Gamepad.sThumbRX) / 32767.f : 0.f;
        mevr::host::skycar::ShowSteering(stick);
        mevr::host::skycar::ShowThrottle(skycarAllowed && result == ERROR_SUCCESS
            ? static_cast<float>(state->Gamepad.sThumbLY) / 32767.f : 0.f);
#endif
        return result;
    }
    bool const realPad = result == ERROR_SUCCESS;
    XINPUT_GAMEPAD pad = realPad ? state->Gamepad : XINPUT_GAMEPAD{};
    mevr::host::pad_merge::Renderer renderer;
    renderer.ownMenuOpen = mevr::host::renderer::OwnMenuOpen();  // Halcyon's own menu
    renderer.headLookYawUU = &mevr::host::renderer::MoveStickHeadLookYawUU;  // its "run where you look", after the merge
    renderer.gateRightClick = true;
    // The right stick click's hold is the power wheel's on foot (the mod's, ME1's rule): that press never reaches the game as
    // R3, which is ME2's Console_ShowMap (the area map, the objective radar) and ME3's NavAssistanceOrCoverTurn (a point of
    // interest, the area map). The owner, 2026-11-17 (docs/trilogy-plan.md question 14); the map stays on the omni-tool's
    // Map entry. The recenter is ME1's double-click of the click, read from the controllers (StepRecenterClick, T43), and
    // Halcyon's sequel renderers' own double Back for a real pad.
    renderer.keepPowerClick = true;
    // The left stick click is the crouch toggle on foot (the mod's, ME1's L3: the owner, 2026-11-18), kept from the game as L3,
    // which is ME2's Console_ShowMap too and ME3's NavAssistanceOrCoverTurn.
    renderer.keepCrouchClick = true;
    // The left trigger is the weapon wheel's LB on foot, held until the wheel is up: a short pull was the game's LB tap, quick
    // power 1 (gamepad::HoldForWheel).
    renderer.wheelHold = mevr::engine::adapter::GameMode(mode) == mevr::engine::adapter::Mode::OnFoot;
    // The interrupts (M5.2, research/le2-cinema.md): in the conversation mode the triggers are the game's LT (Paragon) and
    // RT (Renegade), as on a pad; nothing of ours keeps them (pad_merge::ConversationTriggers).
    renderer.conversationTriggers = mevr::engine::adapter::IsConversationMode(mode);
#if defined(MEVR_GAME_LE2)
    renderer.vehicleControls = mode == 4;  // SFXGameModeVehicle owns LT boost, RT cannon and both sticks.
#endif
    renderer.orbitalTriggers = sb::game::PadOrbitalTriggers(mode);
    if (controllers.active) {
        // The motion controllers with the mod's flags, merged over a real pad (plugin/PadMerge, LE1's mapping): the support
        // grip, the holsters' and the squad's grips, comfort's turn and walk. Both stick clicks are the chord (our menu,
        // MenusLe2's OnFrameBegun), kept from the game; R3 waits for L3 as L3 for R3 (the owner's L3 + R3 priority).
        pad = mevr::host::pad_merge::Merge(pad, controllers, renderer, GetTickCount64());
#if defined(MEVR_WITH_HALCYON_LE2)
        // ME2's hover vehicles (the taxi and the Hammerhead, SFXVehicleHover) turn toward the controller's rotation, which
        // the right stick's X turns; the left stick's X strafes (the owner, 2026-12-06: a full wheel turn only slid the taxi
        // sideways and did nothing under way). A held taxi wheel is a turn rate on RX, and the strafe is held at zero.
        auto const turn = [&pad](float steer) {
            pad.sThumbRX = static_cast<SHORT>(std::lround(std::clamp(steer, -1.f, 1.f) * 32767.f));
            pad.sThumbLX = 0;
        };
        if (hotas.leverHeld) pad.sThumbLY = static_cast<SHORT>(std::lround(hotas.throttle * 32767.f));
        if (hotas.stickHeld) pad.sThumbLX = static_cast<SHORT>(std::lround(hotas.steer * 32767.f));
        if (skycarSteer) {
            // Compensate for the taxi look stick response. Smooth at center,
            // 45 degrees sends 72%, both locks still reach exactly 100%.
            float const x = *skycarSteer;
            turn(x * (1.88f - .88f * std::abs(x)));
        }
        if (skycarAllowed && mevr::host::skycar::WantsDepth()) {
            // The fitted taxi drives like a car (the owner, 2026-12-06): the physical right trigger is the throttle and the
            // left the brake, as forward and back thrust on the left stick's Y; the game's own LT boost and RT fire are
            // kept from it, and the brake wins when both are held.
            auto const& physicalLeft = controllers.gunInLeft ? controllers.right : controllers.left;
            auto const& physicalRight = controllers.gunInLeft ? controllers.left : controllers.right;
            constexpr float kDead = .05f;
            float const brake = physicalLeft.trigger > kDead ? physicalLeft.trigger : 0.f;
            float const throttle = physicalRight.trigger > kDead ? physicalRight.trigger : 0.f;
            if (brake > 0.f) pad.sThumbLY = static_cast<SHORT>(std::lround(-brake * 32767.f));
            else if (throttle > 0.f) pad.sThumbLY = static_cast<SHORT>(std::lround(throttle * 32767.f));
            pad.bLeftTrigger = 0;
            pad.bRightTrigger = 0;
        }
#endif
    }
    sb::game::PadMerged(mode, controllers.active, pad);
    // Neutral while our menu or the calibration has it; after, what was held then is kept from the game until let go.
    mevr::host::menus_le2::FilterPad(realPad ? &state->Gamepad : nullptr, pad);
#if defined(MEVR_WITH_HALCYON_LE2)
    // The display and hand targets follow the physical wheel, before input compensation.
    mevr::host::skycar::ShowSteering(skycarAllowed ? skycarSteer.value_or(static_cast<float>(pad.sThumbRX) / 32767.f) : 0.f);
    mevr::host::skycar::ShowThrottle(skycarAllowed ? static_cast<float>(pad.sThumbLY) / 32767.f : 0.f);
#endif
    sb::game::PadFiltered(mode, renderer.ownMenuOpen, pad);
    if (std::memcmp(&pad, &sb::gLastPad, sizeof pad) != 0) {
        if (controllers.active && renderer.conversationTriggers && !renderer.ownMenuOpen) {
            auto const down = [](BYTE value) { return value > XINPUT_GAMEPAD_TRIGGER_THRESHOLD; };
            if ((down(pad.bLeftTrigger) != down(sb::gLastPad.bLeftTrigger) ||
                    down(pad.bRightTrigger) != down(sb::gLastPad.bRightTrigger)) &&
                mevr::dev_channels::Allowed(std::filesystem::path(mevr::host::SettingsPath()))) {
                mevr::log::Info("conversation pad 0: LT {}, RT {}", pad.bLeftTrigger, pad.bRightTrigger);
            }
        }
        sb::gLastPad = pad;
        ++sb::gPacket;  // the game only re-reads a pad whose packet number changed
    }
    state->dwPacketNumber = sb::gPacket;
    state->Gamepad = pad;
    return ERROR_SUCCESS;
}

} // namespace MevrSeams

// Each sequel tree's own seam with the same answer (declared in both le2/ and le3/mevr_bridge.h).
namespace ME2VR::MevrBridge {
float CineScreenHalfSeparationUU(float halfH) noexcept {
    return mevr::host::sequel_cinema::HalfSeparationUU(halfH);
}
} // namespace ME2VR::MevrBridge
