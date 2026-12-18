// SPDX-License-Identifier: MIT
// Unified renderer interface (plugin/Renderer.hpp) for Halcyon's ME2 and ME3 renderers (src/halcyon/le2, src/halcyon/le3),
// replacing the 95%-identical RendererLe2.cpp and RendererLe3.cpp.

#include "plugin/Renderer.hpp"

#include "core/Log.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/SettingsFile.hpp"
#include "plugin/ScreenReticleRequest.hpp"
#if defined(MEVR_GAME_LE2)
#include "halcyon/le2/calcview_hook.h"
#include "halcyon/le2/d3d_capture.h"
#include "halcyon/le2/engine_probe.h"
#include "halcyon/le2/logger.h"
#include "halcyon/le2/me2_menu.h"
#include "halcyon/le2/me2_xr.h"
#include "halcyon/le2/pchud.h"
#else
#include "halcyon/le3/calcview_hook.h"
#include "halcyon/le3/d3d_capture.h"
#include "halcyon/le3/engine_probe.h"
#include "halcyon/le3/logger.h"
#include "halcyon/le3/me2_menu.h"
#include "halcyon/le3/me2_xr.h"
#endif

#include <dxgi.h>

#include <algorithm>
#include <atomic>
#include <mutex>

namespace mevr::host {

std::wstring const& SettingsPath() noexcept {
    // A function-local static: the game thread and the Present thread both ask first.
    static std::wstring const path = engine::SettingsFile().wstring();
    return path;
}

} // namespace mevr::host

namespace mevr::host::renderer {
namespace {

std::atomic<HWND> gGameWindow{nullptr};
std::atomic<bool> gModHandAim{false};

std::mutex gHudMutex;
HudSettings gHud{};
bool gHudLoaded = false;
std::uint64_t gHudSettingsGen = 0;

void RefreshHudLocked() {
    std::wstring const& path = SettingsPath();
    if (path.empty()) {
        return;
    }
    std::uint64_t const gen = vr::settings_file::Generation(path.c_str());
    if (gHudLoaded && gen == gHudSettingsGen) {
        return;
    }
    gHudSettingsGen = gen;
    gHudLoaded = true;
    auto const snap = vr::settings_file::Load(path);
    auto num = [&](char const* key, float fallback, float lo, float hi) {
        if (auto const v = ini::GetNumber(snap.file, "Hud", key)) {
            return std::clamp(static_cast<float>(*v), lo, hi);
        }
        return fallback;
    };
    HudSettings def{};
    gHud.hudPanel = ini::GetNumber(snap.file, "Hud", "hudPanel").value_or(def.hudPanel ? 1.0 : 0.0) != 0.0;
    gHud.hudPanelDistanceM = num("hudPanelDistanceM", def.hudPanelDistanceM, 0.4f, 4.0f);
    gHud.hudPanelWidthM = num("hudPanelWidthM", def.hudPanelWidthM, 0.3f, 3.5f);
    gHud.hudPanelDropM = num("hudPanelDropM", def.hudPanelDropM, -0.8f, 1.2f);
    gHud.hudPanelFollowDeg = num("hudPanelFollowDeg", def.hudPanelFollowDeg, 0.0f, 180.0f);
    gHud.handReticle = ini::GetNumber(snap.file, "Hud", "handReticle").value_or(def.handReticle ? 1.0 : 0.0) != 0.0;
    gHud.handReticleDistanceM = num("handReticleDistanceM", def.handReticleDistanceM, 1.0f, 30.0f);
    gHud.handReticleSizeDeg = num("handReticleSizeDeg", def.handReticleSizeDeg, 0.3f, 6.0f);
}

} // namespace

Caps const& Capabilities() noexcept {
    static Caps const caps = [] {
        Caps c;
#if defined(MEVR_GAME_LE2)
        c.name = "halcyon-le2";
        c.galaxyWindow = true;
        c.floorViewJournal = true;
#else
        c.name = "halcyon-le3";
        c.galaxyTable = true;
#endif
        c.cineScreen = true;
        c.eyeImageSeams = true;
        c.hudPanelDraw = true;
        c.hostCineScreen = true;
        c.perfSeams = true;
        c.recenterTilt = true;
        c.hudPanelGameplay = true;
        c.hudPieces = true;
        c.worldUi = true;
        c.screenReticleHide = true;
        c.metricStereo = true;
        c.perEyeFrustum = true;
        c.ownMenuRows = true;
        c.panelsInRoom = true;
        c.frontEnd = true;
        c.depthLayer = true;
        c.alternateEye = true;
        return c;
    }();
    return caps;
}

bool OwnMenuOpen() noexcept {
    return ME2VR::Menu::IsOpen();
}

void SetOwnMenuOpen(bool open) noexcept {
    ME2VR::Menu::SetOpen(open);
}

int OwnMenuKey() noexcept {
    return ME2VR::Menu::GetMenuKey();
}

void RequestRecenter() noexcept {
    ME2VR::Me2Xr::Recenter();
}

MenuRows GetMenuRows() noexcept {
    MenuRows rows;
    rows.hasLookSmoothing = true;
    rows.lookSmoothing = ME2VR::CalcViewHook::GetHeadLookSmoothing();
    rows.hasFlatScreenWidth = true;
    rows.flatScreenWidthM = ME2VR::Me2Xr::GetMenuScreenSize();
    rows.hasMirror = true;
    rows.mirrorPresentEvery = ME2VR::D3DCapture::GetMirrorPresentEvery();
    return rows;
}

void SetMenuRows(MenuRows const& rows) noexcept {
    if (rows.hasLookSmoothing) ME2VR::CalcViewHook::SetHeadLookSmoothing(std::clamp(rows.lookSmoothing, 0.0f, 0.95f));
    if (rows.hasFlatScreenWidth) ME2VR::Me2Xr::SetMenuScreenSize(std::clamp(rows.flatScreenWidthM, 0.5f, 5.0f));
    if (rows.hasMirror) ME2VR::D3DCapture::SetMirrorPresentEvery(std::max(rows.mirrorPresentEvery, 0));
}

void SaveOwnSettings(char const* why) noexcept {
    ME2VR::Menu::SaveSettings();
#if defined(MEVR_GAME_LE2)
    constexpr char const* kIniName = "MELE2VR.ini";
#else
    constexpr char const* kIniName = "MELE3VR.ini";
#endif
    log::Info("main menu: the renderer's settings saved to {} ({})", kIniName, why != nullptr ? why : "?");
}

RenderTarget GetRenderTarget() noexcept {
    RenderTarget t;
    t.settable = true;
    t.dlssStereo = ME2VR::CalcViewHook::GetVrEnabled() && ME2VR::CalcViewHook::GetVrMode() == 4 &&
                   ME2VR::CalcViewHook::GetMevrLifeSize()
#if defined(MEVR_GAME_LE3)
                   && ME2VR::Me2Xr::GetMevrEyeFrustum()
#endif
        ;
    unsigned fileW = 0, fileH = 0, liveW = 0, liveH = 0, recW = 0, recH = 0;
    ME2VR::D3DCapture::MevrRenderTarget(&fileW, &fileH, &liveW, &liveH);
    ME2VR::Me2Xr::MevrRecommendedEyeSize(&recW, &recH);
    t.width = static_cast<int>(fileW);
    t.height = static_cast<int>(fileH);
    t.liveWidth = static_cast<int>(liveW);
    t.liveHeight = static_cast<int>(liveH);
    t.recommendedWidth = static_cast<int>(recW);
    t.recommendedHeight = static_cast<int>(recH);
    t.multiple = 8;
#if defined(MEVR_GAME_LE2)
    t.minAspect = 16.0f / 9.0f;
#endif
    return t;
}

bool SetRenderTarget(int width, int height) noexcept {
    return width > 0 && height > 0 &&
           ME2VR::D3DCapture::MevrSetRenderTarget(static_cast<unsigned>(width), static_cast<unsigned>(height));
}

void LogLine(std::string const& line) noexcept {
    ME2VR::Log::Line(line);
}

int GameMode() noexcept {
#if defined(MEVR_GAME_LE2)
    return ME2VR::EngineProbe::ReadGameModeSEH();
#else
    return ME2VR::EngineProbe::ReadGameMode();
#endif
}

int MoveStickHeadLookYawUU() noexcept {
    return ME2VR::Menu::GetMoveFollowsHead() ? ME2VR::CalcViewHook::HeadLookYawUU() : 0;
}

FirstPersonControl FirstPersonControlState() noexcept {
    return {true, ME2VR::EngineProbe::GetFirstPerson(), true, ME2VR::CalcViewHook::Installed()};
}

bool SetFirstPersonEnabled(bool enabled) noexcept {
    ME2VR::EngineProbe::SetFirstPerson(enabled);
    return ME2VR::EngineProbe::GetFirstPerson() == enabled;
}

bool FirstPersonOwned() noexcept {
    return ME2VR::EngineProbe::GetFirstPerson();
}

std::uint64_t HeadArmSequence() noexcept {
    return 0;
}

HWND GameWindow() noexcept {
    if (HWND const known = gGameWindow.load(std::memory_order_relaxed)) {
        return known;
    }
    IDXGISwapChain* const chain = ME2VR::D3DCapture::GetGameSwapChain();
    DXGI_SWAP_CHAIN_DESC desc{};
    if (chain == nullptr || FAILED(chain->GetDesc(&desc)) || desc.OutputWindow == nullptr) {
        return nullptr;
    }
    gGameWindow.store(desc.OutputWindow, std::memory_order_relaxed);
    return desc.OutputWindow;
}

HudSettings Hud() noexcept {
    std::lock_guard const lock(gHudMutex);
    RefreshHudLocked();
    return gHud;
}

void SetHud(HudSettings const& hud) noexcept {
    std::lock_guard const lock(gHudMutex);
    gHud = hud;
    gHudLoaded = true;
    std::wstring const& path = SettingsPath();
    if (!path.empty()) {
        gHudSettingsGen = vr::settings_file::Generation(path.c_str());
    }
}

PanelSettings Panels() noexcept {
    return {};
}

float RecenterTiltDeg() noexcept {
    return 60.0f;
}

void SetScreenReticleHidden(bool hidden) noexcept {
    screen_reticle_request::Set(hidden);
}

bool ScreenReticleHidden() noexcept {
    return screen_reticle_request::Get();
}

void SetAuthoredHudLayout(bool on) noexcept {
#if defined(MEVR_GAME_LE2)
    ME2VR::PcHud::SetAuthoredLayout(on);
#else
    (void)on;
#endif
}

void SetModHandAim(bool on) noexcept {
    if (gModHandAim.exchange(on, std::memory_order_relaxed) != on) {
        log::Info("{}: the mod {} weapons with the right controller", Capabilities().name, on ? "aims" : "no longer aims");
    }
}

bool ModHandAim() noexcept {
    return gModHandAim.load(std::memory_order_relaxed);
}

} // namespace mevr::host::renderer
