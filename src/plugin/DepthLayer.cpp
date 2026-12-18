// SPDX-License-Identifier: MIT
// Per-eye depth with the world's projection layer: the shared host module (plugin/DepthLayer.hpp, core/vr/DepthLayer,
// research/78 for ME1, research/80 for the sequels). Settings, the gate, the depth swapchain, the resample pass, the depth
// infos chained on the projection views, logs, status and snapshots; where each eye render's depth is copied is the game's
// capture (plugin/DepthCapture.hpp: plugin/DepthCaptureLe1.cpp, plugin/DepthCaptureSequel.cpp).
//
// Render thread throughout: the taps run inside the frame's eye renders (FSceneRenderer::Render), the submit inside the
// host's Present callback; the game's D3D11 device is single-threaded and both run on its rendering thread. That thread
// changes (UE3 restarts it around a level load): core::ThreadFollow follows the Present's, drops the captures when it moves,
// and only a tap of a frame on another thread than its Present stands that frame down (research/78 section 6.2).

#include "plugin/DepthLayer.hpp"

#include "core/Log.hpp"
#include "core/PngFile.hpp"
#include "core/d3d11/VideoMemory.hpp"
#include "core/vr/DepthLayer.hpp"
#include "core/vr/ImageConvert.hpp"
#include "core/vr/SettingsFile.hpp"
#include "core/vr/Upscale.hpp"
#include "core/Ini.hpp"
#include "halcyon/MevrSeams.h"
#include "plugin/DepthCapture.hpp"
#include "plugin/MipBias.hpp"
#include "plugin/TemporalGuides.hpp"
#if defined(MEVR_STEREO_NGX)
#include "core/d3d11/StereoDlss.hpp"
#include "engine/SettingsFile.hpp"
#include "plugin/StereoWalkCapture.hpp"
#endif
#include "plugin/MetricStereo.hpp"
#include "plugin/Renderer.hpp"
#include "plugin/Swapchains.hpp"
#include "plugin/TestLoop.hpp"
#include "plugin/RenderLevers.hpp"
#include "plugin/Vfx.hpp"
#if defined(MEVR_WITH_HALCYON_LE2)
#include "plugin/SkycarControls.hpp"
#endif
#if defined(MEVR_WITH_MAIN_MENU)
#include "plugin/MainMenu.hpp"
#endif

#include <Windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#ifndef XR_USE_PLATFORM_WIN32
#define XR_USE_PLATFORM_WIN32
#endif
#ifndef XR_USE_GRAPHICS_API_D3D11
#define XR_USE_GRAPHICS_API_D3D11
#endif
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <format>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace mevr::host::depth_layer {
namespace {

using Microsoft::WRL::ComPtr;

constexpr char const* kExtension = "XR_KHR_composition_layer_depth";
constexpr std::uint64_t kLogEveryMs = 10000;

Settings gSettings;
TemporalGuides gTemporal[2];
bool gGuidesDrawn = false;
std::mutex gStatusMutex;
#if defined(MEVR_STEREO_NGX)
int gDlssMode = 0;
dlss::Quality gSrQuality = dlss::Quality::Quality;
// research/78 "Exhausting DLSS": [Stereo] dlssSrPreset (the NGX render preset, 0 the driver's), dlssSrSharpness (RCAS after
// DLSS, 0 off, 0-1 as [Upscale] sharpness) and dlssMipBias (added to the game's texture samplers' mip bias while DLSS runs;
// "auto" NVIDIA's log2(render / output) - 1). Read again every second, so a measurement switches them in one launch. The
// defaults, RCAS 0.5 and "auto", are the owner's (2026-12-09): Quality with both kept DLAA's detail and fitted 90 Hz.
unsigned gSrPreset = 0;
float gSrSharpenScale = 0.f;
std::uint64_t gSrTuneReadMs = 0;
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
unsigned gDlssBaseWidth{}, gDlssBaseHeight{};
#endif
StereoWalkCapture gWalkCapture;
bool gWalkFullView{};
std::filesystem::path gWalkFolder;
bool gSrTiming = false;
bool gDlssFailed = false;
bool gWarmupTried = false;
std::unique_ptr<dlss::Stereo> gSr;
dlss::Grid gSrGrid{};
ID3D11Device* gSrDevice = nullptr;
void* gSrSession = nullptr;
std::array<GuideSample, 2> gEarlyGuides{};
std::uint64_t gLastSrPair = 0;
std::uint64_t gLastSrSubmit = 0;
std::array<std::uint64_t, 2> gLastSrEye{};   // ME2's alternate frame warping: each eye's last reconstructed frame
unsigned gAfwSrEyes = 0;                      // eyes reconstructed for the warp this session
std::uint64_t gAfwSrSubmit = 0;               // the frame (gFrames) of the warp's last reconstructed eye
struct SrTimer {
    ComPtr<ID3D11Query> disjoint;
    std::array<ComPtr<ID3D11Query>, 4> stamp;
    unsigned mask{};
    bool pending{};
    bool oneEye{};   // AFW's one reconstructed eye
};
std::array<SrTimer, 4> gSrTimers{};
SrTimer* gActiveTimer{};
unsigned gSrTicks{}, gSrSamples{};
std::array<double, 3> gSrMs{};
bool gSrTimingOneEye = false;   // the timer running now times AFW's one reconstructed eye (research/78 "AFW with DLSS")
unsigned gSrOneEyeSamples = 0;  // of the 32 in a timing line

bool SrColour(DXGI_FORMAT format) {
    return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_TYPELESS ||
           format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_TYPELESS ||
           format == DXGI_FORMAT_R10G10B10A2_UNORM;
}

void TuneSr() {
    std::uint64_t const now = GetTickCount64();
    if (now < gSrTuneReadMs) return;
    gSrTuneReadMs = now + 1000;
    std::wstring const& path = mevr::host::SettingsPath();
    if (path.empty()) return;
    static std::uint64_t lastTuneGen = 0;
    static unsigned lastTuneW = 0, lastTuneTargetW = 0;
    static bool lastTuneFovea = false;
    std::uint64_t const gen = vr::settings_file::Generation(std::filesystem::path(path));
    if (gen == lastTuneGen && gSrGrid.width == lastTuneW && gSrGrid.targetWidth == lastTuneTargetW &&
        gSrGrid.fixedFovea == lastTuneFovea) {
        return;
    }
    lastTuneGen = gen;
    lastTuneW = gSrGrid.width;
    lastTuneTargetW = gSrGrid.targetWidth;
    lastTuneFovea = gSrGrid.fixedFovea;
    auto number = [&](wchar_t const* key, wchar_t const* fallback) {
        wchar_t text[32]{};
        vr::settings_file::String(L"Stereo", key, fallback, text, 32, path.c_str());
        std::string narrow;
        for (wchar_t const* p = text; *p; ++p) narrow += static_cast<char>(*p < 128 ? *p : L'?');
        return std::pair{narrow, ini::Number(narrow)};
    };
    unsigned const preset = vr::settings_file::Int(L"Stereo", L"dlssSrPreset", 0, path.c_str());
    auto const [sharpText, sharp] = number(L"dlssSrSharpness", L"0.5");
    float const strength = sharp ? std::clamp(static_cast<float>(*sharp), 0.f, 1.f) : 0.f;
    // As [Upscale] sharpness: 1 RCAS at full strength, 0.5 one stop back, 0 none.
    float const scale = strength > 0.f ? std::exp2(-vr::upscale::RcasStops(strength)) : 0.f;
    auto const [biasText, bias] = number(L"dlssMipBias", L"auto");
    float mip = 0.f;
    // Not under fixed foveated DLSS: its periphery is not reconstructed, so sharper mips there would only shimmer.
    if (biasText == "auto" && !gSrGrid.fixedFovea && gSrGrid.width && gSrGrid.targetWidth)
        mip = std::log2(static_cast<float>(gSrGrid.width) / static_cast<float>(gSrGrid.targetWidth)) - 1.f;
    else if (bias)
        mip = std::clamp(static_cast<float>(*bias), -4.f, 0.f);
    if (preset != gSrPreset || scale != gSrSharpenScale || mip != ::mevr::host::mip_bias::Bias()) {
        log::Info("stereo DLSS: preset {}, RCAS {} (scale {:.3f}), texture mip bias {:.2f} ([Stereo] dlssSrPreset, "
                  "dlssSrSharpness, dlssMipBias)", preset ? std::format("{}", preset) : std::string("the driver's"),
                  sharpText, scale, mip);
    }
    gSrPreset = preset <= 15 ? preset : 0;
    gSrSharpenScale = scale;
    ::mevr::host::mip_bias::SetBias(mip);
    if (gSr) gSr->SetSharpening(scale);
}

void PrepareSr(ID3D11Device* device, void* session, dlss::Grid grid, char const* where) {
    TuneSr();
    grid.quality = gSrQuality;
    grid.preset = gSrPreset;
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    // Evaluate at the player's saved baseline, then fit the result to the XR swapchain in the eye copy.
    if (gDlssBaseWidth && gDlssBaseHeight && grid.quality != dlss::Quality::DLAA) {
        grid.targetWidth = gDlssBaseWidth;
        grid.targetHeight = gDlssBaseHeight;
    } else if (grid.quality == dlss::Quality::DLAA) {
        grid.targetWidth = grid.width;
        grid.targetHeight = grid.height;
    }
    unsigned const limit = MevrSeams::SequelEyeDimensionLimit();
    if (grid.width > limit || grid.height > limit)
        throw std::runtime_error("game render size exceeds the per-eye limit");
    MevrSeams::LimitSequelEyeSize(grid.targetWidth, grid.targetHeight);
#endif
    if (gSr && grid == gSrGrid && device == gSrDevice && session == gSrSession)
        return;
    gSr.reset();
    auto candidate = std::make_unique<dlss::Stereo>();
    auto dir = std::filesystem::path(host::SettingsPath()).parent_path();
    const auto started = GetTickCount64();
    auto const packaged = engine::AsiDir() / L"ngx";
    std::error_code ec;
    auto const runtime = std::filesystem::is_regular_file(packaged / L"nvngx_dlss.dll", ec) ? packaged : dir / L"ngx";
    candidate->Open(device, grid, runtime, dir / L"ngx-cache");
    auto rec = candidate->RecommendedInput();
    candidate->SetSharpening(gSrSharpenScale);
    gSr = std::move(candidate);
    gSrGrid = grid;
    gSrDevice = device;
    gSrSession = session;
    {
        std::lock_guard<std::mutex> lock(gStatusMutex);
        gLastSrPair = 0;
    }
    gLastSrEye = {};
    gAfwSrSubmit = 0;
    log::Info("stereo DLSS: mode {} {}x{} to {}x{} per eye, driver recommended model input {}x{}, {} setup {} ms",
              gDlssMode, grid.width, grid.height, grid.targetWidth, grid.targetHeight, rec[0], rec[1], where,
              GetTickCount64() - started);
}
#endif

void LoadSettings() {
    if (gSettings.loaded) {
        return;
    }
    gSettings.loaded = true;
    std::wstring const& path = mevr::host::SettingsPath();
    if (path.empty()) {
        return;
    }
    gSettings.on = vr::settings_file::Int(L"Stereo", L"submitDepth", 0, path.c_str()) != 0;
    gSettings.handToRuntime = gSettings.on;   // DLSS below turns `on`, never this (research/78)
    gSettings.motionSnapshot = vr::settings_file::Int(L"Stereo", L"motionSnapshot", 0, path.c_str()) != 0;
    gSettings.temporalGuides = vr::settings_file::Int(L"Stereo", L"temporalGuides", 0, path.c_str()) != 0;
    gSettings.temporalJitter = vr::settings_file::Int(L"Stereo", L"temporalJitter", 0, path.c_str()) != 0;
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    // The hybrid stereo (research/78): the sequels' renderers call its controller (plugin/AlternateEyeController).
    const auto afw = renderer::Capabilities().alternateEye
        ? vr::settings_file::Int(L"Stereo", L"alternateFrameWarp", 0, path.c_str()) : 0u;
    gSettings.alternateFrameWarp = afw >= 1 && afw <= 5 ? static_cast<int>(afw) : 0;  // 5: the moving hybrid (research/78)
    gSettings.alternateFrameWarpGuard = std::min(vr::settings_file::Int(L"Stereo", L"alternateFrameWarpGuard", 0, path.c_str()), 256u);
    gSettings.alternateFrameWarpDebug = vr::settings_file::Int(L"Stereo", L"alternateFrameWarpDebug", 0, path.c_str()) != 0;
    gSettings.alternateFrameWarpUnion = vr::settings_file::Int(L"Stereo", L"alternateFrameWarpUnion", 1, path.c_str()) != 0;
    gSettings.alternateFrameWarpEffects = vr::settings_file::Int(L"Stereo", L"alternateFrameWarpEffects", 1, path.c_str()) != 0;
    gSettings.alternateFrameWarpInEngine = vr::settings_file::Int(L"Stereo", L"alternateFrameWarpInEngine", 1, path.c_str()) != 0;
#endif
#if defined(MEVR_STEREO_NGX)
    // Without the DLSS plugin (MEVR Setup's DLSS option, since 0.5.5) a saved dlssSr is off: nothing below sizes for it.
    gDlssMode = dlss::Available() ? vr::settings_file::Int(L"Stereo", L"dlssSr", 0, path.c_str()) : 0;
    const auto walkCapture = vr::settings_file::Int(L"Stereo", L"dlssSrWalkCapture", 0, path.c_str());
    gWalkFullView = walkCapture == 2;
    if (walkCapture)
        gWalkFolder = std::filesystem::path(path).parent_path() / L"sr-walk" / std::to_wstring(GetCurrentProcessId());
    const auto quality = vr::settings_file::Int(L"Stereo", L"dlssSrQuality", 0, path.c_str());
    if (quality >= 0 && quality <= static_cast<int>(dlss::Quality::UltraQuality))
        gSrQuality = static_cast<dlss::Quality>(quality);
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    gDlssBaseWidth = vr::settings_file::Int(L"Stereo", L"dlssBaseWidth", 0, path.c_str());
    gDlssBaseHeight = vr::settings_file::Int(L"Stereo", L"dlssBaseHeight", 0, path.c_str());
#endif
    gSrTiming = vr::settings_file::Int(L"Stereo", L"dlssSrTiming", 0, path.c_str()) != 0;
    if (gDlssMode == 1 || gDlssMode == 2) {
        gSettings.dlssDrivesGuides = !gSettings.on && !gSettings.temporalJitter;   // research/78 "AFW with DLSS"
        gSettings.on = gSettings.temporalGuides = gSettings.temporalJitter = true;
    } else {
        gDlssMode = 0;
    }
#endif
    gSettings.infiniteM = static_cast<double>(vr::settings_file::Int(L"Stereo", L"depthInfiniteM", 10000, path.c_str()));
    wchar_t text[32]{};
    vr::settings_file::String(L"Stereo", L"depthSource", L"auto", text, 32, path.c_str());
    std::wstring const s(text);
    gSettings.source = s == L"final" ? core::Source::FinalOnly : s == L"world" ? core::Source::WorldOnly : core::Source::Compose;
    gSettings.worldClear = std::clamp(static_cast<int>(vr::settings_file::Int(L"Stereo", L"depthWorldClear", 2, path.c_str())), 1, 16);
    wchar_t world[32]{};
    vr::settings_file::String(L"Stereo", L"depthWorld", L"foreground", world, 32, path.c_str());
    gSettings.worldAtForeground = std::wstring(world) != L"clear";
    gSettings.depthCensus = vr::settings_file::Int(L"Debug", L"depthCensus", 0, path.c_str()) != 0;
    if (gSettings.on && !gSettings.handToRuntime) {
        log::Info("depth layer: DLSS Super Resolution captures the eyes' depth for its guides; none is handed to the runtime "
                  "([Stereo] submitDepth = 0; research/78 \"Broken on Quest 3 through Virtual Desktop\")");
    } else if (gSettings.on) {
        log::Info("depth layer: [Stereo] submitDepth = 1 (a development spike, research/78): the world copied {}, depth source {}, "
                  "an infinite plane submitted as {}",
            gSettings.worldAtForeground ? std::string(capture::kWorldAtForeground)
                                        : std::format("before the scene depth's clear {}", gSettings.worldClear),
            gSettings.source == core::Source::FinalOnly ? "the render's end" : gSettings.source == core::Source::WorldOnly
                                                                                   ? "the world's before the foreground"
                                                                                   : "composed (the foreground over the world)",
            gSettings.infiniteM > 0.0 ? std::format("{:.0f} m", gSettings.infiniteM) : std::string("+infinity"));
    }
}

bool gInstanceHas = false;
bool gFaulted = false;              // an exception in a tap or the submit: off for the session
char const* gFaultWhere = nullptr;  // where (logged once, by the submit)
bool gFaultLogged = false;
core::ThreadFollow gThreads;        // the Present's thread, followed (never pinned)
bool gMismatchLogged = false;
// The gate for the next frame's taps (core::MayCapture of the last submit's facts): nothing is copied on a frame that
// can't carry depth (the front end, flat panels, the cinema screen, menus).
bool gMayCapture = false;
bool gLastGameplay = false;          // the last frame was on foot with the world layer (its clear sequence is logged)

Limited gVerdictLog, gSourceLog, gThreadLog, gChainLog;

// The sample (census) frames: the first three gameplay frames that may carry depth, then one a 10 s window, and a
// snapshot's frame (research/78 section 3.2): the capture counts their depth targets, the submit samples their depth values.
bool gCensus = false;                 // this frame's draws are counted per depth target
bool gCensusDue = false;              // once a 10 s window
int gCensusLogged = 0;                // gameplay census frames logged (the first three)
std::string gCensusLabel;
UINT gExpectW = 0, gExpectH = 0;    // the colour source's size, from the last submit (the scene depth's)
std::uint64_t gFrames = 0;
std::uint64_t gMotionEpoch = GetTickCount64();
core::SourceChoice gLastChoice[2];
bool gHaveChoice = false;
std::uint64_t gCopies = 0, gCopyBytes = 0;

} // namespace

Settings const& CurrentSettings() {
    return gSettings;
}
bool MayCaptureNow() {
    return gMayCapture;
}
bool LastFrameGameplay() {
    return gLastGameplay;
}
bool TapThread() {
    return gThreads.Tap(GetCurrentThreadId());
}
bool Faulted() {
    return gFaulted;
}
void NoteFault(char const* where) {
    gFaulted = true;
    gFaultWhere = where;
}
void ExpectedSize(UINT* width, UINT* height) {
    *width = gExpectW;
    *height = gExpectH;
}
bool SampleFrame() {
    return gCensus;
}
std::string const& SampleLabel() {
    return gCensusLabel;
}
bool Allow(Limited& l, int max) {
    if (l.logged < max) {
        ++l.logged;
        return true;
    }
    ++l.quiet;
    return false;
}

Family FamilyOf(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
        return {DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_R24_UNORM_X8_TYPELESS};
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R32_FLOAT:
        return {DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_FLOAT};
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
        return {DXGI_FORMAT_R32G8X24_TYPELESS, DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS};
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_UNORM:
        return {DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_R16_UNORM};
    default:
        return {};
    }
}

namespace {

bool EnsureCopy(ID3D11Device* device, Copy& c, D3D11_TEXTURE2D_DESC const& source) {
    Family const family = FamilyOf(source.Format);
    if (family.copy == DXGI_FORMAT_UNKNOWN || source.SampleDesc.Count != 1 || source.ArraySize != 1) {
        return false;
    }
    if (c.texture != nullptr && c.desc.Width == source.Width && c.desc.Height == source.Height && c.desc.Format == family.copy) {
        return true;
    }
    c = {};
    D3D11_TEXTURE2D_DESC d{};
    d.Width = source.Width;
    d.Height = source.Height;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = family.copy;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&d, nullptr, &c.texture))) {
        mevr::d3d11::video_memory::Failed(device, std::format("depth layer: depth copy {}x{}", d.Width, d.Height));
        c = {};
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC v{};
    v.Format = family.view;
    v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    v.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateShaderResourceView(c.texture.Get(), &v, &c.view))) {
        c = {};
        return false;
    }
    c.desc = d;
    return true;
}

// The copies' GPU time (run 4: four 22 MB copies a frame): a disjoint query per frame around timestamp pairs, a 4-deep
// ring read when ready (ReadCopyTimings, the submit).
struct CopyTiming {
    ComPtr<ID3D11Query> disjoint;
    ComPtr<ID3D11Query> stamps[8];
    int used = 0;
    bool open = false, pending = false;
};
std::array<CopyTiming, 4> gCopyTimings;
unsigned gCopyTimingNext = 0;
bool gCopyTimingTried = false;
double gCopyMsSum = 0.0;
unsigned gCopyMsFrames = 0;

CopyTiming* CopyTimingSlot(ID3D11Device* device, ID3D11DeviceContext* context) {
    if (!gCopyTimingTried) {
        gCopyTimingTried = true;
        for (CopyTiming& t : gCopyTimings) {
            D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
            D3D11_QUERY_DESC s{D3D11_QUERY_TIMESTAMP, 0};
            bool ok = SUCCEEDED(device->CreateQuery(&q, &t.disjoint));
            for (auto& stamp : t.stamps) {
                ok = ok && SUCCEEDED(device->CreateQuery(&s, &stamp));
            }
            if (!ok) {
                t = {};
            }
        }
    }
    CopyTiming& t = gCopyTimings[gCopyTimingNext % gCopyTimings.size()];
    if (t.disjoint == nullptr || t.pending || (!t.open && t.used != 0) || t.used + 2 > 8) {
        return nullptr;
    }
    if (!t.open) {
        context->Begin(t.disjoint.Get());
        t.open = true;
    }
    return &t;
}

} // namespace

bool CopyInto(ID3D11DeviceContext* context, Copy& c, ID3D11Resource* source, D3D11_TEXTURE2D_DESC const& desc) {
    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    if (device == nullptr || !EnsureCopy(device.Get(), c, desc)) {
        return false;
    }
    CopyTiming* const timing = CopyTimingSlot(device.Get(), context);
    if (timing != nullptr) {
        context->End(timing->stamps[timing->used++].Get());
    }
    context->CopyResource(c.texture.Get(), source);
    if (timing != nullptr) {
        context->End(timing->stamps[timing->used++].Get());
    }
    ++gCopies;
    gCopyBytes += static_cast<std::uint64_t>(desc.Width) * desc.Height * 4u;
    return true;
}

namespace {

// The submit: close this frame's copy timing and read the ready ones.
void ReadCopyTimings(ID3D11DeviceContext* context) {
    CopyTiming& current = gCopyTimings[gCopyTimingNext % gCopyTimings.size()];
    if (current.open) {
        context->End(current.disjoint.Get());
        current.open = false;
        current.pending = true;
        ++gCopyTimingNext;
    }
    for (CopyTiming& t : gCopyTimings) {
        if (!t.pending) {
            continue;
        }
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
        if (context->GetData(t.disjoint.Get(), &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
            continue;
        }
        bool ready = true;
        double ms = 0.0;
        for (int i = 0; i + 1 < t.used && ready; i += 2) {
            UINT64 b = 0, e = 0;
            ready = context->GetData(t.stamps[i].Get(), &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
                    context->GetData(t.stamps[i + 1].Get(), &e, sizeof(e), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
            if (ready && e >= b && dj.Frequency != 0) {
                ms += static_cast<double>(e - b) * 1000.0 / static_cast<double>(dj.Frequency);
            }
        }
        if (!ready) {
            continue;
        }
        if (!dj.Disjoint) {
            gCopyMsSum += ms;
            ++gCopyMsFrames;
        }
        t.pending = false;
        t.used = 0;
    }
}

// ---- The depth swapchain -----------------------------------------------------------------------------------------
enum class Layout { Array, Wide };
struct Chain {
    XrSession session = XR_NULL_HANDLE;
    XrSwapchain handle = XR_NULL_HANDLE;
    std::vector<ID3D11Texture2D*> images;
    std::unordered_map<ID3D11Texture2D*, std::array<ComPtr<ID3D11DepthStencilView>, 2>> views;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    Layout layout = Layout::Array;
    bool wideTried = false;
    std::uint32_t width = 0, height = 0;
    std::uint64_t failedMs = 0;
    std::string formats;   // what the runtime offers (logged once)
    bool noFormat = false; // none we write: no depth for the session (logged once)
};
Chain gChain;

void LetGo() {
    if (gChain.handle != XR_NULL_HANDLE) {
        swapchains::Destroy(gChain.handle);
    }
    gChain.handle = XR_NULL_HANDLE;
    gChain.images.clear();
    gChain.views.clear();
}

DXGI_FORMAT ChooseFormat(XrSession session) {
    std::uint32_t count = 0;
    if (XR_FAILED(xrEnumerateSwapchainFormats(session, 0, &count, nullptr)) || count == 0) {
        return DXGI_FORMAT_UNKNOWN;
    }
    std::vector<std::int64_t> list(count);
    if (XR_FAILED(xrEnumerateSwapchainFormats(session, count, &count, list.data()))) {
        return DXGI_FORMAT_UNKNOWN;
    }
    if (gChain.formats.empty()) {
        for (std::int64_t f : list) {
            gChain.formats += std::format("{}{}", gChain.formats.empty() ? "" : " ", f);
        }
    }
    DXGI_FORMAT const preferred[] = {DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_D24_UNORM_S8_UINT, DXGI_FORMAT_D32_FLOAT_S8X24_UINT,
        DXGI_FORMAT_D16_UNORM};
    for (DXGI_FORMAT want : preferred) {
        if (std::find(list.begin(), list.end(), static_cast<std::int64_t>(want)) != list.end()) {
            return want;
        }
    }
    return DXGI_FORMAT_UNKNOWN;
}

bool EnsureChain(XrSession session, std::uint32_t width, std::uint32_t height) {
    if (gChain.session != session) {
        if (gChain.handle != XR_NULL_HANDLE) {
            swapchains::Forget(gChain.handle);   // it went with the old session
        }
        gChain = Chain{};
        gChain.session = session;
        ++gMotionEpoch;
    }
    if (gChain.handle != XR_NULL_HANDLE && gChain.width == width && gChain.height == height) {
        return true;
    }
    if (gChain.handle != XR_NULL_HANDLE) {
        LetGo();   // the eyes changed size
    }
    if (gChain.noFormat || (gChain.failedMs != 0 && !swapchains::RetryDue(gChain.failedMs))) {
        return false;
    }
    if (gChain.format == DXGI_FORMAT_UNKNOWN) {
        gChain.format = ChooseFormat(session);
        if (gChain.format == DXGI_FORMAT_UNKNOWN) {
            gChain.failedMs = GetTickCount64();
            gChain.noFormat = true;
            log::Warn("depth layer: the runtime offers no depth format we write (D32, D24S8, D32S8, D16); it offers: {}",
                gChain.formats.empty() ? std::string("none") : gChain.formats);
            return false;
        }
        log::Info("depth layer: swapchain format {} (the runtime offers {})", static_cast<int>(gChain.format), gChain.formats);
    }
    for (int attempt = 0; attempt < 2; ++attempt) {
        XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        info.usageFlags = XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        info.format = gChain.format;
        info.sampleCount = 1;
        info.faceCount = 1;
        info.mipCount = 1;
        bool const wide = gChain.layout == Layout::Wide;
        info.width = wide ? width * 2 : width;
        info.height = height;
        info.arraySize = wide ? 1 : 2;
        XrResult const r = swapchains::Create(session, info, "depth", [] { LetGo(); }, gChain.handle, gChain.images);
        if (XR_SUCCEEDED(r)) {
            gChain.width = width;
            gChain.height = height;
            gChain.failedMs = 0;
            if (Allow(gChainLog, 4)) {
                log::Info("depth layer: depth swapchain made: {} {}x{}, {}", wide ? "one image, the eyes side by side" : "two array slices",
                    info.width, info.height, static_cast<int>(gChain.format));
            }
            return true;
        }
        gChain.failedMs = GetTickCount64();
        if (r == XR_ERROR_LIMIT_REACHED || wide || gChain.wideTried) {
            return false;   // the budget frees room and Create says so; a wide one refused too: wait for the retry
        }
        gChain.wideTried = true;
        gChain.layout = Layout::Wide;
        log::Warn("depth layer: a two-slice depth swapchain was refused (XrResult {}); trying one double-wide image",
            static_cast<int>(r));
    }
    return false;
}

ID3D11DepthStencilView* ViewOf(ID3D11Device* device, ID3D11Texture2D* image, int eye) {
    auto& slot = gChain.views[image];
    int const index = gChain.layout == Layout::Wide ? 0 : eye;
    if (slot[index] == nullptr) {
        D3D11_DEPTH_STENCIL_VIEW_DESC d{};
        d.Format = gChain.format;
        if (gChain.layout == Layout::Wide) {
            d.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        } else {
            d.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
            d.Texture2DArray.FirstArraySlice = static_cast<UINT>(eye);
            d.Texture2DArray.ArraySize = 1;
        }
        if (FAILED(device->CreateDepthStencilView(image, &d, &slot[index]))) {
            slot[index] = nullptr;
        }
    }
    return slot[index].Get();
}

// ---- The resample pass ------------------------------------------------------------------------------------------
struct Pipeline {
    bool tried = false;
    bool ready = false;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11Buffer> constants;
    // GPU time of the pass: a ring of disjoint + two timestamps, read when ready.
    struct Timing {
        ComPtr<ID3D11Query> disjoint, begin, end, guideEnd;
        bool pending = false, measuredGuides = false;
    };
    std::array<Timing, 4> timings;
    unsigned next = 0;
};
Pipeline gPipe;

bool EnsurePipeline(ID3D11Device* device) {
    if (gPipe.tried) {
        return gPipe.ready;
    }
    gPipe.tried = true;
    char const* const source = core::ResampleShader();
    ComPtr<ID3DBlob> vs, ps, errors;
    if (FAILED(D3DCompile(source, std::strlen(source), "mevr-depth-layer", nullptr, nullptr, "VSMain", "vs_5_0", 0, 0, &vs, &errors)) ||
        FAILED(D3DCompile(source, std::strlen(source), "mevr-depth-layer", nullptr, nullptr, "PSMain", "ps_5_0", 0, 0, &ps, &errors))) {
        log::Error("depth layer: the resample shader didn't compile: {}",
            errors != nullptr ? std::string(static_cast<char const*>(errors->GetBufferPointer()), errors->GetBufferSize()) : "?");
        return false;
    }
    D3D11_DEPTH_STENCIL_DESC ds{};
    ds.DepthEnable = TRUE;
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    ds.DepthFunc = D3D11_COMPARISON_ALWAYS;
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE;
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(core::ResampleConstants);
    cb.Usage = D3D11_USAGE_DEFAULT;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &gPipe.vs)) ||
        FAILED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &gPipe.ps)) ||
        FAILED(device->CreateDepthStencilState(&ds, &gPipe.depth)) || FAILED(device->CreateRasterizerState(&rs, &gPipe.raster)) ||
        FAILED(device->CreateBuffer(&cb, nullptr, &gPipe.constants))) {
        log::Error("depth layer: the resample pass's objects couldn't be made");
        return false;
    }
    for (auto& t : gPipe.timings) {
        D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        D3D11_QUERY_DESC s{D3D11_QUERY_TIMESTAMP, 0};
        if (FAILED(device->CreateQuery(&q, &t.disjoint)) || FAILED(device->CreateQuery(&s, &t.begin)) ||
            FAILED(device->CreateQuery(&s, &t.end))) {
            t = {};
        } else if (gSettings.temporalGuides) {
            device->CreateQuery(&s, &t.guideEnd);
        }
    }
    gPipe.ready = true;
    return true;
}

// What the pass changes, put back after it.
struct SavedState {
    ID3D11DeviceContext* c = nullptr;
    ComPtr<ID3D11RenderTargetView> rtv[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
    ComPtr<ID3D11DepthStencilView> dsv;
    ComPtr<ID3D11DepthStencilState> depth;
    UINT stencilRef = 0;
    ComPtr<ID3D11BlendState> blend;
    float blendFactor[4] = {};
    UINT sampleMask = 0xFFFFFFFFu;
    ComPtr<ID3D11RasterizerState> raster;
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    UINT viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11GeometryShader> gs;
    ComPtr<ID3D11HullShader> hs;
    ComPtr<ID3D11DomainShader> ds;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11ShaderResourceView> srv[4];
    UINT srvCount = gSettings.temporalGuides ? 4 : 2;
    ComPtr<ID3D11Buffer> cb;
    explicit SavedState(ID3D11DeviceContext* context) : c(context) {
        ID3D11RenderTargetView* r[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
        c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, r, &dsv);
        for (int i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i) {
            rtv[i].Attach(r[i]);
        }
        c->OMGetDepthStencilState(&depth, &stencilRef);
        c->OMGetBlendState(&blend, blendFactor, &sampleMask);
        c->RSGetState(&raster);
        c->RSGetViewports(&viewportCount, viewports);
        c->IAGetPrimitiveTopology(&topology);
        c->IAGetInputLayout(&layout);
        c->VSGetShader(&vs, nullptr, nullptr);
        c->GSGetShader(&gs, nullptr, nullptr);
        c->HSGetShader(&hs, nullptr, nullptr);
        c->DSGetShader(&ds, nullptr, nullptr);
        c->PSGetShader(&ps, nullptr, nullptr);
        ID3D11ShaderResourceView* s[4]{};
        c->PSGetShaderResources(0, srvCount, s);
        for (UINT i = 0; i < srvCount; ++i) srv[i].Attach(s[i]);
        c->PSGetConstantBuffers(0, 1, &cb);
        c->GSSetShader(nullptr, nullptr, 0);
        c->HSSetShader(nullptr, nullptr, 0);
        c->DSSetShader(nullptr, nullptr, 0);
    }
    ~SavedState() {
        ID3D11RenderTargetView* r[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
        for (int i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i) {
            r[i] = rtv[i].Get();
        }
        c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, r, dsv.Get());
        c->OMSetDepthStencilState(depth.Get(), stencilRef);
        c->OMSetBlendState(blend.Get(), blendFactor, sampleMask);
        c->RSSetState(raster.Get());
        c->RSSetViewports(viewportCount, viewports);
        c->IASetPrimitiveTopology(topology);
        c->IASetInputLayout(layout.Get());
        c->VSSetShader(vs.Get(), nullptr, 0);
        c->GSSetShader(gs.Get(), nullptr, 0);
        c->HSSetShader(hs.Get(), nullptr, 0);
        c->DSSetShader(ds.Get(), nullptr, 0);
        c->PSSetShader(ps.Get(), nullptr, 0);
        ID3D11ShaderResourceView* s[4] = {srv[0].Get(), srv[1].Get(), srv[2].Get(), srv[3].Get()};
        c->PSSetShaderResources(0, srvCount, s);
        ID3D11Buffer* b = cb.Get();
        c->PSSetConstantBuffers(0, 1, &b);
    }
};

double gGpuMsSum = 0.0;
unsigned gGpuSamples = 0;
double gGuideMsSum = 0;
unsigned gGuideSamples = 0;

void ReadTimings(ID3D11DeviceContext* c) {
    for (auto& t : gPipe.timings) {
        if (!t.pending || t.disjoint == nullptr) {
            continue;
        }
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
        UINT64 b = 0, e = 0, guideEnd = 0;
        if (c->GetData(t.disjoint.Get(), &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            c->GetData(t.begin.Get(), &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            c->GetData(t.end.Get(), &e, sizeof(e), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            (t.measuredGuides && c->GetData(t.guideEnd.Get(), &guideEnd, sizeof(guideEnd), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)) {
            continue;
        }
        t.pending = false;
        if (!dj.Disjoint && dj.Frequency != 0 && e >= b) {
            gGpuMsSum += static_cast<double>(e - b) * 1000.0 / static_cast<double>(dj.Frequency);
            ++gGpuSamples;
            if (t.measuredGuides && guideEnd >= e) {
                gGuideMsSum += static_cast<double>(guideEnd-e)*1000.0/static_cast<double>(dj.Frequency);
                ++gGuideSamples;
            }
        }
    }
}

// ---- Snapshots: the submitted depth and the colour it goes with ----------------------------------------------------
struct Staged {
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC desc{};
};
struct Image {
    int width = 0, height = 0, format = 0;
    std::vector<std::uint8_t> bytes;
    std::size_t pitch = 0;
};
struct Shot {
    std::string stamp;
    int presents = 0;
    Staged depth[2];          // per eye: the submitted slice (or the wide image, eye 0 only)
    Staged colour[2];         // per eye: the colour source the eye blit took
    bool wide = false;
    std::uint32_t eyeWidth = 0, eyeHeight = 0;
    core::Range submitted;
    std::optional<std::array<vr::motion_capture::Header, 2>> motion;
    Staged guide[2];
    std::array<GuideSample,2> guideSample{};
    std::array<Image, 6> readback;  // depth, colour, temporal guides; retain successful maps across Presents
    DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN;
};
std::unique_ptr<Shot> gShot;
std::string gLastShotStamp;

bool Stage(ID3D11Device* device, ID3D11DeviceContext* c, ID3D11Texture2D* source, UINT subresource, Staged& out,
           DXGI_FORMAT stagingFormat) {
    D3D11_TEXTURE2D_DESC d{};
    source->GetDesc(&d);
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    d.MiscFlags = 0;
    if (stagingFormat != DXGI_FORMAT_UNKNOWN) {
        d.Format = stagingFormat;
    }
    if (FAILED(device->CreateTexture2D(&d, nullptr, &out.texture))) {
        mevr::d3d11::video_memory::Failed(device, std::format("depth layer: staging copy {}x{}", d.Width, d.Height));
        out = {};
        return false;
    }
    out.desc = d;
    c->CopySubresourceRegion(out.texture.Get(), 0, 0, 0, 0, source, subresource, nullptr);
    return true;
}

bool MapInto(ID3D11DeviceContext* c, Staged& s, Image& out) {
    if (!out.bytes.empty()) {
        return true;
    }
    if (s.texture == nullptr) {
        return false;
    }
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(c->Map(s.texture.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) {
        return false;
    }
    out.width = static_cast<int>(s.desc.Width);
    out.height = static_cast<int>(s.desc.Height);
    out.format = static_cast<int>(s.desc.Format);
    out.pitch = m.RowPitch;
    out.bytes.assign(static_cast<std::uint8_t const*>(m.pData), static_cast<std::uint8_t const*>(m.pData) + m.RowPitch * s.desc.Height);
    c->Unmap(s.texture.Get(), 0);
    s.texture.Reset();
    return true;
}

float DepthTexel(Image const& im, int x, int y) {
    std::uint8_t const* row = im.bytes.data() + static_cast<std::size_t>(y) * im.pitch;
    switch (static_cast<DXGI_FORMAT>(im.format)) {
    case DXGI_FORMAT_R32_TYPELESS: {
        float v;
        std::memcpy(&v, row + x * 4, 4);
        return v;
    }
    case DXGI_FORMAT_R24G8_TYPELESS: {
        std::uint32_t v;
        std::memcpy(&v, row + x * 4, 4);
        return static_cast<float>(v & 0xFFFFFFu) / 16777215.0f;
    }
    case DXGI_FORMAT_R32G8X24_TYPELESS: {
        float v;
        std::memcpy(&v, row + x * 8, 4);
        return v;
    }
    case DXGI_FORMAT_R16_TYPELESS: {
        std::uint16_t v;
        std::memcpy(&v, row + x * 2, 2);
        return static_cast<float>(v) / 65535.0f;
    }
    default:
        return 0.0f;
    }
}

struct ShotResult {
    std::string file;
    std::string motionFile;
    std::string sourceColourFile;
    core::Alignment alignment;
    int sourceWidth = 0, sourceHeight = 0;
    std::string error;
};

// Worker thread: one eye's PNG and its alignment against the colour source.
ShotResult WriteEye(std::filesystem::path const& dir, std::string const& stamp, char const* eyeName, Image const& depth, int xOffset,
                    int eyeWidth, int eyeHeight, Image const& colour, core::Range const& range,
                    vr::motion_capture::Header const* motion, bool saveSource) {
    ShotResult r;
    r.file = std::format("{}-{}-depth.png", stamp, eyeName);
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(eyeWidth) * eyeHeight);
    for (int y = 0; y < eyeHeight; ++y) {
        for (int x = 0; x < eyeWidth; ++x) {
            double const d = core::DistanceOfDepth(range, DepthTexel(depth, x + xOffset, y));
            std::uint32_t const g = core::Shade(d);
            pixels[static_cast<std::size_t>(y) * eyeWidth + x] = 0xFF000000u | (g << 16) | (g << 8) | g;
        }
    }
    std::string error;
    if (!png::Write(dir / std::filesystem::path(std::wstring(r.file.begin(), r.file.end())), eyeWidth, eyeHeight, pixels.data(), &error)) {
        r.error = r.file + ": " + error;
        r.file.clear();
    }
    // The alignment on the colour source's grid: each source texel's depth is the submitted pixel that reads it back.
    int const sw = colour.width, sh = colour.height;
    if (sw <= 0 || sh <= 0 || colour.bytes.empty()) {
        if (motion) r.error += " motion snapshot missing source colour";
        return r;
    }
    if (motion && (motion->width != static_cast<UINT>(sw) || motion->height != static_cast<UINT>(sh))) {
        r.error += " motion snapshot skipped: depth and colour source grids differ";
        motion = nullptr;
    }
    // The depth submit used point resampling. Every source pixel is recoverable only at equal or larger output size.
    if (motion && (eyeWidth < sw || eyeHeight < sh)) {
        r.error += " motion snapshot skipped: submitted depth smaller than the colour source";
        motion = nullptr;
    }
    r.sourceWidth = sw;
    r.sourceHeight = sh;
    std::vector<float> distance(static_cast<std::size_t>(sw) * sh), luma(static_cast<std::size_t>(sw) * sh);
    std::vector<float> deviceDepth(motion ? distance.size() : 0);
    // The submitted-depth PNG is already on disk. Reuse its allocation for the source-grid
    // colour that produced the motion capture's luma, before eye scaling or headset UI.
    if (saveSource) pixels.resize(luma.size());
    std::vector<std::uint32_t> row(static_cast<std::size_t>(sw));
    vr::image::Options options;
    options.opaque = true;
    int const bpp = vr::image::BytesPerPixel(colour.format);
    for (int y = 0; y < sh; ++y) {
        int const dy = std::min(eyeHeight - 1, static_cast<int>((static_cast<long long>(2 * y + 1) * eyeHeight) / (2LL * sh)));
        for (int x = 0; x < sw; ++x) {
            int const dx = std::min(eyeWidth - 1, static_cast<int>((static_cast<long long>(2 * x + 1) * eyeWidth) / (2LL * sw)));
            auto const at = static_cast<std::size_t>(y) * sw + x;
            float const sample = DepthTexel(depth, dx + xOffset, dy);
            distance[at] = static_cast<float>(core::DistanceOfDepth(range, sample));
            if (motion) {
                deviceDepth[at] = range.rawMin + sample * (range.rawMax - range.rawMin);
            }
        }
        if (bpp == 0 || !vr::image::ConvertRow(colour.format, colour.bytes.data() + static_cast<std::size_t>(y) * colour.pitch, sw, options,
                            row.data())) {
            r.error += (r.error.empty() ? "" : "; ") + std::format("colour format {} not converted", colour.format);
            return r;
        }
        if (saveSource) std::copy(row.begin(), row.end(), pixels.begin() + static_cast<std::size_t>(y) * sw);
        for (int x = 0; x < sw; ++x) {
            std::uint32_t const p = row[static_cast<std::size_t>(x)];
            luma[static_cast<std::size_t>(y) * sw + x] =
                (0.2126f * static_cast<float>(p & 0xFFu) + 0.7152f * static_cast<float>((p >> 8) & 0xFFu) +
                 0.0722f * static_cast<float>((p >> 16) & 0xFFu)) / 255.0f;
        }
    }
    r.alignment = core::EdgeAlignment(distance, luma, sw, sh, 3);
    if (saveSource) {
        auto const name = stamp + "-" + eyeName + "-source.png";
        if (png::Write(dir / name, sw, sh, pixels.data(), &error)) r.sourceColourFile = name;
        else r.error += " source colour snapshot write failed: " + error;
    }
    if (motion) {
        auto const path = dir / (stamp + "-" + eyeName + ".mevrmotion");
        auto const tmp = dir / (ini::Utf8(path.filename()) + ".tmp");
        std::ofstream out(tmp, std::ios::binary);
        auto const bytes = static_cast<std::streamsize>(luma.size() * sizeof(float));
        out.write(reinterpret_cast<char const*>(motion), sizeof(*motion));
        out.write(reinterpret_cast<char const*>(deviceDepth.data()), bytes);
        out.write(reinterpret_cast<char const*>(luma.data()), bytes);
        out.close();
        std::error_code ec;
        if (out) {
            std::filesystem::rename(tmp, path, ec);
        }
        if (!out || ec) {
            r.error += " motion snapshot write failed";
            std::filesystem::remove(tmp, ec);
        } else {
            r.motionFile = ini::Utf8(path.filename());
        }
    }
    return r;
}

std::string RangeJson(core::Range const& r) {
    auto j = [](double v) { return std::isfinite(v) ? std::format("{:.6g}", v) : std::string("\"inf\""); };
    if (!r.valid) {
        return std::format("{{\"valid\": false, \"why\": \"{}\"}}", r.why);
    }
    return std::format("{{\"valid\": true, \"reversed\": {}, \"infinite\": {}, \"nearZ\": {}, \"farZ\": {}, \"minDepth\": {}, "
                       "\"maxDepth\": {}, \"nearPlaneM\": {}}}",
        r.reversed, r.infinite, j(r.nearZ), j(r.farZ), r.minDepth, r.maxDepth, j(r.nearPlaneM));
}

std::string AlignmentJson(core::Alignment const& a) {
    if (!a.valid) {
        return std::format("{{\"valid\": false, \"depthEdges\": {}}}", a.depthEdges);
    }
    return std::format("{{\"valid\": true, \"dx\": {}, \"dy\": {}, \"scoreAtZero\": {:.3f}, \"bestScore\": {:.3f}, \"depthEdges\": {}}}",
        a.dx, a.dy, a.scoreAtZero, a.bestScore, a.depthEdges);
}

// NumPy v1, native little-endian float16. MapInto retained the D3D row pitch.
bool WriteGuide(std::filesystem::path const& path, Image const& im) {
    if (im.format != DXGI_FORMAT_R16G16B16A16_FLOAT || im.bytes.empty()) return false;
    auto header = std::format("{{'descr': '<f2', 'fortran_order': False, 'shape': ({}, {}, 4), }}",im.height,im.width);
    header.append((64 - (10 + header.size() + 1) % 64) % 64,' ');
    header += '\n';
    auto tmp = path;
    tmp += ".tmp";
    std::ofstream out(tmp,std::ios::binary);
    out.write("\x93NUMPY\x01\x00",8);
    auto const len = static_cast<std::uint16_t>(header.size());
    out.write(reinterpret_cast<char const*>(&len),2);
    out.write(header.data(),static_cast<std::streamsize>(header.size()));
    for (int y = 0; y < im.height; ++y)
        out.write(reinterpret_cast<char const*>(im.bytes.data() + y * im.pitch),im.width * 8);
    out.close();
    std::error_code ec;
    if (out) std::filesystem::rename(tmp,path,ec);
    if (out && !ec) return true;
    std::filesystem::remove(tmp,ec);
    return false;
}

void FinishShot(ID3D11DeviceContext* c) {
    if (gShot == nullptr || ++gShot->presents < 3) {
        return;
    }
    auto& pending = gShot->readback;
    bool ok = true;
    int const depthImages = gShot->wide ? 1 : 2;
    for (int e = 0; e < depthImages; ++e) {
        ok = MapInto(c, gShot->depth[e], pending[e]) && ok;
    }
    for (int e = 0; e < 2; ++e) {
        if (gShot->guideSample[e].pair && !MapInto(c,gShot->guide[e],pending[4+e]) && gShot->presents < 30) return;
        bool const colourReady = MapInto(c, gShot->colour[e], pending[2 + e]);
        if ((gShot->motion || gShot->guideSample[e].pair) && !colourReady && gShot->presents < 30) {
            return;
        }
    }
    if (!ok && gShot->presents < 30) {
        return;   // not ready yet: the next Present tries again
    }
    std::string const stamp = gShot->stamp;
    bool const wide = gShot->wide;
    int const ew = static_cast<int>(gShot->eyeWidth), eh = static_cast<int>(gShot->eyeHeight);
    core::Range const range = gShot->submitted;
    auto const motion = gShot->motion;
    auto const guides = gShot->guideSample;
    auto job = std::make_shared<std::array<Image, 6>>(std::move(pending));
    gShot.reset();
    if (!ok) {
        log::Warn("depth layer: snapshot {}: the depth copies couldn't be read", stamp);
        return;
    }
    std::filesystem::path const dir(testloop::SnapshotFolder());
    std::thread([job, stamp, wide, ew, eh, range, dir, motion, guides] {
        (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);   // WIC
        char const* const names[2] = {"left", "right"};
        std::string eyes, errors;
        for (int e = 0; e < 2; ++e) {
            Image const& depth = wide ? (*job)[0] : (*job)[e];
            ShotResult const r = WriteEye(dir, stamp, names[e], depth, wide ? e * ew : 0, ew, eh, (*job)[2 + e], range,
                                         motion ? &(*motion)[e] : nullptr, motion.has_value() || guides[e].dlssMode != 0);
            std::string guideJson;
            if (guides[e].pair) {
                auto const& g = guides[e];
                auto const name = stamp + "-" + names[e] + "-guide.npy";
                bool const written = WriteGuide(dir / name, (*job)[4+e]);
                if (!written) errors += std::format("{}\"{} guide readback or write failed\"", errors.empty() ? "" : ", ", names[e]);
                guideJson = std::format(", \"guide\": {{\"file\": {}, \"previousPair\": {}, \"pair\": {}, "
                    "\"previousJitterPx\": [{},{}], \"jitterPx\": [{},{}], \"dlssSr\": {}}}", written ? "\"" + name + "\"" : "null",
                    g.previousPair,g.pair,g.previousJitter[0],g.previousJitter[1],g.jitter[0],g.jitter[1],g.dlssMode);
            }
            eyes += std::format("{}{{\"eye\": \"{}\", \"file\": {}, \"colourSource\": [{}, {}], \"alignment\": {}{}{}{}}}", e == 0 ? "" : ", ",
                names[e], r.file.empty() ? "null" : "\"" + r.file + "\"", r.sourceWidth, r.sourceHeight, AlignmentJson(r.alignment),
                r.motionFile.empty() ? "" : std::format(", \"motionFile\": \"{}\"", r.motionFile),
                r.sourceColourFile.empty() ? "" : std::format(", \"sourceColourFile\": \"{}\"", r.sourceColourFile), guideJson);
            if (!r.error.empty()) {
                errors += std::format("{}\"{}\"", errors.empty() ? "" : ", ", r.error);
            }
            log::Info("depth layer: snapshot {} {} eye: {}; alignment {}", stamp, names[e], r.file.empty() ? r.error : r.file,
                r.alignment.valid ? std::format("best shift ({}, {}) score {:.2f} (at 0: {:.2f}, {} depth edges)", r.alignment.dx,
                                        r.alignment.dy, r.alignment.bestScore, r.alignment.scoreAtZero, r.alignment.depthEdges)
                                  : std::format("not measured ({} depth edges)", r.alignment.depthEdges));
        }
        std::string const json = std::format("{{\n  \"stamp\": \"{}\",\n  \"submittedRange\": {},\n  \"eyeSize\": [{}, {}],\n  \"eyes\": [{}],\n"
                                             "  \"errors\": [{}]\n}}\n",
            stamp, RangeJson(range), ew, eh, eyes, errors);
        // In a folder of its own: the tools that take the newest snapshots\*.json as a snapshot must never find it.
        std::error_code ec;
        std::filesystem::create_directories(dir / L"depth", ec);
        std::FILE* f = nullptr;
        std::filesystem::path const path = dir / L"depth" / std::filesystem::path(std::wstring(stamp.begin(), stamp.end()) + L".json");
        if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f != nullptr) {
            std::fwrite(json.data(), 1, json.size(), f);
            std::fclose(f);
        }
    }).detach();
}

// ---- Run 3's value sample: the copies' raw values and the submitted slices', read back (research/78 section 12) ------------
struct Values {
    bool valid = false;
    std::size_t pixels = 0, distinct = 0;
    double min = 0.0, max = 0.0;
    double atMax = 0.0, atOne = 0.0;   // fractions
};
Values ValuesOf(Image const& im) {
    Values v;
    if (im.bytes.empty() || im.width <= 0 || im.height <= 0) {
        return v;
    }
    std::vector<std::uint32_t> keys;
    keys.reserve(static_cast<std::size_t>(im.width) * im.height);
    v.min = 2.0;
    v.max = -1.0;
    std::size_t ones = 0;
    for (int y = 0; y < im.height; ++y) {
        for (int x = 0; x < im.width; ++x) {
            float const d = DepthTexel(im, x, y);
            std::uint32_t key = 0;
            std::memcpy(&key, &d, 4);
            keys.push_back(key);
            v.min = std::min(v.min, static_cast<double>(d));
            v.max = std::max(v.max, static_cast<double>(d));
            ones += d >= 1.0f ? 1u : 0u;
        }
    }
    v.pixels = keys.size();
    std::size_t atMax = 0;
    for (std::uint32_t k : keys) {
        float d;
        std::memcpy(&d, &k, 4);
        atMax += static_cast<double>(d) == v.max ? 1u : 0u;
    }
    std::sort(keys.begin(), keys.end());
    v.distinct = static_cast<std::size_t>(std::unique(keys.begin(), keys.end()) - keys.begin());
    v.atMax = static_cast<double>(atMax) / static_cast<double>(v.pixels);
    v.atOne = static_cast<double>(ones) / static_cast<double>(v.pixels);
    v.valid = true;
    return v;
}
std::string ValuesText(Values const& v) {
    if (!v.valid) {
        return "[none]";
    }
    return std::format("[{} px, min {:.7f} max {:.7f}, {} distinct, {:.1f}% at the max, {:.1f}% at 1.0]", v.pixels, v.min, v.max,
        v.distinct, 100.0 * v.atMax, 100.0 * v.atOne);
}

struct Sample {
    std::string label;
    int presents = 0;
    Staged items[6];   // first eye world, final; replay world, final; submitted left, right (slice or the wide image)
    std::array<Image, 6> readback;   // retain already-mapped items across Presents
    bool wide = false;
    std::uint32_t eyeWidth = 0;
};
std::unique_ptr<Sample> gSample;

void FinishSample(ID3D11DeviceContext* c) {
    if (gSample == nullptr || ++gSample->presents < 3) {
        return;
    }
    bool ready = true;
    for (int i = 0; i < 6; ++i) {
        if (gSample->items[i].texture != nullptr && !MapInto(c, gSample->items[i], gSample->readback[i])) {
            ready = false;
        }
    }
    if (!ready && gSample->presents < 30) {
        return;
    }
    auto images = std::make_shared<std::array<Image, 6>>(std::move(gSample->readback));
    std::string const label = gSample->label;
    bool const wide = gSample->wide;
    int const ew = static_cast<int>(gSample->eyeWidth);
    gSample.reset();
    std::thread([images, label, wide, ew] {
        Values v[6];
        for (int i = 0; i < 6; ++i) {
            Image im = (*images)[i];
            if (wide && i >= 4 && !(*images)[4].bytes.empty()) {   // one image, the eyes side by side: each eye's half
                Image const& whole = (*images)[4];
                im = whole;
                im.width = ew;
                if (i == 5) {
                    int const bpp = whole.format == static_cast<int>(DXGI_FORMAT_R32G8X24_TYPELESS) ? 8
                                    : whole.format == static_cast<int>(DXGI_FORMAT_R16_TYPELESS)    ? 2
                                                                                                     : 4;
                    im.bytes.erase(im.bytes.begin(), im.bytes.begin() + static_cast<std::ptrdiff_t>(ew) * bpp);
                }
            }
            v[i] = ValuesOf(im);
        }
        log::Info("depth layer: depth values ({}): {} world {} final {} | {} world {} final {} | submitted left {} right {}",
            label, capture::kPassName[0], ValuesText(v[0]), ValuesText(v[1]), capture::kPassName[1], ValuesText(v[2]),
            ValuesText(v[3]), ValuesText(v[4]), ValuesText(v[5]));
    }).detach();
}

// On a census frame (Submit, after the pass): stage the frame's copies and, if drawn, the submitted slices.
void StartSample(ID3D11Device* device, ID3D11DeviceContext* c, ID3D11Texture2D* image, MevrSeams::DepthLayerFrame const& frame,
                 capture::FrameDepth const& depth) {
    if (gSample != nullptr || device == nullptr) {
        return;
    }
    auto sample = std::make_unique<Sample>();
    sample->label = gCensusLabel;
    for (int pass = 0; pass < 2; ++pass) {
        capture::EyeDepth const& e = depth.pass[pass];
        if (e.world && e.worldCopy != nullptr && e.worldCopy->texture != nullptr) {
            Stage(device, c, e.worldCopy->texture.Get(), 0, sample->items[pass * 2], DXGI_FORMAT_UNKNOWN);
        }
        if (e.final && e.finalCopy != nullptr && e.finalCopy->texture != nullptr) {
            Stage(device, c, e.finalCopy->texture.Get(), 0, sample->items[pass * 2 + 1], DXGI_FORMAT_UNKNOWN);
        }
    }
    if (image != nullptr) {
        DXGI_FORMAT const staging = FamilyOf(gChain.format).copy;
        sample->wide = gChain.layout == Layout::Wide;
        sample->eyeWidth = gChain.width;
        for (int e = 0; e < (sample->wide ? 1 : 2); ++e) {
            Stage(device, c, image, D3D11CalcSubresource(0, static_cast<UINT>(e), 1), sample->items[4 + e], staging);
        }
        (void)frame;
    }
    gSample = std::move(sample);
}

void StartShot(ID3D11Device* device, ID3D11DeviceContext* c, ID3D11Texture2D* image, MevrSeams::DepthLayerFrame const& frame,
               core::Range const& submitted, capture::FrameDepth const& depth, std::array<GuideSample,2> const& guides) {
    std::string const stamp = testloop::ArmedSnapshotStamp();
    if (stamp.empty() || stamp == gLastShotStamp || gShot != nullptr) {
        return;
    }
    gLastShotStamp = stamp;
    if (gSettings.temporalGuides && (!guides[0].pair || !guides[1].pair)) {
        log::Info("temporal guide snapshot {} unavailable: game mode {} metric {} exact latch {} world {} pair {} "
                  "matched raster offsets by pass {} / {}", stamp, frame.gameMode, frame.metricMode, depth.matchedRasterPair,
                  frame.worldIdentity, frame.captureSequence, depth.pass[0].jitterNdc.has_value(), depth.pass[1].jitterNdc.has_value());
    }
    auto shot = std::make_unique<Shot>();
    shot->stamp = stamp;
    shot->wide = gChain.layout == Layout::Wide;
    shot->eyeWidth = gChain.width;
    shot->eyeHeight = gChain.height;
    shot->submitted = submitted;
    if (gSettings.motionSnapshot && !(gSettings.temporalGuides && gSettings.temporalJitter) &&
        frame.metricMode == 2 && (frame.pass0Eye == 0 || frame.pass0Eye == 1) &&
        depth.pass[0].renderView && depth.pass[1].renderView) {
        shot->motion.emplace();
        for (int e = 0; e < 2; ++e) {
            auto& header = (*shot->motion)[e];
            auto const& pass = depth.pass[e == frame.pass0Eye ? 0 : 1];
            header.width = pass.srcWidth;
            header.height = pass.srcHeight;
            header.eye = static_cast<std::uint32_t>(e);
            header.process = GetCurrentProcessId();
            header.epoch = gMotionEpoch;
            header.frame = gFrames;
            header.view = *pass.renderView;
        }
    }
    DXGI_FORMAT const staging = FamilyOf(gChain.format).copy;
    for (int e = 0; e < (shot->wide ? 1 : 2); ++e) {
        Stage(device, c, image, D3D11CalcSubresource(0, static_cast<UINT>(e), 1), shot->depth[e], staging);
    }
    for (int e = 0; e < 2; ++e) {
        if (guides[e].texture) {
            Stage(device,c,guides[e].texture,0,shot->guide[e],DXGI_FORMAT_UNKNOWN);
            shot->guideSample[e] = guides[e];
            shot->guideSample[e].texture = nullptr;
            shot->guideSample[e].colour = shot->guideSample[e].depthLuma = shot->guideSample[e].motion = nullptr;
        }
        int const pass = e == frame.pass0Eye ? 0 : 1;
        if (frame.colour[pass] != nullptr) {
            Stage(device, c, frame.colour[pass], 0, shot->colour[e], DXGI_FORMAT_UNKNOWN);
        }
    }
    gShot = std::move(shot);
}

// ---- Status --------------------------------------------------------------------------------------------------------
struct Status {
    std::uint64_t frames = 0, submitted = 0;
    std::uint64_t why[static_cast<int>(core::Why::kCount)] = {};
    std::uint64_t windowFrames = 0, windowSubmitted = 0;
    std::uint64_t windowWhy[static_cast<int>(core::Why::kCount)] = {};
    core::Why last = core::Why::Off;
    core::Range exact, submittedRange;
    core::RoundTrip roundTrip;
    float scale = 0.0f;
    core::Terms terms;
    int worldFrames = 0;   // frames whose both eyes had a world copy (the foreground's clear seen)
    std::uint64_t threadChanges = 0, threadMismatches = 0;
};
Status gStatus;
std::uint64_t gLoggedMs = 0;
core::JumpGuard gJump;

// What the limited lines left out this window.
std::string Quiet() {
    std::string q;
    auto add = [&q](Limited const& l, char const* what) {
        if (l.quiet != 0) {
            q += std::format("{}{} {}", q.empty() ? "; not logged: " : ", ", what, l.quiet);
        }
    };
    add(gVerdictLog, "verdict changes");
    add(gSourceLog, "depth source changes");
    add(gThreadLog, "thread changes");
    add(gChainLog, "swapchain lines");
    return q;
}

void LogWindow() {
    std::uint64_t const now = GetTickCount64();
    if (gLoggedMs == 0) {
        gLoggedMs = now;
        return;
    }
    if (now - gLoggedMs < kLogEveryMs) {
        return;
    }
    gLoggedMs = now;
    Status s;
    {
        std::lock_guard lock(gStatusMutex);
        s = gStatus;
        gStatus.windowFrames = gStatus.windowSubmitted = 0;
        std::fill(std::begin(gStatus.windowWhy), std::end(gStatus.windowWhy), 0);
        gStatus.worldFrames = 0;
    }
    std::string reasons;
    for (int i = 1; i < static_cast<int>(core::Why::kCount); ++i) {
        if (s.windowWhy[i] != 0) {
            reasons += std::format("{}{} {}", reasons.empty() ? "" : ", ", core::Describe(static_cast<core::Why>(i)), s.windowWhy[i]);
        }
    }
    auto m = [](double v) { return std::isfinite(v) ? std::format("{:.4g} m", v) : std::string("+inf"); };
    log::Info("depth layer: {} of {} frames with depth{} in 10 s{}{}; {} {}x{} {}; range {} (exact: nearZ {}, farZ {}, {}{}, depths {:.7f}..{:.7f}; scale {:.1f} units/m, "
              "P[10] {:.7f} P[11] {:.7f} P[14] {:.7f} P[15] {:.7f}), round trip {:.2f}% worst at {:.0f} m; world copies {} frames; resample pass {:.3f} ms GPU; "
              "copies {} ({:.0f} MB, {:.3f} ms GPU a frame); Present thread {} (this session: {} changes, {} frames with a tap on another thread){}{}",
        s.windowSubmitted, s.windowFrames, gSettings.handToRuntime ? "" : " (kept for DLSS, not handed to the runtime)",
        reasons.empty() ? "" : ": without, ", reasons,
        gChain.handle != XR_NULL_HANDLE ? "swapchain" : "no swapchain", gChain.width, gChain.height,
        gChain.layout == Layout::Wide ? "side by side" : "two slices",
        s.submittedRange.valid ? std::format("nearZ {} farZ {}", m(s.submittedRange.nearZ), m(s.submittedRange.farZ)) : "none",
        m(s.exact.nearZ), m(s.exact.farZ), s.exact.reversed ? "reversed" : "forward", s.exact.infinite ? ", infinite" : "",
        s.exact.rawMin, s.exact.rawMax, s.scale, s.terms.p10, s.terms.p11, s.terms.p14, s.terms.p15, s.roundTrip.worstRelError * 100.0, s.roundTrip.worstAtM, s.worldFrames,
        gGpuSamples > 0 ? gGpuMsSum / gGpuSamples : 0.0, gCopies, static_cast<double>(gCopyBytes) / 1.0e6,
        gCopyMsFrames > 0 ? gCopyMsSum / gCopyMsFrames : 0.0, gThreads.present,
        s.threadChanges, s.threadMismatches, capture::WindowText(), Quiet());
    for (Limited* l : {&gVerdictLog, &gSourceLog, &gThreadLog, &gChainLog}) {
        *l = {};
    }
    if (gSettings.depthCensus) {
        gCensusDue = true;   // opt-in ([Debug] depthCensus = 1): sample depth targets once per 10 s window
    }
    gGpuMsSum = 0.0;
    gGpuSamples = 0;
    if (gGuideSamples) {
        log::Info("temporal guides: {:.3f} ms GPU for both render-grid passes, mean over {} timestamp samples",
                  gGuideMsSum / gGuideSamples,gGuideSamples);
        gGuideMsSum = 0;
        gGuideSamples = 0;
    }
    gCopyMsSum = 0.0;
    gCopyMsFrames = 0;
    gCopies = 0;
    gCopyBytes = 0;
}

XrCompositionLayerDepthInfoKHR gInfo[2]{};


// The Present moved to another thread: what was captured belongs to the old one (research/78 section 6.2).
void DropCaptures() {
    capture::Drop();
    gHaveChoice = false;
    gJump.Reset();
}

// The next frame's census: the first three gameplay frames that may carry depth, then one a 10 s window, and a
// snapshot's frame.
void ScheduleSample() {
    gCensus = false;
    if (gMayCapture) {
        if (gSettings.depthCensus && gCensusLogged < kTapLogFrames) {
            gCensusLabel = std::format("gameplay frame {}", ++gCensusLogged);
            gCensus = true;
        } else if (gSettings.depthCensus && gCensusDue) {
            gCensusLabel = "the 10 s sample";
            gCensus = true;
            gCensusDue = false;
        } else if (!testloop::ArmedSnapshotStamp().empty() && testloop::ArmedSnapshotStamp() != gCensusLabel) {
            gCensusLabel = testloop::ArmedSnapshotStamp();
            gCensus = true;
        }
    }
}

} // namespace

std::string StatusJson() {
    if (!gSettings.on) {
        return "null";
    }
    Status s;
    {
        std::lock_guard lock(gStatusMutex);
        s = gStatus;
    }
    std::string why;
    for (int i = 0; i < static_cast<int>(core::Why::kCount); ++i) {
        if (s.why[i] != 0) {
            why += std::format("{}\"{}\": {}", why.empty() ? "" : ", ", core::Describe(static_cast<core::Why>(i)), s.why[i]);
        }
    }
    return std::format(
        "{{\"enabled\": true, \"handToRuntime\": {}, \"extension\": {}, \"faulted\": {}, \"format\": {}, \"layout\": \"{}\", \"size\": [{}, {}], \"frames\": {}, "
        "\"submitted\": {}, \"last\": \"{}\", \"why\": {{{}}}, \"exactRange\": {}, \"submittedRange\": {}, \"roundTrip\": {{\"ok\": {}, "
        "\"worstRelError\": {:.5f}, \"worstAtM\": {}}}, \"unitsPerMeter\": {:.3f}, \"terms\": [{:.6g}, {:.6g}, {:.6g}, {:.6g}], "
        "\"threadChanges\": {}, \"threadMismatches\": {}, \"source\": {}, \"infiniteStandInM\": {}, \"worldClear\": {}, \"files\": \"<stamp>-left-depth.png, <stamp>-right-depth.png, depth\\\\<stamp>.json\"}}",
        gSettings.handToRuntime, gInstanceHas, gFaulted, static_cast<int>(gChain.format), gChain.layout == Layout::Wide ? "wide" : "array",
        gChain.width, gChain.height,
        s.frames, s.submitted, core::Describe(s.last), why, RangeJson(s.exact), RangeJson(s.submittedRange), s.roundTrip.ok,
        s.roundTrip.worstRelError, s.roundTrip.worstAtM, s.scale, s.terms.p10, s.terms.p11, s.terms.p14, s.terms.p15,
        s.threadChanges, s.threadMismatches, static_cast<int>(gSettings.source), gSettings.infiniteM, gSettings.worldClear);
}

namespace {

bool Submit(MevrSeams::DepthLayerFrame const& frame, XrCompositionLayerProjectionView* views) {
    gGuidesDrawn = false;
    ID3D11DeviceContext* const c = frame.context;
    if (c == nullptr || views == nullptr) {
        ++gMotionEpoch;
        gMayCapture = false;
        return false;
    }
    if (gFaulted && !gFaultLogged) {
        gFaultLogged = true;
        log::Error("depth layer: an exception in {}: off for the session", gFaultWhere != nullptr ? gFaultWhere : "the submit");
    }
    // The thread: followed, never pinned (research/78 section 6.2).
    DWORD const thread = GetCurrentThreadId();
    std::uint32_t const before = gThreads.present;
    core::ThreadFollow::Verdict const threads = gThreads.Submit(thread);
    if (threads == core::ThreadFollow::Verdict::First) {
        log::Info("depth layer: the Present runs on thread {}", thread);
    } else if (threads == core::ThreadFollow::Verdict::Changed) {
        DropCaptures();
        if (Allow(gThreadLog, 4)) {
            log::Info("depth layer: the Present moved from thread {} to {} (a level load restarts the game's rendering thread): "
                      "this frame's captures dropped, following the new thread", before, thread);
        }
    } else if (threads == core::ThreadFollow::Verdict::Mismatch && !gMismatchLogged) {
        gMismatchLogged = true;
        log::Warn("depth layer: a tap of this frame ran on another thread than its Present ({}): no depth for such frames "
                  "(logged once; counted in the 10 s line)", thread);
    }
    ReadTimings(c);
    ReadCopyTimings(c);
    FinishShot(c);
    FinishSample(c);

    core::Facts f;
    f.enabled = gSettings.on && !gFaulted;
    f.extension = !gSettings.handToRuntime || gInstanceHas;
    f.worldLayer = frame.worldLayer;
    f.headValid = frame.headValid;
    f.stereo2 = frame.stereo2;
    f.lifeSize = frame.metricMode != 0;
    f.pairFresh = frame.pairFresh;
    f.gameplay = capture::Gameplay(frame.gameMode);
    bool ourMenu = false;
#if defined(MEVR_WITH_MAIN_MENU)
    ourMenu = main_menu::IsOpen();
#endif
    f.menuOpen = frame.menuOpen || ourMenu;
    f.heldView = frame.heldView || capture::HeldView(frame.gameMode);
    f.fading = frame.fading;
    f.declarationRepaired = frame.declarationRepaired;
    f.threadChanged = threads == core::ThreadFollow::Verdict::Changed;
    f.threadMismatch = threads == core::ThreadFollow::Verdict::Mismatch;
    if (frame.worldLayer && frame.headValid) {
        float centre[3], q[4];
        XrPosef const& a = views[0].pose;
        XrPosef const& b = views[1].pose;
        centre[0] = 0.5f * (a.position.x + b.position.x);
        centre[1] = 0.5f * (a.position.y + b.position.y);
        centre[2] = 0.5f * (a.position.z + b.position.z);
        q[0] = a.orientation.x; q[1] = a.orientation.y; q[2] = a.orientation.z; q[3] = a.orientation.w;
        f.viewJumped = gJump.Step(centre, q);
    } else {
        gJump.Reset();
    }
    std::uint64_t const now = GetTickCount64();
    D3D11_TEXTURE2D_DESC colourDesc{};
    if (frame.colour[0] != nullptr) {
        frame.colour[0]->GetDesc(&colourDesc);
        gExpectW = colourDesc.Width;
        gExpectH = colourDesc.Height;
    }
    capture::FrameDepth const depth = capture::Take(frame, colourDesc, now);
    f.depthBothEyes = depth.both;
    f.sizesMatch = depth.sizesMatch;
    float scale = 0.0f;
    core::Range exact, submitted;
    core::RoundTrip rt;
    if (depth.haveTerms && metric_stereo::RenderScale(&scale)) {
        exact = core::FromProjection(depth.terms, scale);
        submitted = core::Submittable(exact, gSettings.infiniteM);
        rt = core::Check(exact, submitted, scale);
    }
    f.rangeValid = exact.valid && rt.ok;
    f.swapchain = true;   // asked below, only for a frame that would carry depth
    core::Why why = core::Decide(f);
    XrSession const session = static_cast<XrSession>(frame.session);
    ComPtr<ID3D11Device> device;
    c->GetDevice(&device);
    bool const needRuntimeChain = gSettings.handToRuntime;
    if (why == core::Why::Submitted && (device == nullptr || !EnsurePipeline(device.Get()) ||
                                        (needRuntimeChain && !EnsureChain(session, frame.eyeWidth[0], frame.eyeHeight[0])))) {
        why = core::Why::NoSwapchain;
    }
    bool drawn = false;
    if (why == core::Why::Submitted && !needRuntimeChain) {
        // DLSS SR / temporal guides alone (submitDepth = 0): never allocate or acquire an OpenXR depth swapchain or run
        // the unused depth resample pass. Run temporal guides only (or reuse the guides StereoDlssPair already built).
        std::array<GuideSample, 2> guides{};
        if (gSettings.temporalGuides && frame.gameMode == 0 && frame.metricMode == 2 &&
            depth.matchedRasterPair && frame.worldIdentity && frame.captureSequence &&
            (frame.pass0Eye == 0 || frame.pass0Eye == 1)) {
#if defined(MEVR_STEREO_NGX)
            if (gEarlyGuides[0].pair == frame.captureSequence && gEarlyGuides[1].pair == frame.captureSequence) {
                guides = gEarlyGuides;
            } else
#endif
            {
                SavedState const saved(c);
                c->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
                c->OMSetDepthStencilState(nullptr, 0);
                c->RSSetState(gPipe.raster.Get());
                c->IASetInputLayout(nullptr);
                c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                c->VSSetShader(gPipe.vs.Get(), nullptr, 0);
                for (int e = 0; e < 2; ++e) {
                    int const pass = e == frame.pass0Eye ? 0 : 1;
                    guides[e] = gTemporal[e].Draw(device.Get(), frame, pass, depth.pass[pass], gFrames, gMotionEpoch, scale);
                }
            }
            gGuidesDrawn = guides[0].texture && guides[1].texture;
        }
        drawn = true;
        StartShot(device.Get(), c, nullptr, frame, submitted, depth, guides);
        if (gCensus) {
            StartSample(device.Get(), c, nullptr, frame, depth);
        }
    } else if (why == core::Why::Submitted) {
        std::uint32_t index = 0;
        XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wi.timeout = XR_INFINITE_DURATION;
        if (XR_SUCCEEDED(xrAcquireSwapchainImage(gChain.handle, &ai, &index))) {
            if (XR_SUCCEEDED(xrWaitSwapchainImage(gChain.handle, &wi)) && index < gChain.images.size() && gChain.images[index] != nullptr) {
                ID3D11Texture2D* const image = gChain.images[index];
                Pipeline::Timing& timing = gPipe.timings[gPipe.next++ % gPipe.timings.size()];
                bool const timed = timing.disjoint != nullptr && !timing.pending;
                std::array<GuideSample,2> guides{};
                if (timed) {
                    c->Begin(timing.disjoint.Get());
                    c->End(timing.begin.Get());
                }
                {
                    SavedState const saved(c);
                    c->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
                    c->OMSetDepthStencilState(gPipe.depth.Get(), 0);
                    c->RSSetState(gPipe.raster.Get());
                    c->IASetInputLayout(nullptr);
                    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                    c->VSSetShader(gPipe.vs.Get(), nullptr, 0);
                    c->PSSetShader(gPipe.ps.Get(), nullptr, 0);
                    ID3D11Buffer* const cb = gPipe.constants.Get();
                    c->PSSetConstantBuffers(0, 1, &cb);
                    drawn = true;
                    core::SourceChoice const choice[2] = {depth.pass[0].choice, depth.pass[1].choice};
                    if ((!gHaveChoice || !(choice[0] == gLastChoice[0]) || !(choice[1] == gLastChoice[1])) && Allow(gSourceLog, 4)) {
                        auto name = [](core::Source v) {
                            return v == core::Source::Compose ? "composed" : v == core::Source::WorldOnly ? "the world's" : "the render's end";
                        };
                        log::Info("depth layer: depth source (depthSource {}): {} {} ({}; {} scene clears), {} {} ({}; {} scene clears)",
                            gSettings.source == core::Source::FinalOnly ? "final" : gSettings.source == core::Source::WorldOnly ? "world" : "auto",
                            capture::kPassName[0], name(choice[0].source), core::Describe(choice[0].why), depth.pass[0].sceneClears,
                            capture::kPassName[1], name(choice[1].source), core::Describe(choice[1].why), depth.pass[1].sceneClears);
                    }
                    gHaveChoice = true;
                    gLastChoice[0] = choice[0];
                    gLastChoice[1] = choice[1];
                    for (int e = 0; e < 2; ++e) {
                        int const pass = e == frame.pass0Eye ? 0 : 1;
                        capture::EyeDepth const& eye = depth.pass[pass];
                        core::Source const source = choice[pass].source;
                        bool const world = source != core::Source::FinalOnly;
                        core::ResampleConstants k;
                        k.srcWidth = eye.srcWidth;
                        k.srcHeight = eye.srcHeight;
                        k.dstWidth = gChain.width;
                        k.dstHeight = gChain.height;
                        k.foregroundClear = eye.foregroundClear;
                        k.source = static_cast<std::uint32_t>(source);
                        k.depthMin = submitted.rawMin;   // onto the submitted [0, 1] (core Submittable)
                        k.depthScale = 1.0f / (submitted.rawMax - submitted.rawMin);
                        c->UpdateSubresource(cb, 0, nullptr, &k, 0, 0);
                        ID3D11DepthStencilView* const dsv = ViewOf(device.Get(), image, e);
                        if (dsv == nullptr) {
                            drawn = false;
                            break;
                        }
                        c->OMSetRenderTargets(0, nullptr, dsv);
                        bool const wide = gChain.layout == Layout::Wide;
                        D3D11_VIEWPORT const vp{wide ? static_cast<float>(e * gChain.width) : 0.0f, 0.0f, static_cast<float>(gChain.width),
                            static_cast<float>(gChain.height), 0.0f, 1.0f};
                        c->RSSetViewports(1, &vp);
                        // The world copy for compose and world, else the end; the end (or, without one, the world: the
                        // resample then reads only t0) as t1.
                        ID3D11ShaderResourceView* const worldView = eye.worldCopy != nullptr ? eye.worldCopy->view.Get() : nullptr;
                        ID3D11ShaderResourceView* const finalView = eye.finalCopy != nullptr ? eye.finalCopy->view.Get() : nullptr;
                        ID3D11ShaderResourceView* const srvs[2] = {world ? worldView : finalView, eye.final ? finalView : worldView};
                        c->PSSetShaderResources(0, 2, srvs);
                        c->Draw(3, 0);
                        ID3D11ShaderResourceView* const none[2] = {};
                        c->PSSetShaderResources(0, 2, none);
                    }
                    if (timed) {
                        c->End(timing.end.Get());
                    }
                    if (drawn && gSettings.temporalGuides && frame.gameMode == 0 && frame.metricMode == 2 &&
                        depth.matchedRasterPair && frame.worldIdentity && frame.captureSequence &&
                        (frame.pass0Eye == 0 || frame.pass0Eye == 1)) {
#if defined(MEVR_STEREO_NGX)
                        if (gEarlyGuides[0].pair == frame.captureSequence && gEarlyGuides[1].pair == frame.captureSequence)
                            guides = gEarlyGuides;
                        else
#endif
                        for (int e = 0; e < 2; ++e) {
                            int pass = e == frame.pass0Eye ? 0 : 1;
                            guides[e] = gTemporal[e].Draw(device.Get(),frame,pass,depth.pass[pass],gFrames,gMotionEpoch,scale);
                        }
                        gGuidesDrawn = guides[0].texture && guides[1].texture;
                    }
                    if (timed) {
                        timing.measuredGuides = gGuidesDrawn && !guides[0].dlssMode && timing.guideEnd;
                        if (timing.measuredGuides) c->End(timing.guideEnd.Get());
                        c->End(timing.disjoint.Get());
                        timing.pending = true;
                    }
                }
                if (drawn) {
                    StartShot(device.Get(), c, image, frame, submitted, depth, guides);
                    if (gCensus) {
                        StartSample(device.Get(), c, image, frame, depth);
                    }
                }
            }
            XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            xrReleaseSwapchainImage(gChain.handle, &ri);
        }
        if (!drawn) {
            why = core::Why::NoSwapchain;
        }
    }
    if (gCensus && gSample == nullptr && device != nullptr && (depth.pass[0].final || depth.pass[1].final)) {
        StartSample(device.Get(), c, nullptr, frame, depth);   // not submitted: the copies alone
    }
    if (why == core::Why::Submitted) {
        if (needRuntimeChain) {
            bool const wide = gChain.layout == Layout::Wide;
            for (int e = 0; e < 2; ++e) {
                XrCompositionLayerDepthInfoKHR& info = gInfo[e];
                info = {XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR};
                info.subImage.swapchain = gChain.handle;
                info.subImage.imageArrayIndex = wide ? 0u : static_cast<std::uint32_t>(e);
                info.subImage.imageRect = views[e].subImage.imageRect;   // the colour's rect: the same grid
                if (wide) {
                    info.subImage.imageRect.offset.x += static_cast<std::int32_t>(e * gChain.width);
                }
                info.minDepth = submitted.minDepth;
                info.maxDepth = submitted.maxDepth;
                info.nearZ = static_cast<float>(submitted.nearZ);
                info.farZ = static_cast<float>(submitted.farZ);
                info.next = views[e].next;   // whatever was chained before stays after ours
                views[e].next = &info;
            }
        }
        int worldBoth = depth.worldBoth ? 1 : 0;
        std::lock_guard lock(gStatusMutex);
        gStatus.worldFrames += worldBoth;
    }
    if (gSettings.motionSnapshot && (why != core::Why::Submitted || frame.metricMode != 2 ||
        !depth.pass[0].renderView || !depth.pass[1].renderView)) {
        ++gMotionEpoch;
    }
    {
        std::lock_guard lock(gStatusMutex);
        ++gStatus.frames;
        ++gStatus.windowFrames;
        ++gStatus.why[static_cast<int>(why)];
        ++gStatus.windowWhy[static_cast<int>(why)];
        if (why == core::Why::Submitted) {
            ++gStatus.submitted;
            ++gStatus.windowSubmitted;
        }
        if (why != gStatus.last && Allow(gVerdictLog, 8)) {
            log::Info("depth layer: {} -> {}", core::Describe(gStatus.last), core::Describe(why));
        }
        gStatus.last = why;
        gStatus.threadChanges = gThreads.changes;
        gStatus.threadMismatches = gThreads.mismatches;
        if (exact.valid || depth.haveTerms) {
            gStatus.exact = exact;
            gStatus.submittedRange = submitted;
            gStatus.roundTrip = rt;
            gStatus.scale = scale;
            gStatus.terms = depth.terms;
        }
    }
    // The next frame's taps copy only if this frame's presentation could carry depth (research/78 section 6.1).
    core::Facts next = f;
    next.swapchain = !needRuntimeChain ||
        (!gChain.noFormat && (gChain.handle != XR_NULL_HANDLE || gChain.failedMs == 0 || swapchains::RetryDue(gChain.failedMs)));
    gMayCapture = core::MayCapture(next);
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    // research/78 "AFW with DLSS": a hybrid frame's near pass has depth terms of its own, so the pair's range never reads
    // valid there; without this the next frame took no camera and the hybrid warped one frame in six.
    if (frame.alternateEye) {
        next.rangeValid = true;
        gMayCapture = core::MayCapture(next);
    }
#endif
#if defined(MEVR_WITH_HALCYON_LE2)
    if (frame.gameMode == 4 && skycar::WantsDepth()) {
        next.gameplay = next.swapchain = next.rangeValid = true;
        gMayCapture = core::MayCapture(next);
    }
#endif
    gLastGameplay = frame.worldLayer && capture::Gameplay(frame.gameMode);
    ++gFrames;
    LogWindow();
    return why == core::Why::Submitted;
}

// Capture only (research/86 section 9.8): the power VFX need the eyes' world depth while a dash runs, whether or not the depth
// layer is on. The same taps and pair latch as the layer's, no swapchain and nothing submitted; the taps copy only on gameplay
// frames while the VFX want it (plugin/Vfx::WantsDepth: a dash fresh), so ordinary play pays nothing.
bool gCaptureOnly = false;
std::uint64_t gCaptureOnlyFrames = 0, gCaptureOnlyAllowed = 0;

void CaptureOnly(MevrSeams::DepthLayerFrame const& frame) {
    ID3D11DeviceContext* const c = frame.context;
    if (c == nullptr) {
        gMayCapture = false;
        return;
    }
    DWORD const thread = GetCurrentThreadId();
    core::ThreadFollow::Verdict const threads = gThreads.Submit(thread);
    if (threads == core::ThreadFollow::Verdict::Changed) {
        DropCaptures();
    }
    ReadCopyTimings(c);
    core::Facts f;
    f.enabled = !gFaulted;
    f.extension = true;     // nothing is submitted: the extension isn't needed
    f.worldLayer = frame.worldLayer;
    f.headValid = frame.headValid;
    f.stereo2 = frame.stereo2;
    f.lifeSize = frame.metricMode != 0;
    f.pairFresh = frame.pairFresh;
    f.gameplay = capture::Gameplay(frame.gameMode);
    bool ourMenu = false;
#if defined(MEVR_WITH_MAIN_MENU)
    ourMenu = main_menu::IsOpen();
#endif
    f.menuOpen = frame.menuOpen || ourMenu;
    f.heldView = frame.heldView || capture::HeldView(frame.gameMode);
    f.fading = frame.fading;
    D3D11_TEXTURE2D_DESC colourDesc{};
    if (frame.colour[0] != nullptr) {
        frame.colour[0]->GetDesc(&colourDesc);
        gExpectW = colourDesc.Width;
        gExpectH = colourDesc.Height;
    }
    (void)capture::Take(frame, colourDesc, GetTickCount64());   // the frame's pair latch ends here
    core::Facts next = f;
    next.swapchain = true;  // none is made
    next.rangeValid = true; // the VFX read the range themselves
    bool wanted = vfx::WantsDepth();
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    wanted = wanted || gSettings.alternateFrameWarp != 0;
    // research/78 "The hybrid under our menu": our menu is a quad over a world still drawn in stereo, and this path submits
    // nothing, so the hybrid keeps its depth there. Without it the hybrid stood down for as long as the menu was open, both
    // eyes rendered in full, and the render thread's extra 2.5 ms put the owner's PS VR2 over its frame (fpsVR's spikes,
    // 2026-12-10). The game's own menus still stop it (frame.menuOpen).
    if (gSettings.alternateFrameWarp != 0 && ourMenu && !frame.menuOpen) next.menuOpen = false;
#endif
#if defined(MEVR_WITH_HALCYON_LE2)
    if (frame.gameMode == 4 && skycar::WantsDepth()) {
        wanted = true;
        next.gameplay = true;
    }
#endif
    gMayCapture = wanted && core::MayCapture(next);
    gLastGameplay = frame.worldLayer && capture::Gameplay(frame.gameMode);
    ++gCaptureOnlyFrames;
    gCaptureOnlyAllowed += gMayCapture ? 1 : 0;
    ++gFrames;
}

} // namespace
#if defined(MEVR_STEREO_NGX)
DlssStatus SessionDlssStatus() noexcept {
    std::lock_guard lock(gStatusMutex);
    DlssStatus status{gDlssMode, static_cast<int>(gSrQuality), gLastSrPair != 0, gDlssFailed};
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    status.baseWidth = gDlssBaseWidth;
    status.baseHeight = gDlssBaseHeight;
#endif
    return status;
}

#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
bool AlternateEyeSrWanted() noexcept {
    // DLSS's full eye only: fixed foveation centres on each eye's forward point, which the one-eye path doesn't carry yet.
    return gSettings.alternateFrameWarp && gSettings.dlssDrivesGuides && gDlssMode == 1 && !gDlssFailed &&
           MevrSeams::TemporalGuidesWanted();
}

bool AlternateEyeSrTarget(unsigned* width, unsigned* height) noexcept {
    if (!gSr || !AlternateEyeSrWanted() || !gSrGrid.targetWidth || !gSrGrid.targetHeight) return false;
    *width = gSrGrid.targetWidth;
    *height = gSrGrid.targetHeight;
    return true;
}

ID3D11Texture2D* AlternateEyeSr(ID3D11DeviceContext* ctx, void* session, std::uint64_t world, std::uint64_t sequence,
                                int eye, ID3D11Texture2D* colour, capture::EyeDepth const& depth, unsigned eyeWidth,
                                unsigned eyeHeight, char const** failure) noexcept {
    auto const reject = [failure](char const* why) -> ID3D11Texture2D* {
        if (failure) *failure = why;
        return nullptr;
    };
    if (!AlternateEyeSrWanted()) return reject("sr-not-wanted");
    if (!ctx || !colour || !world || (eye != 0 && eye != 1) || !eyeWidth || !eyeHeight) return reject("sr-input");
    if (!gMayCapture || gThreads.mixed || gThreads.present != GetCurrentThreadId() || gThreads.frame != gThreads.present)
        return reject("sr-capture-gate");
#if defined(MEVR_WITH_MAIN_MENU)
    if (main_menu::IsOpen()) return reject("sr-menu");
#endif
    try {
        D3D11_TEXTURE2D_DESC desc{};
        colour->GetDesc(&desc);
        if (!SrColour(desc.Format)) return reject("sr-colour-format");
        float scale{};
        if (!metric_stereo::RenderScale(&scale)) return reject("sr-scale");
        auto const range = core::FromProjection(depth.projection, scale);
        if (!range.valid || range.reversed) return reject("sr-depth-range");
        ComPtr<ID3D11Device> device;
        ctx->GetDevice(&device);
        if (!EnsurePipeline(device.Get())) return reject("sr-pipeline");
        // The grid the stereo pair's (StereoDlssPair): the eye images' size, or the player's saved baseline (PrepareSr), so a
        // rendered pair between the hybrid's frames keeps the one DLSS instance and its history.
        PrepareSr(device.Get(), session, dlss::Grid{desc.Width, desc.Height, eyeWidth, eyeHeight, gDlssMode == 2},
                  "alternate eye");
        if (::mevr::host::mip_bias::Bias() != 0.f) ::mevr::host::mip_bias::Install(ctx);
        MevrSeams::DepthLayerFrame frame;
        frame.session = session;
        frame.context = ctx;
        frame.worldIdentity = world;
        frame.captureSequence = sequence;
        frame.pass0Eye = eye;
        frame.colour[0] = colour;
        frame.eyeWidth[0] = gSrGrid.targetWidth;
        frame.eyeHeight[0] = gSrGrid.targetHeight;
        dlss::Input input{};
        bool reset = !gLastSrEye[eye];
        gSrTimingOneEye = true;   // read by the timer's point 0
        MevrSeams::StereoDlssTiming(ctx, 0);   // its point 3 after the eye copies (le2/me2_xr.cpp)
        {
            SavedState saved(ctx);
            ctx->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
            ctx->OMSetDepthStencilState(nullptr, 0);
            ctx->RSSetState(gPipe.raster.Get());
            ctx->IASetInputLayout(nullptr);
            ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ctx->VSSetShader(gPipe.vs.Get(), nullptr, 0);
            // The eye's previous image is two frames back (the game alternates the whole eye): stride 2.
            auto& g = gEarlyGuides[eye];
            g = gTemporal[eye].Draw(device.Get(), frame, 0, depth, gFrames, gMotionEpoch, scale, 2);
            if (!g.motion) {
                MevrSeams::StereoDlssTiming(ctx, 3);
                return reject("sr-guides");
            }
            input = {g.colour, g.depthLuma, g.motion, g.jitter};
            reset = reset || g.previousPair != gLastSrEye[eye];
        }
        MevrSeams::StereoDlssTiming(ctx, 1);
        auto* output = gSr->EvaluateEye(eye, input, reset);
        MevrSeams::StereoDlssTiming(ctx, 2);
        gEarlyGuides[eye].dlssMode = gDlssMode;
        gLastSrEye[eye] = sequence;
        gAfwSrSubmit = gFrames;
        if (!gAfwSrEyes++)
            log::Info("stereo DLSS: alternate frame warping: eye {} reconstructed alone ({}x{} to {}x{}), pair {}{}", eye,
                      desc.Width, desc.Height, gSrGrid.targetWidth, gSrGrid.targetHeight, sequence, reset ? ", history reset" : "");
        return output;
    } catch (const std::exception& error) {
        MevrSeams::StereoDlssTiming(ctx, 3);
        gSr.reset();
        {
            std::lock_guard lock(gStatusMutex);
            gDlssFailed = true;
        }
        ::mevr::host::mip_bias::SetBias(0.f);   // the bias is DLSS's: a picture without it samples as the game does
        log::Warn("stereo DLSS: alternate frame warping: off for this session: {}", error.what());
        mevr::d3d11::video_memory::Failed(nullptr, "stereo DLSS (alternate frame warping)");
        return reject("sr-exception");
    }
}
#endif
#endif
} // namespace mevr::host::depth_layer

// ---- The seams (src/halcyon/MevrSeams.h, group 4) ----------------------------------------------------------------------
namespace MevrSeams {

namespace dl = mevr::host::depth_layer;

#if defined(MEVR_STEREO_NGX)
bool StereoDlssWanted() noexcept { return dl::gDlssMode && !dl::gDlssFailed && TemporalGuidesWanted(); }
bool StereoDlssNeedsPrewarm() noexcept { return StereoDlssWanted() && !dl::gWarmupTried && !dl::gSr; }
void StereoDlssStopped() noexcept {
    dl::gWalkCapture.SessionEnded();
    dl::gSr.reset();
    {
        std::lock_guard<std::mutex> lock(dl::gStatusMutex);
        dl::gLastSrPair = 0;
        dl::gDlssFailed = false;
    }
    dl::gLastSrEye = {};
    dl::gLastSrSubmit = 0;
    dl::gAfwSrSubmit = 0;
    dl::gEarlyGuides = {};
    dl::gWarmupTried = false;
    dl::gActiveTimer = nullptr;
    dl::gSrTimers = {};
    dl::gSrMs = {};
    dl::gSrSamples = dl::gSrTicks = 0;
}
void StereoDlssPrewarm(ID3D11DeviceContext* ctx, void* session, ID3D11Texture2D* source, unsigned width,
                       unsigned height) noexcept {
    if (!StereoDlssNeedsPrewarm() || !ctx || !source || !width || !height)
        return;
    D3D11_TEXTURE2D_DESC desc{};
    source->GetDesc(&desc);
    dl::gWarmupTried = true;
    if (!dl::SrColour(desc.Format))
        return;
    try {
        Microsoft::WRL::ComPtr<ID3D11Device> device;
        ctx->GetDevice(&device);
        dl::PrepareSr(device.Get(), session, {desc.Width, desc.Height, width, height, dl::gDlssMode == 2}, "front-end");
    } catch (const std::exception& error) {
        mevr::log::Warn("stereo DLSS: front-end preparation skipped: {}; retrying with gameplay dimensions",
                        error.what());
    }
}
void StereoDlssTiming(ID3D11DeviceContext* ctx, unsigned point) noexcept {
    using namespace dl;
    if (!gSrTiming || !ctx || point > 3)
        return;
    if (point == 0) {
        if (gActiveTimer && gActiveTimer->disjoint) {
            ctx->End(gActiveTimer->disjoint.Get());
            gActiveTimer->pending = false;
        }
        gActiveTimer = nullptr;
        bool const oneEye = gSrTimingOneEye;
        gSrTimingOneEye = false;
        if (++gSrTicks % 8 != 0)
            return;
        auto& t = gSrTimers[(gSrTicks / 8) % gSrTimers.size()];
        if (!t.disjoint) {
            ComPtr<ID3D11Device> device;
            ctx->GetDevice(&device);
            D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
            if (FAILED(device->CreateQuery(&q, &t.disjoint)))
                return;
            q.Query = D3D11_QUERY_TIMESTAMP;
            for (auto& stamp : t.stamp)
                if (FAILED(device->CreateQuery(&q, &stamp))) {
                    t = {};
                    return;
                }
        }
        if (t.pending) {
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT freq{};
            UINT64 v[4]{};
            constexpr UINT flags = D3D11_ASYNC_GETDATA_DONOTFLUSH;
            if (ctx->GetData(t.disjoint.Get(), &freq, sizeof(freq), flags) != S_OK)
                return;
            for (unsigned i = 0; i < 4; ++i)
                if ((t.mask & (1u << i)) && ctx->GetData(t.stamp[i].Get(), v + i, sizeof(v[i]), flags) != S_OK)
                    return;
            if (!freq.Disjoint && freq.Frequency && t.mask == (gDlssMode ? 15u : 9u)) {
                const double ms = 1000.0 / freq.Frequency;
                if (gDlssMode) {
                    gSrMs[0] += (v[1] - v[0]) * ms;
                    gSrMs[1] += (v[2] - v[1]) * ms;
                }
                gSrMs[2] += (v[3] - v[0]) * ms;
                gSrOneEyeSamples += t.oneEye ? 1u : 0u;
                if (++gSrSamples == 32) {
                    // AFW's frames (research/78 "AFW with DLSS"): one eye's guides and model, then the warp and the copies.
                    mevr::log::Info("stereo SR timing: mode {} guide {:.3f} reconstruct {:.3f} through eye copies "
                                    "{:.3f} ms (32 frames, {} of them one eye for the warp)",
                                    gDlssMode, gSrMs[0] / 32, gSrMs[1] / 32, gSrMs[2] / 32, gSrOneEyeSamples);
                    gSrSamples = 0;
                    gSrOneEyeSamples = 0;
                    gSrMs = {};
                }
            }
        }
        ctx->Begin(t.disjoint.Get());
        t.mask = 0;
        t.oneEye = oneEye;
        gActiveTimer = &t;
    }
    if (!gActiveTimer)
        return;
    ctx->End(gActiveTimer->stamp[point].Get());
    gActiveTimer->mask |= 1u << point;
    if (point == 3) {
        ctx->End(gActiveTimer->disjoint.Get());
        gActiveTimer->pending = true;
        gActiveTimer = nullptr;
    }
}
bool StereoDlssPair(const DepthLayerFrame& frame, ID3D11Texture2D* output[2]) noexcept {
    using namespace mevr;
    using namespace dl;
    auto* ctx = frame.context;
    if (!ctx || !frame.colour[0] || !frame.colour[1] || frame.colour[0] == frame.colour[1] ||
        !StereoDlssWanted() || !frame.worldIdentity || !gMayCapture || gThreads.mixed ||
        gThreads.present != GetCurrentThreadId() || gThreads.frame != gThreads.present ||
        (frame.pass0Eye != 0 && frame.pass0Eye != 1) || capture::HeldView(frame.gameMode))
        return false;
#if defined(MEVR_WITH_MAIN_MENU)
    if (host::main_menu::IsOpen())
        return false;
#endif
    try {
        D3D11_TEXTURE2D_DESC desc{};
        frame.colour[0]->GetDesc(&desc);
        // SDR scene colour only. Float/scRGB and sRGB-decoding views need a different colour contract.
        D3D11_TEXTURE2D_DESC second{};
        frame.colour[1]->GetDesc(&second);
        if (!SrColour(desc.Format) || second.Format != desc.Format)
            return false;
        const auto depth = capture::Take(frame, desc, GetTickCount64(), true);
        float scale{};
        if (!depth.matchedRasterPair || !depth.both || !depth.sizesMatch || !depth.haveTerms ||
            !host::metric_stereo::RenderScale(&scale))
            return false;
        const auto range = core::FromProjection(depth.terms, scale);
        if (!range.valid || range.reversed)
            return false;
        ComPtr<ID3D11Device> device;
        ctx->GetDevice(&device);
        if (!EnsurePipeline(device.Get()))
            return false;
        const dlss::Grid grid{desc.Width, desc.Height, frame.eyeWidth[0], frame.eyeHeight[0], gDlssMode == 2};
        PrepareSr(device.Get(), frame.session, grid, "gameplay");
        if (::mevr::host::mip_bias::Bias() != 0.f) ::mevr::host::mip_bias::Install(ctx);
        std::array<dlss::Input, 2> inputs{};
        bool reset = !gLastSrPair;
        {
            SavedState saved(ctx);
            ctx->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
            ctx->OMSetDepthStencilState(nullptr, 0);
            ctx->RSSetState(gPipe.raster.Get());
            ctx->IASetInputLayout(nullptr);
            ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            ctx->VSSetShader(gPipe.vs.Get(), nullptr, 0);
            for (int e = 0; e < 2; ++e) {
                int pass = e == frame.pass0Eye ? 0 : 1;
                auto& g = gEarlyGuides[e];
                g = gTemporal[e].Draw(device.Get(), frame, pass, depth.pass[pass], gFrames, gMotionEpoch, scale);
                if (!g.motion)
                    return false;
                inputs[e] = {g.colour, g.depthLuma, g.motion, g.jitter};
                inputs[e].forwardUv = depth.forwardUv[pass];
                reset = reset || g.previousPair != gLastSrPair;
            }
        }
        StereoDlssTiming(ctx, 1);
        auto pair = gSr->Evaluate(inputs, reset);
        StereoDlssTiming(ctx, 2);
        if (!gWalkFolder.empty()) {
            try {
                gWalkCapture.Sample(ctx, pair, gWalkFolder, mevr::host::testloop::ReplayDrivesInputs(), frame.captureSequence, gWalkFullView);
            } catch (const std::exception& error) {
                mevr::log::Warn("stereo walk capture stopped: {}", error.what());
                gWalkCapture.Abort();
                gWalkFolder.clear();
            }
        }
        for (int e = 0; e < 2; ++e) {
            int const pass = e == frame.pass0Eye ? 0 : 1;
            output[pass] = pair[e];
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
            mevr::host::testloop::OnDlssEye(e, frame.colour[pass], pair[e]);
#endif
            gEarlyGuides[e].dlssMode = gDlssMode;
        }
        if (!gLastSrPair)
            log::Info("stereo DLSS: both model outputs supplied to the eye copy, pair {}", frame.captureSequence);
        {
            std::lock_guard lock(gStatusMutex);
            gLastSrPair = frame.captureSequence;
        }
        gLastSrSubmit = gFrames;
        return true;
    } catch (const std::exception& error) {
        StereoDlssTiming(ctx, 3);
        gSr.reset();
        {
            std::lock_guard lock(gStatusMutex);
            gDlssFailed = true;
        }
        ::mevr::host::mip_bias::SetBias(0.f);   // the bias is DLSS's: a picture without it samples as the game does
        log::Warn("stereo DLSS: using spatial eye copies for this session: {}", error.what());
        mevr::d3d11::video_memory::Failed(nullptr, "stereo DLSS");
        return false;
    }
}
#endif

bool TemporalGuidesWanted() noexcept {
    return dl::gSettings.temporalGuides && dl::gSettings.on && (!dl::gSettings.handToRuntime || dl::gInstanceHas) && !dl::gFaulted;
}

void TemporalRasterOffset(float ndc[2]) noexcept {
    ndc[0] = ndc[1] = 0;
    if (!TemporalGuidesWanted() || !dl::gSettings.temporalJitter || !dl::gGuidesDrawn || !dl::gExpectW || !dl::gExpectH) return;
    bool alternate = false;   // ME2's alternate frame warping reconstructs one eye a frame (research/78 "AFW with DLSS")
#if defined(MEVR_STEREO_NGX)
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    alternate = dl::gAfwSrSubmit && dl::gFrames - dl::gAfwSrSubmit <= 1 && dl::AlternateEyeSrWanted();
#endif
    if (dl::gDlssMode && !alternate && (dl::gDlssFailed || !dl::gLastSrPair || dl::gFrames - dl::gLastSrSubmit > 1)) return;
#endif
    // Halton(2,3) samples, centred on a render pixel. Both eyes share one phase. With the eyes reconstructed in turn, the phase
    // moves every second frame: each eye then walks all of them (every second sample alone covers half the pixel in x). Eight
    // phases at DLAA; under an upscaling tier NVIDIA's 8 x (output / render)^2, so each output pixel still gets its eight
    // samples (Quality 18, Balanced 24, Performance 32; research/78 "Exhausting DLSS").
    unsigned phases = 8;
#if defined(MEVR_STEREO_NGX)
    if (dl::gDlssMode && dl::gSrGrid.width && dl::gSrGrid.targetWidth > dl::gSrGrid.width) {
        float const ratio = static_cast<float>(dl::gSrGrid.targetWidth) / static_cast<float>(dl::gSrGrid.width);
        phases = std::clamp(static_cast<unsigned>(std::lround(8.f * ratio * ratio)), 8u, 72u);
    }
#endif
    auto halton = [](unsigned index, unsigned base) {
        float result = 0.f, fraction = 1.f;
        for (; index; index /= base) {
            fraction /= static_cast<float>(base);
            result += fraction * static_cast<float>(index % base);
        }
        return result;
    };
    unsigned const phase = static_cast<unsigned>((alternate ? dl::gFrames / 2 : dl::gFrames) % phases);
    ndc[0] = 2*(halton(phase + 1, 2) - .5f)/dl::gExpectW;
    ndc[1] = -2*(halton(phase + 1, 3) - .5f)/dl::gExpectH;
}

bool DepthLayerWanted() noexcept {
    dl::LoadSettings();
    return dl::gSettings.on;
}

void DepthLayerInstance(bool enabled) noexcept {
    dl::LoadSettings();
    dl::gInstanceHas = enabled && dl::gSettings.on;
    auto maybeCaptureOnly = []() {
        // The power VFX's own capture (research/86 section 9.8): only where the game's capture offers its depth to them.
        bool wanted = mevr::host::vfx::Enabled();
#if defined(MEVR_WITH_HALCYON_LE2)
        wanted = wanted || mevr::host::skycar::Installed();
#endif
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
        wanted = wanted || dl::gSettings.alternateFrameWarp != 0;
#endif
        if (dl::capture::OffersPeek() && wanted && mevr::host::render_levers::DepthTapsHooked()) {
            dl::gCaptureOnly = true;
            dl::capture::Install(true);
            mevr::log::Info("depth layer: capture only, the eyes' world depth is copied for active effects");
            return true;
        }
        return false;
    };
    if (!dl::gSettings.on) {
        maybeCaptureOnly();
        return;
    }
    if (dl::gSettings.handToRuntime && !dl::gInstanceHas) {
        mevr::log::Warn("depth layer: [Stereo] submitDepth = 1, but the runtime doesn't list {}: no depth is submitted", dl::kExtension);
        if (dl::gSettings.temporalGuides) {
            // Keep internal depth capture + motion-vector/temporal-guide pass active for DLSS without XR depth submission.
            dl::gSettings.handToRuntime = false;
            dl::capture::Install(true);
            mevr::log::Info("depth layer: keeping depth capture active for DLSS Super Resolution without runtime depth submission");
        } else if (!maybeCaptureOnly()) {
            dl::capture::Install(false);
        }
        return;
    }
    bool const active = dl::gSettings.on && (!dl::gSettings.handToRuntime || dl::gInstanceHas);
    dl::capture::Install(active);
    if (!dl::gSettings.handToRuntime && !dl::gInstanceHas) {
        mevr::log::Info("depth layer: {} not listed by runtime; depth capture stays active for DLSS Super Resolution alone", dl::kExtension);
    }
}

bool DepthLayerActive() noexcept {
    return (dl::gSettings.on && (!dl::gSettings.handToRuntime || dl::gInstanceHas) && !dl::gFaulted) ||
           (dl::gCaptureOnly && !dl::gFaulted);
}

void DepthLayerSubmit(const DepthLayerFrame& frame, void* views) noexcept {
    if (!dl::gSettings.on || (dl::gSettings.handToRuntime && !dl::gInstanceHas)) {
        if (dl::gCaptureOnly) {
            __try {
                dl::CaptureOnly(frame);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                dl::gFaulted = true;
            }
            dl::capture::EndFrame();
        }
        return;
    }
    __try {
        dl::Submit(frame, static_cast<XrCompositionLayerProjectionView*>(views));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dl::gFaulted = true;
    }
    dl::capture::EndFrame();
    dl::ScheduleSample();
}

} // namespace MevrSeams
