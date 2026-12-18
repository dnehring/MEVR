// SPDX-License-Identifier: MIT
// The guided calibration in the headset (plugin/Calibration.hpp, research/25).

#include "plugin/Calibration.hpp"
#include "core/Ini.hpp"

#include "core/Log.hpp"
#include "core/vr/CalibrationFile.hpp"
#include "engine/SettingsFile.hpp"
#include "core/vr/Floor.hpp"
#include "core/vr/MenuPointer.hpp"
#include "core/vr/TestRequest.hpp"
#include "plugin/CalibrationDraw.hpp"
#if defined(MEVR_WITH_HALCYON)
#include "plugin/MevrMenu.hpp"  // LE1: the arm-length sample through Halcyon's VR hands tab
#else
#include "plugin/ArmSample.hpp"  // ME2 (no such tab): the same [Arms] measure* keys
#endif
#include "plugin/Renderer.hpp"
#include "plugin/XrHost.hpp"
#include "plugin/TestLoop.hpp"
#include "plugin/Swapchains.hpp"

#include "imgui.h"
#include "imgui_impl_dx11.h"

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
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace mevr::host::calibration {
namespace {

using Microsoft::WRL::ComPtr;
namespace cal = vr::calibration;
namespace draw = calibration_draw;
using draw::Screen;

constexpr std::int64_t kSwapchainFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;  // the bytes are sRGB already
constexpr float kHoldSeconds = 1.0f;
constexpr std::uint64_t kMessageMs = 4500;
constexpr std::uint64_t kNoteMs = 8000;       // a judgement's outcome stays up longer (the panel is off to the side)
constexpr std::uint64_t kAimLogMs = 2000;     // an aim's reason for not capturing: logged at most this often
constexpr std::uint64_t kFlashMs = 450;
constexpr std::uint64_t kSavedMs = 3500;
constexpr float kPromptAfterSeconds = 8.0f;   // world frames on foot before the first-run prompt shows
constexpr float kPromptTimeoutSeconds = 45.0f;
constexpr float kTickSeconds = 0.035f;        // the capture's haptic tick
constexpr float kTickAmplitude = 0.7f;
constexpr float kTriggerOn = 0.6f;
constexpr float kTriggerOff = 0.4f;
constexpr float kNearEyes = 0.15f;            // a hand's orb or ring this close to the eyes isn't drawn (meters)

// ---- Across threads ----------------------------------------------------------------------------------------
std::atomic<bool> gRunning{false};
std::atomic<bool> gPaused{false};
std::atomic<bool> gPromptPointed{false};
std::atomic<bool> gFocused{true};  // the session has input focus (NoteFocused): the prompt's clocks run
std::mutex gStateMutex;  // gHost, gSummary
cal::HostState gHost;
Summary gSummary;

// ---- Present thread ---------------------------------------------------------------------------------------
std::string gSystem;
std::string gProfile;
std::string gKey;
bool gManualDirty = true;
std::atomic<bool> gManualPreview{false};
std::string gLabel;
bool gKeyChecked = false;     // the ini was read for gKey: calibrated / prompted
bool gKeyCalibrated = false;
bool gKeyPrompted = false;
vr::controllers::State gControllers;  // the latest live (or replayed) sample

enum class Step { Stand, TPose, Forward, Crouch, PistolGrab, PistolAim, RifleGrab, RifleAim, Check, Saved };

Screen ScreenOf(Step step) {
    switch (step) {
    case Step::Stand: return Screen::Stand;
    case Step::TPose: return Screen::TPose;
    case Step::Forward: return Screen::Forward;
    case Step::Crouch: return Screen::Crouch;
    case Step::PistolGrab: return Screen::PistolGrab;
    case Step::PistolAim: return Screen::PistolAim;
    case Step::RifleGrab: return Screen::RifleGrab;
    case Step::RifleAim: return Screen::RifleAim;
    case Step::Check: return Screen::Check;
    case Step::Saved: return Screen::Saved;
    }
    return Screen::Stand;
}

char const* StepName(Step step) {
    switch (step) {
    case Step::Stand: return "stand";
    case Step::TPose: return "t-pose";
    case Step::Forward: return "arms-forward";
    case Step::Crouch: return "crouch";
    case Step::PistolGrab: return "pistol-grab";
    case Step::PistolAim: return "pistol-aim";
    case Step::RifleGrab: return "rifle-grab";
    case Step::RifleAim: return "rifle-aim";
    case Step::Check: return "check";
    case Step::Saved: return "saved";
    }
    return "?";
}

struct Run {
    Step step = Step::Stand;
    bool returnToCheck = false;   // a redo from the check step goes back there
    bool anchored = false;        // the layout has an anchor (set at the start, refined at step 1)
    bool reanchor = false;        // recentered: place it again in front of the head
    cal::Anchor anchor;
    cal::Anchor stepAnchor;       // where the eyes were when the step began (the orbs)
    cal::Stillness still;
    float held = 0.0f;
    std::string status;
    bool weaponVisible = false; // both pistol eye pictures submitted last frame; no invisible-pistol captures
    bool statusWarn = false;
    std::string boardHint;        // the reason, short, across the board's top (where the player looks)
    bool boardHintWarn = false;
    std::string boardNote;        // a judgement's outcome ("AIM 2 AGAIN"), shown on the board until noteUntil
    std::uint64_t noteUntil = 0;
    // The logs of the aims' attempts (rate-limited) and the grabs.
    std::string aimLogWhy;
    std::uint64_t aimLogAt = 0;
    int aimLogSkipped = 0;
    std::uint64_t holdLogAt = 0;
    int holdBreaks = 0;
    float lastHeld = 0.0f;
    bool squeezeWas[2] = {false, false};
    XrVector3f grabOffset{};      // [Calibration] grabOffset: the grab point in the right grip's frame
    // Body.
    bool haveStand = false;
    bool seated = false;
    std::optional<float> previousStandEye; // only an earlier standing measurement/explicit entry is trusted when seated
    std::optional<float> standEye;  // from the floor
    float standHeadY = 0.0f;        // app space
    bool haveT = false;
    XrVector3f tHead{}, tLeft{}, tRight{};
    XrQuaternionf tGrip[2]{};  // the T pose's grip orientations (0 left, 1 right): the neutral trim's cross-check
    // The hands' neutral trims (cal::NeutralHandTrim) from the arms-ahead step, and the T pose's cross-check (degrees).
    std::optional<XrQuaternionf> handTrim[2];
    std::optional<float> handCheckDeg[2];
    float tSpan = 0.0f;
    std::optional<float> shoulderWidth;
    std::optional<float> armLength;
    std::optional<float> crouchEye;
    std::optional<float> crouchDrop;
    // Aims: per target, with the redo rules (cal::AimSet); the samples behind each accepted stance (Switch eye
    // solves them again) and a note when only two of three were kept.
    cal::AimSet pistolAims;
    cal::AimSet rifleAims;
    std::vector<cal::AimSample> pistolUsed;
    std::vector<cal::AimSample> rifleUsed;
    std::string pistolNote;
    std::string rifleNote;
    int target = 0;
    cal::Stance pistol;
    cal::Stance rifle;
    int eye = -1;  // -1: measured; 0 / 1: chosen
    bool rightHeld = false;
    bool leftHeld = false;
    // The panel.
    std::string message;
    bool warn = false;
    std::uint64_t messageUntil = 0;
    std::uint64_t flashAt = 0;
    std::uint64_t savedAt = 0;
    std::uint64_t startedAt = 0;
};
Run gRun;

// The first-run prompt.
struct Prompt {
    bool shown = false;
    bool decided = false;   // this session
    float worldSeconds = 0.0f;
    float shownSeconds = 0.0f;
    cal::Anchor anchor;
};
Prompt gPrompt;

// The pointer on the panel (either hand's aim ray) and the triggers' latches.
struct Pointer {
    bool on = false;
    int hand = 1;
    float x = 0.0f;
    float y = 0.0f;
    int hovered = draw::kNoButton;
};
bool gTrigger[2] = {false, false};

// ---- Settings file ---------------------------------------------------------------------------------------

std::wstring Wide(std::string const& text) {
    return std::wstring(text.begin(), text.end());  // ASCII keys and numbers only
}

// The player's measurements: %LOCALAPPDATA%\MEVR\calibration.ini, one file for the three games (core/vr/CalibrationFile,
// research/25 section 17). Read through one snapshot, re-read when the file's time changes; written as a whole edit moved
// over the file; refused for the session if the file was there but couldn't be read at the first use.
namespace shared {
namespace cf = vr::calibration_file;

std::mutex gMutex;
ini::File gFile;
std::filesystem::file_time_type gStamp{};
bool gLoaded = false;
bool gProbed = false;
bool gRefused = false;
bool gToldRefused = false;

std::filesystem::path const& Path() {
    static std::filesystem::path const path = engine::CalibrationFile();
    return path;
}

void Refresh() {  // under gMutex
    if (!gProbed) {
        gProbed = true;
        if (cf::Probe(Path()) == cf::Access::Unreadable) {
            gRefused = true;
            log::Warn("calibration: {} is there but couldn't be read: no calibration is saved this session (never a new file "
                      "over the player's)", ini::Utf8(Path()));
        }
    }
    std::error_code ec;
    auto const stamp = std::filesystem::last_write_time(Path(), ec);
    if (ec) {
        gFile = {};
        gLoaded = false;
        return;
    }
    if (!gLoaded || stamp != gStamp) {
        gFile = ini::Read(Path()).file;
        gStamp = stamp;
        gLoaded = true;
    }
}

std::optional<std::string> Get(std::string const& section, std::string const& key) {
    std::lock_guard lock(gMutex);
    Refresh();
    return cf::Get(gFile, MEVR_GAME_NAME_A, section, key);
}

ini::Section Section(std::string const& section) {
    std::lock_guard lock(gMutex);
    Refresh();
    return cf::Merged(gFile, MEVR_GAME_NAME_A, section);
}

bool Write(std::vector<cf::Edit> const& edits, char const* what) {
    std::lock_guard lock(gMutex);
    Refresh();
    if (gRefused) {
        if (!gToldRefused) {
            gToldRefused = true;
            log::Warn("calibration: {} not saved: {} couldn't be read at start", what, ini::Utf8(Path()));
        }
        return false;
    }
    std::string const error = cf::Apply(Path(), edits);
    gLoaded = false;  // ours or not, read again
    if (!error.empty()) {
        log::Warn("calibration: {} not saved to {}: {}", what, ini::Utf8(Path()), error);
        return false;
    }
    return true;
}

} // namespace shared

// [Debug] calibrationKey (development builds only): the controller type's key when the runtime names none (the fake
// headset has no interaction profile), so a run can apply a calibration section by script.
std::string DevKey() {
#if defined(MEVR_MONOLITHIC)
    return {};
#else
    static std::string const key = [] {
        std::wstring const& path = mevr::host::SettingsPath();
        wchar_t text[128]{};
        if (!path.empty()) {
            mevr::vr::settings_file::String(L"Debug", L"calibrationKey", L"", text, 128, path.c_str());
        }
        std::string out;
        for (wchar_t const* c = text; *c != L'\0'; ++c) {
            out.push_back(*c < 128 ? static_cast<char>(*c) : '?');
        }
        return ini::Trim(out);
    }();
    return key;
#endif
}

std::string ReadIni(std::string const& section, char const* key, char const* fallback = "") {
    if (shared::cf::Shared(section, key)) {
        return shared::Get(section, key).value_or(fallback);
    }
    std::wstring const& path = mevr::host::SettingsPath();
    if (path.empty()) {
        return fallback;
    }
    // Grown until the value fits ([Calibration] prompted lists every controller type ever prompted).
    std::wstring text(1024, L'\0');
    for (;;) {
        DWORD const got = mevr::vr::settings_file::String(Wide(section).c_str(), Wide(key).c_str(), Wide(fallback).c_str(), text.data(),
            static_cast<DWORD>(text.size()), path.c_str());
        if (got + 1 < text.size() || text.size() >= 65536) {
            text.resize(got);
            break;
        }
        text.assign(text.size() * 2, L'\0');
    }
    std::string out;
    for (wchar_t const c : text) {
        out.push_back(c < 128 ? static_cast<char>(c) : '?');
    }
    return out;
}

void WriteIni(std::string const& section, char const* key, std::string const& value) {
    if (shared::cf::Shared(section, key)) {
        shared::Write({shared::cf::Set(section, key, value)}, "a calibration value");
        return;
    }
    std::wstring const& path = mevr::host::SettingsPath();
    if (!path.empty()) {
        mevr::vr::settings_file::Write(Wide(section).c_str(), Wide(key).c_str(), Wide(value).c_str(), path.c_str());
    }
}

std::string Section(std::string const& key) {
    return "Calibration." + key;
}

std::string Fixed(float value, int decimals = 3) {
    return std::format("{:.{}f}", value, decimals);
}

void CheckKey() {
    if (gKeyChecked || gKey.empty()) {
        return;
    }
    gKeyChecked = true;
    gKeyCalibrated = !ReadIni(Section(gKey), "time").empty();
    gKeyPrompted = cal::ListHas(ReadIni("Calibration", "prompted"), gKey);
    std::string const when = ReadIni(Section(gKey), "time");
    log::Info("calibration: controllers {} (section [{}] in {}, the three games' one): {}{}", gLabel, Section(gKey),
        vr::calibration_file::kFileName, gKeyCalibrated ? "calibrated " + when : std::string("not calibrated"),
        gKeyPrompted ? ", prompted before" : "");
}

void UpdateKey() {
    std::string key = gProfile.empty() ? std::string() : cal::ProfileKey(gProfile, gSystem);
    std::string label = gProfile.empty() ? std::string() : cal::ProfileLabel(gProfile, gSystem);
    std::string const runtime = key;
    if (std::string const dev = DevKey(); !dev.empty()) {
        key = dev;
        label = "[Debug] calibrationKey";
    }
    if (key != gKey && key != runtime) {  // the sequels' hosts call SetSystem every frame: once per change
        log::Info("calibration: [Debug] calibrationKey {} stands in for the runtime's controller type ({})", key,
            runtime.empty() ? std::string("none named") : runtime);
    }
    if (key != gKey) {
        if (gRunning.exchange(false)) {
            gPaused.store(false);
            log::Info("calibration: cancelled: controller type changed; start again for the new controllers");
        }
        gKey = key;
        gLabel = label;
        gKeyChecked = false;
        std::lock_guard lock(gStateMutex);
        std::snprintf(gHost.key, sizeof gHost.key, "%s", gKey.c_str());
    }
    CheckKey();
}

void RecordPrompted() {
    if (gKey.empty() || gKeyPrompted) {
        return;
    }
    std::string list = ReadIni("Calibration", "prompted");
    if (!cal::ListHas(list, gKey)) {
        list += (list.empty() ? "" : ", ") + gKey;
        WriteIni("Calibration", "prompted", list);
    }
    gKeyPrompted = true;
}

// ---- GPU: our ImGui context, canvases and swapchains ----------------------------------------------------------

struct Canvas {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> rtv;
    unsigned width = 0;
    unsigned height = 0;
};

struct Gpu {
    ComPtr<ID3D11Device> device;
    ImGuiContext* imgui = nullptr;
    draw::Fonts fonts;
    Canvas panel;
    Canvas board;
    Canvas weapon;
    bool failed = false;
};
Gpu gGpu;

struct Swapchain {
    XrSwapchain handle = XR_NULL_HANDLE;
    std::vector<ID3D11Texture2D*> images;  // the runtime's
    unsigned width = 0;
    unsigned height = 0;
    bool failed = false;
    std::uint64_t failedMs = 0;  // when it failed: tried again when plugin/Swapchains says (2 s, or once room was freed)
    bool filled = false;  // a static picture, already in every image
};
enum SwapchainId { kPanelChain = 0, kBoardChain, kOrbActiveChain, kOrbHeldChain, kDotChain, kMarkerChain,
    kWeaponLeftChain, kWeaponRightChain, kChains };
std::array<Swapchain, kChains> gChains;
XrSession gSession = XR_NULL_HANDLE;
std::array<XrCompositionLayerQuad, 6> gQuads{};

bool MakeCanvas(ID3D11Device* device, unsigned width, unsigned height, Canvas& out) {
    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;  // ImGui's sRGB-encoded bytes, copied raw into the SRGB swapchain
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&td, nullptr, out.texture.GetAddressOf())) ||
        FAILED(device->CreateRenderTargetView(out.texture.Get(), nullptr, out.rtv.GetAddressOf()))) {
        return false;
    }
    out.width = width;
    out.height = height;
    return true;
}

bool EnsureGpu(ID3D11Device* device, ID3D11DeviceContext* context) {
    if (gGpu.failed) {
        return false;
    }
    if (gGpu.imgui != nullptr) {
        return gGpu.device.Get() == device;
    }
    if (!MakeCanvas(device, draw::kPanelWidth, draw::kPanelHeight, gGpu.panel) ||
        !MakeCanvas(device, draw::kBoardSize, draw::kBoardSize, gGpu.board)) {
        log::Error("calibration: canvas textures failed; no calibration in the headset");
        gGpu.failed = true;
        return false;
    }
    gGpu.device = device;
    ImGuiContext* const previous = ImGui::GetCurrentContext();
    gGpu.imgui = ImGui::CreateContext();
    ImGui::SetCurrentContext(gGpu.imgui);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(static_cast<float>(draw::kPanelWidth), static_cast<float>(draw::kPanelHeight));
    std::string chosen;
    // Rajdhani and Titillium Web (SIL OFL) if dropped into ASI\fonts, else Windows' own.
    std::vector<std::filesystem::path> folders;
    if (!mevr::host::SettingsPath().empty()) {
        folders.push_back(mevr::engine::AsiDir() / L"fonts");
    }
    gGpu.fonts = draw::LoadFonts(io, folders, chosen);
    bool const ok = ImGui_ImplDX11_Init(device, context);
    ImGui::SetCurrentContext(previous);  // Halcyon's menu keeps its own
    if (!ok) {
        log::Error("calibration: ImGui's D3D11 backend didn't start; no calibration in the headset");
        gGpu.failed = true;
        return false;
    }
    log::Info("calibration: ImGui context of its own, panel {}x{}, board {}x{}, fonts: {}", draw::kPanelWidth, draw::kPanelHeight,
        draw::kBoardSize, draw::kBoardSize, chosen);
    return true;
}

// One ImGui frame drawn by `paint` into `canvas` (the game's pipeline state put back).
template <typename Paint>
void Render(ID3D11DeviceContext* context, Canvas const& canvas, float dt, Paint const& paint) {
    ImGuiContext* const previous = ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(gGpu.imgui);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(canvas.width), static_cast<float>(canvas.height));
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
    ID3D11RenderTargetView* target = canvas.rtv.Get();
    context->OMSetRenderTargets(1, &target, nullptr);
    float const clear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    context->ClearRenderTargetView(target, clear);
    D3D11_VIEWPORT const viewport{0.0f, 0.0f, static_cast<float>(canvas.width), static_cast<float>(canvas.height), 0.0f, 1.0f};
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
}

char const* ChainName(int id) {
    switch (id) {
    case kPanelChain: return "calibration";
    case kBoardChain: return "calibration-board";
    case kOrbActiveChain: return "calibration-orb";
    case kOrbHeldChain: return "calibration-orb-held";
    case kDotChain: return "calibration-dot";
    case kMarkerChain: return "calibration-hand";
    case kWeaponLeftChain: return "calibration-weapon-left";
    case kWeaponRightChain: return "calibration-weapon-right";
    default: return "calibration-?";
    }
}

bool EnsureChain(int id, unsigned width, unsigned height) {
    Swapchain& chain = gChains[id];
    if (chain.handle != XR_NULL_HANDLE) {
        if (chain.width == width && chain.height == height) {
            return true;
        }
        swapchains::Destroy(chain.handle);
        chain = {};
    }
    if (chain.failed && !swapchains::RetryDue(chain.failedMs)) {
        return false;
    }
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;  // as our other quads
    info.format = kSwapchainFormat;
    info.sampleCount = 1;
    info.width = width;
    info.height = height;
    info.faceCount = 1;
    info.arraySize = 1;
    info.mipCount = 1;
    // Essential (plugin/Swapchains): a refusal here loses what the player is measuring, so room is made by freeing our other
    // quads (idle ones first). Freed in turn once the calibration has been closed a second and something else needs room.
    auto evict = [id] {
        swapchains::Destroy(gChains[id].handle);
        gChains[id] = {};
    };
    if (XR_FAILED(swapchains::Create(gSession, info, ChainName(id), evict, chain.handle, chain.images, swapchains::Need::Essential))) {
        chain = {};  // plugin/Swapchains logged it; tried again on the next frame once it freed room
        chain.failed = true;
        chain.failedMs = GetTickCount64();
        return false;
    }
    chain.failed = false;
    chain.width = width;
    chain.height = height;
    testloop::NameSwapchain(chain.handle, ChainName(id));
    return true;
}

bool Acquire(Swapchain& chain, std::uint32_t& index) {
    XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (XR_FAILED(xrAcquireSwapchainImage(chain.handle, &acquire, &index))) {
        return false;
    }
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = XR_INFINITE_DURATION;
    bool const ok = XR_SUCCEEDED(xrWaitSwapchainImage(chain.handle, &wait)) && index < chain.images.size();
    if (!ok) {
        XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        xrReleaseSwapchainImage(chain.handle, &release);
    }
    return ok;
}

// A canvas into its swapchain (each frame it's shown).
bool Submit(ID3D11DeviceContext* context, int id, Canvas const& canvas) {
    if (!EnsureChain(id, canvas.width, canvas.height)) {
        return false;
    }
    Swapchain& chain = gChains[id];
    std::uint32_t index = 0;
    if (!Acquire(chain, index)) {
        return false;
    }
    context->CopyResource(chain.images[index], canvas.texture.Get());
    testloop::OnImageWritten(chain.handle, chain.images[index]);
    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xrReleaseSwapchainImage(chain.handle, &release);
    return true;
}

// A picture that never changes: into every image once (the runtime keeps showing the last released).
bool EnsurePicture(ID3D11DeviceContext* context, ID3D11Device* device, int id, unsigned size, std::vector<std::uint32_t> (*make)()) {
    if (!EnsureChain(id, size, size)) {
        return false;
    }
    Swapchain& chain = gChains[id];
    if (chain.filled) {
        return true;
    }
    std::vector<std::uint32_t> const pixels = make();
    D3D11_TEXTURE2D_DESC td{};
    td.Width = size;
    td.Height = size;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels.data(), size * 4, 0};
    ComPtr<ID3D11Texture2D> source;
    if (FAILED(device->CreateTexture2D(&td, &data, source.GetAddressOf()))) {
        log::Error("calibration: {} picture failed", ChainName(id));
        swapchains::Destroy(chain.handle);
        chain = {};
        chain.failed = true;
        chain.failedMs = GetTickCount64();
        return false;
    }
    for (std::size_t i = 0; i < chain.images.size(); ++i) {
        std::uint32_t index = 0;
        if (!Acquire(chain, index)) {
            swapchains::Destroy(chain.handle);
            chain = {};
            chain.failed = true;
            chain.failedMs = GetTickCount64();
            return false;
        }
        context->CopyResource(chain.images[index], source.Get());
        XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        xrReleaseSwapchainImage(chain.handle, &release);
    }
    testloop::SetStaticImage(chain.handle, size, size, pixels);
    chain.filled = true;
    return true;
}

std::vector<std::uint32_t> OrbActive() {
    return draw::OrbPicture(true);
}
std::vector<std::uint32_t> OrbHeld() {
    return draw::OrbPicture(false);
}

XrCompositionLayerQuad Quad(XrSpace space, int id, XrPosef const& pose, float width, float height) {
    XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    quad.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;  // premultiplied
    quad.space = space;
    quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    quad.subImage.swapchain = gChains[id].handle;
    quad.subImage.imageRect = {{0, 0}, {static_cast<std::int32_t>(gChains[id].width), static_cast<std::int32_t>(gChains[id].height)}};
    quad.pose = pose;
    quad.size = {width, height};
    return quad;
}

// ---- The sequence -----------------------------------------------------------------------------------------

std::uint64_t Now() {
    return GetTickCount64();
}

void Tick(int hand) {
    xr_host::RequestHaptic(hand, kTickSeconds, kTickAmplitude);  // LE1's halcyon:: forwards here
}

void Say(std::string text, bool warn = false, std::uint64_t ms = kMessageMs) {
    gRun.message = std::move(text);
    gRun.warn = warn;
    gRun.messageUntil = Now() + ms;
}

// A short line on the target board, for a while (a judgement's outcome).
void Note(std::string text, std::uint64_t ms = kNoteMs) {
    gRun.boardNote = std::move(text);
    gRun.noteUntil = Now() + ms;
}

// The hands' neutral trims (research/25 section 10, the user's idea, 2026-11-06): an arm held straight with the wrist straight
// points the relaxed hand's fingers along it, from the shoulder (the T pose's grip height, half the measured shoulder width to the
// side) to the grip. Both arm poses measure where the fingers point in each grip's frame (the T pose outward, this step ahead);
// they must agree (over 35 degrees apart a wrist wasn't straight in one of them and that hand isn't kept), and their mean turns the
// default hand frame the least way (the roll stays the default hand angle's: the poses can't tell it, research/25 section 10).
void SolveHandTrims(XrVector3f const& head, XrPosef const& left, XrPosef const& right, float shoulderWidth) {
    constexpr float kMaxCheckDeg = 35.0f;
    XrVector3f const across = cal::AnchorRight(gRun.anchor);
    float const shoulderHeight = gRun.haveT ? 0.5f * (gRun.tLeft.y + gRun.tRight.y) : head.y - 0.25f;
    XrPosef const grips[2] = {left, right};
    for (int side : {0, 1}) {
        gRun.handTrim[side].reset();
        gRun.handCheckDeg[side].reset();
        XrVector3f const shoulder = cal::ShoulderPoint(head, across, shoulderWidth, shoulderHeight, side);
        XrVector3f const p = grips[side].position;
        auto const ahead = cal::FingersInGrip(grips[side].orientation, {p.x - shoulder.x, p.y - shoulder.y, p.z - shoulder.z});
        if (!ahead) {
            continue;
        }
        XrVector3f fingers = *ahead;
        if (gRun.haveT) {
            XrVector3f const t = side == 0 ? gRun.tLeft : gRun.tRight;
            XrVector3f const tShoulder = cal::ShoulderPoint(gRun.tHead, across, shoulderWidth, shoulderHeight, side);
            if (auto const out = cal::FingersInGrip(gRun.tGrip[side], {t.x - tShoulder.x, t.y - tShoulder.y, t.z - tShoulder.z})) {
                gRun.handCheckDeg[side] = cal::DirectionAngleDeg(*ahead, *out);
                fingers = {ahead->x + out->x, ahead->y + out->y, ahead->z + out->z};
            }
        }
        bool const kept = !gRun.handCheckDeg[side] || *gRun.handCheckDeg[side] <= kMaxCheckDeg;
        XrQuaternionf const trim = cal::NeutralHandTrim(fingers, cal::DefaultHandFrame());
        if (kept) {
            gRun.handTrim[side] = trim;
        }
        log::Info("calibration: {} hand: neutral trim ({}), {:.1f} deg from the default hand angle; {}{}", side == 0 ? "left" : "right",
            cal::FormatRotation(trim), cal::AngleDeg(trim, cal::DefaultHandFrame()),
            gRun.handCheckDeg[side] ? std::format("the arms-ahead and T poses' fingers {:.1f} deg apart", *gRun.handCheckDeg[side])
                                    : std::string("no T pose to check it"),
            kept ? "" : ": not kept (a wrist wasn't straight in one of the poses)");
    }
}
void Captured(std::initializer_list<int> hands) {
    for (int hand : hands) {
        Tick(hand);
    }
    gRun.flashAt = Now();
}

cal::AimSet& AimsOf(bool rifle) {
    return rifle ? gRun.rifleAims : gRun.pistolAims;
}

void Enter(Step step, XrPosef const& head) {
    gRun.step = step;
    gRun.still.Reset();
    gRun.held = 0.0f;
    gRun.lastHeld = 0.0f;
    gRun.status.clear();
    gRun.weaponVisible = false;
    gRun.statusWarn = false;
    gRun.boardHint.clear();
    gRun.noteUntil = 0;
    gRun.aimLogWhy.clear();
    gRun.holdBreaks = 0;
    gRun.stepAnchor = {head.position, gRun.anchor.yaw};
    if (step == Step::PistolAim || step == Step::RifleAim) {
        gRun.target = 0;
        AimsOf(step == Step::RifleAim).Reset();
    }
    if (step == Step::PistolGrab || step == Step::RifleGrab) {
        gRun.rightHeld = gRun.leftHeld = false;
    }
    log::Info("calibration: step {}", StepName(step));
    if (step == Step::RifleGrab) {
        cal::BodyMeasures const body{gRun.armLength, gRun.shoulderWidth};
        XrVector3f const rear = cal::OrbRest(gRun.stepAnchor, cal::Orb::RifleRear, body);
        XrVector3f const front = cal::OrbRest(gRun.stepAnchor, cal::Orb::RifleFront, body);
        log::Info("calibration: rifle orbs: near ({:.3f}, {:.3f}, {:.3f}), far ({:.3f}, {:.3f}, {:.3f}): {:.3f} m along the bore ({}), "
                  "grab reach {:.2f} / {:.2f} m",
            rear.x, rear.y, rear.z, front.x, front.y, front.z, cal::ForegripDistance(body),
            body.armLength ? std::format("arm {:.2f} m{}", *body.armLength,
                                 body.shoulderWidth ? std::format(", shoulders {:.2f} m", *body.shoulderWidth) : std::string())
                           : std::string("arms not measured"),
            cal::kGrabReach, cal::kForegripGrabReach);
    }
}

// After a part is done: on to the next, or back to the check after a redo.
void Next(Step step, XrPosef const& head) {
    if (step == Step::Crouch && gRun.seated) step = Step::PistolGrab;
    Enter(gRun.returnToCheck && step != Step::TPose && step != Step::Forward && step != Step::Crouch &&
                  step != Step::PistolAim && step != Step::RifleAim
              ? Step::Check
              : step,
        head);
}

bool Squeezed(vr::controllers::Hand const& hand, bool held) {
    return held ? hand.squeeze > cal::kSqueezeOff : hand.squeeze >= cal::kSqueezeOn;
}

float Distance(XrVector3f const& a, XrVector3f const& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

std::string Point3(XrVector3f const& v) {
    return std::format("({:.3f}, {:.3f}, {:.3f})", v.x, v.y, v.z);
}

// A hand's grab point: where the orbs are taken, the marker drawn and the held orb shown.
XrVector3f GrabAt(int hand) {
    vr::controllers::Hand const& h = hand == 1 ? gControllers.right : gControllers.left;
    return cal::GrabPoint(h.grip, gRun.grabOffset, hand == 0);
}

cal::BodyMeasures Body() {
    return {gRun.armLength, gRun.shoulderWidth};
}

std::optional<vr::calibration_weapon::Model> WeaponModel(Step step) {
    // Rifle orbs deliberately impose no gun geometry: the player chooses both hand positions and wrist angles.
    bool const check = step == Step::Check;
    bool const grab = step == Step::PistolGrab;
    if (!check && !grab && step != Step::PistolAim) return std::nullopt;
    auto const& right = gControllers.right;
    auto const& left = gControllers.left;
    bool const rightHeld = gControllers.active && right.gripValid && Squeezed(right, gRun.rightHeld);
    bool const leftHeld = gControllers.active && left.gripValid && Squeezed(left, false);
    if (check && (!rightHeld || (leftHeld && gRun.rifle.valid))) return std::nullopt;
    vr::calibration_weapon::Model model;
    model.rightHeld = grab ? gRun.rightHeld : rightHeld;
    if (grab && !gRun.rightHeld) {
        model.pose = {cal::YawRotation(gRun.anchor.yaw), cal::OrbRest(gRun.stepAnchor, cal::Orb::Pistol, Body())};
    } else {
        if (!gControllers.active || !right.gripValid) return std::nullopt;
        model.pose = {right.aimValid ? right.aim.orientation : right.grip.orientation, GrabAt(1)};
        // Only the final check displays the newly solved frame. Capture previews never point at the target
        // or use a partial solve (that would train later samples to match an earlier guessed alignment).
        if (check) {
            auto const& stance = gRun.pistol;
            if (!stance.valid) return std::nullopt;
            model.pose.orientation = cal::GunOrientation(right.grip.orientation, stance);
        }
    }
    return model;
}

// One frame of holding still for the step; true once held long enough.
bool Hold(XrPosef const& head, bool right, bool left, cal::StillSettings const& settings, float dt) {
    XrPosef const poses[cal::Stillness::kMaxPoses] = {head, gControllers.right.grip, gControllers.left.grip};
    bool const used[cal::Stillness::kMaxPoses] = {true, right, left};
    gRun.held = gRun.still.Update(poses, used, dt, settings);
    gRun.status = "Hold still";
    gRun.statusWarn = false;
    return gRun.held >= settings.seconds;
}

void NotNow(std::string status, bool warn = true) {
    gRun.still.Reset();
    gRun.held = 0.0f;
    gRun.lastHeld = 0.0f;
    gRun.status = std::move(status);
    gRun.statusWarn = warn;
}

std::string Degrees(float value) {
    return std::format("{:.1f} degrees", value);
}

void SolveAgain() {
    if (!gRun.pistolUsed.empty()) {
        gRun.pistol = cal::Solve(gRun.pistolUsed, gRun.eye);
    }
    if (!gRun.rifleUsed.empty()) {
        gRun.rifle = cal::Solve(gRun.rifleUsed, gRun.eye);
    }
}

void LogStance(char const* name, cal::Stance const& s) {
    log::Info("calibration: {}: {} eye ({}), {} aims, spread {:.2f} deg, trim ({}) in the right grip, sight line {} m from the grip "
              "(grip frame), eye relief {:.2f} m{}",
        name, s.eye == 0 ? "left" : "right", s.eyeMeasured ? "measured" : "chosen", s.samples, s.spreadDeg, cal::FormatRotation(s.trim),
        cal::FormatVector(s.line), s.eyeRelief,
        s.hasLeft ? std::format("; foregrip {} m (gun frame), hands line {} (spread {:.2f} deg), left trim ({}), stock {} m",
                        cal::FormatVector(s.foregrip), cal::FormatVector(s.handsLine), s.handsSpreadDeg, cal::FormatRotation(s.leftTrim),
                        cal::FormatVector(s.stock))
                  : std::string());
}

// What a stance's line on the check screen says.
std::string StanceSummary(bool rifle) {
    cal::Stance const& s = rifle ? gRun.rifle : gRun.pistol;
    std::string const& note = rifle ? gRun.rifleNote : gRun.pistolNote;
    char const* name = rifle ? "Rifle" : "Pistol";
    if (!s.valid) {
        return std::format("{}: skipped", name);
    }
    return s.samples >= cal::kTargets ? std::format("{}: three aims within {}", name, Degrees(s.spreadDeg))
                                      : std::format("{}: two aims within {} ({})", name, Degrees(s.spreadDeg), note);
}

// All three aims taken: judged (cal::AimSet::Finish): kept, one aimed again, or all three again.
void FinishAims(bool rifle, XrPosef const& head) {
    cal::AimSet& aims = AimsOf(rifle);
    char const* name = rifle ? "rifle" : "pistol";
    float const limit = rifle ? cal::kMaxRifleSpreadDeg : cal::kMaxSpreadDeg;
    std::vector<cal::AimSample> const all = aims.Samples();
    cal::Review const r = aims.Finish(gRun.eye, limit);
    log::Info("calibration: the {} aims judged: {} (spread {:.2f} deg, limit {:.1f}{}; failed judgements in this step {})", name,
        cal::ResultName(r.result), r.spreadDeg, limit,
        r.outlier >= 0 ? std::format("; farthest aim {} at {:.2f} deg from the other two, which agree within {:.2f}", r.outlier + 1,
                             r.outlierDeg, r.pairSpreadDeg)
                       : std::string(),
        r.failures);
    gRun.still.Reset();
    gRun.held = 0.0f;
    gRun.lastHeld = 0.0f;
    switch (r.result) {
    case cal::Review::Result::Accepted:
    case cal::Review::Result::AcceptedPair: {
        bool const pair = r.result == cal::Review::Result::AcceptedPair;
        std::vector<cal::AimSample> used;
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (!pair || static_cast<int>(i) != r.outlier) {
                used.push_back(all[i]);
            }
        }
        (rifle ? gRun.rifle : gRun.pistol) = r.stance;
        (rifle ? gRun.rifleUsed : gRun.pistolUsed) = std::move(used);
        std::string& note = rifle ? gRun.rifleNote : gRun.pistolNote;
        note = pair ? std::format("aim {} left out, {:.1f} degrees off", r.outlier + 1, r.outlierDeg) : std::string();
        LogStance(name, r.stance);
        if (pair) {
            log::Info("calibration: {}: after {} tries aim {} was still {:.2f} deg off the other two: kept the other two (spread "
                      "{:.2f} deg); the results say so",
                name, r.failures, r.outlier + 1, r.outlierDeg, r.stance.spreadDeg);
            Say(std::format("{}: aim {} stayed {} off after two tries, so the other two were kept (within {}).", rifle ? "Rifle" : "Pistol",
                    r.outlier + 1, Degrees(r.outlierDeg), Degrees(r.stance.spreadDeg)),
                false, kNoteMs);
        } else {
            Say(std::format("{}: three aims within {}.", rifle ? "Rifle" : "Pistol", Degrees(r.stance.spreadDeg)));
        }
        Next(rifle ? Step::Check : Step::RifleGrab, head);
        return;
    }
    case cal::Review::Result::RedoOne:
        gRun.target = r.outlier;
        Say(std::format("Aim {} was {} off the other two: aim it again.", r.outlier + 1, Degrees(r.outlierDeg)), true, kNoteMs);
        Note(std::format("AIM {} AGAIN: {:.0f} DEGREES OFF", r.outlier + 1, r.outlierDeg));
        return;
    case cal::Review::Result::RedoAll:
        gRun.target = 0;
        if (r.spreadDeg <= 0.0f) {
            log::Warn("calibration: the {} aims couldn't be measured (a degenerate sight line): all three again", name);
            Say("Those aims couldn't be measured: once more, please.", true, kNoteMs);
        } else {
            Say(std::format("Those aims were {} apart (even the closest two {}): all three again, the same way each time.",
                    Degrees(r.spreadDeg), Degrees(r.pairSpreadDeg)),
                true, kNoteMs);
        }
        Note("ALL THREE AGAIN, THE SAME WAY EACH TIME");
        return;
    }
}

cal::AimSample Sample(XrPosef const& head, XrVector3f const eyes[2], bool left) {
    cal::AimSample s;
    s.head = gRun.still.Average(0);
    s.right = gRun.still.Average(1);
    s.hasLeft = left;
    if (left) {
        s.left = gRun.still.Average(2);  // where the left hand actually grips, wherever its orb was
    }
    // The eyes as they were this frame, moved with the head's average.
    XrVector3f const shift{s.head.position.x - head.position.x, s.head.position.y - head.position.y, s.head.position.z - head.position.z};
    for (int e = 0; e < 2; ++e) {
        s.eyes[e] = {eyes[e].x + shift.x, eyes[e].y + shift.y, eyes[e].z + shift.z};
    }
    s.target = cal::TargetPosition(gRun.anchor, gRun.target);
    return s;
}

char const* PoseName(int pose) {
    switch (pose) {
    case 0: return "head";
    case 1: return "right hand";
    case 2: return "left hand";
    default: return "?";
    }
}

std::string CheckNumbers(bool rifle, cal::AimCheck const& c) {
    return rifle ? std::format("gaze {:.1f} deg, right hand {:.2f} m from the eyes, hands {:.2f} m apart, their line {:.1f} deg off the "
                               "target",
                       c.gazeDeg, c.stock, c.span, c.pointDeg)
                 : std::format("gaze {:.1f} deg, hand {:.3f} m off the line of sight, {:.2f} m ahead", c.gazeDeg, c.offLine, c.ahead);
}

// Why an aim isn't being taken, in the log: when the reason changes, else at most every kAimLogMs.
void LogAim(bool rifle, std::string const& why, std::string const& numbers) {
    std::uint64_t const now = Now();
    if (why == gRun.aimLogWhy && now - gRun.aimLogAt < kAimLogMs) {
        ++gRun.aimLogSkipped;
        return;
    }
    log::Info("calibration: {} aim {}: not capturing: {}{}{}", rifle ? "rifle" : "pistol", gRun.target + 1, why,
        numbers.empty() ? std::string() : " (" + numbers + ")",
        gRun.aimLogSkipped > 0 ? std::format(" [{} frames since the last line]", gRun.aimLogSkipped) : std::string());
    gRun.aimLogWhy = why;
    gRun.aimLogAt = now;
    gRun.aimLogSkipped = 0;
}

void StepAim(bool rifle, XrPosef const& head, XrVector3f const eyes[2], float dt) {
    vr::controllers::Hand const& right = gControllers.right;
    vr::controllers::Hand const& left = gControllers.left;
    cal::AimSet& aims = AimsOf(rifle);
    // A grip let go doesn't send the player back to the orbs (that used to start the three aims over): the capture
    // just waits until it is squeezed again, anywhere.
    gRun.rightHeld = gControllers.active && Squeezed(right, gRun.rightHeld);
    if (rifle) {
        gRun.leftHeld = gControllers.active && Squeezed(left, gRun.leftHeld);
    }
    XrVector3f const target = cal::TargetPosition(gRun.anchor, gRun.target);
    bool const tracked = gControllers.active && right.gripValid && (!rifle || left.gripValid);
    int const n = gRun.target + 1;
    std::string why;
    std::string board;
    std::string logWhy;
    std::string numbers;
    if (!tracked) {
        why = "The controllers aren't tracked";
        board = "CONTROLLERS NOT TRACKED";
        logWhy = "untracked";
    } else if (!rifle && !gRun.weaponVisible) {
        why = "The training weapon isn't visible. Wait, or Skip to keep your previous aim.";
        board = "WAITING FOR TRAINING WEAPON";
        logWhy = "weapon not visible";
    } else if (!gRun.rightHeld || (rifle && !gRun.leftHeld)) {
        why = !rifle             ? "Squeeze the right grip: hold the pistol"
            : !gRun.rightHeld && !gRun.leftHeld ? "Squeeze both grips: hold the rifle"
            : !gRun.rightHeld    ? "Squeeze the right grip again"
                                 : "Squeeze the left grip again";
        board = rifle ? "SQUEEZE BOTH GRIPS" : "SQUEEZE THE GRIP";
        logWhy = "grip released";
    } else {
        cal::AimCheck const c = rifle ? cal::CheckRifleAim(head, right.grip.position, left.grip.position, target)
                                      : cal::CheckPistolAim(head, right.grip.position, target);
        numbers = CheckNumbers(rifle, c);
        logWhy = cal::ProblemName(c.problem);
        switch (c.problem) {
        case cal::AimProblem::None: break;
        case cal::AimProblem::LookAtTarget:
            why = std::format("Look at target {}", n);
            board = std::format("LOOK AT TARGET {}", n);
            break;
        case cal::AimProblem::PistolOffLine:
            why = "Bring the pistol up onto your line of sight";
            board = "PISTOL UP TO YOUR EYE LINE";
            break;
        case cal::AimProblem::PistolTooClose:
            why = "Hold the pistol out in front of you";
            board = "HOLD THE PISTOL OUT";
            break;
        case cal::AimProblem::NotShouldered:
            why = "Bring your right hand near your cheek in your natural rifle pose";
            board = "RIGHT HAND NEAR YOUR CHEEK";
            break;
        case cal::AimProblem::HandsTooClose:
            why = "Move your left hand farther forward for a two-handed pose";
            board = "LEFT HAND FURTHER OUT";
            break;
        case cal::AimProblem::NotPointing:
            why = std::format("Point the rifle at target {}: it's {:.0f} degrees off", n, c.pointDeg);
            board = std::format("POINT THE RIFLE AT TARGET {}", n);
            break;
        }
    }
    if (!why.empty()) {
        NotNow(why);
        gRun.boardHint = board;
        gRun.boardHintWarn = true;
        LogAim(rifle, logWhy, numbers);
        return;
    }
    cal::StillSettings settings = rifle ? cal::kRifleStill : cal::StillSettings{};
    settings.seconds = kHoldSeconds;
    bool const done = Hold(head, true, rifle, settings, dt);
    gRun.boardHint = "HOLD STILL";
    gRun.boardHintWarn = false;
    if (!done) {
        // The hold broke: say what moved (and log it, rate-limited).
        int const moved = gRun.still.Moved();
        if (gRun.held == 0.0f && gRun.lastHeld > 0.0f && moved >= 0) {
            ++gRun.holdBreaks;
            std::uint64_t const now = Now();
            if (now - gRun.holdLogAt >= kAimLogMs) {
                log::Info("calibration: {} aim {}: the hold broke after {:.2f} s: the {} moved more than {:.0f} cm or {:.0f} deg ({} breaks "
                          "on this aim)",
                    rifle ? "rifle" : "pistol", n, gRun.still.Broke(), PoseName(moved), settings.position * 100.0f, settings.angleDeg,
                    gRun.holdBreaks);
                gRun.holdLogAt = now;
            }
        }
        if (moved >= 0 && gRun.held < 0.5f && gRun.holdBreaks > 0) {
            gRun.status = std::format("Hold still: your {} moved", PoseName(moved));
        }
        gRun.lastHeld = gRun.held;
        gRun.aimLogWhy.clear();  // a reason that comes back after a hold is logged again
        return;
    }
    aims.Add(gRun.target, Sample(head, eyes, rifle));
    if (rifle) {
        Captured({0, 1});
    } else {
        Captured({1});
    }
    {
        cal::AimCheck const c = rifle ? cal::CheckRifleAim(head, right.grip.position, left.grip.position, target)
                                      : cal::CheckPistolAim(head, right.grip.position, target);
        log::Info("calibration: {} aim {} taken ({} of 3; {}; {} hold breaks before it)", rifle ? "rifle" : "pistol", n, aims.Count(),
            CheckNumbers(rifle, c), gRun.holdBreaks);
    }
    gRun.still.Reset();
    gRun.held = 0.0f;
    gRun.lastHeld = 0.0f;
    gRun.holdBreaks = 0;
    gRun.aimLogWhy.clear();
    gRun.noteUntil = 0;
    if (aims.Next() < 0) {
        FinishAims(rifle, head);
    } else {
        gRun.target = aims.Next();
    }
}

// One hand at its orb: taken when squeezed within reach (sweeping in while squeezed counts too); kept while
// squeezed. Each press of the grip near the step is logged with where the hand and the orb were.
bool GrabWith(int hand, XrVector3f const& orb, float reach, bool& held, char const* orbName) {
    vr::controllers::Hand const& h = hand == 1 ? gControllers.right : gControllers.left;
    char const* handName = hand == 1 ? "right" : "left";
    bool const was = gRun.squeezeWas[hand];
    bool const squeezing = gControllers.active && Squeezed(h, was);
    gRun.squeezeWas[hand] = squeezing;
    if (held) {
        held = squeezing;
        return held;
    }
    if (!gControllers.active || !h.gripValid) {
        return false;
    }
    XrVector3f const at = GrabAt(hand);
    float const distance = Distance(at, orb);
    bool const take = squeezing && distance <= reach;
    if ((squeezing && !was) || take) {
        // The orb from the hand in the step's level frame (right, up, ahead): which way the player was short.
        XrVector3f const delta{orb.x - at.x, orb.y - at.y, orb.z - at.z};
        XrVector3f const r = cal::AnchorRight(gRun.stepAnchor);
        XrVector3f const f = cal::AnchorForward(gRun.stepAnchor);
        log::Info("calibration: {} grip {} at {}: grab point {} (grip origin {}), the {} orb at {}: {:.3f} m away (reach {:.2f}); the "
                  "orb {:+.3f} m right, {:+.3f} m up, {:+.3f} m ahead of the hand",
            handName, take ? "takes" : "squeezed, out of reach", StepName(gRun.step), Point3(at), Point3(h.grip.position), orbName,
            Point3(orb), distance, reach, delta.x * r.x + delta.z * r.z, delta.y, delta.x * f.x + delta.z * f.z);
    }
    if (take) {
        held = true;
        Tick(hand);
    }
    return held;
}

void StepGrab(bool rifle, XrPosef const& head) {
    XrVector3f const rear = cal::OrbRest(gRun.stepAnchor, rifle ? cal::Orb::RifleRear : cal::Orb::Pistol, Body());
    XrVector3f const front = cal::OrbRest(gRun.stepAnchor, cal::Orb::RifleFront, Body());
    GrabWith(1, rear, cal::kGrabReach, gRun.rightHeld, rifle ? "near" : "pistol");
    if (rifle) {
        GrabWith(0, front, cal::kForegripGrabReach, gRun.leftHeld, "far");
    }
    gRun.held = 0.0f;
    if (gRun.rightHeld && (!rifle || gRun.leftHeld)) {
        Captured({});
        Enter(rifle ? Step::RifleAim : Step::PistolAim, head);
        return;
    }
    gRun.statusWarn = false;
    // Squeezing out of reach: say how far (the ring marks the hand's grab point).
    auto const short_ = [&](int hand, XrVector3f const& orb, float reach) -> std::optional<float> {
        vr::controllers::Hand const& h = hand == 1 ? gControllers.right : gControllers.left;
        if (!gRun.squeezeWas[hand] || !h.gripValid) {
            return std::nullopt;
        }
        float const d = Distance(GrabAt(hand), orb);
        return d > reach ? std::optional<float>(d) : std::nullopt;
    };
    if (auto const d = !gRun.rightHeld ? short_(1, rear, cal::kGrabReach) : std::nullopt) {
        gRun.status = std::format("Right hand: the {} is {:.0f} cm away (the ring is your hand)", rifle ? "orb" : "handle", *d * 100.0f);
        gRun.statusWarn = true;
        return;
    }
    if (auto const d = rifle && !gRun.leftHeld ? short_(0, front, cal::kForegripGrabReach) : std::nullopt) {
        gRun.status = std::format("Left hand: the orb is {:.0f} cm away (the ring is your hand)", *d * 100.0f);
        gRun.statusWarn = true;
        return;
    }
    gRun.status = rifle ? (gRun.rightHeld ? "Now take the far orange orb with your left hand"
                                          : gRun.leftHeld ? "Now take the near orange orb with your right hand"
                                                          : "Squeeze each grip at its orange orb")
                        : "Squeeze the right grip at the orange handle";
}

void StepBody(XrPosef const& head, float dt) {
    vr::floor::State floor;
    xr_host::Floor(&floor);  // LE1's halcyon::Floor forwards here
    vr::controllers::Hand const& right = gControllers.right;
    vr::controllers::Hand const& left = gControllers.left;
    bool const hands = gControllers.active && right.gripValid && left.gripValid;
    cal::StillSettings settings;
    settings.seconds = kHoldSeconds;
    switch (gRun.step) {
    case Step::Stand: {
        if (!cal::LookingAhead(head.orientation)) {
            NotNow("Look straight ahead");
            return;
        }
        if (!Hold(head, false, false, settings, dt)) {
            return;
        }
        XrPosef const avg = gRun.still.Average(0);
        gRun.anchor = {avg.position, cal::HeadingOf(avg.orientation)};
        gRun.anchored = true;
        gRun.haveStand = true;
        gRun.standHeadY = avg.position.y;
        if (!gRun.seated) gRun.standEye = floor.valid ? std::optional<float>(floor.eyeHeight) : std::nullopt;
        Captured({0, 1});
        log::Info("calibration: {} neutral: eyes at ({:.2f}, {:.2f}, {:.2f}), heading {:.1f} deg, standing reference {}",
            gRun.seated ? "seated" : "standing", avg.position.x, avg.position.y,
            avg.position.z, gRun.anchor.yaw * 57.29578f,
            gRun.standEye ? std::format("{:.3f} m above the {} floor", *gRun.standEye, vr::floor::Name(floor.source))
                          : std::string(gRun.seated ? "Shepard's standing eyes (no personal standing measurement)"
                                                   : "no floor height (the runtime offers no floor space)"));
        Say(gRun.seated ? "Seated neutral captured. Physical crouch is off; L3 still crouches."
                          : gRun.standEye ? std::format("Standing eye height {:.2f} m.", *gRun.standEye)
                          : std::string("No floor from the runtime: the crouch will use how far your head drops."));
        Next(Step::TPose, head);
        return;
    }
    case Step::TPose: {
        if (!hands || !cal::TPose(head.position, left.grip.position, right.grip.position)) {
            NotNow(hands ? "Waiting for the T pose" : "Both controllers must be tracked");
            return;
        }
        if (!Hold(head, true, true, settings, dt)) {
            return;
        }
        gRun.tHead = gRun.still.Average(0).position;
        gRun.tRight = gRun.still.Average(1).position;
        gRun.tLeft = gRun.still.Average(2).position;
        gRun.tGrip[0] = gRun.still.Average(2).orientation;
        gRun.tGrip[1] = gRun.still.Average(1).orientation;
        gRun.tSpan = Distance(gRun.tLeft, gRun.tRight);
        gRun.haveT = true;
        Captured({0, 1});
        log::Info("calibration: T pose: grips {:.3f} m apart", gRun.tSpan);
        Say(std::format("Arms {:.2f} m from hand to hand.", gRun.tSpan));
        Next(Step::Forward, head);
        return;
    }
    case Step::Forward: {
        XrVector3f const forward = cal::AnchorForward(gRun.anchor);
        if (!hands || !cal::ArmsForward(head.position, left.grip.position, right.grip.position, forward)) {
            NotNow(hands ? "Waiting for both arms ahead" : "Both controllers must be tracked");
            return;
        }
        if (!Hold(head, true, true, settings, dt)) {
            return;
        }
        float const width = cal::ShoulderWidth(gRun.still.Average(2).position, gRun.still.Average(1).position, forward);
        gRun.shoulderWidth = width;
        gRun.armLength = gRun.haveT ? cal::ArmLength(gRun.tSpan, width) : std::nullopt;
        SolveHandTrims(gRun.still.Average(0).position, gRun.still.Average(2), gRun.still.Average(1), width);
        Captured({0, 1});
        log::Info("calibration: arms forward: shoulders {:.3f} m; arm length {}", width,
            gRun.armLength ? std::format("{:.3f} m", *gRun.armLength) : std::string("not measured (no T pose, or implausible)"));
        Say(gRun.armLength ? std::format("Arms {:.2f} m, shoulders {:.2f} m.", *gRun.armLength, width)
                           : std::format("Shoulders {:.2f} m.", width));
        Next(Step::Crouch, head);
        return;
    }
    case Step::Crouch: {
        bool const useFloor = floor.valid && gRun.standEye.has_value();
        bool const down = useFloor ? cal::Crouched(*gRun.standEye, floor.eyeHeight)
                                   : gRun.haveStand && cal::Crouched(gRun.standHeadY, head.position.y);
        if (!gRun.haveStand) {
            NotNow("Needs step 1 (stand tall): skip, or redo the body");
            return;
        }
        if (!down) {
            NotNow("Lower");
            return;
        }
        cal::StillSettings crouch = settings;
        crouch.position = 0.04f;
        crouch.angleDeg = 6.0f;
        if (!Hold(head, false, false, crouch, dt)) {
            return;
        }
        float const drop = gRun.standHeadY - gRun.still.Average(0).position.y;
        gRun.crouchDrop = drop;
        gRun.crouchEye = useFloor ? std::optional<float>(floor.eyeHeight)
                                  : gRun.standEye ? std::optional<float>(*gRun.standEye - drop) : std::nullopt;
        Captured({0, 1});
        log::Info("calibration: crouched {:.3f} m below standing{}", drop,
            gRun.crouchEye ? std::format(", eyes {:.3f} m above the floor", *gRun.crouchEye) : std::string());
        Say(gRun.crouchEye ? std::format("Crouched eye height {:.2f} m.", *gRun.crouchEye) : std::format("Crouched {:.2f} m down.", drop));
        Next(Step::PistolGrab, head);
        return;
    }
    default:
        return;
    }
}

// ---- Saving ------------------------------------------------------------------------------------------------

// A save's lines, written to the shared file in one move (shared::Write).
struct SaveEdits {
    std::string section;
    std::vector<vr::calibration_file::Edit> edits;
    void Put(std::string const& key, std::string const& value) { edits.push_back(vr::calibration_file::Set(section, key, value)); }
};

void WriteStance(SaveEdits& out, char const* prefix, cal::Stance const& s, std::string const& note) {
    std::string const p = prefix;
    out.Put(p + "Trim", cal::FormatRotation(s.trim));
    out.Put(p + "Aims", std::to_string(s.samples));  // 2: one aim left out after two tries
    if (!note.empty()) {
        out.Put(p + "Note", note);
    }
    out.Put(p + "Line", cal::FormatVector(s.line));
    out.Put(p + "SpreadDeg", Fixed(s.spreadDeg, 2));
    out.Put(p + "EyeReliefM", Fixed(s.eyeRelief));
    if (s.hasLeft) {
        out.Put(p + "Foregrip", cal::FormatVector(s.foregrip));
        out.Put(p + "LeftTrim", cal::FormatRotation(s.leftTrim));
        out.Put(p + "HandsLine", cal::FormatVector(s.handsLine));
        out.Put(p + "HandsSpreadDeg", Fixed(s.handsSpreadDeg, 2));
        out.Put(p + "Stock", cal::FormatVector(s.stock));
    }
}

std::string ResultsLine() {
    std::string text;
    cal::Stance const& any = gRun.pistol.valid ? gRun.pistol : gRun.rifle;
    if (any.valid) {
        text += std::format("{} eye ({})", any.eye == 0 ? "left" : "right", any.eyeMeasured ? "measured" : "chosen");
    }
    if (gRun.pistol.valid) {
        text += std::format("{}pistol {:.1f} deg{}", text.empty() ? "" : ", ", gRun.pistol.spreadDeg,
            gRun.pistolNote.empty() ? std::string() : " (two aims: " + gRun.pistolNote + ")");
    }
    if (gRun.rifle.valid) {
        text += std::format("{}rifle {:.1f} deg{}", text.empty() ? "" : ", ", gRun.rifle.spreadDeg,
            gRun.rifleNote.empty() ? std::string() : " (two aims: " + gRun.rifleNote + ")");
    }
    if (gRun.standEye) {
        text += std::format("{}eyes {:.2f} m", text.empty() ? "" : ", ", *gRun.standEye);
    }
    if (gRun.crouchEye) {
        text += std::format(" / {:.2f} m crouched", *gRun.crouchEye);
    }
    if (gRun.armLength) {
        text += std::format("{}arms {:.2f} m", text.empty() ? "" : ", ", *gRun.armLength);
    }
    return text.empty() ? std::string("nothing measured") : text;
}

void Save() {
    if (gKey.empty()) {
        Say("The controllers' type isn't known yet: not saved.", true);
        return;
    }
    std::string const section = Section(gKey);
    // What this run didn't measure keeps the last calibration's (2026-11-06: a run whose aiming board couldn't be shown saved
    // without the gun stances and erased the player's): its lines, read before the section is cleared, by group. The section
    // is the shared file's (research/25 section 17): the same calibration in the three games.
    std::vector<std::pair<std::wstring, std::wstring>> const previous = vr::calibration_file::SectionLines(shared::Path(), section);
    SaveEdits out{section, {vr::calibration_file::RemoveSection(section)}};  // a calibration is a whole
    SYSTEMTIME t{};
    GetLocalTime(&t);
    out.Put("profile", gProfile);
    out.Put("system", gSystem);
    out.Put("label", gLabel);
    out.Put("position", gRun.seated ? "seated" : "standing");
    if (gRun.haveStand) {
        out.Put("heading", Fixed(gRun.anchor.yaw * 57.29578f, 1));
    }
    if (gRun.standEye) {
        out.Put("standEyeM", Fixed(*gRun.standEye));
    }
    if (gRun.crouchEye) {
        out.Put("crouchEyeM", Fixed(*gRun.crouchEye));
    }
    if (gRun.crouchDrop) {
        out.Put("crouchDropM", Fixed(*gRun.crouchDrop));
    }
    if (gRun.haveT) {
        out.Put("tPoseSpanM", Fixed(gRun.tSpan));
    }
    if (gRun.shoulderWidth) {
        out.Put("shoulderWidthM", Fixed(*gRun.shoulderWidth));
    }
    if (gRun.armLength) {
        out.Put("armLengthM", Fixed(*gRun.armLength));
    }
    for (int side : {0, 1}) {
        if (gRun.handTrim[side]) {
            out.Put(side == 0 ? "handTrimLeft" : "handTrimRight", cal::FormatRotation(*gRun.handTrim[side]));
        }
    }
    cal::Stance const& any = gRun.pistol.valid ? gRun.pistol : gRun.rifle;
    if (any.valid) {
        out.Put("eye", any.eye == 0 ? "left" : "right");
        out.Put("eyeMeasured", any.eyeMeasured ? "1" : "0");
    }
    if (gRun.pistol.valid) {
        WriteStance(out, "pistol", gRun.pistol, gRun.pistolNote);
    }
    if (gRun.rifle.valid) {
        WriteStance(out, "rifle", gRun.rifle, gRun.rifleNote);
    }
    {
        auto const starts = [](std::wstring const& key, wchar_t const* prefix) { return key.rfind(prefix, 0) == 0; };
        bool const keepPistol = !gRun.pistol.valid;
        bool const keepRifle = !gRun.rifle.valid;
        bool const keepEye = !any.valid;
        std::string kept;
        for (auto const& [key, value] : previous) {
            bool const pistol = keepPistol && starts(key, L"pistol");
            bool const rifle = keepRifle && starts(key, L"rifle");
            bool const eye = keepEye && (key == L"eye" || key == L"eyeMeasured");
            bool const hand = (key == L"handTrimLeft" && !gRun.handTrim[0]) || (key == L"handTrimRight" && !gRun.handTrim[1]);
            if (pistol || rifle || eye || hand) {
                out.edits.push_back({Wide(section), key, value});
                std::string const group = pistol ? "pistol" : rifle ? "rifle" : eye ? "eye" : "neutral hands";
                if (kept.find(group) == std::string::npos) {
                    kept += (kept.empty() ? "" : ", ") + group;
                }
            }
        }
        if (!kept.empty()) {
            log::Info("calibration: kept from the last calibration (not measured this time): {}", kept);
        }
    }    // The time last: the mod reads a section with a time as a calibration.
    out.Put("time", std::format("{:04}-{:02}-{:02} {:02}:{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute));
    out.edits.push_back(vr::calibration_file::Set("Calibration", "last", gKey));
    if (!shared::Write(out.edits, "the calibration")) {
        Say("The calibration couldn't be saved (the log says why).", true);
        return;
    }
    if (ReadIni("Calibration", "use").empty()) {
        WriteIni("Calibration", "use", "1");
    }
    // The T pose as the VR hands tab's arm-length sample ([Arms] measure*): the mod measures armLengthM from it.
    if (gRun.haveT) {
#if defined(MEVR_WITH_HALCYON)
        MELEVR::MevrBridge::TakeArmSample(gRun.tLeft, gRun.tRight, &gRun.tHead, "calibration");
#else
        arm_sample::Write(gRun.tLeft, gRun.tRight, &gRun.tHead, "calibration");
#endif
    }
    RecordPrompted();
    gKeyCalibrated = true;
    {
        std::lock_guard lock(gStateMutex);
        ++gHost.saves;
    }
    log::Info("calibration: saved to [{}] in {} ({}): {}", section, ini::Utf8(shared::Path()), gLabel, ResultsLine());
}

// ---- The panel's buttons --------------------------------------------------------------------------------------

void Stop(char const* why) {
    if (gRunning.exchange(false)) {
        log::Info("calibration: stopped ({})", why);
    }
    gPaused.store(false);
}

void Press(int button, XrPosef const& head) {
    log::Info("calibration: {} pressed ({})", draw::ButtonLabel(button), StepName(gRun.step));
    switch (button) {
    case draw::kSeated:
    case draw::kStanding:
        gRun.seated = button == draw::kSeated;
        // The first step may have auto-captured before a seated player reached this choice. Discard
        // that run's supposed standing height; an earlier real standing measurement stays authoritative.
        gRun.standEye = gRun.previousStandEye;
        gRun.crouchEye.reset();
        gRun.crouchDrop.reset();
        if (gRun.step == Step::Crouch && gRun.seated) Next(Step::PistolGrab, head);
        else Enter(Step::Stand, head);
        Say(gRun.seated ? "Seated play: no physical crouch. L3 still toggles crouch." : "Standing play: stand tall to measure your height.");
        return;
    case draw::kCancel:
        Stop("cancelled on the panel");
        return;
    case draw::kRestart:
        Enter(gRun.step, head);
        return;
    case draw::kSkip:
        switch (gRun.step) {
        case Step::Stand:
            gRun.anchored = true;  // keep the start's layout
            Next(Step::TPose, head);
            return;
        case Step::TPose: Next(Step::Forward, head); return;
        case Step::Forward: Next(Step::Crouch, head); return;
        case Step::Crouch: Enter(gRun.returnToCheck ? Step::Check : Step::PistolGrab, head); return;
        case Step::PistolGrab:
        case Step::PistolAim: Enter(gRun.returnToCheck ? Step::Check : Step::RifleGrab, head); return;
        case Step::RifleGrab:
        case Step::RifleAim: Enter(Step::Check, head); return;
        default: return;
        }
    case draw::kSave:
        Save();
        gRun.savedAt = Now();
        Enter(Step::Saved, head);
        return;
    case draw::kSwitchEye: {
        cal::Stance const& any = gRun.pistol.valid ? gRun.pistol : gRun.rifle;
        gRun.eye = any.valid ? 1 - any.eye : (gRun.eye == 0 ? 1 : 0);
        SolveAgain();
        Say(std::format("The sight lines now run from your {} eye.", gRun.eye == 0 ? "left" : "right"));
        log::Info("calibration: the {} eye chosen", gRun.eye == 0 ? "left" : "right");
        if (gRun.pistol.valid) {
            LogStance("pistol", gRun.pistol);
        }
        if (gRun.rifle.valid) {
            LogStance("rifle", gRun.rifle);
        }
        return;
    }
    case draw::kRedoBody:
        gRun.returnToCheck = true;
        Enter(Step::Stand, head);
        return;
    case draw::kRedoPistol:
        gRun.returnToCheck = true;
        Enter(Step::PistolGrab, head);
        return;
    case draw::kRedoRifle:
        gRun.returnToCheck = true;
        Enter(Step::RifleGrab, head);
        return;
    default:
        return;
    }
}

// B: back a step (an aim: the last one taken; the first aim: the grab; a grab: the step before).
bool gBack = false;  // B's latch
void Back(XrPosef const& head) {
    bool const aiming = gRun.step == Step::PistolAim || gRun.step == Step::RifleAim;
    log::Info("calibration: B: back a step ({})", StepName(gRun.step));
    if (aiming && AimsOf(gRun.step == Step::RifleAim).Count() > 0) {
        gRun.target = AimsOf(gRun.step == Step::RifleAim).Back();
        gRun.still.Reset();
        gRun.held = 0.0f;
        gRun.lastHeld = 0.0f;
        gRun.noteUntil = 0;
        Say(std::format("Target {} again.", gRun.target + 1));
        return;
    }
    switch (gRun.step) {
    case Step::TPose: Enter(Step::Stand, head); return;
    case Step::Forward: Enter(Step::TPose, head); return;
    case Step::Crouch: Enter(Step::Forward, head); return;
    case Step::PistolGrab: Enter(gRun.seated ? Step::Forward : Step::Crouch, head); return;
    case Step::PistolAim: Enter(Step::PistolGrab, head); return;
    case Step::RifleGrab: Enter(Step::PistolGrab, head); return;
    case Step::RifleAim: Enter(Step::RifleGrab, head); return;
    case Step::Check: Enter(Step::RifleGrab, head); return;
    default: return;
    }
}

// Where either controller's aim ray meets the panel (right first), and a trigger click there.
Pointer Point(XrPosef const& panelPose, float width, float height, draw::PanelView const& view, int& click) {
    Pointer p;
    click = draw::kNoButton;
    vr::menu_pointer::Quad quad;
    quad.pose = panelPose;
    quad.width = width;
    quad.height = height;
    for (int hand : {1, 0}) {
        vr::controllers::Hand const& h = hand == 1 ? gControllers.right : gControllers.left;
        bool const pulled = gTrigger[hand] ? h.trigger > kTriggerOff : h.trigger >= kTriggerOn;
        bool const pressedNow = pulled && !gTrigger[hand];
        gTrigger[hand] = gControllers.active && pulled;
        if (p.on || !gControllers.active || !h.aimValid) {
            continue;
        }
        vr::menu_pointer::Hit hit;
        if (vr::menu_pointer::Intersect(quad, h.aim.position, vr::menu_pointer::AimDirection(h.aim), hit)) {
            p.on = true;
            p.hand = hand;
            p.x = hit.u * static_cast<float>(draw::kPanelWidth);
            p.y = hit.v * static_cast<float>(draw::kPanelHeight);
            p.hovered = draw::ButtonAt(view, p.x, p.y);
            if (pressedNow && p.hovered != draw::kNoButton) {
                click = p.hovered;
                xr_host::RequestHaptic(hand, 0.02f, 0.4f);
            }
        }
    }
    return p;
}

draw::PanelView PanelFor(Step step, std::uint64_t now) {
    draw::ScreenText const text = draw::TextFor(step == Step::Stand && gRun.seated ? draw::Screen::SeatedStand : ScreenOf(step));
    draw::PanelView v;
    v.device = gLabel;
    v.step = text.pip;
    v.steps = draw::kSteps;
    v.title = text.title;
    v.body = text.body;
    v.status = gRun.status;
    v.statusWarn = gRun.statusWarn;
    v.progress = step == Step::Check || step == Step::Saved || step == Step::PistolGrab || step == Step::RifleGrab
        ? -1.0f
        : std::clamp(gRun.held / kHoldSeconds, 0.0f, 1.0f);
    if (now < gRun.messageUntil) {
        v.message = gRun.message;
        v.warn = gRun.warn;
    }
    v.time = static_cast<float>(now % 100000) / 1000.0f;
    v.flash = gRun.flashAt != 0 && now - gRun.flashAt < kFlashMs ? 1.0f - static_cast<float>(now - gRun.flashAt) / kFlashMs : 0.0f;
    if (step == Step::PistolAim || step == Step::RifleAim) {
        v.targets = cal::kTargets;
        for (int i = 0; i < cal::kTargets; ++i) {
            v.targetTaken[i] = AimsOf(step == Step::RifleAim).Has(i);
        }
        v.targetCurrent = gRun.target;
    }
    if (step == Step::Check) {
        cal::Stance const& any = gRun.pistol.valid ? gRun.pistol : gRun.rifle;
        if (any.valid) {
            v.summary.push_back(std::format("Aiming eye: {} ({})", any.eye == 0 ? "left" : "right", any.eyeMeasured ? "measured" : "your choice"));
        }
        v.summary.push_back(StanceSummary(false));
        v.summary.push_back(StanceSummary(true));
        std::string body;
        if (gRun.seated) body = "Seated; L3 crouch; ";
        if (gRun.standEye) {
            body += std::format("Eye height {:.2f} m standing", *gRun.standEye);
            if (gRun.crouchEye) {
                body += std::format(", {:.2f} m crouched", *gRun.crouchEye);
            }
        }
        if (gRun.armLength && gRun.shoulderWidth) {
            body += std::format("{}arms {:.2f} m, shoulders {:.2f} m", body.empty() ? "" : "; ", *gRun.armLength, *gRun.shoulderWidth);
        }
        if (!body.empty()) {
            v.summary.push_back(body);
        }
        v.status.clear();
        v.buttons = {draw::kRedoBody, draw::kRedoPistol, draw::kRedoRifle, draw::kRowBreak};
        if (any.valid) {
            v.buttons.push_back(draw::kSwitchEye);
        }
        v.buttons.push_back(draw::kSave);
    } else if (step == Step::Saved) {
        v.status.clear();
        v.message = "Saved for " + (gLabel.empty() ? std::string("these controllers") : gLabel) + ".";
        v.warn = false;
        v.hints = false;
    } else {
        v.buttons = {draw::kSkip, draw::kRestart};
        if (step == Step::Stand || step == Step::Crouch) {
            v.buttons.insert(v.buttons.begin(), {gRun.seated ? draw::kStanding : draw::kSeated, draw::kRowBreak});
        }
    }
    return v;
}

// ---- One frame ----------------------------------------------------------------------------------------------

std::uint64_t gLastMs = 0;

void ForgetSession(XrSession session) {
    for (Swapchain& chain : gChains) {
        swapchains::Forget(chain.handle);
        chain = {};  // the old session's swapchains died with it
    }
    gSession = session;
}

// Where calibration lives once the prompt is gone (the log; the prompt's own text says it too).
constexpr char const* kWhereLater = "hold both sticks > Body & calibration > Start calibration";

unsigned PromptLayers(Frame const& frame, XrCompositionLayerQuad const** out, unsigned capacity, float dt) {
    gPromptPointed.store(false);
    bool const eligible = !gKey.empty() && gKeyChecked && !gKeyCalibrated && !gKeyPrompted && !gPrompt.decided;
    bool const visible = frame.worldFrame && frame.headValid && !frame.menuOpen && frame.gameMode == 0;
    if (!eligible) {
        gPrompt.shown = false;
        return 0;
    }
    if (!visible) {
        return 0;
    }
    bool const focused = gFocused.load(std::memory_order_relaxed);  // worn (a headset on a desk: the clocks wait)
    if (focused) {
        gPrompt.worldSeconds += dt;
    }
    if (gPrompt.worldSeconds < kPromptAfterSeconds || capacity == 0) {
        return 0;
    }
    if (!gPrompt.shown) {
        gPrompt.shown = true;
        gPrompt.anchor = {frame.head.position, cal::HeadingOf(frame.head.orientation)};
        log::Info("calibration: first-run prompt for {} ([{}] has no calibration)", gLabel, Section(gKey));
    }
    if (focused) {
        gPrompt.shownSeconds += dt;
    }
    if (gPrompt.shownSeconds > kPromptTimeoutSeconds) {
        gPrompt.decided = true;
        RecordPrompted();
        log::Info("calibration: the prompt timed out after {:.0f} s in the headset (not shown again for these controllers; "
                  "later: {})", kPromptTimeoutSeconds, kWhereLater);
        return 0;
    }
    if (!EnsureGpu(frame.device, frame.context)) {
        return 0;
    }
    draw::ScreenText const text = draw::TextFor(Screen::Prompt);
    draw::PanelView view;
    view.prompt = true;
    view.device = gLabel;
    view.title = text.title;
    view.body = text.body;
    view.buttons = {draw::kDismiss, draw::kCalibrateNow};
    view.hints = false;
    view.time = static_cast<float>(Now() % 100000) / 1000.0f;
    float const height = cal::kPanelWidth * static_cast<float>(draw::kPanelHeight) / static_cast<float>(draw::kPanelWidth);
    XrPosef const pose = cal::PanelPose(gPrompt.anchor, false);
    int click = draw::kNoButton;
    Pointer const p = Point(pose, cal::kPanelWidth, height, view, click);
    view.pointer = p.on;
    view.pointerX = p.x;
    view.pointerY = p.y;
    view.hovered = p.hovered;
    gPromptPointed.store(p.on);
    if (click == draw::kCalibrateNow) {
        gPrompt.decided = true;
        RecordPrompted();
        Start("the first-run prompt");
        return 0;
    }
    if (click == draw::kDismiss) {
        gPrompt.decided = true;
        RecordPrompted();
        log::Info("calibration: the prompt was dismissed (not shown again for these controllers; later: {})", kWhereLater);
        return 0;
    }
    Render(frame.context, gGpu.panel, dt, [&](ImDrawList* dl) { draw::DrawPanel(dl, gGpu.fonts, view); });
    if (!Submit(frame.context, kPanelChain, gGpu.panel)) {
        return 0;
    }
    gQuads[0] = Quad(frame.appSpace, kPanelChain, pose, cal::kPanelWidth, height);
    out[0] = &gQuads[0];
    return 1;
}

} // namespace

// ---- Public ---------------------------------------------------------------------------------------------------

bool Active() {
    return gRunning.load(std::memory_order_relaxed) && !gPaused.load(std::memory_order_relaxed) && !mevr::host::renderer::OwnMenuOpen();
}

bool OwnsTriggers() {
    return gPromptPointed.load(std::memory_order_relaxed);
}

void NoteFocused(bool focused) {
    if (gFocused.exchange(focused, std::memory_order_relaxed) != focused && gPrompt.shown && !gPrompt.decided) {
        log::Info("calibration: the first-run prompt's clock {} (the headset {})", focused ? "runs again" : "waits",
            focused ? "is worn" : "isn't worn, or the session lost focus");
    }
}

bool Focused() {
    return gFocused.load(std::memory_order_relaxed);
}

bool PromptPending() {
    return gKey.empty() || !gKeyChecked || (!gKeyCalibrated && !gKeyPrompted && !gPrompt.decided);
}

void HostStateOut(vr::calibration::HostState* out) {
    if (out == nullptr) {
        return;
    }
    std::lock_guard lock(gStateMutex);
    *out = gHost;
    out->size = sizeof(vr::calibration::HostState);
    out->flags = Active() || gManualPreview.load() ? vr::calibration::kCalibrating : 0u;
}

bool Running() {
    return gRunning.load();
}

void Start(char const* why) {
    gRun = {};
    gRun.seated = cal::ParsePosition(ReadIni(Section(gKey), "position")) == cal::PlayPosition::Seated;
    if (auto const height = ini::Number(ReadIni(Section(gKey), "standEyeM")); height && *height >= 0.8 && *height <= 2.3) {
        gRun.previousStandEye = static_cast<float>(*height);
    }
    if (gRun.seated) gRun.standEye = gRun.previousStandEye;
    gRun.startedAt = Now();
    // [Calibration] eye = left | right: the player's choice of aiming eye; auto (or nothing): measured.
    std::string const eye = ReadIni("Calibration", "eye", "auto");
    gRun.eye = eye == "left" ? 0 : eye == "right" ? 1 : -1;
    // [Calibration] grabOffset = x, y, z: the grab point from the grip pose's origin (meters, the right grip's frame;
    // mirrored for the left), for a runtime whose grip origin isn't in the palm. The markers show where it is.
    std::string const offset = ReadIni("Calibration", "grabOffset");
    if (auto const parsed = cal::ParseVector(offset); parsed && std::abs(parsed->x) <= 0.15f && std::abs(parsed->y) <= 0.15f &&
                                                      std::abs(parsed->z) <= 0.15f) {
        gRun.grabOffset = *parsed;
    } else if (!offset.empty()) {
        log::Warn("calibration: [Calibration] grabOffset \"{}\" isn't three numbers within 0.15 m: the grip pose's origin is used", offset);
    }
    gPaused.store(false);
    gRunning.store(true);
    gPrompt.shown = false;
    log::Info("calibration: started ({}) for {} ([{}]); aiming eye {}; grab point {} m from the grip origin (grip frame); rifle spread "
              "limit {:.1f} deg, pistol {:.1f}",
        why, gLabel.empty() ? std::string("unknown controllers") : gLabel, gKey.empty() ? std::string("?") : Section(gKey),
        gRun.eye < 0 ? "measured" : eye, cal::FormatVector(gRun.grabOffset), cal::kMaxRifleSpreadDeg, cal::kMaxSpreadDeg);
}

void Cancel(char const* why) {
    Stop(why);
}

void SetSystem(std::string const& systemName) {
    if (systemName != gSystem) {
        gSystem = systemName;
        log::Info("calibration: headset system \"{}\"", systemName);
        UpdateKey();
    }
}

void SetProfile(std::string const& interactionProfile) {
    if (interactionProfile != gProfile) {
        gProfile = interactionProfile;
        log::Info("calibration: controllers' interaction profile {}", interactionProfile.empty() ? "(none yet)" : interactionProfile);
        UpdateKey();
    }
}

void NoteControllers(vr::controllers::State const& state) {
    gControllers = state;
}

vr::controllers::State Hidden(vr::controllers::State const& state) {
    vr::controllers::State hidden;
    hidden.sequence = state.sequence;
    hidden.timeMs = state.timeMs;
    hidden.active = false;
    return hidden;
}

void Recentered() {
    if (gRunning.load()) {
        gRun.reanchor = true;
    }
    gPrompt.shown = false;  // placed again in front of the head
}

unsigned Layers(Frame const& frame, XrCompositionLayerQuad const** out, unsigned capacity) {
    if (frame.session != gSession) {
        ForgetSession(frame.session);
    }
    std::uint64_t const now = Now();
    float const dt = gLastMs == 0 ? 1.0f / 72.0f : std::clamp(static_cast<float>(now - gLastMs) / 1000.0f, 0.0f, 0.25f);
    gLastMs = now;
    UpdateKey();
    if (frame.session == XR_NULL_HANDLE || frame.context == nullptr || frame.device == nullptr || out == nullptr) {
        return 0;
    }
    if (!gRunning.load()) {
        gPaused.store(false);
        return PromptLayers(frame, out, capacity, dt);
    }
    gPromptPointed.store(false);
    bool const paused = frame.menuOpen || !frame.worldFrame || !frame.headValid;
    if (paused != gPaused.load()) {
        log::Info("calibration: {}", paused ? "paused (Halcyon's menu, or no head-tracked world)" : "resumed");
    }
    gPaused.store(paused);
    if (paused) {
        return 0;
    }
    XrPosef const& head = frame.head;
    if (!gRun.anchored || gRun.reanchor) {
        // At the start: in front of the head (step 1 refines it). After a recenter: again in front of the head. The
        // aims taken so far stay good (each is consistent in itself); a body step starts again, and without a floor
        // the standing height (in the old space) is lost, so the body starts over at step 1.
        gRun.anchor = {head.position, cal::HeadingOf(head.orientation)};
        gRun.anchored = true;
        gRun.stepAnchor = {head.position, gRun.anchor.yaw};
        if (gRun.reanchor) {
            gRun.reanchor = false;
            bool const body = gRun.step == Step::Stand || gRun.step == Step::TPose || gRun.step == Step::Forward || gRun.step == Step::Crouch;
            if (body && gRun.haveStand && !gRun.standEye && !gRun.seated) {
                gRun.haveStand = false;
                log::Info("calibration: recentered: laid out again in front of the head; no floor, so the body starts over");
                Enter(Step::Stand, head);
            } else {
                log::Info("calibration: recentered: laid out again in front of the head");
                if (body) {
                    Enter(gRun.step, head);
                }
            }
        }
    }

    // B: back a step (the hint on the panel). Both sticks held cancels (HalcyonBridge's chord).
    bool const b = gControllers.active && gControllers.right.secondary;
    if (b && !gBack && gRun.step != Step::Saved) {
        Back(head);
    }
    gBack = b;

    // The step.
    switch (gRun.step) {
    case Step::Stand:
    case Step::TPose:
    case Step::Forward:
    case Step::Crouch: StepBody(head, dt); break;
    case Step::PistolGrab: StepGrab(false, head); break;
    case Step::PistolAim: StepAim(false, head, frame.eyes, dt); break;
    case Step::RifleGrab: StepGrab(true, head); break;
    case Step::RifleAim: StepAim(true, head, frame.eyes, dt); break;
    case Step::Check: break;
    case Step::Saved:
        if (now - gRun.savedAt >= kSavedMs) {
            Stop("saved");
            return 0;
        }
        break;
    }
    if (!gRunning.load()) {
        return 0;
    }

    if (!EnsureGpu(frame.device, frame.context)) {
        return 0;
    }
    Step step = gRun.step;
    bool const aiming = step == Step::PistolAim || step == Step::RifleAim || step == Step::Check;
    float const panelHeight = cal::kPanelWidth * static_cast<float>(draw::kPanelHeight) / static_cast<float>(draw::kPanelWidth);
    XrPosef const panelPose = cal::PanelPose(gRun.anchor, aiming);
    draw::PanelView view = PanelFor(step, now);
    int click = draw::kNoButton;
    Pointer const p = Point(panelPose, cal::kPanelWidth, panelHeight, view, click);
    view.pointer = p.on;
    view.pointerX = p.x;
    view.pointerY = p.y;
    view.hovered = p.hovered;
    if (click != draw::kNoButton) {
        Press(click, head);
        if (!gRunning.load()) {
            return 0;
        }
        view = PanelFor(gRun.step, now);  // the press may have changed the step
        step = gRun.step;
        view.pointer = p.on;
        view.pointerX = p.x;
        view.pointerY = p.y;
    }

    unsigned count = 0;
    auto const add = [&](XrCompositionLayerQuad const& quad) {
        if (count < capacity && count < gQuads.size()) {
            gQuads[count] = quad;
            out[count] = &gQuads[count];
            ++count;
        }
    };
    // The target board (aiming and checking), farthest first.
    if (gRun.step == Step::PistolAim || gRun.step == Step::RifleAim || gRun.step == Step::Check) {
        draw::BoardView board;
        board.current = gRun.step == Step::Check ? -1 : gRun.target;
        bool const aimingNow = gRun.step == Step::PistolAim || gRun.step == Step::RifleAim;
        for (int i = 0; i < cal::kTargets && aimingNow; ++i) {
            board.done[i] = AimsOf(gRun.step == Step::RifleAim).Has(i);
        }
        if (aimingNow) {
            bool const note = now < gRun.noteUntil && gRun.held <= 0.0f;
            board.hint = note ? gRun.boardNote : gRun.boardHint;
            board.hintWarn = note || gRun.boardHintWarn;
        }
        board.time = view.time;
        board.flash = view.flash;
        Render(frame.context, gGpu.board, dt, [&](ImDrawList* dl) { draw::DrawBoard(dl, gGpu.fonts, board); });
        if (Submit(frame.context, kBoardChain, gGpu.board)) {
            add(Quad(frame.appSpace, kBoardChain, cal::BoardPose(gRun.anchor), cal::kBoardSize, cal::kBoardSize));
        } else if (aimingNow && gChains[kBoardChain].failed && now >= gRun.noteUntil) {
            // No board: the aims can't be taken. Say so (Skip keeps the last calibration's aims, Save keeps them too).
            Say("The targets can't be shown (the headset's runtime has no room for another layer). Skip: your last aims are kept.", true);
        }
    }
    // A real stereo shape in the hand, without a sight picture during capture. Submit both eyes or neither;
    // leave a slot for the instruction panel. No weapon assets, engine writes or extra game-thread work.
    namespace weapon = vr::calibration_weapon;
    gRun.weaponVisible = false;
    if (auto const model = WeaponModel(step); model && count + 3 <= capacity && count + 3 <= gQuads.size()) {
        bool ready = gGpu.weapon.texture != nullptr || MakeCanvas(frame.device, weapon::kPixels, weapon::kPixels, gGpu.weapon);
        ready = ready && EnsureChain(kWeaponLeftChain, weapon::kPixels, weapon::kPixels) &&
            EnsureChain(kWeaponRightChain, weapon::kPixels, weapon::kPixels);
        XrCompositionLayerQuad eyes[2]{};
        for (int e = 0; e < 2 && ready; ++e) {
            XrPosef const eye{head.orientation, frame.eyes[e]};
            int const id = e == 0 ? kWeaponLeftChain : kWeaponRightChain;
            Render(frame.context, gGpu.weapon, dt, [&](ImDrawList* dl) { draw::DrawWeapon(dl, *model, eye); });
            ready = Submit(frame.context, id, gGpu.weapon);
            if (ready) {
                eyes[e] = Quad(frame.appSpace, id, weapon::CanvasPose(eye), 2 * weapon::kHalfSizeM, 2 * weapon::kHalfSizeM);
                eyes[e].eyeVisibility = e == 0 ? XR_EYE_VISIBILITY_LEFT : XR_EYE_VISIBILITY_RIGHT;
            }
        }
        if (ready) {
            add(eyes[0]);
            add(eyes[1]);
            gRun.weaponVisible = true;
        }
    }
    // Rifle orbs, plus a pistol fallback if its picture cannot be submitted (pistol capture waits until it can). A hand without
    // its orb shows a ring at its grab point instead: Shepard's hands don't follow the controllers while this runs, so
    // that ring is all there is to judge an orb's distance against (research/25 section 8). Constant sizes: a quad
    // that grows and shrinks reads as coming and going.
    // Anything in a hand closer than kNearEyes to the eyes (the right hand at the cheek, aiming the rifle) isn't drawn:
    // that close it would fill the view or need crossed eyes.
    auto const nearEyes = [&](XrVector3f const& at) { return Distance(at, head.position) < kNearEyes; };
    auto const orb = [&](bool held, XrVector3f const& at) {
        if (gRun.weaponVisible) return;
        if (held && nearEyes(at)) {
            return;
        }
        int const id = held ? kOrbHeldChain : kOrbActiveChain;
        if (EnsurePicture(frame.context, frame.device, id, draw::kOrbPixels, held ? &OrbHeld : &OrbActive)) {
            float const size = held ? cal::kHeldOrbSize : cal::kOrbSize;
            add(Quad(frame.appSpace, id, cal::Billboard(at, head.position), size, size));
        }
    };
    auto const marker = [&](int hand) {
        vr::controllers::Hand const& h = hand == 1 ? gControllers.right : gControllers.left;
        if (gControllers.active && h.gripValid && !nearEyes(GrabAt(hand)) &&
            EnsurePicture(frame.context, frame.device, kMarkerChain, draw::kMarkerPixels, &draw::HandMarkerPicture)) {
            add(Quad(frame.appSpace, kMarkerChain, cal::Billboard(GrabAt(hand), head.position), cal::kHandMarkerSize, cal::kHandMarkerSize));
        }
    };
    vr::controllers::Hand const& right = gControllers.right;
    vr::controllers::Hand const& left = gControllers.left;
    bool const grab = step == Step::PistolGrab || step == Step::RifleGrab;
    bool const rifleStep = step == Step::RifleGrab || step == Step::RifleAim;
    if (step == Step::PistolGrab || step == Step::PistolAim || rifleStep) {
        bool const rightIn = gRun.rightHeld && right.gripValid && gControllers.active;
        if (rightIn) {
            orb(true, GrabAt(1));
        } else {
            if (grab) {
                orb(false, cal::OrbRest(gRun.stepAnchor, rifleStep ? cal::Orb::RifleRear : cal::Orb::Pistol, Body()));
            }
            marker(1);
        }
        if (rifleStep) {
            bool const leftIn = gRun.leftHeld && left.gripValid && gControllers.active;
            if (leftIn) {
                orb(true, GrabAt(0));
            } else {
                if (grab) {
                    orb(false, cal::OrbRest(gRun.stepAnchor, cal::Orb::RifleFront, Body()));
                }
                marker(0);
            }
        } else if (grab) {
            marker(0);
        }
    }
    // The check: a red dot where the new sight line meets the board (rifle with both grips, pistol with the right).
    if (step == Step::Check && gControllers.active && right.gripValid) {
        bool const both = Squeezed(right, false) && Squeezed(left, false) && left.gripValid;
        cal::Stance const* stance = both && gRun.rifle.valid ? &gRun.rifle
            : Squeezed(right, false) && gRun.pistol.valid  ? &gRun.pistol
                                                           : nullptr;
        if (stance != nullptr && EnsurePicture(frame.context, frame.device, kDotChain, draw::kDotPixels, &draw::DotPicture)) {
            cal::Line const line = cal::SightLine(right.grip, *stance);
            XrPosef const board = cal::BoardPose(gRun.anchor);
            XrVector3f const at = cal::OnPlane(line, board.position, cal::AnchorForward(gRun.anchor), 0.5f, cal::kBoardDistance);
            add(Quad(frame.appSpace, kDotChain, cal::Billboard(at, head.position), cal::kDotSize, cal::kDotSize));
        }
    }
    // The panel, last: on top.
    Render(frame.context, gGpu.panel, dt, [&](ImDrawList* dl) { draw::DrawPanel(dl, gGpu.fonts, view); });
    if (Submit(frame.context, kPanelChain, gGpu.panel)) {
        add(Quad(frame.appSpace, kPanelChain, panelPose, cal::kPanelWidth, panelHeight));
    }

    // The menu tab's summary.
    {
        std::lock_guard lock(gStateMutex);
        gSummary.step = StepName(gRun.step);
    }
    return count;
}

unsigned ManualMarkerLayers(Frame const& frame, int selectedHand, XrCompositionLayerQuad const** out, unsigned capacity) {
    namespace w = vr::calibration_weapon;
    if (!gManualPreview.load() || gRunning.load() || !frame.worldFrame || !frame.headValid || frame.menuOpen ||
        !gControllers.active || Now() - gControllers.timeMs > 250 || capacity < 2 || out == nullptr ||
        frame.session == XR_NULL_HANDLE || frame.appSpace == XR_NULL_HANDLE || frame.context == nullptr || frame.device == nullptr) return 0;
    if (!gControllers.left.gripValid && !gControllers.right.gripValid) return 0;
    if (frame.session != gSession) ForgetSession(frame.session);
    if (!EnsureGpu(frame.device, frame.context)) return 0;
    if (!gGpu.weapon.texture && !MakeCanvas(frame.device, w::kPixels, w::kPixels, gGpu.weapon)) return 0;
    // The guided pistol and live manual editor are mutually exclusive, so reuse the stereo canvas/swapchains.
    if (!EnsureChain(kWeaponLeftChain, w::kPixels, w::kPixels) || !EnsureChain(kWeaponRightChain, w::kPixels, w::kPixels)) return 0;
    static std::array<XrCompositionLayerQuad, 2> quads;
    for (int e = 0; e < 2; ++e) {
        XrPosef const eye{frame.head.orientation, frame.eyes[e]};
        int const id = e == 0 ? kWeaponLeftChain : kWeaponRightChain;
        Render(frame.context, gGpu.weapon, 1.0f / 90.0f,
            [&](ImDrawList* dl) { draw::DrawControllerMarkers(dl, gControllers, selectedHand, eye); });
        if (!Submit(frame.context, id, gGpu.weapon)) return 0; // show both eyes or neither
        quads[e] = Quad(frame.appSpace, id, w::CanvasPose(eye), 2 * w::kHalfSizeM, 2 * w::kHalfSizeM);
        quads[e].eyeVisibility = e == 0 ? XR_EYE_VISIBILITY_LEFT : XR_EYE_VISIBILITY_RIGHT;
    }
    out[0] = &quads[0];
    out[1] = &quads[1];
    return 2;
}

std::string StatusJson() {
    namespace json = vr::test_request;
    std::string const anchor = std::format("{{\"eyes\": [{}, {}, {}], \"yawDeg\": {}}}", json::JsonNumber(gRun.anchor.eyes.x),
        json::JsonNumber(gRun.anchor.eyes.y), json::JsonNumber(gRun.anchor.eyes.z), json::JsonNumber(gRun.anchor.yaw * 57.29578f));
    auto const stance = [](cal::Stance const& s) {
        if (!s.valid) {
            return std::string("null");
        }
        return std::format("{{\"eye\": {}, \"spreadDeg\": {}, \"trim\": [{}], \"line\": [{}], \"eyeReliefM\": {}, \"hasLeft\": {}}}",
            s.eye, json::JsonNumber(s.spreadDeg), cal::FormatRotation(s.trim), cal::FormatVector(s.line), json::JsonNumber(s.eyeRelief),
            s.hasLeft ? "true" : "false");
    };
    return std::format("{{\"running\": {}, \"active\": {}, \"step\": {}, \"target\": {}, \"held\": {}, \"anchor\": {}, \"key\": {}, "
                       "\"pistolSamples\": {}, \"rifleSamples\": {}, \"pistol\": {}, \"rifle\": {}, \"rightHeld\": {}, \"leftHeld\": {}, "
                       "\"prompt\": {}, \"weaponVisible\": {}}}",
        gRunning.load() ? "true" : "false", Active() ? "true" : "false", json::JsonString(StepName(gRun.step)), gRun.target,
        json::JsonNumber(gRun.held), anchor, json::JsonString(gKey), gRun.pistolAims.Count(), gRun.rifleAims.Count(),
        stance(gRun.pistol), stance(gRun.rifle), gRun.rightHeld ? "true" : "false", gRun.leftHeld ? "true" : "false",
        gPrompt.shown ? "true" : "false", gRun.weaponVisible ? "true" : "false");
}

std::map<std::string, std::string> SharedSection(std::string const& section) {
    std::map<std::string, std::string> out;
    for (auto const& [key, value] : shared::Section(section)) {
        out.emplace(ini::Lower(key), value);
    }
    return out;
}

bool WriteShared(std::string const& section, std::string const& key, std::string const& value) {
    bool const ok = shared::Write({vr::calibration_file::Set(section, key, value)}, "a calibration value");
    if (ok && vr::calibration_file::SharedSection(section)) {
        gManualDirty = true;  // ManualAdjustments reads it again
    }
    return ok;
}

std::string const& ProfileKey() { return gKey; }
void InvalidateManualAdjustments() { gManualDirty = true; }
void SetManualPreviewActive(bool active) { gManualPreview.store(active); }

vr::manual_calibration::Settings ManualAdjustments() {
    namespace manual = vr::manual_calibration;
    static std::string key;
    static std::uint64_t nextRead = 0;
    static manual::Settings settings;
    auto const now = GetTickCount64();
    if (gManualDirty || key != gKey || now >= nextRead) {
        gManualDirty = false;
        key = gKey;
        nextRead = now + 250;
        settings = {};
        if (!key.empty()) {
            auto const section = manual::Section(key);
            for (std::size_t i = 0; i < manual::kFields.size(); ++i) {
                auto const& f = manual::kFields[i];
                if (auto const n = ini::Number(ReadIni(section, f.ini))) {
                    settings.values[i] = manual::Bounded(static_cast<float>(*n), f.limit);
                }
            }
        }
    }
    return settings;
}

Summary GetSummary() {
    Summary s;
    s.running = gRunning.load();
    {
        std::lock_guard lock(gStateMutex);
        s.step = gSummary.step;
    }
    s.device = gLabel;
    s.key = gKey;
    s.calibrated = gKeyCalibrated;
    if (!gKey.empty()) {
        s.seated = cal::ParsePosition(ReadIni(Section(gKey), "position")) == cal::PlayPosition::Seated;
        s.when = ReadIni(Section(gKey), "time");
        if (s.calibrated) {
            std::string const eye = ReadIni(Section(gKey), "eye");
            std::string const pistol = ReadIni(Section(gKey), "pistolSpreadDeg");
            std::string const rifle = ReadIni(Section(gKey), "rifleSpreadDeg");
            std::string const stand = ReadIni(Section(gKey), "standEyeM");
            std::string const crouch = ReadIni(Section(gKey), "crouchEyeM");
            s.results = std::format("{} eye; pistol {}; rifle {}; eyes {} m, crouched {} m", eye.empty() ? "?" : eye,
                pistol.empty() ? "skipped" : pistol + " deg", rifle.empty() ? "skipped" : rifle + " deg", stand.empty() ? "?" : stand,
                crouch.empty() ? "?" : crouch);
            s.eye = eye;
            s.pistolSpreadDeg = pistol;
            s.rifleSpreadDeg = rifle;
            s.standEyeM = stand;
            s.crouchEyeM = crouch;
            s.pistolTrim = ReadIni(Section(gKey), "pistolTrim");
        }
    }
    return s;
}

} // namespace mevr::host::calibration
