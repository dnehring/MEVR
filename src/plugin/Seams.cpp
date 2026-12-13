// SPDX-License-Identifier: MIT
// The seams every Halcyon renderer's host answers the same way (src/halcyon/MevrSeams.h), implemented once for LE1, LE2
// and LE3: the game thread and its queue, the key poll, the menu key, our main menu, the cinema screen's two settings and
// which OpenXR runtime this process uses. The seams whose answer differs per game are in that game's bridge
// (plugin/HalcyonBridge.cpp and HalcyonOverlays.cpp for LE1, HalcyonLe2Bridge.cpp, HalcyonLe3Bridge.cpp) until those are
// merged; research/trilogy-seams.md lists where each one is.

#include "halcyon/MevrSeams.h"
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
#include "core/Log.hpp"
#include "core/vr/RenderTarget.hpp"
#include "engine/SettingsFile.hpp"
#endif
#if defined(MEVR_STEREO_NGX)
#include "core/d3d11/StereoDlss.hpp"
#endif
#if defined(MEVR_STEREO_NGX) && (defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3))
#include "plugin/DepthLayer.hpp"
#endif

#include "plugin/AlternateEyeExperiment.hpp"
#include "core/Window.hpp"
#include "plugin/CineScreen.hpp"
#include "plugin/FootageHold.hpp"
#include "plugin/GameThreadCalls.hpp"
#if defined(MEVR_WITH_MAIN_MENU)
#include "plugin/MainMenu.hpp"
#endif
#include "plugin/Renderer.hpp"
#include "plugin/Spectator.hpp"
#include "plugin/Upscale.hpp"
#include "plugin/Vfx.hpp"
#if defined(MEVR_WITH_HALCYON_LE2)
#include "plugin/SkycarControls.hpp"
#endif

#include <dxgi.h>

#include <algorithm>
#include <cwctype>
#include <limits>
#include <string>

namespace MevrSeams {

// ProcessEvent on the game thread only (research/36): a renderer's Present-thread calls go to plugin/GameThreadCalls, the
// queue the host drains at the start of the next engine tick (plugin/Entry).
bool OnGameThread() noexcept {
    return mevr::host::game_thread::OnGameThread();
}

bool QueueProcessEvent(void* object, void* function, void const* params, std::uint32_t size) noexcept {
    return size == kFunctionParmsSize ? mevr::host::game_thread::Queue(object, function, params)
                                      : mevr::host::game_thread::Queue(object, function, params, size);
}

bool KeyDown(int vk) noexcept {
    return mevr::window::KeyDownInGame(vk);  // the game's window (or its console), not another program's
}

#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
unsigned SequelEyeDimensionLimit() noexcept {
    // D3D11's largest texture side: no setting since 2026-12-06 (core/vr/RenderTarget kMaxEyeDimension).
    return mevr::vr::render_target::kMaxEyeDimension;
}

void LimitSequelEyeSize(unsigned& width, unsigned& height) noexcept {
    constexpr unsigned maxInt = std::numeric_limits<int>::max();
    auto const size = mevr::vr::render_target::LimitEyeSize(
        {static_cast<int>(std::min(width, maxInt)), static_cast<int>(std::min(height, maxInt))}, SequelEyeDimensionLimit());
    width = size.width;
    height = size.height;
}

void LimitSequelGameSize(unsigned& width, unsigned& height) noexcept {
    LimitSequelEyeSize(width, height);
#if defined(MEVR_STEREO_NGX)
    namespace rt = mevr::vr::render_target;
    namespace sf = mevr::vr::settings_file;
    auto const file = mevr::engine::SettingsFile();
    unsigned const mode = mevr::dlss::Available() ? sf::Int(L"Stereo", L"dlssSr", 0, file.c_str()) : 0u;  // no plugin: off
    if (mode != 1 && mode != 2) return;
    unsigned baseW = sf::Int(L"Stereo", L"dlssBaseWidth", 0, file.c_str());
    unsigned baseH = sf::Int(L"Stereo", L"dlssBaseHeight", 0, file.c_str());
    if (!baseW || !baseH || std::max(baseW, baseH) <= SequelEyeDimensionLimit()) return;
    LimitSequelEyeSize(baseW, baseH);
#if defined(MEVR_WITH_HALCYON_LE2)
    rt::Shape const shape{8, 16.f / 9.f};
#else
    rt::Shape const shape{8, 0.f};
#endif
    auto const tier = sf::Int(L"Stereo", L"dlssSrQuality", 0, file.c_str());
    constexpr char const* presets[] = {"dlss-quality", "dlss-performance", "dlss-ultra", "dlss-dlaa", "dlss-balanced",
                                       "dlss-ultraquality"};
    auto const input = rt::DlssInputSize(shape, presets[tier <= 5 ? tier : 0],
                                        {static_cast<int>(baseW), static_cast<int>(baseH)});
    if (input.width && input.height) {
        width = input.width;
        height = input.height;
    }
#endif
}
#endif

// The eye images' size for a renderer that makes them at the picture's size (the sequels'): larger when ME1's eye
// upscale has something to scale to (plugin/Upscale, [Upscale] method; research/27 "One eye-image pipeline").
void EyeImageSize(std::uint32_t sourceWidth, std::uint32_t sourceHeight, std::uint32_t recommendedWidth,
    std::uint32_t recommendedHeight, std::uint32_t* width, std::uint32_t* height) noexcept {
#if defined(MEVR_STEREO_NGX) && (defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3))
    auto const dlss = mevr::host::depth_layer::SessionDlssStatus();
    if (dlss.mode && recommendedWidth && recommendedHeight) {
#if defined(MEVR_WITH_HALCYON_LE2)
        constexpr float minAspect = 16.f / 9.f;
#else
        constexpr float minAspect = 0.f;
#endif
        // What DLSS is set to make (PrepareSr's target), so its output goes into the eyes as it is (research/78, 2026-12-08:
        // DLAA's 5232 x 2944 had been squeezed into the headset's 2688 x 1512 and looked soft).
        constexpr unsigned maxInt = std::numeric_limits<int>::max();
        auto const output = mevr::vr::render_target::DlssEyeSize({8, minAspect},
            dlss.quality == static_cast<int>(mevr::dlss::Quality::DLAA),
            {static_cast<int>(std::min(dlss.baseWidth, maxInt)), static_cast<int>(std::min(dlss.baseHeight, maxInt))},
            {static_cast<int>(std::min(sourceWidth, maxInt)), static_cast<int>(std::min(sourceHeight, maxInt))},
            static_cast<int>(std::min(recommendedWidth, maxInt)), static_cast<int>(std::min(recommendedHeight, maxInt)));
        static bool told = false;   // once a session: the eyes are larger than the tier would make them
        if (!told && mevr::vr::render_target::DlssEyeAtPictureSize({8, minAspect},
                dlss.quality == static_cast<int>(mevr::dlss::Quality::DLAA), {static_cast<int>(dlss.baseWidth),
                static_cast<int>(dlss.baseHeight)}, {static_cast<int>(sourceWidth), static_cast<int>(sourceHeight)},
                static_cast<int>(recommendedWidth), static_cast<int>(recommendedHeight))) {
            told = true;
            mevr::log::Info("stereo DLSS: no saved DLSS size and the picture ({}x{}) is larger than the headset's {}x{}: "
                "DLSS makes the picture's own size (as DLAA); the menu's DLSS tier sizes the render for the next launch",
                sourceWidth, sourceHeight, recommendedWidth, recommendedHeight);
        }
        unsigned w = output.width, h = output.height;
        LimitSequelEyeSize(w, h);
        if (width) *width = w;
        if (height) *height = h;
        return;
    }
#endif
    mevr::vr::upscale::Size size =
        mevr::host::upscale::EyeImageSize(sourceWidth, sourceHeight, recommendedWidth, recommendedHeight);
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    LimitSequelEyeSize(size.width, size.height);
#endif
    if (width != nullptr) {
        *width = size.width;
    }
    if (height != nullptr) {
        *height = size.height;
    }
}

bool OnMenuKey(bool ownMenuOpen) noexcept {
#if defined(MEVR_WITH_MAIN_MENU)
    // The renderer's menu key (\ in our deploy and baselines) is our menu's; with Ctrl or Shift held, Halcyon's own (a
    // developer fallback). While Halcyon's menu is open, the key closes it as before.
    bool const modifier = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0 || (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    if (!modifier && !ownMenuOpen) {
        mevr::host::main_menu::Toggle("the menu key");
        return true;
    }
    if (mevr::host::main_menu::IsOpen()) {
        mevr::host::main_menu::SetOpen(false, "Ctrl/Shift + the menu key: Halcyon's menu instead");
    }
#else
    (void)ownMenuOpen;
#endif
    return false;
}

bool MainMenuOpen() noexcept {
#if defined(MEVR_WITH_MAIN_MENU)
    return mevr::host::main_menu::IsOpen();
#else
    return false;
#endif
}

bool CineScreenWanted(bool conversation) noexcept {
    // The renderer has the screen (the same capability our menu reads to offer it) and the player chose it.
    return mevr::host::renderer::Capabilities().cineScreen && mevr::host::cine_screen::Wanted(conversation);
}

bool CineScreenFullRate() noexcept {
    return mevr::host::cine_screen::FullRate();
}

void FootageSources(ID3D11DeviceContext* context, ID3D11Texture2D** left, ID3D11Texture2D** right, std::uint64_t frameSerial,
                    bool screenUp) noexcept {
    mevr::host::footage_hold::Sources(context, left, right, frameSerial, screenUp);
}

namespace {
bool NamesSteamVr(std::wstring path) {
    std::transform(path.begin(), path.end(), path.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return path.find(L"steamvr") != std::wstring::npos || path.find(L"steamxr") != std::wstring::npos;
}
} // namespace

bool XrRuntimeIsSteamVr() noexcept {
    // XR_RUNTIME_JSON, which the statically linked loader takes over the machine's active runtime: our [Debug]
    // openxrRuntime (set at attach, before the renderer asks), or the user's own.
    wchar_t manifest[1024] = {};
    if (GetEnvironmentVariableW(L"XR_RUNTIME_JSON", manifest, 1024) > 0) {
        return NamesSteamVr(manifest);
    }
    HKEY key = nullptr;
    bool steam = false;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        wchar_t path[1024] = {};
        DWORD bytes = sizeof(path) - sizeof(wchar_t);
        DWORD type = 0;
        if (RegQueryValueExW(key, L"ActiveRuntime", nullptr, &type, reinterpret_cast<LPBYTE>(path), &bytes) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ)) {
            steam = NamesSteamVr(path);
        }
        RegCloseKey(key);
    }
    return steam;
}

// The power VFX into a world eye (plugin/Vfx). Life-size stereo renders pass 0 for the left eye (its swap is ignored), so the
// eye's depth is its own pass's; under the hybrid pass 0 is the full eye, whichever it is (the controller's eyeDepthPasses).
void EyeEffects(ID3D11DeviceContext* context, int eye, ID3D11Texture2D* image, const float pose[7], const float fov[4]) noexcept {
    if (context == nullptr || image == nullptr || pose == nullptr || fov == nullptr || eye < 0 || eye > 1) {
        return;
    }
    XrPosef p{};
    p.position = {pose[0], pose[1], pose[2]};
    p.orientation = {pose[3], pose[4], pose[5], pose[6]};
    XrFovf const f{fov[0], fov[1], fov[2], fov[3]};
    __try {
        mevr::host::vfx::DrawEye(context, eye, mevr::host::alternate_eye::eyeDepthPasses.pass[eye], image, p, f);
#if defined(MEVR_WITH_HALCYON_LE2)
        mevr::host::skycar::DrawEye(context, eye, image, p, f);
#endif
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // A fault here must not end the render thread behind the engine's handler (CLAUDE.md "a fault on the render thread").
    }
}

// Whether the power VFX may draw this frame (plugin/Vfx): LE1 then holds its pair's eyes for EyeEffects at the submit.
bool EyeEffectsWanted() noexcept {
    try {
        mevr::host::vfx::Prepare();
        return mevr::host::vfx::WantsDepth() || mevr::host::vfx::WarmPending();  // the warm-up's one frame (research/86 10.8)
    } catch (...) {
        return false;
    }
}

// The dash's sweep of the view (plugin/Vfx).
void ViewMoveOffset(bool replay, const float camera[3], float out[3]) noexcept {
    if (out == nullptr) {
        return;
    }
    out[0] = out[1] = out[2] = 0.0f;
    __try {
        mevr::host::vfx::ViewMove(replay, camera, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = out[1] = out[2] = 0.0f;
    }
}

// The streamer view (research/49): the host spectator decides the window's pace and draws its picture, every game's host.
int SpectatorPresent() noexcept {
    return mevr::host::spectator::PresentDecision();
}

void SpectatorMirror(void* swapChain) noexcept {
    auto* chain = static_cast<IDXGISwapChain*>(swapChain);
#if defined(MEVR_WITH_HALCYON_LE2)
    if (!mevr::host::spectator::OwnsWindow()) {
        __try {
            mevr::host::skycar::DrawMirror(chain);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            // Preserve the desktop frame if the overlay faults on the render thread.
        }
        return;
    }
#endif
    mevr::host::spectator::MirrorPresent(chain);
}

} // namespace MevrSeams
