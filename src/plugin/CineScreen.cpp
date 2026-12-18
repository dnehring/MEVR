// SPDX-License-Identifier: MIT
// Conversations and cutscenes on a 3D cinema screen (research/52): settings, each frame's plan, logs, snapshot status.
// Both Halcyon hosts (LE1's MevrBridge seams at the end forward to the shared functions; research/le2-cinema.md for LE2).
#include "plugin/CineScreen.hpp"

#if defined(MEVR_WITH_HALCYON)
#include "halcyon/le1/mevr_bridge.h"
#endif
#include "plugin/FootageHold.hpp"
#include "plugin/Renderer.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/ConversationWorld.hpp"
#include "core/vr/SettingsFile.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>

namespace mevr::host::cine_screen {
namespace {

namespace cs = mevr::vr::cine_screen;

constexpr std::uint64_t kSettingsEveryMs = 1000;
constexpr std::uint64_t kActiveForMs = 500;      // a submit within this: a scene is on the screen
constexpr std::uint64_t kSummaryEveryMs = 10000;

std::mutex gMutex;
cs::Settings gSettings;
bool gSettingsLogged = false;
cs::Frame gFrame;                // the last plan
float gFrameHalfH = 0.0f;
float gFrameIpdM = 0.0f;
bool gPlanned = false;
std::uint64_t gSubmitMs = 0;     // the last submit on the screen
bool gSubmitConversation = false;
bool gStereoSource = true;
std::uint64_t gMonoFallbackFrames = 0;
float gHeightM = 0.0f;
std::uint64_t gSceneFrames = 0;  // submits since this scene started on the screen
std::uint64_t gSummaryMs = 0;
float gMinBaseline = 0.0f, gMaxBaseline = 0.0f;
bool gCapLogged = false;

float ReadFloat(wchar_t const* key, float fallback, std::wstring const& path) {
    wchar_t text[64] = {};
    mevr::vr::settings_file::String(L"Cinematics", key, L"", text, static_cast<DWORD>(std::size(text)), path.c_str());
    std::string narrow;
    for (wchar_t const* p = text; *p != L'\0' && *p < 128; ++p) {
        narrow.push_back(static_cast<char>(*p));
    }
    std::optional<double> const value = mevr::ini::Number(narrow);  // never strtod (the C locale)
    return value && std::isfinite(*value) ? static_cast<float>(*value) : fallback;
}

bool Same(cs::Settings const& a, cs::Settings const& b) {
    return a.conversations == b.conversations && a.cutscenes == b.cutscenes && a.frontEnd == b.frontEnd && a.distanceM == b.distanceM &&
           a.widthM == b.widthM &&
           a.depth == b.depth && a.convergeM == b.convergeM && a.aspect == b.aspect && a.fullRate == b.fullRate && a.remoteHalfRate == b.remoteHalfRate &&
           a.backdrop == b.backdrop && a.backdropBrightness == b.backdropBrightness && a.fadeS == b.fadeS &&
           a.uiLayer == b.uiLayer && a.uiForwardM == b.uiForwardM;
}

// Refresh settings outside gMutex using SettingsCache::Generation(), only taking gMutex to commit changes.
void RefreshSettings(std::uint64_t now) {
    static std::atomic<bool> gSettingsReady{false};
    static std::atomic<std::uint64_t> gSettingsCheckMs{0};
    static std::atomic<std::uint64_t> gSettingsGen{0};
    static std::mutex gInitMutex;
    bool const firstLoad = !gSettingsReady.load(std::memory_order_acquire);
    if (!firstLoad) {
        std::uint64_t prev = gSettingsCheckMs.load(std::memory_order_relaxed);
        if (prev != 0 && now >= prev && now - prev < kSettingsEveryMs) {
            return;
        }
        if (!gSettingsCheckMs.compare_exchange_strong(prev, now, std::memory_order_acq_rel)) {
            return;
        }
    }
    std::unique_lock<std::mutex> initLock(gInitMutex, std::defer_lock);
    if (firstLoad) {
        initLock.lock();
        if (gSettingsReady.load(std::memory_order_acquire)) {
            return;
        }
        gSettingsCheckMs.store(now, std::memory_order_release);
    }
    std::wstring const& path = mevr::host::SettingsPath();
    std::uint64_t const gen = !path.empty() ? mevr::vr::settings_file::Generation(std::filesystem::path(path)) : 0;
    if (!firstLoad && gSettingsGen.load(std::memory_order_acquire) == gen && gen != 0) {
        return;
    }
    cs::Settings s;
    if (!path.empty()) {
        {   // 0/vr, 1/screen, or world (research/59: the mod shows it in the world; what it leaves out, the set pieces, comes here)
            wchar_t text[32] = {};
            mevr::vr::settings_file::String(L"Cinematics", L"conversations", L"", text, static_cast<DWORD>(std::size(text)), path.c_str());
            std::string narrow;
            for (wchar_t const* p = text; *p != L'\0' && *p < 128; ++p) {
                narrow.push_back(static_cast<char>(*p));
            }
            namespace cw = mevr::vr::conversation_world;
            cw::Mode const mode = cw::ParseMode(narrow.c_str(), s.conversations ? cw::Mode::Screen : cw::Mode::Vr);
            s.conversations = mode == cw::Mode::Screen || mode == cw::Mode::World;
        }
        s.cutscenes = mevr::vr::settings_file::Int(L"Cinematics", L"cutscenes", s.cutscenes ? 1 : 0, path.c_str()) != 0;
        s.frontEnd = mevr::vr::settings_file::Int(L"Cinematics", L"frontEnd", s.frontEnd ? 1 : 0, path.c_str()) != 0;
        s.distanceM = ReadFloat(L"distanceM", s.distanceM, path);
        s.widthM = ReadFloat(L"widthM", s.widthM, path);
        s.depth = ReadFloat(L"depth", s.depth, path);
        s.convergeM = ReadFloat(L"convergeM", s.convergeM, path);
        s.aspect = ReadFloat(L"aspect", s.aspect, path);
        s.fullRate = mevr::vr::settings_file::Int(L"Cinematics", L"fullRate", s.fullRate ? 1 : 0, path.c_str()) != 0;
        {   // half | full (research/85: the footage at half rate, the owner's request of 2026-11-22)
            wchar_t rate[16] = {};
            mevr::vr::settings_file::String(L"Cinematics", L"remoteRate", L"half", rate, static_cast<DWORD>(std::size(rate)), path.c_str());
            s.remoteHalfRate = _wcsicmp(rate, L"full") != 0;
        }
        s.backdrop = mevr::vr::settings_file::Int(L"Cinematics", L"backdrop", s.backdrop ? 1 : 0, path.c_str()) != 0;
        s.backdropBrightness = ReadFloat(L"backdropBrightness", s.backdropBrightness, path);
        s.fadeS = ReadFloat(L"fadeS", s.fadeS, path);
        s.uiLayer = mevr::vr::settings_file::Int(L"Cinematics", L"uiLayer", s.uiLayer ? 1 : 0, path.c_str()) != 0;
        s.uiForwardM = cs::ResolveUiForwardM(ReadFloat(L"uiForwardM", s.uiForwardM, path), ReadFloat(L"uiAtScreenDepth", -1.0f, path));
    }
    s = cs::Clamped(s);
    std::lock_guard lock(gMutex);
    if (!gSettingsLogged || !Same(s, gSettings)) {
        gSettingsLogged = true;
        gCapLogged = false;
        mevr::log::Info("cine screen: [Cinematics] conversations = {}, cutscenes = {} (on the 3D screen while Halcyon's VR conversations / "
                        "cutscenes are on; off: in VR as before), frontEnd = {} (the title and its menus); the screen {:.2f} m wide at "
                        "{:.2f} m, depth {:.2f}% of its width "
                        "(at most {:.2f}% for a 64 mm eye distance), the scene {:.2f} m away on the screen plane, {}, {}, {}, {}",
            s.conversations ? 1 : 0, s.cutscenes ? 1 : 0, s.frontEnd ? 1 : 0, s.widthM, s.distanceM, s.depth * 100.0f,
            cs::MaxDepth(s.widthM, cs::kDefaultIpdM) * 100.0f, s.convergeM,
            s.aspect > 0.0f ? std::format("the eye image's middle band at {:.2f}:1 (aspect)", s.aspect)
                            : std::string("the whole eye image (aspect = 0)"),
            std::string(s.fullRate ? "at the headset's rate (fullRate)" : "at Halcyon's cinematic cap, half the display rate (fullRate = 0)") +
                (s.remoteHalfRate ? ", remote shots at half the game's rate (remoteRate = half)" : ", remote shots at that rate too (remoteRate = full)"),
            s.backdrop ? std::format("a floor and a horizon around it (backdrop, brightness {:.2f})", s.backdropBrightness)
                       : std::string("in the dark (backdrop = 0)"),
            s.uiLayer ? std::format("the game's UI on a layer {:.2f} m in front of the screen (uiLayer)", s.uiForwardM)
                      : std::string("the game's UI in the eye images, at the far depth (uiLayer = 0)"));
    }
    gSettings = s;
    gSettingsGen.store(gen, std::memory_order_release);
    gSettingsReady.store(true, std::memory_order_release);
}

} // namespace

cs::Frame PlanFrame(float halfH, float ipdM, float unitsPerMeter) {
    RefreshSettings(GetTickCount64());
    std::lock_guard lock(gMutex);
    gFrame = cs::Plan(gSettings, ipdM, unitsPerMeter, halfH);
    gFrameHalfH = halfH;
    gFrameIpdM = ipdM;
    gPlanned = true;
    if (gFrame.depthCapped && !gCapLogged) {
        gCapLogged = true;
        mevr::log::Info("cine screen: depth {:.2f}% asked, {:.2f}% used: on a {:.2f} m screen more would put infinity's disparity past "
                        "{:.0f}% of your {:.1f} mm eye distance (the eyes would diverge)",
            gSettings.depth * 100.0f, gFrame.depth * 100.0f, gSettings.widthM, cs::kDivergenceShare * 100.0f,
            (ipdM > 0.0f ? ipdM : cs::kDefaultIpdM) * 1000.0f);
    }
    return gFrame;
}

std::string StatusJson() {
    std::lock_guard lock(gMutex);
    std::uint64_t const now = GetTickCount64();
    bool const active = gSubmitMs != 0 && now - gSubmitMs < kActiveForMs;
    auto j = [](float v) { return std::isfinite(v) ? std::format("{:.5g}", v) : std::string("null"); };
    return std::format("{{\"active\": {}, \"kind\": \"{}\", \"sceneFrames\": {}, \"stereoSource\": {}, \"monoFallbackFrames\": {}, \"settings\": {{\"conversations\": {}, \"cutscenes\": {}, "
                       "\"distanceM\": {}, \"widthM\": {}, \"depth\": {}, \"convergeM\": {}, \"aspect\": {}, \"fullRate\": {}, \"remoteRate\": \"{}\", \"uiLayer\": {}, "
                       "\"uiForwardM\": {}}}, \"plan\": {{\"valid\": {}, \"depth\": {}, "
                       "\"crop\": {}, \"baselineUU\": {}, \"halfHDeg\": {}, \"ipdM\": {}, \"depthCapped\": {}}}, \"heightM\": {}, \"footage\": {}}}",
        active ? "true" : "false", gSubmitConversation ? "conversation" : "cutscene", gSceneFrames, gStereoSource ? "true" : "false", gMonoFallbackFrames, gSettings.conversations ? "true" : "false",
        gSettings.cutscenes ? "true" : "false", j(gSettings.distanceM), j(gSettings.widthM), j(gSettings.depth), j(gSettings.convergeM),
        j(gSettings.aspect), gSettings.fullRate ? "true" : "false", gSettings.remoteHalfRate ? "half" : "full", gSettings.uiLayer ? "true" : "false", j(gSettings.uiForwardM),
        gPlanned ? "true" : "false", j(gFrame.depth), j(gFrame.crop), j(gFrame.baselineUU), j(gFrameHalfH * 57.29578f), j(gFrameIpdM),
        gFrame.depthCapped ? "true" : "false", j(gHeightM), mevr::host::footage_hold::StatusJson());
}

bool FrontEndWanted() noexcept {
    RefreshSettings(GetTickCount64());
    std::lock_guard lock(gMutex);
    return gSettings.frontEnd;
}

UiLayer UiLayerWanted() noexcept {
    RefreshSettings(GetTickCount64());
    std::lock_guard lock(gMutex);
    return {gSettings.uiLayer, gSettings.uiForwardM};
}

float FadeSeconds() noexcept {
    RefreshSettings(GetTickCount64());
    std::lock_guard lock(gMutex);
    return gSettings.fadeS;
}

Backdrop BackdropWanted() noexcept {
    RefreshSettings(GetTickCount64());
    std::lock_guard lock(gMutex);
    return {gSettings.backdrop, gSettings.backdropBrightness};
}

bool Wanted(bool conversation) noexcept {
    RefreshSettings(GetTickCount64());
    std::lock_guard lock(gMutex);
    return conversation ? gSettings.conversations : gSettings.cutscenes;
}

// [Cinematics] remoteRate = half (research/85).
bool RemoteHalfRate() noexcept {
    RefreshSettings(GetTickCount64());
    std::lock_guard lock(gMutex);
    return gSettings.remoteHalfRate;
}

bool FullRate() noexcept {
    RefreshSettings(GetTickCount64());
    std::lock_guard lock(gMutex);
    return gSettings.fullRate;
}

Quads QuadsNow(unsigned eyeWidth, unsigned eyeHeight) noexcept {
    Quads out;
    std::lock_guard lock(gMutex);
    out.distanceM = gSettings.distanceM;
    out.widthM = gSettings.widthM;
    out.crop = gPlanned ? gFrame.crop : 0.0f;
    cs::EyeRects const rects = cs::Rects(static_cast<int>(eyeWidth), static_cast<int>(eyeHeight), out.crop, gSettings.aspect);
    cs::Rect const* const eyes[2] = {&rects.left, &rects.right};
    for (int e = 0; e < 2; ++e) {
        out.rect[e][0] = eyes[e]->x;
        out.rect[e][1] = eyes[e]->y;
        out.rect[e][2] = eyes[e]->width;
        out.rect[e][3] = eyes[e]->height;
    }
    out.heightM = cs::HeightM(rects, out.widthM);
    out.planned = gPlanned;
    return out;
}

void NoteSubmit(bool conversation, float heightM, bool stereoSource) noexcept {
    std::lock_guard lock(gMutex);
    std::uint64_t const now = GetTickCount64();
    bool const starting = gSubmitMs == 0 || now - gSubmitMs >= kActiveForMs || conversation != gSubmitConversation;
    gSubmitMs = now;
    gSubmitConversation = conversation;
    gStereoSource = stereoSource;
    gHeightM = heightM;
    float const b = gFrame.baselineUU;
    if (starting) {
        gSceneFrames = 0;
        gMonoFallbackFrames = 0;
        gSummaryMs = now;
        gMinBaseline = gMaxBaseline = b;
        mevr::log::Info("cine screen: a {} on the 3D screen: {:.2f} x {:.2f} m at {:.2f} m, depth {:.2f}% (each eye drops {:.2f}% of its "
                        "image), the cameras {:.2f} units apart for a {:.1f}-degree lens",
            conversation ? "conversation" : "cutscene", gSettings.widthM, heightM, gSettings.distanceM,
            gFrame.depth * 100.0f, gFrame.crop * 100.0f, b, gFrameHalfH * 2.0f * 57.29578f);
    }
    ++gSceneFrames;
    if (!stereoSource) ++gMonoFallbackFrames;
    gMinBaseline = std::min(gMinBaseline, b);
    gMaxBaseline = std::max(gMaxBaseline, b);
    if (now - gSummaryMs >= kSummaryEveryMs) {
        mevr::log::Info("cine screen: {} frames of this {} on the screen; the cameras {:.2f}..{:.2f} units apart (the lens now {:.1f} degrees)",
            gSceneFrames, conversation ? "conversation" : "cutscene", gMinBaseline, gMaxBaseline, gFrameHalfH * 2.0f * 57.29578f);
        gSummaryMs = now;
        gMinBaseline = gMaxBaseline = b;
    }
}

} // namespace mevr::host::cine_screen

#if defined(MEVR_WITH_HALCYON)
// LE1's seams (src/halcyon/le1/mevr_bridge.h), forwarded to the shared functions above.
namespace MELEVR::MevrBridge {

bool CineScreenQuadsNow(unsigned eyeWidth, unsigned eyeHeight, CineScreenQuads* out) noexcept {
    if (out == nullptr) {
        return false;
    }
    mevr::host::cine_screen::Quads const q = mevr::host::cine_screen::QuadsNow(eyeWidth, eyeHeight);
    out->distanceM = q.distanceM;
    out->widthM = q.widthM;
    out->crop = q.crop;
    for (int e = 0; e < 2; ++e) {
        for (int i = 0; i < 4; ++i) {
            out->rect[e][i] = q.rect[e][i];
        }
    }
    out->heightM = q.heightM;
    return q.planned;
}

void NoteCineScreenSubmit(bool conversation, float heightM) noexcept {
    mevr::host::cine_screen::NoteSubmit(conversation, heightM);
}

void CineScreenPointerPlane(PanelPose* placed, float* width, float* height, float const headPosition[3]) noexcept {
    if (placed == nullptr || width == nullptr || height == nullptr || headPosition == nullptr || !HudPanelArmed()) {
        return;   // the UI is in the eye images (or nowhere yet): the pointer stays on the screen's plane
    }
    mevr::host::cine_screen::UiLayer const layer = mevr::host::cine_screen::UiLayerWanted();
    if (!layer.on) {
        return;
    }
    float const origin[3] = {0.0f, 0.0f, 0.0f};
    mevr::vr::cine_screen::UiPlace const at =
        mevr::vr::cine_screen::PlaceUi(placed->position, placed->headLocked ? origin : headPosition, layer.forwardM);
    if (!at.valid) {
        return;
    }
    for (int i = 0; i < 3; ++i) {
        placed->position[i] = at.position[i];
    }
    *width *= at.scale;
    *height *= at.scale;
}

} // namespace MELEVR::MevrBridge
#endif
