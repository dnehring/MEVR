// SPDX-License-Identifier: MIT
// Per-eye depth with the world's projection layer, LE1 (plugin/DepthLayer.hpp, core/vr/DepthLayer, research/78).
//
// Render thread throughout: the taps run inside the frame's eye render (FSceneRenderer::Render, through plugin/DrawReplay
// and plugin/RenderLevers), the submit inside the host's Present callback; the game's D3D11 device is single-threaded and
// both run on its rendering thread. That thread changes (UE3 restarts it around a level load): core::ThreadFollow follows
// the Present's, drops the captures when it moves, and only a tap of a frame on another thread than its Present stands
// that frame down (research/78 section 6.2).

#include "plugin/DepthLayer.hpp"

#include "core/Log.hpp"
#include "core/PngFile.hpp"
#include "core/vr/DepthLayer.hpp"
#include "core/vr/ImageConvert.hpp"
#include "core/vr/SettingsFile.hpp"
#include "halcyon/le1/mevr_bridge.h"
#include "plugin/DrawReplay.hpp"
#include "plugin/MetricStereo.hpp"
#include "plugin/RenderLevers.hpp"
#include "plugin/Renderer.hpp"
#include "plugin/Swapchains.hpp"
#include "plugin/TestLoop.hpp"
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
namespace core = vr::depth_layer;

constexpr char const* kExtension = "XR_KHR_composition_layer_depth";
constexpr std::uint64_t kLogEveryMs = 10000;
constexpr std::uint64_t kCaptureFreshMs = 100;   // a frame's depth older than this belongs to another frame
constexpr int kTapLogFrames = 3;                 // the first frames' clear sequences, logged whole (and the first gameplay frames')

// ---- Settings (%LOCALAPPDATA%\MEVR\settings.ini, read once) -----------------------------------------------------------
struct Settings {
    bool loaded = false;
    bool on = false;
    double infiniteM = 10000.0;       // [Stereo] depthInfiniteM: the stand-in for an infinite plane; 0 submits +inf
    core::Source source = core::Source::Compose;   // [Stereo] depthSource = auto | final | world
    int worldClear = 2;               // [Stereo] depthWorldClear: the scene depth's clear the world is copied before (1-based)
    // [Stereo] depthWorld = foreground | clear (research/78 run 3): where each eye's world depth is copied. foreground (the
    // default): when the first eye's foreground pass begins (RenderLevers' foreground hook) and at the same draw of the
    // replay; clear: before the scene depth's clear number depthWorldClear (DEP1's rule; LE1's tail has only one).
    bool worldAtForeground = true;
};
Settings gSettings;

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
    gSettings.infiniteM = static_cast<double>(vr::settings_file::Int(L"Stereo", L"depthInfiniteM", 10000, path.c_str()));
    wchar_t text[32]{};
    vr::settings_file::String(L"Stereo", L"depthSource", L"auto", text, 32, path.c_str());
    std::wstring const s(text);
    gSettings.source = s == L"final" ? core::Source::FinalOnly : s == L"world" ? core::Source::WorldOnly : core::Source::Compose;
    gSettings.worldClear = std::clamp(static_cast<int>(vr::settings_file::Int(L"Stereo", L"depthWorldClear", 2, path.c_str())), 1, 16);
    wchar_t world[32]{};
    vr::settings_file::String(L"Stereo", L"depthWorld", L"foreground", world, 32, path.c_str());
    gSettings.worldAtForeground = std::wstring(world) != L"clear";
    if (gSettings.on) {
        log::Info("depth layer: [Stereo] submitDepth = 1 (a development spike, research/78): the world copied {}, depth source {}, "
                  "an infinite plane submitted as {}",
            gSettings.worldAtForeground ? std::string("when the first eye's foreground pass begins (and at its draw in the replay)")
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
int gGameplayFramesLogged = 0;

// A log line that could come every frame: at most `max` a 10 s window, the rest counted in the 10 s line.
struct Limited {
    int logged = 0;
    std::uint64_t quiet = 0;
};
bool Allow(Limited& l, int max) {
    if (l.logged < max) {
        ++l.logged;
        return true;
    }
    ++l.quiet;
    return false;
}
Limited gVerdictLog, gSourceLog, gThreadLog, gChainLog;

// ---- The frame's captures (taps) --------------------------------------------------------------------------------
struct Copy {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    D3D11_TEXTURE2D_DESC desc{};
};

struct Pass {
    ComPtr<ID3D11Resource> scene;   // the first depth clear's texture this frame (the scene's)
    D3D11_TEXTURE2D_DESC sceneDesc{};
    int sceneClears = 0;            // depth clears of it in this pass
    int otherClears = 0;
    bool world = false;             // the world's depth, copied before its second clear
    float foregroundClear = 0.0f;   // that clear's value
    bool final = false;             // the depth at the render's end
    bool record = false;            // this frame's clears are logged
    std::string sequence;           // the clears in order (logged for the first frames)
    float firstClear = 1.0f;        // the scene depth's first clear value (the far value: the foreground's clear, compose)
    bool haveClear = false;
    bool foregroundClearSeen = false;
    int draws = 0;                  // draws of this pass so far (the draw tap's ordinal)
    int worldAtDraw = -1;           // the draw the world was copied before
    void const* worldFrom = nullptr, * finalFrom = nullptr;   // the copied textures (identity only, logged)
    // Run 3's census: every depth target this pass's draws bind (research/78 section 3.2), on census frames.
    struct Target {
        void const* resource = nullptr;
        ComPtr<ID3D11Texture2D> texture;
        UINT width = 0, height = 0, samples = 0;
        int format = 0;
        int draws = 0, first = -1, last = -1;
    };
    std::vector<Target> targets;
    int drawsWithoutDepth = 0;
};
Pass gPass[2];
int gForegroundMark = -1;             // the first eye's draws before its foreground pass began, this frame
ComPtr<ID3D11Texture2D> gSceneDepth;  // the depth the first eye's draws bind most (learned on census frames)
bool gCensus = false;                 // this frame's draws are counted per depth target
bool gCensusDue = false;              // once a 10 s window
int gCensusLogged = 0;                // gameplay census frames logged (the first three)
std::string gCensusLabel;
Copy gWorld[2], gFinal[2];
core::Terms gTerms;
bool gHaveTerms = false;
bool gReplayFailed = false;
bool gFrameDone = false;            // the last eye render finished (phase 1 or 2): the next first-eye clear is a new frame's
std::uint64_t gCapturedMs = 0;
UINT gExpectW = 0, gExpectH = 0;    // the colour source's size, from the last submit (the scene depth's)
int gTapFramesLogged = 0;
std::uint64_t gFrames = 0;
core::SourceChoice gLastChoice[2];
bool gHaveChoice = false;
std::uint64_t gCopies = 0, gCopyBytes = 0;

struct Family {
    DXGI_FORMAT copy = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
};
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

// Whether this frame's clears are recorded for the log: the session's first frames, then the first gameplay frames'
// (the front end's tail differs from gameplay's).
bool RecordSequence() {
    return gTapFramesLogged < kTapLogFrames || (gGameplayFramesLogged < kTapLogFrames && gLastGameplay);
}

// The texture an eye's depth is copied from: the one its draws bind most (run 3's census) when it has the colour's size,
// else the scene depth's clear saw.
ComPtr<ID3D11Resource> SceneSource(int pass, D3D11_TEXTURE2D_DESC& desc) {
    if (gSceneDepth != nullptr) {
        gSceneDepth->GetDesc(&desc);
        if (gExpectW == 0 || (desc.Width == gExpectW && desc.Height == gExpectH)) {
            return gSceneDepth;
        }
    }
    Pass const& p = gPass[pass].scene != nullptr ? gPass[pass] : gPass[0];
    desc = p.sceneDesc;
    return p.scene;
}

void CopyWorld(ID3D11DeviceContext* context, int pass) {
    Pass& p = gPass[pass];
    if (context == nullptr) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc{};
    ComPtr<ID3D11Resource> src = SceneSource(pass, desc);
    if (src == nullptr) {
        // Nothing learned yet and no clear before this point (the foreground's clear comes after it, run 4): the depth
        // target bound now, if it has the colour's size.
        ComPtr<ID3D11DepthStencilView> dsv;
        context->OMGetRenderTargets(0, nullptr, &dsv);
        ComPtr<ID3D11Resource> bound;
        ComPtr<ID3D11Texture2D> texture;
        if (dsv != nullptr) {
            dsv->GetResource(&bound);
        }
        if (bound != nullptr && SUCCEEDED(bound.As(&texture))) {
            texture->GetDesc(&desc);
            if (desc.SampleDesc.Count == 1 && (gExpectW == 0 ? desc.Width >= 512 : (desc.Width == gExpectW && desc.Height == gExpectH))) {
                src = bound;
            }
        }
    }
    if (src == nullptr) {
        return;
    }
    p.world = CopyInto(context, gWorld[pass], src.Get(), desc);
    p.worldAtDraw = p.draws;
    p.worldFrom = src.Get();
    p.foregroundClear = p.haveClear ? p.firstClear : gPass[0].haveClear ? gPass[0].firstClear : 1.0f;
}

void CensusDraw(ID3D11DeviceContext* context, Pass& p, int ordinal) {
    ComPtr<ID3D11DepthStencilView> dsv;
    context->OMGetRenderTargets(0, nullptr, &dsv);
    if (dsv == nullptr) {
        ++p.drawsWithoutDepth;
        return;
    }
    ComPtr<ID3D11Resource> resource;
    dsv->GetResource(&resource);
    for (Pass::Target& t : p.targets) {
        if (t.resource == resource.Get()) {
            ++t.draws;
            t.last = ordinal;
            return;
        }
    }
    if (p.targets.size() >= 16) {
        return;
    }
    Pass::Target t;
    t.resource = resource.Get();
    if (SUCCEEDED(resource.As(&t.texture))) {
        D3D11_TEXTURE2D_DESC d{};
        t.texture->GetDesc(&d);
        t.width = d.Width;
        t.height = d.Height;
        t.samples = d.SampleDesc.Count;
        t.format = static_cast<int>(d.Format);
    }
    t.draws = 1;
    t.first = t.last = ordinal;
    p.targets.push_back(std::move(t));
}

std::string CensusText(Pass const& p) {
    std::string out = std::format("{} draws ({} without a depth target):", p.draws, p.drawsWithoutDepth);
    for (Pass::Target const& t : p.targets) {
        out += std::format(" [{} {}x{} fmt {} x{}: {} draws #{}-#{}{}{}{}]", t.resource, t.width, t.height, t.format, t.samples,
            t.draws, t.first, t.last, t.resource == p.scene.Get() ? ", cleared" : "", t.resource == p.worldFrom ? ", world copied" : "",
            t.resource == p.finalFrom ? ", final copied" : "");
    }
    out += std::format("; world {} at draw {}, final {}", p.worldFrom, p.worldAtDraw, p.finalFrom);
    return out;
}

// End of a census frame: log it (the first three gameplay ones, then once a 10 s window) and learn the scene depth.
void EndCensus() {
    if (!gCensus) {
        return;
    }
    Pass const& p = gPass[0];
    Pass::Target const* best = nullptr;
    for (Pass::Target const& t : p.targets) {
        bool const sized = gExpectW == 0 ? t.width >= 512 : (t.width == gExpectW && t.height == gExpectH);
        if (t.texture != nullptr && sized && t.samples == 1 && FamilyOf(static_cast<DXGI_FORMAT>(t.format)).copy != DXGI_FORMAT_UNKNOWN &&
            (best == nullptr || t.draws > best->draws)) {
            best = &t;
        }
    }
    ComPtr<ID3D11Texture2D> const learned = best != nullptr ? best->texture : nullptr;
    bool const changed = learned.Get() != gSceneDepth.Get();
    gSceneDepth = learned;
    log::Info("depth layer: depth targets ({}): first eye {} | replay {}; foreground began at draw {}; the scene depth {} ({}){}; "
              "the copies' format {} read as {}",
        gCensusLabel, CensusText(gPass[0]), CensusText(gPass[1]), gForegroundMark, static_cast<void const*>(gSceneDepth.Get()),
        best != nullptr ? std::format("{} draws", best->draws) : std::string("none of the colour's size: the cleared one"),
        changed ? ", changed" : "", static_cast<int>(gFinal[0].desc.Format), static_cast<int>(FamilyOf(gFinal[0].desc.Format).view));
}

// A new frame's first eye began before the last one was submitted (a Present that didn't reach the submit): its captures
// start over, never mixed with the last frame's.
void ResetPasses() {
    for (Pass& p : gPass) {
        std::string sequence = std::move(p.sequence);
        p = Pass{};
        p.sequence = std::move(sequence);
    }
    gReplayFailed = false;
    gFrameDone = false;
}

void DepthClearTap(ID3D11DeviceContext* context, ID3D11DepthStencilView* view, unsigned flags, float depth, int pass) {
    if (gFaulted || pass < 0 || pass > 1 || context == nullptr || view == nullptr) {
        return;
    }
    if (!gThreads.Tap(GetCurrentThreadId())) {
        return;   // a new Present thread's first frame, or a stray: the submit says which
    }
    if (pass == 0 && gFrameDone) {
        ResetPasses();
    }
    bool const record = RecordSequence();
    if (!gMayCapture && !record) {
        return;   // this frame can't carry depth: nothing to look at
    }
    __try {
        // Run 4: the foreground's depth clear comes right after the first eye's foreground mark; in the replay the world
        // is copied before it (at the draw after it, it was already 1.0).
        if (pass == 1 && gMayCapture && gSettings.worldAtForeground && gSettings.source != core::Source::FinalOnly &&
            core::ReplayWorldCopyDue(gPass[1].draws, gForegroundMark, gPass[1].world)) {
            CopyWorld(context, 1);
        }
        [&] {
            ComPtr<ID3D11Resource> resource;
            view->GetResource(&resource);
            ComPtr<ID3D11Texture2D> texture;
            if (resource == nullptr || FAILED(resource.As(&texture))) {
                return;
            }
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            Pass& p = gPass[pass];
            bool const sizeOk = gExpectW != 0 ? (desc.Width == gExpectW && desc.Height == gExpectH) : desc.Width >= 512;
            char const* role = "other";
            bool scene = false;
            if (p.scene == nullptr && sizeOk && desc.SampleDesc.Count == 1) {
                p.scene = resource;
                p.sceneDesc = desc;
                p.sceneClears = 1;
                p.firstClear = depth;
                p.haveClear = true;
                role = "scene, first";
                scene = true;
            } else if (p.scene != nullptr && p.scene.Get() == resource.Get()) {
                ++p.sceneClears;
                role = "scene";
                scene = true;
            } else {
                ++p.otherClears;
            }
            // Before the foreground's clear (by default the scene depth's second): the world's depth. With depthWorldClear = 1
            // the first clear's content is the last frame's: only for a tail whose first clear is already the foreground's.
            // Never for depthSource = final, nor on a frame the gate rules out.
            if (scene && !p.world && !gSettings.worldAtForeground &&
                core::TakesWorldCopy(gSettings.source, p.sceneClears, gSettings.worldClear)) {
                if (gMayCapture) {
                    p.world = CopyInto(context, gWorld[pass], resource.Get(), desc);
                    p.foregroundClear = depth;
                    role = p.world ? "scene, the world copied" : "scene, the copy failed";
                } else {
                    role = "scene, the world's clear (no copy: this frame carries no depth)";
                }
            }
            // The first scene clear after the world was copied is the foreground's: compose against its value.
            if (scene && p.world && gSettings.worldAtForeground && !p.foregroundClearSeen) {
                p.foregroundClear = depth;
                p.foregroundClearSeen = true;
                role = "scene, the foreground's (the world copied before it)";
            }
            if (record) {
                p.record = true;
            }
            if (record && p.sequence.size() < 600) {
                p.sequence += std::format("[{}x{} fmt {} depth {:.3f} flags {} {}] ", desc.Width, desc.Height,
                    static_cast<int>(desc.Format), depth, flags, role);
            }
        }();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gFaulted = true;
        gFaultWhere = "a depth clear's tap";
    }
}

void DepthDrawTap(ID3D11DeviceContext* context, int pass) {
    if (gFaulted || pass < 0 || pass > 1 || context == nullptr || !gThreads.Tap(GetCurrentThreadId())) {
        return;
    }
    if (pass == 0 && gFrameDone) {
        ResetPasses();
    }
    __try {
        [&] {
            Pass& p = gPass[pass];
            int const ordinal = p.draws++;
            if (gCensus) {
                CensusDraw(context, p, ordinal);
            }
            // The replay's draw where the first eye's foreground began: the world's depth of the second eye, before it.
            if (pass == 1 && gMayCapture && gSettings.worldAtForeground && gSettings.source != core::Source::FinalOnly &&
                core::ReplayWorldCopyDue(ordinal, gForegroundMark, p.world)) {
                CopyWorld(context, 1);
            }
        }();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gFaulted = true;
        gFaultWhere = "a draw's tap";
    }
}

void EyeRenderTap(int phase, float const* projection) {
    if (gFaulted || !gThreads.Tap(GetCurrentThreadId())) {
        return;
    }
    __try {
        [&] {
            ComPtr<ID3D11DeviceContext> context;
            if (ID3D11DeviceContext* c = draw_replay::Context()) {
                context = c;
            }
            if (phase == 3) {   // the first eye's foreground pass begins: the world's depth is whole (run 3)
                if (gFrameDone) {
                    ResetPasses();
                }
                gForegroundMark = gPass[0].draws;
                if (gMayCapture && gSettings.worldAtForeground && gSettings.source != core::Source::FinalOnly && !gPass[0].world) {
                    CopyWorld(context.Get(), 0);
                }
                return;
            }
            if (phase == 2) {
                gReplayFailed = true;
                gFrameDone = true;
                return;
            }
            gFrameDone = phase == 1;
            int const pass = phase == 0 ? 0 : 1;
            if (phase == 0 && projection != nullptr) {
                gTerms = core::TermsOf(projection);
                gHaveTerms = true;
            }
            // The replay clears the same scene depth; if its clears weren't seen, the first eye's texture is the one.
            Pass& p = gPass[pass];
            // A replay with no draw after the foreground's mark: its world is its end.
            if (phase == 1 && gMayCapture && gSettings.worldAtForeground && gSettings.source != core::Source::FinalOnly &&
                core::ReplayWorldCopyDue(p.draws, gForegroundMark, p.world)) {
                CopyWorld(context.Get(), 1);
            }
            D3D11_TEXTURE2D_DESC desc{};
            ComPtr<ID3D11Resource> const scene = SceneSource(pass, desc);
            if (context == nullptr || scene == nullptr || !gMayCapture) {
                return;   // no copy on a frame that can't carry depth (research/78 section 6.1)
            }
            p.final = CopyInto(context.Get(), gFinal[pass], scene.Get(), desc);
            p.finalFrom = scene.Get();
            gCapturedMs = GetTickCount64();
        }();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gFaulted = true;
        gFaultWhere = "the eye render's tap";
    }
}

void ResetCapture() {
    bool const recorded = gPass[0].record || gPass[1].record;
    if (recorded && (!gPass[0].sequence.empty() || !gPass[1].sequence.empty())) {
        std::string label;
        if (gTapFramesLogged < kTapLogFrames) {
            label = std::format("frame {}", ++gTapFramesLogged);
        } else if (gGameplayFramesLogged < kTapLogFrames && gLastGameplay) {
            label = std::format("gameplay frame {}", ++gGameplayFramesLogged);
        }
        if (!label.empty()) {
            log::Info("depth layer: {} depth clears: first eye {}| replay {}", label,
                gPass[0].sequence.empty() ? "none " : gPass[0].sequence, gPass[1].sequence.empty() ? "none" : gPass[1].sequence);
        }
    }
    EndCensus();
    for (Pass& p : gPass) {
        p = Pass{};
    }
    gReplayFailed = false;
    gFrameDone = false;
    gForegroundMark = -1;
    // The next frame's census: the first three gameplay frames that may carry depth, then one a 10 s window, and a
    // snapshot's frame.
    gCensus = false;
    if (gMayCapture) {
        if (gCensusLogged < kTapLogFrames) {
            gCensusLabel = std::format("gameplay frame {}", ++gCensusLogged);
            gCensus = true;
        } else if (gCensusDue) {
            gCensusLabel = "the 10 s sample";
            gCensus = true;
            gCensusDue = false;
        } else if (!testloop::ArmedSnapshotStamp().empty() && testloop::ArmedSnapshotStamp() != gCensusLabel) {
            gCensusLabel = testloop::ArmedSnapshotStamp();
            gCensus = true;
        }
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
        ComPtr<ID3D11Query> disjoint, begin, end;
        bool pending = false;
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
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11ShaderResourceView> srv[2];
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
        c->PSGetShader(&ps, nullptr, nullptr);
        ID3D11ShaderResourceView* s[2]{};
        c->PSGetShaderResources(0, 2, s);
        srv[0].Attach(s[0]);
        srv[1].Attach(s[1]);
        c->PSGetConstantBuffers(0, 1, &cb);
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
        c->PSSetShader(ps.Get(), nullptr, 0);
        ID3D11ShaderResourceView* s[2] = {srv[0].Get(), srv[1].Get()};
        c->PSSetShaderResources(0, 2, s);
        ID3D11Buffer* b = cb.Get();
        c->PSSetConstantBuffers(0, 1, &b);
    }
};

double gGpuMsSum = 0.0;
unsigned gGpuSamples = 0;

void ReadTimings(ID3D11DeviceContext* c) {
    for (auto& t : gPipe.timings) {
        if (!t.pending || t.disjoint == nullptr) {
            continue;
        }
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
        UINT64 b = 0, e = 0;
        if (c->GetData(t.disjoint.Get(), &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            c->GetData(t.begin.Get(), &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            c->GetData(t.end.Get(), &e, sizeof(e), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
            continue;
        }
        t.pending = false;
        if (!dj.Disjoint && dj.Frequency != 0 && e >= b) {
            gGpuMsSum += static_cast<double>(e - b) * 1000.0 / static_cast<double>(dj.Frequency);
            ++gGpuSamples;
        }
    }
}

// ---- Snapshots: the submitted depth and the colour it goes with ----------------------------------------------------
struct Staged {
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC desc{};
};
struct Shot {
    std::string stamp;
    int presents = 0;
    Staged depth[2];          // per eye: the submitted slice (or the wide image, eye 0 only)
    Staged colour[2];         // per eye: the colour source the eye blit took
    bool wide = false;
    std::uint32_t eyeWidth = 0, eyeHeight = 0;
    core::Range submitted;
    DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN;
};
std::unique_ptr<Shot> gShot;
std::string gLastShotStamp;

struct Image {
    int width = 0, height = 0, format = 0;
    std::vector<std::uint8_t> bytes;
    std::size_t pitch = 0;
};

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
        out = {};
        return false;
    }
    out.desc = d;
    c->CopySubresourceRegion(out.texture.Get(), 0, 0, 0, 0, source, subresource, nullptr);
    return true;
}

bool MapInto(ID3D11DeviceContext* c, Staged& s, Image& out) {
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
    core::Alignment alignment;
    int sourceWidth = 0, sourceHeight = 0;
    std::string error;
};

// Worker thread: one eye's PNG and its alignment against the colour source.
ShotResult WriteEye(std::filesystem::path const& dir, std::string const& stamp, char const* eyeName, Image const& depth, int xOffset,
                    int eyeWidth, int eyeHeight, Image const& colour, core::Range const& range) {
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
        return r;
    }
    r.sourceWidth = sw;
    r.sourceHeight = sh;
    std::vector<float> distance(static_cast<std::size_t>(sw) * sh), luma(static_cast<std::size_t>(sw) * sh);
    std::vector<std::uint32_t> row(static_cast<std::size_t>(sw));
    vr::image::Options options;
    options.opaque = true;
    int const bpp = vr::image::BytesPerPixel(colour.format);
    for (int y = 0; y < sh; ++y) {
        int const dy = std::min(eyeHeight - 1, static_cast<int>((static_cast<long long>(2 * y + 1) * eyeHeight) / (2LL * sh)));
        for (int x = 0; x < sw; ++x) {
            int const dx = std::min(eyeWidth - 1, static_cast<int>((static_cast<long long>(2 * x + 1) * eyeWidth) / (2LL * sw)));
            distance[static_cast<std::size_t>(y) * sw + x] = static_cast<float>(core::DistanceOfDepth(range, DepthTexel(depth, dx + xOffset, dy)));
        }
        if (bpp == 0 || !vr::image::ConvertRow(colour.format, colour.bytes.data() + static_cast<std::size_t>(y) * colour.pitch, sw, options,
                            row.data())) {
            r.error += (r.error.empty() ? "" : "; ") + std::format("colour format {} not converted", colour.format);
            return r;
        }
        for (int x = 0; x < sw; ++x) {
            std::uint32_t const p = row[static_cast<std::size_t>(x)];
            luma[static_cast<std::size_t>(y) * sw + x] =
                (0.2126f * static_cast<float>(p & 0xFFu) + 0.7152f * static_cast<float>((p >> 8) & 0xFFu) +
                 0.0722f * static_cast<float>((p >> 16) & 0xFFu)) / 255.0f;
        }
    }
    r.alignment = core::EdgeAlignment(distance, luma, sw, sh, 3);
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

void FinishShot(ID3D11DeviceContext* c) {
    if (gShot == nullptr || ++gShot->presents < 3) {
        return;
    }
    auto job = std::make_shared<std::array<Image, 4>>();
    bool ok = true;
    int const depthImages = gShot->wide ? 1 : 2;
    for (int e = 0; e < depthImages; ++e) {
        ok = MapInto(c, gShot->depth[e], (*job)[e]) && ok;
    }
    for (int e = 0; e < 2; ++e) {
        MapInto(c, gShot->colour[e], (*job)[2 + e]);   // optional
    }
    if (!ok && gShot->presents < 30) {
        return;   // not ready yet: the next Present tries again
    }
    std::string const stamp = gShot->stamp;
    bool const wide = gShot->wide;
    int const ew = static_cast<int>(gShot->eyeWidth), eh = static_cast<int>(gShot->eyeHeight);
    core::Range const range = gShot->submitted;
    gShot.reset();
    if (!ok) {
        log::Warn("depth layer: snapshot {}: the depth copies couldn't be read", stamp);
        return;
    }
    std::filesystem::path const dir(testloop::SnapshotFolder());
    std::thread([job, stamp, wide, ew, eh, range, dir] {
        (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);   // WIC
        char const* const names[2] = {"left", "right"};
        std::string eyes, errors;
        for (int e = 0; e < 2; ++e) {
            Image const& depth = wide ? (*job)[0] : (*job)[e];
            ShotResult const r = WriteEye(dir, stamp, names[e], depth, wide ? e * ew : 0, ew, eh, (*job)[2 + e], range);
            eyes += std::format("{}{{\"eye\": \"{}\", \"file\": {}, \"colourSource\": [{}, {}], \"alignment\": {}}}", e == 0 ? "" : ", ",
                names[e], r.file.empty() ? "null" : "\"" + r.file + "\"", r.sourceWidth, r.sourceHeight, AlignmentJson(r.alignment));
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
    bool wide = false;
    std::uint32_t eyeWidth = 0;
};
std::unique_ptr<Sample> gSample;

void FinishSample(ID3D11DeviceContext* c) {
    if (gSample == nullptr || ++gSample->presents < 3) {
        return;
    }
    auto images = std::make_shared<std::array<Image, 6>>();
    bool ready = true;
    for (int i = 0; i < 6; ++i) {
        if (gSample->items[i].texture != nullptr && !MapInto(c, gSample->items[i], (*images)[i])) {
            ready = false;
        }
    }
    if (!ready && gSample->presents < 30) {
        return;
    }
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
        log::Info("depth layer: depth values ({}): first eye world {} final {} | replay world {} final {} | submitted left {} right {}",
            label, ValuesText(v[0]), ValuesText(v[1]), ValuesText(v[2]), ValuesText(v[3]), ValuesText(v[4]), ValuesText(v[5]));
    }).detach();
}

// On a census frame (Submit, after the pass): stage the frame's copies and, if drawn, the submitted slices.
void StartSample(ID3D11Device* device, ID3D11DeviceContext* c, ID3D11Texture2D* image, MELEVR::MevrBridge::DepthLayerFrame const& frame) {
    if (gSample != nullptr || device == nullptr) {
        return;
    }
    auto sample = std::make_unique<Sample>();
    sample->label = gCensusLabel;
    for (int pass = 0; pass < 2; ++pass) {
        if (gPass[pass].world && gWorld[pass].texture != nullptr) {
            Stage(device, c, gWorld[pass].texture.Get(), 0, sample->items[pass * 2], DXGI_FORMAT_UNKNOWN);
        }
        if (gPass[pass].final && gFinal[pass].texture != nullptr) {
            Stage(device, c, gFinal[pass].texture.Get(), 0, sample->items[pass * 2 + 1], DXGI_FORMAT_UNKNOWN);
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

void StartShot(ID3D11Device* device, ID3D11DeviceContext* c, ID3D11Texture2D* image, MELEVR::MevrBridge::DepthLayerFrame const& frame,
               core::Range const& submitted) {
    std::string const stamp = testloop::ArmedSnapshotStamp();
    if (stamp.empty() || stamp == gLastShotStamp || gShot != nullptr) {
        return;
    }
    gLastShotStamp = stamp;
    auto shot = std::make_unique<Shot>();
    shot->stamp = stamp;
    shot->wide = gChain.layout == Layout::Wide;
    shot->eyeWidth = gChain.width;
    shot->eyeHeight = gChain.height;
    shot->submitted = submitted;
    DXGI_FORMAT const staging = FamilyOf(gChain.format).copy;
    for (int e = 0; e < (shot->wide ? 1 : 2); ++e) {
        Stage(device, c, image, D3D11CalcSubresource(0, static_cast<UINT>(e), 1), shot->depth[e], staging);
    }
    for (int e = 0; e < 2; ++e) {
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
std::mutex gStatusMutex;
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
    log::Info("depth layer: {} of {} frames with depth in 10 s{}{}; {} {}x{} {}; range {} (exact: nearZ {}, farZ {}, {}{}, depths {:.7f}..{:.7f}; scale {:.1f} units/m, "
              "P[10] {:.7f} P[11] {:.7f} P[14] {:.7f} P[15] {:.7f}), round trip {:.2f}% worst at {:.0f} m; world copies {} frames; resample pass {:.3f} ms GPU; "
              "copies {} ({:.0f} MB, {:.3f} ms GPU a frame); Present thread {} (this session: {} changes, {} frames with a tap on another thread){}",
        s.windowSubmitted, s.windowFrames, reasons.empty() ? "" : ": without, ", reasons,
        gChain.handle != XR_NULL_HANDLE ? "swapchain" : "no swapchain", gChain.width, gChain.height,
        gChain.layout == Layout::Wide ? "side by side" : "two slices",
        s.submittedRange.valid ? std::format("nearZ {} farZ {}", m(s.submittedRange.nearZ), m(s.submittedRange.farZ)) : "none",
        m(s.exact.nearZ), m(s.exact.farZ), s.exact.reversed ? "reversed" : "forward", s.exact.infinite ? ", infinite" : "",
        s.exact.rawMin, s.exact.rawMax, s.scale, s.terms.p10, s.terms.p11, s.terms.p14, s.terms.p15, s.roundTrip.worstRelError * 100.0, s.roundTrip.worstAtM, s.worldFrames,
        gGpuSamples > 0 ? gGpuMsSum / gGpuSamples : 0.0, gCopies, static_cast<double>(gCopyBytes) / 1.0e6,
        gCopyMsFrames > 0 ? gCopyMsSum / gCopyMsFrames : 0.0, gThreads.present,
        s.threadChanges, s.threadMismatches, Quiet());
    for (Limited* l : {&gVerdictLog, &gSourceLog, &gThreadLog, &gChainLog}) {
        *l = {};
    }
    gCensusDue = true;   // the next frame that may carry depth counts its depth targets and samples its depth values
    gGpuMsSum = 0.0;
    gGpuSamples = 0;
    gCopyMsSum = 0.0;
    gCopyMsFrames = 0;
    gCopies = 0;
    gCopyBytes = 0;
}

XrCompositionLayerDepthInfoKHR gInfo[2]{};

// The Present moved to another thread: what was captured belongs to the old one (research/78 section 6.2).
void DropCaptures() {
    for (int e = 0; e < 2; ++e) {
        gWorld[e] = {};
        gFinal[e] = {};
    }
    gSceneDepth.Reset();
    gForegroundMark = -1;
    for (Pass& p : gPass) {
        std::string sequence = std::move(p.sequence);
        bool const record = p.record;
        p = Pass{};
        p.sequence = std::move(sequence);
        p.record = record;
    }
    gReplayFailed = false;
    gFrameDone = false;
    gCapturedMs = 0;
    gHaveChoice = false;
    gJump.Reset();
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
        "{{\"enabled\": true, \"extension\": {}, \"faulted\": {}, \"format\": {}, \"layout\": \"{}\", \"size\": [{}, {}], \"frames\": {}, "
        "\"submitted\": {}, \"last\": \"{}\", \"why\": {{{}}}, \"exactRange\": {}, \"submittedRange\": {}, \"roundTrip\": {{\"ok\": {}, "
        "\"worstRelError\": {:.5f}, \"worstAtM\": {}}}, \"unitsPerMeter\": {:.3f}, \"terms\": [{:.6g}, {:.6g}, {:.6g}, {:.6g}], "
        "\"threadChanges\": {}, \"threadMismatches\": {}, \"source\": {}, \"infiniteStandInM\": {}, \"worldClear\": {}, \"files\": \"<stamp>-left-depth.png, <stamp>-right-depth.png, depth\\\\<stamp>.json\"}}",
        gInstanceHas, gFaulted, static_cast<int>(gChain.format), gChain.layout == Layout::Wide ? "wide" : "array", gChain.width, gChain.height,
        s.frames, s.submitted, core::Describe(s.last), why, RangeJson(s.exact), RangeJson(s.submittedRange), s.roundTrip.ok,
        s.roundTrip.worstRelError, s.roundTrip.worstAtM, s.scale, s.terms.p10, s.terms.p11, s.terms.p14, s.terms.p15,
        s.threadChanges, s.threadMismatches, static_cast<int>(gSettings.source), gSettings.infiniteM, gSettings.worldClear);
}

namespace {

bool Submit(MELEVR::MevrBridge::DepthLayerFrame const& frame, XrCompositionLayerProjectionView* views) {
    ID3D11DeviceContext* const c = frame.context;
    if (c == nullptr || views == nullptr) {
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
    f.extension = gInstanceHas;
    f.worldLayer = frame.worldLayer;
    f.headValid = frame.headValid;
    f.stereo2 = frame.stereo2;
    f.lifeSize = frame.metricMode != 0;
    f.pairFresh = frame.pairFresh;
    f.gameplay = frame.gameMode == 0;
    bool ourMenu = false;
#if defined(MEVR_WITH_MAIN_MENU)
    ourMenu = main_menu::IsOpen();
#endif
    f.menuOpen = frame.menuOpen || ourMenu;
    f.heldView = frame.heldView || MELEVR::MevrBridge::WorldUiActive() || MELEVR::MevrBridge::GalaxyHeld(frame.gameMode);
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
    f.depthBothEyes = gPass[0].final && gPass[1].final && !gReplayFailed && now - gCapturedMs <= kCaptureFreshMs;
    D3D11_TEXTURE2D_DESC colourDesc{};
    if (frame.colour[0] != nullptr) {
        frame.colour[0]->GetDesc(&colourDesc);
        gExpectW = colourDesc.Width;
        gExpectH = colourDesc.Height;
    }
    f.sizesMatch = f.depthBothEyes && gFinal[0].desc.Width == gFinal[1].desc.Width && gFinal[0].desc.Height == gFinal[1].desc.Height &&
                   (frame.colour[0] == nullptr || (colourDesc.Width == gFinal[0].desc.Width && colourDesc.Height == gFinal[0].desc.Height)) &&
                   frame.eyeWidth[0] == frame.eyeWidth[1] && frame.eyeHeight[0] == frame.eyeHeight[1] && frame.eyeWidth[0] > 0;
    float scale = 0.0f;
    core::Range exact, submitted;
    core::RoundTrip rt;
    if (gHaveTerms && metric_stereo::RenderScale(&scale)) {
        exact = core::FromProjection(gTerms, scale);
        submitted = core::Submittable(exact, gSettings.infiniteM);
        rt = core::Check(exact, submitted, scale);
    }
    f.rangeValid = exact.valid && rt.ok;
    f.swapchain = true;   // asked below, only for a frame that would carry depth
    core::Why why = core::Decide(f);
    XrSession const session = static_cast<XrSession>(frame.session);
    ComPtr<ID3D11Device> device;
    c->GetDevice(&device);
    if (why == core::Why::Submitted && (device == nullptr || !EnsurePipeline(device.Get()) ||
                                        !EnsureChain(session, frame.eyeWidth[0], frame.eyeHeight[0]))) {
        why = core::Why::NoSwapchain;
    }
    bool drawn = false;
    if (why == core::Why::Submitted) {
        std::uint32_t index = 0;
        XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wi.timeout = XR_INFINITE_DURATION;
        if (XR_SUCCEEDED(xrAcquireSwapchainImage(gChain.handle, &ai, &index))) {
            if (XR_SUCCEEDED(xrWaitSwapchainImage(gChain.handle, &wi)) && index < gChain.images.size() && gChain.images[index] != nullptr) {
                ID3D11Texture2D* const image = gChain.images[index];
                Pipeline::Timing& timing = gPipe.timings[gPipe.next++ % gPipe.timings.size()];
                bool const timed = timing.disjoint != nullptr && !timing.pending;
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
                    core::SourceChoice choice[2];
                    for (int pass = 0; pass < 2; ++pass) {
                        choice[pass] = core::ChooseSource(gSettings.source, gPass[pass].sceneClears,
                            gSettings.worldAtForeground ? 0 : gSettings.worldClear, gPass[pass].world && gWorld[pass].view != nullptr);
                    }
                    if ((!gHaveChoice || !(choice[0] == gLastChoice[0]) || !(choice[1] == gLastChoice[1])) && Allow(gSourceLog, 4)) {
                        auto name = [](core::Source v) {
                            return v == core::Source::Compose ? "composed" : v == core::Source::WorldOnly ? "the world's" : "the render's end";
                        };
                        log::Info("depth layer: depth source (depthSource {}): first eye {} ({}; {} scene clears), replay {} ({}; {} scene clears)",
                            gSettings.source == core::Source::FinalOnly ? "final" : gSettings.source == core::Source::WorldOnly ? "world" : "auto",
                            name(choice[0].source), core::Describe(choice[0].why), gPass[0].sceneClears, name(choice[1].source),
                            core::Describe(choice[1].why), gPass[1].sceneClears);
                    }
                    gHaveChoice = true;
                    gLastChoice[0] = choice[0];
                    gLastChoice[1] = choice[1];
                    for (int e = 0; e < 2; ++e) {
                        int const pass = e == frame.pass0Eye ? 0 : 1;
                        core::Source const source = choice[pass].source;
                        bool const world = source != core::Source::FinalOnly;
                        core::ResampleConstants k;
                        k.srcWidth = gFinal[pass].desc.Width;
                        k.srcHeight = gFinal[pass].desc.Height;
                        k.dstWidth = gChain.width;
                        k.dstHeight = gChain.height;
                        k.foregroundClear = gPass[pass].foregroundClear;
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
                        ID3D11ShaderResourceView* const srvs[2] = {world ? gWorld[pass].view.Get() : gFinal[pass].view.Get(),
                            gFinal[pass].view.Get()};
                        c->PSSetShaderResources(0, 2, srvs);
                        c->Draw(3, 0);
                        ID3D11ShaderResourceView* const none[2] = {};
                        c->PSSetShaderResources(0, 2, none);
                    }
                }
                if (timed) {
                    c->End(timing.end.Get());
                    c->End(timing.disjoint.Get());
                    timing.pending = true;
                }
                if (drawn) {
                    StartShot(device.Get(), c, image, frame, submitted);
                    if (gCensus) {
                        StartSample(device.Get(), c, image, frame);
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
    if (gCensus && gSample == nullptr && device != nullptr && (gPass[0].final || gPass[1].final)) {
        StartSample(device.Get(), c, nullptr, frame);   // not submitted: the copies alone
    }
    if (why == core::Why::Submitted) {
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
        int worldBoth = gPass[0].world && gPass[1].world ? 1 : 0;
        std::lock_guard lock(gStatusMutex);
        gStatus.worldFrames += worldBoth;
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
        if (exact.valid || gHaveTerms) {
            gStatus.exact = exact;
            gStatus.submittedRange = submitted;
            gStatus.roundTrip = rt;
            gStatus.scale = scale;
            gStatus.terms = gTerms;
        }
    }
    // The next frame's taps copy only if this frame's presentation could carry depth (research/78 section 6.1).
    core::Facts next = f;
    next.swapchain = !gChain.noFormat && (gChain.handle != XR_NULL_HANDLE || gChain.failedMs == 0 || swapchains::RetryDue(gChain.failedMs));
    gMayCapture = core::MayCapture(next);
    gLastGameplay = frame.worldLayer && frame.gameMode == 0;
    ++gFrames;
    LogWindow();
    return why == core::Why::Submitted;
}

} // namespace
} // namespace mevr::host::depth_layer

// ---- The seams (mevr_bridge.h) ------------------------------------------------------------------------------------------
namespace MELEVR::MevrBridge {

namespace dl = mevr::host::depth_layer;

bool DepthLayerWanted() noexcept {
    dl::LoadSettings();
    return dl::gSettings.on;
}

void DepthLayerInstance(bool enabled) noexcept {
    dl::LoadSettings();
    dl::gInstanceHas = enabled && dl::gSettings.on;
    if (!dl::gSettings.on) {
        return;
    }
    if (dl::gInstanceHas) {
        mevr::host::draw_replay::SetDepthClearTap(&dl::DepthClearTap);
        mevr::host::draw_replay::SetDepthDrawTap(&dl::DepthDrawTap);
        mevr::host::render_levers::SetEyeRenderTap(&dl::EyeRenderTap);
        mevr::log::Info("depth layer: {} enabled on the instance; the taps are in (sharePass = 5 gives each eye its depth)", dl::kExtension);
    } else {
        mevr::host::draw_replay::SetDepthClearTap(nullptr);
        mevr::host::draw_replay::SetDepthDrawTap(nullptr);
        mevr::host::render_levers::SetEyeRenderTap(nullptr);
        mevr::log::Warn("depth layer: [Stereo] submitDepth = 1, but the runtime doesn't list {}: no depth is submitted", dl::kExtension);
    }
}

bool DepthLayerActive() noexcept {
    return dl::gSettings.on && dl::gInstanceHas && !dl::gFaulted;
}

void DepthLayerSubmit(const DepthLayerFrame& frame, void* views) noexcept {
    if (!dl::gSettings.on) {
        return;
    }
    __try {
        dl::Submit(frame, static_cast<XrCompositionLayerProjectionView*>(views));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dl::gFaulted = true;
    }
    dl::ResetCapture();
}

} // namespace MELEVR::MevrBridge
