// SPDX-License-Identifier: MIT
// The squad member behind the equipment, XMods, loadout and squad screens: unified host module for all three games
// (plugin/UiWorldFigure.hpp). LE1 uses its scene-capture FScene swap; ME2/ME3 copy the game's UI-world frame.
#include "plugin/UiWorldFigure.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "core/vr/WorldUi.hpp"
#if defined(MEVR_WITH_HALCYON)
#include "core/Hook.hpp"
#include "core/vr/ScopeCapture.hpp"
#include "core/vr/Spectator.hpp"
#include "plugin/ScopeCaptureSource.hpp"
#endif

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <atomic>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mevr::host::ui_world_figure {

#if defined(MEVR_WITH_HALCYON)
namespace {

using Microsoft::WRL::ComPtr;
namespace wu = vr::world_ui;
namespace sc = vr::scope_capture;

constexpr std::uint64_t kFreshMs = 500;           // the mod's state this fresh
constexpr std::uint64_t kRenderedWithinMs = 500;  // our capture rendered the UI world this recently: its picture is shown
constexpr std::uint64_t kProbeTargetOffset = 0x1C;  // FSceneCaptureProbe's UTextureRenderTarget* (packed; read at 0x4EE4B0 + 0x63)
// FSceneCaptureProbe's count of Umbra camera queries kicked for it (0x4FD550 adds one, 0x4EE4B0 consumes one through Umbra). While
// it's 0 the probe renders without Umbra whatever the eye's family says (0x4EE4B0's second branch), which the UI world's scene needs.
constexpr std::uint64_t kProbeUmbraPendingOffset = 0x6C;
// The per-capture Umbra camera thunk BeginRenderingViewFamily calls on the game thread (`mov rcx, [rcx]`, the probe's slot 8).
constexpr std::uintptr_t kCaptureUmbraCameraRva = 0x7526C0;
constexpr std::uint64_t kSceneSearchFrom = 0x40;  // where a UWorld's FScene* is looked for: past UObject's header
constexpr std::uint64_t kSceneSearchTo = 0x1000;
constexpr int kResolveTries = 120;

bool ReadU64(std::uint64_t address, std::uint64_t& out) noexcept {
    if (address < 0x10000) {
        return false;
    }
    __try {
        std::memcpy(&out, reinterpret_cast<void const*>(address), sizeof out);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadI32(std::uint64_t address, std::int32_t& out) noexcept {
    if (address < 0x10000) {
        return false;
    }
    __try {
        std::memcpy(&out, reinterpret_cast<void const*>(address), sizeof out);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The render target our capture's probe holds (0: none or unreadable).
std::uint64_t ProbeTarget(void* captureInfo, std::uint64_t* probeOut = nullptr) {
    std::uint64_t probe = 0;
    std::uint64_t target = 0;
    if (!ReadU64(reinterpret_cast<std::uint64_t>(captureInfo), probe) || !ReadU64(probe + kProbeTargetOffset, target)) {
        return 0;
    }
    if (probeOut != nullptr) {
        *probeOut = probe;
    }
    return target;
}

// The render target of ours, from the mod's latest state (0: no capture of ours).
std::uint64_t OurTarget() {
    std::optional<wu::State> const state = wu::Latest(kFreshMs);
    return state ? state->figureTarget : 0;
}

using tCaptureUmbraCamera = void(void* captureInfo, void* umbra, void* family);
tCaptureUmbraCamera* gCaptureUmbraCameraOrig = nullptr;
std::atomic<std::uint64_t> gUmbraSkips{0};
std::atomic<bool> gLoggedUmbraSkip{false};

std::atomic<std::uint64_t> gSpectatorUmbraSkips{0};
std::atomic<bool> gLoggedSpectatorSkip{false};

// HostServices v57: planar reflection captures blanked by [Performance] planarReflections = 0 (game/CaptureHold).
// Both CaptureUmbraCameraHook (game thread) and SkipBlankedCapture (render thread) read this list.
std::mutex gBlankedMutex;
std::vector<vr::scene_capture::BlankedTarget> gBlanked;
std::atomic<bool> gHasBlanked{false};
std::atomic<std::uint64_t> gBlankedClearGen{0};
std::atomic<std::uint64_t> gBlankedUmbraSkips{0};
std::atomic<std::uint64_t> gBlankedRenderSkips{0};

std::optional<vr::scene_capture::BlankedTarget> FindBlanked(std::uint64_t target) {
    if (target == 0 || !gHasBlanked.load(std::memory_order_acquire)) {
        return std::nullopt;
    }
    std::lock_guard<std::mutex> const lock(gBlankedMutex);
    for (auto const& e : gBlanked) {
        if (e.target == target) {
            return e;
        }
    }
    return std::nullopt;
}

struct BlankedRtv {
    std::uint64_t resource = 0;
    ComPtr<ID3D11Texture2D> texture;
    std::vector<ComPtr<ID3D11RenderTargetView>> rtvs;
    int tries = 0;
    bool gaveUp = false;
};
// Guarded by gBlankedRtvMutex so SetBlankedCaptures() and Forget() release COM objects immediately without waiting for
// another scene capture to run. Lock order: never acquire gBlankedMutex while holding gBlankedRtvMutex.
std::mutex gBlankedRtvMutex;
std::unordered_map<std::uint64_t, BlankedRtv>& gBlankedRtvs = *new std::unordered_map<std::uint64_t, BlankedRtv>();
std::atomic<std::uint64_t> gBlankedRtvGen{0};
sc::TexturePath gBlankedHint;

bool IsBlankedGaveUp(std::uint64_t target, std::uint64_t resource) {
    std::lock_guard<std::mutex> const rtvLock(gBlankedRtvMutex);
    auto const it = gBlankedRtvs.find(target);
    return it != gBlankedRtvs.end() && it->second.resource == resource && it->second.gaveUp;
}

void PruneBlankedRtvsLocked(std::vector<vr::scene_capture::BlankedTarget> const& active, std::uint64_t gen) {
    for (auto it = gBlankedRtvs.begin(); it != gBlankedRtvs.end(); ) {
        bool kept = false;
        for (auto const& e : active) {
            if (e.target == it->first && e.resource == it->second.resource) {
                kept = true;
                break;
            }
        }
        it = kept ? std::next(it) : gBlankedRtvs.erase(it);
    }
    gBlankedRtvGen.store(gen, std::memory_order_release);
}

DXGI_FORMAT BlankedRtvFormat(DXGI_FORMAT fmt) {
    switch (fmt) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case DXGI_FORMAT_R32G32B32A32_TYPELESS: return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    default: return DXGI_FORMAT_UNKNOWN;  // concrete format: pass nullptr desc to CreateRenderTargetView
    }
}

void CaptureUmbraCameraHook(void* captureInfo, void* umbra, void* family) {
    std::uint64_t const ours = OurTarget();
    bool const checkBlanked = gHasBlanked.load(std::memory_order_acquire);
    std::uint64_t const probeTarget =
        (ours != 0 || checkBlanked || vr::spectator::Latest(kFreshMs).target != 0) ? ProbeTarget(captureInfo) : 0;
    if (checkBlanked) {
        if (auto const blanked = FindBlanked(probeTarget); blanked && !IsBlankedGaveUp(blanked->target, blanked->resource)) {
            gBlankedUmbraSkips.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    // The spectator's capture (research/49, 2026-11-07): Umbra's query pipeline runs across consecutive resolves, so a capture
    // from another place fed the eyes' next resolve its visibility. With the head camera in the room during a cutscene, the
    // cutscene lost whole meshes (Chakwas's hair, one eye's mesh in the conduit scene). Without a query of its own the probe
    // renders it without Umbra (frustum culling only) and leaves Umbra's pipeline to the eyes.
    if (std::uint64_t const spectator = vr::spectator::Latest(kFreshMs).target; spectator != 0 && probeTarget == spectator) {
        gSpectatorUmbraSkips.fetch_add(1, std::memory_order_relaxed);
        if (!gLoggedSpectatorSkip.exchange(true)) {
            log::Info("ui world figure: the spectator's capture gets no Umbra camera query (its visibility stays out of the eyes')");
        }
        return;
    }
    if (ours != 0 && probeTarget == ours) {
        gUmbraSkips.fetch_add(1, std::memory_order_relaxed);
        if (!gLoggedUmbraSkip.exchange(true)) {
            log::Info("ui world figure: our capture gets no Umbra camera query (it renders the UI world, which Umbra doesn't know)");
        }
        return;
    }
    gCaptureUmbraCameraOrig(captureInfo, umbra, family);
}

bool WriteU64(std::uint64_t address, std::uint64_t value, char const* tag) noexcept {
    if (address < 0x10000) {
        return false;
    }
    bool ok = false;
    __try {
        std::memcpy(reinterpret_cast<void*>(address), &value, sizeof value);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (ok) {
        write_journal::Wrote(tag, reinterpret_cast<void const*>(address), sizeof value);
    }
    return ok;
}

bool gInstalled = false;  // the Umbra camera thunk is hooked (attach)
std::atomic<std::uint64_t> gPendingRenders{0};  // our capture had an Umbra query pending: rendered as the level once
// Render thread.
std::int64_t gSceneOffset = -1;  // UWorld::Scene (+0x70, as FViewportClient::Draw reads GWorld's): found as the eye renderer's scene in the level's UWorld
std::int64_t gLoggedOffset = -1;
std::string gLoggedWhy;
bool gLoggedFirstSwap = false;
// Any thread.
std::atomic<std::uint64_t> gLastSwapMs{0};
std::atomic<std::uint64_t> gSeen{0};   // our capture came through the capture loop
std::atomic<std::uint64_t> gSwaps{0};  // ... and rendered the UI world's scene
std::atomic<std::uint64_t> gSkips{0};  // ... and didn't render (no UI world scene)
std::atomic<std::uint64_t> gUiScene{0};
std::atomic<std::uint64_t> gLevelScene{0};
std::atomic<std::int64_t> gOffsetShown{-1};
// Present thread.
struct Texture {
    std::uint64_t resource = 0;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    float decode = 1.0f;
    int tries = 0;
    bool gaveUp = false;
};
Texture& gTexture = *new Texture();
sc::TexturePath gHint;
std::atomic<std::uint64_t> gShown{0};
std::atomic<bool> gTextureFound{false};  // for the status (any thread)

// The UI world's scene: the level's UWorld holds the eye renderer's scene at UWorld::Scene's offset, the UI world's UWorld its own
// at the same place; it must be another FScene (the same vtable). 0 and `why` if not.
std::uint64_t FindUiScene(std::uint64_t levelWorld, std::uint64_t uiWorld, std::uint64_t mainScene, std::string& why) {
    std::uint64_t value = 0;
    if (gSceneOffset < 0 || !ReadU64(levelWorld + static_cast<std::uint64_t>(gSceneOffset), value) || value != mainScene) {
        gSceneOffset = -1;
        for (std::uint64_t k = kSceneSearchFrom; k < kSceneSearchTo; k += 8) {
            if (ReadU64(levelWorld + k, value) && value == mainScene) {
                gSceneOffset = static_cast<std::int64_t>(k);
                break;
            }
        }
        if (gSceneOffset < 0) {
            why = std::format("the eye render's scene {:#x} isn't in the level's UWorld {:#x} (+0x{:X}..0x{:X})", mainScene, levelWorld,
                kSceneSearchFrom, kSceneSearchTo);
            return 0;
        }
        gOffsetShown.store(gSceneOffset, std::memory_order_relaxed);
        if (gSceneOffset != gLoggedOffset) {
            gLoggedOffset = gSceneOffset;
            log::Info("ui world figure: a UWorld's scene is at +0x{:X} (the eye render's scene {:#x} in the level's UWorld {:#x})",
                gSceneOffset, mainScene, levelWorld);
        }
    }
    std::uint64_t ui = 0;
    std::uint64_t uiVtable = 0;
    std::uint64_t mainVtable = 0;
    if (!ReadU64(uiWorld + static_cast<std::uint64_t>(gSceneOffset), ui) || ui == 0) {
        why = std::format("the UI world's UWorld {:#x} has no scene at +0x{:X}", uiWorld, gSceneOffset);
        return 0;
    }
    if (ui == mainScene) {
        why = "the UI world's scene is the level's";
        return 0;
    }
    if (!ReadU64(ui, uiVtable) || !ReadU64(mainScene, mainVtable) || uiVtable != mainVtable) {
        why = std::format("the UI world's +0x{:X} ({:#x}) isn't an FScene like the level's (vtable {:#x} against {:#x})", gSceneOffset, ui,
            uiVtable, mainVtable);
        return 0;
    }
    return ui;
}

void LogWhy(std::string const& why) {
    if (why != gLoggedWhy) {
        gLoggedWhy = why;
        log::Warn("ui world figure: our capture doesn't render (it would show the level from the UI world's camera): {}", why);
    }
}

} // namespace

void Install(hook::Context& init) {
    auto* const thunk = init.ResolveTyped<tCaptureUmbraCamera>(kCaptureUmbraCameraRva);
    gInstalled = thunk != nullptr &&
        hook::Install(init, "scene capture's Umbra camera", thunk, &CaptureUmbraCameraHook, gCaptureUmbraCameraOrig);
    if (!gInstalled) {
        log::Warn("ui world figure: the capture's Umbra camera thunk isn't hooked: no squad member behind the equipment and squad screens");
    }
}

CaptureSwap BeginCapture(void* captureInfo, void* mainRenderer) {
    CaptureSwap swap;
    std::optional<wu::State> const state = wu::Latest(kFreshMs);
    if (!state || state->figureTarget == 0) {
        return swap;
    }
    std::uint64_t probe = 0;
    if (ProbeTarget(captureInfo, &probe) != state->figureTarget) {
        return swap;  // another capture (the scope's, a reflection)
    }
    gSeen.fetch_add(1, std::memory_order_relaxed);
    std::uint64_t mainScene = 0;
    std::int32_t pending = 0;
    std::string why;
    std::uint64_t ui = 0;
    if (!gInstalled) {
        why = "the capture's Umbra camera thunk isn't hooked";
    } else if (!ReadI32(probe + kProbeUmbraPendingOffset, pending) || pending != 0) {
        // An Umbra query kicked for it before the thunk skipped it (the screen's first frame): this render consumes it through Umbra,
        // as the level, and the next one renders the UI world.
        gPendingRenders.fetch_add(1, std::memory_order_relaxed);
        return swap;
    } else if (!ReadU64(reinterpret_cast<std::uint64_t>(mainRenderer), mainScene) || mainScene == 0) {
        why = "the eye renderer has no scene";
    } else if (state->levelWorld == 0 || state->uiWorld == 0) {
        why = "the mod sent no worlds";
    } else {
        ui = FindUiScene(state->levelWorld, state->uiWorld, mainScene, why);
    }
    std::uint64_t const renderer = reinterpret_cast<std::uint64_t>(mainRenderer);
    if (ui == 0 || !WriteU64(renderer, ui, "UiWorldFigure.SwapScene")) {
        swap.skip = true;
        gSkips.fetch_add(1, std::memory_order_relaxed);
        LogWhy(why.empty() ? std::string("the eye renderer's scene couldn't be swapped") : why);
        return swap;
    }
    swap.original = reinterpret_cast<void*>(mainScene);
    gSwaps.fetch_add(1, std::memory_order_relaxed);
    gLastSwapMs.store(GetTickCount64(), std::memory_order_relaxed);
    gUiScene.store(ui, std::memory_order_relaxed);
    gLevelScene.store(mainScene, std::memory_order_relaxed);
    gLoggedWhy.clear();
    if (!gLoggedFirstSwap) {
        gLoggedFirstSwap = true;
        log::Info("ui world figure: our capture renders the UI world's scene {:#x} instead of the level's {:#x} (its render target {:#x}), "
                  "without Umbra (no camera query was kicked for it)", ui, mainScene, state->figureTarget);
    }
    return swap;
}

void EndCapture(void* mainRenderer, CaptureSwap const& swap) {
    if (swap.original != nullptr) {
        WriteU64(reinterpret_cast<std::uint64_t>(mainRenderer), reinterpret_cast<std::uint64_t>(swap.original),
            "UiWorldFigure.RestoreScene");
    }
}

void SetBlankedCaptures(vr::scene_capture::BlankedTarget const* list, std::uint32_t count) {
    constexpr std::uint32_t kMaxBlanked = 64;
    if (list == nullptr) count = 0;
    if (count > kMaxBlanked) count = kMaxBlanked;
    std::vector<vr::scene_capture::BlankedTarget> active(list, list + count);
    std::uint64_t gen = 0;
    {
        std::lock_guard<std::mutex> const lock(gBlankedMutex);
        gBlanked = active;
        gHasBlanked.store(!gBlanked.empty(), std::memory_order_release);
        gen = gBlankedClearGen.fetch_add(1, std::memory_order_acq_rel) + 1;
    }
    // Prune stale reflection RTVs/textures immediately so COM refs never stay pinned in VRAM on levels with no captures.
    std::lock_guard<std::mutex> const rtvLock(gBlankedRtvMutex);
    PruneBlankedRtvsLocked(active, gen);
}

bool SkipBlankedCapture(void* captureInfo, ID3D11DeviceContext* context) {
    std::uint64_t const gen = gBlankedClearGen.load(std::memory_order_acquire);
    if (gen != gBlankedRtvGen.load(std::memory_order_acquire)) {
        std::vector<vr::scene_capture::BlankedTarget> active;
        {
            std::lock_guard<std::mutex> const lock(gBlankedMutex);
            active = gBlanked;
        }
        std::lock_guard<std::mutex> const rtvLock(gBlankedRtvMutex);
        PruneBlankedRtvsLocked(active, gen);
    }
    if (!gHasBlanked.load(std::memory_order_acquire)) {
        return false;
    }
    std::uint64_t probe = 0;
    std::uint64_t const target = ProbeTarget(captureInfo, &probe);
    std::optional<vr::scene_capture::BlankedTarget> const entry = FindBlanked(target);
    if (!entry) {
        return false;
    }
    std::int32_t pending = 0;
    if (!gInstalled || !ReadI32(probe + kProbeUmbraPendingOffset, pending) || pending != 0) {
        // An Umbra query was kicked before CaptureUmbraCameraHook saw this target: let one render consume it cleanly.
        return false;
    }
    if (context == nullptr || entry->resource == 0 || entry->width == 0 || entry->height == 0) {
        return false;
    }
    std::lock_guard<std::mutex> const rtvLock(gBlankedRtvMutex);
    BlankedRtv& slot = gBlankedRtvs[entry->target];
    if (slot.resource != entry->resource) {
        slot = BlankedRtv{};
        slot.resource = entry->resource;
    }
    if (slot.rtvs.empty()) {
        if (slot.gaveUp) {
            return false;
        }
        ++slot.tries;
        ComPtr<ID3D11Device> device;
        context->GetDevice(&device);
        if (device == nullptr) {
            return false;
        }
        scope_capture_source::NoteDevice(device.Get());
        D3D11_TEXTURE2D_DESC desc{};
        ID3D11Texture2D* const found =
            scope_capture_source::FindTargetTexture(entry->resource, entry->width, entry->height, gBlankedHint, &desc);
        if (found == nullptr) {
            if (slot.tries >= kResolveTries) {
                slot.gaveUp = true;
                log::Warn("capture hold: no {}x{} D3D11 texture found behind reflection target {:#x} resource {:#x} in {} frames",
                    entry->width, entry->height, entry->target, entry->resource, slot.tries);
            }
            return false;
        }
        slot.texture.Attach(found);
        if ((desc.BindFlags & D3D11_BIND_RENDER_TARGET) == 0) {
            slot.gaveUp = true;
            slot.texture.Reset();
            log::Warn("capture hold: reflection target {:#x} texture isn't a render target (bind 0x{:X})", entry->target, desc.BindFlags);
            return false;
        }
        DXGI_FORMAT const rtvFmt = BlankedRtvFormat(desc.Format);
        bool const msaa = desc.SampleDesc.Count > 1;
        UINT const mips = (msaa || desc.MipLevels == 0) ? 1u : desc.MipLevels;
        bool ok = true;
        HRESULT lastHr = S_OK;
        for (UINT mip = 0; mip < mips; ++mip) {
            D3D11_RENDER_TARGET_VIEW_DESC rd{};
            rd.Format = rtvFmt != DXGI_FORMAT_UNKNOWN ? rtvFmt : desc.Format;
            if (msaa) {
                rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DMS;
            } else {
                rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                rd.Texture2D.MipSlice = mip;
            }
            ComPtr<ID3D11RenderTargetView> mipRtv;
            D3D11_RENDER_TARGET_VIEW_DESC const* descPtr = (rtvFmt != DXGI_FORMAT_UNKNOWN || mips > 1) ? &rd : nullptr;
            lastHr = device->CreateRenderTargetView(slot.texture.Get(), descPtr, mipRtv.GetAddressOf());
            if (FAILED(lastHr) || mipRtv == nullptr) {
                ok = false;
                break;
            }
            slot.rtvs.push_back(std::move(mipRtv));
        }
        if (!ok || slot.rtvs.empty()) {
            slot.gaveUp = true;
            slot.rtvs.clear();
            slot.texture.Reset();
            log::Warn("capture hold: CreateRenderTargetView failed for reflection target {:#x} format {} mips {} (hr 0x{:X})",
                entry->target, static_cast<int>(desc.Format), mips, static_cast<unsigned>(lastHr));
            return false;
        }
        log::Info("capture hold: reflection target {:#x} ({}x{}, format {}, {} mip(s)) cleared to black and its scene render skipped (planarReflections = 0)",
            entry->target, desc.Width, desc.Height, static_cast<int>(desc.Format), mips);
    }
    float const black[4] = {0.0f, 0.0f, 0.0f, entry->alpha};
    for (auto const& rtv : slot.rtvs) {
        context->ClearRenderTargetView(rtv.Get(), black);
    }
    gBlankedRenderSkips.fetch_add(1, std::memory_order_relaxed);
    return true;
}

std::optional<Picture> ForFrame(ID3D11Device* device, float backdrop) {
    std::optional<wu::State> const state = wu::Latest(kFreshMs);
    if (device == nullptr || !state || state->figure == 0 || state->figureResource == 0 || state->figureWidth == 0 ||
        state->figureHeight == 0) {
        return std::nullopt;
    }
    if (GetTickCount64() - gLastSwapMs.load(std::memory_order_relaxed) > kRenderedWithinMs) {
        return std::nullopt;  // not rendered with the UI world's scene lately: its texture holds something else (or nothing)
    }
    if (gTexture.resource != state->figureResource) {
        gTexture = Texture{};
        gTexture.resource = state->figureResource;
        gTextureFound.store(false, std::memory_order_relaxed);
    }
    if (gTexture.srv == nullptr) {
        if (gTexture.gaveUp) {
            return std::nullopt;
        }
        ++gTexture.tries;
        // The target's texture sits behind an unaligned pointer, which the search finds by the class of a texture of our own on the
        // game's device (research/39 section 11): that class must be known first.
        scope_capture_source::NoteDevice(device);
        D3D11_TEXTURE2D_DESC desc{};
        ID3D11Texture2D* const found =
            scope_capture_source::FindTargetTexture(state->figureResource, state->figureWidth, state->figureHeight, gHint, &desc);
        if (found == nullptr) {
            if (gTexture.tries >= kResolveTries) {
                gTexture.gaveUp = true;
                log::Warn("ui world figure: no {}x{} D3D11 texture found behind the render target's resource {:#x} in {} frames (last "
                          "search: {}; the known class's textures there:{}): no squad member behind the screen", state->figureWidth,
                    state->figureHeight, state->figureResource, gTexture.tries, scope_capture_source::LastSearch(),
                    scope_capture_source::DescribeTextures(state->figureResource));
            }
            return std::nullopt;
        }
        gTexture.texture.Attach(found);
        DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
        if (!scope_capture_source::CaptureViewFormat(desc.Format, view, gTexture.decode)) {
            gTexture.gaveUp = true;
            gTexture.texture.Reset();
            log::Warn("ui world figure: the capture's texture has format {}, which isn't read", static_cast<int>(desc.Format));
            return std::nullopt;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = view;
        sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        sd.Texture2D.MipLevels = 1;
        if (FAILED(device->CreateShaderResourceView(gTexture.texture.Get(), &sd, gTexture.srv.GetAddressOf()))) {
            gTexture.gaveUp = true;
            gTexture.texture.Reset();
            log::Warn("ui world figure: no view of format {} on the capture's texture (format {})", static_cast<int>(view),
                static_cast<int>(desc.Format));
            return std::nullopt;
        }
        gTextureFound.store(true, std::memory_order_relaxed);
        log::Info("ui world figure: the capture's D3D11 texture: {}x{} format {}, read as format {}{} (found in {} frames)", desc.Width,
            desc.Height, static_cast<int>(desc.Format), static_cast<int>(view),
            gTexture.decode != 1.0f ? std::format(", decoded with gamma {:.1f}", gTexture.decode) : std::string(), gTexture.tries);
    }
    gShown.fetch_add(1, std::memory_order_relaxed);
    Picture picture;
    picture.srv = gTexture.srv.Get();
    picture.decodeGamma = gTexture.decode;
    picture.opacity = state->figureOpacity > 0.0f ? state->figureOpacity : backdrop;
    return picture;
}

void Forget() {
    gTexture = Texture{};
    gTextureFound.store(false, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> const rtvLock(gBlankedRtvMutex);
        gBlankedRtvs.clear();
    }
    gBlankedClearGen.fetch_add(1, std::memory_order_release);
}

std::string StatusJson() {
    std::uint64_t const last = gLastSwapMs.load(std::memory_order_relaxed);
    return std::format("{{\"hooked\": {}, \"umbraSkips\": {}, \"pendingRenders\": {}, \"seen\": {}, \"swaps\": {}, \"skips\": {}, "
                       "\"blankedUmbraSkips\": {}, \"blankedRenderSkips\": {}, "
                       "\"sceneOffset\": {}, \"uiScene\": \"{:#x}\", \"levelScene\": \"{:#x}\", \"lastSwapAgoMs\": {}, \"shown\": {}, \"texture\": {}}}",
        gInstalled ? "true" : "false", gUmbraSkips.load(std::memory_order_relaxed), gPendingRenders.load(std::memory_order_relaxed),
        gSeen.load(std::memory_order_relaxed), gSwaps.load(std::memory_order_relaxed), gSkips.load(std::memory_order_relaxed),
        gBlankedUmbraSkips.load(std::memory_order_relaxed), gBlankedRenderSkips.load(std::memory_order_relaxed),
        gOffsetShown.load(std::memory_order_relaxed), gUiScene.load(std::memory_order_relaxed), gLevelScene.load(std::memory_order_relaxed),
        last != 0 ? static_cast<long long>(GetTickCount64() - last) : -1LL, gShown.load(std::memory_order_relaxed),
        gTextureFound.load(std::memory_order_relaxed) ? "true" : "false");
}

#else

namespace {

using Microsoft::WRL::ComPtr;
namespace wu = vr::world_ui;

constexpr std::uint64_t kFreshMs = 400;
constexpr std::uint64_t kShownWithinMs = 250;
constexpr unsigned kFramesBeforeShown = 2;

bool CopyFormats(DXGI_FORMAT source, DXGI_FORMAT& texture, DXGI_FORMAT& view, float& decode) {
    decode = 1.0f;
    switch (source) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        texture = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        view = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        return true;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        texture = DXGI_FORMAT_B8G8R8A8_TYPELESS;
        view = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        return true;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        texture = view = source;
        return true;
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        texture = view = source;
        decode = 2.2f;
        return true;
    default:
        return false;
    }
}

struct Copy {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    UINT width = 0;
    UINT height = 0;
    DXGI_FORMAT source = DXGI_FORMAT_UNKNOWN;
    float decode = 1.0f;
    bool failed = false;
    std::uint64_t failedMs = 0;
};
Copy& gCopy = *new Copy();
unsigned gRun = 0;
std::uint64_t gLastMs = 0;
bool gLoggedFirst = false;
std::atomic<std::uint64_t> gFrames{0};
std::atomic<std::uint64_t> gShown{0};
std::atomic<std::uint64_t> gLastFrameMs{0};
std::atomic<std::uint32_t> gWidth{0};
std::atomic<std::uint32_t> gHeight{0};
std::atomic<std::int32_t> gFormat{0};

bool Make(ID3D11Device* device, D3D11_TEXTURE2D_DESC const& desc) {
    gCopy = Copy{};
    gCopy.device = device;
    gCopy.width = desc.Width;
    gCopy.height = desc.Height;
    gCopy.source = desc.Format;
    DXGI_FORMAT texture = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
    if (desc.SampleDesc.Count != 1 || !CopyFormats(desc.Format, texture, view, gCopy.decode)) {
        gCopy.failed = true;
        gCopy.failedMs = GetTickCount64();
        log::Warn("ui world figure: the game's frame ({}x{}, format {}, {} samples) isn't copied: no squad member behind the screen",
            desc.Width, desc.Height, static_cast<int>(desc.Format), desc.SampleDesc.Count);
        return false;
    }
    D3D11_TEXTURE2D_DESC td{};
    td.Width = desc.Width;
    td.Height = desc.Height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = texture;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = view;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateTexture2D(&td, nullptr, gCopy.texture.GetAddressOf())) ||
        FAILED(device->CreateShaderResourceView(gCopy.texture.Get(), &sd, gCopy.srv.GetAddressOf()))) {
        gCopy.texture.Reset();
        gCopy.srv.Reset();
        gCopy.failed = true;
        gCopy.failedMs = GetTickCount64();
        log::Warn("ui world figure: no {}x{} texture of format {} for the game's frame: no squad member behind the screen", desc.Width,
            desc.Height, static_cast<int>(texture));
        return false;
    }
    gWidth.store(desc.Width, std::memory_order_relaxed);
    gHeight.store(desc.Height, std::memory_order_relaxed);
    gFormat.store(static_cast<std::int32_t>(desc.Format), std::memory_order_relaxed);
    log::Info("ui world figure: the game's frame is copied for the picture behind the screen: {}x{} format {}, read as format {}{}",
        desc.Width, desc.Height, static_cast<int>(desc.Format), static_cast<int>(view),
        gCopy.decode != 1.0f ? std::format(", decoded with gamma {:.1f}", gCopy.decode) : std::string());
    return true;
}

} // namespace

bool GameRenderWanted(int mode) noexcept {
    if (!wu::GuiMode(mode)) {
        return false;
    }
    std::optional<wu::State> const state = wu::Latest(kFreshMs);
    return state && state->figure == wu::kFigureGameRender;
}

void NoteGameFrame(ID3D11DeviceContext* context, ID3D11Texture2D* frame) noexcept {
    if (context == nullptr || frame == nullptr) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc{};
    frame->GetDesc(&desc);
    ComPtr<ID3D11Device> device;
    context->GetDevice(device.GetAddressOf());
    if (device == nullptr) {
        return;
    }
    std::uint64_t const now = GetTickCount64();
    bool const retryFailed = gCopy.failed && now >= gCopy.failedMs && now - gCopy.failedMs >= 2000;
    if (retryFailed || gCopy.device.Get() != device.Get() || gCopy.width != desc.Width || gCopy.height != desc.Height ||
        gCopy.source != desc.Format) {
        if (!Make(device.Get(), desc)) {
            return;
        }
    }
    if (gCopy.failed || gCopy.texture == nullptr) {
        return;
    }
    if (gLastMs == 0 || now < gLastMs || now - gLastMs > kShownWithinMs) {
        gRun = 0;
    }
    context->CopyResource(gCopy.texture.Get(), frame);
    ++gRun;
    gLastMs = now;
    gLastFrameMs.store(now, std::memory_order_relaxed);
    gFrames.fetch_add(1, std::memory_order_relaxed);
    if (!gLoggedFirst && gRun >= kFramesBeforeShown) {
        gLoggedFirst = true;
        log::Info("ui world figure: the game renders its UI world for a screen of ours: its frame stands behind the screen's UI, the "
                  "eyes held on the level");
    }
}

std::optional<Picture> ForFrame(ID3D11Device* device, float backdrop) {
    std::optional<wu::State> const state = wu::Latest(kFreshMs);
    std::uint64_t const now = GetTickCount64();
    if (device == nullptr || !state || state->figure != wu::kFigureGameRender || gCopy.srv == nullptr ||
        gCopy.device.Get() != device || gRun < kFramesBeforeShown || (now >= gLastMs && now - gLastMs > kShownWithinMs)) {
        return std::nullopt;
    }
    gShown.fetch_add(1, std::memory_order_relaxed);
    Picture picture;
    picture.srv = gCopy.srv.Get();
    picture.decodeGamma = gCopy.decode;
    picture.opacity = state->figureOpacity > 0.0f ? state->figureOpacity : backdrop;
    picture.wholeWindow = true;
    return picture;
}

void Forget() {
    gCopy = Copy{};
    gRun = 0;
    gLastMs = 0;
}

std::string StatusJson() {
    std::uint64_t const last = gLastFrameMs.load(std::memory_order_relaxed);
    std::uint64_t const now = GetTickCount64();
    return std::format("{{\"adapter\": \"the game's own frame\", \"frames\": {}, \"shown\": {}, \"size\": [{}, {}], \"format\": {}, "
                       "\"lastFrameAgoMs\": {}}}",
        gFrames.load(std::memory_order_relaxed), gShown.load(std::memory_order_relaxed), gWidth.load(std::memory_order_relaxed),
        gHeight.load(std::memory_order_relaxed), gFormat.load(std::memory_order_relaxed),
        last != 0 && now >= last ? static_cast<long long>(now - last) : -1LL);
}

#endif

namespace {
d3d11::resources::Registration const kRegisterUiWorldFigure("UiWorldFigure", &Forget);
} // namespace

} // namespace mevr::host::ui_world_figure
