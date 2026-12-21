// SPDX-License-Identifier: MIT
// The power VFX in the game (plugin/Vfx.hpp).
#include "plugin/Vfx.hpp"

#include "core/Log.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "core/vr/DepthLayer.hpp"
#include "core/vr/SettingsFile.hpp"
#include "core/vr/VfxBolt.hpp"
#include "core/vr/SquadPowerWheel.hpp"
#include "core/vr/VfxDash.hpp"
#include "plugin/DepthCapture.hpp"
#include "plugin/MetricStereo.hpp"
#include "plugin/Renderer.hpp"
#include "plugin/VfxDraw.hpp"

#include <Windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <thread>
#include <cmath>
#include <format>
#include <mutex>
#include <string>

namespace mevr::host::vfx {
namespace {

using Microsoft::WRL::ComPtr;
namespace kit = vr::vfx;

constexpr std::uint64_t kFreshMs = 250;   // the mod's event is drawn while younger than this
constexpr std::uint64_t kSameFrameMs = 20;  // the second eye of a frame reuses the first eye's evaluation

std::uint64_t NowMs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

std::mutex gMutex;
kit::DashEvent gEvent{};
std::uint64_t gEventMs = 0;
bool gHaveEvent = false;
// The hands (v46 setVfxHand), under gMutex: one event per side (HandEvent::side), the left's biotics, the right's melee look.
kit::HandEvent gHand[kit::kHandSides]{};
std::uint64_t gHandMs[kit::kHandSides]{};
bool gHaveHand[kit::kHandSides]{};
bool gToldHand[kit::kHandSides]{};
// The bolts (v48 setVfxBolt), under gMutex: two slots, each the latest event of one serial.
constexpr int kBoltSlots = 2;
struct BoltSlot {
    kit::bolt::Event event{};
    std::uint64_t ms = 0;
    bool have = false;
};
BoltSlot gBolts[kBoltSlots];
std::uint32_t gLoggedBolt[kBoltSlots] = {};
// The arm's shell (v52 setArmShell), under gMutex.
std::vector<kit::ShellPoint> gShell;
kit::ArmShellHeader gShellHeader{};
std::uint64_t gShellMs = 0;
bool gToldShell = false;
// The right arm's shell (kShellRight: the squad's power wheel's omni-tool watch, 2026-12-03), under gMutex; where its emitter was
// last drawn (the wheel's light leaves from it: plugin/PowerWheel asks WatchEmitter).
std::vector<kit::ShellPoint> gRightShell;
kit::ArmShellHeader gRightShellHeader{};
std::uint64_t gRightShellMs = 0;
XrVector3f gWatchEmitter{};
std::uint64_t gWatchEmitterMs = 0;
bool gToldWatch = false;
std::atomic<std::uint64_t> gBoltsSeen{0};
std::atomic<std::uint64_t> gWantDepthUntilMs{0};   // the depth capture runs until then (a fresh, active dash)

struct Settings {
    bool on = true;
    vfx_draw::Look look;
};
Settings gSettings;
std::atomic<bool> gSettingsOn{true};
std::atomic<bool> gSettingsLoaded{false};
std::mutex gSettingsInitMutex;

void LoadSettings() {
    if (gSettingsLoaded.load(std::memory_order_acquire)) {
        return;
    }
    std::lock_guard<std::mutex> lock(gSettingsInitMutex);
    if (gSettingsLoaded.load(std::memory_order_relaxed)) {
        return;
    }
    std::wstring const& path = SettingsPath();
    if (path.empty()) {
        return;
    }
    gSettings.on = vr::settings_file::Int(L"Vfx", L"on", 1, path.c_str()) != 0;
    gSettingsOn.store(gSettings.on, std::memory_order_relaxed);
    auto number = [&](wchar_t const* key, float fallback) {
        wchar_t text[32] = {};
        vr::settings_file::String(L"Vfx", key, L"", text, 32, path.c_str());
        if (text[0] == 0) {
            return fallback;
        }
        std::string narrow;
        for (wchar_t const* p = text; *p != 0; ++p) {
            if (*p < 128) narrow.push_back(static_cast<char>(*p));
        }
        std::string_view sv = narrow;
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
        if (!sv.empty() && sv.front() == '+') sv.remove_prefix(1);
        double v = 0.0;
        auto const [end, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), v);
        return ec == std::errc() && end != sv.data() && std::isfinite(v) ? static_cast<float>(v) : fallback;
    };
    gSettings.look.bloom = number(L"bloom", gSettings.look.bloom);
    gSettings.look.distortUv = number(L"distortUv", gSettings.look.distortUv);
    gSettings.look.roomLight = number(L"roomLight", gSettings.look.roomLight);
    gSettingsLoaded.store(true, std::memory_order_release);
    log::Info("vfx: [Vfx] on = {}, bloom {:.2f}, distortUv {:.3f}, roomLight {:.2f} (research/86 section 9.7)", gSettings.on ? 1 : 0,
        gSettings.look.bloom, gSettings.look.distortUv, gSettings.look.roomLight);
}

// The shaders, compiled on a worker thread at the first stereo frame (DrawEye's first call): 0 not started, 1 compiling, 2 ready,
// 3 failed. The host is never unloaded while the game runs, so the worker's globals outlive it.
std::atomic<int> gCompile{0};
vfx_draw::Shaders& gShaders = *new vfx_draw::Shaders();
std::string gCompileError;
double gCompileMs = 0.0;

void StartCompile() {
    int expected = 0;
    if (!gCompile.compare_exchange_strong(expected, 1)) {
        return;
    }
    std::thread([] {
        auto const started = std::chrono::steady_clock::now();
        std::string error;
        bool const ok = vfx_draw::CompileShaders(gShaders, &error);
        gCompileMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        gCompileError = error;
        gCompile.store(ok ? 2 : 3);
    }).detach();
}

// The render thread's state.
struct EyeRtvEntry {
    ID3D11Texture2D* texture = nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    ComPtr<ID3D11RenderTargetView> rtv;
};

struct Gpu {
    ID3D11Device* device = nullptr;  // the device the resources below belong to
    vfx_draw::Renderer renderer;
    ComPtr<ID3DDeviceContextState> state;
    bool failed = false;
    std::uint64_t failedMs = 0;
    ComPtr<ID3D11Texture2D> scene;
    ComPtr<ID3D11ShaderResourceView> sceneView;
    D3D11_TEXTURE2D_DESC sceneDesc{};
    DXGI_FORMAT sceneViewFormat = DXGI_FORMAT_UNKNOWN;
    std::vector<EyeRtvEntry> eyeRtvs;
};
Gpu& gGpu = *new Gpu();

ID3D11RenderTargetView* CachedEyeRtv(ID3D11Device* device, ID3D11Texture2D* image, DXGI_FORMAT view) {
    for (EyeRtvEntry const& e : gGpu.eyeRtvs) {
        if (e.texture == image && e.format == view) {
            return e.rtv.Get();
        }
    }
    if (gGpu.eyeRtvs.size() >= 16) {
        gGpu.eyeRtvs.clear();
    }
    D3D11_RENDER_TARGET_VIEW_DESC rv{};
    rv.Format = view;
    rv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    ComPtr<ID3D11RenderTargetView> target;
    if (FAILED(device->CreateRenderTargetView(image, &rv, &target))) {
        return nullptr;
    }
    ID3D11RenderTargetView* raw = target.Get();
    gGpu.eyeRtvs.push_back(EyeRtvEntry{image, view, std::move(target)});
    return raw;
}

kit::Settings const gKit;
kit::Frame gFrame;
std::uint64_t gFrameMs = 0;
std::uint32_t gFrameSerial = 0;
bool gFrameValid = false;
bool gFrameDash = false;   // the frame holds the dash's kit
bool gFrameHand = false;   // ... and the biotic hand's
bool gFrameBolts = false;  // ... and a bolt's
bool gFrameShell = false;  // ... and the arm's shell's dots or skin
std::vector<kit::ShellPoint> gShellCopy;  // the render thread's copy of gShell ...
kit::ArmShellHeader gShellHeaderCopy{};   // ... and of its header
bool gFrameWatch = false;  // ... and the right wrist's omni-tool watch
std::vector<kit::ShellPoint> gRightShellCopy;  // the render thread's copy of gRightShell

// What it did, for the log and the snapshot.
std::atomic<std::uint64_t> gDraws{0};
std::uint64_t gWindowDraws = 0, gWindowWithDepth = 0;
double gWindowCpuMs = 0.0;
std::uint64_t gWindowStartMs = 0;
std::uint32_t gLoggedSerial = 0;
bool gToldFormat = false, gToldNoDepth = false, gToldDepth = false;
// The first draw of a session made the renderer's resources and paid the driver's first use of each shader: 18-19 ms of the
// render thread at a player's first cast (research/86 section 10.7). So the renderer draws once as soon as its shaders are
// compiled, on a frame with nothing to show, an invisible frame (one sprite and one ribbon behind the eye, nothing lit: the
// composite gives the eye its own picture back), and logs what it cost.
bool gWarmed = false;

void WarmFrame(XrPosef const& pose, kit::Frame& frame) {
    frame.Reset();
    XrQuaternionf const q = pose.orientation;
    // The view's +Z (behind the eye), turned into the world: 2 m back, so nothing reaches the eye's picture.
    XrVector3f const back{2.0f * (2.0f * (q.x * q.z + q.w * q.y)), 2.0f * (2.0f * (q.y * q.z - q.w * q.x)),
                          2.0f * (1.0f - 2.0f * (q.x * q.x + q.y * q.y))};
    XrVector3f const at{pose.position.x + back.x, pose.position.y + back.y, pose.position.z + back.z};
    kit::Sprite sprite;
    sprite.pos = at;
    sprite.size = 0.001f;
    sprite.colour = {0.0f, 0.0f, 0.0f, 0.0f};
    frame.sprites.push_back(sprite);
    kit::Trail trail;
    trail.points.fill(at);
    trail.width = 0.001f;
    trail.opacity = 0.0f;
    frame.trails.push_back(trail);
    // And one badge (the biotic arm's emblem pass, its atlas and the generic icon's painting), unseen: the arm's first frame on ME3
    // paid 118 ms without it (2026-12-03), most of it the icons painted on this thread (now power_icons::Ready's worker).
    kit::Emblem& badge = frame.emblems[0];
    badge.pos = at;
    badge.normal = {back.x * 0.5f, back.y * 0.5f, back.z * 0.5f};
    badge.right = {1.0f, 0.0f, 0.0f};
    badge.size = 0.001f;
    badge.alpha = 0.0f;
    frame.emblemCount = 1;
}
std::string gLastWhy;

// The colour view a shader reads and writes this image through: 8-bit images through their sRGB view (linear light in the
// shader, as the runtime shows them), float and 10-bit ones as they are.
DXGI_FORMAT ColourView(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
        return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
        return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        return DXGI_FORMAT_R10G10B10A2_UNORM;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

bool EnsureGpu(ID3D11Device* device) {
    if (gGpu.device == device && !gGpu.failed && gGpu.renderer.Ready()) {
        return true;
    }
    if (gGpu.device == device && gGpu.failed) {
        std::uint64_t const now = NowMs();
        if (gCompile.load() == 3 || now < gGpu.failedMs || now - gGpu.failedMs < 3000) {
            return false;
        }
        gGpu.failed = false;
    }
    int const compiled = gCompile.load();
    if (compiled == 3) {
        gGpu.device = device;
        gGpu.failed = true;
        gGpu.failedMs = NowMs();
        log::Warn("vfx: the shaders didn't compile ({}): the power VFX stay off this session", gCompileError);
        return false;
    }
    if (compiled != 2) {
        return false;  // still compiling: this frame draws nothing
    }
    gGpu = {};
    gGpu.device = device;
    std::string error;
    ComPtr<ID3D11Device1> device1;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&device1)))) {
        error = "no ID3D11Device1";
    } else {
        D3D_FEATURE_LEVEL const level = device->GetFeatureLevel();
        UINT const flags = (device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0 ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0;
        if (FAILED(device1->CreateDeviceContextState(flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device), nullptr, &gGpu.state))) {
            error = "CreateDeviceContextState failed";
        } else if (!gGpu.renderer.Init(device, gShaders, &error)) {
            // error says which shader or state
        }
    }
    if (!error.empty()) {
        gGpu.failed = true;
        gGpu.failedMs = NowMs();
        log::Warn("vfx: the renderer could not start ({}): will retry in 3 s", error);
        return false;
    }
    log::Info("vfx: the renderer is ready (its own device context state; the shaders compiled in {:.0f} ms on a worker thread)", gCompileMs);
    return true;
}

bool EnsureScene(ID3D11Device* device, D3D11_TEXTURE2D_DESC const& image, DXGI_FORMAT view) {
    if (gGpu.scene && gGpu.sceneDesc.Width == image.Width && gGpu.sceneDesc.Height == image.Height && gGpu.sceneDesc.Format == image.Format &&
        gGpu.sceneViewFormat == view) {
        return true;
    }
    gGpu.scene.Reset();
    gGpu.sceneView.Reset();
    D3D11_TEXTURE2D_DESC d{};
    d.Width = image.Width;
    d.Height = image.Height;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = image.Format;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = view;
    sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sv.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateTexture2D(&d, nullptr, &gGpu.scene)) || FAILED(device->CreateShaderResourceView(gGpu.scene.Get(), &sv, &gGpu.sceneView))) {
        gGpu.scene.Reset();
        gGpu.sceneView.Reset();
        return false;
    }
    gGpu.sceneDesc = d;
    gGpu.sceneViewFormat = view;
    return true;
}

void LogWindow(std::uint64_t now) {
    if (gWindowStartMs == 0) {
        gWindowStartMs = now;
        return;
    }
    if (now - gWindowStartMs < 10000) {
        return;
    }
    if (gWindowDraws > 0) {
        log::Info("vfx: {} eye draws in the last {:.0f} s ({} with the eye's depth), {:.3f} ms of the render thread each", gWindowDraws,
            static_cast<double>(now - gWindowStartMs) / 1000.0, gWindowWithDepth, gWindowCpuMs / static_cast<double>(gWindowDraws));
    }
    gWindowStartMs = now;
    gWindowDraws = gWindowWithDepth = 0;
    gWindowCpuMs = 0.0;
}

}  // namespace

void Set(kit::DashEvent const* event) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (event == nullptr || event->size != sizeof(kit::DashEvent)) {
        gHaveEvent = false;
        gWantDepthUntilMs.store(0);
        return;
    }
    gEvent = *event;
    gEventMs = NowMs();
    gHaveEvent = true;
    gWantDepthUntilMs.store(event->active != 0 ? gEventMs + 500 : 0);
}

void SetHand(kit::HandEvent const* hand) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (hand == nullptr || hand->size != sizeof(kit::HandEvent)) {
        for (bool& have : gHaveHand) have = false;
        return;
    }
    int const side = hand->side != 0 ? 1 : 0;
    gHand[side] = *hand;
    gHandMs[side] = NowMs();
    gHaveHand[side] = true;
    if (hand->visible != 0) {
        gWantDepthUntilMs.store(std::max(gWantDepthUntilMs.load(), gHandMs[side] + 500));  // the hand's light on the room needs it too
    }
}

void SetBolt(kit::bolt::Event const* event) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (event == nullptr || event->size != sizeof(kit::bolt::Event)) {
        for (BoltSlot& slot : gBolts) slot.have = false;
        return;
    }
    std::uint64_t const now = NowMs();
    // Its own slot (the same serial), else a free or stale one, else the older.
    int pick = -1;
    for (int i = 0; i < kBoltSlots && pick < 0; ++i) {
        if (gBolts[i].have && gBolts[i].event.serial == event->serial) pick = i;
    }
    for (int i = 0; i < kBoltSlots && pick < 0; ++i) {
        if (!gBolts[i].have || gBolts[i].event.active == 0 || (now >= gBolts[i].ms && now - gBolts[i].ms > kFreshMs)) pick = i;
    }
    if (pick < 0) {
        pick = gBolts[0].ms <= gBolts[1].ms ? 0 : 1;
    }
    if (!gBolts[pick].have || gBolts[pick].event.serial != event->serial) {
        ++gBoltsSeen;
    }
    gBolts[pick].event = *event;
    gBolts[pick].ms = now;
    gBolts[pick].have = true;
    if (event->active != 0) {
        gWantDepthUntilMs.store(std::max(gWantDepthUntilMs.load(), now + 500));
    }
}

void SetArmShell(kit::ArmShellHeader const* sent, kit::ShellPoint const* points, std::uint32_t count) {
    std::lock_guard<std::mutex> lock(gMutex);
    // Today's header, or v58's (a mod from before the gestures): read at today's size (HostServices v59).
    kit::ArmShellHeader read{};
    kit::ArmShellHeader const* const header = sent != nullptr && kit::ReadArmShellHeader(*sent, read) ? &read : nullptr;
    if (header != nullptr && (header->flags & kit::kShellRight) != 0) {
        if (points == nullptr || count == 0 || count > 40000) {
            gRightShell.clear();
            return;
        }
        gRightShellHeader = *header;
        gRightShell.assign(points, points + count);
        gRightShellMs = NowMs();
        gWantDepthUntilMs.store(std::max(gWantDepthUntilMs.load(), gRightShellMs + 500));
        return;
    }
    if (header == nullptr || points == nullptr || count == 0 || count > 40000) {
        gShell.clear();
        return;
    }
    gShellHeader = *header;
    gShell.assign(points, points + count);
    gShellMs = NowMs();
    gWantDepthUntilMs.store(std::max(gWantDepthUntilMs.load(), gShellMs + 500));  // LE1 draws the effects only while one wants it
}

void ViewMove(bool replay, float const camera[3], float out[3]) {
    // Game thread only (the view hook): the hold's state is this thread's. The settings are the render thread's first stereo
    // frame's (long before a cast).
    static kit::move::Hold hold;
    static std::uint32_t loggedSerial = 0;
    out[0] = out[1] = out[2] = 0.0f;
    if (camera == nullptr) {
        return;
    }
    if (replay) {
        out[0] = hold.offset.x, out[1] = hold.offset.y, out[2] = hold.offset.z;
        return;
    }
    kit::DashEvent event;
    std::uint64_t eventMs = 0;
    bool have = false;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        have = gHaveEvent;
        event = gEvent;
        eventMs = gEventMs;
    }
    LoadSettings();
    std::uint64_t const now = NowMs();
    kit::move::HoldInput in;
    in.serial = event.serial;
    std::uint64_t const ageMs = now >= eventMs ? now - eventMs : 0;
    in.active = gSettings.on && have && event.active != 0 && ageMs <= kFreshMs;
    // The clock runs on between the mod's ticks only while it runs (a pause: as sent).
    float const ahead = (event.running != 0 && now >= eventMs) ? static_cast<float>(ageMs) / 1000.0f : 0.0f;
    in.clock = event.gameSeconds + std::max(0.0f, ahead);
    in.sweep = kit::move::Sweep(in.clock, event.teleportDelay);
    in.move = event.worldMove;
    in.camera = {camera[0], camera[1], camera[2]};
    in.nowS = static_cast<double>(now) / 1000.0;
    bool const was = hold.anchored;
    XrVector3f const offset = kit::move::Step(hold, in);
    out[0] = offset.x, out[1] = offset.y, out[2] = offset.z;
    // A trace of the sweep (at most 240 lines a dash): what the hold saw, frame by frame, from the sweep's start to its settling.
    static std::uint32_t tracedSerial = 0;
    static int traced = 0;
    static float tracedClock = -1.0f;
    if (tracedSerial != event.serial) {
        tracedSerial = event.serial;
        traced = 0;
        tracedClock = -1.0f;
    }
    // (a frame of a pause repeats the last: not traced again)
    if ((in.sweep > 0.0f || was) && traced < 240 && (hold.anchored || was) && (in.clock != tracedClock || hold.settling)) {
        ++traced;
        tracedClock = in.clock;
        log::Info("vfx: move: s {:.3f} clock {:.3f} active {} (fresh {} on {} age {} ms) camera ({:.0f}, {:.0f}, {:.0f}) offset ({:.0f}, "
                  "{:.0f}, {:.0f}) swept {} settling {}",
            in.sweep, in.clock, in.active ? 1 : 0, ageMs <= kFreshMs ? 1 : 0,
            gSettings.on ? 1 : 0, ageMs, camera[0], camera[1], camera[2], offset.x, offset.y, offset.z, hold.swept ? 1 : 0,
            hold.settling ? 1 : 0);
    }
    if (hold.anchored && !was && loggedSerial != event.serial) {
        loggedSerial = event.serial;
        float const m = std::sqrt(event.worldMove.x * event.worldMove.x + event.worldMove.y * event.worldMove.y +
                                  event.worldMove.z * event.worldMove.z);
        log::Info("vfx: dash {}: the view sweeps {:.0f} units to the charge's landing, from the game's camera at ({:.0f}, {:.0f}, "
                  "{:.0f})", event.serial, m, camera[0], camera[1], camera[2]);
    }
}

bool Enabled() {
    LoadSettings();
    return gSettings.on;
}

bool WatchEmitter(XrVector3f& out) {
    std::lock_guard<std::mutex> lock(gMutex);
    std::uint64_t const now = NowMs();
    if (gWatchEmitterMs == 0 || (now >= gWatchEmitterMs && now - gWatchEmitterMs > kFreshMs)) return false;
    out = gWatchEmitter;
    return true;
}

bool WantsDepth() {
    return gSettingsOn.load(std::memory_order_acquire) && NowMs() < gWantDepthUntilMs.load();
}

bool WarmPending() {
    return gSettingsOn.load(std::memory_order_acquire) && !gWarmed && gCompile.load() == 2;
}

void Prepare() {
    LoadSettings();
    if (gSettings.on) {
        StartCompile();  // once (LE1 calls DrawEye only while a dash runs: research/86 section 9.12)
    }
}

void DrawEye(ID3D11DeviceContext* context, int eye, int pass, ID3D11Texture2D* image, XrPosef const& pose, XrFovf const& fov) {
    if (context == nullptr || image == nullptr) {
        return;
    }
    LoadSettings();
    if (gSettings.on) {
        StartCompile();  // once, at the first stereo frame: long before any power is cast
    }
    std::uint64_t const now = NowMs();
    LogWindow(now);
    kit::DashEvent event;
    std::uint64_t eventMs = 0;
    kit::HandEvent hands[kit::kHandSides];
    std::uint64_t handMs[kit::kHandSides]{};
    bool haveEvent = false, haveHand[kit::kHandSides]{};
    BoltSlot bolts[kBoltSlots];
    std::uint64_t shellMs = 0, rightShellMs = 0;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        haveEvent = gHaveEvent;
        event = gEvent;
        eventMs = gEventMs;
        for (int i = 0; i < kit::kHandSides; ++i) {
            haveHand[i] = gHaveHand[i];
            hands[i] = gHand[i];
            handMs[i] = gHandMs[i];
        }
        for (int i = 0; i < kBoltSlots; ++i) bolts[i] = gBolts[i];
        shellMs = gShellMs;
        if (eye == 0 || gShellCopy.size() != gShell.size()) gShellCopy = gShell;
        gShellHeaderCopy = gShellHeader;
        rightShellMs = gRightShellMs;
        if (eye == 0 || gRightShellCopy.size() != gRightShell.size()) gRightShellCopy = gRightShell;
    }
    auto fresh = [now](std::uint64_t at) { return at != 0 && (now <= at || now - at <= kFreshMs); };
    bool const shellLive = gSettings.on && !gShellCopy.empty() && fresh(shellMs);
    bool const watchLive = gSettings.on && !gRightShellCopy.empty() && fresh(rightShellMs);
    bool dashLive = gSettings.on && haveEvent && event.active != 0 && fresh(eventMs);
    bool handSideLive[kit::kHandSides]{};
    for (int i = 0; i < kit::kHandSides; ++i) {
        handSideLive[i] = gSettings.on && haveHand[i] && hands[i].visible != 0 && fresh(handMs[i]);
    }
    bool const handLive = handSideLive[0] || handSideLive[1];
    bool boltLive[kBoltSlots] = {};
    bool anyBolt = false;
    for (int i = 0; i < kBoltSlots; ++i) {
        boltLive[i] = gSettings.on && bolts[i].have && bolts[i].event.active != 0 && fresh(bolts[i].ms);
        anyBolt = anyBolt || boltLive[i];
    }
    bool warm = false;
    if (!dashLive && !handLive && !anyBolt && !shellLive && !watchLive) {
        if (gWarmed || !gSettings.on || gCompile.load() != 2) {
            return;
        }
        gWarmed = true;  // one try
        warm = true;
    }
    auto const started = std::chrono::steady_clock::now();
    // One evaluation a frame: the second eye reuses the first's (both eyes see the same particles). The dash's kit, then the
    // biotic hand's added to the same frame.
    if (warm) {
        WarmFrame(pose, gFrame);
        gFrameValid = false;  // the next frame with something to show evaluates afresh
    } else if (!gFrameValid || gFrameSerial != event.serial || eye == 0 || (now >= gFrameMs && now - gFrameMs > kSameFrameMs)) {
        gFrame.Reset();
        if (dashLive) {
            float const ahead = (event.running != 0 && now >= eventMs) ? static_cast<float>(now - eventMs) / 1000.0f : 0.0f;
            kit::Evaluate(kit::ToInput(event, ahead, pose.position), gKit, gFrame);
            gFrameDash = !(gFrame.done || gFrame.resonanceT < 0.0f);
        } else {
            gFrameDash = false;
        }
        if (!gFrameDash) {
            gFrame.Reset();
        }
        gFrameHand = handLive;
        for (int i = 0; i < kit::kHandSides; ++i) {
            if (handSideLive[i]) {
                kit::EvaluateHand(hands[i], static_cast<float>(static_cast<double>(now % 100000) / 1000.0), gKit, gFrame);
            }
        }
        // The bolts, each in its own kind's palette (the frame carries it), their clocks run on between the mod's ticks.
        std::size_t const before = gFrame.sprites.size() + gFrame.trails.size();
        for (int i = 0; i < kBoltSlots; ++i) {
            if (!boltLive[i]) continue;
            kit::bolt::Event const& b = bolts[i].event;
            float const ahead = (b.running != 0 && now >= bolts[i].ms) ? static_cast<float>(now - bolts[i].ms) / 1000.0f : 0.0f;
            kit::bolt::Evaluate(b, ahead, pose.position, gKit, kit::bolt::Look{}, gFrame);
        }
        gFrameBolts = gFrame.sprites.size() + gFrame.trails.size() > before;
        // The arm's shell (research/106 sections 9 and 10): the fit check's dots, or the biotic skin, the side the head sees.
        gFrameShell = shellLive &&
                      (gShellHeaderCopy.mode == 1
                           ? kit::AppendArmSkin(gShellHeaderCopy, gShellCopy.data(), gShellCopy.size(), pose.position,
                                 static_cast<float>(static_cast<double>(now % 100000) / 1000.0), gKit, gFrame) > 0
                           : kit::AppendShell(gShellCopy.data(), gShellCopy.size(), pose.position, gFrame) > 0);
        // The right wrist's omni-tool watch under the squad's power wheel (kShellRight, 2026-12-03): powered up with the wheel's
        // opening, its face flashing at each new pick; its emitter kept for the wheel's light.
        gFrameWatch = false;
        if (watchLive) {
            vr::squad_power_wheel::View const wheel = vr::squad_power_wheel::Latest();
            kit::WatchLook look;
            look.open = wheel.open != 0 ? std::clamp(wheel.openFor / 0.25f, 0.0f, 1.0f) : 1.0f;
            look.sincePick = wheel.open != 0 && wheel.selected >= 0 ? wheel.selectedFor : 1e3f;
            kit::WatchPlace place;
            gFrameWatch = kit::AppendWatch(gRightShellCopy.data(), gRightShellCopy.size(), pose.position,
                              static_cast<float>(static_cast<double>(now % 100000) / 1000.0), look, gFrame, &place) > 0;
            if (place.valid) {
                std::lock_guard<std::mutex> lock(gMutex);
                gWatchEmitter = place.emitter;
                gWatchEmitterMs = now;
            }
            if (!gToldWatch) {
                gToldWatch = true;
                log::Info("vfx: the omni-tool watch on the right arm's shell: {} ({} points; emitter at ({:.2f}, {:.2f}, {:.2f}) m)",
                    place.valid ? "drawn" : "no place on it (no forearm or no back of the wrist)", gRightShellCopy.size(),
                    place.emitter.x, place.emitter.y, place.emitter.z);
            }
        }
        // Each fresh choice of the arm's badges' places (research/106 stage 4): where and how, once.
        static std::uint32_t loggedBadges = 0;
        if (kit::LastBadgeNote().serial != loggedBadges) {
            loggedBadges = kit::LastBadgeNote().serial;
            log::Info("vfx: {}", kit::LastBadgeNote().text);
        }
        gFrameMs = now;
        gFrameSerial = event.serial;
        gFrameValid = true;
    }
    dashLive = gFrameDash;
    if (!warm && !dashLive && !gFrameHand && !gFrameBolts && !gFrameShell && !gFrameWatch) {
        return;
    }
    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    if (!device || !EnsureGpu(device.Get())) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc{};
    image->GetDesc(&desc);
    DXGI_FORMAT const view = ColourView(desc.Format);
    if (view == DXGI_FORMAT_UNKNOWN || desc.SampleDesc.Count != 1 || desc.ArraySize != 1) {
        if (!gToldFormat) {
            gToldFormat = true;
            log::Warn("vfx: the eye image's format {} (samples {}, layers {}) has no colour view we draw: no power VFX in it",
                static_cast<int>(desc.Format), desc.SampleDesc.Count, desc.ArraySize);
        }
        return;
    }
    if (!EnsureScene(device.Get(), desc, view)) {
        return;
    }
    ID3D11RenderTargetView* const target = CachedEyeRtv(device.Get(), image, view);
    if (target == nullptr) {
        return;
    }
    // The eye's world depth, as the engine wrote it, with the range that turns it into distances.
    vfx_draw::Inputs inputs;
    inputs.timeS = static_cast<float>(static_cast<double>(now % 100000) / 1000.0);
    depth_layer::capture::Peek peek;
    float unitsPerMetre = 0.0f;
    if (!warm && depth_layer::capture::PeekWorld(pass, GetTickCount64(), &peek) && peek.haveTerms && metric_stereo::RenderScale(&unitsPerMetre) &&
        unitsPerMetre > 0.0f) {
        vr::depth_layer::Range const range = vr::depth_layer::FromProjection(peek.terms, unitsPerMetre);
        if (range.valid && range.b != 0.0) {
            inputs.sceneDepth = peek.view;
            inputs.depthA = static_cast<float>(range.a);
            inputs.depthB = static_cast<float>(range.b);
            inputs.depthUnitsPerMetre = unitsPerMetre;
            inputs.depthUv[0] = peek.width > 0 ? std::min(1.0f, static_cast<float>(peek.usedWidth) / static_cast<float>(peek.width)) : 1.0f;
            inputs.depthUv[1] = peek.height > 0 ? std::min(1.0f, static_cast<float>(peek.usedHeight) / static_cast<float>(peek.height)) : 1.0f;
        }
    }
    if (warm) {
        // the warm-up's frame has no depth and says nothing about it
    } else if (inputs.sceneDepth == nullptr && !gToldNoDepth) {
        gToldNoDepth = true;
        log::Info("vfx: no eye depth for the power VFX yet (the capture copies from the frame after a dash's first event; a frame "
                  "without it is drawn over everything and lights nothing)");
    } else if (inputs.sceneDepth != nullptr && !gToldDepth) {
        gToldDepth = true;
        log::Info("vfx: the power VFX use the eye's depth (pass {}: {}x{} of {}x{}, d = {:.6g} + {:.6g} / z, {:.2f} units a metre)", pass,
            peek.usedWidth, peek.usedHeight, peek.width, peek.height, inputs.depthA, inputs.depthB, unitsPerMetre);
    }

    ComPtr<ID3D11DeviceContext1> context1;
    if (FAILED(context->QueryInterface(IID_PPV_ARGS(&context1)))) {
        return;
    }
    // The scene's picture before the effect, then the effect drawn into the image on our own state.
    context->CopyResource(gGpu.scene.Get(), image);
    ComPtr<ID3DDeviceContextState> previous;
    context1->SwapDeviceContextState(gGpu.state.Get(), &previous);
    inputs.sceneColour = gGpu.sceneView.Get();
    vfx_draw::Eye eyeView;
    eyeView.pose = pose;
    eyeView.fov = fov;
    gGpu.renderer.Draw(context, target, 0, 0, static_cast<int>(desc.Width), static_cast<int>(desc.Height), eyeView, inputs, gFrame, gKit,
        gSettings.look);
    context1->SwapDeviceContextState(previous.Get(), nullptr);

    double const ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    if (warm) {
        log::Info("vfx: the renderer warmed up on eye {} ({}x{}: {:.1f} ms of the render thread, once, with nothing to show; the "
                  "first effect then draws at its usual cost)", eye, desc.Width, desc.Height, ms);
        return;
    }
    ++gDraws;
    ++gWindowDraws;
    gWindowWithDepth += inputs.sceneDepth != nullptr ? 1 : 0;
    gWindowCpuMs += ms;
    for (int i = 0; i < kit::kHandSides; ++i) {
        if (gFrameHand && handSideLive[i] && !gToldHand[i]) {
            gToldHand[i] = true;
            kit::HandEvent const& hand = hands[i];
            log::Info("vfx: the {} hand drawn, {} (eye {} {}x{}, {} sprites with the ring's {} segments, glow {:.2f}, {:.3f} ms)",
                i == 0 ? "left" : "right", hand.look == kit::HandLook::OmniBlade ? "the omni-blade" : "biotic", eye, desc.Width,
                desc.Height, gFrame.sprites.size(), static_cast<int>(hand.ring), hand.glow, ms);
        }
    }
    if (gFrameShell && !gToldShell) {
        gToldShell = true;
        log::Info("vfx: the arm's shell drawn (eye {} {}x{}, {} points sent, the frame's {} sprites, {} depth, {:.3f} ms)", eye, desc.Width,
            desc.Height, gShellCopy.size(), gFrame.sprites.size(), inputs.sceneDepth != nullptr ? "with" : "without", ms);
    }
    for (int i = 0; i < kBoltSlots; ++i) {
        if (gFrameBolts && boltLive[i] && bolts[i].event.serial != gLoggedBolt[i]) {
            gLoggedBolt[i] = bolts[i].event.serial;
            kit::bolt::Event const& b = bolts[i].event;
            float const d = std::sqrt((b.target.x - b.palm.x) * (b.target.x - b.palm.x) + (b.target.y - b.palm.y) * (b.target.y - b.palm.y) +
                                      (b.target.z - b.palm.z) * (b.target.z - b.palm.z));
            log::Info("vfx: bolt {} ({}) drawn (eye {} {}x{}, the frame's {} sprites and {} ribbons, {:.1f} m to the target, release {:.2f} s, "
                      "{}, {:.3f} ms)", b.serial, kit::bolt::Name(static_cast<kit::bolt::Kind>(b.kind <= 2 ? b.kind : 0)), eye, desc.Width,
                desc.Height, gFrame.sprites.size(), gFrame.trails.size(), d, b.releaseS,
                b.haveProjectile != 0 ? "riding the game's projectile" : "on its own flight", ms);
        }
    }
    if (dashLive && event.serial != gLoggedSerial) {
        gLoggedSerial = event.serial;
        log::Info("vfx: dash {} drawn (eye {} {}x{}, {} sprites, {} ribbons, {} lights, {} waves, {:.2f} m, {:.3f} ms)", event.serial, eye,
            desc.Width, desc.Height, gFrame.sprites.size(), gFrame.trails.size(), gFrame.lightCount, gFrame.waveCount,
            std::hypot(event.b.x - event.a.x, event.b.z - event.a.z), ms);
    }
}

std::string StatusJson() {
    kit::DashEvent event;
    std::uint64_t eventMs = 0;
    bool have = false;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        event = gEvent;
        eventMs = gEventMs;
        have = gHaveEvent;
    }
    std::uint64_t const now = NowMs();
    std::string dash = "null";
    if (have) {
        dash = std::format("{{\"serial\": {}, \"active\": {}, \"ageMs\": {}, \"gameSeconds\": {:.3f}, \"a\": [{:.3f}, {:.3f}, {:.3f}], "
                           "\"b\": [{:.3f}, {:.3f}, {:.3f}], \"body\": {}}}",
            event.serial, event.active, now - eventMs, event.gameSeconds, event.a.x, event.a.y, event.a.z, event.b.x, event.b.y, event.b.z,
            event.bodyValid != 0 ? "true" : "false");
    }
    std::string bolts = "[";
    {
        std::lock_guard<std::mutex> lock(gMutex);
        for (int i = 0; i < kBoltSlots; ++i) {
            if (!gBolts[i].have) continue;
            kit::bolt::Event const& b = gBolts[i].event;
            bolts += std::format("{}{{\"serial\": {}, \"kind\": \"{}\", \"active\": {}, \"ageMs\": {}, \"gameSeconds\": {:.3f}, "
                                 "\"projectile\": {}, \"palm\": [{:.3f}, {:.3f}, {:.3f}], \"target\": [{:.3f}, {:.3f}, {:.3f}]}}",
                bolts.size() > 1 ? ", " : "", b.serial, kit::bolt::Name(static_cast<kit::bolt::Kind>(b.kind <= 2 ? b.kind : 0)), b.active,
                now - gBolts[i].ms, b.gameSeconds, b.haveProjectile != 0 ? "true" : "false", b.palm.x, b.palm.y, b.palm.z, b.target.x, b.target.y,
                b.target.z);
        }
    }
    bolts += "]";
    return std::format("{{\"on\": {}, \"dash\": {}, \"bolts\": {}, \"boltsSeen\": {}, \"draws\": {}, \"renderer\": {}}}",
        gSettingsOn.load(std::memory_order_acquire) ? "true" : "false", dash, bolts, gBoltsSeen.load(), gDraws.load(),
        gGpu.renderer.Ready() ? "\"ready\"" : gGpu.failed ? "\"failed\"" : "\"not started\"");
}

namespace {
void ReleaseGpu() {
    gGpu = {};
    gWarmed = false;
}
d3d11::resources::Registration const kRegisterVfx("Vfx", &ReleaseGpu);
}  // namespace

}  // namespace mevr::host::vfx
