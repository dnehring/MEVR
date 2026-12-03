// SPDX-License-Identifier: MIT
// The power wheel's quads (plugin/PowerWheel.hpp). Drawn with ImGui in a context of our own: Halcyon's menu keeps the
// default one; both run on the Present thread, and the current context is always put back.

#include "plugin/PowerWheel.hpp"

#include "core/Log.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/HudPieces.hpp"
#include "core/vr/ArmOverlay.hpp"
#include "core/vr/InteractLabel.hpp"
#include "core/vr/OverlayPlacement.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/SquadPlace.hpp"
#include "core/vr/SquadPowerWheel.hpp"
#include "plugin/Glow.hpp"
#include "plugin/Renderer.hpp"
#include "plugin/PowerIcons.hpp"
#include "plugin/PowerWheelDraw.hpp"
#include "plugin/TestLoop.hpp"
#include "plugin/Swapchains.hpp"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "engine/SettingsFile.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#ifndef XR_USE_PLATFORM_WIN32
#define XR_USE_PLATFORM_WIN32
#endif
#ifndef XR_USE_GRAPHICS_API_D3D11
#define XR_USE_GRAPHICS_API_D3D11
#endif
#include <openxr/openxr_platform.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mevr::host::power_wheel {
namespace {

using Microsoft::WRL::ComPtr;
namespace pw = vr::power_wheel;
namespace draw = power_wheel_draw;
namespace icons = power_icons;

constexpr std::int64_t kSwapchainFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;  // the bytes are sRGB already
constexpr float kHintWidthM = 0.30f;

// A canvas: ImGui draws into `canvas`, the glow writes `result`, which is copied into the swapchain's image.
struct Canvas {
    unsigned width = 0;
    unsigned height = 0;
    ComPtr<ID3D11Texture2D> canvas;
    ComPtr<ID3D11RenderTargetView> canvasRtv;
    ComPtr<ID3D11ShaderResourceView> canvasSrv;
    ComPtr<ID3D11Texture2D> result;
    ComPtr<ID3D11RenderTargetView> resultRtv;
    XrSwapchain swapchain = XR_NULL_HANDLE;
    std::vector<ID3D11Texture2D*> images;  // owned by the runtime
    bool swapchainFailed = false;  // refused at swapchainFailedMs
    std::uint64_t swapchainFailedMs = 0;
    char const* name = "";
    XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
};

struct Gpu {
    ComPtr<ID3D11Device> device;
    ImGuiContext* imgui = nullptr;
    draw::Fonts fonts;
    glow::Glow glow;
    std::map<int, ComPtr<ID3D11ShaderResourceView>> icons;
    bool failed = false;
};
Gpu gGpu;
Canvas gWheel{draw::kCanvas, draw::kCanvas};
Canvas gHint{draw::kHintWidth, draw::kHintHeight};
Canvas gLock{draw::kLockCanvas, draw::kLockCanvas};
Canvas gSquad{draw::kCanvas, draw::kCanvas};  // squad placement's wheel at the right hand (game/SquadPlace, 2026-11-05)
Canvas gArmCanvas{draw::kArmWidth, draw::kArmHeight};  // the arm's cooldown overlay (core/vr/ArmOverlay, research/88 section 16)
Canvas gWatch{draw::kWatchCanvas, draw::kWatchCanvas};  // the omni-tool watch on the right wrist under the squad's wheel (2026-12-03)
std::uint64_t gWatchDrawMs = 0;
std::uint32_t gWatchLogged = 0;  // the opening whose watch was logged
bool gArmLogged = false;
std::uint64_t gSquadDrawMs = 0;
bool gSquadLogged = false;
std::uint8_t gLockCasts = 0;    // the casts counter last seen
std::uint64_t gLockCastMs = 0;  // when it last went up
bool gLockShown = false;        // the marker was up last frame (logs each showing's first)
int gLockKind = -1;             // what it last showed: 0 a place, 1 a hostile in sight, 2 one behind cover (a change is logged)
bool gLoggedLockSize = false;
std::uint64_t gLockStartMs = 0;  // for its turning ring
XrSession gSession = XR_NULL_HANDLE;
std::uint64_t gLastDrawMs = 0;
std::uint32_t gLoggedSerial = 0;
char const* gLoggedSource = "";  // where the light came from at the last log of it
std::uint32_t gLoggedCoach = 0;     // the opening whose how-to-cast card was logged...
std::uint8_t gLoggedCoachKind = 0;  // ...and what it showed
bool gLoggedSize = false;
bool gLoggedFirst = false;

bool MakeCanvas(ID3D11Device* device, Canvas& c) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = c.width;
    td.Height = c.height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;  // ImGui's colours are sRGB-encoded bytes; copied raw into the SRGB swapchain
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    return SUCCEEDED(device->CreateTexture2D(&td, nullptr, c.canvas.GetAddressOf())) &&
        SUCCEEDED(device->CreateRenderTargetView(c.canvas.Get(), nullptr, c.canvasRtv.GetAddressOf())) &&
        SUCCEEDED(device->CreateShaderResourceView(c.canvas.Get(), nullptr, c.canvasSrv.GetAddressOf())) &&
        SUCCEEDED(device->CreateTexture2D(&td, nullptr, c.result.GetAddressOf())) &&
        SUCCEEDED(device->CreateRenderTargetView(c.result.Get(), nullptr, c.resultRtv.GetAddressOf()));
}

// Our ImGui context, the canvases and the glow, made once (the game's device lives as long as the process).
bool EnsureGpu(ID3D11Device* device, ID3D11DeviceContext* context) {
    if (gGpu.failed) {
        return false;
    }
    if (gGpu.imgui != nullptr) {
        return gGpu.device.Get() == device;
    }
    if (!MakeCanvas(device, gWheel) || !MakeCanvas(device, gHint) || !MakeCanvas(device, gLock) || !MakeCanvas(device, gSquad) ||
        !MakeCanvas(device, gArmCanvas) || !MakeCanvas(device, gWatch)) {
        log::Error("power wheel: canvas textures failed; no power wheel in the headset");
        gGpu.failed = true;
        return false;
    }
    std::string error;
    if (!gGpu.glow.Initialize(device, &error)) {
        log::Warn("power wheel: {}; drawn without its glow", error);
    }
    gGpu.device = device;
    ImGuiContext* const previous = ImGui::GetCurrentContext();
    gGpu.imgui = ImGui::CreateContext();
    ImGui::SetCurrentContext(gGpu.imgui);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(static_cast<float>(draw::kCanvas), static_cast<float>(draw::kCanvas));
    std::vector<std::filesystem::path> folders;
    if (!mevr::host::SettingsPath().empty()) {
        folders.push_back(mevr::engine::AsiDir() / L"fonts");
    }
    std::string chosen;
    gGpu.fonts = draw::LoadFonts(io, folders, chosen);
    bool const ok = ImGui_ImplDX11_Init(device, context);
    ImGui::SetCurrentContext(previous);  // Halcyon's menu keeps its own (or none)
    if (!ok) {
        log::Error("power wheel: ImGui's D3D11 backend didn't start; no power wheel in the headset");
        gGpu.failed = true;
        return false;
    }
    log::Info("power wheel: ImGui context of its own, canvas {}x{}, hint {}x{}, fonts: {}; glow {}", draw::kCanvas, draw::kCanvas,
        draw::kHintWidth, draw::kHintHeight, chosen, gGpu.glow.Ready() ? "on" : "off");
    return true;
}

ImTextureID Icon(int id) {
    // The game's own icon (vr::power_wheel::GameIcon(its frame, ours); the owner, 2026-12-01), else ours.
    bool const game = vr::power_wheel::IsGameIcon(id);
    int const frame = vr::power_wheel::GameIconFrame(id);
    int ours = vr::power_wheel::GameIconOurs(id);
    if (ours < 0 || ours >= static_cast<int>(icons::Icon::Count)) {
        ours = 0;
    }
    if (!game) {
        id = ours;
    }
    // A game icon drawn as ours (the game-art cache not written yet: a first run) is made again once it is there.
    static std::map<int, std::chrono::steady_clock::time_point> standIns;
    auto it = gGpu.icons.find(id);
    if (game && it != gGpu.icons.end()) {
        auto const stand = standIns.find(id);
        auto const now = std::chrono::steady_clock::now();
        if (stand != standIns.end() && now - stand->second > std::chrono::seconds(5)) {
            stand->second = now;
            if (!icons::GamePicture(frame).empty()) {
                gGpu.icons.erase(it);
                standIns.erase(stand);
                it = gGpu.icons.end();
            }
        }
    }
    if (it == gGpu.icons.end()) {
        std::vector<std::uint32_t> picture = game ? icons::GamePicture(frame) : std::vector<std::uint32_t>{};
        // Ours while the cache is missing, and where the game's frame draws nothing (ME2's 67-73).
        if (game && picture.empty()) standIns[id] = std::chrono::steady_clock::now();
        if (picture.empty()) picture = icons::Picture(static_cast<icons::Icon>(ours));
        std::vector<std::uint32_t> const pixels = icons::Hologram(picture);
        D3D11_TEXTURE2D_DESC td{};
        td.Width = icons::kPixels;
        td.Height = icons::kPixels;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{pixels.data(), icons::kPixels * 4, 0};
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srv;
        if (FAILED(gGpu.device->CreateTexture2D(&td, &data, texture.GetAddressOf())) ||
            FAILED(gGpu.device->CreateShaderResourceView(texture.Get(), nullptr, srv.GetAddressOf()))) {
            srv.Reset();
        }
        it = gGpu.icons.emplace(id, srv).first;
    }
    return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(it->second.Get()));
}

// Draws into the canvas (the game's context; render targets and viewports put back), then the glow into `result`.
template <class Paint>
void Render(ID3D11DeviceContext* context, Canvas& c, float dt, Paint const& paint) {
    ImGuiContext* const previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(gGpu.imgui);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(c.width), static_cast<float>(c.height));
    io.DeltaTime = std::clamp(dt, 1.0f / 500.0f, 0.25f);
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    paint(ImGui::GetBackgroundDrawList());
    ImGui::Render();

    ID3D11RenderTargetView* savedRtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    ID3D11DepthStencilView* savedDsv = nullptr;
    D3D11_VIEWPORT savedViewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE] = {};
    UINT savedViewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, savedRtvs, &savedDsv);
    context->RSGetViewports(&savedViewportCount, savedViewports);
    ID3D11RenderTargetView* target = c.canvasRtv.Get();
    context->OMSetRenderTargets(1, &target, nullptr);
    float const clear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    context->ClearRenderTargetView(target, clear);
    D3D11_VIEWPORT const viewport{0.0f, 0.0f, static_cast<float>(c.width), static_cast<float>(c.height), 0.0f, 1.0f};
    context->RSSetViewports(1, &viewport);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());  // backs up and restores the rest of the pipeline
    context->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, savedRtvs, savedDsv);
    context->RSSetViewports(savedViewportCount, savedViewports);
    for (auto*& r : savedRtvs) {
        if (r != nullptr) {
            r->Release();
        }
    }
    if (savedDsv != nullptr) {
        savedDsv->Release();
    }
    ImGui::SetCurrentContext(previous);
    // The glow runs in a device context state of its own (the game's untouched); without it the plain canvas is copied.
    if (!gGpu.glow.Ready() || !gGpu.glow.Apply(context, c.canvasSrv.Get(), c.width, c.height, c.resultRtv.Get())) {
        context->CopyResource(c.result.Get(), c.canvas.Get());
    }
}

bool EnsureSwapchain(XrSession session, Canvas& c) {
    if (c.swapchain != XR_NULL_HANDLE) {
        return true;
    }
    if (c.swapchainFailed && !swapchains::RetryDue(c.swapchainFailedMs)) {
        return false;  // refused just now (plugin/Swapchains: tried again in 2 s, or once room was freed)
    }
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    info.format = kSwapchainFormat;
    info.sampleCount = 1;
    info.width = c.width;
    info.height = c.height;
    info.faceCount = 1;
    info.arraySize = 1;
    info.mipCount = 1;
    // Freed for room (plugin/Swapchains) when no frame has shown it for a second; made again when next wanted (each canvas
    // is copied in every frame it's shown). `c` is one of the module's canvases, which live as long as the process.
    auto evict = [&c] {
        swapchains::Destroy(c.swapchain);
        c.swapchain = XR_NULL_HANDLE;
        c.images.clear();
    };
    if (XR_FAILED(swapchains::Create(session, info, c.name, evict, c.swapchain, c.images))) {
        c.swapchainFailed = true;  // plugin/Swapchains logged it
        c.swapchainFailedMs = GetTickCount64();
        return false;
    }
    c.swapchainFailed = false;
    testloop::NameSwapchain(c.swapchain, c.name);  // snapshots: <stamp>-powerwheel.png, and in the eyes' composites
    return true;
}

// Acquire, copy the result in, let the test loop copy it for a snapshot, release.
bool Submit(ID3D11DeviceContext* context, Canvas& c) {
    XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    std::uint32_t index = 0;
    if (XR_FAILED(xrAcquireSwapchainImage(c.swapchain, &acquire, &index))) {
        return false;
    }
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = XR_INFINITE_DURATION;
    bool const ok = XR_SUCCEEDED(xrWaitSwapchainImage(c.swapchain, &wait)) && index < c.images.size();
    if (ok) {
        context->CopyResource(c.images[index], c.result.Get());
        testloop::OnImageWritten(c.swapchain, c.images[index]);
    }
    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xrReleaseSwapchainImage(c.swapchain, &release);
    return ok;
}

XrVector3f Rotate(XrQuaternionf q, XrVector3f v) {
    XrVector3f const u{q.x, q.y, q.z};
    auto cross = [](XrVector3f a, XrVector3f b) { return XrVector3f{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
    XrVector3f const t = cross(u, v);
    XrVector3f const t2{2.0f * t.x, 2.0f * t.y, 2.0f * t.z};
    XrVector3f const c = cross(u, t2);
    return {v.x + q.w * t2.x + c.x, v.y + q.w * t2.y + c.y, v.z + q.w * t2.z + c.z};
}

// A quad at `pose` moved by (right, up) metres in its own plane.
XrCompositionLayerQuad Quad(Frame const& frame, Canvas const& c, XrPosef pose, float right, float up, float widthM) {
    XrVector3f const shift = Rotate(pose.orientation, {right, up, 0.0f});
    pose.position = {pose.position.x + shift.x, pose.position.y + shift.y, pose.position.z + shift.z};
    XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    quad.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;  // premultiplied (ImGui over a clear canvas, glow as light)
    quad.space = frame.appSpace;
    quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    quad.subImage.swapchain = c.swapchain;
    quad.subImage.imageRect = {{0, 0}, {static_cast<std::int32_t>(c.width), static_cast<std::int32_t>(c.height)}};
    quad.pose = pose;
    quad.size = {widthM, widthM * static_cast<float>(c.height) / static_cast<float>(c.width)};
    return quad;
}

// The lock's marker at the locked hostile (or a place power's landing point), as the mod sent it: 0 or 1 quads.
int LockLayer(Frame const& frame, XrCompositionLayerQuad const** out, int capacity, float dt) {
    pw::LockView const lock = pw::LatestLock();
    std::uint64_t const now = GetTickCount64();
    if (lock.casts != gLockCasts) {
        gLockCasts = lock.casts;
        gLockCastMs = now;
    }
    bool const wanted = lock.active != 0 && capacity > 0 && frame.worldFrame && !frame.menuOpen && frame.headValid &&
        frame.session != XR_NULL_HANDLE && frame.context != nullptr && frame.device != nullptr;
    if (!wanted) {
        gLockShown = false;
        return 0;
    }
    if (lock.size != sizeof(pw::LockView)) {
        if (!gLoggedLockSize) {
            gLoggedLockSize = true;
            log::Warn("power wheel: the mod's lock view is {} bytes, the host's {}: no marker; rebuild both", lock.size, sizeof(pw::LockView));
        }
        return 0;
    }
    if (!EnsureGpu(frame.device, frame.context) || !EnsureSwapchain(frame.session, gLock)) {
        return 0;
    }
    // The quad: the brackets' closed box is sizeDeg across as seen from the eyes; the canvas is 1 / kLockBox of that.
    constexpr float kRad = 3.14159265f / 180.0f;
    float const boxDeg = std::clamp(lock.sizeDeg, 1.0f, 30.0f);
    float const canvasDeg = std::min(2.0f * std::atan(std::tan(boxDeg * 0.5f * kRad) / draw::kLockBox) / kRad, 80.0f);
    vr::interact::Quad placed;
    if (!vr::interact::Place(lock.target, frame.head, canvasDeg, 1.0f, placed)) {
        return 0;
    }
    if (gLockStartMs == 0) {
        gLockStartMs = now;
    }
    draw::LockDrawView v;
    v.ready = lock.ready != 0;
    v.onActor = lock.onActor != 0;
    v.hidden = lock.hidden != 0;
    v.lockedFor = lock.lockedFor;
    v.cooldown = lock.cooldown;
    v.sinceCast = gLockCastMs != 0 ? static_cast<float>(now - gLockCastMs) / 1000.0f : -1.0f;
    v.time = static_cast<float>(now - gLockStartMs) / 1000.0f;
    v.icon = Icon(lock.icon);
    Render(frame.context, gLock, dt, [&](ImDrawList* dl) { draw::DrawLock(dl, v); });
    if (!Submit(frame.context, gLock)) {
        return 0;
    }
    gLock.quad = {XR_TYPE_COMPOSITION_LAYER_QUAD};
    gLock.quad.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;  // premultiplied
    gLock.quad.space = frame.appSpace;
    gLock.quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    gLock.quad.subImage.swapchain = gLock.swapchain;
    gLock.quad.subImage.imageRect = {{0, 0}, {static_cast<std::int32_t>(gLock.width), static_cast<std::int32_t>(gLock.height)}};
    gLock.quad.pose = placed.pose;
    gLock.quad.size = {placed.width, placed.height};
    out[0] = &gLock.quad;
    int const kind = lock.onActor == 0 ? 0 : lock.hidden != 0 ? 2 : 1;
    if (!gLockShown || kind != gLockKind) {
        gLockShown = true;
        gLockKind = kind;
        float const dx = lock.target.x - frame.head.x;
        float const dy = lock.target.y - frame.head.y;
        float const dz = lock.target.z - frame.head.z;
        log::Info("power wheel: lock marker {} at ({:.2f}, {:.2f}, {:.2f}) m, {:.1f} m from the eyes, {:.2f} m across ({})",
            kind == 2 ? "on a hostile behind cover" : kind == 1 ? "on a hostile" : "where the power would land", lock.target.x,
            lock.target.y, lock.target.z, std::sqrt(dx * dx + dy * dy + dz * dz), placed.width, lock.ready != 0 ? "ready" : "not ready");
    }
    return 1;
}

// The omni-tool watch's place on the right wrist (OpenXR's grip +X is the user's right for both hands: the back of the right hand
// is +X). Its face looks out of the back of the wrist, turned part way to the eyes so it reads, the forearm its up.
// The owner (2026-12-03): the left wrist's power selector's design language, "tied to the wrist and the wrist locations". The
// left wheel's light leaves from the game's omni-tool display at the back of the left hand (game/PowerWheel measures it about
// (-1.8, 0, 1.6) cm from the left grip in its frame); the watch is its mirror on the right: on Shepard's drawn right wrist when
// the mod sends it (hud_pieces::Pieces::rightArmValid; the first in-game shots had it at the controller, beside the drawn hand),
// kWatchUpArmM from the wrist bone toward the elbow and kWatchOutM out over the back of the wrist (the grip's +X, square to the
// forearm), the forearm its up; else that mirrored offset at the right grip, lifted out of the hand.
constexpr XrVector3f kWatchOffset{0.03f, 0.0f, 0.016f};
constexpr float kWatchTowardEyes = 0.45f;
constexpr float kWatchUpArmM = 0.01f;
constexpr float kWatchOutM = 0.035f;
struct DrawnForearm {
    XrVector3f wrist{};
    XrVector3f elbow{};
};
XrPosef WatchPose(XrPosef const& grip, XrVector3f head, bool headValid, std::optional<DrawnForearm> const& arm) {
    XrPosef pose;
    XrVector3f back = Rotate(grip.orientation, {1.0f, 0.0f, 0.0f});
    XrVector3f along = Rotate(grip.orientation, {0.0f, 1.0f, 0.0f});
    if (arm) {
        XrVector3f a{arm->elbow.x - arm->wrist.x, arm->elbow.y - arm->wrist.y, arm->elbow.z - arm->wrist.z};
        float const length = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
        a = {a.x / length, a.y / length, a.z / length};
        float const d = back.x * a.x + back.y * a.y + back.z * a.z;
        XrVector3f b{back.x - a.x * d, back.y - a.y * d, back.z - a.z * d};
        float const bn = std::sqrt(b.x * b.x + b.y * b.y + b.z * b.z);
        if (bn > 1e-3f) {
            back = {b.x / bn, b.y / bn, b.z / bn};
        }
        along = a;
        pose.position = {arm->wrist.x + a.x * kWatchUpArmM + back.x * kWatchOutM, arm->wrist.y + a.y * kWatchUpArmM + back.y * kWatchOutM,
            arm->wrist.z + a.z * kWatchUpArmM + back.z * kWatchOutM};
    } else {
        XrVector3f const shift = Rotate(grip.orientation, kWatchOffset);
        pose.position = {grip.position.x + shift.x, grip.position.y + shift.y, grip.position.z + shift.z};
    }
    XrVector3f normal = back;
    if (headValid) {
        XrVector3f eye{head.x - pose.position.x, head.y - pose.position.y, head.z - pose.position.z};
        float const length = std::sqrt(eye.x * eye.x + eye.y * eye.y + eye.z * eye.z);
        if (length > 1e-3f) {
            float const k = kWatchTowardEyes / length;
            normal = {back.x * (1.0f - kWatchTowardEyes) + eye.x * k, back.y * (1.0f - kWatchTowardEyes) + eye.y * k,
                back.z * (1.0f - kWatchTowardEyes) + eye.z * k};
        }
    }
    float const n = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
    normal = n > 1e-4f ? XrVector3f{normal.x / n, normal.y / n, normal.z / n} : back;
    pose.orientation = vr::overlay::Facing(normal, along);
    return pose;
}

// The watch's quad (draw::DrawWatch): 0 or 1. It powers up with the wheel and flares at a new pick.
int WatchLayer(Frame const& frame, XrPosef const& pose, vr::squad_power_wheel::View const& view, XrCompositionLayerQuad const** out,
    int capacity) {
    gWatch.name = "squadwatch";
    if (capacity <= 0 || !EnsureSwapchain(frame.session, gWatch)) {
        return 0;
    }
    std::uint64_t const now = GetTickCount64();
    float const dt = gWatchDrawMs == 0 ? 1.0f / 72.0f : static_cast<float>(now - gWatchDrawMs) / 1000.0f;
    gWatchDrawMs = now;
    draw::WatchView watch;
    watch.open = std::clamp(view.openFor / 0.18f, 0.0f, 1.0f);
    watch.time = view.openFor;
    watch.sincePick = view.selected >= 0 ? view.selectedFor : 10.0f;
    watch.chosen = view.selected >= 0;
    Render(frame.context, gWatch, dt, [&](ImDrawList* dl) { draw::DrawWatch(dl, watch); });
    if (!Submit(frame.context, gWatch)) {
        return 0;
    }
    gWatch.quad = Quad(frame, gWatch, pose, 0.0f, 0.0f, draw::kWatchWidthM);
    out[0] = &gWatch.quad;
    if (gWatchLogged != view.serial) {
        gWatchLogged = view.serial;  // each opening's first
        log::Info("squad power wheel: the omni-tool watch drawn on the right wrist at ({:.2f}, {:.2f}, {:.2f}) m, {:.3f} m wide",
            pose.position.x, pose.position.y, pose.position.z, draw::kWatchWidthM);
    }
    return 1;
}

// The squad's power wheel at the right hand (core/vr/SquadPowerWheel's View, HostServices v51; the owner, 2026-12-01): the power
// wheel's look, the first squadmate's powers down the left side and the second's down the right, each side named at its top
// corner, the lit one pulled out; each side's weapons in their own band beyond (2026-12-03); its light from the omni-tool watch
// on the right wrist (WatchLayer, the owner, 2026-12-03: "like the omni tool ... coming from an omni wrist watch"), else the gap
// at the bottom. It shares squad placement's canvas: the two are never up together (game/SquadPowerWheel and game/SquadPlace
// stand down for each other). 0 to 2 quads (the wheel, the watch).
std::uint32_t gSquadPowersLogged = 0;  // the opening whose drawing was logged
bool gSquadPowersSizeLogged = false;
char const* gSquadSource = "";         // where its light came from at the last log of it
int SquadPowersLayer(Frame const& frame, XrCompositionLayerQuad const** out, int capacity) {
    namespace spw = vr::squad_power_wheel;
    spw::View const view = spw::Latest();
    if (capacity <= 0 || view.open == 0) {
        return 0;
    }
    if (view.size != sizeof(spw::View)) {
        if (!gSquadPowersSizeLogged) {
            gSquadPowersSizeLogged = true;
            log::Warn("squad power wheel: the mod's view is {} bytes, the host's {}: not drawn; rebuild both", view.size, sizeof(spw::View));
        }
        return 0;
    }
    if (!frame.worldFrame || frame.menuOpen || frame.session == XR_NULL_HANDLE || frame.context == nullptr || frame.device == nullptr) {
        return 0;
    }
    gSquad.name = "squadwheel";
    if (!EnsureGpu(frame.device, frame.context) || !EnsureSwapchain(frame.session, gSquad)) {
        return 0;
    }
    std::uint64_t const now = GetTickCount64();
    float const dt = gSquadDrawMs == 0 ? 1.0f / 72.0f : static_cast<float>(now - gSquadDrawMs) / 1000.0f;
    gSquadDrawMs = now;
    float const widthM = std::clamp(view.widthM, 0.15f, 1.0f);
    float const pixelsPerM = static_cast<float>(draw::kCanvas) / widthM;
    draw::WheelView wheel;
    int const count = std::clamp<int>(view.count, 0, spw::kMaxEntries);
    for (int i = 0; i < count; ++i) {
        spw::ViewEntry const& e = view.entries[i];
        draw::Entry entry;
        entry.label.assign(e.label, strnlen(e.label, sizeof(e.label)));
        entry.icon = Icon(e.icon);
        entry.discipline = e.discipline == 1 ? draw::Discipline::Tech : e.discipline == 2 ? draw::Discipline::Combat : draw::Discipline::Biotic;
        entry.cooldown = std::clamp(e.cooldown, 0.0f, 1.0f);
        entry.enabled = e.enabled != 0;
        entry.weapon = e.kind == 1;
        entry.inHand = e.inHand != 0;
        wheel.entries.push_back(std::move(entry));
        wheel.angles.push_back(e.angleDeg);
        wheel.halfWidths.push_back(e.halfWidthDeg);
        wheel.innerRadii.push_back(e.innerRadius);
        wheel.outerRadii.push_back(e.outerRadius);
    }
    static_assert(spw::kCanvasPx == static_cast<float>(draw::kCanvas), "the squad wheel's pick measures the host's canvas");
    for (int s = 0; s < spw::kSides; ++s) {
        wheel.sideNames[static_cast<std::size_t>(s)].assign(view.names[s], strnlen(view.names[s], sizeof(view.names[s])));
    }
    wheel.halfWidthDeg = view.halfWidthDeg;
    wheel.scale = std::clamp(view.scale, 0.3f, 1.0f);
    wheel.layout.gapCentreDeg = -90.0f;  // without a tracked right hand, the light from the bottom, where the forearm comes in
    wheel.selected = view.selected;
    wheel.selectedFor = view.selectedFor;
    wheel.refusedFor = view.refusedFor;
    wheel.open = std::clamp(view.openFor / 0.18f, 0.0f, 1.0f);
    wheel.time = view.openFor;
    wheel.emblem = draw::Emblem::N7;
    wheel.hand = {};
    // The light's source: the omni-tool watch on the right wrist, as it is this frame, where the eyes see it on the wheel (the left
    // wheel's way with the omni-tool's display); the console's hand without controllers; else the gap.
    char const* sourceFrom = "the gap";
    std::optional<XrPosef> watchPose;
    mevr::vr::controllers::State const controllers = mevr::vr::controllers::Latest();
    if (controllers.active && controllers.right.gripValid) {
        std::optional<DrawnForearm> arm;
        if (vr::hud_pieces::Pieces const pieces = vr::hud_pieces::Latest();
            pieces.size == sizeof(vr::hud_pieces::Pieces) && pieces.rightArmValid) {
            float const dx = pieces.rightElbow.x - pieces.rightWrist.x;
            float const dy = pieces.rightElbow.y - pieces.rightWrist.y;
            float const dz = pieces.rightElbow.z - pieces.rightWrist.z;
            float const length = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (std::isfinite(length) && length > 0.12f && length < 0.50f) {  // a forearm, not a stale or broken pose
                arm = DrawnForearm{pieces.rightWrist, pieces.rightElbow};
            }
        }
        watchPose = WatchPose(controllers.right.grip, frame.head, frame.headValid, arm);
        pw::Vec2 const seen =
            frame.headValid ? pw::SeenInPlane(view.pose, frame.head, watchPose->position) : pw::InPlane(view.pose, watchPose->position);
        wheel.source = pw::Vec2{seen.x * pixelsPerM, seen.y * pixelsPerM};
        sourceFrom = arm ? "the omni-tool watch on Shepard's drawn right forearm" : "the omni-tool watch at the right controller";
    } else if (view.hand.x != 0.0f || view.hand.y != 0.0f) {
        wheel.source = pw::Vec2{view.hand.x * pixelsPerM, view.hand.y * pixelsPerM};
        sourceFrom = "the console's hand";
    }
    if (std::string_view(sourceFrom) != gSquadSource) {
        gSquadSource = sourceFrom;
        log::Info("squad power wheel: its light comes from {}{}", sourceFrom,
            wheel.source ? std::format(" ({:.0f}, {:.0f}) px from the centre", wheel.source->x, wheel.source->y) : std::string());
    }
    Render(frame.context, gSquad, dt, [&](ImDrawList* dl) { draw::DrawWheel(dl, gGpu.fonts, wheel); });
    if (!Submit(frame.context, gSquad)) {
        return 0;
    }
    float const up = (draw::kCentreY - static_cast<float>(draw::kCanvas) * 0.5f) / pixelsPerM;
    gSquad.quad = Quad(frame, gSquad, view.pose, 0.0f, up, widthM);
    out[0] = &gSquad.quad;
    int n = 1;
    if (watchPose) {
        n += WatchLayer(frame, *watchPose, view, out + n, capacity - n);
    }
    if (gSquadPowersLogged != view.serial) {
        gSquadPowersLogged = view.serial;
        log::Info("squad power wheel: #{} drawn, {} tiles ({} | {}), {:.2f} m wide at ({:.2f}, {:.2f}, {:.2f}) m", view.serial, count,
            wheel.sideNames[0], wheel.sideNames[1], widthM, view.pose.position.x, view.pose.position.y, view.pose.position.z);
    }
    return n;
}

// Squad placement's wheel (core/vr/SquadPlace's View while picking, HostServices v32): the power wheel's look at the right hand,
// [first squadmate] left, [Squad] up, [second] right, the lit one pulled out; 0 or 1 quads.
int SquadLayer(Frame const& frame, XrCompositionLayerQuad const** out, int capacity) {
    if (int const n = SquadPowersLayer(frame, out, capacity); n > 0) {
        return n;  // the squad's power wheel has the canvas
    }
    vr::squad_place::View const view = vr::squad_place::Latest();
    if (capacity <= 0 || view.active == 0 || view.wheel == 0 || view.size != sizeof(vr::squad_place::View) || view.tiles == 0) {
        gSquadLogged = view.active != 0 && view.wheel != 0 && gSquadLogged;
        return 0;
    }
    if (!frame.worldFrame || frame.menuOpen || frame.session == XR_NULL_HANDLE || frame.context == nullptr || frame.device == nullptr) {
        return 0;
    }
    gSquad.name = "squadwheel";
    if (!EnsureGpu(frame.device, frame.context) || !EnsureSwapchain(frame.session, gSquad)) {
        return 0;
    }
    std::uint64_t const now = GetTickCount64();
    float const dt = gSquadDrawMs == 0 ? 1.0f / 72.0f : static_cast<float>(now - gSquadDrawMs) / 1000.0f;
    gSquadDrawMs = now;
    float const widthM = std::clamp(view.wheelWidthM, 0.15f, 1.0f);
    float const pixelsPerM = static_cast<float>(draw::kCanvas) / widthM;
    draw::WheelView wheel;
    int const count = std::min<int>(view.tiles, 3);
    for (int i = 0; i < count; ++i) {
        draw::Entry entry;
        entry.label.assign(view.names[i], strnlen(view.names[i], sizeof(view.names[i])));
        entry.discipline = draw::Discipline::Combat;
        wheel.entries.push_back(std::move(entry));
    }
    // Left, up, right: the arc opposite a gap straight down, 90 degrees apart (vr::squad_place::WheelAngles).
    wheel.layout.gapCentreDeg = -90.0f;
    wheel.layout.gapDeg = 180.0f;
    wheel.layout.maxStepDeg = 90.0f;
    wheel.selected = view.tile;
    wheel.selectedFor = view.litFor;
    wheel.open = std::clamp(view.openFor / 0.18f, 0.0f, 1.0f);
    wheel.time = view.openFor;
    wheel.emblem = draw::Emblem::N7;
    wheel.hand = {};
    Render(frame.context, gSquad, dt, [&](ImDrawList* dl) { draw::DrawWheel(dl, gGpu.fonts, wheel); });
    if (!Submit(frame.context, gSquad)) {
        return 0;
    }
    float const up = (draw::kCentreY - static_cast<float>(draw::kCanvas) * 0.5f) / pixelsPerM;
    gSquad.quad = Quad(frame, gSquad, view.wheelPose, 0.0f, up, widthM);
    out[0] = &gSquad.quad;
    if (!gSquadLogged) {
        gSquadLogged = true;
        log::Info("squad place: the squad wheel drawn, {} tiles, {:.2f} m wide at ({:.2f}, {:.2f}, {:.2f}) m", count, widthM,
            view.wheelPose.position.x, view.wheelPose.position.y, view.wheelPose.position.z);
    }
    return 1;
}

// The how-to-cast card after an equip (research/55 "How to cast it, on a card"), where the wheel was, a little above its centre:
// 0 or 1 quads. It's drawn on the hint card's canvas (the hint shows only while the wheel is open).
int CoachLayer(Frame const& frame, pw::View const& view, XrCompositionLayerQuad const** out, int capacity, float dt) {
    if (view.coach == 0 || view.size != sizeof(pw::View) || capacity <= 0 || !frame.worldFrame || frame.menuOpen ||
        frame.session == XR_NULL_HANDLE || frame.context == nullptr || frame.device == nullptr) {
        return 0;
    }
    if (!EnsureGpu(frame.device, frame.context) || !EnsureSwapchain(frame.session, gHint)) {
        return 0;
    }
    draw::CoachView coach;
    coach.coach = static_cast<pw::Coach>(std::min<std::uint8_t>(view.coach, static_cast<std::uint8_t>(pw::Coach::ChestPress)));
    coach.name.assign(view.coachName, strnlen(view.coachName, sizeof(view.coachName)));
    coach.time = view.coachFor;
    coach.open = std::clamp(view.coachFor / 0.2f, 0.0f, 1.0f) *
                 std::clamp((pw::CoachSeconds(coach.coach) - view.coachFor) / 0.5f, 0.0f, 1.0f);
    for (int g = 0; g < pw::kCoachGestures; ++g) {
        coach.biotics[static_cast<std::size_t>(g)].assign(view.coachBiotics[g], strnlen(view.coachBiotics[g], sizeof(view.coachBiotics[g])));
    }
    coach.trigger = view.coachTrigger != 0;
    coach.tech = view.coachTech != 0;
    Render(frame.context, gHint, dt, [&](ImDrawList* dl) { draw::DrawCoach(dl, gGpu.fonts, coach); });
    if (!Submit(frame.context, gHint)) {
        return 0;
    }
    gHint.quad = Quad(frame, gHint, view.pose, 0.0f, 0.08f, kHintWidthM);
    out[0] = &gHint.quad;
    if (gLoggedCoach != view.serial || gLoggedCoachKind != view.coach) {
        gLoggedCoach = view.serial;
        gLoggedCoachKind = view.coach;
        log::Info("power wheel: how to cast {} drawn ({}) where the wheel was", coach.name, pw::Name(coach.coach));
    }
    return 1;
}

// The arm's cooldown overlay (core/vr/ArmOverlay; the owner's concept, 2026-12-01; research/88 section 16): one canvas facing the
// eyes through the arm's middle, each badge drawn where the eye sees its place on the arm (the open hand's powers along the
// forearm, the fist's on the hand, alternate sides), so they ride on the arm however it is turned. 0 or 1 quads.
int ArmLayer(Frame const& frame, vr::arm_overlay::View const& arm, XrCompositionLayerQuad const** out, int capacity, float dt) {
    namespace ao = vr::arm_overlay;
    if (arm.alpha <= 0.01f || arm.count == 0 || capacity <= 0 || !frame.worldFrame || frame.menuOpen || !frame.headValid ||
        frame.session == XR_NULL_HANDLE || frame.context == nullptr || frame.device == nullptr) {
        return 0;
    }
    if (!EnsureGpu(frame.device, frame.context) || !EnsureSwapchain(frame.session, gArmCanvas)) {
        return 0;
    }
    int const count = std::min<int>(arm.count, ao::kBadges);
    std::array<bool, ao::kBadges> present{};
    for (int i = 0; i < count; ++i) {
        present[std::min<std::size_t>(arm.badges[i].gesture, ao::kBadges - 1)] = true;
    }
    std::array<ao::Slot, ao::kBadges> const slots = ao::Slots(present);
    XrVector3f const eye = frame.head;
    std::array<XrVector3f, ao::kBadges> anchors{};
    XrVector3f centre{};
    for (int i = 0; i < count; ++i) {
        anchors[static_cast<std::size_t>(i)] = ao::Anchor(arm, slots[std::min<std::size_t>(arm.badges[i].gesture, ao::kBadges - 1)], eye);
        centre = {centre.x + anchors[static_cast<std::size_t>(i)].x / count, centre.y + anchors[static_cast<std::size_t>(i)].y / count,
            centre.z + anchors[static_cast<std::size_t>(i)].z / count};
    }
    XrPosef const pose = pw::Place(centre, eye, 0.0f);
    float const heightM = draw::kArmWidthM * static_cast<float>(draw::kArmHeight) / static_cast<float>(draw::kArmWidth);
    draw::ArmView view;
    view.tech = arm.tech != 0;
    view.alpha = std::clamp(arm.alpha, 0.0f, 1.0f);
    view.time = static_cast<float>(static_cast<double>(GetTickCount64() % 100000) / 1000.0);
    for (int i = 0; i < count; ++i) {
        ao::Badge const& b = arm.badges[i];
        std::optional<ao::Point2> const at = ao::Project(anchors[static_cast<std::size_t>(i)], eye, pose);
        if (!at) continue;
        draw::ArmBadge badge;
        badge.at = {(at->x / draw::kArmWidthM + 0.5f) * static_cast<float>(draw::kArmWidth),
            (0.5f - at->y / heightM) * static_cast<float>(draw::kArmHeight)};
        badge.icon = Icon(b.icon);  // 0: the generic one (a power the tables don't name: ME2's Singularity)
        badge.timer = ao::SecondsText(b.seconds, b.cooldown);
        badge.cooldown = b.cooldown;
        badge.enabled = b.enabled != 0;
        view.badges.push_back(std::move(badge));
    }
    // Badges the arm's turn brought together are pushed apart up and down (never across: they stay over their place).
    {
        std::vector<ao::Point2> centres;
        for (draw::ArmBadge const& b : view.badges) centres.push_back({b.at.x, b.at.y});
        ao::Separate(centres, draw::kArmBadgeWM * view.pxPerM * 1.04f, draw::kArmBadgeHM * view.pxPerM * 1.12f);
        for (std::size_t i = 0; i < centres.size(); ++i) view.badges[i].at = {centres[i].x, centres[i].y};
    }
    Render(frame.context, gArmCanvas, dt, [&](ImDrawList* dl) { draw::DrawArm(dl, gGpu.fonts, view); });
    if (!Submit(frame.context, gArmCanvas)) {
        return 0;
    }
    gArmCanvas.quad = Quad(frame, gArmCanvas, pose, 0.0f, 0.0f, draw::kArmWidthM);
    out[0] = &gArmCanvas.quad;
    if (!gArmLogged) {
        gArmLogged = true;
        log::Info("power wheel: the arm's overlay drawn: {} badge(s) {:.2f} m from the eyes ({})", view.badges.size(),
            std::sqrt((centre.x - eye.x) * (centre.x - eye.x) + (centre.y - eye.y) * (centre.y - eye.y) + (centre.z - eye.z) * (centre.z - eye.z)),
            view.tech ? "tech" : "biotics");
    }
    return 1;
}

int PowerLayers(Frame const& frame, XrCompositionLayerQuad const** out, int capacity);

int SelfLayers(Frame const& frame, pw::SelfView const& self, XrCompositionLayerQuad const** out, int capacity, float dt) {
    if (capacity <= 0 || !frame.worldFrame || frame.menuOpen || !frame.headValid || frame.session == XR_NULL_HANDLE ||
        frame.context == nullptr || frame.device == nullptr) {
        return 0;
    }
    bool const flash = self.confirmation != pw::Confirmation::None && self.confirmationFor < pw::kConfirmationFlashS;
    bool const target = self.look != pw::SelfLook::Hidden || flash;
    bool const message = self.confirmation != pw::Confirmation::None;
    if ((!target && !message) || !EnsureGpu(frame.device, frame.context)) {
        return 0;
    }
    int n = 0;
    if (target && EnsureSwapchain(frame.session, gLock)) {
        Render(frame.context, gLock, dt, [&](ImDrawList* dl) { draw::DrawSelfTarget(dl, self); });
        if (Submit(frame.context, gLock)) {
            gLock.quad = Quad(frame, gLock, pw::Place(self.target, frame.head, 0.0f), 0.0f, 0.0f, 0.18f);
            out[n++] = &gLock.quad;
        }
    }
    if (message && n < capacity && EnsureSwapchain(frame.session, gHint)) {
        Render(frame.context, gHint, dt, [&](ImDrawList* dl) { draw::DrawConfirmation(dl, gGpu.fonts, self); });
        if (Submit(frame.context, gHint)) {
            XrVector3f const at{self.hand.x, self.hand.y + 0.10f, self.hand.z};
            gHint.quad = Quad(frame, gHint, pw::Place(at, frame.head, 0.05f), 0.0f, 0.0f, 0.36f);
            out[n++] = &gHint.quad;
        }
    }
    return n;
}

}  // namespace

int Layers(Frame const& frame, XrCompositionLayerQuad const** out, int capacity) {
    int const n = PowerLayers(frame, out, capacity);
    return n + SquadLayer(frame, out + n, capacity - n);
}

namespace {

int PowerLayers(Frame const& frame, XrCompositionLayerQuad const** out, int capacity) {
    if (frame.session != gSession) {
        for (Canvas* c : {&gWheel, &gHint, &gLock, &gSquad, &gArmCanvas, &gWatch}) {
            swapchains::Forget(c->swapchain);
            c->swapchain = XR_NULL_HANDLE;  // the old session's swapchains died with it
            c->images.clear();
        }
        gSession = frame.session;
    }
    gWheel.name = "powerwheel";
    gHint.name = "powerhint";
    gLock.name = "powerlock";
    gArmCanvas.name = "powerarm";
    pw::View const view = pw::Latest();
    if (view.size != sizeof(pw::View)) {
        if (!gLoggedSize) {
            gLoggedSize = true;
            log::Warn("power wheel: view size mismatch (mod {}, host {}); rebuild both", view.size, sizeof(pw::View));
        }
        return 0;
    }
    if (view.open == 0 || capacity <= 0) {
        // The wheel closed: the lock's marker, if the mod has one up.
        std::uint64_t const now = GetTickCount64();
        float const dt = gLastDrawMs == 0 ? 1.0f / 72.0f : static_cast<float>(now - gLastDrawMs) / 1000.0f;
        gLastDrawMs = now;
        // The arm's cooldown overlay on its own canvas, alongside whatever else is up.
        int const armN = ArmLayer(frame, view.arm, out, capacity, dt);
        out += armN;
        capacity -= armN;
        if (view.self.look != pw::SelfLook::Hidden || view.self.confirmation != pw::Confirmation::None) {
            // Mutually exclusive with the actor lock; the coach yields its canvas to confirmation text.
            int const n = SelfLayers(frame, view.self, out, capacity, dt);
            return armN + (view.self.confirmation != pw::Confirmation::None ? n : n + CoachLayer(frame, view, out + n, capacity - n, dt));
        }
        int const n = LockLayer(frame, out, capacity, dt);
        return armN + n + CoachLayer(frame, view, out + n, capacity - n, dt);
    }
    if (!frame.worldFrame || frame.menuOpen || frame.session == XR_NULL_HANDLE || frame.context == nullptr || frame.device == nullptr) {
        return 0;
    }
    if (!EnsureGpu(frame.device, frame.context) || !EnsureSwapchain(frame.session, gWheel)) {
        return 0;
    }
    std::uint64_t const now = GetTickCount64();
    float const dt = gLastDrawMs == 0 ? 1.0f / 72.0f : static_cast<float>(now - gLastDrawMs) / 1000.0f;
    gLastDrawMs = now;

    // The wheel, as the mod sent it.
    float const widthM = std::clamp(view.widthM, 0.15f, 1.0f);
    float const pixelsPerM = static_cast<float>(draw::kCanvas) / widthM;
    draw::WheelView wheel;
    int const count = std::clamp(view.count, 0, pw::kMaxEntries);
    for (int i = 0; i < count; ++i) {
        pw::ViewEntry const& e = view.entries[i];
        draw::Entry entry;
        entry.label.assign(e.label, strnlen(e.label, sizeof(e.label)));
        entry.icon = Icon(e.icon);
        entry.discipline = e.discipline == 1 ? draw::Discipline::Tech : e.discipline == 2 ? draw::Discipline::Combat : draw::Discipline::Biotic;
        entry.cooldown = std::clamp(e.cooldown, 0.0f, 1.0f);
        entry.enabled = e.enabled != 0;
        wheel.entries.push_back(std::move(entry));
    }
    wheel.selected = view.selected;
    wheel.selectedFor = view.selectedFor;
    wheel.open = std::clamp(view.openFor / 0.18f, 0.0f, 1.0f);
    wheel.time = view.openFor;
    wheel.emblem = view.emblem != 0 ? draw::Emblem::N7 : draw::Emblem::None;
    wheel.upperCase = view.upperCase != 0;
    // The emblem stays at the wheel's centre (the user, 2026-11-04): the rendered hand is what moves toward a tile.
    wheel.hand = {};
    // The light's source (the user, 2026-11-06: "actually connect to the omni-tool"): the omni-tool's display on Shepard's hand,
    // which the mod measures in the left grip's frame, put on the grip as it is this frame and taken where the eyes see it on
    // the wheel; the grip itself while no display is on the arm; the console's hand without controllers; else the gap.
    char const* sourceFrom = "the gap";
    mevr::vr::controllers::State const controllers = mevr::vr::controllers::Latest();
    if (controllers.active && controllers.left.gripValid) {
        XrVector3f const at = view.sourceValid != 0 ? pw::FromFrame(controllers.left.grip, view.source) : controllers.left.grip.position;
        pw::Vec2 const seen = frame.headValid ? pw::SeenInPlane(view.pose, frame.head, at) : pw::InPlane(view.pose, at);
        wheel.source = pw::Vec2{seen.x * pixelsPerM, seen.y * pixelsPerM};
        sourceFrom = view.sourceValid != 0 ? "the omni-tool's display" : "the left grip";
    } else if (view.hand.x != 0.0f || view.hand.y != 0.0f) {
        wheel.source = pw::Vec2{view.hand.x * pixelsPerM, view.hand.y * pixelsPerM};
        sourceFrom = "the console's hand";
    }
    if (std::string_view(sourceFrom) != gLoggedSource) {
        gLoggedSource = sourceFrom;
        log::Info("power wheel: its light comes from {}{}", sourceFrom,
            wheel.source ? std::format(" ({:.0f}, {:.0f}) px from the centre", wheel.source->x, wheel.source->y) : std::string());
    }
    Render(frame.context, gWheel, dt, [&](ImDrawList* dl) { draw::DrawWheel(dl, gGpu.fonts, wheel); });
    if (!Submit(frame.context, gWheel)) {
        return 0;
    }
    // The canvas's centre sits above the wheel's (kCentreY is below the middle): the quad moves up by that much.
    float const up = (draw::kCentreY - static_cast<float>(draw::kCanvas) * 0.5f) / pixelsPerM;
    gWheel.quad = Quad(frame, gWheel, view.pose, 0.0f, up, widthM);
    int n = 0;
    out[n++] = &gWheel.quad;
    if (view.serial != gLoggedSerial || !gLoggedFirst) {
        gLoggedSerial = view.serial;
        gLoggedFirst = true;
        log::Info("power wheel: #{} drawn, {} tiles, {:.2f} m wide at ({:.2f}, {:.2f}, {:.2f}) m{}", view.serial, count, widthM,
            view.pose.position.x, view.pose.position.y, view.pose.position.z, view.hint != 0 ? ", with the hint card" : "");
    }

    // The hint card beside it, to the right as seen, a little high.
    if (view.hint != 0 && n < capacity && EnsureSwapchain(frame.session, gHint)) {
        draw::HintView hint;
        hint.open = std::clamp((view.openFor - 0.15f) / 0.25f, 0.0f, 1.0f);
        Render(frame.context, gHint, dt, [&](ImDrawList* dl) { draw::DrawHint(dl, gGpu.fonts, hint); });
        if (Submit(frame.context, gHint)) {
            gHint.quad = Quad(frame, gHint, view.pose, widthM * 0.5f + kHintWidthM * 0.5f + 0.02f, widthM * 0.30f, kHintWidthM);
            out[n++] = &gHint.quad;
        }
    }
    return n;
}

}  // namespace

}  // namespace mevr::host::power_wheel
