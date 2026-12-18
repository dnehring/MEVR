// SPDX-License-Identifier: MIT
#include "core/DevChannels.hpp"
#include "core/vr/SettingsFile.hpp"
#include "plugin/PerfProbe.hpp"   // the GPU stages (research/125 7j)
#include "plugin/RenderLevers.hpp"
#include "plugin/RenderLeversSeams.hpp"
#include "plugin/RenderLeversTable.hpp"
#include "plugin/SceneCaptureTarget.hpp"
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE3)
#include "plugin/MotionBlurGuard.hpp"
#endif

#include "core/Exe.hpp"
#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "core/vr/BorrowedUmbraResult.hpp"
#include "core/vr/HeldVisibility.hpp"
#include "core/vr/SceneCaptureScope.hpp"
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
#include "core/vr/Spectator.hpp"   // the streamer view: no Umbra query wait while it captures (research/49, 2026-11-23)
#endif
#include "plugin/DrawReplay.hpp"
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
#include "core/d3d11/AlternateEyeWarp.hpp"     // HdrOpaqueWarp: in-engine pre-translucency HDR warp
#include "plugin/AlternateEyeExperiment.hpp"   // the hybrid stereo's request seam (research/78)
#include "plugin/DepthCapture.hpp"             // capture::SceneDepthTexture fallback
#endif
#include "plugin/Renderer.hpp"
#include "plugin/Colour.hpp"     // colour::WiredSteamVr: ME2's automatic query waits (kLayout.queryWaitsOffOnWiredSteamVr)
#if defined(MEVR_STEREO_NGX)
#include "plugin/DepthLayer.hpp" // SessionDlssStatus: the second eye's own Umbra answers under DLSS (kLayout.ownUmbraAnswersUnderDlss)
#endif
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
#include "halcyon/MevrSeams.h"       // MevrSeams::PerEyeViewState, defined at the end of this file
#include "halcyon/MevrMetricView.h"  // each pass's written frustum, for the engine's scissor rects (scissorToEye)
#include "core/vr/WindowRect.hpp"
#include "core/vr/OtherEyeWedge.hpp"
#endif
#if defined(MEVR_WITH_HALCYON_LE2)
#include "halcyon/le2/calcview_hook.h"   // ME2's same-frame replay retries, for the 10 s line
#include "halcyon/le2/mevr_bridge.h"     // ME2VR::MevrBridge::SfrReplayRetry, defined at the end of this file
#endif
#if defined(MEVR_WITH_HALCYON)
#include "plugin/MetricStereo.hpp"   // LE1's metric stereo plan: the eye scissor's shown window
#include "plugin/UiWorldFigure.hpp"  // LE1's UI world figure: its capture's scene swap
#endif

#include <Windows.h>
#include <d3d11.h>
#include <intrin.h>

#include <algorithm>
#include <climits>
#include <array>
#include <cmath>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <format>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

namespace mevr::host::render_levers {
namespace {

// This game's addresses (engine/Addresses.hpp's rows, by name) and layouts: plugin/RenderLeversTable.hpp. The k...Rva
// and layout names used below are its constants; the addresses in the comments are LE1's (where each was found).
using namespace table;
namespace BorrowedUmbraResult = mevr::vr::borrowed_umbra;
bool Verified(bool flag);   // defined below: a Layout flag of this game, asked at run time

// research/22 and /32 (Ghidra; .pdata starts checked): SceneRenderB = FSceneRenderer::Render (one call per scene
// render, render thread). The Umbra commander's command() (0x8C34C0) is BioWare's side of the resolve: code 0
// begins it (stamping appSeconds, as a float, at 0x1795D40), 3 reports visible instances, 5 flushes the new
// occluders into depth and issues queries, 6 reads query results (spinning while a needed one isn't ready until
// 10 ms after the stamp; the float's 2 s precision at that magnitude makes the wait anything up to a second), 1
// ends it. 0x76C1D0 is the opaque base pass of one view (not a depth pre-pass: research/32).
// FD3D11DynamicRHI::GetQueryData(this, query, out, size, bWait) (Ghidra, 2026-10-23): with bWait it polls GetData
// until the result is ready or 0.5 s passed. UE3's per-primitive occlusion asks for "last frame's" query with
// bWait; in Stereo 2 the second eye's "last frame" is this frame's first eye, still on the GPU (1.3 ms behind), so
// the second render spins for it: 1.3-1.6 ms a frame at a lighter spot, 0.5 at the heaviest (the fake-headset
// measurements). ue3QueryWait = 0 clears bWait in a frame's second render: an unready query counts as visible.
// 0x8C1AE0(which): SceneRenderB picks the Umbra commander (0x1798E88[which], two of them) for a scene render; in
// gameplay always 0, so both eyes resolve on commander 0 and share its query pool. That works with the game's one
// view state (one Umbra camera double-buffering its queries across the two resolves) and breaks with a state per
// eye: two cameras on one pool re-issue each other's pending queries, so the second eye's results are never ready
// (7,000 polls a frame, 2026-10-23). Giving the second render commander 1 was tried and hangs: its resolve waits in
// the Umbra command ring for a resolve command the game thread only queues for commander 0 (research/35, 20).

constexpr int kSlots = 6;  // render places tracked per frame (the last collects the rest)

// sharePass (research/32, lever 1): the second scene render of a frame runs on the first one's renderer.
// SceneRenderB's Umbra branch, after InitViews, as the game calls it (Ghidra, research/32):
// FSceneRenderer (0x110 bytes): +0x00 scene, +0x08 the family copy (+0x18 render target, +0x28 show flags),
// +0x5C Umbra path, +0x60/+0x68 views (FViewInfo, 0x12F0 apart), +0xD8 the scene-begun flag.
// FSceneView (the first 0x4E4 bytes of FViewInfo; copy constructor 0x763450): plain matrices and vectors
// in these ranges, owned containers at 0x44, 0x140 (the frustum's planes) and 0x330 (never copied).
// (kViewPlainRanges, kViewCaptureRanges: the table's.)

// A view offset's place in the captured bytes (SIZE_MAX: outside the capture ranges).
constexpr std::size_t CapturedOffset(std::size_t viewOffset) {
    std::size_t at = 0;
    for (ByteRange const& r : kViewCaptureRanges) {
        if (viewOffset >= r.begin && viewOffset < r.end) {
            return at + (viewOffset - r.begin);
        }
        at += r.end - r.begin;
    }
    return SIZE_MAX;
}

using tSceneRender = void(void* renderer);
using tDeleteRenderer = void*(void* renderer, std::uint64_t flags);
using tDpgLightTargets = void(void* renderer, int dpg);
using tCommand = void(void* commander, unsigned code);
using tGetQueryData = int(void* rhi, void* query, void* out, unsigned size, int wait);

tSceneRender* gSceneRenderOrig = nullptr;      // written before the hook goes live (core/Hook)
tDeleteRenderer* gDeleteRendererOrig = nullptr;
tDpgLightTargets* gDpgLightTargetsOrig = nullptr;
tCommand* gCommandOrig = nullptr;
tGetQueryData* gGetQueryDataOrig = nullptr;
bool gQueryDataHooked = false;
using tSetCommander = void(std::uint8_t which);
tSetCommander* gSetCommanderOrig = nullptr;
bool gSetCommanderHooked = false;
std::atomic<int> gUe3QueryWait{1};  // 1 the game's own; 0 a frame's second render never waits for a query result
std::atomic<std::uint64_t> gQueryWaitsSkipped{0};  // reads that would have waited, this period
// 1: Halcyon renders each stereo eye through its own view state in gameplay too (ME1 0; the sequels' SFR 1, from the start)
std::atomic<int> gPerEyeViewState{kLayout.perEyeViewStateDefault};
#if defined(MEVR_WITH_HALCYON_LE2)
// ME2 only: Halcyon's same-frame retry of a pass 1 that returned in under 100 us ([Performance] sfrReplayRetry, 1 upstream's;
// the default is the game's, RenderLeversTable)
std::atomic<int> gSfrReplayRetry{kLayout.sfrReplayRetryDefault};
// ME2 only (research/108): a [STEREODEAD] burst in which the engine rendered nothing shows the last real pair again
// ([Performance] sfrHoldPair = 1) instead of the backbuffer in both eyes (0, the default: Halcyon's [STALEEYE] fallback).
// Off until the owner's left-eye flicker is shown to come from these frames (the renderer's [MEVR-LEFTEYE] lines).
std::atomic<int> gSfrHoldPair{0};
#endif
#if defined(MEVR_WITH_HALCYON)
// ME1 (research/111): gameplay pairs tagged with their own arm's pose ([Performance] gameplayExactTag = 1, the default) or
// with Halcyon's dialled delay (0).
std::atomic<int> gGameplayExactTag{1};
#endif

// ---- The second eye's own occlusion history (research/35, attempts 34-35) ------------------------------------------
// FSceneViewState keeps the engine's per-primitive occlusion history as a TSet<FPrimitiveOcclusionHistory> at +0xD10:
// 0x48 bytes (the sparse array's data, num, max; its inline allocation bits, their pointer and counts; the free list;
// the hash's inline slot, pointer and size), elements of 0x28 (primitive, pending query, last visible time, last
// considered time, pixel fraction, occluded, hash links), read and written by UpdatePrimitiveOcclusion (0x762550) in
// every render's InitViews. Both Stereo 2 eyes render through one state, so a frame's second render finds the first
// eye's query of the SAME frame as "last frame's" and spins in GetQueryData (bWait) until the GPU has drawn it: 4-5 ms
// at a light spot (the first eye's whole render is 2.4). With a set of its own the second eye reads its own previous
// frame's query, long finished, and draws what it saw last frame rather than what the other eye sees. The set is
// swapped in around the frame's second scene render and out after it; the pool its queries come from (+0x88) stays
// shared, like Umbra's. A new view state (its set empty at the frame's first render) or another state pointer drops the
// second eye's set: its queries died with the pool (the set's memory leaks, once per level).
// Off by default since 2026-10-24 (research/35, attempt 37): in the headset it made every ~10th frame draw three
// times the meshes (p90 8,500 draws against 2,600; 22-35 ms frames, GPU 23-30 ms), and the second eye's wait only
// moved into Umbra's own query reads (research/35 attempts 36-37). perEyeOcclusion = 1 for experiments.
std::atomic<int> gPerEyeOcclusion{0};

// ---- A GPU flush after the first eye (research/35, attempt 38) --------------------------------------------------
// The second eye's Umbra resolve issues occluder queries and waits for their results inside the same resolve, so it
// waits for the GPU to get through the first eye's draws first (the D3D11 runtime batches them until something
// forces a kick). ID3D11DeviceContext::Flush right after the first eye's scene render starts the GPU on it at once,
// so by the time the second eye's resolve asks, less is queued ahead of its queries. [Performance] flushFirstEye.
std::atomic<int> gFlushFirstEye{0};
std::atomic<std::uint64_t> gFlushes{0};
ID3D11DeviceContext* gPresentContext = nullptr;   // render thread only: the context the last Present closed with

// ---- The second eye's Umbra query results from the first eye (research/35, attempt 39) ---------------------------
// Umbra's resolve issues its occluder queries and, in the same resolve, reads their results one by one (0xD48380,
// a wait with a time budget) before it goes on: the first eye finds the GPU idle and waits ~0.1 ms, the second
// finds it busy with the first eye's draws and waits 1.3-2.8 ms (7 at worst). Both eyes test the same occluders in
// the same order from cameras 6 cm apart, so when the second eye's i-th read isn't ready, the first eye's i-th
// result of the same frame stands in (counted per render; a read past the first eye's count falls back to the
// wait). An unready first-eye read still waits. [Performance] umbraShareResults.
// A borrowed answer never hides anything (2026-11-29, the owner's report at ME2's Biop_Procer: black boxes through a
// doorway, different in each eye): the reads are matched by position, and when the eyes' test lists differ (each eye
// its own frustum on the sequels) every later answer belongs to another occluder. A borrowed 0 ("no pixels passed")
// made the second eye drop meshes it sees, and Umbra's one camera carried that into the first eye's next frame. So a
// borrowed 0 is answered with the largest result the first eye read this frame (a count Umbra took as visible): a
// few extra draws instead of a hole. Counted in the levers line ("... answered visible instead of hidden").
// ---- Bound shader states kept alive (research/35, attempt 42) ---------------------------------------------------
// The stack sampler put 20% of the render thread at the heavy spot (4,100 draws) inside the D3D11 bound-shader-state
// constructor (0x9A89F0: ID3D11Device::CreateInputLayout with the vertex shader's bytecode), always from the cache-miss
// path of RHICreateBoundShaderState (0x9AB3B0: the lookup by (vertex declaration, VS, PS, GS) in the cache at
// 0x1793518 missed). A bound shader state is a ref-counted object whose cache link dies with it, and the dynamic-mesh
// drawing policies (foliage, SpeedTrees, skeletal meshes) make theirs per draw, so the input layout is built again
// every draw of every eye. One extra reference per created object (the RHI's own AddRef, vtable slot 0x8a0 of
// GDynamicRHI, on the handle the constructor returns: the object + 0xC, as both the miss and the hit path return it)
// keeps it, and its cache link, alive: the lookups hit from then on. Bounded by the distinct combinations (a cap, logged).
// [Performance] keepBoundShaderStates.
constexpr std::uint64_t kKeepBoundShaderStatesCap = 200000;
using tBoundShaderStateCtor = void*(void* self, void* declaration, void* strides, void* vs, void* ps, void* a6, void* a7,
                                    void* a8, void* rhi);
tBoundShaderStateCtor* gBoundShaderStateCtorOrig = nullptr;
bool gBoundShaderStateHooked = false;
std::atomic<int> gKeepBoundShaderStates{0};
std::atomic<std::uint64_t> gBssCreated{0};
std::atomic<std::uint64_t> gBssKept{0};
std::atomic<std::uint64_t> gBssKeptTotal{0};
std::atomic<std::uint64_t> gBssFirstTime{0};   // creations whose (declaration, VS, PS) was never constructed before
std::atomic<std::uint64_t> gBssRepeat{0};      // creations of a key constructed before: the object had died
std::uint8_t* gBssExe = nullptr;
// The keys seen, as 64-bit hashes in a fixed open-addressing table (render thread only): a key constructed for the
// second time is a stable one whose object died, worth keeping; a key never seen again (a per-frame declaration or
// shader) is never kept, so it cannot leak. Collisions overwrite: a heuristic, not a record.
constexpr std::size_t kBssKeyTableSize = 1 << 16;
std::uint64_t gBssKeys[kBssKeyTableSize]{};

bool BssKeySeenBefore(void* declaration, void* vs, void* ps) {
    std::uint64_t h = reinterpret_cast<std::uintptr_t>(declaration) * 0x9E3779B97F4A7C15ull;
    h ^= reinterpret_cast<std::uintptr_t>(vs) * 0xC2B2AE3D27D4EB4Full;
    h ^= reinterpret_cast<std::uintptr_t>(ps) * 0x165667B19E3779F9ull;
    h ^= h >> 29;
    h |= 1;   // never the empty marker
    std::size_t slot = static_cast<std::size_t>(h) & (kBssKeyTableSize - 1);
    for (int probe = 0; probe < 8; ++probe) {
        std::uint64_t& entry = gBssKeys[(slot + probe) & (kBssKeyTableSize - 1)];
        if (entry == h) {
            return true;
        }
        if (entry == 0) {
            entry = h;
            return false;
        }
    }
    gBssKeys[slot] = h;   // a full run: overwrite
    return false;
}

bool AddRefBoundShaderStateSEH(std::uint8_t* exe, void* made, std::uintptr_t* addRefRva, int* before, int* after) noexcept {
    __try {
        void* const dynamicRhi = *reinterpret_cast<void**>(exe + kDynamicRhiRva);
        if (dynamicRhi == nullptr) return false;
        auto* const addRef = reinterpret_cast<void (*)(void*, void*)>(
            (*reinterpret_cast<void***>(dynamicRhi))[kRhiAddRefBoundShaderStateSlot / sizeof(void*)]);
        auto* const object = static_cast<std::uint8_t*>(made);
        *before = *reinterpret_cast<int*>(object + 8);
        addRef(dynamicRhi, object + kBoundShaderStateHandle);
        *after = *reinterpret_cast<int*>(object + 8);
        *addRefRva = reinterpret_cast<std::uintptr_t>(addRef) - reinterpret_cast<std::uintptr_t>(exe);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* BoundShaderStateCtorHook(void* self, void* declaration, void* strides, void* vs, void* ps, void* a6, void* a7, void* a8,
                               void* rhi) {
    void* const made = gBoundShaderStateCtorOrig(self, declaration, strides, vs, ps, a6, a7, a8, rhi);
    gBssCreated.fetch_add(1, std::memory_order_relaxed);
    bool const repeat = BssKeySeenBefore(declaration, vs, ps);
    (repeat ? gBssRepeat : gBssFirstTime).fetch_add(1, std::memory_order_relaxed);
    if (made == nullptr || !repeat || gKeepBoundShaderStates.load(std::memory_order_relaxed) == 0 || gBssExe == nullptr) {
        return made;
    }
    if (gBssKeptTotal.load(std::memory_order_relaxed) >= kKeepBoundShaderStatesCap) {
        return made;
    }
    std::uintptr_t addRefRva = 0;
    int refsBefore = 0, refsAfter = 0;
    if (!AddRefBoundShaderStateSEH(gBssExe, made, &addRefRva, &refsBefore, &refsAfter)) {
        return made;
    }
    if (gBssKeptTotal.fetch_add(1, std::memory_order_relaxed) == 0) {
        log::Info("render levers: bound shader states kept: the RHI's AddRef is at RVA 0x{:X}; the int at +8 went {} -> {} "
                  "on the first kept object", addRefRva, refsBefore, refsAfter);
    }
    gBssKept.fetch_add(1, std::memory_order_relaxed);
    return made;
}

// ---- Umbra's visibility resolved once a frame (research/35, attempt 46) ---------------------------------------
// Both eyes share ONE Umbra camera (attempt 21: ULocalPlayer's, copied into each view at +0x4D4), so the second eye's
// resolve traverses the same cells from the same camera and reports the same instances, then issues and waits for its
// own occluder queries: 21% of the heavy frame, half of it pure repetition. The resolve itself must run for each eye
// (attempts 10-11: it drains Umbra's command ring; a render that skips it deadlocks the game thread), so this keeps the
// second eye's resolve and makes it cheap instead: the camera's parameter word (camera +0x10 -> impl, impl +0x420 ->
// the word Umbra::Camera::resolveVisibility writes into its resolve command, 0xD4BBA0) loses the bits in
// [Performance] umbraSecondEyeClearBits (default 2, which should be OCCLUSION_CULLING in Umbra OB 2.6; the log says
// what the word is) for the second eye's render, so Umbra does a frustum pass and no occlusion, and the visible-
// instance hook then lets through only the primitives the first eye's resolve reported this frame (their
// FPrimitiveSceneInfo pointers, record +0, in a per-frame set): the second eye gets the first eye's visible set exactly.
// [Performance] umbraSharedVisibility.
extern thread_local int t_renderIndex;   // defined below (the render's index within the frame)
template <typename T>
T& Field(std::uint8_t* object, std::size_t offset);   // defined below
std::atomic<int> gUmbraSharedVisibility{0};
std::atomic<int> gUmbraSecondEyeClearBits{2};
std::atomic<int> gUmbraParamsLogged{0};
std::atomic<std::uint64_t> gSecondEyeReported{0};
std::atomic<std::uint64_t> gSecondEyeFiltered{0};
std::atomic<std::uint64_t> gSecondEyeRendersCheap{0};
constexpr std::size_t kMaxQueryResults = 4096;
std::uint64_t gFirstEyeQueryResults[kMaxQueryResults];
std::size_t gFirstEyeQueryCount = 0;
std::size_t gSecondEyeQueryIndex = 0;
constexpr std::size_t kVisibleSetSize = 1 << 14;   // 16K slots for ~1,500 pointers a frame
void* gFirstEyeVisible[kVisibleSetSize];
std::size_t gFirstEyeVisibleCount = 0;

std::size_t VisibleSlot(void* key) {
    std::uint64_t h = reinterpret_cast<std::uintptr_t>(key) * 0x9E3779B97F4A7C15ull;
    h ^= h >> 31;
    return static_cast<std::size_t>(h) & (kVisibleSetSize - 1);
}
void VisibleSetClear() {
    std::memset(gFirstEyeVisible, 0, sizeof(gFirstEyeVisible));
    gFirstEyeVisibleCount = 0;
}
void VisibleSetAdd(void* key) {
    if (key == nullptr || gFirstEyeVisibleCount >= kVisibleSetSize / 2) {
        return;
    }
    std::size_t slot = VisibleSlot(key);
    while (gFirstEyeVisible[slot] != nullptr) {
        if (gFirstEyeVisible[slot] == key) {
            return;
        }
        slot = (slot + 1) & (kVisibleSetSize - 1);
    }
    gFirstEyeVisible[slot] = key;
    ++gFirstEyeVisibleCount;
}
bool VisibleSetHas(void* key) {
    if (key == nullptr) {
        return false;
    }
    std::size_t slot = VisibleSlot(key);
    while (gFirstEyeVisible[slot] != nullptr) {
        if (gFirstEyeVisible[slot] == key) {
            return true;
        }
        slot = (slot + 1) & (kVisibleSetSize - 1);
    }
    return false;
}

// The Umbra camera's parameter word of the renderer's first view, or nullptr.
std::uint32_t* UmbraCameraParams(std::uint8_t* renderer) noexcept {
    if (renderer == nullptr) return nullptr;
    __try {
        auto* const views = Field<std::uint8_t*>(renderer, 0x60);
        if (views == nullptr || Field<int>(renderer, 0x68) <= 0) {
            return nullptr;
        }
        auto* const camera = Field<std::uint8_t*>(views, kViewUmbraCamera);
        if (camera == nullptr) {
            return nullptr;
        }
        auto* const impl = Field<std::uint8_t*>(camera, kUmbraCameraImpl);
        if (impl == nullptr) {
            return nullptr;
        }
        return Field<std::uint32_t*>(impl, kUmbraCameraImplParams);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// ---- Screen-size cull of Umbra's visible instances (research/35, attempt 45) ------------------------------------
// The engine's [SystemSettings] cannot cut static mesh draws (2,500 of the 4,500 at the heavy spot, attempt 44) and it
// has no cull-distance scale; it does honour each primitive's own MinDrawDistance / MaxDrawDistance in the function the
// Umbra commander calls for every visible instance (0x8BE0B0: (commander, compact primitive record, distance squared,
// ...): the record is the FPrimitiveSceneInfo's bounds (origin +0x20, extent +0x2C, sphere radius +0x38, from the scene
// info's +0x54..+0x6C), the distance is from the view origin to the box, and a primitive outside its range is not
// marked visible). This lever adds a size test in front of it: the sphere radius projected at that distance, in pixels
// of a 2160-high eye (radius / distance x 1080 x the view's projection [1][1], the view at commander +0x68 and its
// projection matrix at +0xD0), and an instance smaller than [Performance] minScreenRadiusPx is not marked visible: no
// draws for it in either pass. The log carries the distribution of the projected sizes, so the threshold's cost in
// draws is known before it is set. 8 by default since 2026-11-04 (the owner; research/35 attempt 45: invisible, ~0.3 ms at
// the heaviest cell); 0 measures only.
template <typename T>
T& Field(std::uint8_t* object, std::size_t offset);   // defined below
using tUmbraInstanceVisible = int(void* commander, void* record, float distanceSq, std::uint32_t a4, std::uint32_t a5,
                                  std::uint32_t a6, int a7);
tUmbraInstanceVisible* gUmbraInstanceVisibleOrig = nullptr;
bool gUmbraInstanceVisibleHooked = false;
std::atomic<int> gMinScreenRadiusTenths{0};   // the threshold in tenths of a pixel (an int for the atomic)
std::atomic<std::uint64_t> gInstancesSeen{0};
std::atomic<std::uint64_t> gInstancesCulled{0};
constexpr int kSizeBins = 8;   // < 1, < 2, < 4, < 8, < 16, < 32, < 64, the rest (pixels of radius)
std::atomic<std::uint64_t> gSizeBins[kSizeBins];
std::atomic<int> gProjectionLogged{0};
bool gAfwInstanceHookOnly = false;
// [Stereo] alternateFrameWarp on (read at attach, as the warp reads it): heldVisibility stands down. Its sets are kept per
// render index, and AFW alternates the eye at index 0 (a third of each PS VR2 eye is outside the other's view) and clips
// index 1 to the near pass, so a full render after a stand-down would start from the near pass's few instances
// (research/78 "A moving head").
bool gHeldOffForAfw = false;
// The hook is in for the levers above (minScreenRadiusPx, umbraSharedVisibility, AFW's cull): the old install condition.
// False where it is in for heldVisibility alone, and then it does nothing but that.
bool gInstanceLeversOn = false;
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
thread_local float t_afwCullDistance = 0;
thread_local unsigned t_afwCulled = 0;
thread_local unsigned t_afwAdmitted = 0;
// research/78 "Effects that write no depth": this render is the hybrid's near render and its colour is to start black.
thread_local bool t_afwClearNear = false;
// AFW in-engine pre-translucency HDR opaque warp: active on this eye render, and whether Hook A/B already fired in DPG 1.
thread_local bool t_afwInEngine = false;
thread_local bool t_afwPreTranslucencyDone = false;

// Verified LE2/LE3 FPrimitiveViewRelevance bits: bTranslucentRelevance (12), bDistortionRelevance (15), bUsesSceneColor (22).
inline constexpr std::uint32_t kAfwAdmitRelevanceMask = 0x00001000u | 0x00008000u | 0x00400000u;

// Pass 0's PrimitiveViewRelevanceMap snapshot (render thread only): O(1) bit-test in Pass 1's UmbraInstanceVisibleHook,
// with a GetViewRelevance (vtable +0x60) fallback for outer-eye-wedge primitives unseen in Pass 0.
std::vector<std::uint64_t> gAfwPass0SeenBits;
std::vector<std::uint64_t> gAfwPass0AdmitBits;
std::size_t gAfwPass0RelevanceCount = 0;

inline bool AfwBitGet(std::vector<std::uint64_t> const& bits, std::size_t index) noexcept {
    return (bits[index >> 6] & (1ull << (index & 63u))) != 0;
}
inline void AfwBitSet(std::vector<std::uint64_t>& bits, std::size_t index) noexcept {
    bits[index >> 6] |= (1ull << (index & 63u));
}

bool AfwSnapshotPass0RelevanceSEH(std::uint8_t* renderer) noexcept {
    if (kLayout.viewRelevanceMapOffset == 0) return false;
    __try {
        auto* const views = *reinterpret_cast<std::uint8_t* const*>(renderer + kRendererViews);
        if (views == nullptr || *reinterpret_cast<int const*>(renderer + kRendererViews + 8) < 1) return false;
        auto* const data = *reinterpret_cast<std::uint32_t const* const*>(views + kLayout.viewRelevanceMapOffset);
        int const count = *reinterpret_cast<int const*>(views + kLayout.viewRelevanceMapOffset + 8);
        if (data == nullptr || count <= 0 || count > 2000000) return false;
        std::size_t const words = (static_cast<std::size_t>(count) + 63u) >> 6;
        if (gAfwPass0SeenBits.size() < words) {
            gAfwPass0SeenBits.resize(words, 0);
            gAfwPass0AdmitBits.resize(words, 0);
        }
        std::memset(gAfwPass0SeenBits.data(), 0, words * sizeof(std::uint64_t));
        std::memset(gAfwPass0AdmitBits.data(), 0, words * sizeof(std::uint64_t));
        for (int i = 0; i < count; ++i) {
            std::uint32_t const mask = data[i];
            if (mask != 0) {
                AfwBitSet(gAfwPass0SeenBits, static_cast<std::size_t>(i));
                if ((mask & kAfwAdmitRelevanceMask) != 0)
                    AfwBitSet(gAfwPass0AdmitBits, static_cast<std::size_t>(i));
            }
        }
        gAfwPass0RelevanceCount = static_cast<std::size_t>(count);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gAfwPass0RelevanceCount = 0;
        return false;
    }
}

bool AfwShouldAdmitDistantSEH(void* record, std::uint8_t* view) noexcept {
    __try {
        auto* const rec = static_cast<void* const*>(record);
        auto* const primInfo = static_cast<std::uint8_t const*>(rec[0]);
        if (primInfo != nullptr) {
            int const id = *reinterpret_cast<int const*>(primInfo + 0x30);
            if (id >= 0 && static_cast<std::size_t>(id) < gAfwPass0RelevanceCount &&
                AfwBitGet(gAfwPass0SeenBits, static_cast<std::size_t>(id))) {
                return AfwBitGet(gAfwPass0AdmitBits, static_cast<std::size_t>(id));
            }
        }
        void* const proxy = rec[1];
        if (proxy == nullptr || view == nullptr) return false;
        using GetViewRelevanceFn = std::uint32_t*(__fastcall*)(void* proxy, std::uint32_t* outMask, void* view);
        auto* const vtbl = *reinterpret_cast<void* const* const*>(proxy);
        if (vtbl == nullptr) return false;
        auto const fn = reinterpret_cast<GetViewRelevanceFn>(vtbl[0x60 / sizeof(void*)]);
        if (fn == nullptr) return false;
        std::uint32_t mask = 0;
        std::uint32_t const* const ret = fn(proxy, &mask, view);
        return ret != nullptr && ((*ret) & kAfwAdmitRelevanceMask) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#endif

// ---- Held visibility (core/vr/HeldVisibility, research/125 section 7d) -----------------------------------------------
// In a fight on ME2 and ME3 an eye render now and then marks everything in its frustum visible (its occlusion lost: on ME3
// 7,650 draws an eye against 2,600), and the frame is late. [Performance] heldVisibility 2: each eye's render marks only the
// instances its own previous render marked plus a budget of new ones; 1 counts what it would refuse; 0 off. Render thread.
namespace hv = mevr::vr::held_visibility;
std::atomic<int> gHeldVisibility{kLayout.heldVisibilityDefault};
std::unique_ptr<hv::Eye> gHeldEyes[2];   // made the first time the lever runs (2 x 256 KB)
hv::Rules const kHeldRules{};
// The budget of new instances ([Performance] heldVisibilityFloor, heldVisibilitySharePct; research/125 section 7f): the
// larger of the floor and this percentage of what the eye render held. Defaults kHeldRules'.
std::atomic<int> gHeldFloor{kHeldRules.newFloor};
std::atomic<int> gHeldSharePct{static_cast<int>(kHeldRules.newShare * 100.0f + 0.5f)};
thread_local hv::Eye* t_heldEye = nullptr;           // this eye render's sets, or nullptr (no lever, a capture, a third render)
thread_local std::uint8_t* t_heldView = nullptr;     // ... and the view its Umbra commander resolves
extern thread_local int t_captureDepth;              // defined below: a capture inside the eye's render
// The frame probe's occlusion counters (core/vr/FrameProbe OcclusionCounter, ProbeCounters below): monotonic, never reset.
std::atomic<std::uint32_t> gProbeCounters[vr::frame_probe::kOcclusionCounterCount];
std::atomic<std::uint64_t> gHeldRenders{0}, gHeldCompared{0}, gHeldHolding{0}, gHeldReported{0}, gHeldKept{0}, gHeldFresh{0},
    gHeldRefused{0}, gHeldRefusing{0}, gHeldMostRefused{0}, gHeldOtherView{0};
constexpr int kHeldFreshBins = 5;   // new instances an eye render reported: < 100, < 300, < 1000, < 3000, more
std::atomic<std::uint64_t> gHeldFreshBins[kHeldFreshBins];

bool ReadCommanderViewAndPrimSEH(void* commander, void* record, std::uint8_t** viewOut, void** primOut) noexcept {
    if (commander == nullptr || record == nullptr) return false;
    __try {
        *viewOut = *reinterpret_cast<std::uint8_t**>(static_cast<std::uint8_t*>(commander) + kCommanderViewField);
        *primOut = *static_cast<void**>(record);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool ReadPrimSEH(void* record, void** primOut) noexcept {
    if (record == nullptr) return false;
    __try {
        *primOut = *static_cast<void**>(record);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool ReadInstanceSizeSEH(void* commander, void* record, std::uint8_t** viewOut, float* radiusOut, float* proj11Out) noexcept {
    if (commander == nullptr || record == nullptr) return false;
    __try {
        auto* const view = Field<std::uint8_t*>(static_cast<std::uint8_t*>(commander), kCommanderViewField);
        if (view == nullptr) return false;
        *viewOut = view;
        *radiusOut = Field<float>(static_cast<std::uint8_t*>(record), kInstanceRecordRadius);
        *proj11Out = Field<float>(view, kViewProjectionMatrix + 0x14);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The original call, through the eye's held set: a marking call for an instance new to the eye past its budget is refused.
int InstanceVisibleHeld(bool marks, void* commander, void* record, float distanceSq, std::uint32_t a4, std::uint32_t a5,
                        std::uint32_t a6, int a7) {
    if (marks && t_heldEye != nullptr && record != nullptr && t_captureDepth == 0) {
        std::uint8_t* cmdView = nullptr;
        void* prim = nullptr;
        if (ReadCommanderViewAndPrimSEH(commander, record, &cmdView, &prim)) {
            if (cmdView != t_heldView) {
                gHeldOtherView.fetch_add(1, std::memory_order_relaxed);   // another view's resolve inside the eye's render
            } else if (!t_heldEye->Admit(prim)) {
                return 0;
            }
        }
    }
    return gUmbraInstanceVisibleOrig(commander, record, distanceSq, a4, a5, a6, a7);
}

int UmbraInstanceVisibleHook(void* commander, void* record, float distanceSq, std::uint32_t a4, std::uint32_t a5,
                             std::uint32_t a6, int a7) {
    // Where the game also calls this to keep books (plugin/RenderLeversTable.hpp: ME3), only the marking call's shape may
    // be answered "not visible" here; every other call goes to the original. ME1 has that one shape only.
    bool const marks = !Verified(kLayout.instanceCallAlsoKeepsBooks) || (a7 != 0 && a6 == 0);
    if (!gInstanceLeversOn) {
        return InstanceVisibleHeld(marks, commander, record, distanceSq, a4, a5, a6, a7);
    }
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    if (gAfwInstanceHookOnly && (t_renderIndex != 1 || t_afwCullDistance <= 0))
        return InstanceVisibleHeld(marks, commander, record, distanceSq, a4, a5, a6, a7);
#endif
    gInstancesSeen.fetch_add(1, std::memory_order_relaxed);
    if (marks && record != nullptr && !gAfwInstanceHookOnly && gUmbraSharedVisibility.load(std::memory_order_relaxed) != 0) {
        void* primitive = nullptr;
        if (ReadPrimSEH(record, &primitive)) {   // the FPrimitiveSceneInfo the record was built from
            if (t_renderIndex == 0) {
                VisibleSetAdd(primitive);
            } else if (t_renderIndex == 1) {
                gSecondEyeReported.fetch_add(1, std::memory_order_relaxed);
                if (!VisibleSetHas(primitive)) {
                    gSecondEyeFiltered.fetch_add(1, std::memory_order_relaxed);
                    return 0;
                }
            }
        }
    }
    std::uint8_t* view = nullptr;
    float radius = 0.0f, proj11 = 0.0f;
    if (distanceSq > 1.0f && ReadInstanceSizeSEH(commander, record, &view, &radius, &proj11)) {
        if (radius > 0.0f && proj11 > 0.0f && proj11 < 10.0f) {
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
            // the hybrid's near render (research/78): only the marking call (ME3's book-keeping calls pass through above)
            if (marks && t_renderIndex == 1 && t_afwCullDistance > 0 && std::isfinite(distanceSq)) {
                const float limit = t_afwCullDistance + radius;
                if (distanceSq > limit * limit) {
                    if (t_afwInEngine && AfwShouldAdmitDistantSEH(record, view)) {
                        ++t_afwAdmitted;
                    } else {
                        ++t_afwCulled;
                        return 0;
                    }
                }
            }
            if (gAfwInstanceHookOnly)
                return InstanceVisibleHeld(marks, commander, record, distanceSq, a4, a5, a6, a7);
#endif
            float const pixels = radius / std::sqrt(distanceSq) * 1080.0f * proj11;
            int bin = 0;
            for (float edge = 1.0f; bin < kSizeBins - 1 && pixels >= edge; edge *= 2.0f) {
                ++bin;
            }
            gSizeBins[bin].fetch_add(1, std::memory_order_relaxed);
            if (gProjectionLogged.exchange(1, std::memory_order_relaxed) == 0) {
                log::Info("render levers: screen-size cull sees the view's projection [1][1] = {:.3f}, first instance radius {:.1f} "
                          "at {:.1f} UU = {:.1f} px of a 2160-high eye", proj11, radius, std::sqrt(distanceSq), pixels);
            }
            int const tenths = gMinScreenRadiusTenths.load(std::memory_order_relaxed);
            if (marks && tenths > 0 && pixels * 10.0f < static_cast<float>(tenths)) {
                gInstancesCulled.fetch_add(1, std::memory_order_relaxed);
                return 0;
            }
        }
    }
    return InstanceVisibleHeld(marks, commander, record, distanceSq, a4, a5, a6, a7);
}

using tUmbraReadResult = void(void* ctx, int head, int count, std::uint8_t wait);
tUmbraReadResult* gUmbraReadResultOrig = nullptr;
bool gUmbraReadResultHooked = false;
std::atomic<int> gUmbraShareResults{kLayout.umbraShareResultsDefault};
thread_local bool t_inUmbraRead = false;
thread_local int t_umbraQueryIndex = 0;  // results delivered so far in this render
constexpr int kMaxUmbraResults = 8192;
std::uint64_t gFirstEyeResults[kMaxUmbraResults];
int gFirstEyeResultCount = 0;
std::uint64_t gFirstEyeResultMax = 0;  // the largest result the first eye read this frame
std::atomic<std::uint64_t> gUmbraShared{0}, gUmbraShareMissing{0}, gUmbraShareRaised{0};
// [Performance] umbraNeverHide (core/vr/BorrowedUmbraResult, research/102 section 5b): in a stereo frame, an Umbra read's 0
// in either eye is answered with the largest count seen. Render thread only, like the first eye's results above.
std::atomic<int> gUmbraNeverHide{kLayout.umbraNeverHideDefault};
thread_local bool t_umbraNeverHide = false;  // this render: the lever on and a stereo frame
// The eye renders the last frame had: the sequels' renderers answer no StereoFrameActive seam (always false there), so a
// stereo frame is also one after a frame with two eye renders.
std::atomic<int> gRendersLastFrame{0};
std::uint64_t gUmbraSeenMax = 0;              // the largest Umbra result read in any render so far
std::atomic<std::uint64_t> gUmbraNeverHid[kSlots];
// [Performance] scissorToEye (core/vr/WindowRect, research/102 section 5d): inside an eye's scene render on the sequels,
// the engine's scissor rects are widened to hold their place in the eye's own image.
std::atomic<int> gScissorToEye{kLayout.scissorToEyeDefault};
thread_local float t_eyeTargetW = 0.0f, t_eyeTargetH = 0.0f;   // this render's target size (0: not read)
std::atomic<std::uint64_t> gScissorSeen{0}, gScissorWidened{0}, gScissorOtherViewport{0}, gScissorNoFrustum{0};
std::atomic<bool> gScissorLogged{false};
std::atomic<std::uint64_t> gScissorCalls{0};   // every RSSetScissorRects the renderer's hook passed on, in or out of a render

void UmbraReadResultHook(void* ctx, int head, int count, std::uint8_t wait) {
    t_inUmbraRead = true;
    gUmbraReadResultOrig(ctx, head, count, wait);
    t_inUmbraRead = false;
}
alignas(16) std::uint8_t gEyeOneHistory[kOcclusionHistoryBytes]{};  // the second eye's set while the first eye's is in the state
void* gEyeOneHistoryState = nullptr;  // the state it belongs to
void* gFrameFirstState = nullptr;     // render 0's state this frame
bool gFrameFirstStateFresh = false;   // its set was empty at render 0: a new state
std::atomic<std::uint64_t> gHistorySwaps{0}, gHistoryResets{0}, gHistorySkipped{0};

template <typename T>
T& Field(std::uint8_t* object, std::size_t offset);  // defined below

// ---- Umbra's occlusion queries drawn with the eye's own matrix (research/35, attempt 36) -------------------------
// UmbraCommander::IssueOcclusionQueries (0x8B6550) sets the RHI's view matrix once per render from the view's
// ViewProjectionMatrix at +0x260 (world space) and draws its occluder test geometry with it against the depth buffer
// the Umbra base pass drew with TranslatedViewProjection (+0x1D0). The engine's own occlusion test (0x759240) uses
// +0x1D0 as well. In the life-size stereo's mode 2 only +0x1D0 carries the eye's off-centre frustum and +0x260 keeps
// the symmetric window (research/30: the HUD markers), so Umbra's queries land up to 18 degrees from the geometry
// they test and objects come and go with every head motion. Around that call the hook puts the world-space
// equivalent of +0x1D0 into +0x260: V x P_eye = T(PreViewTranslation) x TVP, since V = T(PreViewTranslation) x TV
// (the sign of the translation is checked against V and TV themselves on the first call). The RHI copies the matrix
// into its constants at once, so the original bytes go back right after.
using tUmbraIssueQueries = void(void* commander);
tUmbraIssueQueries* gUmbraIssueQueriesOrig = nullptr;
bool gUmbraIssueQueriesHooked = false;
std::atomic<int> gUmbraEyeMatrix{1};
std::atomic<std::uint64_t> gUmbraMatrixFixed{0}, gUmbraMatrixSame{0};
int gTranslationSign = 0;  // +1: V = T(+pvt) x TV; -1: T(-pvt); 0: not known yet

// T(s * pvt) x M for row vectors: rows 0-2 of M unchanged, row 3 += s * (pvt.x row0 + pvt.y row1 + pvt.z row2).
void TranslateRows(float const* m, float const* pvt, float s, float* out) {
    std::memcpy(out, m, sizeof(float) * 16);
    for (int c = 0; c < 4; ++c) {
        out[12 + c] = m[12 + c] + s * (pvt[0] * m[c] + pvt[1] * m[4 + c] + pvt[2] * m[8 + c]);
    }
}

bool NearlySame(float const* a, float const* b) {
    for (int i = 0; i < 16; ++i) {
        float const scale = std::max(1.0f, std::max(std::abs(a[i]), std::abs(b[i])));
        if (std::abs(a[i] - b[i]) > 1e-3f * scale) {
            return false;
        }
    }
    return true;
}

std::atomic<std::uint64_t> gSecondEyeQueriesSkipped{0};
std::atomic<std::uint64_t> gSecondEyeFakeResults{0};
std::atomic<std::uint64_t> gUmbraMatrixFaults{0};

// The commander's view and the matrices umbraEyeMatrix reads, copied out under SEH (render thread: a fault inside a hook
// there ends the thread behind the engine's own handler and the game thread waits forever, CLAUDE.md's gotcha). False:
// no view, its parameters already set this render, or a fault (counted).
struct QueryView {
    std::uint8_t* view = nullptr;
    float V[16], TV[16], TVP[16], VP[16], pvt[3];
};
bool ReadQueryView(void* commander, QueryView* out) noexcept {
    __try {
        auto* const c = static_cast<std::uint8_t*>(commander);
        auto* const view = *reinterpret_cast<std::uint8_t* const*>(c + kCommanderView);
        if (view == nullptr || *reinterpret_cast<int const*>(c + kCommanderViewParamsSet) != 0) {
            return false;
        }
        std::memcpy(out->V, view + kViewViewMatrix, sizeof(out->V));
        std::memcpy(out->TV, view + kViewTranslatedViewMatrix, sizeof(out->TV));
        std::memcpy(out->TVP, view + kViewTranslatedViewProj, sizeof(out->TVP));
        std::memcpy(out->VP, view + kViewViewProj, sizeof(out->VP));
        std::memcpy(out->pvt, view + kViewPreViewTranslation, sizeof(out->pvt));
        out->view = view;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gUmbraMatrixFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}
// FViewInfo +0x260 (ViewProjectionMatrix) written under SEH; false on a fault (counted).
bool WriteViewProjection(std::uint8_t* view, float const* m) noexcept {
    __try {
        std::memcpy(view + kViewViewProj, m, sizeof(float) * 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gUmbraMatrixFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

// ---- One Draw's blind wedge: occlusion boxes only the replayed eye sees (research/37 "The other eye's wedge") -------
// With one engine render a frame on the first eye's own frustum, the engine's occlusion boxes (the before-lights pass's
// batches, 0x75B9B0) and Umbra's (IssueOcclusionQueries) are drawn through that eye's matrix against its depth: a box only
// the second eye's outer wedge holds rasterises nothing and its primitive reads "occluded", so things entering that edge
// of the second eye appear late (core/vr/OtherEyeWedge). Inside those two calls the matrix the boxes are drawn with is
// known; every user-pointer draw's vertices are tested at EndDrawIndexedPrimitiveUP, the query that draw belongs to is
// marked at EndOcclusionQuery, and the marked query's read answers "visible" (the GetQueryData hook).
using tEndDrawUp = void(void* rhi);
using tEndOcclusionQuery = void(void* rhi, void* query);
tEndDrawUp* gEndDrawUpOrig = nullptr;
tEndOcclusionQuery* gEndOcclusionQueryOrig = nullptr;
bool gWedgeHooked = false;
std::atomic<int> gOtherEyeWedge{1};
bool gWedgeLogged = false;   // the settings reader's first line said it once
namespace ow = mevr::vr::other_eye_wedge;
struct WedgeContext {
    bool active = false;
    float m[16] = {};
    ow::Range range;
};
thread_local WedgeContext t_wedge;
thread_local bool t_wedgePending = false;   // the current query's draw had a box only the other eye sees
thread_local float t_umbraWedgeEye[16] = {};   // the eye matrix umbraEyeMatrix put in for this render's Umbra queries
thread_local bool t_umbraWedgeEyeValid = false;   // ... set this render (cleared at each scene render's start)
// The marked queries (their ID3D11Query), render thread only: few a frame, each read once a frame later.
// otherEyeWedge = 2 (research/111 "The wedge without its cost"): each mark also holds a query of ours, which the second
// eye's replay begins and ends around the same boxes against its own depth (draw_replay::SetQueryTap); the engine's read of
// the mark then answers with that query's count when the GPU has it, and "visible" when it doesn't yet.
constexpr int kWedgeMarks = 256;
void* gWedgeMarked[kWedgeMarks];
std::uint32_t gWedgeMarkedAt[kWedgeMarks];
ID3D11Query* gWedgeOurs[kWedgeMarks] = {};
std::uint8_t gWedgeState[kWedgeMarks] = {};   // ours: 0 not issued this frame, 1 begun by the replay, 2 ended (tested)
int gWedgeMarkCount = 0;
std::vector<ID3D11Query*> gWedgeFree;          // our queries no mark holds (kept for the session: at most kWedgeMarks)
ID3D11DeviceContext* gWedgeContext = nullptr;  // the game's immediate context, as the replay last used it
thread_local bool t_wedgeReplay = false;       // inside one Draw's replay of the second eye
std::uint32_t gWedgeFrame = 0;   // before-lights passes with the rule active: a mark unread for 8 of them is dropped
std::atomic<std::uint64_t> gWedgeDraws{0}, gWedgeGroups{0}, gWedgeMarks{0}, gWedgeRaised{0}, gWedgeDropped{0},
    gWedgeFaults{0}, gWedgeContexts{0}, gWedgeTested{0}, gWedgeHidden{0}, gWedgeShown{0}, gWedgeNotReady{0},
    gWedgeCreated{0};

int WedgeFind(void const* key) {
    for (int i = 0; i < gWedgeMarkCount; ++i) {
        if (gWedgeMarked[i] == key) {
            return i;
        }
    }
    return -1;
}
// Mark i goes; its query of ours back to the free list; the last mark moves into its place.
void WedgeRemoveAt(int i) {
    if (gWedgeOurs[i] != nullptr) {
        gWedgeFree.push_back(gWedgeOurs[i]);
    }
    --gWedgeMarkCount;
    gWedgeMarked[i] = gWedgeMarked[gWedgeMarkCount];
    gWedgeMarkedAt[i] = gWedgeMarkedAt[gWedgeMarkCount];
    gWedgeOurs[i] = gWedgeOurs[gWedgeMarkCount];
    gWedgeState[i] = gWedgeState[gWedgeMarkCount];
    gWedgeOurs[gWedgeMarkCount] = nullptr;
    gWedgeState[gWedgeMarkCount] = 0;
}
void WedgeUnmark(void* key) {
    if (int const i = WedgeFind(key); i >= 0) {
        WedgeRemoveAt(i);
    }
}
void WedgeMark(void* key) {
    if (int const i = WedgeFind(key); i >= 0) {   // marked again this frame: its query of ours waits for this replay
        gWedgeMarkedAt[i] = gWedgeFrame;
        gWedgeState[i] = 0;
        gWedgeMarks.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (gWedgeMarkCount == kWedgeMarks) {   // drop the stale
        int const before = gWedgeMarkCount;
        for (int i = gWedgeMarkCount - 1; i >= 0; --i) {
            if (gWedgeFrame - gWedgeMarkedAt[i] >= 8) {
                WedgeRemoveAt(i);
            }
        }
        gWedgeDropped.fetch_add(static_cast<std::uint64_t>(before - gWedgeMarkCount), std::memory_order_relaxed);
        if (gWedgeMarkCount == kWedgeMarks) {
            gWedgeDropped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    gWedgeMarked[gWedgeMarkCount] = key;
    gWedgeMarkedAt[gWedgeMarkCount] = gWedgeFrame;
    gWedgeOurs[gWedgeMarkCount] = nullptr;
    gWedgeState[gWedgeMarkCount] = 0;
    ++gWedgeMarkCount;
    gWedgeMarks.fetch_add(1, std::memory_order_relaxed);
}

// draw_replay's query tap: inside the second eye's replay, a marked query's Begin and End become ours (otherEyeWedge 2).
ID3D11Asynchronous* WedgeQueryTap(ID3D11DeviceContext* c, ID3D11Asynchronous* recorded, bool begin) {
    if (!t_wedgeReplay || gWedgeMarkCount == 0 || gOtherEyeWedge.load(std::memory_order_relaxed) != 2) {
        return nullptr;
    }
    int const i = WedgeFind(recorded);
    if (i < 0) {
        return nullptr;
    }
    if (!begin) {
        if (gWedgeState[i] != 1 || gWedgeOurs[i] == nullptr) {
            return nullptr;
        }
        gWedgeState[i] = 2;
        gWedgeTested.fetch_add(1, std::memory_order_relaxed);
        return gWedgeOurs[i];
    }
    if (gWedgeOurs[i] == nullptr) {
        if (!gWedgeFree.empty()) {
            gWedgeOurs[i] = gWedgeFree.back();
            gWedgeFree.pop_back();
        } else {
            ID3D11Device* device = nullptr;
            c->GetDevice(&device);
            D3D11_QUERY_DESC const desc{D3D11_QUERY_OCCLUSION, 0};
            ID3D11Query* query = nullptr;
            if (device == nullptr || FAILED(device->CreateQuery(&desc, &query))) {
                query = nullptr;
            }
            if (device != nullptr) {
                device->Release();
            }
            if (query == nullptr) {
                gWedgeFaults.fetch_add(1, std::memory_order_relaxed);
                return nullptr;
            }
            gWedgeCreated.fetch_add(1, std::memory_order_relaxed);
            gWedgeOurs[i] = query;
        }
    }
    gWedgeContext = c;
    gWedgeState[i] = 1;
    return gWedgeOurs[i];
}

// The rule's context for this render: one Draw a frame, its only render, the eye on its own frustum (mode 2). False
// otherwise (nothing is tested).
bool WedgeWanted() {
    return gWedgeHooked && gOtherEyeWedge.load(std::memory_order_relaxed) != 0 && t_renderIndex == 0 &&
           seam::g_oneDrawStereo.load(std::memory_order_relaxed);
}
bool WedgeBegin(float const* m) {
#if defined(MEVR_WITH_HALCYON)
    ow::Range range;
    if (!mevr::host::metric_stereo::OtherEyeWedge(0, &range)) {
        return false;
    }
    std::memcpy(t_wedge.m, m, sizeof(t_wedge.m));
    t_wedge.range = range;
    t_wedge.active = true;
    t_wedgePending = false;
    gWedgeContexts.fetch_add(1, std::memory_order_relaxed);
    return true;
#else
    (void)m;
    return false;
#endif
}
void WedgeEnd() {
    t_wedge.active = false;
    t_wedgePending = false;
}

// The RHI's user-pointer draw in progress, tested under SEH (render thread: a fault inside a hook there ends the thread
// behind the engine's own handler, CLAUDE.md's gotcha).
bool WedgeTestDraw(void* rhi) noexcept {
    __try {
        auto* const r = static_cast<std::uint8_t*>(rhi);
        auto const* const vertices = *reinterpret_cast<float const* const*>(r + kLayout.rhiUpVertexData);
        int const count = *reinterpret_cast<int const*>(r + kLayout.rhiUpVertexCount);
        int const stride = *reinterpret_cast<int const*>(r + kLayout.rhiUpVertexStride);
        if (vertices == nullptr || count <= 0 || count > 65536 || stride < 12 || stride % 4 != 0) {
            return false;
        }
        int groups = 0;
        bool const any = ow::AnyOnlyOther(vertices, count, stride / 4, t_wedge.m, t_wedge.range, &groups);
        gWedgeGroups.fetch_add(static_cast<std::uint64_t>(groups), std::memory_order_relaxed);
        return any;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gWedgeFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}
void EndDrawUpHook(void* rhi) {
    if (t_wedge.active && rhi != nullptr) {
        gWedgeDraws.fetch_add(1, std::memory_order_relaxed);
        if (WedgeTestDraw(rhi)) {
            t_wedgePending = true;
        }
    }
    gEndDrawUpOrig(rhi);
}
void* QueryResource(void* query) noexcept {
    __try {
        return query != nullptr ? *static_cast<void**>(query) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gWedgeFaults.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
}
void EndOcclusionQueryHook(void* rhi, void* query) {
    bool const pending = t_wedgePending;
    t_wedgePending = false;
    if (pending || gWedgeMarkCount != 0) {
        if (void* const key = QueryResource(query)) {
            if (pending) {
                WedgeMark(key);   // the query's next read answers visible
            } else {
                WedgeUnmark(key);   // a query ended again without a wedge box: its old mark is void
            }
        }
    }
    gEndOcclusionQueryOrig(rhi, query);
}

// The renderer's first view's TranslatedViewProjection (+0x1D0): the matrix the before-lights pass draws its boxes with.
bool ReadFirstViewTvp(void* renderer, float out[16]) noexcept {
    __try {
        auto* const r = static_cast<std::uint8_t*>(renderer);
        auto* const views = *reinterpret_cast<std::uint8_t* const*>(r + kRendererViews);
        if (views == nullptr || *reinterpret_cast<int const*>(r + kRendererViews + 8) <= 0) {
            return false;
        }
        std::memcpy(out, views + kViewTranslatedViewProj, sizeof(float) * 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gWedgeFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

void UmbraIssueQueriesInner(void* commander) {
    // umbraSharedVisibility = 2: the second eye issues no occluder queries (its visible set is the first eye's anyway);
    // the results read (command 6) then answers Umbra's pending queries as "visible" without touching the GPU.
    if (t_renderIndex == 1 && gUmbraSharedVisibility.load(std::memory_order_relaxed) >= 2) {
        gSecondEyeQueriesSkipped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    // otherEyeWedge: the boxes are drawn with the eye's world-space matrix this hook put in (on this render's first call;
    // a later call finds the view's parameters set and draws with the same matrix).
    auto const issue = [commander](float const* eyeMatrix) {
        bool const wedge = eyeMatrix != nullptr && WedgeWanted() && WedgeBegin(eyeMatrix);
        gUmbraIssueQueriesOrig(commander);
        if (wedge) {
            WedgeEnd();
        }
    };
    QueryView q;
    if (gUmbraEyeMatrix.load(std::memory_order_relaxed) == 0) {
        gUmbraIssueQueriesOrig(commander);
        return;
    }
    if (!ReadQueryView(commander, &q)) {
        issue(t_umbraWedgeEyeValid ? t_umbraWedgeEye : nullptr);
        return;
    }
    if (gTranslationSign == 0) {
        float plus[16], minus[16];
        TranslateRows(q.TV, q.pvt, 1.0f, plus);
        TranslateRows(q.TV, q.pvt, -1.0f, minus);
        gTranslationSign = NearlySame(plus, q.V) ? 1 : (NearlySame(minus, q.V) ? -1 : 0);
        log::Info("render levers: the view matrix is the translated one moved by {} the pre-view translation{}",
            gTranslationSign > 0 ? "plus" : (gTranslationSign < 0 ? "minus" : "neither"),
            gTranslationSign == 0 ? ": umbraEyeMatrix can't act this render" : "");
        if (gTranslationSign == 0) {
            gUmbraIssueQueriesOrig(commander);
            return;
        }
    }
    float eye[16];
    TranslateRows(q.TVP, q.pvt, static_cast<float>(gTranslationSign), eye);
    if (NearlySame(eye, q.VP)) {
        gUmbraMatrixSame.fetch_add(1, std::memory_order_relaxed);  // mode 1: nothing to fix
        gUmbraIssueQueriesOrig(commander);
        return;
    }
    if (!WriteViewProjection(q.view, eye)) {
        gUmbraIssueQueriesOrig(commander);
        return;
    }
    std::memcpy(t_umbraWedgeEye, eye, sizeof(eye));
    t_umbraWedgeEyeValid = true;
    issue(eye);
    WriteViewProjection(q.view, q.VP);  // the original bytes back (the RHI copied the matrix into its constants at once)
    gUmbraMatrixFixed.fetch_add(1, std::memory_order_relaxed);
}
// research/37 (the shown columns): Umbra's query boxes rasterise over the whole window, never the eye's scissor.
void UmbraIssueQueriesHook(void* commander) {
    draw_replay::ScissorExempt(true);
    UmbraIssueQueriesInner(commander);
    draw_replay::ScissorExempt(false);
}
std::uint8_t* gExe = nullptr;
bool gHooked = false;
// The world-drawn clock (WorldDrawn): GetTickCount64 at the last Present and at the last Present with a scene render.
std::atomic<bool> gSceneCounted{false};
std::atomic<std::uint64_t> gLastPresentMs{0};
std::atomic<std::uint64_t> gLastSceneRenderMs{0};
bool gShareHooked = false;
bool gReplayHooked = false;     // the light-targets hook marks where the draw replay (sharePass = 2) starts
bool gCommanderHooked = false;  // the commander's command(): the resolve's parts timed, the query wait switch

std::atomic<int> gUmbraQueryWait{1};  // 1 the game's own wait for query results; 0 never (an unready query = visible)
std::atomic<int> gPCoresOnly{0};
std::atomic<int> gSharePass{0};
std::atomic<bool> gShareFailed{false};   // an exception in a replay: off for the session
std::atomic<bool> gReplayFailed{false};  // the draw replay failed once: the engine's passes from then on
std::atomic<std::uint64_t> gReplayed{0}, gReplayFallbacks{0};

// Render thread (the deleter can also run on the game thread, hence the atomics it reads).
std::atomic<void*> gKeepCandidate{nullptr};  // the renderer whose deletion to hold back, while it renders
std::atomic<DWORD> gRenderThread{0};
void* gKept = nullptr;  // a finished renderer kept for the next compatible render
std::atomic<std::uint64_t> gShared{0}, gShareMismatches{0}, gShareUnused{0}, gShareExceptions{0};
// Why a first render wasn't kept (diagnostics, 2026-10-23: the first VR run kept none): ineligible renders and the
// last one's fields; renders finished without the deleter seeing the candidate; the deleter's calls and those on
// the candidate with other flags or from another thread (the last such flags).
std::atomic<std::uint64_t> gShareIneligible{0}, gShareNotKept{0}, gDeleteCalls{0}, gDeleteCandidateMissed{0};
std::atomic<int> gLastIneligible5C{0}, gLastIneligibleViews{0}, gLastIneligibleFlags{0};
std::atomic<std::uint64_t> gLastMissedFlags{0};
std::atomic<int> gAttachFailures{0};  // Presents with a pending eye diff the recorder couldn't attach for

// Render thread.
std::atomic<int> gRenderIndex{0};  // scene renders so far this frame
thread_local int t_renderIndex = -1;
// research/80: the eye render's renderer (SceneRenderHook's), null outside an eye render and inside a capture's; the depth
// taps fire only for a foreground pass and finish of this renderer.
thread_local void* t_eyeRenderer = nullptr;
bool gDepthTapsHooked = false;   // the depth layer's taps (Install: only where sharePass stands down, with submitDepth = 1)
std::atomic<RenderDepthTap> gRenderDepthTap{nullptr};
std::atomic<std::uint64_t> gDepthTapsOtherRenderer{0};
void TellRenderDepth(RenderPhase phase, void* renderer, float const* projection, std::uint32_t draws) {
    if (RenderDepthTap const tap = gRenderDepthTap.load(std::memory_order_relaxed)) {
        tap(phase, t_renderIndex, renderer, projection, draws);
    }
}
// A foreground pass or finish inside an eye render (not a capture's): the eye render's own, else counted.
bool DepthTapFor(void* renderer) {
    if (renderer == t_eyeRenderer && renderer != nullptr) {
        return true;
    }
    gDepthTapsOtherRenderer.fetch_add(1, std::memory_order_relaxed);
    return false;
}
thread_local bool t_skipPasses = false;   // sharePass = 3: the second render's pass functions return at once
thread_local bool t_replayToRightHalf = false;   // sharePass = 3: the replay's side-by-side rects go to the right half
draw_replay::ViewFields gFirstEyeViews;        // sharePass = 3: the first render's view fields, read at its deleter
bool gFirstEyeViewsValid = false;
std::atomic<void*> gCaptureCandidate{nullptr};  // the first render, whose view fields its deleter captures

// The commander's commands, by what they do: 3 visible instances, 5 the occluder flush and queries, 6 the query
// results (where the wait is), the rest (begin, end, debug).
constexpr int kUmbraParts = 4;
char const* const kUmbraPartNames[kUmbraParts] = {"instances", "occluder flush + queries", "query results", "other"};

struct Counters {
    std::atomic<std::uint64_t> frames{0};
    std::array<std::atomic<std::uint64_t>, kSlots + 1> rendersPerFrame{};  // [n] frames with n renders (last: more)
    std::array<std::atomic<std::uint64_t>, kSlots> renderTicks{};
    std::array<std::atomic<std::uint64_t>, kSlots> renders{};
    std::array<std::array<std::atomic<std::uint64_t>, kUmbraParts>, kSlots> umbraTicks{};
    std::array<std::array<std::atomic<std::uint64_t>, kUmbraParts>, kSlots> umbraCalls{};
    std::array<std::atomic<std::uint64_t>, kSlots> umbraMaxReadTicks{};  // the longest single results read
};
Counters gCounters;

int UmbraPart(unsigned code) {
    return code == 3 ? 0 : code == 5 ? 1 : code == 6 ? 2 : 3;
}

std::uint64_t Get(std::atomic<std::uint64_t> const& a) {
    return a.load(std::memory_order_relaxed);
}
void Add(std::atomic<std::uint64_t>& a, std::uint64_t n) {
    a.fetch_add(n, std::memory_order_relaxed);
}
int Slot(int index) {
    return index < 0 ? 0 : (index < kSlots ? index : kSlots - 1);
}

template <typename T>
T At(std::uintptr_t rva) {
    return reinterpret_cast<T>(gExe + rva);
}

// A layout group read in this game's own code (plugin/RenderLeversTable.hpp's Layout flags; all of them on LE1).
bool Verified(bool flag) {
    return flag;
}

// A lever's native prerequisites on this game: each row it needs is in engine/Addresses.hpp's table (by name) and, where
// the exe check ran, at its RVA; its layout group is verified. A lever without them stands down with one line. On LE1
// every row and layout is there, so this never logs and never skips.
struct Need {
    char const* row;
    std::uintptr_t rva;
};
bool LeverReady(char const* lever, std::initializer_list<Need> rows, bool layoutVerified) {
    std::string missing;
    for (Need const& need : rows) {
        bool ok = need.rva != 0;
        char const* why = "no row";
        if (ok && exe::Initialized()) {
            exe::Result const* const found = exe::Find(static_cast<std::uint32_t>(need.rva));
            ok = found != nullptr && exe::AtItsRva(found->status);
            why = "not at its RVA";
        }
        if (!ok) {
            missing += std::format("{}{} '{}'", missing.empty() ? "" : ", ", why, need.row);
        }
    }
    if (missing.empty() && layoutVerified) {
        return true;
    }
    log::Info("render levers: {} stands down on {}: {}{}{}", lever, kGameName, missing,
        !missing.empty() && !layoutVerified ? "; " : "", layoutVerified ? "" : "its layout isn't verified for this game");
    return false;
}
bool gSharePassReady = false;   // this game has sharePass's rows, layout and renderer seams (Install)
template <typename T>
T& Field(std::uint8_t* object, std::size_t offset) {
    return *reinterpret_cast<T*>(object + offset);
}

bool ShowFlag(std::uint8_t* renderer, unsigned bit) noexcept {
    if (!Verified(kShowFlagBitsPerWord != 0) || renderer == nullptr) {
        return true;  // unknown on this game: reads as set, so no renderer is eligible for the kept-renderer paths
    }
    __try {
        unsigned const perWord = *At<std::uint32_t*>(kShowFlagBitsPerWord);  // the show flags' bits per word (32)
        if (perWord == 0) {
            return true;
        }
        return (Field<std::uint32_t>(renderer, 0x28 + (bit / perWord) * 4) & (1u << (bit % perWord))) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

std::uint8_t* View(std::uint8_t* renderer, int index) {
    return Field<std::uint8_t*>(renderer, 0x60) + static_cast<std::size_t>(index) * kViewStride;
}

// A renderer SceneRenderB takes down the Umbra branch on (no hit proxies), with views. Show flag 8 was excluded
// as "wireframe" until the first VR run (2026-10-23) showed it set on every gameplay render: not that bit. A
// wireframe render can't pair anyway (Compatible wants the same show flags).
bool Eligible(std::uint8_t* renderer) noexcept {
    if (renderer == nullptr) return false;
    __try {
        int const views = Field<int>(renderer, 0x68);
        if (Field<int>(renderer, 0x5C) == 0 || views <= 0 || views > 4) {
            return false;
        }
        for (std::size_t i = 0; i < kLayout.ineligibleShowFlagCount; ++i) {   // LE1: 0x33 alone
            if (ShowFlag(renderer, kLayout.ineligibleShowFlags[i])) {
                return false;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Why the last pairing was refused (diagnostics, 2026-10-23: the first VR run refused every pair): a bit per test,
// and for the view block at +0x60 the mask of its 4-byte words that differed.
std::atomic<unsigned> gLastMismatch{0}, gLastMismatchWords{0};

// The same scene, target, flags and views (count, view state, rectangles): only the matrices differ.
bool Compatible(std::uint8_t* first, std::uint8_t* second) noexcept {
    if (first == nullptr || second == nullptr) return false;
    __try {
        unsigned why = 0;
        if (first == second) why |= 1;
        if (!Eligible(second)) why |= 2;
        if (Field<void*>(first, 0x00) != Field<void*>(second, 0x00)) why |= 4;
        if (Field<void*>(first, 0x18) != Field<void*>(second, 0x18)) why |= 8;
        if (std::memcmp(first + 0x28, second + 0x28, 12) != 0) why |= 16;
        if (Field<int>(first, 0x68) != Field<int>(second, 0x68)) why |= 32;
        if (why == 0) {
            int const count = Field<int>(first, 0x68);
            for (int i = 0; i < count; ++i) {
                std::uint8_t* const a = View(first, i);
                std::uint8_t* const b = View(second, i);
                if (Field<void*>(a, 0x08) != Field<void*>(b, 0x08)) why |= 64;
                unsigned words = 0;
                for (unsigned w = 0; w < (kViewCompareEnd - 0x60) / 4; ++w) {
                    if (std::memcmp(a + 0x60 + w * 4, b + 0x60 + w * 4, 4) != 0) words |= 1u << w;
                }
                if (words != 0) {
                    why |= 128;
                    gLastMismatchWords.store(words, std::memory_order_relaxed);
                }
            }
        }
        if (why != 0) {
            gLastMismatch.store(why, std::memory_order_relaxed);
            return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void CopyViewMatrices(std::uint8_t* to, std::uint8_t* from) noexcept {
    if (to == nullptr || from == nullptr) return;
    __try {
        int const count = Field<int>(to, 0x68);
        for (int i = 0; i < count; ++i) {
            std::uint8_t* const a = View(to, i);
            std::uint8_t* const b = View(from, i);
            for (ByteRange const& r : kViewPlainRanges) {
                std::memcpy(a + r.begin, b + r.begin, r.end - r.begin);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// SceneRenderB's Umbra branch after InitViews, on a renderer that already ran it, with this pass's matrices.
// Raw calls only (SEH). 0 done, 1 an exception (the caller turns the lever off).
int ReplaySEH(std::uint8_t* renderer) noexcept {
    __try {
        void* const rhi = *At<void**>(kDynamicRhiRva);
        void** const rhiTable = *reinterpret_cast<void***>(rhi);
        reinterpret_cast<void (*)(void*)>(rhiTable[0x628 / 8])(rhi);
        ++*At<int*>(kSceneFrameRva);
        Field<int>(renderer, 0xD8) = 1;
        At<void (*)(std::uint8_t)>(kWireframeStateRva)(0);
        void* const target = Field<void*>(renderer, 0x18);
        void** const targetTable = *reinterpret_cast<void***>(target);
        std::uint32_t const sizeY = reinterpret_cast<std::uint32_t (*)(void*)>(targetTable[0x20 / 8])(target);
        std::uint32_t const sizeX = reinterpret_cast<std::uint32_t (*)(void*)>(targetTable[0x18 / 8])(target);
        At<void (*)(void*, std::uint32_t, std::uint32_t, int)>(kAllocateTargetsRva)(
            At<void*>(kSceneRenderTargetsRva), sizeX, sizeY, 0);
        // InitViews' steps after the resolve that draw per view, in its order: the world DPG's lights into
        // the scene targets, then the world's opaque base pass, from these matrices.
        At<void (*)(void*, int)>(kDpgLightTargetsRva)(renderer, 1);
        // The resolve armed one base-pass flag per view (commander +0x34 + 8i; +0x38 is a second list only read on
        // the 0x1795288 path) and the first base pass cleared it: arm it again.
        std::uint8_t* const commander = At<std::uint8_t**>(kCommandersRva)[*At<int*>(kCommanderIndexRva)];
        for (int i = 0; i < Field<int>(renderer, 0x68); ++i) {
            Field<int>(commander, 0x34 + static_cast<std::size_t>(i) * 8) = 1;
        }
        At<void (*)(void*)>(kPrepassViewsRva)(renderer);
        int const translucency = static_cast<int>(At<std::uint64_t (*)(void*)>(kTranslucencyCheckRva)(renderer));
        std::uint32_t dirty = *At<std::uint32_t*>(kDepthDirtyRva);
        int foreground = 0;
        if (*At<int*>(kSkipBeforeLightsRva) == 0) {
            At<void (*)(void*)>(kBeforeLightsRva)(renderer);
        }
        auto const dpgPass = At<void (*)(void*, int, std::uint32_t*)>(kDpgPassRva);
        auto const dpgLights = At<void (*)(void*, int, int, std::uint32_t*, int)>(kDpgLightsRva);
        dpgPass(renderer, 1, &dirty);
        dpgLights(renderer, 1, translucency, &dirty, 1);
        Field<int>(renderer, 0x5C) = 0;
        At<std::uint64_t (*)(void*, int, int*, std::uint32_t*, int)>(kForegroundRva)(renderer, 2, &foreground, &dirty, 0);
        dpgPass(renderer, 2, &dirty);
        dpgLights(renderer, 2, translucency, &dirty, 0);
        Field<int>(renderer, 0x5C) = 1;
        At<void (*)(void*, int, std::uint32_t)>(kFinishRva)(renderer, translucency, dirty);
        reinterpret_cast<void (*)(void*)>(rhiTable[0x620 / 8])(rhi);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}

// POD SEH helper for CaptureViews: validates view count and copies plain view fields into caller-allocated storage.
bool CaptureViewsSEH(std::uint8_t* renderer, std::size_t perView, int maxViews, std::uint8_t* dst, int& outViews) noexcept {
    __try {
        int const views = Field<int>(renderer, 0x68);
        if (views <= 0 || views > maxViews) {
            return false;
        }
        std::size_t offset = 0;
        for (int i = 0; i < views; ++i) {
            std::uint8_t const* const v = View(renderer, i);
            if (v == nullptr) {
                return false;
            }
            for (ByteRange const& r : kViewCaptureRanges) {
                std::size_t const len = r.end - r.begin;
                std::memcpy(dst + offset, v + r.begin, len);
                offset += len;
            }
        }
        if (offset != perView * static_cast<std::size_t>(views)) {
            return false;
        }
        outViews = views;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool MaskUmbraParamsSEH(std::uint32_t* params, std::uint32_t clearBits, std::uint32_t& outBefore) noexcept {
    __try {
        std::uint32_t const before = *params;
        outBefore = before;
        *params = before & ~clearBits;
        write_journal::Wrote("render_levers.UmbraCameraParams", params, sizeof(*params));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void RestoreUmbraParamsSEH(std::uint32_t* params, std::uint32_t value) noexcept {
    __try {
        *params = value;
        write_journal::Wrote("render_levers.UmbraCameraParams.restore", params, sizeof(*params));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// The view fields that may differ between the eyes (the plain ranges), for the draw replay's substitution.
draw_replay::ViewFields CaptureViews(std::uint8_t* renderer) {
    draw_replay::ViewFields f;
    for (ByteRange const& r : kViewCaptureRanges) {
        f.perView += r.end - r.begin;
    }
    constexpr int kMaxViews = 4;
    std::vector<std::uint8_t> scratch(f.perView * static_cast<std::size_t>(kMaxViews));
    int views = 0;
    if (renderer != nullptr && CaptureViewsSEH(renderer, f.perView, kMaxViews, scratch.data(), views)) {
        f.views = views;
        scratch.resize(f.perView * static_cast<std::size_t>(views));
        f.bytes = std::move(scratch);
    }
    return f;
}

// sharePass = 2: the first eye's recorded draw calls re-issued for this eye (plugin/DrawReplay), inside the
// engine's own scene bookkeeping as ReplaySEH does it. 0 done, else failed (the caller falls back to ReplaySEH).
int ReplayDrawsSEH(std::uint8_t* renderer, draw_replay::ViewFields const& first,
    draw_replay::ViewFields const& second) noexcept {
    __try {
        void* const rhi = *At<void**>(kDynamicRhiRva);
        void** const rhiTable = *reinterpret_cast<void***>(rhi);
        reinterpret_cast<void (*)(void*)>(rhiTable[0x628 / 8])(rhi);
        ++*At<int*>(kSceneFrameRva);
        Field<int>(renderer, 0xD8) = 1;
        At<void (*)(std::uint8_t)>(kWireframeStateRva)(0);
        int const result = draw_replay::Replay(first, second, t_replayToRightHalf);
        reinterpret_cast<void (*)(void*)>(rhiTable[0x620 / 8])(rhi);
        return result;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 1;
    }
}

void ReleaseKept() {
    if (gKept != nullptr) {
        gDeleteRendererOrig(gKept, 1);
        gKept = nullptr;
        gShareUnused.fetch_add(1, std::memory_order_relaxed);
    }
}

// The second eye on the kept renderer: the draw replay (mode 2: 0 done, 1 an exception, 2 nothing to replay this
// frame, so the game renders the eye itself), or the engine's passes (mode 1: 0 done, 1 an exception). Mode 1
// left the game thread blocked inside Umbra on its first real run (2026-10-23, fake-headset session: the Umbra
// base pass outside the commander's resolve bracket, by the stacks); it stays opt-in until that's read.
int SecondEye(std::uint8_t* first, int mode, draw_replay::ViewFields const& before, draw_replay::ViewFields const& after) {
    if (mode == 2) {
        std::string why;
        if (draw_replay::Attached() && !gReplayFailed.load(std::memory_order_relaxed) && draw_replay::TailReplayable(&why)) {
            int const rc = ReplayDrawsSEH(first, before, after);
            if (rc == 0) {
                gReplayed.fetch_add(1, std::memory_order_relaxed);
                return 0;
            }
            gReplayFailed.store(true, std::memory_order_relaxed);
            log::Warn("render levers: the draw replay failed ({}); the game renders both eyes for the rest of the session", rc);
        }
        gReplayFallbacks.fetch_add(1, std::memory_order_relaxed);
        return 2;
    }
    return ReplaySEH(first);
}

// sharePass: true if this render was handled (rendered while kept, or replayed on the kept one). `mode` 1 or 2;
// `diff` records this pair for the eye diff (the recorder is attached then).
bool ShareOrKeep(std::uint8_t* renderer, int mode, bool diff) {
    bool const recorder = draw_replay::Attached() && (mode == 2 || diff);
    if (gKept != nullptr) {
        auto* const first = static_cast<std::uint8_t*>(gKept);
        gKept = nullptr;
        if (Compatible(first, renderer)) {
            if (diff) {
                // The eye diff: both eyes rendered by the game as usual, each recorded, so the share path's own
                // faults can't colour the comparison; the first eye's stream was recorded around its render.
                draw_replay::ViewFields const a = CaptureViews(first);
                draw_replay::ViewFields const b = CaptureViews(renderer);
                gDeleteRendererOrig(first, 1);
                draw_replay::BeginRecording(1);
                gSceneRenderOrig(renderer);
                draw_replay::EndRecording();
                draw_replay::WriteDiff(a, b, draw_replay::TakeDiffTag());
                return true;
            }
            draw_replay::ViewFields before, after;
            if (recorder) {
                before = CaptureViews(first);
            }
            CopyViewMatrices(first, renderer);
            if (recorder) {
                after = CaptureViews(first);
            }
            int const rc = SecondEye(first, mode, before, after);
            if (rc == 2) {
                gDeleteRendererOrig(first, 1);  // nothing to replay this frame: the game renders this eye itself
                return false;
            }
            if (rc != 0) {
                // Both renderers may be half-way through anything: leak them rather than free them.
                gShareFailed.store(true, std::memory_order_relaxed);
                gShareExceptions.fetch_add(1, std::memory_order_relaxed);
                return true;
            }
            gDeleteRendererOrig(renderer, 1);  // as SceneRenderB ends
            gDeleteRendererOrig(first, 1);
            gShared.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        gShareMismatches.fetch_add(1, std::memory_order_relaxed);
        gDeleteRendererOrig(first, 1);
    }
    if (!Eligible(renderer)) {
        gShareIneligible.fetch_add(1, std::memory_order_relaxed);
        gLastIneligible5C.store(Field<int>(renderer, 0x5C), std::memory_order_relaxed);
        gLastIneligibleViews.store(Field<int>(renderer, 0x68), std::memory_order_relaxed);
        gLastIneligibleFlags.store((ShowFlag(renderer, 0x33) ? 1 : 0) | (ShowFlag(renderer, 8) ? 2 : 0), std::memory_order_relaxed);
        return false;
    }
    gKeepCandidate.store(renderer, std::memory_order_relaxed);  // SceneRenderB's delete at its end: DeleteRendererHook
    if (recorder) {
        draw_replay::BeginRecording(0);
    }
    gSceneRenderOrig(renderer);
    if (recorder) {
        draw_replay::EndRecording();
    }
    gKeepCandidate.store(nullptr, std::memory_order_relaxed);
    if (gKept == nullptr) {
        gShareNotKept.fetch_add(1, std::memory_order_relaxed);  // the render ended without its deleter's call
    }
    return true;
}

// A scene capture renders inside the eye's render command (research/47): these say so for the pass hooks below. The
// renderer is noted as soon as a pass hook sees it, because the backbuffer hook has no other way to its view family.
thread_local int t_captureDepth = 0;
thread_local void* t_captureRenderer = nullptr;
thread_local std::uint32_t t_captureDraws = 0;    // MevrBridge::g_perfDraws spent inside captures, this eye render

// research/125 7j: the frame probe's GPU stages around the scene render and its pass hooks (nothing while no capture runs):
// 0 the frame's first scene render, 1 its second, 2 a capture's or any other.
int StageRender() {
    return t_captureDepth > 0 || t_renderIndex < 0 || t_renderIndex > 1 ? 2 : t_renderIndex;
}
class GpuStageScope {
public:
    explicit GpuStageScope(int stage) : stage_(stage), render_(StageRender()) { perf::GpuStage(stage_, render_, false); }
    ~GpuStageScope() { perf::GpuStage(stage_, render_, true); }
    GpuStageScope(GpuStageScope const&) = delete;
    GpuStageScope& operator=(GpuStageScope const&) = delete;

private:
    int stage_, render_;
};
void NoteCaptureRenderer(void* renderer) {
    if (t_captureDepth > 0) {
        t_captureRenderer = renderer;
    }
}

// 0x77BE00 (renderer, dpg): the world DPG's call is where the draw replay's tail starts (InitViews makes it right
// after the Umbra resolve, before the pre-pass; ReplaySEH makes it first).
void DpgLightTargetsHook(void* renderer, int dpg) {
    NoteCaptureRenderer(renderer);
    // Where a capture can run the Umbra branch itself (ME3), its light targets must not mark the eye's tail.
    if (dpg == 1 && !(Verified(kLayout.captureTakesUmbraBranch) && t_captureDepth > 0)) {
        draw_replay::MarkTail();
    }
    if (t_skipPasses) {
        return;  // mode 3: the replay re-issues it (the tail starts here)
    }
    gDpgLightTargetsOrig(renderer, dpg);
}

void* DeleteRendererHook(void* renderer, std::uint64_t flags) {
    if (gCaptureCandidate.load(std::memory_order_relaxed) == renderer) {
        gFirstEyeViews = CaptureViews(static_cast<std::uint8_t*>(renderer));
        gFirstEyeViewsValid = true;
        gCaptureCandidate.store(nullptr, std::memory_order_relaxed);
    }
    gDeleteCalls.fetch_add(1, std::memory_order_relaxed);
    if (renderer != nullptr && renderer == gKeepCandidate.load(std::memory_order_relaxed)) {
        if ((flags & 1) != 0 && GetCurrentThreadId() == gRenderThread.load(std::memory_order_relaxed)) {
            gKept = renderer;
            return renderer;
        }
        gDeleteCandidateMissed.fetch_add(1, std::memory_order_relaxed);
        gLastMissedFlags.store(flags, std::memory_order_relaxed);
    }
    return gDeleteRendererOrig(renderer, flags);
}

// The scene view state the renderer's first view renders through (gameplay: the one state both eyes share).
void* ViewStateOf(void* renderer) noexcept {
    if (renderer == nullptr) return nullptr;
    __try {
        auto* const r = static_cast<std::uint8_t*>(renderer);
        auto* const views = Field<std::uint8_t*>(r, kRendererViews);
        if (views == nullptr || Field<int>(r, kRendererViews + 8) <= 0) {
            return nullptr;
        }
        return Field<void*>(views, kViewState);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool SwapHistoryBytesSEH(void* state, std::uint8_t* saved) noexcept {
    if (state == nullptr) return false;
    __try {
        auto* const inState = static_cast<std::uint8_t*>(state) + kStateOcclusionHistory;
        std::uint8_t tmp[kOcclusionHistoryBytes];
        std::memcpy(tmp, inState, kOcclusionHistoryBytes);
        std::memcpy(inState, saved, kOcclusionHistoryBytes);
        std::memcpy(saved, tmp, kOcclusionHistoryBytes);
        write_journal::Wrote("render_levers.OcclusionHistory", inState, kOcclusionHistoryBytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadStateHistoryEmptySEH(void* state) noexcept {
    if (state == nullptr) return false;
    __try {
        return Field<int>(static_cast<std::uint8_t*>(state), kStateOcclusionHistory + 8) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Before a frame's scene render `index`: true when the second eye's own occlusion history was swapped into the state
// (EndEyeHistory swaps it back out).
bool BeginEyeHistory(void* renderer, int index) noexcept {
    if (!Verified(kLayout.occlusionHistoryVerified)) {
        return false;  // the view state's layout isn't read on this game: nothing of it is touched
    }
    void* const state = ViewStateOf(renderer);
    if (index == 0) {
        gFrameFirstState = state;
        gFrameFirstStateFresh = ReadStateHistoryEmptySEH(state);
        return false;
    }
    if (index != 1 || gPerEyeOcclusion.load(std::memory_order_relaxed) == 0 || state == nullptr) {
        return false;
    }
    if (state != gFrameFirstState) {
        gHistorySkipped.fetch_add(1, std::memory_order_relaxed);  // its own state already (Halcyon's cine states)
        return false;
    }
    if (state != gEyeOneHistoryState || gFrameFirstStateFresh) {
        std::memset(gEyeOneHistory, 0, sizeof(gEyeOneHistory));  // an empty TSet; the old one's memory is left behind
        gEyeOneHistoryState = state;
        gHistoryResets.fetch_add(1, std::memory_order_relaxed);
    }
    if (!SwapHistoryBytesSEH(state, gEyeOneHistory)) {
        return false;
    }
    gHistorySwaps.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void EndEyeHistory(bool swapped) noexcept {
    if (!swapped) {
        return;
    }
    (void)SwapHistoryBytesSEH(gEyeOneHistoryState, gEyeOneHistory);
}

struct EyeHistoryScope {
    bool swapped = false;
    explicit EyeHistoryScope(bool s) noexcept : swapped(s) {}
    void Release() noexcept {
        if (swapped) {
            EndEyeHistory(true);
            swapped = false;
        }
    }
    ~EyeHistoryScope() { Release(); }
    EyeHistoryScope(EyeHistoryScope const&) = delete;
    EyeHistoryScope& operator=(EyeHistoryScope const&) = delete;
};

// ---- sharePass = 3: the second render keeps its resolve, the replay takes its passes (research/37) ---------------
// Umbra's command streams are 512-byte buffers drained by the resolve, one frame behind the game thread's pushes: two
// FViewportClient::Draw calls a frame need two resolves (experiment 1 froze the game with one). So the second render
// runs the engine's InitViews (CalcSceneView was the game thread's; the resolve drains the stream) with the pass
// functions after the resolve returning at once for it, and then re-issues the first render's recorded tail with the
// second render's view bytes substituted. The first render is recorded (stream 0) and its view fields kept.
std::atomic<std::uint64_t> gMode3Replays{0};
std::atomic<std::uint64_t> gFirstDrawsIssued{0}, gFirstDrawsRecorded{0}, gFirstRendersShort{0};
std::atomic<std::uint64_t> gMode3NotReplayable{0};
std::atomic<std::uint64_t> gMode3PassesSkipped{0};
std::mutex gBlockerMutex;
std::string gMode3LastBlocker;
void SetMode3Blocker(std::string why) {
    std::lock_guard lock(gBlockerMutex);
    gMode3LastBlocker = std::move(why);
}
std::string GetMode3Blocker() {
    std::lock_guard lock(gBlockerMutex);
    return gMode3LastBlocker;
}
bool gPassHooksInstalled = false;

using tPassVoid = void(void* renderer);
using tDpgPass = void(void* renderer, int dpg, std::uint32_t* dirty);
using tDpgLights = void(void* renderer, int dpg, int translucency, std::uint32_t* dirty, int flag);
using tForeground = std::uint64_t(void* renderer, int dpg, int* out, std::uint32_t* dirty, int flag);
using tFinish = void(void* renderer, int translucency, std::uint32_t dirty);
using tCaptureScene = void(void* captureInfo, void* mainRenderer);
using tBeginBackBuffer = void(void* targets, int flags);
tPassVoid* gPrepassOrig = nullptr;
tPassVoid* gBeforeLightsOrig = nullptr;
tDpgPass* gDpgPassOrig = nullptr;
tDpgLights* gDpgLightsOrig = nullptr;
tForeground* gForegroundOrig = nullptr;
tFinish* gFinishOrig = nullptr;

#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
// research/78 "Effects that write no depth": the scene colour the hybrid's near render draws into, learned from what its base
// pass leaves bound (held with a reference: the same texture frame after frame while its size holds), cleared to black before
// the next near render's base pass. Render thread.
ID3D11RenderTargetView* gNearSceneColour = nullptr;
int gNearSceneColourChanges = 0;
void LearnNearSceneColour(ID3D11DeviceContext* context) {
    ID3D11RenderTargetView* bound = nullptr;
    context->OMGetRenderTargets(1, &bound, nullptr);
    if (bound == gNearSceneColour) {
        if (bound != nullptr) bound->Release();
        return;
    }
    if (gNearSceneColour != nullptr) gNearSceneColour->Release();
    gNearSceneColour = bound;   // keeps OMGetRenderTargets' reference
    if (++gNearSceneColourChanges > 4) return;
    D3D11_TEXTURE2D_DESC desc{};
    if (bound != nullptr) {
        ID3D11Resource* resource = nullptr;
        bound->GetResource(&resource);
        ID3D11Texture2D* texture = nullptr;
        if (resource != nullptr && SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&texture)))) {
            texture->GetDesc(&desc);
            texture->Release();
        }
        if (resource != nullptr) resource->Release();
    }
    log::Info("render levers: the hybrid's near render draws into {} (format {}, {}x{}); it starts black from its next render "
              "(research/78 \"Effects that write no depth\")", bound != nullptr ? "a scene colour" : "no bound target",
              static_cast<int>(desc.Format), desc.Width, desc.Height);
}

// ---- AFW in-engine pre-translucency HDR opaque warp (LE2/LE3, render thread) ------------------------------------------
using tRenderFog = std::uint32_t(void* renderer, int dpg);
using tRenderDistortion = std::uint32_t(void* renderer, std::uint32_t dpg);
using tRenderTranslucency = std::uint32_t(void* renderer, std::uint32_t dpg);
using tRenderDpgPostProcess = std::uint32_t(void* renderer, std::uint32_t dpg, std::uint32_t preTranslucency);
using tFinishSceneColor = void(void* sceneRenderTargets, void const* resolveParams);
using tFinishSceneDepthNoParams = void(void* sceneRenderTargets);
using tFinishSceneDepthParams = void(void* sceneRenderTargets, void const* resolveParams);

tRenderFog* gRenderFogOrig = nullptr;
tRenderDistortion* gRenderDistortionOrig = nullptr;
tRenderTranslucency* gRenderTranslucencyOrig = nullptr;
tRenderDpgPostProcess* gRenderDpgPostProcessOrig = nullptr;
bool gInEngineHooksInstalled = false;

struct AfwInEngineState {
    mevr::d3d11::alternate_eye::HdrOpaqueWarp warp;
    ID3D11Texture2D* sceneColorTex = nullptr;
    ID3D11Texture2D* sceneDepthTex = nullptr;
    bool pass0Ready = false;
    mevr::d3d11::alternate_eye::Camera pass0Cam{};
    float pass0FullP10 = 0.0f, pass0FullP14 = 0.0f;
    UINT pass0ViewX = 0, pass0ViewY = 0, pass0ViewW = 0, pass0ViewH = 0;
    std::uint64_t lastPass0Ms = 0;
    int lastFullEye = -1;
    int targetLogs = 0;
    int failLogs = 0;
    int okLogs = 0;
};
AfwInEngineState& InEngineState() {
    // Heap-allocated so D3D11 COM release never runs during DLL_PROCESS_DETACH.
    static auto& state = *new AfwInEngineState;
    return state;
}

bool IsAfwDepthFormat(DXGI_FORMAT f) noexcept {
    switch (f) {
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        return true;
    default:
        return false;
    }
}

void LearnAfwSceneTargets(ID3D11DeviceContext* context) noexcept {
    if (context == nullptr) return;
    auto& s = InEngineState();
    ID3D11RenderTargetView* rtv = nullptr;
    ID3D11DepthStencilView* dsv = nullptr;
    context->OMGetRenderTargets(1, &rtv, &dsv);
    bool changed = false;
    D3D11_TEXTURE2D_DESC cDesc{}, dDesc{};
    if (rtv != nullptr) {
        ID3D11Resource* res = nullptr;
        rtv->GetResource(&res);
        ID3D11Texture2D* tex = nullptr;
        if (res != nullptr && SUCCEEDED(res->QueryInterface(IID_PPV_ARGS(&tex)))) {
            tex->GetDesc(&cDesc);
            if (cDesc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT && cDesc.SampleDesc.Count == 1 && cDesc.Width >= 256) {
                if (tex != s.sceneColorTex) {
                    if (s.sceneColorTex != nullptr) s.sceneColorTex->Release();
                    s.sceneColorTex = tex;
                    s.sceneColorTex->AddRef();
                    changed = true;
                }
            }
            tex->Release();
        }
        if (res != nullptr) res->Release();
        rtv->Release();
    }
    if (dsv != nullptr) {
        ID3D11Resource* res = nullptr;
        dsv->GetResource(&res);
        ID3D11Texture2D* tex = nullptr;
        if (res != nullptr && SUCCEEDED(res->QueryInterface(IID_PPV_ARGS(&tex)))) {
            tex->GetDesc(&dDesc);
            if (IsAfwDepthFormat(dDesc.Format) && dDesc.SampleDesc.Count == 1 && dDesc.Width >= 256) {
                if (tex != s.sceneDepthTex) {
                    if (s.sceneDepthTex != nullptr) s.sceneDepthTex->Release();
                    s.sceneDepthTex = tex;
                    s.sceneDepthTex->AddRef();
                    changed = true;
                }
            }
            tex->Release();
        }
        if (res != nullptr) res->Release();
        dsv->Release();
    }
    if (changed && s.targetLogs < 6) {
        ++s.targetLogs;
        if (s.sceneColorTex) s.sceneColorTex->GetDesc(&cDesc);
        if (s.sceneDepthTex) s.sceneDepthTex->GetDesc(&dDesc);
        log::Info("render levers: AFW in-engine scene targets learned: colour fmt {} {}x{}, depth fmt {} {}x{}",
                  static_cast<int>(cDesc.Format), cDesc.Width, cDesc.Height,
                  static_cast<int>(dDesc.Format), dDesc.Width, dDesc.Height);
    }
}

struct AfwViewData {
    mevr::d3d11::alternate_eye::Camera cam{};
    float p10 = 0.0f, p14 = 0.0f;
    UINT vx = 0, vy = 0, vw = 0, vh = 0;
};

bool ReadAfwViewDataSEH(std::uint8_t* renderer, AfwViewData& out) noexcept {
    __try {
        auto* const views = *reinterpret_cast<std::uint8_t* const*>(renderer + kRendererViews);
        if (views == nullptr || *reinterpret_cast<int const*>(renderer + kRendererViews + 8) < 1) return false;
        float p[16];
        std::memcpy(p, views + kViewProjectionMatrix, sizeof(p));
        if (!(std::abs(p[15]) <= 0.00001f && std::abs(p[11]) >= 0.001f &&
              std::isfinite(p[10]) && std::isfinite(p[11]) && std::isfinite(p[14]) && std::abs(p[14]) >= 0.001f))
            return false;
        std::memcpy(out.cam.view.tvp.data(), views + kViewTranslatedViewProj, sizeof(out.cam.view.tvp));
        std::memcpy(out.cam.view.preViewTranslation.data(), views + kViewPreViewTranslation, sizeof(out.cam.view.preViewTranslation));
        out.cam.a = p[10] / p[11];
        out.cam.b = p[14];
        out.p10 = p[10];
        out.p14 = p[14];
        int const vx = *reinterpret_cast<int const*>(views + 0x74);
        int const vy = *reinterpret_cast<int const*>(views + 0x78);
        int const vw = *reinterpret_cast<int const*>(views + 0x7C);
        int const vh = *reinterpret_cast<int const*>(views + 0x80);
        if (vx < 0 || vy < 0 || vw <= 0 || vh <= 0) return false;
        out.vx = static_cast<UINT>(vx);
        out.vy = static_cast<UINT>(vy);
        out.vw = static_cast<UINT>(vw);
        out.vh = static_cast<UINT>(vh);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void AfwMul4x4(float* out, float const* a, float const* b) noexcept {
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            float v = 0.0f;
            for (int k = 0; k < 4; ++k) v += a[r * 4 + k] * b[k * 4 + c];
            out[r * 4 + c] = v;
        }
}

bool AfwInverse4x4(float const* m, float* out) noexcept {
    float inv[16];
    inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
    inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
    inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
    inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
    inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
    inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
    inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
    inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
    inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
    inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
    inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
    inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
    inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
    inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
    inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
    inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];
    float det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
    if (!std::isfinite(det) || std::fabs(det) < 1e-25f) return false;
    det = 1.0f / det;
    for (int i = 0; i < 16; ++i) out[i] = inv[i] * det;
    return true;
}

bool RestorePass1ViewFullFarSEH(std::uint8_t* renderer, float fullP10, float fullP14,
                                std::array<float, 16> const& destTvp) noexcept {
    __try {
        auto* const views = *reinterpret_cast<std::uint8_t* const*>(renderer + kRendererViews);
        if (views == nullptr || *reinterpret_cast<int const*>(renderer + kRendererViews + 8) < 1) return false;
        auto* const proj = reinterpret_cast<float*>(views + kViewProjectionMatrix);
        auto* const vm = reinterpret_cast<float const*>(views + kViewViewMatrix);
        auto* const vp = reinterpret_cast<float*>(views + kViewViewProj);
        auto* const tvp = reinterpret_cast<float*>(views + kViewTranslatedViewProj);
        proj[10] = fullP10;
        proj[14] = fullP14;
        AfwMul4x4(vp, vm, proj);
        std::memcpy(tvp, destTvp.data(), sizeof(float) * 16);
        // Refresh the 3 canonical cached inverse matrices (LE2/LE3 FSceneView layout: 0x210, 0x2A0, 0x2E0).
        float inv[16];
        if (AfwInverse4x4(tvp, inv)) std::memcpy(views + 0x210, inv, sizeof(inv));
        if (AfwInverse4x4(proj, inv)) std::memcpy(views + 0x2A0, inv, sizeof(inv));
        if (AfwInverse4x4(vp, inv)) std::memcpy(views + 0x2E0, inv, sizeof(inv));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void AfwResolveEngineTargetsSEH() noexcept {
    if (gExe == nullptr || kSceneRenderTargetsRva == 0) return;
#pragma pack(push, 4)
    struct ResolveParams {
        int cubeFace = 0;
        int x1 = -1, y1 = -1, x2 = -1, y2 = -1;
        void* dest = nullptr;
    };
#pragma pack(pop)
    static_assert(offsetof(ResolveParams, dest) == 0x14);
    ResolveParams const fullRect{};
    void* const targets = gExe + kSceneRenderTargetsRva;
    static int resolveFaults = 0;
    __try {
        if (kFinishSceneDepthRva != 0) {
            if (kLayout.finishSceneDepthTakesParams) {
                reinterpret_cast<tFinishSceneDepthParams*>(gExe + kFinishSceneDepthRva)(targets, &fullRect);
            } else {
                reinterpret_cast<tFinishSceneDepthNoParams*>(gExe + kFinishSceneDepthRva)(targets);
            }
        }
        if (kFinishSceneColorRva != 0) {
            reinterpret_cast<tFinishSceneColor*>(gExe + kFinishSceneColorRva)(targets, &fullRect);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++resolveFaults <= 4) {
            log::Warn("render levers: AFW in-engine scene target resolve faulted ({})", resolveFaults);
        }
    }
}

void AfwPreTranslucencyBoundary(void* renderer) noexcept {
    if (!t_afwInEngine || t_afwPreTranslucencyDone || t_captureDepth != 0 || renderer != t_eyeRenderer) return;
    t_afwPreTranslucencyDone = true;
    ID3D11DeviceContext* const context = gPresentContext;
    if (context == nullptr) return;
    auto& s = InEngineState();
    LearnAfwSceneTargets(context);
    ID3D11Texture2D* const colorTex = s.sceneColorTex;
    ID3D11Texture2D* const depthTex = s.sceneDepthTex != nullptr ? s.sceneDepthTex : depth_layer::capture::SceneDepthTexture();
    if (colorTex == nullptr || depthTex == nullptr) return;
    AfwViewData vd{};
    if (!ReadAfwViewDataSEH(static_cast<std::uint8_t*>(renderer), vd)) return;

    if (t_renderIndex == 0) {
        if (alternate_eye::IsForegroundProjection(vd.cam.a, vd.cam.b)) return;
        AfwSnapshotPass0RelevanceSEH(static_cast<std::uint8_t*>(renderer));
        if (s.warp.CapturePass0(context, colorTex, depthTex, vd.vw, vd.vh, vd.vx, vd.vy)) {
            s.pass0Cam = vd.cam;
            s.pass0FullP10 = vd.p10;
            s.pass0FullP14 = vd.p14;
            s.pass0ViewX = vd.vx;
            s.pass0ViewY = vd.vy;
            s.pass0ViewW = vd.vw;
            s.pass0ViewH = vd.vh;
            s.pass0Ready = true;
        }
        return;
    }

    if (t_renderIndex == 1 && s.pass0Ready && alternate_eye::IsForegroundProjection(vd.cam.a, vd.cam.b)) {
        namespace afw = mevr::d3d11::alternate_eye;
        int const eye = afw::EyeOf(s.pass0Cam, vd.cam);
        if (eye < 0) {
            alternate_eye::inEngineFallbacks.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        afw::Camera const dest = afw::WithDepthTerms(vd.cam, s.pass0Cam.a, s.pass0Cam.b);
        auto const now = GetTickCount64();
        bool const useHistory = s.lastFullEye == (1 - eye) && now - s.lastPass0Ms <= 100 &&
                                s.warp.HasCompatibleHistory(1 - eye, dest);
        bool const debugView = alternate_eye::inEngineDebugView.load(std::memory_order_relaxed);
        char const* failReason = nullptr;
        if (!s.warp.InjectPass1(context, colorTex, depthTex, s.pass0Cam, dest, alternate_eye::kForegroundFar,
                                vd.cam.a, vd.cam.b, eye, useHistory, debugView, vd.vx, vd.vy, vd.vw, vd.vh, &failReason)) {
            alternate_eye::inEngineFallbacks.fetch_add(1, std::memory_order_relaxed);
            if (s.failLogs < 8) {
                ++s.failLogs;
                log::Warn("render levers: AFW in-engine InjectPass1 failed ({})", failReason ? failReason : "unknown");
            }
            return;
        }
        if (!RestorePass1ViewFullFarSEH(static_cast<std::uint8_t*>(renderer), s.pass0FullP10, s.pass0FullP14, dest.view.tvp)) {
            alternate_eye::inEngineFallbacks.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        AfwResolveEngineTargetsSEH();
        s.lastFullEye = eye;
        s.lastPass0Ms = now;
        alternate_eye::inEngineActualEye.store(eye, std::memory_order_relaxed);
        alternate_eye::inEngineHistoryUsed.store(useHistory, std::memory_order_relaxed);
        alternate_eye::inEngineWarpedThisFrame.store(true, std::memory_order_release);
        alternate_eye::inEngineWarps.fetch_add(1, std::memory_order_relaxed);
        if (s.okLogs < 2) {
            ++s.okLogs;
            log::Info("render levers: AFW in-engine pre-translucency HDR warp active (eye {}, {}x{}, history {})",
                      eye, vd.vw, vd.vh, useHistory ? "yes" : "warming");
        }
    }
}

std::uint32_t RenderFogHook(void* renderer, int dpg) {
    if (dpg == 1) AfwPreTranslucencyBoundary(renderer);
    return gRenderFogOrig(renderer, dpg);
}
std::uint32_t RenderDistortionHook(void* renderer, std::uint32_t dpg) {
    if (dpg == 1) AfwPreTranslucencyBoundary(renderer);
    return gRenderDistortionOrig(renderer, dpg);
}
std::uint32_t RenderTranslucencyHook(void* renderer, std::uint32_t dpg) {
    if (dpg == 1) AfwPreTranslucencyBoundary(renderer);
    return gRenderTranslucencyOrig(renderer, dpg);
}
std::uint32_t RenderDpgPostProcessHook(void* renderer, std::uint32_t dpg, std::uint32_t preTranslucency) {
    if (dpg == 1 && preTranslucency == 0) AfwPreTranslucencyBoundary(renderer);
    return gRenderDpgPostProcessOrig(renderer, dpg, preTranslucency);
}
#endif
void PrepassHook(void* renderer) {
    if (t_skipPasses) { gMode3PassesSkipped.fetch_add(1, std::memory_order_relaxed); return; }
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    bool const nearRender = t_afwClearNear && t_captureDepth == 0 && renderer == t_eyeRenderer;
    ID3D11DeviceContext* const context = gPresentContext;
    if (nearRender && context != nullptr && gNearSceneColour != nullptr) {
        float const black[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        context->ClearRenderTargetView(gNearSceneColour, black);
        alternate_eye::nearColourClears.fetch_add(1, std::memory_order_relaxed);
        alternate_eye::nearColourCleared.store(true, std::memory_order_relaxed);
    }
#endif
    {
        GpuStageScope const stage(vr::frame_probe::kStageUmbraBase);
        gPrepassOrig(renderer);
    }
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    if (nearRender && context != nullptr) LearnNearSceneColour(context);
    if (t_afwInEngine && t_captureDepth == 0 && renderer == t_eyeRenderer && context != nullptr)
        LearnAfwSceneTargets(context);
#endif
}
void BeforeLightsHook(void* renderer) {
    if (t_skipPasses) { return; }
    // otherEyeWedge: the pass draws its occlusion boxes with the first view's TranslatedViewProjection.
    float tvp[16];
    bool const wedge = WedgeWanted() && renderer == t_eyeRenderer && ReadFirstViewTvp(renderer, tvp) && WedgeBegin(tvp);
    if (wedge) {
        ++gWedgeFrame;
    }
    draw_replay::ScissorExempt(true);    // the engine's own occlusion boxes: the whole window (research/37)
    {
        GpuStageScope const stage(vr::frame_probe::kStageBeforeLights);
        gBeforeLightsOrig(renderer);
    }
    draw_replay::ScissorExempt(false);
    if (wedge) {
        WedgeEnd();
    }
}
void DpgPassHook(void* renderer, int dpg, std::uint32_t* dirty) {
    NoteCaptureRenderer(renderer);
    if (t_skipPasses) { return; }
    GpuStageScope const stage(vr::frame_probe::kStageDpgPass);
    gDpgPassOrig(renderer, dpg, dirty);
}
void DpgLightsHook(void* renderer, int dpg, int translucency, std::uint32_t* dirty, int flag) {
    NoteCaptureRenderer(renderer);
    if (t_skipPasses) { return; }
    GpuStageScope const stage(vr::frame_probe::kStageDpgLights);
    gDpgLightsOrig(renderer, dpg, translucency, dirty, flag);
}
void TellForeground();   // research/78, below
std::uint64_t ForegroundHook(void* renderer, int dpg, int* out, std::uint32_t* dirty, int flag) {
    NoteCaptureRenderer(renderer);
    if (t_skipPasses) { if (out != nullptr) *out = 0; return 0; }
    GpuStageScope const stage(vr::frame_probe::kStageForeground);
    if (t_renderIndex == 0 && t_captureDepth == 0) {
        TellForeground();   // research/78 run 3: the world's depth is whole here, before the foreground clears it
    }
    // research/80: the sequels' eye renders (the engine's own, each eye), every one of them, and the draws the pass made.
    if (!gDepthTapsHooked || t_renderIndex < 0 || t_captureDepth != 0 || !DepthTapFor(renderer)) {
        return gForegroundOrig(renderer, dpg, out, dirty, flag);
    }
    TellRenderDepth(RenderPhase::ForegroundBegins, renderer, nullptr, 0);
    std::uint32_t const drawsBefore = Draws();
    std::uint64_t const result = gForegroundOrig(renderer, dpg, out, dirty, flag);
    TellRenderDepth(RenderPhase::ForegroundEnds, renderer, nullptr, Draws() - drawsBefore);
    return result;
}
void ReplaySecondEyeInFinish(std::uint8_t* renderer);
int OneDrawSecondEyeGuarded(std::uint8_t* renderer) noexcept;
int OneDrawCheckGuarded(std::uint8_t* renderer, bool recorded) noexcept;
thread_local bool t_oneDrawFinish = false;   // the finish ends this eye's recording
thread_local bool t_oneDrawCheck = false;    // the fallback checks this eye without replaying it
void CaptureFinished(void* renderer);   // below: a capture's render reached its finish (counted, logged)
// research/80: the render's first view's projection (renderer +0x60 views, +0x68 count, the view's +0xD0), read under SEH.
bool ReadRenderProjection(std::uint8_t* renderer, float out[16]) noexcept {
    __try {
        std::uint8_t* const views = Field<std::uint8_t*>(renderer, kRendererViews);
        if (views == nullptr || Field<int>(renderer, kRendererViews + 8) < 1) {
            return false;
        }
        std::memcpy(out, views + kViewProjectionMatrix, sizeof(float) * 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void TellRenderEnd(void* renderer) {
    float projection[16];
    bool const read = ReadRenderProjection(static_cast<std::uint8_t*>(renderer), projection);
    TellRenderDepth(RenderPhase::End, renderer, read ? projection : nullptr, 0);
}
void FinishHook(void* renderer, int translucency, std::uint32_t dirty) {
    if (t_captureDepth > 0) {   // never the eye's finish: the eye's one-Draw flags were cleared for the capture
        NoteCaptureRenderer(renderer);
        {
            GpuStageScope const stage(vr::frame_probe::kStageFinish);
            gFinishOrig(renderer, translucency, dirty);
        }
        CaptureFinished(renderer);
        return;
    }
    if (t_skipPasses) {
        GpuStageScope const stage(vr::frame_probe::kStageSecondEye);
        ReplaySecondEyeInFinish(static_cast<std::uint8_t*>(renderer));
        return;
    }
    {
        GpuStageScope const stage(vr::frame_probe::kStageFinish);
        gFinishOrig(renderer, translucency, dirty);
    }
    if (gDepthTapsHooked && t_renderIndex >= 0 && DepthTapFor(renderer)) {
        TellRenderEnd(renderer);   // research/80: the eye render's depth at its end, and its projection
    }
    bool const recorded = t_oneDrawFinish;
    if (recorded) {
        t_oneDrawFinish = false;
        draw_replay::EndRecording();
    }
    // The first eye is in the backbuffer and its views are still alive.
    if (t_oneDrawCheck) {
        t_oneDrawCheck = false;
        OneDrawCheckGuarded(static_cast<std::uint8_t*>(renderer), recorded);
    } else if (recorded) {
        GpuStageScope const stage(vr::frame_probe::kStageSecondEye);
        OneDrawSecondEyeGuarded(static_cast<std::uint8_t*>(renderer));
    }
}

// The frame's second render in mode 3: the engine's InitViews with its resolve, the pass functions returning at once,
// and in its finish (the renderer alive, its view fields final) the replay of the first eye's tail. True = handled.

void ReplaySecondEyeInFinish(std::uint8_t* renderer) {
    draw_replay::ViewFields const second = CaptureViews(renderer);
    std::string why;
    if (!gFirstEyeViewsValid || gFirstEyeViews.views != second.views || gFirstEyeViews.perView != second.perView) {
        gMode3NotReplayable.fetch_add(1, std::memory_order_relaxed);
        SetMode3Blocker(std::format("first-eye views {}x{} vs {}x{}", gFirstEyeViews.views, gFirstEyeViews.perView, second.views, second.perView));
        return;
    }
    if (!draw_replay::Attached() || !draw_replay::TailReplayable(&why)) {
        gMode3NotReplayable.fetch_add(1, std::memory_order_relaxed);
        SetMode3Blocker(why.empty() ? "recorder not attached" : why);
        return;
    }
    t_skipPasses = false;   // the replay's own calls go through the pass hooks' originals untouched (none are called)
    t_replayToRightHalf = false;  // the eyes render in turn into the whole backbuffer (Halcyon's pass-0 snapshot takes the first): no half
    int const rc = ReplayDrawsSEH(renderer, gFirstEyeViews, second);
    t_replayToRightHalf = false;
    t_skipPasses = true;
    if (rc == 0) {
        gMode3Replays.fetch_add(1, std::memory_order_relaxed);
    } else {
        gMode3NotReplayable.fetch_add(1, std::memory_order_relaxed);
        SetMode3Blocker(std::format("replay returned {}", rc));
    }
}

bool SecondRenderMode3(std::uint8_t* renderer) {
    t_skipPasses = true;
    gSceneRenderOrig(renderer);
    t_skipPasses = false;
    return true;
}

// ---- sharePass = 5: one FViewportClient::Draw a frame, the second eye's view synthesised (research/37) ----------
std::atomic<std::uint64_t> gMode5Replays{0}, gMode5NoRecord{0}, gMode5NotReplayable{0}, gMode5SecondRenders{0};
std::string gMode5LastBlocker;
void SetMode5Blocker(std::string why) {
    std::lock_guard lock(gBlockerMutex);
    gMode5LastBlocker = std::move(why);
}
std::string GetMode5Blocker() {
    std::lock_guard lock(gBlockerMutex);
    return gMode5LastBlocker;
}
std::atomic<EyeRenderTap> gEyeRenderTap{nullptr};   // research/78: SetEyeRenderTap

void TellForeground() {
    EyeRenderTap const tap = gEyeRenderTap.load(std::memory_order_relaxed);
    if (tap == nullptr) {
        return;
    }
    draw_replay::CaptureSuspend const suspended = draw_replay::SuspendForCapture();   // the tap's copies are never recorded
    tap(3, nullptr, nullptr, nullptr);
    draw_replay::ResumeAfterCapture(suspended);
}

void TellEyeRender(int phase, draw_replay::ViewFields const& fields, float const* jitterNdc) {
    EyeRenderTap const tap = gEyeRenderTap.load(std::memory_order_relaxed);
    constexpr std::size_t kP = CapturedOffset(0xD0);   // the view's projection matrix, as the first eye rendered it
    constexpr std::size_t kTVP = CapturedOffset(0x1D0), kPvt = CapturedOffset(0x250);
    static_assert(kP != SIZE_MAX && kTVP != SIZE_MAX && kPvt != SIZE_MAX);
    if (tap == nullptr || fields.views < 1 || fields.perView < kPvt + 12) {
        return;
    }
    float projection[16];
    std::memcpy(projection, fields.bytes.data() + kP, sizeof(projection));
    vr::motion_capture::View view;
    std::memcpy(view.tvp.data(), fields.bytes.data() + kTVP, sizeof(view.tvp));
    std::memcpy(view.preViewTranslation.data(), fields.bytes.data() + kPvt, sizeof(view.preViewTranslation));
    tap(phase, projection, phase == 2 ? nullptr : &view, jitterNdc);
}

void Mul4(float const* a, float const* b, float* out) {  // row-major, row vectors: out = a x b
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            float v = 0.0f;
            for (int k = 0; k < 4; ++k) {
                v += a[r * 4 + k] * b[k * 4 + c];
            }
            out[r * 4 + c] = v;
        }
    }
}

bool Invert4(float const* m, float* out) {  // Gauss-Jordan in double
    double a[4][8];
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            a[r][c] = m[r * 4 + c];
            a[r][4 + c] = r == c ? 1.0 : 0.0;
        }
    }
    for (int col = 0; col < 4; ++col) {
        int pivot = col;
        for (int r = col + 1; r < 4; ++r) {
            if (std::abs(a[r][col]) > std::abs(a[pivot][col])) pivot = r;
        }
        if (std::abs(a[pivot][col]) < 1e-12) return false;
        if (pivot != col) {
            for (int c = 0; c < 8; ++c) std::swap(a[pivot][c], a[col][c]);
        }
        double const inv = 1.0 / a[col][col];
        for (int c = 0; c < 8; ++c) a[col][c] *= inv;
        for (int r = 0; r < 4; ++r) {
            if (r == col) continue;
            double const f = a[r][col];
            if (f == 0.0) continue;
            for (int c = 0; c < 8; ++c) a[r][c] -= f * a[col][c];
        }
    }
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) out[r * 4 + c] = static_cast<float>(a[r][4 + c]);
    }
    return true;
}

// The view pass 1 would have had, from pass 0's final view and what pass 0 recorded (MevrBridge::Pass1View): the
// camera moved by the recorded delta (view origin + d, pre-view translation - d, the view and world
// view-projection moved to match), the GPU matrix rebuilt from the translated view and pass 1's own frustum terms
// (mode 2) or kept (symmetric), its inverse recomputed. False when pass 0 recorded nothing this frame.
bool SynthesiseSecondView(std::uint8_t* renderer, draw_replay::ViewFields const& first, draw_replay::ViewFields& second,
                         seam::Pass1View& p) {
    constexpr std::size_t kV = CapturedOffset(0x90), kP = CapturedOffset(0xD0), kTV = CapturedOffset(0x190),
        kTVP = CapturedOffset(0x1D0), kInv = CapturedOffset(0x210), kPvt = CapturedOffset(0x250),
        kVP = CapturedOffset(0x260), kVo = CapturedOffset(0x320);
    static_assert(kV != SIZE_MAX && kP != SIZE_MAX && kTV != SIZE_MAX && kTVP != SIZE_MAX && kInv != SIZE_MAX &&
        kPvt != SIZE_MAX && kVP != SIZE_MAX && kVo != SIZE_MAX, "the capture ranges must hold every matrix used");
    if (first.views < 1 || first.perView < kVo + 16) {
        return false;
    }
    auto const* const vo0 = reinterpret_cast<float const*>(View(renderer, 0) + 0x320);
    auto const* const vm0 = reinterpret_cast<float const*>(View(renderer, 0) + 0x90);
    float const fwd0[3] = {vm0[2], vm0[6], vm0[10]};   // the view matrix's third column, as pass 0 recorded it
    auto const* firstTVP = reinterpret_cast<float const*>(first.bytes.data() + kTVP);
    if (!seam::FindPass1View(vo0, fwd0, &p, firstTVP)) {
        return false;
    }
    second = first;
    float const d[3] = {p.delta[0], p.delta[1], p.delta[2]};
    for (int i = 0; i < first.views; ++i) {
        auto* const b = second.bytes.data() + static_cast<std::size_t>(i) * first.perView;
        auto const* const a = first.bytes.data() + static_cast<std::size_t>(i) * first.perView;
        auto* const vo = reinterpret_cast<float*>(b + kVo);
        auto* const pvt = reinterpret_cast<float*>(b + kPvt);
        for (int k = 0; k < 3; ++k) {
            vo[k] += d[k];
            pvt[k] -= d[k];
        }
        TranslateRows(reinterpret_cast<float const*>(a + kV), d, -1.0f, reinterpret_cast<float*>(b + kV));
        TranslateRows(reinterpret_cast<float const*>(a + kVP), d, -1.0f, reinterpret_cast<float*>(b + kVP));
        auto* const tvp = reinterpret_cast<float*>(b + kTVP);
        if (p.mode == 2) {
            float P[16];
            std::memcpy(P, a + kP, sizeof(P));
            if (std::abs(P[15]) <= 0.01f) {  // perspective: the off-centre terms for w = z, as Halcyon writes them
                float const w = std::abs(P[11]) > 0.01f ? P[11] : 1.0f;
                P[0] = p.p0 * w;
                P[5] = p.p5 * w;
                P[8] = p.p8 * w;
                P[9] = p.p9 * w;
                Mul4(reinterpret_cast<float const*>(a + kTV), P, tvp);
            }
        }
        float inv[16];
        if (Invert4(tvp, inv)) {
            std::memcpy(b + kInv, inv, sizeof(inv));
        }
    }
    return true;
}

std::atomic<bool> gOneDrawFaulted{false};

// One Draw's health (research/37, the sweep): after a level load into the game's intro the rendered view sat 70 uu from
// every record pass 0 had made (a view edited after the record), so no second eye could be made and the right eye
// showed the left view. While the render thread finds no matching record for 3 frames running, Halcyon's second Draw
// resumes (g_oneDrawStereo cleared; the engine renders the right eye as in sharePass 0). The host checks the
// view match each frame and records a first-eye tail just before it would otherwise resume One Draw.
std::atomic<bool> gOneDrawWanted{false};     // [Performance] sharePass = 5 and the hooks in place
std::atomic<int> gOneDrawWindow{0};          // [Performance] oneDrawWindow: each eye on its own frustum (0, the default since 2026-11-07) or both on the symmetric window (1)
std::atomic<int> gEyeScissor{0};             // [Performance] eyeScissor: each eye's scene draws scissored to what it shows of the window (1% of GPU at the heavy cell: off)
float gEyeScissorLogged[2][4] = {{-1.0f, 0, 0, 0}, {-1.0f, 0, 0, 0}};

// research/37 (the shown columns): the scene draws of render pass `pass` (its live render or its replay) are
// scissored to the columns and rows that pass's eye shows of the symmetric window; the occlusion queries are exempt
// (their hooks). Nothing where the plan has nothing to cut (mode 2, a symmetric headset, no stereo frame).
void BeginEyeScissor(int pass) {
#if defined(MEVR_WITH_HALCYON)
    int const mode = gEyeScissor.load(std::memory_order_relaxed);   // 1 both passes; 2 pass 0 only; 3 pass 1 only (experiments)
    if (mode == 0 || (mode == 2 && pass == 1) || (mode == 3 && pass == 0) || !seam::StereoFrameActive() || pass < 0 || pass > 1) {
        return;
    }
    float f[4];
    if (!mevr::host::metric_stereo::PassShownFraction(pass, f)) {
        return;
    }
    bool changed = false;
    for (int k = 0; k < 4; ++k) {
        changed = changed || std::abs(f[k] - gEyeScissorLogged[pass][k]) > 0.002f;
    }
    if (changed) {
        std::memcpy(gEyeScissorLogged[pass], f, sizeof(f));
        log::Info("render levers: eye scissor: pass {} draws columns {:.3f}..{:.3f} and rows {:.3f}..{:.3f} of its window ({:.0f}% of its pixels)",
            pass, f[0], f[2], f[1], f[3], 100.0f * (f[2] - f[0]) * (f[3] - f[1]));
    }
    draw_replay::SetEyeScissor(true, f);
#else
    (void)pass;  // the sequels' renderers publish no per-pass shown window (plugin/MetricStereo is LE1's)
#endif
}
void EndEyeScissor() {
    draw_replay::SetEyeScissor(false, nullptr);
}
std::atomic<bool> gOneDrawFallback{false};   // Halcyon's second Draw resumed by the health check
unsigned gOneDrawMisses = 0, gOneDrawMatches = 0;   // render thread
// Matches needed before one Draw resumes. A lost view (no pass-1 record: the camera after a level load) comes back after
// 30, as research/37 had it: 300 kept the game on two full renders for ~11 s after every load (at half rate), and that
// overload is what put a Quest over Link into its half-rate lock (the owner's QA, 2026-11-07, `quest pacing:`). A tail
// that wasn't replayable (an unshadowed in-tail discard, 3d74d4b) still waits 300 between probes.
constexpr unsigned kOneDrawViewMatches = 30;
constexpr unsigned kOneDrawReplayMatches = 300;
unsigned gOneDrawResumeAfter = kOneDrawViewMatches;
bool gOneDrawStreakNotReplayable = false;
std::atomic<std::uint64_t> gOneDrawFallbacks{0}, gOneDrawRearms{0};
bool OneDrawProbeDue() {
    return gOneDrawMatches + 1 >= gOneDrawResumeAfter;
}
void NoteOneDrawMatch(bool matched) {
    if (matched) {
        gOneDrawMisses = 0;
        gOneDrawStreakNotReplayable = false;
        if (gOneDrawFallback.load(std::memory_order_relaxed)) {
            ++gOneDrawMatches;
        }
    } else {
        gOneDrawMatches = 0;
        if (!gOneDrawFallback.load(std::memory_order_relaxed) && ++gOneDrawMisses >= 3) {
            gOneDrawMisses = 0;
            gOneDrawResumeAfter = gOneDrawStreakNotReplayable ? kOneDrawReplayMatches : kOneDrawViewMatches;
            gOneDrawFallback.store(true, std::memory_order_relaxed);
            seam::g_oneDrawStereo.store(false, std::memory_order_relaxed);
            gOneDrawFallbacks.fetch_add(1, std::memory_order_relaxed);
            std::string const blocker = GetMode5Blocker();
            log::Info("render levers: one Draw: no second eye for 3 frames running (no matching pass-1 record, or the tail not replayable: {}): Halcyon's second Draw resumes until the frames replay again", blocker.empty() ? std::string("-") : blocker);
        }
    }
}
void NoteOneDrawNotReplayable(std::string const& why) {
    gMode5NotReplayable.fetch_add(1, std::memory_order_relaxed);
    SetMode5Blocker(why);
    gOneDrawStreakNotReplayable = true;
    if (gOneDrawFallback.load(std::memory_order_relaxed)) {
        gOneDrawResumeAfter = kOneDrawReplayMatches;
    }
    NoteOneDrawMatch(false);
}
void OneDrawSecondEye(std::uint8_t* renderer);
// A fault in the one-Draw path stops its replays for the session: Halcyon's second Draw has to come back with it, or
// the right eye kept the last image for the rest of the session (Codex review 2026-11-06, plugin#6).
void OneDrawGiveUp() {
    gOneDrawFaulted.store(true, std::memory_order_relaxed);
    gOneDrawMatches = 0;
    gOneDrawFallback.store(true, std::memory_order_relaxed);
    seam::g_oneDrawStereo.store(false, std::memory_order_relaxed);
    gOneDrawFallbacks.fetch_add(1, std::memory_order_relaxed);
}
// In the fallback, the last matching frame must also produce a replayable recording.
void OneDrawCheck(std::uint8_t* renderer, bool recorded) {
    if (OneDrawProbeDue()) {
        std::string why;
        if (!recorded || !draw_replay::TailReplayable(&why)) {
            NoteOneDrawNotReplayable(recorded ? why : "recorder not attached");
            return;
        }
    }
    auto const* const vo0 = reinterpret_cast<float const*>(View(renderer, 0) + 0x320);
    auto const* const vm0 = reinterpret_cast<float const*>(View(renderer, 0) + 0x90);
    float const fwd0[3] = {vm0[2], vm0[6], vm0[10]};
    seam::Pass1View p{};
    NoteOneDrawMatch(seam::FindPass1View(vo0, fwd0, &p));
}
int OneDrawCheckGuarded(std::uint8_t* renderer, bool recorded) noexcept {
    if (gOneDrawFaulted.load(std::memory_order_relaxed)) {
        return 2;
    }
    __try {
        OneDrawCheck(renderer, recorded);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        OneDrawGiveUp();
        log::Warn("render levers: one Draw: the health check faulted; no more replays this session: Halcyon's second Draw resumes");
        return 1;
    }
}
int OneDrawSecondEyeGuarded(std::uint8_t* renderer) noexcept {
    if (gOneDrawFaulted.load(std::memory_order_relaxed)) {
        return 2;
    }
    __try {
        OneDrawSecondEye(renderer);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // A fault on the render thread inside a hook ends the thread behind the engine's own handler and the game
        // thread then waits forever (research/37): never let one out.
        OneDrawGiveUp();
        log::Warn("render levers: one Draw: the second eye faulted; no more replays this session: Halcyon's second Draw resumes");
        return 1;
    }
}

void OneDrawSecondEye(std::uint8_t* renderer) {
    draw_replay::ViewFields const first = CaptureViews(renderer);
    draw_replay::ViewFields second;
    std::string why;
    if (!draw_replay::TailReplayable(&why)) {
        NoteOneDrawNotReplayable(why);
        return;
    }
    seam::Pass1View replayView{};
    bool const synthesised = SynthesiseSecondView(renderer, first, second, replayView);
    if (!synthesised) {
        NoteOneDrawMatch(false);
        gMode5NoRecord.fetch_add(1, std::memory_order_relaxed);
        static std::uint64_t nextLog = 0;
        std::uint64_t const now = GetTickCount64();
        if (now >= nextLog) {
            nextLog = now + 5000;
            auto const* const vo = reinterpret_cast<float const*>(View(renderer, 0) + 0x320);
            seam::Pass1View newest{};
            bool const have = seam::NewestPass1View(&newest);
            log::Info("render levers: one Draw: no pass-1 record for the view at ({:.1f}, {:.1f}, {:.1f}); {} records made, newest at ({:.1f}, {:.1f}, {:.1f}) delta ({:.2f}, {:.2f}, {:.2f}) mode {}",
                vo[0], vo[1], vo[2], seam::Pass1Records(), have ? newest.viewOrigin[0] : 0.0f, have ? newest.viewOrigin[1] : 0.0f,
                have ? newest.viewOrigin[2] : 0.0f, have ? newest.delta[0] : 0.0f, have ? newest.delta[1] : 0.0f, have ? newest.delta[2] : 0.0f, have ? newest.mode : -1);
        }
        return;
    }
    {
        // Research/37: the synthesised view, every 5 s (a frozen head gave a sheared right eye, a moving one a right one).
        // Development builds only (a Virtual Desktop player's judder every 10 s, 2026-11-07): a long synchronous, flushed log
        // line on the render thread every 5 s.
        static std::uint64_t nextDump = 0;
        std::uint64_t const now = GetTickCount64();
        if (dev_channels::kDevelopmentBuild && now >= nextDump) {
            nextDump = now + 5000;
            auto const row = [](std::uint8_t const* b, std::size_t at) {
                auto const* f = reinterpret_cast<float const*>(b + at);
                return std::format("({:.4g}, {:.4g}, {:.4g}, {:.4g})", f[0], f[1], f[2], f[3]);
            };
            std::uint8_t const* const a = first.bytes.data();
            std::uint8_t const* const b = second.bytes.data();
            constexpr std::size_t kTVP = CapturedOffset(0x1D0), kInv = CapturedOffset(0x210), kPvt = CapturedOffset(0x250),
                kVo = CapturedOffset(0x320), kP = CapturedOffset(0xD0), kTV = CapturedOffset(0x190);
            log::Info("render levers: one Draw synth: VO {} -> {}; pvt {} -> {}; TVP rows {} {} {} {} -> {} {} {} {}; inv row0 {} -> {}; P row0 {} row2 {} row3 {}; TVM row3 {}",
                row(a, kVo), row(b, kVo), row(a, kPvt), row(b, kPvt),
                row(a, kTVP), row(a, kTVP + 16), row(a, kTVP + 32), row(a, kTVP + 48),
                row(b, kTVP), row(b, kTVP + 16), row(b, kTVP + 32), row(b, kTVP + 48),
                row(a, kInv), row(b, kInv), row(a, kP), row(a, kP + 32), row(a, kP + 48), row(a, kTV + 48));
        }
    }
    t_replayToRightHalf = false;
    auto const* jitter = replayView.hasRasterKey ? replayView.jitterNdc : nullptr;
    TellEyeRender(0, first, jitter);   // research/78: the first eye's depth is final here
    seam::NotifyOneDrawPass0Complete();  // pass 0 is complete on the backbuffer; capture it even if the tail has no depth clear
    BeginEyeScissor(1);
    t_wedgeReplay = true;   // otherEyeWedge 2: the replayed boxes' marked queries become ours (research/111)
    int const rc = ReplayDrawsSEH(renderer, first, second);
    t_wedgeReplay = false;
    EndEyeScissor();
    TellEyeRender(rc == 0 ? 1 : 2, second, jitter);
    if (rc == 0) {
        gMode5Replays.fetch_add(1, std::memory_order_relaxed);
        NoteOneDrawMatch(true);
    } else {
        gMode5NotReplayable.fetch_add(1, std::memory_order_relaxed);
        std::string const blocker = std::format("replay returned {}", rc);
        SetMode5Blocker(blocker);
        OneDrawGiveUp();
        log::Warn("render levers: one Draw: {}; Halcyon's second Draw resumes for the session", blocker);
    }
}

std::atomic<std::uint64_t> gSecondRenderSkipped{0};

// ---- Scene renders that are not eye renders (2026-10-27, the scope's SceneCapture2D) -----------------------------
// One Draw records the frame's first scene render and replays it, and the Umbra and history levers key on the render's
// index within the frame, so a scene render into another target must not take an eye's index. (Captures themselves don't
// come through here: they render nested in the eye's command, CaptureSceneHook below, research/47. This stays for any
// other render through 0x76EE20 into another target, and its learned eye target names the eyes in the capture's log line.) The eye renders' target and its size (FSceneRenderer +0x18, the view family's
// FRenderTarget; GetSizeX/Y at vtable +0x18/+0x20, as the sharePass 3 replay reads them) are learned from 30
// consecutive index-0 renders while Stereo 2 renders the world; after that a render into another target, or of a size a
// quarter off, runs untouched with index -1 (no recording or replay, every eye check false, the stats slot 0) and is
// counted as a capture. If no render hits the learned target for 30 stereo frames (a viewport resize) it is relearned.
using RenderTargetInfo = scene_capture_target::Info;
RenderTargetInfo TargetInfoSEH(void* renderer) noexcept {
    return scene_capture_target::Read(renderer);
}
constexpr int kEyeTargetStable = 30;
RenderTargetInfo gEyeTarget;        // the eye renders' target, once learned
int gEyeTargetStable = 0;           // consecutive index-0 stereo renders agreeing on it
bool gEyeSeenThisFrame = false;     // an index-0 stereo render ran this frame
bool gStereoRenderThisFrame = false;   // any scene render ran while Stereo 2 renders the world
int gFramesWithoutEye = 0;
std::atomic<std::uint64_t> gCaptureRenders{0};
int gCaptureLogs = 0;

// While the target is being learned, a capture that renders before the eye render would be learned as the eye (2026-10-27,
// the review of the scope capture): so the eye is the LARGEST target seen, from the first frame: a render into a target
// smaller than three quarters of it, either way, is a capture even before the learning settles, and a larger one restarts
// the learning from itself.
bool SmallerThanEye(RenderTargetInfo const& t) {
    return gEyeTarget.target != nullptr && t.target != nullptr &&
           (t.sizeX * 4 < gEyeTarget.sizeX * 3 || t.sizeY * 4 < gEyeTarget.sizeY * 3);
}

bool IsCaptureRender(RenderTargetInfo const& t) {
    if (t.target == nullptr) {
        return false;
    }
    if (SmallerThanEye(t)) {
        return true;
    }
    if (gEyeTargetStable < kEyeTargetStable) {
        return false;
    }
    if (t.target != gEyeTarget.target) {
        return true;
    }
    auto const off = [](std::uint32_t a, std::uint32_t b) { return a > b ? a - b : b - a; };
    return off(t.sizeX, gEyeTarget.sizeX) > gEyeTarget.sizeX / 4 || off(t.sizeY, gEyeTarget.sizeY) > gEyeTarget.sizeY / 4;
}

void LearnEyeTarget(RenderTargetInfo const& t) {
    gEyeSeenThisFrame = true;
    if (t.target == nullptr) {
        return;
    }
    if (t.target == gEyeTarget.target && t.sizeX == gEyeTarget.sizeX && t.sizeY == gEyeTarget.sizeY) {
        if (gEyeTargetStable < kEyeTargetStable && ++gEyeTargetStable == kEyeTargetStable) {
            log::Info("render levers: the eye renders' target learned: {} ({}x{}); a scene render into another target, or of a "
                      "size a quarter off, runs as a capture with no eye index",
                t.target, t.sizeX, t.sizeY);
        }
    } else {
        gEyeTarget = t;
        gEyeTargetStable = 1;
    }
}

// heldVisibility: the eye render's first view (its Umbra commander resolves it) and the view's place and facing for the
// jump test, from its world-space view matrix (FViewInfo +0x90, row vectors: the forward axis is the third column, the
// origin -t R^T), under SEH (render thread). False: no view, or a fault.
bool ReadHeldView(void* renderer, std::uint8_t** view, hv::ViewPose* pose) noexcept {
    __try {
        auto* const r = static_cast<std::uint8_t*>(renderer);
        auto* const views = *reinterpret_cast<std::uint8_t* const*>(r + kRendererViews);
        if (views == nullptr || *reinterpret_cast<int const*>(r + kRendererViews + 8) <= 0) {
            return false;
        }
        float m[16];
        std::memcpy(m, views + kViewViewMatrix, sizeof(m));
        for (int i = 0; i < 3; ++i) {
            pose->forward[i] = m[i * 4 + 2];
            pose->origin[i] = -(m[12] * m[i * 4 + 0] + m[13] * m[i * 4 + 1] + m[14] * m[i * 4 + 2]);
        }
        pose->valid = std::isfinite(pose->origin[0]) && std::isfinite(pose->origin[1]) && std::isfinite(pose->origin[2]);
        *view = views;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

#if defined(MEVR_WITH_HALCYON)
// Eye-0 FSceneView camera (same layout as Halcyon LE1's ReadDrawnCameraSEH: ViewMatrix +0x90, PreViewTranslation +0x250),
// read from FSceneRenderer::Views[0] on the render thread under SEH so Halcyon can resolve the exact pose arm that built it.
bool ReadRenderedEye0CameraSEH(void* renderer, float rot[9], float pos[3]) noexcept {
    __try {
        auto* const r = static_cast<std::uint8_t*>(renderer);
        auto* const views = *reinterpret_cast<std::uint8_t* const*>(r + kRendererViews);
        if (views == nullptr || *reinterpret_cast<int const*>(r + kRendererViews + 8) <= 0) {
            return false;
        }
        float vm[16];
        float pvt[3];
        std::memcpy(vm, views + kViewViewMatrix, sizeof(vm));
        std::memcpy(pvt, views + kViewPreViewTranslation, sizeof(pvt));
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                rot[3 * i + j] = vm[4 * j + i];
            }
        }
        pos[0] = -pvt[0];
        pos[1] = -pvt[1];
        pos[2] = -pvt[2];
        return vr::scene_capture::DrawnCameraFinite(rot, pos);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#endif

// An eye render (index 0 or 1) begins: its held set, or none (the lever off, no view read).
void BeginHeldVisibility(void* renderer, int index) {
    t_heldEye = nullptr;
    t_heldView = nullptr;
    int const lever = gHeldOffForAfw ? 0 : gHeldVisibility.load(std::memory_order_relaxed);
    if (lever == 0 || !Verified(kLayout.heldVisibilityVerified) || !gUmbraInstanceVisibleHooked || index < 0 || index > 1) {
        if (lever == 0 && gHeldEyes[0] != nullptr) {
            gHeldEyes[0]->Reset();
            gHeldEyes[1]->Reset();
        }
        return;
    }
    std::uint8_t* view = nullptr;
    hv::ViewPose pose;
    if (!ReadHeldView(renderer, &view, &pose)) {
        return;
    }
    if (gHeldEyes[0] == nullptr) {
        gHeldEyes[0] = std::make_unique<hv::Eye>();
        gHeldEyes[1] = std::make_unique<hv::Eye>();
    }
    LARGE_INTEGER now{}, frequency{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    double const nowMs = static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
    hv::Rules rules = kHeldRules;
    rules.newFloor = gHeldFloor.load(std::memory_order_relaxed);
    rules.newShare = static_cast<float>(gHeldSharePct.load(std::memory_order_relaxed)) / 100.0f;
    gHeldEyes[index]->Begin(rules, pose, nowMs, lever >= 2);
    t_heldEye = gHeldEyes[index].get();
    t_heldView = view;
}

// The eye render ended: its counts into the 60 s line.
void EndHeldVisibility() {
    if (t_heldEye == nullptr) {
        return;
    }
    hv::RenderCounts const& c = t_heldEye->Counts();
    gHeldRenders.fetch_add(1, std::memory_order_relaxed);
    if (c.holding) {
        gHeldHolding.fetch_add(1, std::memory_order_relaxed);
    }
    gHeldReported.fetch_add(static_cast<std::uint64_t>(c.reported), std::memory_order_relaxed);
    gProbeCounters[vr::frame_probe::kHeldMarks].fetch_add(static_cast<std::uint32_t>(c.reported), std::memory_order_relaxed);
    gProbeCounters[vr::frame_probe::kHeldFresh].fetch_add(static_cast<std::uint32_t>(c.fresh), std::memory_order_relaxed);
    gProbeCounters[vr::frame_probe::kHeldRefused].fetch_add(static_cast<std::uint32_t>(c.refused), std::memory_order_relaxed);
    gHeldKept.fetch_add(static_cast<std::uint64_t>(c.held), std::memory_order_relaxed);
    gHeldFresh.fetch_add(static_cast<std::uint64_t>(c.fresh), std::memory_order_relaxed);
    if (c.refused > 0) {
        gHeldRefused.fetch_add(static_cast<std::uint64_t>(c.refused), std::memory_order_relaxed);
        gHeldRefusing.fetch_add(1, std::memory_order_relaxed);
        std::uint64_t most = gHeldMostRefused.load(std::memory_order_relaxed);
        while (static_cast<std::uint64_t>(c.refused) > most &&
               !gHeldMostRefused.compare_exchange_weak(most, static_cast<std::uint64_t>(c.refused), std::memory_order_relaxed)) {
        }
    }
    if (t_heldEye->Compared()) {
        gHeldCompared.fetch_add(1, std::memory_order_relaxed);
        int const fresh = c.fresh + c.refused;   // what the render reported new to it, admitted or not
        int const bin = fresh < 100 ? 0 : fresh < 300 ? 1 : fresh < 1000 ? 2 : fresh < 3000 ? 3 : 4;
        gHeldFreshBins[bin].fetch_add(1, std::memory_order_relaxed);
    }
    t_heldEye = nullptr;
    t_heldView = nullptr;
}

// The frame probe's draws per scene render (research/125 section 7h): counted when the hook returns, by the render's slot.
struct ProbeRenderDraws {
    std::uint32_t before = Draws();
    int counter = vr::frame_probe::kOtherRenderDraws;
    ~ProbeRenderDraws() {
        gProbeCounters[counter].fetch_add(Draws() - before, std::memory_order_relaxed);
    }
};

void SceneRenderHook(void* renderer) {
    ProbeRenderDraws probeDraws;
    RenderTargetInfo const targetInfo = Verified(kLayout.sceneRendererVerified) ? TargetInfoSEH(renderer) : RenderTargetInfo{};
    bool const stereoNow = seam::StereoFrameActive();
    gStereoRenderThisFrame = gStereoRenderThisFrame || stereoNow;
    if (stereoNow && IsCaptureRender(targetInfo)) {
        gCaptureRenders.fetch_add(1, std::memory_order_relaxed);
        if (gCaptureLogs < 5) {
            ++gCaptureLogs;
            log::Info("render levers: a scene render into target {} ({}x{}) ran as a capture: no eye index (the eyes render into {} {}x{})",
                targetInfo.target, targetInfo.sizeX, targetInfo.sizeY, gEyeTarget.target, gEyeTarget.sizeX, gEyeTarget.sizeY);
        }
        int const outerCapture = t_renderIndex;
        void* const outerEyeRenderer = t_eyeRenderer;
        hv::Eye* const outerHeld = t_heldEye;
        std::uint8_t* const outerHeldView = t_heldView;
        t_renderIndex = -1;
        t_eyeRenderer = nullptr;
        t_heldEye = nullptr;
        {
            GpuStageScope const stage(vr::frame_probe::kStageRender);   // render 2: no eye index
            gSceneRenderOrig(renderer);
        }
        t_renderIndex = outerCapture;
        t_eyeRenderer = outerEyeRenderer;
        t_heldEye = outerHeld;
        t_heldView = outerHeldView;
        return;
    }
    int const index = gRenderIndex.fetch_add(1, std::memory_order_relaxed);
    if (index == 0 || index == 1) {
        probeDraws.counter = index == 0 ? vr::frame_probe::kRender0Draws : vr::frame_probe::kRender1Draws;
    }
    int const outer = t_renderIndex;
    void* const outerEyeRenderer = t_eyeRenderer;
    t_renderIndex = index;
    t_eyeRenderer = renderer;
    t_captureDraws = 0;
    hv::Eye* const outerHeld = t_heldEye;
    std::uint8_t* const outerHeldView = t_heldView;
    BeginHeldVisibility(renderer, index);
    if (gDepthTapsHooked) {
        TellRenderDepth(RenderPhase::Begin, renderer, nullptr, 0);   // research/80: the eye render's slot
    }
    if (index == 0) {
        if (stereoNow) {
            LearnEyeTarget(targetInfo);
        }
#if defined(MEVR_WITH_HALCYON)
        if (Verified(kLayout.sceneRendererVerified)) {
            float rot[9], pos[3];
            if (ReadRenderedEye0CameraSEH(renderer, rot, pos)) {
                seam::NoteRenderedEye0Camera(rot, pos);
            } else {
                seam::NoteRenderedEye0Camera(nullptr, nullptr);
            }
        }
#endif
    }
    gRenderThread.store(GetCurrentThreadId(), std::memory_order_relaxed);
    EyeHistoryScope eyeHistory(BeginEyeHistory(renderer, index));
    t_umbraQueryIndex = 0;
    t_umbraWedgeEyeValid = false;
    t_umbraNeverHide = (stereoNow || gRendersLastFrame.load(std::memory_order_relaxed) >= 2) &&
                       gUmbraNeverHide.load(std::memory_order_relaxed) != 0;
    t_eyeTargetW = static_cast<float>(targetInfo.sizeX);
    t_eyeTargetH = static_cast<float>(targetInfo.sizeY);
    if (index == 0) {
        gFirstEyeResultCount = 0;
        gFirstEyeResultMax = 0;
    }
    LARGE_INTEGER begin{}, end{};
    QueryPerformanceCounter(&begin);
    int const stageRender = StageRender();   // research/125 7j: the whole render's GPU span, this eye's slot
    perf::GpuStage(vr::frame_probe::kStageRender, stageRender, false);
    bool handled = false;
    int mode = gSharePass.load(std::memory_order_relaxed);
    bool const diff = draw_replay::DiffPending() && draw_replay::Attached();
    if (diff && (mode == 0 || mode == 3)) {
        mode = 1;  // the eye diff needs a paired frame rendered by the engine: this one runs as sharePass = 1
    }
    // sharePass = 4 (research/37, experiment 1): the frame's second scene render is simply not run (no renderer kept,
    // nothing replayed, the second eye's image stale). The test of the deadlock theory of attempts 10-11: if two
    // FViewportClient::Draw calls with one Umbra resolve a frame deadlock the game thread in Umbra's command ring,
    // this hangs within seconds; if it runs, the hang was the kept renderer's and the replay can take the second
    // render's slot without a second resolve.
    if (mode == 3 && gPassHooksInstalled && gReplayHooked) {
        ReleaseKept();
        if (index == 0) {
            bool const recorder = draw_replay::Attached() && seam::StereoFrameActive();
            if (recorder) {
                draw_replay::BeginRecording(0);
            }
            gFirstEyeViewsValid = false;
            gCaptureCandidate.store(recorder ? renderer : nullptr, std::memory_order_relaxed);
            std::uint32_t const drawsBefore = Draws();
            gSceneRenderOrig(renderer);
            gCaptureCandidate.store(nullptr, std::memory_order_relaxed);
            if (recorder) {
                draw_replay::EndRecording();
                // Research/37, experiment 6: how many of the render's draws (Halcyon's hooks count them all) the
                // recorder saw; a shortfall is a frame whose vtable entries were taken from under it mid-render.
                std::uint32_t const issued = vr::scene_capture::EyeDrawsIssued(Draws(), drawsBefore, t_captureDraws);
                unsigned const recorded = draw_replay::RecordedDraws(0);
                gFirstDrawsIssued.fetch_add(issued, std::memory_order_relaxed);
                gFirstDrawsRecorded.fetch_add(recorded, std::memory_order_relaxed);
                if (recorded < issued) {
                    gFirstRendersShort.fetch_add(1, std::memory_order_relaxed);
                }
            }
            handled = true;
        } else if (index == 1) {
            handled = SecondRenderMode3(static_cast<std::uint8_t*>(renderer));
        }
    } else if (mode == 5 && gReplayHooked) {
        // One Draw a frame (research/37): Halcyon makes no second Draw while g_oneDrawStereo is set; the first
        // render is recorded and, with the renderer still alive, replayed at once as the second eye.
        ReleaseKept();
        if (index == 0) {
            bool const checkHealth = seam::StereoFrameActive() && !gOneDrawFaulted.load(std::memory_order_relaxed);
            bool const fallback = gOneDrawFallback.load(std::memory_order_relaxed);
            bool const recorder = checkHealth && draw_replay::Attached() && (!fallback || OneDrawProbeDue());
            t_oneDrawCheck = checkHealth && fallback;
            if (recorder) {
                draw_replay::BeginRecording(0);
                t_oneDrawFinish = true;
            }
            std::uint32_t const drawsBefore = Draws();
            BeginEyeScissor(0);
            gSceneRenderOrig(renderer);
            EndEyeScissor();
            if (t_oneDrawFinish) {   // the render bailed before FinishHook could consume the recording
                t_oneDrawFinish = false;
                draw_replay::EndRecording();
                NoteOneDrawNotReplayable("the render's finish never ran");
            } else if (t_oneDrawCheck) {
                NoteOneDrawMatch(false);
            } else if (checkHealth && !fallback && !recorder) {
                NoteOneDrawNotReplayable("recorder not attached");
            }
            t_oneDrawCheck = false;
            if (recorder) {
                std::uint32_t const issued = vr::scene_capture::EyeDrawsIssued(Draws(), drawsBefore, t_captureDraws);
                unsigned const recorded = draw_replay::RecordedDraws(0);
                gFirstDrawsIssued.fetch_add(issued, std::memory_order_relaxed);
                gFirstDrawsRecorded.fetch_add(recorded, std::memory_order_relaxed);
                if (recorded < issued) {
                    gFirstRendersShort.fetch_add(1, std::memory_order_relaxed);
                }
            }
            handled = true;
        } else {
            gMode5SecondRenders.fetch_add(1, std::memory_order_relaxed);  // Halcyon drew twice anyway: the engine renders it
        }
    } else if (mode == 4) {
        ReleaseKept();
        if (index == 1) {
            gSecondRenderSkipped.fetch_add(1, std::memory_order_relaxed);
            handled = true;
        }
    } else if (gShareHooked && mode != 0 && !gShareFailed.load(std::memory_order_relaxed)) {
        handled = ShareOrKeep(static_cast<std::uint8_t*>(renderer), mode, diff);
    } else {
        ReleaseKept();
    }
    std::uint32_t* params = nullptr;
    std::uint32_t paramsBefore = 0;
    bool paramsMasked = false;
    if (gUmbraSharedVisibility.load(std::memory_order_relaxed) != 0 && gInstanceLeversOn && !gAfwInstanceHookOnly) {
        if (index == 0) {
            VisibleSetClear();
            gFirstEyeQueryCount = 0;
        } else if (index == 1) {
            gSecondEyeQueryIndex = 0;
            params = UmbraCameraParams(static_cast<std::uint8_t*>(renderer));
            if (params != nullptr) {
                std::uint32_t const clearBits = static_cast<std::uint32_t>(gUmbraSecondEyeClearBits.load(std::memory_order_relaxed));
                if (MaskUmbraParamsSEH(params, clearBits, paramsBefore)) {
                    paramsMasked = true;
                    if (gUmbraParamsLogged.exchange(1, std::memory_order_relaxed) == 0) {
                        log::Info("render levers: the Umbra camera's parameter word is 0x{:X}; the second eye's render clears 0x{:X} of it",
                            paramsBefore, static_cast<unsigned>(clearBits));
                    }
                    gSecondEyeRendersCheap.fetch_add(1, std::memory_order_relaxed);
                }
            }
        }
    }
    if (!handled) {
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
        const float savedCullDistance = t_afwCullDistance;
        const unsigned savedCulled = t_afwCulled;
        const unsigned savedAdmitted = t_afwAdmitted;
        const bool savedClearNear = t_afwClearNear;
        const bool savedInEngine = t_afwInEngine;
        const bool savedPreTransDone = t_afwPreTranslucencyDone;
        t_afwCullDistance = 0;
        t_afwCulled = 0;
        t_afwAdmitted = 0;
        t_afwClearNear = false;
        t_afwInEngine = false;
        t_afwPreTranslucencyDone = false;
        bool const wantInEngine = gInEngineHooksInstalled && alternate_eye::inEngineWarp.load(std::memory_order_acquire);
        bool const cull = index == 1 && alternate_eye::cullDistantInstances.load(std::memory_order_acquire);
        bool const clearNear = index == 1 && alternate_eye::clearNearColour.load(std::memory_order_acquire);
        if (index == 0) {
            InEngineState().pass0Ready = false;
            alternate_eye::inEngineWarpedThisFrame.store(false, std::memory_order_relaxed);
            alternate_eye::inEngineActualEye.store(-1, std::memory_order_relaxed);
            alternate_eye::inEngineHistoryUsed.store(false, std::memory_order_relaxed);
            t_afwInEngine = wantInEngine;
        }
        if (index == 1) alternate_eye::nearColourCleared.store(false, std::memory_order_relaxed);
        if (cull || clearNear || (index == 1 && wantInEngine)) {
            float p[16];
            if (ReadRenderProjection(static_cast<std::uint8_t*>(renderer), p)) {
                float const distance = alternate_eye::ForegroundCullDistance(p);   // > 0: the near render's projection
                if (cull) t_afwCullDistance = distance;
                t_afwInEngine = wantInEngine && distance > 0 && InEngineState().pass0Ready;
                t_afwClearNear = !t_afwInEngine && clearNear && distance > 0;
            }
        }
#endif
        BeginEyeScissor(index);   // two Draws: each pass its own eye's columns (research/37, the shown columns)
        gSceneRenderOrig(renderer);
        EndEyeScissor();
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
        if (t_afwCulled) alternate_eye::distantInstancesCulled.fetch_add(t_afwCulled, std::memory_order_relaxed);
        if (t_afwAdmitted) alternate_eye::inEngineAdmittedInstances.fetch_add(t_afwAdmitted, std::memory_order_relaxed);
        t_afwCullDistance = savedCullDistance;
        t_afwCulled = savedCulled;
        t_afwAdmitted = savedAdmitted;
        t_afwClearNear = savedClearNear;
        t_afwInEngine = savedInEngine;
        t_afwPreTranslucencyDone = savedPreTransDone;
#endif
    }
    if (paramsMasked) {
        RestoreUmbraParamsSEH(params, paramsBefore);
    }
    perf::GpuStage(vr::frame_probe::kStageRender, stageRender, true);
    QueryPerformanceCounter(&end);
    eyeHistory.Release();
    if (index == 0 && gFlushFirstEye.load(std::memory_order_relaxed) != 0) {
        // The recorder's context (LE1), else the one the last Present closed with (the sequels: no recorder attached).
        ID3D11DeviceContext* const recorderContext = draw_replay::Context();
        if (ID3D11DeviceContext* const context = recorderContext != nullptr ? recorderContext : gPresentContext) {
            context->Flush();
            gFlushes.fetch_add(1, std::memory_order_relaxed);
        }
    }
    EndHeldVisibility();
    t_heldEye = outerHeld;
    t_heldView = outerHeldView;
    t_renderIndex = outer;
    t_eyeRenderer = outerEyeRenderer;
    int const slot = Slot(index);
    Add(gCounters.renderTicks[slot], static_cast<std::uint64_t>(end.QuadPart - begin.QuadPart));
    Add(gCounters.renders[slot], 1);
}

// ---- Scene captures (research/47 "Why a capture took an eye") ---------------------------------------------------------
// 0x76EE20 (the hook above; RenderViewFamily on the render thread, whatever its table name says) runs the scene's capture
// loop at its top and then the eye's FSceneRenderer::Render (0x76BC00). A capture calls 0x76BC00 itself, so it never comes
// through SceneRenderHook: it is not a third render but a render nested in the eye's, with the eye's index, the eye's
// armed recording and the eye's one-Draw finish. And with a post-process chain, the uber effect's final pass binds the
// game's global backbuffer (0x773D30), not the view family's target, then marks the view so FinishRenderViewTarget doesn't
// copy to the family's target either: the capture's picture lands in the backbuffer, stretched (its quad covers the
// family's size in clip space), the render target keeps its clear colour, and Halcyon's pass-0 snapshot takes it.
tCaptureScene* gCaptureSceneOrig = nullptr;
tPassVoid* gCaptureRenderOrig = nullptr;
tPassVoid* gCaptureRenderUmbraOrig = nullptr;
tBeginBackBuffer* gBeginBackBufferOrig = nullptr;
std::atomic<std::uint64_t> gCaptureFinalsBound{0};
int gCaptureBindLogs = 0;
int gCaptureBindFailures = 0;

void CaptureRenderScoped(void* renderer, tPassVoid* orig) {
    void* const outer = t_captureRenderer;
    if (t_captureDepth > 0) {
        t_captureRenderer = renderer;
    }
    __try {
        orig(renderer);
    } __finally {
        t_captureRenderer = outer;
    }
}
void CaptureRenderHook(void* renderer) { CaptureRenderScoped(renderer, gCaptureRenderOrig); }
void CaptureRenderUmbraHook(void* renderer) { CaptureRenderScoped(renderer, gCaptureRenderUmbraOrig); }

void CaptureSceneBody(void* captureInfo, void* mainRenderer) {
#if defined(MEVR_WITH_HALCYON)
    // planarReflections = 0 (game/CaptureHold -> HostServices v57): clear blanked reflection targets to black and skip
    // their scene render so dynamic pawns and translucent holograms never reflect into the floor.
    if (ui_world_figure::SkipBlankedCapture(captureInfo, gPresentContext)) {
        // nothing rendered; leave t_captureDraws unchanged and restore eye render state below
    } else {
        // The UI world's squad member (research/57 section 7): our capture of it renders the UI world's scene, not the eye's.
        ui_world_figure::CaptureSwap const figure = ui_world_figure::BeginCapture(captureInfo, mainRenderer);
        __try {
            if (!figure.skip) {
                gCaptureSceneOrig(captureInfo, mainRenderer);
            }
        } __finally {
            ui_world_figure::EndCapture(mainRenderer, figure);
        }
    }
#else
    gCaptureSceneOrig(captureInfo, mainRenderer);
#endif
}

void CaptureSceneHook(void* captureInfo, void* mainRenderer) {
    namespace sc = vr::scene_capture;
    sc::EyeRenderState const eye{t_renderIndex, t_skipPasses, t_oneDrawFinish, t_oneDrawCheck};
    sc::EyeRenderState const during = sc::DuringCapture(eye);
    draw_replay::CaptureSuspend const suspended = draw_replay::SuspendForCapture();
    void* const outerRenderer = t_captureRenderer;
    t_renderIndex = during.renderIndex;
    t_skipPasses = during.skipPasses;
    t_oneDrawFinish = during.oneDrawFinish;
    t_oneDrawCheck = during.oneDrawCheck;
    t_captureRenderer = nullptr;
    ++t_captureDepth;
    std::uint32_t const drawsBefore = Draws();
    __try {
        CaptureSceneBody(captureInfo, mainRenderer);
    } __finally {
        t_captureDraws += Draws() - drawsBefore;
        --t_captureDepth;
        t_captureRenderer = outerRenderer;
        t_renderIndex = eye.renderIndex;
        t_skipPasses = eye.skipPasses;
        t_oneDrawFinish = eye.oneDrawFinish;
        t_oneDrawCheck = eye.oneDrawCheck;
        draw_replay::ResumeAfterCapture(suspended);
    }
}

void CaptureFinished(void* renderer) {
    gCaptureRenders.fetch_add(1, std::memory_order_relaxed);
    if (gCaptureLogs < 5) {
        ++gCaptureLogs;
        RenderTargetInfo const t = TargetInfoSEH(renderer);
        log::Info("render levers: a scene render into target {} ({}x{}) ran as a capture: no eye index (the eyes render into {} {}x{})",
            t.target, t.sizeX, t.sizeY, gEyeTarget.target, gEyeTarget.sizeX, gEyeTarget.sizeY);
    }
}

// As 0x773D30 does for the backbuffer: the target (RHI vtable +0x520: surface, no depth) and the viewport over it (+0x340).
// The family's target's GetRenderTargetSurface (vtable +8) returns a reference to its surface.
bool BindCaptureFinalSEH(RenderTargetInfo const& t) noexcept {
    __try {
        void* const rhi = *At<void**>(kDynamicRhiRva);
        return scene_capture_target::Bind(t, rhi);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void BeginBackBufferHook(void* targets, int flags) {
    if (t_captureDepth > 0) {
        RenderTargetInfo const t = t_captureRenderer != nullptr ? TargetInfoSEH(t_captureRenderer) : RenderTargetInfo{};
        if (vr::scene_capture::ChooseFinalTarget(t_captureDepth, t.target != nullptr, t.sizeX, t.sizeY) ==
                vr::scene_capture::FinalTarget::CaptureTarget &&
            BindCaptureFinalSEH(t)) {
            gCaptureFinalsBound.fetch_add(1, std::memory_order_relaxed);
            if (gCaptureBindLogs < 3) {
                ++gCaptureBindLogs;
                log::Info("render levers: a capture's final post-process pass bound its own target {} ({}x{}), not the backbuffer",
                    t.target, t.sizeX, t.sizeY);
            }
            return;
        }
        if (gCaptureBindFailures < 5) {
            ++gCaptureBindFailures;
            log::Warn("render levers: a capture's final pass found no target of its own (renderer {}, target {}): it goes to the backbuffer",
                t_captureRenderer, t.target);
        }
    }
    gBeginBackBufferOrig(targets, flags);
}

// The commander's command(): each call timed into its part for this render's place in the frame; with
// umbraQueryWait = 0 the resolve's start stamp is moved 4 s back as soon as it's written, so the results read
// (code 6) never spins for an unready query (it then counts as visible: a few more draws, no stall).
// Umbra's pending occluder queries live in a ring in the resolve context (commander +8): count at +0x1C8, head at
// +0x1CC, entries of 0x19 bytes from the pointer at +0x2168, each result a 64-bit word at +9 whose top bit is kept.
// Mode 2 answered every pending query "visible" and that poisoned Umbra's shared occlusion state for both eyes (8,000
// draws a frame: attempt 46). Mode 3 answers the second eye's i-th pending query with the first eye's i-th result of the
// same frame (the reads come in many calls per resolve, so a running index per render; same occluders, same order, as
// attempt 39 assumed), and "visible" only past the first eye's count.

// The streamer view (research/49, 2026-11-23): while its capture runs, neither Umbra's resolve nor a frame's second eye render
// waits for an occlusion query's GPU result (umbraQueryWait's and ue3QueryWait's rules at 0). With the capture's render in the
// frame, ME2's render thread spun 7 ms a frame on them (71 fps; 87 with both off). An unready query counts as visible.
std::atomic<std::uint64_t> gSpectatorWaitSkips{0};
bool SpectatorSkipsQueryWait() {
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    static std::atomic<bool> logged{false};
    if (!vr::spectator::NoQueryWaitNow()) {
        return false;
    }
    gSpectatorWaitSkips.fetch_add(1, std::memory_order_relaxed);
    if (!logged.exchange(true, std::memory_order_relaxed)) {
        log::Info("render levers: the streamer view is capturing: no occlusion query wait for the GPU meanwhile (Umbra's, the second eye's) "
                  "([Spectator] queryWait = 0; an unready query counts as visible)");
    }
    return true;
#else
    return false;
#endif
}

struct QueryRing {
    std::uint8_t* base = nullptr;
    int count = 0;
    int head = 0;
};
QueryRing PendingQueries(std::uint8_t* commander) noexcept {
    QueryRing ring;
    if (commander == nullptr) return ring;
    __try {
        auto* const context = Field<std::uint8_t*>(commander, 8);
        if (context == nullptr) {
            return ring;
        }
        ring.count = Field<int>(context, 0x1C8);
        ring.head = Field<int>(context, 0x1CC);
        ring.base = Field<std::uint8_t*>(context, 0x2168);
        if (ring.base == nullptr || ring.count < 0 || ring.count > 1000 || ring.head < 0) {
            ring.base = nullptr;
        }
        return ring;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return QueryRing{};
    }
}
std::uint64_t QueryResult(QueryRing const& ring, int i) {
    std::uint64_t result = 0;
    std::memcpy(&result, ring.base + static_cast<std::ptrdiff_t>(ring.head + i) * 0x19 + 9, sizeof(result));
    return result;
}
void SetQueryResult(QueryRing const& ring, int i, std::uint64_t value) {
    std::uint8_t* const at = ring.base + static_cast<std::ptrdiff_t>(ring.head + i) * 0x19 + 9;
    std::uint64_t result = 0;
    std::memcpy(&result, at, sizeof(result));
    result = (result & 0x8000000000000000ull) | (value & 0x7FFFFFFFFFFFFFFFull);
    std::memcpy(at, &result, sizeof(result));
}
// After the first eye's real read: keep what it got, in order.
void RecordFirstEyeQueryResults(std::uint8_t* commander) noexcept {
    QueryRing const ring = PendingQueries(commander);
    if (ring.base == nullptr) {
        return;
    }
    __try {
        for (int i = 0; i < ring.count && gFirstEyeQueryCount < kMaxQueryResults; ++i) {
            gFirstEyeQueryResults[gFirstEyeQueryCount++] = QueryResult(ring, i) & 0x7FFFFFFFFFFFFFFFull;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
bool FakeSecondEyeQueryResults(std::uint8_t* commander, int mode) noexcept {
    QueryRing const ring = PendingQueries(commander);
    if (ring.base == nullptr) {
        return false;
    }
    __try {
        for (int i = 0; i < ring.count; ++i) {
            std::uint64_t value = 1;   // visible, when the first eye had no i-th result
            if (mode == 3 && gSecondEyeQueryIndex < gFirstEyeQueryCount) {
                value = gFirstEyeQueryResults[gSecondEyeQueryIndex];
            }
            ++gSecondEyeQueryIndex;
            SetQueryResult(ring, i, value);
        }
        Field<int>(commander, 0x94) = 0;   // as the game's read does first
        gSecondEyeFakeResults.fetch_add(static_cast<std::uint64_t>(ring.count), std::memory_order_relaxed);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void AdjustUmbraResolveStartSEH() noexcept {
    __try {
        *At<float*>(kUmbraResolveStartRva) -= 4.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

std::atomic<int> gCommandGateLogged{0};

// A dword of the exe read under SEH (render thread); false on a fault.
bool ReadExeDword(std::uintptr_t rva, std::uint32_t* out) noexcept {
    __try {
        *out = *At<std::uint32_t const*>(rva);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void CommandHook(void* commander, unsigned code) {
    if (Verified(kLayout.umbraCommandGate != 0) && gCommandGateLogged.exchange(1, std::memory_order_relaxed) == 0) {
        // ME3's command() does nothing for any code while this dword is 0: then no Umbra lever has anything to act on.
        std::uint32_t gate = 0;
        if (ReadExeDword(kLayout.umbraCommandGate, &gate)) {
            log::Info("render levers: Umbra's command gate is {}", gate);
        } else {
            log::Info("render levers: Umbra's command gate at 0x{:X} couldn't be read (SEH)", kLayout.umbraCommandGate);
        }
    }
    LARGE_INTEGER begin{}, end{};
    QueryPerformanceCounter(&begin);
    int const sharedMode = gUmbraSharedVisibility.load(std::memory_order_relaxed);
    if (code == 6 && t_renderIndex == 1 && sharedMode >= 2 &&
        FakeSecondEyeQueryResults(static_cast<std::uint8_t*>(commander), sharedMode)) {
        // no GPU read for the second eye
    } else {
        gCommandOrig(commander, code);
        if (code == 6 && t_renderIndex == 0 && sharedMode == 3) {
            RecordFirstEyeQueryResults(static_cast<std::uint8_t*>(commander));
        }
    }
    if (code == 0 && (gUmbraQueryWait.load(std::memory_order_relaxed) == 0 || SpectatorSkipsQueryWait())) {
        AdjustUmbraResolveStartSEH();
    }
    QueryPerformanceCounter(&end);
    if (t_renderIndex < 0) {
        return;   // a capture render (no eye index, 2026-10-27): its resolve is not an eye's, so no slot's stats
    }
    int const slot = Slot(t_renderIndex);
    int const part = UmbraPart(code);
    auto const ticks = static_cast<std::uint64_t>(end.QuadPart - begin.QuadPart);
    Add(gCounters.umbraTicks[slot][part], ticks);
    Add(gCounters.umbraCalls[slot][part], 1);
    if (part == 2) {
        std::uint64_t seen = gCounters.umbraMaxReadTicks[slot].load(std::memory_order_relaxed);
        while (ticks > seen && !gCounters.umbraMaxReadTicks[slot].compare_exchange_weak(seen, ticks, std::memory_order_relaxed)) {
        }
    }
}

// FD3D11DynamicRHI::GetQueryData: in a frame's second scene render, with ue3QueryWait = 0, the read never waits
// (the engine then treats the primitive as visible, as it does for any unready query without the wait).
// Per render slot, this log period: reads, reads that asked to wait, reads that came back without a result.
std::atomic<std::uint64_t> gQueryReads[kSlots], gQueryReadsWait[kSlots], gQueryReadsFailed[kSlots];

// An Umbra read that came back (rc != 0) in this render: remembers the largest count, and under umbraNeverHide answers
// a 0 with it (core/vr/BorrowedUmbraResult's rule).
void UmbraNeverHide(void* out, unsigned size, int slot) {
    std::uint64_t value = 0;
    std::memcpy(&value, out, size >= 8 ? 8 : 4);
    gUmbraSeenMax = BorrowedUmbraResult::Max(gUmbraSeenMax, value);
    if (!t_umbraNeverHide) {
        return;
    }
    BorrowedUmbraResult::Answer const answer = BorrowedUmbraResult::Choose(value, gUmbraSeenMax);
    if (answer.raised) {
        std::memcpy(out, &answer.value, size >= 8 ? 8 : 4);
        gUmbraNeverHid[slot].fetch_add(1, std::memory_order_relaxed);
    }
}

int GetQueryDataInner(void* rhi, void* query, void* out, unsigned size, int wait);
// otherEyeWedge: a query whose box only the replayed eye sees reads "visible" (never waited for: the GPU can't tell).
// otherEyeWedge 2: the second eye's own test of the same boxes answers when the GPU has it (research/111).
int GetQueryDataHook(void* rhi, void* query, void* out, unsigned size, int wait) {
    int const i = gWedgeMarkCount != 0 && out != nullptr && size >= 4 ? WedgeFind(query) : -1;
    if (i >= 0) {
        int const rc = GetQueryDataInner(rhi, query, out, size, 0);
        std::uint64_t value = 0;
        if (rc != 0) {
            std::memcpy(&value, out, size >= 8 ? 8 : 4);
        }
        if (rc != 0 && value != 0) {
            WedgeRemoveAt(i);
            return rc;
        }
        if (gWedgeState[i] == 2 && gWedgeOurs[i] != nullptr && gWedgeContext != nullptr) {
            UINT64 samples = 0;
            HRESULT const hr = gWedgeContext->GetData(gWedgeOurs[i], &samples, sizeof(samples), D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if (hr == S_OK) {
                std::uint64_t const answer = size >= 8 ? samples : std::min<std::uint64_t>(samples, 0xFFFFFFFFull);
                std::memcpy(out, &answer, size >= 8 ? 8 : 4);
                (samples == 0 ? gWedgeHidden : gWedgeShown).fetch_add(1, std::memory_order_relaxed);
                WedgeRemoveAt(i);
                return 1;
            }
            gWedgeNotReady.fetch_add(1, std::memory_order_relaxed);
        }
        BorrowedUmbraResult::Answer const answer = BorrowedUmbraResult::Choose(0, gUmbraSeenMax);
        std::memcpy(out, &answer.value, size >= 8 ? 8 : 4);
        gWedgeRaised.fetch_add(1, std::memory_order_relaxed);
        WedgeRemoveAt(i);
        return 1;
    }
    int const rc = GetQueryDataInner(rhi, query, out, size, wait);
    // The frame probe's occlusion counters (research/125 section 7h), every read this hook passes on.
    namespace fp = vr::frame_probe;
    bool const umbra = t_inUmbraRead;
    gProbeCounters[umbra ? fp::kUmbraReads : fp::kUe3Reads].fetch_add(1, std::memory_order_relaxed);
    if (rc == 0) {
        gProbeCounters[umbra ? fp::kUmbraUnready : fp::kUe3Unready].fetch_add(1, std::memory_order_relaxed);
    } else if (umbra && out != nullptr && size >= 4) {
        std::uint64_t value = 0;
        std::memcpy(&value, out, size >= 8 ? 8 : 4);
        if (value == 0) gProbeCounters[fp::kUmbraHidden].fetch_add(1, std::memory_order_relaxed);
    }
    return rc;
}

int GetQueryDataInner(void* rhi, void* query, void* out, unsigned size, int wait) {
    if (t_renderIndex < 0) {
        return gGetQueryDataOrig(rhi, query, out, size, wait);   // a capture render: the engine's own read, no slot's stats
    }
    int const slot = Slot(t_renderIndex);
    gQueryReads[slot].fetch_add(1, std::memory_order_relaxed);
    if (wait != 0) {
        gQueryReadsWait[slot].fetch_add(1, std::memory_order_relaxed);
        if (t_renderIndex >= 1 && (gUe3QueryWait.load(std::memory_order_relaxed) == 0 || SpectatorSkipsQueryWait())) {
            gQueryWaitsSkipped.fetch_add(1, std::memory_order_relaxed);
            wait = 0;
        }
    }
    if (t_inUmbraRead && gUmbraShareResults.load(std::memory_order_relaxed) != 0 && out != nullptr && size >= 4) {
        int const i = t_umbraQueryIndex;
        if (t_renderIndex == 0) {
            int const rc = gGetQueryDataOrig(rhi, query, out, size, wait);
            if (rc != 0) {
                if (i < kMaxUmbraResults) {
                    std::uint64_t value = 0;
                    std::memcpy(&value, out, size >= 8 ? 8 : 4);
                    gFirstEyeResults[i] = value;
                    gFirstEyeResultCount = i + 1;
                    gFirstEyeResultMax = BorrowedUmbraResult::Max(gFirstEyeResultMax, value);
                }
                UmbraNeverHide(out, size, slot);   // after the raw answer is kept for the second eye
                ++t_umbraQueryIndex;
            } else {
                gQueryReadsFailed[slot].fetch_add(1, std::memory_order_relaxed);
            }
            return rc;
        }
        if (t_renderIndex == 1) {
            int rc = gGetQueryDataOrig(rhi, query, out, size, 0);
            if (rc != 0) {
                UmbraNeverHide(out, size, slot);
                ++t_umbraQueryIndex;
                return rc;
            }
            if (i < gFirstEyeResultCount) {
                BorrowedUmbraResult::Answer const answer = BorrowedUmbraResult::Choose(gFirstEyeResults[i], gFirstEyeResultMax);
                std::memcpy(out, &answer.value, size >= 8 ? 8 : 4);
                ++t_umbraQueryIndex;
                gUmbraShared.fetch_add(1, std::memory_order_relaxed);
                if (answer.raised) {
                    gUmbraShareRaised.fetch_add(1, std::memory_order_relaxed);
                }
                return 1;
            }
            gUmbraShareMissing.fetch_add(1, std::memory_order_relaxed);
            rc = gGetQueryDataOrig(rhi, query, out, size, wait);
            if (rc != 0) {
                UmbraNeverHide(out, size, slot);
                ++t_umbraQueryIndex;
            } else {
                gQueryReadsFailed[slot].fetch_add(1, std::memory_order_relaxed);
            }
            return rc;
        }
    }
    int const rc = gGetQueryDataOrig(rhi, query, out, size, wait);
    if (rc == 0) {
        gQueryReadsFailed[slot].fetch_add(1, std::memory_order_relaxed);
    } else if (t_inUmbraRead && out != nullptr && size >= 4) {
        UmbraNeverHide(out, size, slot);   // umbraShareResults off: each eye's own answers
    }
    return rc;
}

// SceneRenderB's choice of Umbra commander for this scene render: with perEyeViewState, a frame's second render
// takes commander 1 (its own query pool, matching its own view state's camera).
void SetCommanderHook(std::uint8_t which) {
    if (t_renderIndex >= 1 && gPerEyeViewState.load(std::memory_order_relaxed) != 0) {
        which = 1;
    }
    gSetCommanderOrig(which);
}

std::wstring const& IniPath() {
    static std::wstring path = mevr::host::SettingsPath();  // <exe dir>\ASI\<GAME>MEVR.ini, as the mod
    return path;
}

// The logical processors of the most performant efficiency class (group 0); 0 if the CPU isn't hybrid.
DWORD_PTR PerformanceCoreMask() {
    ULONG length = 0;
    GetSystemCpuSetInformation(nullptr, 0, &length, GetCurrentProcess(), 0);
    if (length == 0) {
        return 0;
    }
    std::vector<std::uint8_t> buffer(length);
    auto* const first = reinterpret_cast<SYSTEM_CPU_SET_INFORMATION*>(buffer.data());
    if (!GetSystemCpuSetInformation(first, length, &length, GetCurrentProcess(), 0)) {
        return 0;
    }
    BYTE best = 0, worst = 0xFF;
    for (ULONG offset = 0; offset < length;) {
        auto const* const info = reinterpret_cast<SYSTEM_CPU_SET_INFORMATION const*>(buffer.data() + offset);
        if (info->Type == CpuSetInformation && info->CpuSet.Group == 0) {
            best = std::max(best, info->CpuSet.EfficiencyClass);
            worst = std::min(worst, info->CpuSet.EfficiencyClass);
        }
        offset += info->Size;
    }
    if (best == worst) {
        return 0;
    }
    DWORD_PTR mask = 0;
    for (ULONG offset = 0; offset < length;) {
        auto const* const info = reinterpret_cast<SYSTEM_CPU_SET_INFORMATION const*>(buffer.data() + offset);
        if (info->Type == CpuSetInformation && info->CpuSet.Group == 0 && info->CpuSet.EfficiencyClass == best &&
            info->CpuSet.LogicalProcessorIndex < sizeof(DWORD_PTR) * 8) {
            mask |= DWORD_PTR{1} << info->CpuSet.LogicalProcessorIndex;
        }
        offset += info->Size;
    }
    return mask;
}

DWORD_PTR gOriginalAffinity = 0;

void ApplyAffinity(bool pCoresOnly) {
    DWORD_PTR processMask = 0, systemMask = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask);
    if (gOriginalAffinity == 0) {
        gOriginalAffinity = processMask;
    }
    if (!pCoresOnly) {
        if (processMask != gOriginalAffinity && SetProcessAffinityMask(GetCurrentProcess(), gOriginalAffinity)) {
            log::Info("render levers: CPU affinity back to 0x{:X}", static_cast<std::uint64_t>(gOriginalAffinity));
        }
        return;
    }
    DWORD_PTR const performance = PerformanceCoreMask() & gOriginalAffinity;
    if (performance == 0) {
        log::Info("render levers: pCoresOnly: the CPU has one core class; affinity left at 0x{:X}",
            static_cast<std::uint64_t>(processMask));
        return;
    }
    if (SetProcessAffinityMask(GetCurrentProcess(), performance)) {
        log::Info("render levers: CPU affinity 0x{:X} (performance cores only; was 0x{:X})",
            static_cast<std::uint64_t>(performance), static_cast<std::uint64_t>(gOriginalAffinity));
    } else {
        log::Warn("render levers: SetProcessAffinityMask failed ({})", GetLastError());
    }
}

// The last logged totals, for the 10 s deltas.
struct Snapshot {
    std::uint64_t frames = 0;
    std::array<std::uint64_t, kSlots + 1> rendersPerFrame{};
    std::array<std::uint64_t, kSlots> renderTicks{}, renders{}, umbraMaxReadTicks{};
    std::array<std::array<std::uint64_t, kUmbraParts>, kSlots> umbraTicks{}, umbraCalls{};
    std::uint64_t shared = 0, mismatches = 0, unused = 0, exceptions = 0;
    std::uint64_t ineligible = 0, notKept = 0, deleteCalls = 0, candidateMissed = 0;
};

Snapshot Take() {
    Snapshot s;
    s.frames = Get(gCounters.frames);
    for (int i = 0; i <= kSlots; ++i) s.rendersPerFrame[i] = Get(gCounters.rendersPerFrame[i]);
    for (int i = 0; i < kSlots; ++i) {
        s.renderTicks[i] = Get(gCounters.renderTicks[i]);
        s.renders[i] = Get(gCounters.renders[i]);
        s.umbraMaxReadTicks[i] = gCounters.umbraMaxReadTicks[i].exchange(0, std::memory_order_relaxed);
        for (int p = 0; p < kUmbraParts; ++p) {
            s.umbraTicks[i][p] = Get(gCounters.umbraTicks[i][p]);
            s.umbraCalls[i][p] = Get(gCounters.umbraCalls[i][p]);
        }
    }
    s.shared = Get(gShared);
    s.mismatches = Get(gShareMismatches);
    s.unused = Get(gShareUnused);
    s.exceptions = Get(gShareExceptions);
    s.ineligible = Get(gShareIneligible);
    s.notKept = Get(gShareNotKept);
    s.deleteCalls = Get(gDeleteCalls);
    s.candidateMissed = Get(gDeleteCandidateMissed);
    return s;
}

void LogStats(Snapshot const& now, Snapshot const& before) {
    std::uint64_t const frames = now.frames - before.frames;
    if (frames == 0) {
        return;
    }
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    std::string perFrame, perRender;
    auto const ms = [&](std::uint64_t ticks) { return 1000.0 * static_cast<double>(ticks) / static_cast<double>(frequency.QuadPart); };
    for (int i = 0; i <= kSlots; ++i) {
        std::uint64_t const n = now.rendersPerFrame[i] - before.rendersPerFrame[i];
        if (n != 0) {
            perFrame += std::format("{}{}{} (x{})", perFrame.empty() ? "" : ", ", i, i == kSlots ? "+" : "", n);
        }
    }
    for (int i = 0; i < kSlots; ++i) {
        std::uint64_t const n = now.renders[i] - before.renders[i];
        if (n == 0) {
            continue;
        }
        double const renderMs = ms(now.renderTicks[i] - before.renderTicks[i]) / static_cast<double>(n);
        std::string umbra;
        std::uint64_t umbraTotal = 0;
        for (int p = 0; p < kUmbraParts; ++p) {
            std::uint64_t const ticks = now.umbraTicks[i][p] - before.umbraTicks[i][p];
            std::uint64_t const calls = now.umbraCalls[i][p] - before.umbraCalls[i][p];
            umbraTotal += ticks;
            if (calls != 0) {
                umbra += std::format("{}{} {:.2f} ms ({:.0f} calls)", umbra.empty() ? "" : ", ", kUmbraPartNames[p],
                    ms(ticks) / static_cast<double>(n), static_cast<double>(calls) / static_cast<double>(n));
            }
        }
        perRender += std::format("{}#{}{} {:.2f} ms", perRender.empty() ? "" : "; ", i, i == kSlots - 1 ? "+" : "", renderMs);
        if (!umbra.empty()) {
            perRender += std::format(" [Umbra resolve {:.2f} ms: {}; longest results read {:.2f} ms]",
                ms(umbraTotal) / static_cast<double>(n), umbra, ms(now.umbraMaxReadTicks[i]));
        }
    }
    std::string share;
    if (gSharePass.load(std::memory_order_relaxed) != 0 || now.shared != before.shared || now.exceptions != 0) {
        share = std::format("; sharePass: {} renders on the previous one's renderer, {} didn't match, {} kept "
            "renderers unused{}", now.shared - before.shared, now.mismatches - before.mismatches,
            now.unused - before.unused, now.exceptions != 0 ? "; OFF after an exception" : "");
        if (now.mismatches != before.mismatches) {
            share += std::format(" (last mismatch: tests 0x{:X} = {}{}{}{}{}{}{}{}; view words 0x{:X})",
                gLastMismatch.load(std::memory_order_relaxed),
                (gLastMismatch.load() & 1) ? "same renderer " : "", (gLastMismatch.load() & 2) ? "ineligible " : "",
                (gLastMismatch.load() & 4) ? "scene " : "", (gLastMismatch.load() & 8) ? "target " : "",
                (gLastMismatch.load() & 16) ? "show flags " : "", (gLastMismatch.load() & 32) ? "view count " : "",
                (gLastMismatch.load() & 64) ? "view state " : "", (gLastMismatch.load() & 128) ? "view block +0x60" : "",
                gLastMismatchWords.load(std::memory_order_relaxed));
        }
        std::uint64_t const ineligible = now.ineligible - before.ineligible;
        std::uint64_t const notKept = now.notKept - before.notKept;
        if (ineligible != 0 || notKept != 0) {
            share += std::format("; not kept: {} ineligible (last: +0x5C {}, {} views, show flags {}), {} finished without "
                "the deleter's call ({} deleter calls, {} on the candidate with other flags or thread, last flags 0x{:X})",
                ineligible, gLastIneligible5C.load(std::memory_order_relaxed), gLastIneligibleViews.load(std::memory_order_relaxed),
                gLastIneligibleFlags.load(std::memory_order_relaxed), notKept, now.deleteCalls - before.deleteCalls,
                now.candidateMissed - before.candidateMissed, gLastMissedFlags.load(std::memory_order_relaxed));
        }
    }
    std::uint64_t const skipped = gQueryWaitsSkipped.exchange(0, std::memory_order_relaxed);
    if (skipped != 0) {
        share += std::format("; ue3QueryWait: {:.0f} query reads a frame didn't wait", static_cast<double>(skipped) / static_cast<double>(frames));
    }
    std::string reads;
    for (int i = 0; i < kSlots; ++i) {
        std::uint64_t const n = gQueryReads[i].exchange(0, std::memory_order_relaxed);
        std::uint64_t const w = gQueryReadsWait[i].exchange(0, std::memory_order_relaxed);
        std::uint64_t const f = gQueryReadsFailed[i].exchange(0, std::memory_order_relaxed);
        if (n != 0) {
            reads += std::format("{}#{} {:.0f} ({:.0f} waiting, {:.0f} without a result)", reads.empty() ? "" : ", ", i,
                static_cast<double>(n) / static_cast<double>(frames), static_cast<double>(w) / static_cast<double>(frames),
                static_cast<double>(f) / static_cast<double>(frames));
        }
    }
    if (!reads.empty()) {
        share += "; query reads a frame: " + reads;
    }
    {
        std::uint64_t const swaps = gHistorySwaps.exchange(0, std::memory_order_relaxed);
        std::uint64_t const resets = gHistoryResets.exchange(0, std::memory_order_relaxed);
        std::uint64_t const skippedStates = gHistorySkipped.exchange(0, std::memory_order_relaxed);
        if (swaps != 0 || resets != 0 || skippedStates != 0) {
            share += std::format("; second eye's own occlusion history: {} renders, {} new sets, {} on another state",
                swaps, resets, skippedStates);
        }
        std::uint64_t const fixed = gUmbraMatrixFixed.exchange(0, std::memory_order_relaxed);
        std::uint64_t const same = gUmbraMatrixSame.exchange(0, std::memory_order_relaxed);
        std::uint64_t const faults = gUmbraMatrixFaults.exchange(0, std::memory_order_relaxed);
        if (fixed != 0 || same != 0 || faults != 0) {
            share += std::format("; Umbra's queries with the eye's matrix: {} renders fixed, {} already right{}", fixed, same,
                faults != 0 ? std::format(", {} view reads or writes faulted (SEH: the game's own matrix used)", faults)
                            : std::string());
        }
        std::uint64_t const flushes = gFlushes.exchange(0, std::memory_order_relaxed);
        if (flushes != 0) {
            share += std::format("; GPU flushed after the first eye: {} frames", flushes);
        }
        std::uint64_t const bssCreated = gBssCreated.exchange(0, std::memory_order_relaxed);
        std::uint64_t const bssKept = gBssKept.exchange(0, std::memory_order_relaxed);
        std::uint64_t const bssFirst = gBssFirstTime.exchange(0, std::memory_order_relaxed);
        std::uint64_t const bssRepeat = gBssRepeat.exchange(0, std::memory_order_relaxed);
        if (bssCreated != 0 || bssKept != 0) {
            share += std::format("; bound shader states: {:.1f} created a frame ({} new keys, {} keys seen before), {} kept this "
                                 "period ({} in all)",
                static_cast<double>(bssCreated) / static_cast<double>(frames), bssFirst, bssRepeat, bssKept,
                gBssKeptTotal.load(std::memory_order_relaxed));
        }
        std::uint64_t const seen = gInstancesSeen.exchange(0, std::memory_order_relaxed);
        std::uint64_t const culled = gInstancesCulled.exchange(0, std::memory_order_relaxed);
        if (seen != 0) {
            std::uint64_t bins[kSizeBins];
            for (int b = 0; b < kSizeBins; ++b) {
                bins[b] = gSizeBins[b].exchange(0, std::memory_order_relaxed);
            }
            double const f = static_cast<double>(frames);
            share += std::format("; visible instances a frame {:.0f}, culled {:.0f}; by projected radius (px): <1 {:.0f}, <2 {:.0f}, "
                                 "<4 {:.0f}, <8 {:.0f}, <16 {:.0f}, <32 {:.0f}, <64 {:.0f}, more {:.0f}",
                static_cast<double>(seen) / f, static_cast<double>(culled) / f, bins[0] / f, bins[1] / f, bins[2] / f,
                bins[3] / f, bins[4] / f, bins[5] / f, bins[6] / f, bins[7] / f);
        }
#if defined(MEVR_WITH_HALCYON_LE2)
        {
            // ME2's SFR draws pass 1 again in the same frame when its game-thread Draw returned in under 100 us
            // ([NOOPRETRY] in src/halcyon/le2/calcview_hook.cpp DrawDetour); a retry that renders is the frame's third
            // scene render (research/sequel-render-levers.md "Performance research", the worst frames).
            long long pass0Us = 0;
            unsigned pass0Noops = 0, attempts = 0, successes = 0;
            ME2VR::CalcViewHook::GetSfrNoopDiag(&pass0Us, &pass0Noops, &attempts, &successes);
            static unsigned lastAttempts = 0, lastSuccesses = 0;
            share += std::format("; ME2's same-frame replay retries: {} ({} of them took 100 us or more)",
                attempts - lastAttempts, successes - lastSuccesses);
            lastAttempts = attempts;
            lastSuccesses = successes;
        }
#endif
        std::uint64_t const reported = gSecondEyeReported.exchange(0, std::memory_order_relaxed);
        std::uint64_t const filtered = gSecondEyeFiltered.exchange(0, std::memory_order_relaxed);
        std::uint64_t const cheap = gSecondEyeRendersCheap.exchange(0, std::memory_order_relaxed);
        std::uint64_t const issuesSkipped = gSecondEyeQueriesSkipped.exchange(0, std::memory_order_relaxed);
        std::uint64_t const faked = gSecondEyeFakeResults.exchange(0, std::memory_order_relaxed);
        if (reported != 0 || cheap != 0 || issuesSkipped != 0) {
            share += std::format("; shared visibility: {} second-eye renders with the camera bits cleared, {:.0f} instances reported "
                                 "a frame, {:.0f} not in the first eye's set, {} query issues skipped, {:.0f} results answered a frame",
                cheap, static_cast<double>(reported) / static_cast<double>(frames), static_cast<double>(filtered) / static_cast<double>(frames),
                issuesSkipped, static_cast<double>(faked) / static_cast<double>(frames));
        }
        std::uint64_t const m3 = gMode3Replays.exchange(0, std::memory_order_relaxed);
        std::uint64_t const m3no = gMode3NotReplayable.exchange(0, std::memory_order_relaxed);
        if (m3 != 0 || m3no != 0) {
            share += std::format("; second eye replayed after its resolve: {} frames, {} not replayable ({})", m3, m3no,
                m3no != 0 ? GetMode3Blocker() : std::string("-"));
            std::uint64_t const issued = gFirstDrawsIssued.exchange(0, std::memory_order_relaxed);
            std::uint64_t const recorded = gFirstDrawsRecorded.exchange(0, std::memory_order_relaxed);
            std::uint64_t const shortRenders = gFirstRendersShort.exchange(0, std::memory_order_relaxed);
            share += std::format("; the first render's draws a frame: {:.0f} issued, {:.0f} recorded ({} renders short)",
                static_cast<double>(issued) / static_cast<double>(frames), static_cast<double>(recorded) / static_cast<double>(frames), shortRenders);
        }
        std::uint64_t const m5 = gMode5Replays.exchange(0, std::memory_order_relaxed);
        std::uint64_t const m5none = gMode5NoRecord.exchange(0, std::memory_order_relaxed);
        std::uint64_t const m5no = gMode5NotReplayable.exchange(0, std::memory_order_relaxed);
        std::uint64_t const m5second = gMode5SecondRenders.exchange(0, std::memory_order_relaxed);
        if (m5 != 0 || m5none != 0 || m5no != 0 || m5second != 0) {
            share += std::format("; one Draw a frame: {} second eyes replayed, {} frames without pass 1's record, {} not replayable ({}), "
                                 "{} second renders Halcyon still made; its health: {} fallbacks to Halcyon's second Draw, {} re-arms{}",
                m5, m5none, m5no, m5no != 0 ? GetMode5Blocker() : std::string("-"), m5second,
                gOneDrawFallbacks.exchange(0, std::memory_order_relaxed), gOneDrawRearms.exchange(0, std::memory_order_relaxed),
                gOneDrawFallback.load(std::memory_order_relaxed) ? ", in the fallback now" : "");
            std::uint64_t const issued = gFirstDrawsIssued.exchange(0, std::memory_order_relaxed);
            std::uint64_t const recorded = gFirstDrawsRecorded.exchange(0, std::memory_order_relaxed);
            std::uint64_t const shortRenders = gFirstRendersShort.exchange(0, std::memory_order_relaxed);
            share += std::format("; the render's draws a frame: {:.0f} issued, {:.0f} recorded ({} renders short)",
                static_cast<double>(issued) / static_cast<double>(frames), static_cast<double>(recorded) / static_cast<double>(frames), shortRenders);
        }
        std::uint64_t const skippedRenders = gSecondRenderSkipped.exchange(0, std::memory_order_relaxed);
        if (skippedRenders != 0) {
            share += std::format("; second scene renders not run: {}", skippedRenders);
        }
        std::uint64_t const shared = gUmbraShared.exchange(0, std::memory_order_relaxed);
        std::uint64_t const missing = gUmbraShareMissing.exchange(0, std::memory_order_relaxed);
        std::uint64_t const raised = gUmbraShareRaised.exchange(0, std::memory_order_relaxed);
        if (shared != 0 || missing != 0) {
            share += std::format("; Umbra results from the first eye: {:.0f} a frame ({:.1f} answered visible instead of hidden), "
                "{:.1f} a frame waited past its count",
                static_cast<double>(shared) / static_cast<double>(frames), static_cast<double>(raised) / static_cast<double>(frames),
                static_cast<double>(missing) / static_cast<double>(frames));
        }
        std::uint64_t const neverHid0 = gUmbraNeverHid[0].exchange(0, std::memory_order_relaxed);
        std::uint64_t const neverHid1 = gUmbraNeverHid[1].exchange(0, std::memory_order_relaxed);
        if (neverHid0 != 0 || neverHid1 != 0) {
            share += std::format("; Umbra answers of hidden drawn anyway (umbraNeverHide): {:.1f} a frame in the first eye, "
                "{:.1f} in the second", static_cast<double>(neverHid0) / static_cast<double>(frames),
                static_cast<double>(neverHid1) / static_cast<double>(frames));
        }
        std::uint64_t const heldRenders = gHeldRenders.exchange(0, std::memory_order_relaxed);
        if (heldRenders != 0) {
            std::uint64_t const compared = gHeldCompared.exchange(0, std::memory_order_relaxed);
            std::uint64_t const holding = gHeldHolding.exchange(0, std::memory_order_relaxed);
            std::uint64_t const refusing = gHeldRefusing.exchange(0, std::memory_order_relaxed);
            auto const perEyeRender = [heldRenders](std::uint64_t n) { return static_cast<double>(n) / static_cast<double>(heldRenders); };
            std::uint64_t bins[kHeldFreshBins];
            for (int b = 0; b < kHeldFreshBins; ++b) {
                bins[b] = gHeldFreshBins[b].exchange(0, std::memory_order_relaxed);
            }
            share += std::format("; held visibility: {} eye renders, {} compared with their last, {} holding; per render {:.0f} "
                "instances reported, {:.0f} held, {:.0f} new admitted, {:.0f} refused; {} renders refused some (the most {}); "
                "new per compared render <100: {}, <300: {}, <1000: {}, <3000: {}, more: {}; {} calls of another view",
                heldRenders, compared, holding, perEyeRender(gHeldReported.exchange(0, std::memory_order_relaxed)),
                perEyeRender(gHeldKept.exchange(0, std::memory_order_relaxed)), perEyeRender(gHeldFresh.exchange(0, std::memory_order_relaxed)),
                perEyeRender(gHeldRefused.exchange(0, std::memory_order_relaxed)), refusing,
                gHeldMostRefused.exchange(0, std::memory_order_relaxed), bins[0], bins[1], bins[2], bins[3], bins[4],
                gHeldOtherView.exchange(0, std::memory_order_relaxed));
        }
        std::uint64_t const scissorSeen = gScissorSeen.exchange(0, std::memory_order_relaxed);
        std::uint64_t const scissorWidened = gScissorWidened.exchange(0, std::memory_order_relaxed);
        std::uint64_t const scissorOther = gScissorOtherViewport.exchange(0, std::memory_order_relaxed);
        std::uint64_t const scissorNoFrustum = gScissorNoFrustum.exchange(0, std::memory_order_relaxed);
        std::uint64_t const scissorCalls = gScissorCalls.exchange(0, std::memory_order_relaxed);
        if (scissorSeen != 0 || scissorCalls != 0) {
            share += std::format("; scissor rects: {:.1f} sets a frame in all, in the eyes' renders {:.1f} rects a frame, {:.1f} widened "
                "onto the eye's frustum (scissorToEye), {:.1f} set under another viewport (a shadow map's), {:.1f} with no eye frustum written",
                static_cast<double>(scissorCalls) / static_cast<double>(frames),
                static_cast<double>(scissorSeen) / static_cast<double>(frames), static_cast<double>(scissorWidened) / static_cast<double>(frames),
                static_cast<double>(scissorOther) / static_cast<double>(frames), static_cast<double>(scissorNoFrustum) / static_cast<double>(frames));
        }
        std::uint64_t const wedgeContexts = gWedgeContexts.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeDraws = gWedgeDraws.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeGroups = gWedgeGroups.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeMarks = gWedgeMarks.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeRaised = gWedgeRaised.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeDropped = gWedgeDropped.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeFaults = gWedgeFaults.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeTested = gWedgeTested.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeHidden = gWedgeHidden.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeShown = gWedgeShown.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeNotReady = gWedgeNotReady.exchange(0, std::memory_order_relaxed);
        std::uint64_t const wedgeCreated = gWedgeCreated.exchange(0, std::memory_order_relaxed);
        if (wedgeContexts != 0 || wedgeMarks != 0 || wedgeFaults != 0) {
            auto const wedgePer = [frames](std::uint64_t n) { return static_cast<double>(n) / static_cast<double>(frames); };
            if (wedgeTested != 0 || wedgeCreated != 0) {
                share += std::format("; the second eye's wedge test (otherEyeWedge 2): {:.1f} queries a frame tested by the "
                    "replay, reads answered by it {:.1f} hidden and {:.1f} shown, {:.1f} not ready yet (shown), {} queries made",
                    wedgePer(wedgeTested), wedgePer(wedgeHidden), wedgePer(wedgeShown), wedgePer(wedgeNotReady), wedgeCreated);
            }
            share += std::format("; the other eye's wedge (otherEyeWedge): {:.1f} query passes a frame, {:.0f} query draws "
                "({:.0f} boxes) tested, {:.1f} queries only the other eye's wedge holds, {:.1f} reads answered visible{}{}",
                wedgePer(wedgeContexts), wedgePer(wedgeDraws), wedgePer(wedgeGroups), wedgePer(wedgeMarks), wedgePer(wedgeRaised),
                wedgeDropped != 0 ? std::format(", {} marks dropped unread", wedgeDropped) : std::string(),
                wedgeFaults != 0 ? std::format(", {} faults", wedgeFaults) : std::string());
        }
    }
    draw_replay::Stats const d = draw_replay::TakeStats();
    std::uint64_t const fallbacks = gReplayFallbacks.exchange(0, std::memory_order_relaxed);
    if (gSharePass.load(std::memory_order_relaxed) == 2 || d.replays != 0 || d.failures != 0 || fallbacks != 0) {
        auto const per = [](std::uint64_t total, std::uint64_t n) { return n == 0 ? 0.0 : static_cast<double>(total) / static_cast<double>(n); };
        share += std::format("; draw replay: {} replays ({:.0f} calls, {:.0f} draws, {:.0f} substitutions of which {:.0f} matrices, {:.0f} rects shifted each), {} first eyes recorded "
            "({:.0f} calls, {:.0f} KB each; {:.0f} calls through Halcyon's seams, {:.0f} DrawIndexed through our own), {} re-hooks, matrix hits a replay: TVP {:.1f}, transposed {:.1f}, inverse {:.1f}, transposed {:.1f}; {} fell back to the engine's passes{}{}",
            d.replays, per(d.replayedCalls, d.replays), per(d.replayedDraws, d.replays), per(d.substitutions, d.replays), per(d.matrixSubstitutions, d.replays), per(d.shiftedRects, d.replays), d.recorded,
            per(d.recordedCalls, d.recorded), per(d.recordedBytes, d.recorded) / 1024.0, per(d.notedByHalcyon, d.recorded), per(d.seenByOurs, d.recorded), d.rehooks,
            per(d.matrixHits[0], d.replays), per(d.matrixHits[1], d.replays), per(d.matrixHits[2], d.replays), per(d.matrixHits[3], d.replays), fallbacks,
            d.notReplayable != 0 && !d.lastBlocker.empty() ? std::format(" ({} not replayable: {})", d.notReplayable, d.lastBlocker) : "",
            gReplayFailed.load(std::memory_order_relaxed) ? "; the draw replay is OFF after a failure" : "");
        if (d.recorded != 0) {
            // Research/37: the recording's map copies (the driver's mapped memory read back at Unmap).
            share += std::format("; recording: {:.0f} maps ({:.0f} KB) copied in {:.2f} ms a frame, {:.1f} large maps not copied; "
                                 "large buffers discarded inside the tail: {} frames ({} discards, {} shadowed); references: {:.1f} new a frame, {} held, "
                                 "{:.0f} looked up a frame ({:.0f} already seen that frame); {:.0f} repeated state sets left out of each recording",
                per(d.mapsCopied, d.recorded), per(d.mapCopyBytes, d.recorded) / 1024.0, d.mapCopyMs / static_cast<double>(d.recorded),
                per(d.mapsSkipped, d.recorded), d.tailDiscardFrames, d.tailDiscards, d.shadowCopies, per(d.held, frames), d.heldSet,
                per(d.holdCalls, frames), per(d.holdRepeats, frames), per(d.elided, d.recorded));
        }
        if (d.replays != 0) {
            // research/37, "The right eye's shadows": the second eye's ScreenToShadowMatrix / ScreenToWorld.
            share += std::format("; screen-space matrices: {} pixel shaders take one ({} shadow, {} world), {:.1f} draws a replay "
                                 "corrected, {:.1f} left as the first eye's{}",
                d.screenShaders, d.screenShadowShaders, d.screenWorldShaders, per(d.screenPatched, d.replays),
                per(d.screenMissed, d.replays), d.screenModel.empty() ? "" : std::format(" (ScreenToWorld is {})", d.screenModel));
        }
        if (d.eyeScissorRects != 0 || d.eyeScissorExempt != 0) {
            share += std::format("; eye scissor: {:.0f} rects a frame resolved ({:.0f} unchanged, not set), {:.0f} set again, {:.0f} exempt (the queries)",
                per(d.eyeScissorRects, frames), per(d.eyeScissorUnchanged, frames), per(d.eyeScissorReissued, frames), per(d.eyeScissorExempt, frames));
        }
    }
    if (std::uint64_t const captures = gCaptureRenders.exchange(0, std::memory_order_relaxed); captures != 0) {
        share += std::format("; captures (scene renders into another target, no eye index): {:.2f} a frame, {} post-process finals into their own target",
            frames != 0 ? static_cast<double>(captures) / static_cast<double>(frames) : 0.0, gCaptureFinalsBound.exchange(0, std::memory_order_relaxed));
    }
    log::Info("render levers: last {} s: {} frames; scene renders per frame {}; per render, by its place in the "
        "frame: {}{}", dev_channels::kDevelopmentBuild ? 10 : 60, frames, perFrame.empty() ? "-" : perFrame, perRender.empty() ? "-" : perRender, share);
}

} // namespace

hook::Context* gHookInit = nullptr;  // the host's (Entry.cpp's static), for the draw recorder's inline hooks

bool Install(hook::Context& init) {
    gHookInit = &init;
    if (Verified(kTryBuild)) {
        log::Warn("render levers: a TRY build (MEVR_RENDER_LEVERS_TRY): {}'s levers whose layouts were read are hooked for their "
                  "A/Bs, and keepBoundShaderStates and minScreenRadiusPx start at 0. Not a build to play or ship", kGameName);
    }
    // What this game's table has (plugin/RenderLeversTable.hpp). On LE1 every lever is ready and nothing below is skipped
    // or logged that wasn't before; on a game without a lever's rows or verified layout the lever stands down with one line.
    bool const haveRender = LeverReady("the scene renders' accounting (and with it sharePass)",
        {{row::kSceneRender, kSceneRenderRva}}, kLayout.sceneRendererVerified);
    bool const haveCommander = LeverReady("the Umbra resolve's timing and umbraQueryWait",
        {{row::kCommanderCommand, kCommanderCommandRva}, {row::kUmbraResolveStart, kUmbraResolveStartRva}},
        kLayout.umbraCommanderVerified);
    auto* const sceneRender = haveRender ? init.ResolveTyped<tSceneRender>(kSceneRenderRva) : nullptr;
    auto* const command = haveCommander ? init.ResolveTyped<tCommand>(kCommanderCommandRva) : nullptr;
    if ((haveRender && sceneRender == nullptr) || (haveCommander && command == nullptr)) {
        log::Warn("render levers: addresses not resolved; levers off");
        return false;
    }
    gExe = init.ResolveTyped<std::uint8_t>(0);
    // sharePass: the kept renderer (1, 2), the replay's tail mark and the pass functions (3, 5), and for one Draw a frame
    // the renderer's own seams (the pass-1 view recorded in its stereo branch, its second Draw skipped on our flag).
    gSharePassReady = haveRender && LeverReady("sharePass (a second eye without a second engine render)",
        {{row::kDeleteRenderer, kDeleteRendererRva}, {row::kDpgLightTargets, kDpgLightTargetsRva},
         {row::kPrepassViews, kPrepassViewsRva}, {row::kBeforeLights, kBeforeLightsRva}, {row::kDpgPass, kDpgPassRva},
         {row::kDpgLights, kDpgLightsRva}, {row::kForeground, kForegroundRva}, {row::kFinish, kFinishRva},
         {row::kAllocateTargets, kAllocateTargetsRva}, {row::kTranslucencyCheck, kTranslucencyCheckRva},
         {row::kSetCommander, kWireframeStateRva}, {row::kSceneRenderTargets, kSceneRenderTargetsRva},
         {row::kDynamicRhi, kDynamicRhiRva}, {row::kSceneFrame, kSceneFrameRva}, {row::kDepthDirty, kDepthDirtyRva},
         {row::kSkipBeforeLights, kSkipBeforeLightsRva}, {row::kCommanders, kCommandersRva},
         {row::kCommanderIndex, kCommanderIndexRva}},
        kLayout.sharePassVerified && kLayout.sceneRendererVerified);
    if (gSharePassReady && !Verified(kOneDrawSeams)) {
        log::Info("render levers: sharePass stands down on {}: its renderer has no pass-1 view record or one-Draw switch yet "
                  "(the seams of src/halcyon/le1/mevr_bridge.h's RecordPass1View and g_oneDrawStereo)", kGameName);
        gSharePassReady = false;
    }
    if (haveRender) {
        if (gSharePassReady) {
            auto* const deleteRenderer = init.ResolveTyped<tDeleteRenderer>(kDeleteRendererRva);
            // The deleter first: its detour passes everything through until sharePass keeps a renderer.
            gShareHooked = gExe != nullptr && deleteRenderer != nullptr &&
                hook::Install(init, "FSceneRenderer::DeletingDestructor", deleteRenderer, &DeleteRendererHook, gDeleteRendererOrig);
            if (!gShareHooked) {
                log::Warn("render levers: renderer deleter hook failed; sharePass has no effect");
            }
        }
        if (!hook::Install(init, "FSceneRenderer::Render", sceneRender, &SceneRenderHook, gSceneRenderOrig)) {
            log::Warn("render levers: scene render hook failed; levers off");
            gShareHooked = false;
            return false;
        }
    }
    if (haveCommander) {
        gCommanderHooked = hook::Install(init, "UmbraCommander::command", command, &CommandHook, gCommandOrig);
        if (!gCommanderHooked) {
            log::Warn("render levers: commander hook failed; the Umbra resolve isn't timed and umbraQueryWait has no effect");
        }
    }
    if (LeverReady("ue3QueryWait (and the query reads' count)", {{row::kGetQueryData, kGetQueryDataRva}},
            kLayout.umbraCommanderVerified)) {
        auto* const getQueryData = init.ResolveTyped<tGetQueryData>(kGetQueryDataRva);
        gQueryDataHooked = getQueryData != nullptr &&
            hook::Install(init, "FD3D11DynamicRHI::GetQueryData", getQueryData, &GetQueryDataHook, gGetQueryDataOrig);
        if (!gQueryDataHooked) {
            log::Warn("render levers: GetQueryData hook failed; ue3QueryWait has no effect");
        }
    }
    // otherEyeWedge (research/37 "The other eye's wedge"): only one Draw a frame has a blind wedge, so only with sharePass's
    // rows and the query read hooked.
    if (gSharePassReady && gQueryDataHooked &&
        LeverReady("otherEyeWedge", {{row::kEndDrawUp, kEndDrawUpRva}, {row::kEndOcclusionQuery, kEndOcclusionQueryRva}},
            kLayout.otherEyeWedgeVerified)) {
        auto* const endDrawUp = init.ResolveTyped<tEndDrawUp>(kEndDrawUpRva);
        auto* const endQuery = init.ResolveTyped<tEndOcclusionQuery>(kEndOcclusionQueryRva);
        gWedgeHooked = endDrawUp != nullptr && endQuery != nullptr &&
            hook::Install(init, "FD3D11DynamicRHI::EndDrawIndexedPrimitiveUP", endDrawUp, &EndDrawUpHook, gEndDrawUpOrig) &&
            hook::Install(init, "FD3D11DynamicRHI::EndOcclusionQuery", endQuery, &EndOcclusionQueryHook, gEndOcclusionQueryOrig);
        if (!gWedgeHooked) {
            log::Warn("render levers: the RHI's query hooks failed; otherEyeWedge has no effect");
        } else {
            draw_replay::SetQueryTap(&WedgeQueryTap);   // otherEyeWedge 2 (research/111)
        }
    }
    if (LeverReady("umbraEyeMatrix", {{row::kUmbraIssueQueries, kUmbraIssueQueriesRva}}, kLayout.umbraQueriesVerified)) {
        auto* const umbraIssue = init.ResolveTyped<tUmbraIssueQueries>(kUmbraIssueQueriesRva);
        gUmbraIssueQueriesHooked = umbraIssue != nullptr &&
            hook::Install(init, "UmbraCommander::IssueOcclusionQueries", umbraIssue, &UmbraIssueQueriesHook, gUmbraIssueQueriesOrig);
        if (!gUmbraIssueQueriesHooked) {
            log::Warn("render levers: UmbraCommander::IssueOcclusionQueries hook failed; umbraEyeMatrix has no effect");
        }
    }
    if (LeverReady("umbraShareResults", {{row::kUmbraReadResult, kUmbraReadResultRva}, {row::kGetQueryData, kGetQueryDataRva}},
            kLayout.umbraSharedVerified)) {
        auto* const umbraRead = init.ResolveTyped<tUmbraReadResult>(kUmbraReadResultRva);
        gUmbraReadResultHooked = umbraRead != nullptr &&
            hook::Install(init, "Umbra::ReadQueryResult", umbraRead, &UmbraReadResultHook, gUmbraReadResultOrig);
        if (!gUmbraReadResultHooked) {
            log::Warn("render levers: Umbra's query result read hook failed; umbraShareResults has no effect");
        }
    }
    gBssExe = init.ResolveTyped<std::uint8_t>(0);
    if (LeverReady("keepBoundShaderStates", {{row::kBoundShaderStateCtor, kBoundShaderStateCtorRva}, {row::kDynamicRhi, kDynamicRhiRva}},
            kLayout.boundShaderStateVerified)) {
        auto* const bssCtor = init.ResolveTyped<tBoundShaderStateCtor>(kBoundShaderStateCtorRva);
        gBoundShaderStateHooked = bssCtor != nullptr &&
            hook::Install(init, "FD3D11BoundShaderState::FD3D11BoundShaderState", bssCtor, &BoundShaderStateCtorHook, gBoundShaderStateCtorOrig);
        if (!gBoundShaderStateHooked) {
            log::Warn("render levers: the bound-shader-state constructor hook failed; keepBoundShaderStates has no effect");
        }
    }
    bool afwNeedsVisibility = false;
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    // The callback's ABI and radius were read in research/sequel-render-levers.md (ME2, section 4; ME3's with its book-keeping
    // calls, kLayout.instanceCallAlsoKeepsBooks, left alone by the cull).
    // Let the explicit hybrid experiment trial that callback behind the normal executable match.
    {
        auto const afwMode = vr::settings_file::Int(L"Stereo", L"alternateFrameWarp", 0, mevr::host::SettingsPath().c_str());
        afwNeedsVisibility = afwMode >= 4;  // 4 and 5: the hybrid pair
        gHeldOffForAfw = afwMode != 0;
        if (gHeldOffForAfw) {
            log::Info("render levers: heldVisibility stands down while [Stereo] alternateFrameWarp = {} (its sets are per render "
                      "index; AFW alternates the eye and clips the second render)", afwMode);
        }
    }
    gAfwInstanceHookOnly = afwNeedsVisibility && !kLayout.umbraInstanceVerified;
#endif
    bool const instanceLevers = kLayout.umbraInstanceVerified || afwNeedsVisibility;
    if (LeverReady(afwNeedsVisibility ? "AFW foreground instance cull"
                   : instanceLevers   ? "minScreenRadiusPx (and umbraSharedVisibility)"
                                      : "heldVisibility",
                   {{row::kUmbraInstanceVisible, kUmbraInstanceVisibleRva}},
                   instanceLevers || Verified(kLayout.heldVisibilityVerified))) {
        auto* const instanceVisible = init.ResolveTyped<tUmbraInstanceVisible>(kUmbraInstanceVisibleRva);
        gUmbraInstanceVisibleHooked = instanceVisible != nullptr &&
            hook::Install(init, "UmbraCommander::InstanceVisible", instanceVisible, &UmbraInstanceVisibleHook, gUmbraInstanceVisibleOrig);
        gInstanceLeversOn = gUmbraInstanceVisibleHooked && instanceLevers;
        if (!gUmbraInstanceVisibleHooked) {
            log::Warn("render levers: the Umbra visible-instance hook failed; the requested instance filter has no effect");
        }
    }
    // Not installed: a second render on commander 1 blocks in Umbra's command ring (research/35, attempt 20).
    (void)&SetCommanderHook;
    if (gSharePassReady) {
        auto* const lightTargets = init.ResolveTyped<tDpgLightTargets>(kDpgLightTargetsRva);
        gReplayHooked = gShareHooked && lightTargets != nullptr &&
            hook::Install(init, "FSceneRenderer::RenderDpgLightTargets", lightTargets, &DpgLightTargetsHook, gDpgLightTargetsOrig);
        {
            auto* const prepass = init.ResolveTyped<tPassVoid>(kPrepassViewsRva);
            auto* const beforeLights = init.ResolveTyped<tPassVoid>(kBeforeLightsRva);
            auto* const dpgPass = init.ResolveTyped<tDpgPass>(kDpgPassRva);
            auto* const dpgLights = init.ResolveTyped<tDpgLights>(kDpgLightsRva);
            auto* const foreground = init.ResolveTyped<tForeground>(kForegroundRva);
            auto* const finish = init.ResolveTyped<tFinish>(kFinishRva);
            gPassHooksInstalled = prepass != nullptr && beforeLights != nullptr && dpgPass != nullptr && dpgLights != nullptr &&
                foreground != nullptr && finish != nullptr &&
                hook::Install(init, "RenderUmbraBasePass", prepass, &PrepassHook, gPrepassOrig) &&
                hook::Install(init, "before-lights pass", beforeLights, &BeforeLightsHook, gBeforeLightsOrig) &&
                hook::Install(init, "DPG pass", dpgPass, &DpgPassHook, gDpgPassOrig) &&
                hook::Install(init, "DPG lights", dpgLights, &DpgLightsHook, gDpgLightsOrig) &&
                hook::Install(init, "foreground pass", foreground, &ForegroundHook, gForegroundOrig) &&
                hook::Install(init, "scene render finish", finish, &FinishHook, gFinishOrig);
            if (!gPassHooksInstalled) {
                log::Warn("render levers: the pass hooks failed; sharePass = 3 has no effect");
            }
        }
        if (!gReplayHooked) {
            log::Warn("render levers: light-targets hook failed; sharePass = 2 runs as 1 and the eye diff is off");
        }
    }
    // The depth layer's taps where sharePass stands down (research/80 section 3.1): the foreground pass and the scene render's
    // finish, tapped for every eye render. Only with [Stereo] submitDepth = 1 or the power VFX's feed on ([Vfx] on and dash = 1
    // or bolt = 1, their capture-only depth: research/86 section 9.8; the bolt's is on by default since 2026-11-24 and the dash's since 2026-12-03, so the
    // sequels' players get these hooks), read here at attach, before the XR instance exists. The taps copy only while the depth layer or a running dash wants the depth. LE1's
    // taps come through sharePass's pass hooks above.
    if (!gSharePassReady && haveRender &&
        (vr::settings_file::Int(L"Stereo", L"submitDepth", 0, mevr::host::SettingsPath().c_str()) != 0 ||
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
         vr::settings_file::Int(L"Stereo", L"alternateFrameWarp", 0, mevr::host::SettingsPath().c_str()) != 0 ||
#endif
#if defined(MEVR_STEREO_NGX) && (defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3))
         MevrSeams::DepthLayerWanted() ||
#endif
         (vr::settings_file::Int(L"Vfx", L"on", 1, mevr::host::SettingsPath().c_str()) != 0 &&
          (vr::settings_file::Int(L"Vfx", L"dash", 1, mevr::host::SettingsPath().c_str()) != 0 ||
           vr::settings_file::Int(L"Vfx", L"bolt", 1, mevr::host::SettingsPath().c_str()) != 0))) &&
        LeverReady("the depth layer's taps", {{row::kForeground, kForegroundRva}, {row::kFinish, kFinishRva}},
            kLayout.sceneRendererVerified && kLayout.depthTapsVerified)) {
        auto* const foreground = init.ResolveTyped<tForeground>(kForegroundRva);
        auto* const finish = init.ResolveTyped<tFinish>(kFinishRva);
        gDepthTapsHooked = foreground != nullptr && finish != nullptr &&
            hook::Install(init, "foreground pass", foreground, &ForegroundHook, gForegroundOrig) &&
            hook::Install(init, "scene render finish", finish, &FinishHook, gFinishOrig);
        if (gDepthTapsHooked) {
            log::Info("render levers: the depth layer's taps are hooked on {} (the foreground pass and the scene render's finish, "
                      "every eye render; research/80)", kGameName);
        } else {
            log::Warn("render levers: the depth layer's taps failed to hook on {}: no per-eye depth", kGameName);
        }
    }
    // research/125 7j: the frame probe's GPU stages need the other four pass hooks where sharePass stands down. Only with
    // [Performance] gpuStageHooks = 1, read here at attach (a development measurement, never a player's default): with
    // sharePass down they only time their pass (no pass is skipped, no wedge, no recorder to exempt from the scissor).
    bool const stageHooks = !gSharePassReady && haveRender &&
        vr::settings_file::Int(L"Performance", L"gpuStageHooks", 0, mevr::host::SettingsPath().c_str()) != 0 &&
        LeverReady("the GPU stage hooks", {{row::kPrepassViews, kPrepassViewsRva}, {row::kBeforeLights, kBeforeLightsRva},
            {row::kDpgPass, kDpgPassRva}, {row::kDpgLights, kDpgLightsRva}}, kLayout.sceneRendererVerified);
    // research/78 "Effects that write no depth": ME2's hybrid near render starts black, cleared in the base pass's hook. Under
    // [Stereo] alternateFrameWarp (any mode: the menu's Hybrid Stereo takes a restart) and alternateFrameWarpEffects (1, the
    // default), read here at attach like the depth taps above; the renderer asks for the clear only in mode 5.
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    bool const afwOnAtAttach = !gSharePassReady && haveRender &&
        vr::settings_file::Int(L"Stereo", L"alternateFrameWarp", 0, mevr::host::SettingsPath().c_str()) != 0;
    bool const wantInEngineAttach = afwOnAtAttach &&
        vr::settings_file::Int(L"Stereo", L"alternateFrameWarpInEngine", 1, mevr::host::SettingsPath().c_str()) != 0 &&
        LeverReady("AFW in-engine pre-translucency HDR warp",
            {{row::kPrepassViews, kPrepassViewsRva}, {row::kRenderFog, kRenderFogRva},
             {row::kRenderDistortion, kRenderDistortionRva}, {row::kRenderTranslucency, kRenderTranslucencyRva},
             {row::kRenderDpgPostProcess, kRenderDpgPostProcessRva}, {row::kFinishSceneColor, kFinishSceneColorRva},
             {row::kFinishSceneDepth, kFinishSceneDepthRva}, {row::kSceneRenderTargets, kSceneRenderTargetsRva}},
            kLayout.sceneRendererVerified && kLayout.viewRelevanceMapOffset != 0);
    bool const nearClear = afwOnAtAttach &&
        (wantInEngineAttach ||
         vr::settings_file::Int(L"Stereo", L"alternateFrameWarpEffects", 1, mevr::host::SettingsPath().c_str()) != 0) &&
        LeverReady("the hybrid's black near render", {{row::kPrepassViews, kPrepassViewsRva}}, kLayout.sceneRendererVerified);
#else
    bool const nearClear = false;
#endif
    if (stageHooks || nearClear) {
        auto* const prepass = init.ResolveTyped<tPassVoid>(kPrepassViewsRva);
        bool const basePass = prepass != nullptr && hook::Install(init, "RenderUmbraBasePass", prepass, &PrepassHook, gPrepassOrig);
        if (nearClear) {
            log::Info("render levers: the hybrid's near render {} on {} (the base pass hooked; research/78)",
                basePass ? "starts black" : "keeps its stale colour: the base pass's hook failed", kGameName);
        }
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
        if (wantInEngineAttach && basePass) {
            auto* const rFog = init.ResolveTyped<tRenderFog>(kRenderFogRva);
            auto* const rDist = init.ResolveTyped<tRenderDistortion>(kRenderDistortionRva);
            auto* const rTrans = init.ResolveTyped<tRenderTranslucency>(kRenderTranslucencyRva);
            auto* const rDpgPp = init.ResolveTyped<tRenderDpgPostProcess>(kRenderDpgPostProcessRva);
            gInEngineHooksInstalled = rFog != nullptr && rDist != nullptr && rTrans != nullptr && rDpgPp != nullptr &&
                hook::Install(init, "FSceneRenderer::RenderFog", rFog, &RenderFogHook, gRenderFogOrig) &&
                hook::Install(init, "FSceneRenderer::RenderDistortion", rDist, &RenderDistortionHook, gRenderDistortionOrig) &&
                hook::Install(init, "FSceneRenderer::RenderTranslucency", rTrans, &RenderTranslucencyHook, gRenderTranslucencyOrig) &&
                hook::Install(init, "FSceneRenderer::RenderDPGPostProcess", rDpgPp, &RenderDpgPostProcessHook, gRenderDpgPostProcessOrig);
            alternate_eye::inEngineHooksReady.store(gInEngineHooksInstalled, std::memory_order_release);
            log::Info("render levers: AFW in-engine pre-translucency HDR warp {} on {} ([Stereo] alternateFrameWarpInEngine = 1)",
                      gInEngineHooksInstalled ? "hooked" : "failed to hook", kGameName);
        }
#endif
        if (stageHooks) {
            auto* const beforeLights = init.ResolveTyped<tPassVoid>(kBeforeLightsRva);
            auto* const dpgPass = init.ResolveTyped<tDpgPass>(kDpgPassRva);
            auto* const dpgLights = init.ResolveTyped<tDpgLights>(kDpgLightsRva);
            bool const hooked = basePass && beforeLights != nullptr && dpgPass != nullptr && dpgLights != nullptr &&
                hook::Install(init, "before-lights pass", beforeLights, &BeforeLightsHook, gBeforeLightsOrig) &&
                hook::Install(init, "DPG pass", dpgPass, &DpgPassHook, gDpgPassOrig) &&
                hook::Install(init, "DPG lights", dpgLights, &DpgLightsHook, gDpgLightsOrig);
            log::Info("render levers: the GPU stage hooks {} on {} ([Performance] gpuStageHooks = 1; research/125 7j)",
                hooked ? "are installed" : "failed", kGameName);
        }
    }
    static bool registeredCleanup = false;
    if (!registeredCleanup) {
        registeredCleanup = true;
        mevr::d3d11::resources::Register("RenderLevers", [] {
            for (int i = 0; i < kWedgeMarks; ++i) {
                if (gWedgeOurs[i] != nullptr) {
                    gWedgeOurs[i]->Release();
                    gWedgeOurs[i] = nullptr;
                }
                gWedgeState[i] = 0;
            }
            gWedgeMarkCount = 0;
            for (ID3D11Query* q : gWedgeFree) {
                if (q != nullptr) q->Release();
            }
            gWedgeFree.clear();
            gWedgeContext = nullptr;
            gPresentContext = nullptr;
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
            if (gNearSceneColour != nullptr) {
                gNearSceneColour->Release();
                gNearSceneColour = nullptr;
            }
            auto& s = InEngineState();
            s.warp.Shutdown();
            if (s.sceneColorTex != nullptr) {
                s.sceneColorTex->Release();
                s.sceneColorTex = nullptr;
            }
            if (s.sceneDepthTex != nullptr) {
                s.sceneDepthTex->Release();
                s.sceneDepthTex = nullptr;
            }
            s.pass0Ready = false;
#endif
        });
    }
    // Scene captures (research/47). Without these a capture's post-process final overwrites the backbuffer as in the stock
    // engine, and takes an eye. On LE1 the pass hooks already record t_captureRenderer; on LE3 (where sharePass stands down)
    // Capture.Render and Capture.RenderUmbra record t_captureRenderer, unifying what plugin/Le3SceneCapture did (Forks 9).
    if (Verified(kLayout.ownsSceneCaptureHooks) && Verified(kLayout.sceneCaptureVerified)) {
        if (gSharePassReady && LeverReady("the scene captures nested in an eye's render",
                {{row::kCaptureScene, kCaptureSceneRva}, {row::kBeginBackBuffer, kBeginBackBufferRva},
                 {row::kDynamicRhi, kDynamicRhiRva}},
                kLayout.sceneRendererVerified && kLayout.sceneCaptureVerified)) {
            auto* const captureScene = init.ResolveTyped<tCaptureScene>(kCaptureSceneRva);
            auto* const beginBackBuffer = init.ResolveTyped<tBeginBackBuffer>(kBeginBackBufferRva);
            bool const backBufferHooked = beginBackBuffer != nullptr &&
                hook::Install(init, "FSceneRenderTargets::BeginRenderingBackBuffer", beginBackBuffer, &BeginBackBufferHook, gBeginBackBufferOrig);
            bool const captureHooked = captureScene != nullptr && backBufferHooked &&
                hook::Install(init, "scene capture's CaptureScene", captureScene, &CaptureSceneHook, gCaptureSceneOrig);
            if (!captureHooked) {
                log::Warn("render levers: the scene capture hooks failed; a capture with post process would overwrite an eye");
            }
        } else if (!gSharePassReady && kCaptureRenderRva != 0 && kCaptureRenderUmbraRva != 0 &&
                   kCaptureSceneRva != 0 && kBeginBackBufferRva != 0 && kDynamicRhiRva != 0) {
            // Require exact exe::Status::AtRva on all five native contracts (matching former Le3SceneCapture).
            bool exact = true;
            for (std::uintptr_t rva : {kCaptureSceneRva, kCaptureRenderRva, kCaptureRenderUmbraRva, kBeginBackBufferRva, kDynamicRhiRva}) {
                auto const* const result = exe::Find(static_cast<std::uint32_t>(rva));
                if (result == nullptr || result->status != exe::Status::AtRva) {
                    log::Warn("render levers: {} scene capture native contract not exact at 0x{:X}; target fix disabled", kGameName, rva);
                    exact = false;
                    break;
                }
            }
            if (exact) {
                auto* const beginBackBuffer = init.ResolveTyped<tBeginBackBuffer>(kBeginBackBufferRva);
                auto* const captureRender = init.ResolveTyped<tPassVoid>(kCaptureRenderRva);
                auto* const captureRenderUmbra = init.ResolveTyped<tPassVoid>(kCaptureRenderUmbraRva);
                auto* const captureScene = init.ResolveTyped<tCaptureScene>(kCaptureSceneRva);
                // Install CaptureSceneHook last: partial installation stays pass-through only.
                bool const ok = beginBackBuffer != nullptr && captureRender != nullptr &&
                    captureRenderUmbra != nullptr && captureScene != nullptr &&
                    hook::Install(init, "Capture.BeginBackbuffer", beginBackBuffer, &BeginBackBufferHook, gBeginBackBufferOrig) &&
                    hook::Install(init, "Capture.Render", captureRender, &CaptureRenderHook, gCaptureRenderOrig) &&
                    hook::Install(init, "Capture.RenderUmbra", captureRenderUmbra, &CaptureRenderUmbraHook, gCaptureRenderUmbraOrig) &&
                    hook::Install(init, "Capture.Scene", captureScene, &CaptureSceneHook, gCaptureSceneOrig);
                log::Info("render levers: {} scene capture final-target correction {}", kGameName, ok ? "installed" : "unavailable");
            }
        }
    }
    gHooked = haveRender || gCommanderHooked || gQueryDataHooked || gUmbraIssueQueriesHooked || gUmbraReadResultHooked ||
        gBoundShaderStateHooked || gUmbraInstanceVisibleHooked;
    gSceneCounted.store(haveRender, std::memory_order_relaxed);
    if (haveRender && gSharePassReady) {
        log::Info("render levers: hooked the scene render, its deleter{}{}", gCommanderHooked ? ", the Umbra commander" : "",
            gReplayHooked ? " and the light targets (the draw replay's mark)" : "");
    } else {
        log::Info("render levers: on {}: {}{}{}{}{}{}{}; pCoresOnly needs no address", kGameName,
            haveRender ? "the scene render is counted and timed" : "no native lever is hooked yet",
            gCommanderHooked ? ", the Umbra commander" : "", gQueryDataHooked ? ", the query reads" : "",
            gUmbraIssueQueriesHooked ? ", Umbra's query matrix" : "", gUmbraReadResultHooked ? ", Umbra's result reads" : "",
            gBoundShaderStateHooked ? ", the bound shader states" : "", gUmbraInstanceVisibleHooked ? ", Umbra's visible instances" : "");
    }
    return true;
}

void Tick() {
    static std::uint64_t nextReadMs = 0;
    static std::uint64_t nextLogMs = 0;
    static int umbraQueryWait = -1;
    static int pCoresOnly = -1;
    static int sharePass = -1;
    static Snapshot last;
    std::uint64_t const now = GetTickCount64();
    if (now >= nextReadMs) {
        nextReadMs = now + 1000;
        std::wstring const& path = IniPath();
        static std::uint64_t lastSettingsGen = 0;
        static int lastDlssOwn = -1;
        static int lastWired = -1;
        bool curDlssOwn = false;
#if defined(MEVR_STEREO_NGX)
        if (kLayout.ownUmbraAnswersUnderDlss) {
            auto const dlss = mevr::host::depth_layer::SessionDlssStatus();
            curDlssOwn = dlss.mode != 0 && !dlss.failed;
        }
#endif
        bool const curWired = kLayout.queryWaitsOffOnWiredSteamVr && colour::WiredSteamVr();
        std::uint64_t const curGen = !path.empty() ? mevr::vr::settings_file::Generation(std::filesystem::path(path)) : 0;
        bool const refreshSettings = (lastDlssOwn != (curDlssOwn ? 1 : 0)) || (lastWired != (curWired ? 1 : 0)) ||
            curGen != lastSettingsGen || curGen == 0;
        if (refreshSettings) {
        lastDlssOwn = curDlssOwn ? 1 : 0;
        lastWired = curWired ? 1 : 0;
        lastSettingsGen = curGen;
        // An empty value (`sharePass=`) is the default, not 0: GetPrivateProfileInt would read it as 0.
        auto const readInt = [&](wchar_t const* key, int fallback) {
            if (path.empty()) {
                return fallback;
            }
            wchar_t buffer[32]{};
            DWORD const n = mevr::vr::settings_file::String(L"Performance", key, L"", buffer, 32, path.c_str());
            if (n == 0) {
                return fallback;
            }
            wchar_t* end = nullptr;
            long const value = std::wcstol(buffer, &end, 10);
            return end == buffer ? fallback : static_cast<int>(value);
        };
        static int perEye = -1;
        // The default is the game's (RenderLeversTable: ME1 0, the sequels 1, each renderer's own behaviour).
        int const perEyeRead = readInt(L"perEyeViewState", kLayout.perEyeViewStateDefault) != 0 ? 1 : 0;
        if (perEyeRead != perEye) {
            perEye = perEyeRead;
            gPerEyeViewState.store(perEyeRead, std::memory_order_relaxed);
#if defined(MEVR_GAME_LE1)
            log::Info("render levers: {} ([Performance] perEyeViewState = {})",
                perEyeRead != 0 ? "each Stereo 2 eye renders through its own scene view state in gameplay (its own "
                                  "occlusion history: no spin for the other eye's queries)"
                                : "both eyes render through the game's one scene view state (Halcyon's own; per-eye "
                                  "states in cine only)",
                perEyeRead);
#else
            // The sequels' SFR (research/sequel-render-levers.md "Performance research"): with a state per pass the
            // second eye's Umbra results read polls queries that live in the other state's pool (never ready).
            log::Info("render levers: {} ([Performance] perEyeViewState = {}{})",
                perEyeRead != 0 ? "each SFR pass renders through its own scene view state (Halcyon's own: the second "
                                  "eye's Umbra query results are never ready)"
                                : "both SFR passes render through the game's one scene view state (ME1's gameplay: "
                                  "Umbra's queries double-buffer across the eyes; the second eye's engine occlusion "
                                  "reads wait for the first eye's)",
                perEyeRead, perEyeRead == kLayout.perEyeViewStateDefault ? ", this game's default" : "");
#endif
        }
#if defined(MEVR_WITH_HALCYON)
        {
            static int exact = -1;
            int const exactRead = readInt(L"gameplayExactTag", 1) != 0 ? 1 : 0;
            if (exactRead != exact) {
                exact = exactRead;
                gGameplayExactTag.store(exactRead, std::memory_order_relaxed);
                log::Info("render levers: {} ([Performance] gameplayExactTag = {}, research/111)",
                    exactRead != 0 ? "gameplay frames are tagged with the head pose they were drawn with (their pair's own arm)"
                                   : "gameplay frames are tagged with the pose poseTagDelayFrames presents back (Halcyon's dialled "
                                     "delay: a present of head motion off whenever the real depth differs)",
                    exactRead);
            }
        }
#endif
#if defined(MEVR_WITH_HALCYON_LE2)
        {
            static int retry = -1;
            int const retryRead = readInt(L"sfrReplayRetry", kLayout.sfrReplayRetryDefault) != 0 ? 1 : 0;
            if (retryRead != retry) {
                retry = retryRead;
                gSfrReplayRetry.store(retryRead, std::memory_order_relaxed);
                log::Info("render levers: {} ([Performance] sfrReplayRetry = {})",
                    retryRead != 0 ? "a pass 1 Draw that returned in under 100 us is drawn again in the same frame (Halcyon "
                                     "ME2's own [NOOPRETRY]; when it had rendered, the retry is a third scene render)"
                                   : "a pass 1 Draw is never drawn again in the same frame",
                    retryRead);
            }
            static int hold = -1;
            int const holdRead = readInt(L"sfrHoldPair", 0) != 0 ? 1 : 0;
            if (holdRead != hold) {
                hold = holdRead;
                gSfrHoldPair.store(holdRead, std::memory_order_relaxed);
                log::Info("render levers: {} ([Performance] sfrHoldPair = {})",
                    holdRead != 0 ? "a frame the engine rendered nothing in shows the last real stereo pair again (research/108)"
                                  : "a frame the engine rendered nothing in shows the backbuffer in both eyes (Halcyon's [STALEEYE] "
                                    "fallback: the left eye jumps to the right eye's image)",
                    holdRead);
            }
        }
#endif
        static int umbraEyeMatrix = -1;
        int const umbraEyeMatrixRead = readInt(L"umbraEyeMatrix", 1) != 0 ? 1 : 0;
        if (umbraEyeMatrixRead != umbraEyeMatrix) {
            umbraEyeMatrix = umbraEyeMatrixRead;
            gUmbraEyeMatrix.store(umbraEyeMatrixRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] umbraEyeMatrix = {}){}",
                umbraEyeMatrixRead != 0 ? "Umbra's occlusion queries are drawn with the eye's own matrix (the one the "
                                          "depth buffer was drawn with) in the life-size stereo's mode 2"
                                        : "Umbra's occlusion queries are drawn with the view's CPU matrix (the game's "
                                          "own: the symmetric window in mode 2, off the eye's depth buffer)",
                umbraEyeMatrixRead, gUmbraIssueQueriesHooked ? "" : "; not hooked, so no effect");
        }
        // Under DLSS SR, where this game says so, absent keys mean the second eye's own answers and a flush after the first
        // eye (kLayout.ownUmbraAnswersUnderDlss, research/78 "Umbra under DLSS"). DLSS's mode is the launch's.
        constexpr int kUnset = INT_MIN;
        bool dlssOwnAnswers = false;
#if defined(MEVR_STEREO_NGX)
        if (kLayout.ownUmbraAnswersUnderDlss) {
            auto const dlss = mevr::host::depth_layer::SessionDlssStatus();
            dlssOwnAnswers = dlss.mode != 0 && !dlss.failed;
        }
#endif
        char const* const dlssAuto = dlssOwnAnswers ? "auto: DLSS Super Resolution runs, " : "";
        static int umbraShare = -1;
        int const umbraShareKey = readInt(L"umbraShareResults", kUnset);
        int const umbraShareRead = (umbraShareKey == kUnset ? (dlssOwnAnswers ? 0 : kLayout.umbraShareResultsDefault)
                                                            : umbraShareKey) != 0 ? 1 : 0;
        if (umbraShareRead != umbraShare) {
            umbraShare = umbraShareRead;
            gUmbraShareResults.store(umbraShareRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] umbraShareResults = {}{}){}",
                umbraShareRead != 0 ? "the second eye's unready Umbra query results are answered with the first eye's "
                                      "results of the same frame (same occluders, same order)"
                                    : "each eye waits for its own Umbra query results (the game's own)",
                umbraShareKey == kUnset ? dlssAuto : "", umbraShareRead, gUmbraReadResultHooked ? "" : "; not hooked, so no effect");
        }
        static int umbraNeverHide = -1;
        int const neverHideRead = readInt(L"umbraNeverHide", kLayout.umbraNeverHideDefault) != 0 ? 1 : 0;
        if (neverHideRead != umbraNeverHide) {
            umbraNeverHide = neverHideRead;
            gUmbraNeverHide.store(neverHideRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] umbraNeverHide = {}){}",
                neverHideRead != 0 ? "in stereo, an Umbra occlusion answer of hidden is drawn anyway in both eyes (each eye "
                                     "may read the other eye's occlusion: research/102)"
                                   : "Umbra's occlusion answers stand as read (the game's own)",
                neverHideRead, gUmbraReadResultHooked && gQueryDataHooked ? "" : "; not hooked, so no effect");
        }
        static int scissorToEye = -1;
        int const scissorToEyeRead = readInt(L"scissorToEye", kLayout.scissorToEyeDefault) != 0 ? 1 : 0;
        if (scissorToEyeRead != scissorToEye) {
            scissorToEye = scissorToEyeRead;
            gScissorToEye.store(scissorToEyeRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] scissorToEye = {})",
                scissorToEyeRead != 0 ? "the engine's scissor rects (its lights' screen bounds, worked out on the CPU's window) "
                                        "are widened to hold their place in each eye's own image"
                                      : "the engine's scissor rects stand as worked out on the CPU's window (the game's own)",
                scissorToEyeRead);
        }
        static int flushFirstEye = -1;
        int const flushKey = readInt(L"flushFirstEye", kUnset);
        int const flushRead = (flushKey == kUnset ? (dlssOwnAnswers ? 1 : kLayout.flushFirstEyeDefault) : flushKey) != 0 ? 1 : 0;
        if (flushRead != flushFirstEye) {
            flushFirstEye = flushRead;
            gFlushFirstEye.store(flushRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] flushFirstEye = {}{})",
                flushRead != 0 ? "the GPU is flushed right after the first eye's scene render (its work starts before "
                                 "the second eye's Umbra resolve asks for its query results)"
                               : "no flush after the first eye (the game's own: the D3D11 runtime kicks the GPU when "
                                 "it likes)",
                flushKey == kUnset ? dlssAuto : "", flushRead);
        }
        static int keepBss = -1;
        // (A sequel's try build starts the two default-on levers at the game's own, so an A/B begins from a clean 0.)
        int const keepBssRead = readInt(L"keepBoundShaderStates", Verified(kTryBuild) ? 0 : 1) != 0 ? 1 : 0;
        if (keepBssRead != keepBss) {
            keepBss = keepBssRead;
            gKeepBoundShaderStates.store(keepBssRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] keepBoundShaderStates = {}){}",
                keepBssRead != 0 ? "every D3D11 bound shader state the game creates is kept alive (one extra reference), so the "
                                   "cache lookups hit and the input layouts aren't rebuilt per draw"
                                 : "bound shader states live as long as the game's own references (the game's own: dynamic "
                                   "meshes rebuild theirs, and the input layout, every draw)",
                keepBssRead, gBoundShaderStateHooked ? "" : "; not hooked, so no effect");
        }
        static int minScreenTenths = -1;
        int const minScreenRead = readInt(L"minScreenRadiusTenths", readInt(L"minScreenRadiusPx", Verified(kTryBuild) ? 0 : 4) * 10);
        if (minScreenRead != minScreenTenths) {
            minScreenTenths = minScreenRead;
            gMinScreenRadiusTenths.store(minScreenRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] minScreenRadiusPx = {:.1f}){}",
                minScreenRead > 0 ? "Umbra's visible instances smaller than the threshold (sphere radius projected, pixels of "
                                    "a 2160-high eye) are not marked visible: no draws for them"
                                  : "every visible instance is drawn (the game's own); the sizes are only counted",
                static_cast<double>(minScreenRead) / 10.0,
                gAfwInstanceHookOnly ? "; the hook serves AFW foreground filtering only"
                                     : gInstanceLeversOn ? "" : "; not hooked, so no effect");
        }
        static int heldVisibility = -1, heldFloor = -1, heldSharePct = -1;
        int const heldRead = Verified(kLayout.heldVisibilityVerified)
                                 ? std::clamp(readInt(L"heldVisibility", kLayout.heldVisibilityDefault), 0, 2) : 0;
        int const heldFloorRead = std::clamp(readInt(L"heldVisibilityFloor", kHeldRules.newFloor), 0, 100000);
        int const heldShareRead = std::clamp(
            readInt(L"heldVisibilitySharePct", static_cast<int>(kHeldRules.newShare * 100.0f + 0.5f)), 0, 1000);
        if (heldRead != heldVisibility || heldFloorRead != heldFloor || heldShareRead != heldSharePct) {
            heldVisibility = heldRead;
            heldFloor = heldFloorRead;
            heldSharePct = heldShareRead;
            gHeldFloor.store(heldFloorRead, std::memory_order_relaxed);
            gHeldSharePct.store(heldShareRead, std::memory_order_relaxed);
            gHeldVisibility.store(heldRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] heldVisibility = {}{}){}",
                heldRead == 2 ? std::format("each eye render marks visible only the Umbra instances its previous render marked, plus "
                                            "{} new ones or {}% of those (heldVisibilityFloor, heldVisibilitySharePct; an eye "
                                            "render that lost its occlusion is cut back)",
                                            heldFloorRead, heldShareRead)
                : heldRead == 1 ? std::string("each eye render's Umbra instances new to it are counted, none refused (measuring)")
                                : std::string("each eye render marks every instance Umbra reports (the game's own)"),
                heldRead, heldRead == kLayout.heldVisibilityDefault ? ", this game's default" : "",
                !Verified(kLayout.heldVisibilityVerified) ? "; not on this game"
                : gUmbraInstanceVisibleHooked             ? ""
                                                          : "; not hooked, so no effect");
        }
        static int umbraShared = -1;
        int const umbraSharedRead = Verified(kLayout.umbraSharedVerified) ? std::clamp(readInt(L"umbraSharedVisibility", 0), 0, 3) : 0;
        int const clearBits = readInt(L"umbraSecondEyeClearBits", 2);  // the default its description gives (and the dev file's)
        gUmbraSecondEyeClearBits.store(clearBits, std::memory_order_relaxed);
        if (umbraSharedRead != umbraShared) {
            umbraShared = umbraSharedRead;
            gUmbraSharedVisibility.store(umbraSharedRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] umbraSharedVisibility = {}, umbraSecondEyeClearBits = 0x{:X}){}",
                umbraSharedRead == 3 ? "the second eye issues no occluder queries (its pending ones get the first eye's results) and "
                                       "only the first eye's visible primitives pass its visible-instance call"
                : umbraSharedRead == 2 ? "the second eye issues no occluder queries (its pending ones are answered visible: poisons "
                                         "Umbra, attempt 46) and only the first eye's visible primitives pass its visible-instance call"
                : umbraSharedRead == 1 ? "only the first eye's visible primitives pass the second eye's visible-instance call"
                                       : "each eye resolves its own Umbra visibility (the game's own)",
                umbraSharedRead, static_cast<unsigned>(clearBits),
                gAfwInstanceHookOnly ? "; the hook serves AFW foreground filtering only"
                                     : gInstanceLeversOn ? "" : "; not hooked, so no effect");
        }
        static int perEyeOcclusion = -1;
        int const perEyeOcclusionRead = Verified(kLayout.occlusionHistoryVerified) && readInt(L"perEyeOcclusion", 0) != 0 ? 1 : 0;
        if (perEyeOcclusionRead != perEyeOcclusion) {
            perEyeOcclusion = perEyeOcclusionRead;
            gPerEyeOcclusion.store(perEyeOcclusionRead, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] perEyeOcclusion = {})",
                perEyeOcclusionRead != 0 ? "a frame's second scene render keeps its own per-primitive occlusion history "
                                           "(swapped into the shared view state around it: it reads its own previous "
                                           "frame's queries instead of spinning for the first eye's)"
                                         : "both scene renders share the view state's one occlusion history (the game's "
                                           "own: the second eye waits for the first eye's queries)",
                perEyeOcclusionRead);
        }
        // Absent keys: the game's defaults, or 0 on a headset in SteamVR's own direct mode where this game says so
        // (kLayout.queryWaitsOffOnWiredSteamVr, research/125 section 7c). The headset is known once the session started.
        constexpr int kAbsent = INT_MIN;
        bool const wiredSteamVr = kLayout.queryWaitsOffOnWiredSteamVr && colour::WiredSteamVr();
        char const* const waitsAuto = wiredSteamVr ? "auto: a wired SteamVR headset" : "";
        static int ue3QueryWait = -1;
        int const ue3Read = readInt(L"ue3QueryWait", kAbsent);
        int const ue3Wait = (ue3Read == kAbsent ? (wiredSteamVr ? 0 : kLayout.ue3QueryWaitDefault) : ue3Read) != 0 ? 1 : 0;
        if (ue3Wait != ue3QueryWait) {
            ue3QueryWait = ue3Wait;
            gUe3QueryWait.store(ue3Wait, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] ue3QueryWait = {}{}{}){}",
                ue3Wait != 0 ? "the engine's occlusion reads wait for the GPU as the game does (a frame's second render "
                               "spins for the first eye's queries)"
                             : "a frame's second scene render never waits for an occlusion query result (an unready one "
                               "counts as visible)",
                ue3Read == kAbsent ? waitsAuto : "", ue3Read == kAbsent && wiredSteamVr ? ", " : "",
                ue3Wait, gQueryDataHooked ? "" : "; not hooked, so no effect");
        }
        int const umbraRead = readInt(L"umbraQueryWait", kAbsent);
        int const queryWait = (umbraRead == kAbsent ? (wiredSteamVr ? 0 : kLayout.umbraQueryWaitDefault) : umbraRead) != 0 ? 1 : 0;
        int const pCores = readInt(L"pCoresOnly", 0) != 0 ? 1 : 0;
        if (queryWait != umbraQueryWait) {
            umbraQueryWait = queryWait;
            gUmbraQueryWait.store(queryWait, std::memory_order_relaxed);
            log::Info("render levers: {} ([Performance] umbraQueryWait = {}{}{}){}",
                queryWait != 0 ? "the Umbra resolve waits for occlusion query results as the game does (up to 10 ms after its "
                                 "start by a float stamp of 2 s precision: anything up to a second)"
                               : "the Umbra resolve never waits for a query result (an unready one counts as visible)",
                umbraRead == kAbsent ? waitsAuto : "", umbraRead == kAbsent && wiredSteamVr ? ", " : "",
                queryWait, gCommanderHooked ? "" : "; not hooked, so no effect");
        }
        if (pCores != pCoresOnly) {
            pCoresOnly = pCores;
            gPCoresOnly.store(pCores, std::memory_order_relaxed);
            ApplyAffinity(pCores != 0);
        }
        draw_replay::SetInversePair(readInt(L"replayInverse", 1) != 0);
        draw_replay::SetScreenMatrices(readInt(L"replayScreenMatrices", 1) != 0);
        {
            int const scissorRaw = readInt(L"eyeScissor", 0);
            int const scissor = scissorRaw < 0 ? 0 : (scissorRaw > 3 ? 3 : scissorRaw);
            if (gEyeScissor.exchange(scissor, std::memory_order_relaxed) != scissor) {
                log::Info("render levers: {} ([Performance] eyeScissor = {})",
                    scissor != 0 ? "each eye's scene draws are scissored to the columns and rows it shows of the window (the occlusion queries see the whole window)"
                                 : "each eye renders its whole window", scissor);
            }
        }
        {
            int const window = readInt(L"oneDrawWindow", 0) != 0 ? 1 : 0;  // 0 by default since 2026-11-07 (research/37)
            if (gOneDrawWindow.exchange(window, std::memory_order_relaxed) != window) {
                log::Info("render levers: one Draw a frame renders both eyes on {} ([Performance] oneDrawWindow = {})",
                    window != 0 ? "the symmetric window" : "each eye's own frustum (the other eye's outer wedge: otherEyeWedge)", window);
            }
        }
        {
            // research/37 "The other eye's wedge": 1 by default since 2026-12-01 (players' reports of late objects at the
            // right eye's edge when turning right).
            // 2 (research/111 "The wedge without its cost"): the second eye's replay tests those boxes against its own depth;
            // the default since 2026-12-04 (the owner's yes: back to 1 if it turns out too aggressive).
            int const asked = readInt(L"otherEyeWedge", 2);
            int const wedge = asked <= 0 ? 0 : (asked >= 2 ? 2 : 1);
            if (gOtherEyeWedge.exchange(wedge, std::memory_order_relaxed) != wedge || !gWedgeLogged) {
                gWedgeLogged = true;
                log::Info("render levers: {} ([Performance] otherEyeWedge = {}){}",
                    wedge == 2 ? "with one Draw a frame on each eye's own frustum, an occlusion box only the other eye's outer wedge "
                                 "holds is tested by the second eye's replay against its own depth (visible until its result is in)"
                    : wedge != 0 ? "with one Draw a frame on each eye's own frustum, an occlusion box only the other eye's outer wedge "
                                 "holds counts as visible (the first eye's depth can't test it)"
                               : "occlusion boxes outside the rendered eye's frustum read as the GPU says (hidden: objects only in "
                                 "the other eye's outer wedge stay occluded)",
                    wedge, gWedgeHooked ? "" : "; not hooked, so no effect");
            }
        }
        {
            // research/118, stage 2: the recording leaves out the state sets that only repeat its own. 1 by default since
            // 2026-12-06 (the owner, after the picture check and the timing in research/118 "Results: stage 2").
            static int elideLogged = -1;
            int const elide = readInt(L"replayElide", 1) != 0 ? 1 : 0;
            draw_replay::SetElide(elide != 0);
            if (elide != elideLogged) {
                elideLogged = elide;
                log::Info("render levers: the draw replay's recording {} ([Performance] replayElide = {})",
                    elide != 0 ? "leaves out every state set that repeats what it already set since the tail mark (research/118 stage 2)"
                               : "keeps every state set", elide);
            }
        }
        // Default 5 since 2026-11-05 (the owner: the dev settings are the defaults): one Draw a frame, the second eye
        // synthesised from the first's recorded render, with the health check falling back to Halcyon's second Draw.
        // On a game whose table or renderer doesn't have the lever yet (Install's stand-down line) it stays 0, whatever
        // the file says: every scene render does its own visibility.
        int const shareRaw = gSharePassReady ? readInt(L"sharePass", 5) : 0;
        int const share = shareRaw < 0 ? 0 : (shareRaw > 5 ? 5 : shareRaw);
        if (share != sharePass) {
            sharePass = share;
            gSharePass.store(share, std::memory_order_relaxed);
            gOneDrawWanted.store(share == 5 && gReplayHooked, std::memory_order_relaxed);
            bool const faulted = gOneDrawFaulted.load(std::memory_order_relaxed);
            gOneDrawFallback.store(share == 5 && faulted, std::memory_order_relaxed);
            seam::g_oneDrawStereo.store(share == 5 && gReplayHooked && !faulted,
                std::memory_order_relaxed);   // a faulted session keeps Halcyon's second Draw
            log::Info("render levers: {} ([Performance] sharePass = {}){}",
                share == 2 ? "a frame's second scene render replays the first one's draw calls on its renderer (no second "
                             "visibility, no second engine pass; research/32 lever 4)"
                : share == 1 ? "a frame's second scene render runs on the first one's renderer (no second visibility)"
                : share == 5 ? "one FViewportClient::Draw a frame: the second eye is the first render's recorded calls replayed with the view pass 1 would have had (research/37)"
                : share == 3 ? "the second render keeps its Umbra resolve, its passes are the first eye's recorded calls replayed (research/37)"
                             : "every scene render does its own visibility (the game's own)",
                share, !gSharePassReady ? "; sharePass stands down on this game, whatever the file asks"
                    : !gShareHooked ? "; not hooked, so no effect" : (share == 2 && !gReplayHooked) ? "; its mark isn't hooked, so it runs as 1" : "");
        }
        }
    }
    if (gHooked && now >= nextLogMs) {
        Snapshot const current = Take();
        if (nextLogMs != 0) {
            LogStats(current, last);
        }
        last = current;
        // The players' build every 60 s (the statistics' formatting and flushed write were a 10 s suspect for a Virtual Desktop
        // player's judder, 2026-11-07); development builds every 10 s.
        nextLogMs = now + (dev_channels::kDevelopmentBuild ? 10000 : 60000);
    }
}

void OnPresentEnd(ID3D11DeviceContext* context) {
    if (context != nullptr) {
        gPresentContext = context;   // render thread: the game's immediate context, for flushFirstEye without the recorder
    }
    // Keep the full second Draw scheduled through the probe frame itself.
    if (gOneDrawMatches >= gOneDrawResumeAfter && gOneDrawFallback.load(std::memory_order_relaxed) &&
        gOneDrawWanted.load(std::memory_order_relaxed) && !gOneDrawFaulted.load(std::memory_order_relaxed)) {
        gOneDrawMatches = 0;
        gOneDrawFallback.store(false, std::memory_order_relaxed);
        seam::g_oneDrawStereo.store(true, std::memory_order_relaxed);
        gOneDrawRearms.fetch_add(1, std::memory_order_relaxed);
        log::Info("render levers: one Draw: {} matching views and a replayable tail; one Draw a frame resumes", gOneDrawResumeAfter);
    }
    int const renders = gRenderIndex.exchange(0, std::memory_order_relaxed);
    gRendersLastFrame.store(renders, std::memory_order_relaxed);
    {
        // The world-drawn clock (WorldDrawn, the test loop's status, tools/game-watch.ps1): a loading screen or a hung
        // load presents frames with no scene render in them.
        std::uint64_t const nowMs = GetTickCount64();
        gLastPresentMs.store(nowMs, std::memory_order_relaxed);
        if (renders > 0) {
            gLastSceneRenderMs.store(nowMs, std::memory_order_relaxed);
        }
    }
    if (gEyeSeenThisFrame) {
        gFramesWithoutEye = 0;
    } else if (gStereoRenderThisFrame && gEyeTargetStable >= kEyeTargetStable && ++gFramesWithoutEye >= 30) {
        log::Info("render levers: no scene render into the eye renders' target for 30 frames: relearning it");
        gEyeTarget = RenderTargetInfo{};
        gEyeTargetStable = 0;
        gFramesWithoutEye = 0;
    }
    gEyeSeenThisFrame = false;
    gStereoRenderThisFrame = false;
    Add(gCounters.frames, 1);
    Add(gCounters.rendersPerFrame[renders < kSlots ? renders : kSlots], 1);
    ReleaseKept();  // a kept renderer never pairs across frames
    if (gReplayHooked && context != nullptr && !draw_replay::Attached() &&
        (gSharePass.load(std::memory_order_relaxed) == 2 || gSharePass.load(std::memory_order_relaxed) == 3 ||
         gSharePass.load(std::memory_order_relaxed) == 5 || draw_replay::DiffPending())) {
        if (draw_replay::Attach(context, gHookInit)) {  // once wanted; the hooks then stay
            gAttachFailures.store(0, std::memory_order_relaxed);
            draw_replay::SetViewLayout({CapturedOffset(0x1D0), CapturedOffset(0x210), CapturedOffset(0x250)});
        } else if (draw_replay::DiffPending() && gAttachFailures.fetch_add(1, std::memory_order_relaxed) + 1 >= 300) {
            // About 3 s of Presents without the recorder: the request can't be served; drop it rather than keep it
            // armed for the rest of the session (the reason is in the 'draw replay:' line above).
            std::string const tag = draw_replay::TakeDiffTag();
            gAttachFailures.store(0, std::memory_order_relaxed);
            log::Warn("eye diff '{}': dropped, the draw recorder couldn't attach to the context", tag);
        }
    }
    draw_replay::OnPresentEnd();
}

bool OneDrawWindow() {
    return gOneDrawWindow.load(std::memory_order_relaxed) != 0;
}

WorldDrawnClock WorldDrawn() {
    WorldDrawnClock c;
    c.counted = gSceneCounted.load(std::memory_order_relaxed);
    std::uint64_t const nowMs = GetTickCount64();
    std::uint64_t const present = gLastPresentMs.load(std::memory_order_relaxed);
    std::uint64_t const scene = gLastSceneRenderMs.load(std::memory_order_relaxed);
    c.msSincePresent = present == 0 ? -1 : static_cast<std::int64_t>(nowMs - present);
    c.msSinceScene = !c.counted || scene == 0 ? -1 : static_cast<std::int64_t>(nowMs - scene);
    return c;
}

bool SecondEyeIsReplay() {
    int const share = gSharePass.load(std::memory_order_relaxed);
    return gSharePassReady && (share == 2 || share == 3 || share == 5);
}

void SetEyeRenderTap(EyeRenderTap tap) {
    gEyeRenderTap.store(tap, std::memory_order_relaxed);
}

void SetRenderDepthTap(RenderDepthTap tap) {
    gRenderDepthTap.store(tap, std::memory_order_relaxed);
}

bool ReadRenderMotionView(void* renderer, vr::motion_capture::View& out) noexcept {
    __try {
        auto* const base = static_cast<std::uint8_t*>(renderer);
        auto* const view = Field<std::uint8_t*>(base, kRendererViews);
        if (view == nullptr || Field<int>(base, kRendererViews + 8) != 1) {
            return false;
        }
        std::memcpy(out.tvp.data(), view + kViewTranslatedViewProj, sizeof(out.tvp));
        std::memcpy(out.preViewTranslation.data(), view + kViewPreViewTranslation, sizeof(out.preViewTranslation));
        for (float value : out.tvp) {
            if (!std::isfinite(value)) return false;
        }
        for (float value : out.preViewTranslation) {
            if (!std::isfinite(value)) return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool DepthTapsHooked() {
    return gDepthTapsHooked;
}

bool CurrentEyeRender(int* renderIndex) {
    if (renderIndex != nullptr) {
        *renderIndex = t_renderIndex;
    }
    return t_eyeRenderer != nullptr && t_renderIndex >= 0 && t_captureDepth == 0;
}

std::uint64_t TakeDepthTapsOtherRenderer() {
    return gDepthTapsOtherRenderer.exchange(0, std::memory_order_relaxed);
}

void ProbeCounters(std::array<std::uint32_t, vr::frame_probe::kOcclusionCounterCount>& out) noexcept {
    for (int c = 0; c < vr::frame_probe::kOcclusionCounterCount; ++c) {
        out[c] = gProbeCounters[c].load(std::memory_order_relaxed);
    }
}

bool PerEyeViewState() {
    return gPerEyeViewState.load(std::memory_order_relaxed) != 0;
}

#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
// MevrSeams::EyeScissorRects (render thread, the renderer's RSSetScissorRects hook): see the lever's comment above.
bool WidenEyeScissor(float vpX, float vpY, float vpW, float vpH, unsigned count, long* rects) {
    gScissorCalls.fetch_add(1, std::memory_order_relaxed);
    if (rects == nullptr || count == 0 || gScissorToEye.load(std::memory_order_relaxed) == 0) {
        return false;
    }
    int const pass = t_renderIndex;
    if (t_eyeRenderer == nullptr || pass < 0 || pass > 1 || t_captureDepth != 0) {
        return false;   // not an eye's scene render (a capture, a third render, our own or the HUD's draws)
    }
    gScissorSeen.fetch_add(count, std::memory_order_relaxed);
    float tanVals[4] = {};
    float cpuTanH = 0.0f, cpuTanV = 0.0f;
    if (!MevrMetricView::g_written[pass].Read(tanVals, cpuTanH, cpuTanV)) {
        gScissorNoFrustum.fetch_add(count, std::memory_order_relaxed);
        return false;   // this pass renders on the CPU's own window: the engine's rects are right
    }
    // The frame the rects are in is the eye's image (the render's target), not the viewport bound at the call: ME3 sets
    // a light's rect while the shadow map it has just drawn (a 1024 x 1024 viewport) is still bound, and the rects there
    // differ by the eyes' parallax, as screen bounds do (2026-11-30: 10 of 18 rects a frame in Shepard's cabin).
    if (t_eyeTargetW > 0.0f && t_eyeTargetH > 0.0f) {
        if (std::abs(vpW - t_eyeTargetW) > 1.5f || std::abs(vpH - t_eyeTargetH) > 1.5f) {
            gScissorOtherViewport.fetch_add(count, std::memory_order_relaxed);
        }
        vpX = 0.0f;
        vpY = 0.0f;
        vpW = t_eyeTargetW;
        vpH = t_eyeTargetH;
    }
    vr::window_rect::Frustum const eye{tanVals[0], tanVals[1], tanVals[2], tanVals[3]};
    bool changed = false;
    for (unsigned i = 0; i < count; ++i) {
        long* const r = rects + static_cast<std::size_t>(i) * 4;
        vr::window_rect::Rect const in{r[0], r[1], r[2], r[3]};
        vr::window_rect::Rect const out = vr::window_rect::Widen(in, vpX, vpY, vpW, vpH, cpuTanH, cpuTanV, eye);
        if (out.left != in.left || out.top != in.top || out.right != in.right || out.bottom != in.bottom) {
            if (!gScissorLogged.exchange(true, std::memory_order_relaxed)) {
                log::Info("render levers: scissorToEye: pass {} rect {},{}..{},{} of a {:.0f}x{:.0f} viewport widened to {},{}..{},{} "
                          "(the CPU window +-{:.3f} x +-{:.3f}, the eye's tangents L {:.3f} R {:.3f} U {:.3f} D {:.3f})",
                    pass, in.left, in.top, in.right, in.bottom, vpW, vpH, out.left, out.top, out.right, out.bottom, cpuTanH, cpuTanV,
                    eye.tanL, eye.tanR, eye.tanU, eye.tanD);
            }
            r[0] = out.left;
            r[1] = out.top;
            r[2] = out.right;
            r[3] = out.bottom;
            changed = true;
            gScissorWidened.fetch_add(1, std::memory_order_relaxed);
        }
    }
    return changed;
}
#endif

} // namespace mevr::host::render_levers

#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
// The seams the sequels' renderers ask (src/halcyon/MevrSeams.h; LE1's tree asks MELEVR::MevrBridge::PerEyeViewState).
namespace MevrSeams {
bool PerEyeViewState() noexcept {
    return mevr::host::render_levers::PerEyeViewState();
}
bool EyeScissorRects(float vpX, float vpY, float vpW, float vpH, unsigned count, long* rects) noexcept {
    return mevr::host::render_levers::WidenEyeScissor(vpX, vpY, vpW, vpH, count, rects);
}
} // namespace MevrSeams
#endif
#if defined(MEVR_WITH_HALCYON_LE2)
// ME2's own seam (src/halcyon/le2/mevr_bridge.h): DrawDetour's same-frame retry of pass 1.
namespace ME2VR::MevrBridge {
bool SfrReplayRetry() noexcept {
    return mevr::host::render_levers::gSfrReplayRetry.load(std::memory_order_relaxed) != 0;
}
// research/108: the SFR submit's hold of the last real pair through a burst the engine rendered nothing in.
bool SfrHoldPair() noexcept {
    return mevr::host::render_levers::gSfrHoldPair.load(std::memory_order_relaxed) != 0;
}
} // namespace ME2VR::MevrBridge
#endif
#if defined(MEVR_WITH_HALCYON)
namespace MELEVR::MevrBridge {
// research/111: xr_session.cpp's gameplay pose tag, the pair's own arm or the dialled delay.
bool GameplayExactTag() noexcept {
    return mevr::host::render_levers::gGameplayExactTag.load(std::memory_order_relaxed) != 0;
}
} // namespace MELEVR::MevrBridge
#endif

namespace mevr::host::render_levers {

std::string SettingsJson() {
    return std::format("{{\"umbraQueryWait\": {}, \"ue3QueryWait\": {}, \"perEyeViewState\": {}, \"perEyeOcclusion\": {}, \"umbraEyeMatrix\": {}, \"flushFirstEye\": {}, \"umbraShareResults\": {}, \"umbraNeverHide\": {}, \"otherEyeWedge\": {}, \"keepBoundShaderStates\": {}, \"minScreenRadiusPx\": {}, \"umbraSharedVisibility\": {}, \"pCoresOnly\": {}, \"sharePass\": {}, \"shareFailed\": {}, \"replayFailed\": {}, "
        "\"heldVisibility\": {}, \"drawReplay\": {}, \"motionBlurGuard\": {}, \"hooked\": {}}}",
        gUmbraQueryWait.load(std::memory_order_relaxed), gUe3QueryWait.load(std::memory_order_relaxed),
        gPerEyeViewState.load(std::memory_order_relaxed), gPerEyeOcclusion.load(std::memory_order_relaxed),
        gUmbraEyeMatrix.load(std::memory_order_relaxed), gFlushFirstEye.load(std::memory_order_relaxed), gUmbraShareResults.load(std::memory_order_relaxed), gUmbraNeverHide.load(std::memory_order_relaxed), gWedgeHooked ? gOtherEyeWedge.load(std::memory_order_relaxed) : 0, gKeepBoundShaderStates.load(std::memory_order_relaxed), gMinScreenRadiusTenths.load(std::memory_order_relaxed) / 10.0, gUmbraSharedVisibility.load(std::memory_order_relaxed), gPCoresOnly.load(std::memory_order_relaxed),
        gSharePass.load(std::memory_order_relaxed), gShareFailed.load(std::memory_order_relaxed) ? "true" : "false",
        gReplayFailed.load(std::memory_order_relaxed) ? "true" : "false",
        gUmbraInstanceVisibleHooked ? gHeldVisibility.load(std::memory_order_relaxed) : 0, draw_replay::StatsJson(),
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE3)
        motion_blur_guard::StatsJson(),
#else
        "null",  // LE2's host has no motion-blur guard (the parity ledger's R10)
#endif
        gHooked ? "true" : "false");
}

} // namespace mevr::host::render_levers
