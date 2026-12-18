// SPDX-License-Identifier: MIT
#include "plugin/DrawReplay.hpp"

#include "core/Hook.hpp"
#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "core/d3d11/ShaderReflect.hpp"
#include "core/vr/ReplayStateShadow.hpp"
#include "core/vr/ScreenMatrix.hpp"

#include <d3d11.h>
#include <d3d11_1.h>
#include <Windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <intrin.h>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mevr::host::draw_replay {
namespace {

namespace fs = std::filesystem;

// ID3D11DeviceContext's vtable, in d3d11.h's order (checked against the SDK header; Halcyon's d3d_capture uses the
// same numbers for the entries it hooks).
enum Slot : unsigned {
    kVSSetConstantBuffers = 7, kPSSetShaderResources = 8, kPSSetShader = 9, kPSSetSamplers = 10, kVSSetShader = 11,
    kDrawIndexed = 12, kDraw = 13, kMap = 14, kUnmap = 15, kPSSetConstantBuffers = 16, kIASetInputLayout = 17,
    kIASetVertexBuffers = 18, kIASetIndexBuffer = 19, kDrawIndexedInstanced = 20, kDrawInstanced = 21,
    kGSSetConstantBuffers = 22, kGSSetShader = 23, kIASetPrimitiveTopology = 24, kVSSetShaderResources = 25,
    kVSSetSamplers = 26, kBegin = 27, kEnd = 28, kSetPredication = 30, kGSSetShaderResources = 31,
    kGSSetSamplers = 32, kOMSetRenderTargets = 33, kOMSetRenderTargetsAndUnorderedAccessViews = 34,
    kOMSetBlendState = 35, kOMSetDepthStencilState = 36, kSOSetTargets = 37, kDrawAuto = 38,
    kDrawIndexedInstancedIndirect = 39, kDrawInstancedIndirect = 40, kDispatch = 41, kDispatchIndirect = 42,
    kRSSetState = 43, kRSSetViewports = 44, kRSSetScissorRects = 45, kCopySubresourceRegion = 46, kCopyResource = 47,
    kUpdateSubresource = 48, kCopyStructureCount = 49, kClearRenderTargetView = 50, kClearUnorderedAccessViewUint = 51,
    kClearUnorderedAccessViewFloat = 52, kClearDepthStencilView = 53, kGenerateMips = 54, kSetResourceMinLOD = 55,
    kResolveSubresource = 57, kExecuteCommandList = 58, kHSSetShaderResources = 59, kHSSetShader = 60,
    kHSSetSamplers = 61, kHSSetConstantBuffers = 62, kDSSetShaderResources = 63, kDSSetShader = 64,
    kDSSetSamplers = 65, kDSSetConstantBuffers = 66, kCSSetShaderResources = 67, kCSSetUnorderedAccessViews = 68,
    kCSSetShader = 69, kCSSetSamplers = 70, kCSSetConstantBuffers = 71,
    kSlots = 72
};

enum Stage : std::uint8_t { VS, PS, GS, HS, DS, CS, kStages };
char const* const kStageNames[kStages] = {"VS", "PS", "GS", "HS", "DS", "CS"};

enum class Op : std::uint8_t {
    SetConstantBuffers, SetShaderResources, SetSamplers, SetShader,  // the stage in the header
    IASetInputLayout, IASetVertexBuffers, IASetIndexBuffer, IASetPrimitiveTopology,
    DrawIndexed, Draw, DrawIndexedInstanced, DrawInstanced, DrawAuto,
    Map, Unmap, UpdateSubresource,
    RSSetState, RSSetViewports, RSSetScissorRects,
    OMSetRenderTargets, OMSetBlendState, OMSetDepthStencilState,
    ClearRenderTargetView, ClearDepthStencilView,
    CopyResource, CopySubresourceRegion, ResolveSubresource, GenerateMips,
    Begin, End, SetPredication,
    CSSetUnorderedAccessViews,
    Dispatch,                   // research/37, experiment 6: a few frames a second carry one in the tail
    Unsupported,  // the slot in `n`: the tail can't be replayed
    ScissorExempt,              // the shown-columns scissor off (n = 1) or on again (n = 0) around the occlusion queries
    ClearUnorderedAccessViewUint, DispatchIndirect,  // research/61: the game's compute FXAA pass
    kCount
};
char const* const kOpNames[] = {"SetConstantBuffers", "SetShaderResources", "SetSamplers", "SetShader",
    "IASetInputLayout", "IASetVertexBuffers", "IASetIndexBuffer", "IASetPrimitiveTopology", "DrawIndexed", "Draw",
    "DrawIndexedInstanced", "DrawInstanced", "DrawAuto", "Map", "Unmap", "UpdateSubresource", "RSSetState",
    "RSSetViewports", "RSSetScissorRects", "OMSetRenderTargets", "OMSetBlendState", "OMSetDepthStencilState",
    "ClearRenderTargetView", "ClearDepthStencilView", "CopyResource", "CopySubresourceRegion", "ResolveSubresource",
    "GenerateMips", "Begin", "End", "SetPredication", "CSSetUnorderedAccessViews", "Dispatch", "Unsupported",
    "ScissorExempt", "ClearUnorderedAccessViewUint", "DispatchIndirect"};
static_assert(sizeof(kOpNames) / sizeof(kOpNames[0]) == static_cast<std::size_t>(Op::kCount));

#pragma pack(push, 1)
struct Header {
    Op op;
    std::uint8_t stage;
    std::uint16_t n;     // a count (pointers, viewports...) or the slot of an unsupported call
    std::uint32_t size;  // bytes that follow
};
struct Pointers {  // Set{ConstantBuffers, ShaderResources, Samplers}, OMSetRenderTargets (n targets + the DSV)
    std::uint32_t start;
    void* ptrs[1];
};
struct VertexBuffers {
    std::uint32_t start, count;
    // then void* buffers[count], UINT strides[count], UINT offsets[count]
};
struct IndexBuffer {
    void* buffer;
    std::uint32_t format, offset;
};
struct DrawIndexedArgs {
    std::uint32_t indexCount, startIndex;
    std::int32_t baseVertex;
};
struct DrawArgs {
    std::uint32_t vertexCount, start;
};
struct DrawIndexedInstancedArgs {
    std::uint32_t indexCountPerInstance, instanceCount, startIndex;
    std::int32_t baseVertex;
    std::uint32_t startInstance;
};
struct DrawInstancedArgs {
    std::uint32_t vertexCountPerInstance, instanceCount, startVertex, startInstance;
};
struct MapArgs {
    void* resource;
    std::uint32_t subresource, type, flags;
};
struct UnmapArgs {
    void* resource;
    std::uint32_t subresource, mapType, kind, dataSize;  // kind: 1 constant buffer, 0 other; dataSize bytes follow (0: none)
};
struct UpdateArgs {
    void* resource;
    std::uint32_t subresource, hasBox;
    D3D11_BOX box;
    std::uint32_t rowPitch, depthPitch;
    std::uint32_t kind;  // 1 constant buffer, 0 other buffer, 2 not a buffer (no data: skipped by the replay)
    std::uint32_t dataSize;  // bytes that follow
};
struct BlendArgs {
    void* state;
    float factor[4];
    std::uint32_t mask;
};
struct DepthStencilArgs {
    void* state;
    std::uint32_t reference;
};
struct ClearTargetArgs {
    void* view;
    float colour[4];
};
struct ClearDepthArgs {
    void* view;
    std::uint32_t flags;
    float depth;
    std::uint8_t stencil;
};
struct CopyArgs {
    void* dst;
    void* src;
};
struct CopyRegionArgs {
    void* dst;
    std::uint32_t dstSub, x, y, z;
    void* src;
    std::uint32_t srcSub, hasBox;
    D3D11_BOX box;
};
struct ResolveArgs {
    void* dst;
    std::uint32_t dstSub;
    void* src;
    std::uint32_t srcSub, format;
};
struct PredicationArgs {
    void* predicate;
    std::uint32_t value;
};
struct DispatchArgs {
    std::uint32_t x, y, z;
};
struct ClearUintArgs {
    void* view;
    UINT values[4];
};
struct DispatchIndirectArgs {
    void* buffer;
    UINT offset;
};
struct UavArgs {
    UINT start, hasViews, hasCounts;
    // then void* views[header.n], and UINT initialCounts[header.n] when hasCounts
};
#pragma pack(pop)

constexpr std::size_t kMaxRecordedUpdate = 1u << 20;  // a buffer update larger than this isn't copied (the tail then isn't replayable)
constexpr std::size_t kMaxRecordedMap = 64u << 10;    // a mapped buffer up to this size is copied whole at Unmap
// The substitution looks only at constant updates up to this size: the per-view matrices live in a 96 or 128-byte
// buffer (the eye diff's tail scan, research/37 experiment 8: 96 B +48), and the per-draw 1-4 KB buffers carry only
// the view origin and pre-view translation, whose first-eye values the replay may keep (lighting 6 cm off, the
// geometry right). Scanning every chunk of the 5-7 MB a frame cost more than the re-issue (experiment 9).
constexpr std::size_t kSubstituteMaxBytes = 512;

// The recording's bytes: a buffer that grows without zeroing (std::vector::resize value-initialised the 5-6 MB a
// frame the recording appends: research/37, experiment 8).
struct Bytes {
    std::uint8_t* p = nullptr;
    std::size_t n = 0, cap = 0;
    Bytes() = default;
    Bytes(Bytes const&) = delete;
    Bytes& operator=(Bytes const&) = delete;
    ~Bytes() { std::free(p); }
    std::uint8_t* data() { return p; }
    std::uint8_t const* data() const { return p; }
    std::size_t size() const { return n; }
    std::size_t capacity() const { return cap; }
    void clear() { n = 0; }
    void reserve(std::size_t c) {
        if (c > cap) {
            auto* const q = static_cast<std::uint8_t*>(std::realloc(p, c));
            if (q == nullptr) {
                throw std::bad_alloc();
            }
            p = q;
            cap = c;
        }
    }
    void resize(std::size_t m) {
        if (m > cap) {
            reserve(std::max(m, cap * 2));
        }
        n = m;
    }
    void Free() {
        std::free(p);
        p = nullptr;
        n = cap = 0;
    }
};

struct Stream {
    Bytes bytes;
    std::size_t tail = SIZE_MAX;  // byte offset of the first entry the replay re-issues
    unsigned entries = 0, tailEntries = 0, draws = 0, updates = 0, textureUpdates = 0, mapsCopied = 0, mapsSkipped = 0;
    unsigned unsupported = 0, unsupportedSlot = 0, bigUpdates = 0;
    unsigned bigDiscardsInTail = 0;   // large dynamic buffers discarded after the tail mark (a ring that wrapped mid-tail)
    unsigned bigDiscardsUnshadowed = 0;   // of those, without a shadow copy: the tail isn't replayable
    unsigned elided = 0;                  // research/118 stage 2: state sets left out of the recording (repeats)
    static constexpr unsigned kMaxTrackedDsvs = 32;
    ClearDepthArgs armedDepthClears[kMaxTrackedDsvs]{}; // depth clears between BeginRecording and MarkTail
    unsigned armedDepthClearCount = 0;
    void* tailDsvs[kMaxTrackedDsvs]{};                  // distinct non-null DSVs bound inside the recorded tail
    unsigned tailDsvCount = 0;
    void* tailClearedDsvs[kMaxTrackedDsvs]{};           // distinct non-null DSVs depth-cleared inside the recorded tail
    unsigned tailClearedDsvCount = 0;

    void NoteArmedDepthClear(ID3D11DepthStencilView* view, UINT flags, FLOAT depth, UINT8 stencil) {
        if (view == nullptr || (flags & D3D11_CLEAR_DEPTH) == 0) return;
        for (unsigned i = 0; i < armedDepthClearCount; ++i) {
            if (armedDepthClears[i].view == view) {
                armedDepthClears[i] = {view, flags, depth, stencil};
                return;
            }
        }
        if (armedDepthClearCount < kMaxTrackedDsvs) {
            armedDepthClears[armedDepthClearCount++] = {view, flags, depth, stencil};
        }
    }
    void NoteTailDsv(ID3D11DepthStencilView* view) {
        if (view == nullptr || tail == SIZE_MAX) return;
        for (unsigned i = 0; i < tailDsvCount; ++i) {
            if (tailDsvs[i] == view) return;
        }
        if (tailDsvCount < kMaxTrackedDsvs) {
            tailDsvs[tailDsvCount++] = view;
        }
    }
    void NoteTailDepthClear(ID3D11DepthStencilView* view, UINT flags) {
        if (view == nullptr || (flags & D3D11_CLEAR_DEPTH) == 0 || tail == SIZE_MAX) return;
        for (unsigned i = 0; i < tailClearedDsvCount; ++i) {
            if (tailClearedDsvs[i] == view) return;
        }
        if (tailClearedDsvCount < kMaxTrackedDsvs) {
            tailClearedDsvs[tailClearedDsvCount++] = view;
        }
    }
    bool TailUsesDsv(void* view) const {
        for (unsigned i = 0; i < tailDsvCount; ++i) {
            if (tailDsvs[i] == view) return true;
        }
        return false;
    }
    bool TailClearsDsv(void* view) const {
        for (unsigned i = 0; i < tailClearedDsvCount; ++i) {
            if (tailClearedDsvs[i] == view) return true;
        }
        return false;
    }
    std::unordered_map<void*, unsigned> bigDiscards;  // large dynamic buffers discarded, per buffer
    // Research/37 (the strobe): a large dynamic buffer discarded inside the tail. Its contents just before the discard
    // (what the tail's earlier draws read) were copied on the GPU into `shadow`; the replay binds the shadow for the
    // entries before `atEntry` and the buffer itself (or its next shadow) after.
    struct ShadowSwitch {
        void* resource;
        ID3D11Buffer* shadow;
        unsigned atEntry;
    };
    std::vector<ShadowSwitch> shadows;
    void Clear() {
        bytes.clear();
        tail = SIZE_MAX;
        entries = tailEntries = draws = updates = textureUpdates = mapsCopied = mapsSkipped = 0;
        unsupported = unsupportedSlot = bigUpdates = bigDiscardsInTail = bigDiscardsUnshadowed = elided = 0;
        armedDepthClearCount = 0;
        tailDsvCount = 0;
        tailClearedDsvCount = 0;
        bigDiscards.clear();
        shadows.clear();
    }
};

struct BufferInfo {
    bool isBuffer = false;
    std::uint32_t byteWidth = 0;
    std::uint32_t bindFlags = 0;
    std::uint32_t usage = 0;
};
struct Mapped {
    void* data = nullptr;
    std::uint32_t type = 0;
};

void* gNext[kSlots]{};
void** gVtable = nullptr;
std::atomic<bool> gAttached{false};
std::atomic<int> gAttachLogged{0};
ID3D11DeviceContext* gContext = nullptr;
ID3D11DeviceContext* gContextSeen = nullptr;  // every context Attach was given, hooked or not

Stream gStreams[2];
thread_local Stream* t_recording = nullptr;
thread_local Stream* t_armed = nullptr;   // BeginRecording done, the recording starts at MarkTail (nothing before it is replayed)

// A D3D11 compute entry can forward through another hooked variant while validating new state.
// Record the application command once, then suspend recording during the driver's implementation.
// Otherwise one Dispatch can be recorded twice (observed on the first dispatch after a UAV change).
struct ComputeCall {
    Stream* const recording;
    bool const active;
    explicit ComputeCall(bool ours) : recording(ours ? t_recording : nullptr), active(ours) {
        if (active) {
            t_recording = nullptr;
        }
    }
    ~ComputeCall() {
        if (active) {
            t_recording = recording;
        }
    }
    ComputeCall(ComputeCall const&) = delete;
    ComputeCall& operator=(ComputeCall const&) = delete;
};

// research/118, stage 2 ([Performance] replayElide): a state set that only repeats what stream 0's tail recording itself
// set is left out of the recording (the first eye's call still reaches the driver). The replay issues the recorded sets
// in order, so the left-out set's value is already bound there, as long as nothing in the REPLAY changes that slot between
// the two: the D3D runtime unbinds a render target's views from every shader-resource slot (OMSetRenderTargets) and a
// UAV's resource from every input slot (CSSetUnorderedAccessViews), and the replay binds a ring buffer's shadow for the
// draws before its in-tail discard (MapHook's push). Those forget; so does anything recorded as Unsupported and a scene
// capture's resume (state set outside the recording; harmless to the replay, forgotten to keep the rule simple).
// Rasterizer states, viewports, scissor rects and render targets are never left out: the replay rewrites them per eye.
mevr::vr::replay_state::Shadow gRecordShadow;   // render thread
std::atomic<bool> gElideWanted{false};
bool gElideActive = false;                      // render thread: stream 0's tail is recording with elision on
std::atomic<std::uint64_t> gElidedTotal{0};
// The shadow forgets everything (or only the shader resources) while elision is active.
void ElideForget(bool onlyShaderResources = false) {
    if (gElideActive) {
        if (onlyShaderResources) {
            gRecordShadow.ForgetShaderResources();
        } else {
            gRecordShadow.Forget();
        }
    }
}
// Whether a set recorded into s is judged against the shadow (the shadow then also stores it).
bool Eliding(Stream const& s) {
    return gElideActive && &s == &gStreams[0];
}
mevr::vr::replay_state::Table ShadowTable(Op op) {
    using mevr::vr::replay_state::Table;
    return op == Op::SetConstantBuffers ? Table::ConstantBuffers
        : op == Op::SetShaderResources  ? Table::ShaderResources
        : op == Op::SetSamplers         ? Table::Samplers
                                        : Table::Shader;
}

// ---- The shown-columns scissor (research/37) --------------------------------------------------------------------
// Both eyes render on the symmetric window, so each eye's image holds columns (and rows) the headset never shows:
// a quarter of them on a PS VR2. The engine's own scissor rects are intersected with the eye's shown rect, in the
// frame of the viewport last set (the post-process targets are smaller), on the live render and on the replay alike;
// not around the occlusion queries, whose boxes must rasterise over the whole window (a box outside the scissor
// would count as occluded). Render thread; the recording hooks and the replay share the state (one thread).
thread_local bool t_eyeScissor = false;
thread_local float t_eyeFraction[4] = {0.0f, 0.0f, 1.0f, 1.0f};   // left, top, right, bottom of the viewport
thread_local bool t_scissorExempt = false;
thread_local bool t_ourCall = false;   // a state or rect call the eye scissor makes itself: the hooks pass it through
struct OurCall {
    OurCall() { t_ourCall = true; }
    ~OurCall() { t_ourCall = false; }
    OurCall(OurCall const&) = delete;
    OurCall& operator=(OurCall const&) = delete;
};
thread_local bool t_haveViewport = false;
thread_local D3D11_VIEWPORT t_viewport{};
thread_local UINT t_engineRectCount = 0;
thread_local D3D11_RECT t_engineRects[16];
thread_local UINT t_setRectCount = 0;        // what the eye scissor last set on the context (skipped when the same)
thread_local D3D11_RECT t_setRects[16];
std::atomic<std::uint64_t> gEyeScissorUnchanged{0};
std::atomic<std::uint64_t> gWholeRects{0};  // the second eye's scissor rects opened to its whole viewport (the lights' bounds)
// The engine's rasterizer states keep scissoring DISABLED (10 of its 12 states; the two with it on are its light
// bounds), so a scissor rect alone does nothing to its draws: while the eye scissor applies, a scissor-off state is
// bound through a clone with ScissorEnable on (made once per state) and the rect set to the eye's alone; a
// scissor-on state keeps the engine's rects, intersected.
struct StateInfo {
    bool scissorOn = false;
    ID3D11RasterizerState* clone = nullptr;
};
thread_local std::unordered_map<void*, StateInfo> t_stateInfo;
thread_local ID3D11RasterizerState* t_engineState = nullptr;
thread_local bool t_engineScissorOn = false;
std::atomic<std::uint64_t> gEyeScissorRects{0}, gEyeScissorReissued{0}, gEyeScissorExempt{0};
using SetScissorFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, D3D11_RECT const*);
using SetStateFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11RasterizerState*);
// Sets the rects unless they are what the eye scissor last set.
void SetRectsOnce(ID3D11DeviceContext* c, SetScissorFn set, UINT n, D3D11_RECT const* rects) {
    if (n == t_setRectCount && n != 0 && std::memcmp(rects, t_setRects, n * sizeof(D3D11_RECT)) == 0) {
        gEyeScissorUnchanged.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    t_setRectCount = n < 16 ? n : 16;
    if (t_setRectCount != 0) {
        std::memcpy(t_setRects, rects, t_setRectCount * sizeof(D3D11_RECT));
    }
    set(c, n, rects);
}

bool EyeScissorApplies() {
    return t_eyeScissor && !t_scissorExempt && t_haveViewport;
}
// The eye's shown rect in the current viewport's frame, rounded outward.
D3D11_RECT EyeRect() {
    D3D11_VIEWPORT const& v = t_viewport;
    D3D11_RECT r;
    r.left = static_cast<LONG>(std::floor(v.TopLeftX + t_eyeFraction[0] * v.Width));
    r.top = static_cast<LONG>(std::floor(v.TopLeftY + t_eyeFraction[1] * v.Height));
    r.right = static_cast<LONG>(std::ceil(v.TopLeftX + t_eyeFraction[2] * v.Width));
    r.bottom = static_cast<LONG>(std::ceil(v.TopLeftY + t_eyeFraction[3] * v.Height));
    return r;
}
// Sets the engine's rects through `set`, intersected with the eye's rect where the scissor applies.
void SetScissorFor(ID3D11DeviceContext* c, SetScissorFn set, UINT count, D3D11_RECT const* rects) {
    if (!EyeScissorApplies()) {
        t_setRectCount = 0;   // the engine's own rects: not ours to skip
        set(c, count, rects);
        return;
    }
    D3D11_RECT const eye = EyeRect();
    if (!t_engineScissorOn || count == 0 || rects == nullptr) {   // the engine's state ignores its rects: the eye's alone
        gEyeScissorRects.fetch_add(1, std::memory_order_relaxed);
        SetRectsOnce(c, set, 1, &eye);
        return;
    }
    D3D11_RECT out[16];
    UINT const n = count < 16 ? count : 16;
    for (UINT i = 0; i < n; ++i) {
        out[i].left = std::max(rects[i].left, eye.left);
        out[i].top = std::max(rects[i].top, eye.top);
        out[i].right = std::max(out[i].left, std::min(rects[i].right, eye.right));
        out[i].bottom = std::max(out[i].top, std::min(rects[i].bottom, eye.bottom));
    }
    gEyeScissorRects.fetch_add(1, std::memory_order_relaxed);
    SetRectsOnce(c, set, n, out);
}
// The engine's own rects, as it last set them (the recording path and the replay both report them here).
void RememberRects(UINT count, D3D11_RECT const* rects) {
    t_engineRectCount = rects == nullptr ? 0 : (count < 16 ? count : 16);
    if (t_engineRectCount != 0) {
        std::memcpy(t_engineRects, rects, t_engineRectCount * sizeof(D3D11_RECT));
    }
}
// After the viewport, the exempt state or the eye changed: the engine's last rects set again under the new rule.
void ReissueScissor(ID3D11DeviceContext* c, SetScissorFn set) {
    if (t_eyeScissor && (t_engineRectCount != 0 || (!t_engineScissorOn && t_engineState != nullptr))) {
        gEyeScissorReissued.fetch_add(1, std::memory_order_relaxed);
        SetScissorFor(c, set, t_engineRectCount, t_engineRectCount != 0 ? t_engineRects : nullptr);
    }
}
// The engine's state's scissor flag and, for a scissor-off state, its scissor-on clone (made on first sight).
StateInfo const& InfoOf(ID3D11DeviceContext* c, ID3D11RasterizerState* state) {
    auto const it = t_stateInfo.find(state);
    if (it != t_stateInfo.end()) {
        return it->second;
    }
    StateInfo info;
    D3D11_RASTERIZER_DESC d{};
    state->GetDesc(&d);
    info.scissorOn = d.ScissorEnable != FALSE;
    if (!info.scissorOn) {
        ID3D11Device* device = nullptr;
        c->GetDevice(&device);
        if (device != nullptr) {
            d.ScissorEnable = TRUE;
            if (FAILED(device->CreateRasterizerState(&d, &info.clone))) {
                info.clone = nullptr;
            }
            device->Release();
        }
    }
    return t_stateInfo.emplace(state, info).first->second;
}
// Binds the engine's current state, or its scissor-on clone while the eye scissor applies.
void ApplyState(ID3D11DeviceContext* c, SetStateFn set) {
    if (t_engineState == nullptr) {
        return;
    }
    StateInfo const& info = InfoOf(c, t_engineState);
    set(c, EyeScissorApplies() && !info.scissorOn && info.clone != nullptr ? info.clone : t_engineState);
}
// The engine set a rasterizer state (live or replayed): tracked, bound through ApplyState, and the rect set again
// when the state's scissor flag changed (a stale light rect must not clip the next scissor-off pass).
void EngineSetState(ID3D11DeviceContext* c, ID3D11RasterizerState* state, SetStateFn setState, SetScissorFn setScissor) {
    if (state == nullptr) {
        t_engineState = nullptr;
        t_engineScissorOn = false;
        setState(c, state);
        return;
    }
    bool const wasOn = t_engineScissorOn;
    t_engineState = state;
    t_engineScissorOn = InfoOf(c, state).scissorOn;
    ApplyState(c, setState);
    if (wasOn != t_engineScissorOn) {
        ReissueScissor(c, setScissor);
    }
}
// Once a session, the first rasterizer states seen: whether the engine leaves scissoring enabled (the scissor
// rect only acts on states that do).
std::atomic<int> gRasterizerStatesLogged{0};
thread_local std::unordered_set<void*> t_rasterizerSeen;
void NoteRasterizerState(ID3D11RasterizerState* state) {
    if (state == nullptr || gRasterizerStatesLogged.load(std::memory_order_relaxed) >= 12 || !t_rasterizerSeen.insert(state).second) {
        return;
    }
    D3D11_RASTERIZER_DESC d{};
    state->GetDesc(&d);
    gRasterizerStatesLogged.fetch_add(1, std::memory_order_relaxed);
    log::Info("draw replay: rasterizer state {}: scissor {}, cull {}, fill {}, depth clip {}", static_cast<void*>(state),
        d.ScissorEnable ? "enabled" : "DISABLED", static_cast<int>(d.CullMode), static_cast<int>(d.FillMode), d.DepthClipEnable ? 1 : 0);
}
std::unordered_map<void*, BufferInfo> gBuffers;  // per frame (pointers can be reused after a release)
std::unordered_map<void*, Mapped> gMapped;       // the last Map of each resource this frame
// The recording's map copies, timed (research/37: 17 maps and 17 KB a frame at the heavy spot; the 7.7 MB a frame of
// recorded constants come through UpdateSubresource from the engine's own memory, so no mapped memory is read back).
std::atomic<std::uint64_t> gMapCopyTicks{0}, gMapCopyBytes{0}, gMapsCopied{0};
std::atomic<std::uint64_t> gTailDiscardFrames{0}, gTailDiscards{0}, gMapsSkipped{0};   // large dynamic buffers (research/37)
std::atomic<std::uint64_t> gShadowCopies{0};

// The shadow copies of large dynamic buffers (research/37, the strobe): one DEFAULT buffer per in-tail discard of a
// buffer, up to kShadowsPerBuffer a frame, kept for the session (the engine's rings live as long as the device).
constexpr unsigned kShadowsPerBuffer = 4;
struct ShadowSet {
    std::vector<ID3D11Buffer*> buffers;
    std::uint32_t byteWidth = 0;
    unsigned used = 0;   // this frame
};
std::unordered_map<void*, ShadowSet> gShadows;   // render thread
// During a replay: buffer -> the shadow to bind instead. Namespace scope, not thread_local: only the replay (render thread)
// touches it, and research/118 found a thread_local with a dynamic initializer paid an init check per access.
std::unordered_map<void*, ID3D11Buffer*> gReplayShadowSub;

ID3D11Buffer* ShadowFor(ID3D11DeviceContext* c, ID3D11Resource* resource, BufferInfo const& info) {
    ShadowSet& set = gShadows[resource];
    if (set.byteWidth != info.byteWidth) {   // a different buffer at a reused pointer
        for (ID3D11Buffer* b : set.buffers) {
            b->Release();
        }
        set.buffers.clear();
        set.byteWidth = info.byteWidth;
        set.used = 0;
    }
    if (set.used >= kShadowsPerBuffer) {
        return nullptr;
    }
    while (set.buffers.size() <= set.used) {
        ID3D11Buffer* original = nullptr;
        if (FAILED(resource->QueryInterface(__uuidof(ID3D11Buffer), reinterpret_cast<void**>(&original))) || original == nullptr) {
            return nullptr;
        }
        D3D11_BUFFER_DESC desc{};
        original->GetDesc(&desc);
        original->Release();
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.CPUAccessFlags = 0;
        ID3D11Device* device = nullptr;
        c->GetDevice(&device);
        ID3D11Buffer* shadow = nullptr;
        HRESULT const hr = device != nullptr ? device->CreateBuffer(&desc, nullptr, &shadow) : E_FAIL;
        if (device != nullptr) {
            device->Release();
        }
        if (FAILED(hr) || shadow == nullptr) {
            static std::atomic<int> failures{0};
            if (failures.fetch_add(1, std::memory_order_relaxed) < 3) {
                log::Warn("draw replay: no shadow for a {} KB dynamic buffer (bind 0x{:X}): CreateBuffer 0x{:08X}", info.byteWidth >> 10, info.bindFlags,
                    static_cast<unsigned>(hr));
            }
            return nullptr;
        }
        set.buffers.push_back(shadow);
        static std::atomic<int> created{0};
        if (created.fetch_add(1, std::memory_order_relaxed) < 6) {
            log::Info("draw replay: shadow {} of a {} KB dynamic buffer (bind 0x{:X}, misc 0x{:X}) for its discards inside the tail (research/37)",
                set.buffers.size(), info.byteWidth >> 10, info.bindFlags, desc.MiscFlags);
        }
    }
    return set.buffers[set.used++];
}
// The recording holds a reference to every resource it names, so the replay never meets a freed one. Until
// 2026-10-26 that was an AddRef per sighting not in a small cache and a Release of every held pointer at Present's
// end: thousands of interlocked pairs a frame (2.6% of the render thread in the stack sample). Now a generation
// set: AddRef on first sight, the sighting stamped with the frame, and every 60 frames a sweep that releases what no
// frame in the last 60 named and rebuilds the index. A freed resource lives up to a second longer. Render thread.
struct HeldEntry {
    void* p;
    std::uint32_t seen;
};
constexpr std::size_t kHeldSlots = 1u << 16;   // open addressing over the dense list below
constexpr std::uint32_t kNoIndex = 0xFFFFFFFFu;
std::vector<HeldEntry> gHeldList;
std::vector<std::uint32_t> gHeldIndex(kHeldSlots, kNoIndex);
// research/118 stage 1: a held resource's buffer description, beside gHeldList (same index), so the recorder's updates and
// maps find it in the same probe as the hold. A held pointer can't be freed and reused, so its description stays right.
struct HeldInfo {
    BufferInfo info;
    bool known = false;
};
std::vector<HeldInfo> gHeldInfo;
std::uint32_t gHeldFrame = 1;
std::atomic<std::uint64_t> gHeldTotal{0};        // AddRefs (first sightings) per frame, for the levers line
std::atomic<std::uint64_t> gHeldSetSize{0};      // the set's size, for the levers line
// research/118 stage 0: Hold's traffic (render thread; published at each frame's sweep).
std::uint64_t gHoldCalls = 0, gHoldRepeats = 0;   // lookups, and those that found the pointer already seen this frame
std::atomic<std::uint64_t> gHoldCallsTotal{0}, gHoldRepeatsTotal{0};

std::atomic<std::uint64_t> gReplays{0}, gFailures{0}, gRecorded{0}, gRecordedCalls{0}, gRecordedBytes{0},
    gReplayedCalls{0}, gSubstitutions{0}, gNotReplayable{0};
std::mutex gBlockerMutex;
std::string gLastBlocker;

std::mutex gDiffMutex;
bool gDiffPending = false;
std::string gDiffTag;

template <typename F>
F Next(unsigned slot) {
    return reinterpret_cast<F>(gNext[slot]);
}
// d3d11 keeps a per-context vtable and rewrites its draw, clear, copy and dispatch entries between variants of each
// function as the context's state changes (research/37, experiment 6: one set during Present, another while
// rendering, others possible). The entries Halcyon doesn't hook are hooked inline per variant, each variant through
// its own detour instantiation with its own trampoline.
constexpr unsigned kVariants = 3;
void* gNextV[kSlots][kVariants]{};
void* gVariantTarget[kSlots][kVariants]{};  // the d3d11 function each variant detour sits on
template <typename F>
F NextV(unsigned slot, unsigned v) {
    return reinterpret_cast<F>(gNextV[slot][v]);
}
// The replay calls whatever the vtable holds now: our own hooks pass a call through while nothing is recorded.
template <typename F>
F Live(unsigned slot) {
    return reinterpret_cast<F>(gVtable[slot]);
}

// ---- Recording ------------------------------------------------------------------------------------------------

std::uint8_t* Reserve(Stream& s, Op op, std::uint8_t stage, std::uint16_t n, std::size_t size) {
    std::size_t const at = s.bytes.size();
    s.bytes.resize(at + sizeof(Header) + size);
    auto* const header = reinterpret_cast<Header*>(s.bytes.data() + at);
    header->op = op;
    header->stage = stage;
    header->n = n;
    header->size = static_cast<std::uint32_t>(size);
    ++s.entries;
    return s.bytes.data() + at + sizeof(Header);
}

// Holds p and returns its index in gHeldList (kNoIndex for null, or past the set's limit).
std::uint32_t HoldIndex(void* p) {
    if (p == nullptr) {
        return kNoIndex;
    }
    ++gHoldCalls;
    std::size_t i = (reinterpret_cast<std::uintptr_t>(p) >> 4) & (kHeldSlots - 1);
    for (;;) {
        std::uint32_t const idx = gHeldIndex[i];
        if (idx == kNoIndex) {
            break;
        }
        if (gHeldList[idx].p == p) {
            if (gHeldList[idx].seen == gHeldFrame) {
                ++gHoldRepeats;
            }
            gHeldList[idx].seen = gHeldFrame;
            return idx;
        }
        i = (i + 1) & (kHeldSlots - 1);
    }
    if (gHeldList.size() >= kHeldSlots / 2) {
        return kNoIndex;   // never: the set stays a few thousand; past half full the probing would degrade, so hold nothing more
    }
    static_cast<IUnknown*>(p)->AddRef();
    auto const idx = static_cast<std::uint32_t>(gHeldList.size());
    gHeldIndex[i] = idx;
    gHeldList.push_back({p, gHeldFrame});
    gHeldInfo.emplace_back();
    gHeldTotal.fetch_add(1, std::memory_order_relaxed);
    return idx;
}
void Hold(void* p) {
    HoldIndex(p);
}
// Present's end: the frame advances; every 60 frames what no frame in the last 60 named is released and the index rebuilt.
void SweepHeld() {
    ++gHeldFrame;
    gHeldSetSize.store(gHeldList.size(), std::memory_order_relaxed);
    gHoldCallsTotal.fetch_add(gHoldCalls, std::memory_order_relaxed);
    gHoldRepeatsTotal.fetch_add(gHoldRepeats, std::memory_order_relaxed);
    gHoldCalls = gHoldRepeats = 0;
    if (gHeldFrame % 60 != 0) {
        return;
    }
    std::vector<HeldEntry> kept;
    std::vector<HeldInfo> keptInfo;
    kept.reserve(gHeldList.size());
    keptInfo.reserve(gHeldList.size());
    for (std::size_t k = 0; k < gHeldList.size(); ++k) {
        HeldEntry const& e = gHeldList[k];
        if (gHeldFrame - e.seen <= 60) {
            kept.push_back(e);
            keptInfo.push_back(gHeldInfo[k]);
        } else {
            static_cast<IUnknown*>(e.p)->Release();
        }
    }
    if (kept.size() == gHeldList.size()) {
        return;  // nothing evicted: keep the existing 256 KB open-addressing table intact
    }
    gHeldList.swap(kept);
    gHeldInfo.swap(keptInfo);
    std::fill(gHeldIndex.begin(), gHeldIndex.end(), kNoIndex);
    for (std::uint32_t k = 0; k < gHeldList.size(); ++k) {
        std::size_t i = (reinterpret_cast<std::uintptr_t>(gHeldList[k].p) >> 4) & (kHeldSlots - 1);
        while (gHeldIndex[i] != kNoIndex) {
            i = (i + 1) & (kHeldSlots - 1);
        }
        gHeldIndex[i] = k;
    }
}

void ReleaseGpuResources() {
    for (HeldEntry const& e : gHeldList) {
        if (e.p != nullptr) {
            static_cast<IUnknown*>(e.p)->Release();
        }
    }
    gHeldList.clear();
    gHeldInfo.clear();
    std::fill(gHeldIndex.begin(), gHeldIndex.end(), kNoIndex);
    for (auto& [resource, set] : gShadows) {
        for (ID3D11Buffer* buf : set.buffers) {
            if (buf != nullptr) buf->Release();
        }
    }
    gShadows.clear();
    gMapped.clear();
    t_stateInfo.clear();
}

// Samplers, shaders and the rasterizer, blend and depth-stencil states are the engine's cached, immutable objects:
// none dies inside the scene render the replay runs in, so they are not held (2026-10-26: a third of the Hold calls).
bool Holds(Op op) {
    return op != Op::SetSamplers && op != Op::SetShader && op != Op::RSSetState;
}
void RecordPointers(Stream& s, Op op, std::uint8_t stage, UINT start, UINT count, void* const* ptrs, void* extra = nullptr,
    bool withExtra = false) {
    UINT const n = ptrs == nullptr ? 0 : count;
    std::size_t const total = static_cast<std::size_t>(n) + (withExtra ? 1 : 0);
    auto* const body = reinterpret_cast<Pointers*>(Reserve(s, op, stage, static_cast<std::uint16_t>(n),
        sizeof(std::uint32_t) + total * sizeof(void*)));
    body->start = start;
    bool const hold = Holds(op);
    for (UINT i = 0; i < n; ++i) {
        body->ptrs[i] = ptrs[i];
        if (hold) {
            Hold(ptrs[i]);
        }
    }
    if (withExtra) {
        body->ptrs[n] = extra;
        if (hold) {
            Hold(extra);
        }
    }
}

template <typename T>
T* RecordStruct(Stream& s, Op op, std::uint8_t stage = 0, std::uint16_t n = 0, std::size_t extra = 0) {
    return reinterpret_cast<T*>(Reserve(s, op, stage, n, sizeof(T) + extra));
}

// A rejected stream alone cannot identify whether the game, an overlay or a runtime made the call.
// Inline hooks also see other contexts on this thread. Keep a small, automatic diagnostic sample so
// the player's normal report can distinguish those cases without changing their rendering settings.
std::string ModuleNameOf(void const* address);
void TraceUnsupported(Stream const& s, unsigned slot, ID3D11DeviceContext* context,
    void const* caller, ID3D11UnorderedAccessView* view) noexcept {
    static std::atomic<unsigned> samples{0};
    constexpr unsigned kMaxSamples = 8;
    if (samples.load(std::memory_order_relaxed) >= kMaxSamples) return;
    unsigned const sample = samples.fetch_add(1, std::memory_order_relaxed);
    if (sample >= kMaxSamples) return;
    try {
        using Microsoft::WRL::ComPtr;
        ComPtr<ID3D11Device> device, recordedDevice;
        ComPtr<IUnknown> identity, recordedIdentity;
        if (context != nullptr) {
            context->GetDevice(device.GetAddressOf());
            context->QueryInterface(IID_PPV_ARGS(identity.GetAddressOf()));
        }
        if (gContext != nullptr) {
            gContext->GetDevice(recordedDevice.GetAddressOf());
            gContext->QueryInterface(IID_PPV_ARGS(recordedIdentity.GetAddressOf()));
        }
        log::Info("draw replay: unsupported sample {}/{}: slot={} thread={} entry={} afterTail={} context={} recordedContext={} sameContextIdentity={} sameDevice={} contextType={}",
            sample + 1, kMaxSamples, slot, GetCurrentThreadId(), s.entries, s.tail != SIZE_MAX,
            static_cast<void*>(context), static_cast<void*>(gContext),
            identity && recordedIdentity && identity.Get() == recordedIdentity.Get(),
            device && recordedDevice && device.Get() == recordedDevice.Get(),
            context != nullptr ? static_cast<int>(context->GetType()) : -1);
        auto const site = [](void const* address) {
            HMODULE module = nullptr;
            if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    static_cast<LPCWSTR>(address), &module) && module != nullptr) {
                return std::format("{}+0x{:X}", ModuleNameOf(address),
                    reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(module));
            }
            return std::format("{} (no module)", address);
        };
        void* stack[12]{};
        USHORT const depth = CaptureStackBackTrace(0, static_cast<DWORD>(std::size(stack)), stack, nullptr);
        std::string chain;
        for (USHORT i = 0; i < depth; ++i) {
            if (!chain.empty()) chain += " <- ";
            chain += site(stack[i]);
        }
        log::Info("draw replay: unsupported sample {} caller={}; stack={}", sample + 1, site(caller), chain);
        if (view != nullptr) {
            D3D11_UNORDERED_ACCESS_VIEW_DESC desc{};
            view->GetDesc(&desc);
            ComPtr<ID3D11Resource> resource;
            view->GetResource(resource.GetAddressOf());
            D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
            if (resource) resource->GetType(&dimension);
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<ID3D11Buffer> buffer;
            D3D11_TEXTURE2D_DESC textureDesc{};
            D3D11_BUFFER_DESC bufferDesc{};
            if (resource && SUCCEEDED(resource.As(&texture))) texture->GetDesc(&textureDesc);
            if (resource && SUCCEEDED(resource.As(&buffer))) buffer->GetDesc(&bufferDesc);
            log::Info("draw replay: unsupported sample {} UAV={} resource={} resourceType={} viewType={} format={} texture={}x{} bufferBytes={}",
                sample + 1, static_cast<void*>(view), static_cast<void*>(resource.Get()),
                static_cast<unsigned>(dimension), static_cast<unsigned>(desc.ViewDimension), static_cast<unsigned>(desc.Format),
                textureDesc.Width, textureDesc.Height, bufferDesc.ByteWidth);
        }
    } catch (...) {
        // Diagnostics must not stop the original D3D call or change the replay eligibility decision.
    }
}

// A shader stage's constant buffers, shader resources, samplers or shader: left out when it repeats (stage 2), else
// recorded.
void RecordSet(Stream& s, Op op, std::uint8_t stage, UINT start, UINT count, void* const* ptrs) {
    if (Eliding(s) && gRecordShadow.Pointers(ShadowTable(op), stage, start, count, ptrs)) {
        ++s.elided;
        return;
    }
    RecordPointers(s, op, stage, start, count, ptrs);
}

void RecordUnsupported(Stream& s, unsigned slot, ID3D11DeviceContext* context, void const* caller,
    ID3D11UnorderedAccessView* view = nullptr) {
    ElideForget();
    Reserve(s, Op::Unsupported, 0, static_cast<std::uint16_t>(slot), 0);
    ++s.unsupported;
    if (s.unsupportedSlot == 0) {
        s.unsupportedSlot = slot;
    }
    TraceUnsupported(s, slot, context, caller, view);
}

BufferInfo Describe(ID3D11Resource* resource) {
    BufferInfo info;
    ID3D11Buffer* buffer = nullptr;
    if (resource != nullptr &&
        SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Buffer), reinterpret_cast<void**>(&buffer))) && buffer != nullptr) {
        D3D11_BUFFER_DESC desc{};
        buffer->GetDesc(&desc);
        info.isBuffer = true;
        info.byteWidth = desc.ByteWidth;
        info.bindFlags = desc.BindFlags;
        info.usage = static_cast<std::uint32_t>(desc.Usage);
        buffer->Release();
    }
    return info;
}
BufferInfo const& Lookup(ID3D11Resource* resource) {
    auto const found = gBuffers.find(resource);
    if (found != gBuffers.end()) {
        return found->second;
    }
    return gBuffers.emplace(resource, Describe(resource)).first->second;
}
// research/118 stage 1: the recorder's lookup and hold in one probe (the description kept beside the held entry). Holds
// the resource; falls back to the per-frame map for one the set can't hold.
BufferInfo HoldAndDescribe(ID3D11Resource* resource) {
    std::uint32_t const idx = HoldIndex(resource);
    if (idx == kNoIndex) {
        return Lookup(resource);
    }
    HeldInfo& held = gHeldInfo[idx];
    if (!held.known) {
        held.info = Describe(resource);
        held.known = true;
    }
    return held.info;
}

void RecordUpdate(Stream& s, ID3D11Resource* resource, UINT subresource, D3D11_BOX const* box, void const* data,
    UINT rowPitch, UINT depthPitch) {
    BufferInfo const info = HoldAndDescribe(resource);
    std::size_t size = 0;
    std::uint32_t kind = 2;
    if (info.isBuffer && subresource == 0 && data != nullptr) {
        size = box != nullptr ? (box->right > box->left ? box->right - box->left : 0) : info.byteWidth;
        kind = (info.bindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0 ? 1 : 0;
        if (size > kMaxRecordedUpdate) {
            ++s.bigUpdates;
            size = 0;
            kind = 3;  // too big to copy
        }
    } else {
        ++s.textureUpdates;
    }
    auto* const args = RecordStruct<UpdateArgs>(s, Op::UpdateSubresource, 0, 0, size);
    args->resource = resource;
    args->subresource = subresource;
    args->hasBox = box != nullptr ? 1u : 0u;
    args->box = box != nullptr ? *box : D3D11_BOX{};
    args->rowPitch = rowPitch;
    args->depthPitch = depthPitch;
    args->kind = kind;
    args->dataSize = static_cast<std::uint32_t>(size);
    if (size != 0) {
        std::memcpy(args + 1, data, size);
    }
    ++s.updates;
}

// ---- The hooks (any thread; they record only on the thread that began recording) ------------------------------

// Set while one of our own hooks is inside its next entry: Halcyon's seam below it (Note*) then leaves the call
// alone, so a call is recorded once whichever hook saw it (research/37, experiment 6).
thread_local int t_viaOurs = 0;
struct ViaOurs {
    ViaOurs() { ++t_viaOurs; }
    ~ViaOurs() { --t_viaOurs; }
};
std::atomic<std::uint64_t> gNotedByHalcyon{0}, gSeenByOurs{0};

// research/78: the depth layer's tap (SetDepthClearTap), before a depth clear of the first eye's tail (pass 0, as it is
// recorded) or of its replay (pass 1, t_replayingTail). The recording is suspended around it: the tap's own copies are
// never recorded, nor replayed.
std::atomic<DepthClearTap> gDepthClearTap{nullptr};
thread_local bool t_replayingTail = false;
void TapDepthClear(ID3D11DeviceContext* c, ID3D11DepthStencilView* view, UINT flags, FLOAT depth, int pass) {
    DepthClearTap const tap = gDepthClearTap.load(std::memory_order_relaxed);
    if (tap == nullptr || view == nullptr || (flags & D3D11_CLEAR_DEPTH) == 0) {
        return;
    }
    Stream* const recording = t_recording;
    Stream* const armed = t_armed;
    t_recording = nullptr;
    t_armed = nullptr;
    tap(c, view, flags, depth, pass);
    t_recording = recording;
    t_armed = armed;
}

// research/78 run 3: the depth layer's draw tap (SetDepthDrawTap), before each draw of stream 0 as it records and of the
// tail's replay; the recording suspended around it like the clear tap.
std::atomic<DepthDrawTap> gDepthDrawTap{nullptr};
// research/111: otherEyeWedge's query tap (SetQueryTap), asked at each replayed Begin and End.
std::atomic<QueryTap> gQueryTap{nullptr};
void TapDraw(ID3D11DeviceContext* c, int pass) {
    DepthDrawTap const tap = gDepthDrawTap.load(std::memory_order_relaxed);
    if (tap == nullptr) {
        return;
    }
    Stream* const recording = t_recording;
    Stream* const armed = t_armed;
    t_recording = nullptr;
    t_armed = nullptr;
    tap(c, pass);
    t_recording = recording;
    t_armed = armed;
}
// The recording side: only stream 0 on the engine's context.
void TapRecordedDraw(ID3D11DeviceContext* c) {
    if (t_recording == &gStreams[0] && c == gContext) {
        TapDraw(c, 0);
    }
}

template <unsigned S, std::uint8_t Stage>
void STDMETHODCALLTYPE SetConstantBuffersHook(ID3D11DeviceContext* c, UINT start, UINT count, ID3D11Buffer* const* buffers) {
    if (t_recording != nullptr && c == gContext) {
        RecordSet(*t_recording, Op::SetConstantBuffers, Stage, start, count, reinterpret_cast<void* const*>(buffers));
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11Buffer* const*)>(S)(c, start, count, buffers);
}
template <unsigned S, std::uint8_t Stage>
void STDMETHODCALLTYPE SetShaderResourcesHook(ID3D11DeviceContext* c, UINT start, UINT count,
    ID3D11ShaderResourceView* const* views) {
    if (t_recording != nullptr && c == gContext) {
        RecordSet(*t_recording, Op::SetShaderResources, Stage, start, count, reinterpret_cast<void* const*>(views));
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11ShaderResourceView* const*)>(S)(c, start, count, views);
}
template <unsigned S, std::uint8_t Stage>
void STDMETHODCALLTYPE SetSamplersHook(ID3D11DeviceContext* c, UINT start, UINT count, ID3D11SamplerState* const* samplers) {
    if (t_recording != nullptr && c == gContext) {
        RecordSet(*t_recording, Op::SetSamplers, Stage, start, count, reinterpret_cast<void* const*>(samplers));
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11SamplerState* const*)>(S)(c, start, count, samplers);
}
template <unsigned S, std::uint8_t Stage, typename Shader>
void STDMETHODCALLTYPE SetShaderHook(ID3D11DeviceContext* c, Shader* shader, ID3D11ClassInstance* const* instances, UINT count) {
    if (t_recording != nullptr && c == gContext) {
        if (count != 0 && instances != nullptr) {
            RecordUnsupported(*t_recording, S, c, _ReturnAddress());
        } else {
            void* p = shader;
            RecordSet(*t_recording, Op::SetShader, Stage, 0, 1, &p);
        }
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, Shader*, ID3D11ClassInstance* const*, UINT)>(S)(c, shader, instances, count);
}

void STDMETHODCALLTYPE DrawIndexedHook(ID3D11DeviceContext* c, UINT indexCount, UINT startIndex, INT baseVertex) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<DrawIndexedArgs>(*t_recording, Op::DrawIndexed);
        *a = {indexCount, startIndex, baseVertex};
        ++t_recording->draws;
        gSeenByOurs.fetch_add(1, std::memory_order_relaxed);
        TapRecordedDraw(c);   // research/78
    }
    ViaOurs const via;
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT)>(kDrawIndexed)(c, indexCount, startIndex, baseVertex);
}
void STDMETHODCALLTYPE DrawHook(ID3D11DeviceContext* c, UINT vertexCount, UINT start) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<DrawArgs>(*t_recording, Op::Draw);
        *a = {vertexCount, start};
        ++t_recording->draws;
        TapRecordedDraw(c);   // research/78
    }
    ViaOurs const via;
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT)>(kDraw)(c, vertexCount, start);
}
void STDMETHODCALLTYPE DrawIndexedInstancedHook(ID3D11DeviceContext* c, UINT indexCountPerInstance, UINT instanceCount,
    UINT startIndex, INT baseVertex, UINT startInstance) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<DrawIndexedInstancedArgs>(*t_recording, Op::DrawIndexedInstanced);
        *a = {indexCountPerInstance, instanceCount, startIndex, baseVertex, startInstance};
        ++t_recording->draws;
        TapRecordedDraw(c);   // research/78
    }
    ViaOurs const via;
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT)>(kDrawIndexedInstanced)(
        c, indexCountPerInstance, instanceCount, startIndex, baseVertex, startInstance);
}
void STDMETHODCALLTYPE DrawInstancedHook(ID3D11DeviceContext* c, UINT vertexCountPerInstance, UINT instanceCount,
    UINT startVertex, UINT startInstance) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<DrawInstancedArgs>(*t_recording, Op::DrawInstanced);
        *a = {vertexCountPerInstance, instanceCount, startVertex, startInstance};
        ++t_recording->draws;
        TapRecordedDraw(c);   // research/78
    }
    ViaOurs const via;
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT)>(kDrawInstanced)(
        c, vertexCountPerInstance, instanceCount, startVertex, startInstance);
}
void STDMETHODCALLTYPE DrawAutoHook(ID3D11DeviceContext* c) {
    if (t_recording != nullptr && c == gContext) {
        Reserve(*t_recording, Op::DrawAuto, 0, 0, 0);
        ++t_recording->draws;
        TapRecordedDraw(c);   // research/78
    }
    ViaOurs const via;
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*)>(kDrawAuto)(c);
}

HRESULT STDMETHODCALLTYPE MapHook(ID3D11DeviceContext* c, ID3D11Resource* resource, UINT subresource, D3D11_MAP type,
    UINT flags, D3D11_MAPPED_SUBRESOURCE* mapped) {
    bool const ours = c == gContext;
    if (ours && t_recording != nullptr && type == D3D11_MAP_WRITE_DISCARD && subresource == 0 && t_recording->tail != SIZE_MAX) {
        // A large dynamic buffer discarded inside the tail (a ring wrapping): the draws recorded before this point read
        // its contents as they are now, which the discard throws away. Copy them on the GPU (in order, before the
        // discard) into a shadow the replay binds for those draws. Our copy is not part of the recording.
        BufferInfo const info = HoldAndDescribe(resource);
        if (info.isBuffer && info.byteWidth > kMaxRecordedMap) {
            Stream& s = *t_recording;
            ID3D11Buffer* const shadow = ShadowFor(c, resource, info);
            if (shadow != nullptr) {
                t_recording = nullptr;
                c->CopyResource(shadow, resource);
                t_recording = &s;
                s.shadows.push_back({resource, shadow, s.entries});
                ElideForget();   // the replay binds the shadow for the entries before this one: re-record the next binds
                gShadowCopies.fetch_add(1, std::memory_order_relaxed);
            } else {
                ++s.bigDiscardsUnshadowed;
            }
        }
    }
    HRESULT const hr = Next<HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT,
        D3D11_MAPPED_SUBRESOURCE*)>(kMap)(c, resource, subresource, type, flags, mapped);
    if (ours && t_recording != nullptr) {
        auto* const a = RecordStruct<MapArgs>(*t_recording, Op::Map);
        *a = {resource, subresource, static_cast<std::uint32_t>(type), flags};
        if (SUCCEEDED(hr) && mapped != nullptr) {
            gMapped[resource] = {mapped->pData, static_cast<std::uint32_t>(type)};
        } else {
            gMapped.erase(resource);
        }
        Hold(resource);
    }
    return hr;
}
bool CopyMappedSEH(void* dst, void const* src, std::size_t size) noexcept {
    __try {
        std::memcpy(dst, src, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void STDMETHODCALLTYPE UnmapHook(ID3D11DeviceContext* c, ID3D11Resource* resource, UINT subresource) {
    if (t_recording != nullptr && c == gContext) {
        Stream& s = *t_recording;
        BufferInfo const info = HoldAndDescribe(resource);
        auto const found = gMapped.find(resource);
        bool const written = found != gMapped.end() && found->second.data != nullptr &&
            found->second.type != D3D11_MAP_READ;
        std::size_t size = 0;
        if (written && info.isBuffer && subresource == 0 && info.byteWidth <= kMaxRecordedMap) {
            size = info.byteWidth;
            ++s.mapsCopied;
        } else if (written) {
            ++s.mapsSkipped;
            if (info.isBuffer && found->second.type == D3D11_MAP_WRITE_DISCARD) {
                ++s.bigDiscards[resource];
                if (s.tail != SIZE_MAX) {
                    ++s.bigDiscardsInTail;   // a ring wrapped mid-tail (particles, dynamic meshes): the draws before it
                }                            // read contents the replay cannot bring back
            }
        }
        auto* const a = RecordStruct<UnmapArgs>(s, Op::Unmap, 0, 0, size);
        a->resource = resource;
        a->subresource = subresource;
        a->mapType = written ? found->second.type : 0;
        a->kind = (info.bindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0 ? 1u : 0u;
        a->dataSize = static_cast<std::uint32_t>(size);
        if (size != 0) {
            std::uint64_t const t0 = __rdtsc();
            if (!CopyMappedSEH(a + 1, found->second.data, size)) {
                a->dataSize = 0;  // WC mapped pointer faulted: skip replaying this write safely
            } else {
                gMapCopyTicks.fetch_add(__rdtsc() - t0, std::memory_order_relaxed);
                gMapCopyBytes.fetch_add(size, std::memory_order_relaxed);
                gMapsCopied.fetch_add(1, std::memory_order_relaxed);
            }
        }
        if (found != gMapped.end()) {
            gMapped.erase(found);
        }
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT)>(kUnmap)(c, resource, subresource);
}
void STDMETHODCALLTYPE UpdateSubresourceHook(ID3D11DeviceContext* c, ID3D11Resource* resource, UINT subresource,
    D3D11_BOX const* box, void const* data, UINT rowPitch, UINT depthPitch) {
    if (t_recording != nullptr && c == gContext) {
        RecordUpdate(*t_recording, resource, subresource, box, data, rowPitch, depthPitch);
    }
    ViaOurs const via;
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_BOX const*, void const*, UINT, UINT)>(
        kUpdateSubresource)(c, resource, subresource, box, data, rowPitch, depthPitch);
}

void STDMETHODCALLTYPE IASetInputLayoutHook(ID3D11DeviceContext* c, ID3D11InputLayout* layout) {
    if (t_recording != nullptr && c == gContext) {
        void* p = layout;
        if (Eliding(*t_recording) && gRecordShadow.InputLayout(p)) {
            ++t_recording->elided;
        } else {
            RecordPointers(*t_recording, Op::IASetInputLayout, 0, 0, 1, &p);
        }
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11InputLayout*)>(kIASetInputLayout)(c, layout);
}
void STDMETHODCALLTYPE IASetVertexBuffersHook(ID3D11DeviceContext* c, UINT start, UINT count, ID3D11Buffer* const* buffers,
    UINT const* strides, UINT const* offsets) {
    if (c == gContext && t_recording != nullptr && Eliding(*t_recording) &&
        gRecordShadow.VertexBuffers(start, count, reinterpret_cast<void* const*>(buffers), strides, offsets)) {
        ++t_recording->elided;
    } else if (c == gContext && t_recording != nullptr) {
        UINT const n = (buffers == nullptr || strides == nullptr || offsets == nullptr) ? 0 : count;
        auto* const a = RecordStruct<VertexBuffers>(*t_recording, Op::IASetVertexBuffers, 0, static_cast<std::uint16_t>(n),
            static_cast<std::size_t>(n) * (sizeof(void*) + 2 * sizeof(UINT)));
        a->start = start;
        a->count = n;
        auto* const ptrs = reinterpret_cast<void**>(a + 1);
        auto* const stridesOut = reinterpret_cast<UINT*>(ptrs + n);
        auto* const offsetsOut = stridesOut + n;
        for (UINT i = 0; i < n; ++i) {
            ptrs[i] = buffers[i];
            stridesOut[i] = strides[i];
            offsetsOut[i] = offsets[i];
            Hold(buffers[i]);
        }
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11Buffer* const*, UINT const*, UINT const*)>(
        kIASetVertexBuffers)(c, start, count, buffers, strides, offsets);
}
void STDMETHODCALLTYPE IASetIndexBufferHook(ID3D11DeviceContext* c, ID3D11Buffer* buffer, DXGI_FORMAT format, UINT offset) {
    if (c == gContext && t_recording != nullptr && Eliding(*t_recording) &&
        gRecordShadow.IndexBuffer(buffer, static_cast<std::uint32_t>(format), offset)) {
        ++t_recording->elided;
    } else if (c == gContext && t_recording != nullptr) {
        auto* const a = RecordStruct<IndexBuffer>(*t_recording, Op::IASetIndexBuffer);
        *a = {buffer, static_cast<std::uint32_t>(format), offset};
        Hold(buffer);
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Buffer*, DXGI_FORMAT, UINT)>(kIASetIndexBuffer)(c, buffer, format, offset);
}
void STDMETHODCALLTYPE IASetPrimitiveTopologyHook(ID3D11DeviceContext* c, D3D11_PRIMITIVE_TOPOLOGY topology) {
    if (c == gContext && t_recording != nullptr && Eliding(*t_recording) && gRecordShadow.Topology(static_cast<std::uint32_t>(topology))) {
        ++t_recording->elided;
    } else if (c == gContext && t_recording != nullptr) {
        auto* const a = RecordStruct<std::uint32_t>(*t_recording, Op::IASetPrimitiveTopology);
        *a = static_cast<std::uint32_t>(topology);
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, D3D11_PRIMITIVE_TOPOLOGY)>(kIASetPrimitiveTopology)(c, topology);
}

void STDMETHODCALLTYPE BeginHook(ID3D11DeviceContext* c, ID3D11Asynchronous* async) {
    if (t_recording != nullptr && c == gContext) {
        void* p = async;
        RecordPointers(*t_recording, Op::Begin, 0, 0, 1, &p);
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Asynchronous*)>(kBegin)(c, async);
}
void STDMETHODCALLTYPE EndHook(ID3D11DeviceContext* c, ID3D11Asynchronous* async) {
    if (t_recording != nullptr && c == gContext) {
        void* p = async;
        RecordPointers(*t_recording, Op::End, 0, 0, 1, &p);
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Asynchronous*)>(kEnd)(c, async);
}
void STDMETHODCALLTYPE SetPredicationHook(ID3D11DeviceContext* c, ID3D11Predicate* predicate, BOOL value) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<PredicationArgs>(*t_recording, Op::SetPredication);
        *a = {predicate, value != 0 ? 1u : 0u};
        Hold(predicate);
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Predicate*, BOOL)>(kSetPredication)(c, predicate, value);
}

void STDMETHODCALLTYPE OMSetRenderTargetsHook(ID3D11DeviceContext* c, UINT count, ID3D11RenderTargetView* const* views,
    ID3D11DepthStencilView* depth) {
    if (t_recording != nullptr && c == gContext) {
        RecordPointers(*t_recording, Op::OMSetRenderTargets, 0, 0, count, reinterpret_cast<void* const*>(views), depth, true);
        t_recording->NoteTailDsv(depth);
        ElideForget(true);   // the runtime unbinds the new targets' resources from every shader-resource slot
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*, ID3D11DepthStencilView*)>(
        kOMSetRenderTargets)(c, count, views, depth);
}
void STDMETHODCALLTYPE OMSetBlendStateHook(ID3D11DeviceContext* c, ID3D11BlendState* state, FLOAT const factor[4], UINT mask) {
    if (c == gContext && t_recording != nullptr && Eliding(*t_recording) && gRecordShadow.BlendState(state, factor, mask)) {
        ++t_recording->elided;
    } else if (c == gContext && t_recording != nullptr) {
        auto* const a = RecordStruct<BlendArgs>(*t_recording, Op::OMSetBlendState);
        a->state = state;
        if (factor != nullptr) {
            std::memcpy(a->factor, factor, sizeof(a->factor));
        } else {
            a->factor[0] = a->factor[1] = a->factor[2] = a->factor[3] = 1.0f;
        }
        a->mask = mask;
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11BlendState*, FLOAT const*, UINT)>(kOMSetBlendState)(c, state, factor, mask);
}
void STDMETHODCALLTYPE OMSetDepthStencilStateHook(ID3D11DeviceContext* c, ID3D11DepthStencilState* state, UINT reference) {
    if (c == gContext && t_recording != nullptr && Eliding(*t_recording) && gRecordShadow.DepthStencilState(state, reference)) {
        ++t_recording->elided;
    } else if (c == gContext && t_recording != nullptr) {
        auto* const a = RecordStruct<DepthStencilArgs>(*t_recording, Op::OMSetDepthStencilState);
        *a = {state, reference};
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11DepthStencilState*, UINT)>(kOMSetDepthStencilState)(c, state, reference);
}
void STDMETHODCALLTYPE RSSetStateHook(ID3D11DeviceContext* c, ID3D11RasterizerState* state) {
    if (t_ourCall || c != gContext) {
        Next<SetStateFn>(kRSSetState)(c, state);
        return;
    }
    if (t_recording != nullptr) {
        void* p = state;
        RecordPointers(*t_recording, Op::RSSetState, 0, 0, 1, &p);
    }
    NoteRasterizerState(state);
    EngineSetState(c, state, Next<SetStateFn>(kRSSetState), Next<SetScissorFn>(kRSSetScissorRects));
}
void STDMETHODCALLTYPE RSSetViewportsHook(ID3D11DeviceContext* c, UINT count, D3D11_VIEWPORT const* viewports) {
    if (t_ourCall || c != gContext) {
        Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, D3D11_VIEWPORT const*)>(kRSSetViewports)(c, count, viewports);
        return;
    }
    if (t_recording != nullptr) {
        UINT const n = viewports == nullptr ? 0 : count;
        auto* const out = Reserve(*t_recording, Op::RSSetViewports, 0, static_cast<std::uint16_t>(n), n * sizeof(D3D11_VIEWPORT));
        if (n != 0) {
            std::memcpy(out, viewports, n * sizeof(D3D11_VIEWPORT));
        }
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, D3D11_VIEWPORT const*)>(kRSSetViewports)(c, count, viewports);
    if (viewports != nullptr && count != 0) {
        t_viewport = viewports[0];
        t_haveViewport = true;
        ReissueScissor(c, Next<SetScissorFn>(kRSSetScissorRects));
    }
}
void STDMETHODCALLTYPE RSSetScissorRectsHook(ID3D11DeviceContext* c, UINT count, D3D11_RECT const* rects) {
    if (t_ourCall || c != gContext) {
        Next<SetScissorFn>(kRSSetScissorRects)(c, count, rects);
        return;
    }
    if (t_recording != nullptr) {
        UINT const n = rects == nullptr ? 0 : count;
        auto* const out = Reserve(*t_recording, Op::RSSetScissorRects, 0, static_cast<std::uint16_t>(n), n * sizeof(D3D11_RECT));
        if (n != 0) {
            std::memcpy(out, rects, n * sizeof(D3D11_RECT));
        }
    }
    RememberRects(count, rects);
    SetScissorFor(c, Next<SetScissorFn>(kRSSetScissorRects), count, rects);
}

template <unsigned V>
void STDMETHODCALLTYPE ClearRenderTargetViewHook(ID3D11DeviceContext* c, ID3D11RenderTargetView* view, FLOAT const colour[4]) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<ClearTargetArgs>(*t_recording, Op::ClearRenderTargetView);
        a->view = view;
        if (colour != nullptr) {
            std::memcpy(a->colour, colour, sizeof(a->colour));
        } else {
            std::memset(a->colour, 0, sizeof(a->colour));
        }
        Hold(view);
    }
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11RenderTargetView*, FLOAT const*)>(kClearRenderTargetView, V)(c, view, colour);
}
void STDMETHODCALLTYPE ClearDepthStencilViewHook(ID3D11DeviceContext* c, ID3D11DepthStencilView* view, UINT flags, FLOAT depth,
    UINT8 stencil) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<ClearDepthArgs>(*t_recording, Op::ClearDepthStencilView);
        *a = {view, flags, depth, stencil};
        Hold(view);
        if ((flags & D3D11_CLEAR_DEPTH) != 0) {
            if (t_recording->tail != SIZE_MAX) {
                t_recording->NoteTailDepthClear(view, flags);
            } else {
                t_recording->NoteArmedDepthClear(view, flags, depth, stencil);
            }
        }
        if (t_recording == &gStreams[0]) {
            TapDepthClear(c, view, flags, depth, 0);   // research/78: before the clear empties it
        }
    } else if (t_armed != nullptr && (flags & D3D11_CLEAR_DEPTH) != 0 && c == gContext) {
        t_armed->NoteArmedDepthClear(view, flags, depth, stencil);
        Hold(view);
    }
    ViaOurs const via;
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11DepthStencilView*, UINT, FLOAT, UINT8)>(kClearDepthStencilView)(
        c, view, flags, depth, stencil);
}
template <unsigned V>
void STDMETHODCALLTYPE CopyResourceHook(ID3D11DeviceContext* c, ID3D11Resource* dst, ID3D11Resource* src) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<CopyArgs>(*t_recording, Op::CopyResource);
        *a = {dst, src};
        Hold(dst);
        Hold(src);
    }
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, ID3D11Resource*)>(kCopyResource, V)(c, dst, src);
}
template <unsigned V>
void STDMETHODCALLTYPE CopySubresourceRegionHook(ID3D11DeviceContext* c, ID3D11Resource* dst, UINT dstSub, UINT x, UINT y, UINT z,
    ID3D11Resource* src, UINT srcSub, D3D11_BOX const* box) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<CopyRegionArgs>(*t_recording, Op::CopySubresourceRegion);
        a->dst = dst;
        a->dstSub = dstSub;
        a->x = x;
        a->y = y;
        a->z = z;
        a->src = src;
        a->srcSub = srcSub;
        a->hasBox = box != nullptr ? 1u : 0u;
        a->box = box != nullptr ? *box : D3D11_BOX{};
        Hold(dst);
        Hold(src);
    }
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, UINT, UINT, UINT, ID3D11Resource*, UINT, D3D11_BOX const*)>(kCopySubresourceRegion, V)(c, dst, dstSub, x, y, z, src, srcSub, box);
}
template <unsigned V>
void STDMETHODCALLTYPE ResolveSubresourceHook(ID3D11DeviceContext* c, ID3D11Resource* dst, UINT dstSub, ID3D11Resource* src, UINT srcSub,
    DXGI_FORMAT format) {
    if (t_recording != nullptr && c == gContext) {
        auto* const a = RecordStruct<ResolveArgs>(*t_recording, Op::ResolveSubresource);
        *a = {dst, dstSub, src, srcSub, static_cast<std::uint32_t>(format)};
        Hold(dst);
        Hold(src);
    }
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, ID3D11Resource*, UINT, DXGI_FORMAT)>(kResolveSubresource, V)(c, dst, dstSub, src, srcSub, format);
}
template <unsigned V>
void STDMETHODCALLTYPE GenerateMipsHook(ID3D11DeviceContext* c, ID3D11ShaderResourceView* view) {
    if (t_recording != nullptr && c == gContext) {
        void* p = view;
        RecordPointers(*t_recording, Op::GenerateMips, 0, 0, 1, &p);
    }
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11ShaderResourceView*)>(kGenerateMips, V)(c, view);
}

// Calls the replay can't repeat: recorded as such, passed through.
void STDMETHODCALLTYPE OMSetRenderTargetsAndUnorderedAccessViewsHook(ID3D11DeviceContext* c, UINT count,
    ID3D11RenderTargetView* const* views, ID3D11DepthStencilView* depth, UINT uavStart, UINT uavCount,
    ID3D11UnorderedAccessView* const* uavs, UINT const* initialCounts) {
    if (t_recording != nullptr && c == gContext) RecordUnsupported(*t_recording, kOMSetRenderTargetsAndUnorderedAccessViews, c, _ReturnAddress());
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*, ID3D11DepthStencilView*, UINT, UINT,
        ID3D11UnorderedAccessView* const*, UINT const*)>(kOMSetRenderTargetsAndUnorderedAccessViews)(
        c, count, views, depth, uavStart, uavCount, uavs, initialCounts);
}
void STDMETHODCALLTYPE SOSetTargetsHook(ID3D11DeviceContext* c, UINT count, ID3D11Buffer* const* targets, UINT const* offsets) {
    if (t_recording != nullptr && c == gContext) RecordUnsupported(*t_recording, kSOSetTargets, c, _ReturnAddress());
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, ID3D11Buffer* const*, UINT const*)>(kSOSetTargets)(c, count, targets, offsets);
}
template <unsigned V>
void STDMETHODCALLTYPE DrawIndexedInstancedIndirectHook(ID3D11DeviceContext* c, ID3D11Buffer* args, UINT offset) {
    if (t_recording != nullptr && c == gContext) RecordUnsupported(*t_recording, kDrawIndexedInstancedIndirect, c, _ReturnAddress());
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Buffer*, UINT)>(kDrawIndexedInstancedIndirect, V)(c, args, offset);
}
template <unsigned V>
void STDMETHODCALLTYPE DrawInstancedIndirectHook(ID3D11DeviceContext* c, ID3D11Buffer* args, UINT offset) {
    if (t_recording != nullptr && c == gContext) RecordUnsupported(*t_recording, kDrawInstancedIndirect, c, _ReturnAddress());
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Buffer*, UINT)>(kDrawInstancedIndirect, V)(c, args, offset);
}
template <unsigned V>
void STDMETHODCALLTYPE DispatchHook(ID3D11DeviceContext* c, UINT x, UINT y, UINT z) {
    ComputeCall const call(c == gContext);
    if (call.recording != nullptr) {
        auto* const a = RecordStruct<DispatchArgs>(*call.recording, Op::Dispatch);
        *a = {x, y, z};
    }
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT)>(kDispatch, V)(c, x, y, z);
}
template <unsigned V>
void STDMETHODCALLTYPE DispatchIndirectHook(ID3D11DeviceContext* c, ID3D11Buffer* args, UINT offset) {
    ComputeCall const call(c == gContext);
    if (call.recording != nullptr) {
        auto* const a = RecordStruct<DispatchIndirectArgs>(*call.recording, Op::DispatchIndirect);
        *a = {args, offset};
        Hold(args);
    }
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Buffer*, UINT)>(kDispatchIndirect, V)(c, args, offset);
}
template <unsigned V>
void STDMETHODCALLTYPE CopyStructureCountHook(ID3D11DeviceContext* c, ID3D11Buffer* dst, UINT offset, ID3D11UnorderedAccessView* src) {
    if (t_recording != nullptr && c == gContext) RecordUnsupported(*t_recording, kCopyStructureCount, c, _ReturnAddress());
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Buffer*, UINT, ID3D11UnorderedAccessView*)>(kCopyStructureCount, V)(c, dst, offset, src);
}
template <unsigned V>
void STDMETHODCALLTYPE ClearUnorderedAccessViewUintHook(ID3D11DeviceContext* c, ID3D11UnorderedAccessView* view, UINT const values[4]) {
    ComputeCall const call(c == gContext);
    if (call.recording != nullptr) {
        auto* const a = RecordStruct<ClearUintArgs>(*call.recording, Op::ClearUnorderedAccessViewUint);
        a->view = view;
        std::memcpy(a->values, values, sizeof(a->values));
        Hold(view);
    }
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11UnorderedAccessView*, UINT const*)>(kClearUnorderedAccessViewUint, V)(c, view, values);
}
template <unsigned V>
void STDMETHODCALLTYPE ClearUnorderedAccessViewFloatHook(ID3D11DeviceContext* c, ID3D11UnorderedAccessView* view, FLOAT const values[4]) {
    if (t_recording != nullptr && c == gContext) RecordUnsupported(*t_recording, kClearUnorderedAccessViewFloat, c, _ReturnAddress(), view);
    NextV<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11UnorderedAccessView*, FLOAT const*)>(kClearUnorderedAccessViewFloat, V)(c, view, values);
}
void STDMETHODCALLTYPE SetResourceMinLODHook(ID3D11DeviceContext* c, ID3D11Resource* resource, FLOAT lod) {
    if (t_recording != nullptr && c == gContext) RecordUnsupported(*t_recording, kSetResourceMinLOD, c, _ReturnAddress());
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, FLOAT)>(kSetResourceMinLOD)(c, resource, lod);
}
void STDMETHODCALLTYPE ExecuteCommandListHook(ID3D11DeviceContext* c, ID3D11CommandList* list, BOOL restore) {
    if (t_recording != nullptr && c == gContext) RecordUnsupported(*t_recording, kExecuteCommandList, c, _ReturnAddress());
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11CommandList*, BOOL)>(kExecuteCommandList)(c, list, restore);
}
void STDMETHODCALLTYPE CSSetUnorderedAccessViewsHook(ID3D11DeviceContext* c, UINT start, UINT count,
    ID3D11UnorderedAccessView* const* views, UINT const* initialCounts) {
    if (t_recording != nullptr && c == gContext) {
        // FXAA binds live compute resources as well as unbinding them. Preserve explicit counter resets,
        // UINT(-1) (keep), a null counts array, and the original slot count even for a null views array.
        auto* const a = RecordStruct<UavArgs>(*t_recording, Op::CSSetUnorderedAccessViews, 0,
            static_cast<std::uint16_t>(count), count * sizeof(void*) + (initialCounts ? count * sizeof(UINT) : 0));
        *a = {start, views != nullptr, initialCounts != nullptr};
        auto** const recordedViews = reinterpret_cast<void**>(a + 1);
        for (UINT i = 0; i < count; ++i) {
            recordedViews[i] = views ? views[i] : nullptr;
            Hold(recordedViews[i]);
        }
        if (initialCounts != nullptr && count != 0) {
            std::memcpy(recordedViews + count, initialCounts, count * sizeof(UINT));
        }
        ElideForget();   // the runtime unbinds a UAV's resource from every input slot (shader resources, buffers)
    }
    Next<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11UnorderedAccessView* const*, UINT const*)>(
        kCSSetUnorderedAccessViews)(c, start, count, views, initialCounts);
}

struct HookEntry {
    unsigned slot;
    void* function;
};
// The entries an overlay (the EA app's, by its private copy of the context's vtable) puts back to d3d11's own at
// every Present (research/37, experiment 6: every draw, clear, copy and dispatch): hooked inline on d3d11's
// functions, below Halcyon's own inline hooks on seven of them, where nothing rewrites them.
constexpr unsigned kVolatileSlots[] = {kDrawIndexed, kDraw, kDrawIndexedInstanced, kDrawInstanced, kDrawAuto,
    kUpdateSubresource, kClearRenderTargetView, kClearDepthStencilView, kCopyResource, kCopySubresourceRegion,
    kResolveSubresource, kGenerateMips, kDrawIndexedInstancedIndirect, kDrawInstancedIndirect, kDispatch,
    kDispatchIndirect, kCopyStructureCount, kClearUnorderedAccessViewUint, kClearUnorderedAccessViewFloat};
struct VariantHook {
    unsigned slot;
    void* fn[kVariants];
};
#define MEVR_VARIANTS(slot, name) {slot, {reinterpret_cast<void*>(&name<0>), reinterpret_cast<void*>(&name<1>), reinterpret_cast<void*>(&name<2>)}}
VariantHook const kVariantHooks[] = {
    MEVR_VARIANTS(kClearRenderTargetView, ClearRenderTargetViewHook),
    MEVR_VARIANTS(kCopyResource, CopyResourceHook),
    MEVR_VARIANTS(kCopySubresourceRegion, CopySubresourceRegionHook),
    MEVR_VARIANTS(kResolveSubresource, ResolveSubresourceHook),
    MEVR_VARIANTS(kGenerateMips, GenerateMipsHook),
    MEVR_VARIANTS(kDrawIndexedInstancedIndirect, DrawIndexedInstancedIndirectHook),
    MEVR_VARIANTS(kDrawInstancedIndirect, DrawInstancedIndirectHook),
    MEVR_VARIANTS(kDispatch, DispatchHook),
    MEVR_VARIANTS(kDispatchIndirect, DispatchIndirectHook),
    MEVR_VARIANTS(kCopyStructureCount, CopyStructureCountHook),
    MEVR_VARIANTS(kClearUnorderedAccessViewUint, ClearUnorderedAccessViewUintHook),
    MEVR_VARIANTS(kClearUnorderedAccessViewFloat, ClearUnorderedAccessViewFloatHook),
};
#undef MEVR_VARIANTS
VariantHook const* FindVariant(unsigned slot) {
    for (VariantHook const& v : kVariantHooks) {
        if (v.slot == slot) {
            return &v;
        }
    }
    return nullptr;
}
hook::Context* gHooks = nullptr;

bool Volatile(unsigned slot) {
    for (unsigned const v : kVolatileSlots) {
        if (v == slot) {
            return true;
        }
    }
    return false;
}
bool gInlineSlot[kSlots]{};  // hooked inline: never in the vtable, never re-taken
void* gAttachSlot[kSlots]{};  // what the vtable held at Attach (research/37, experiment 6: which function the calls reach)
HookEntry const kHooks[] = {
    {kVSSetConstantBuffers, reinterpret_cast<void*>(&SetConstantBuffersHook<kVSSetConstantBuffers, VS>)},
    {kPSSetConstantBuffers, reinterpret_cast<void*>(&SetConstantBuffersHook<kPSSetConstantBuffers, PS>)},
    {kGSSetConstantBuffers, reinterpret_cast<void*>(&SetConstantBuffersHook<kGSSetConstantBuffers, GS>)},
    {kHSSetConstantBuffers, reinterpret_cast<void*>(&SetConstantBuffersHook<kHSSetConstantBuffers, HS>)},
    {kDSSetConstantBuffers, reinterpret_cast<void*>(&SetConstantBuffersHook<kDSSetConstantBuffers, DS>)},
    {kCSSetConstantBuffers, reinterpret_cast<void*>(&SetConstantBuffersHook<kCSSetConstantBuffers, CS>)},
    {kPSSetShaderResources, reinterpret_cast<void*>(&SetShaderResourcesHook<kPSSetShaderResources, PS>)},
    {kVSSetShaderResources, reinterpret_cast<void*>(&SetShaderResourcesHook<kVSSetShaderResources, VS>)},
    {kGSSetShaderResources, reinterpret_cast<void*>(&SetShaderResourcesHook<kGSSetShaderResources, GS>)},
    {kHSSetShaderResources, reinterpret_cast<void*>(&SetShaderResourcesHook<kHSSetShaderResources, HS>)},
    {kDSSetShaderResources, reinterpret_cast<void*>(&SetShaderResourcesHook<kDSSetShaderResources, DS>)},
    {kCSSetShaderResources, reinterpret_cast<void*>(&SetShaderResourcesHook<kCSSetShaderResources, CS>)},
    {kPSSetSamplers, reinterpret_cast<void*>(&SetSamplersHook<kPSSetSamplers, PS>)},
    {kVSSetSamplers, reinterpret_cast<void*>(&SetSamplersHook<kVSSetSamplers, VS>)},
    {kGSSetSamplers, reinterpret_cast<void*>(&SetSamplersHook<kGSSetSamplers, GS>)},
    {kHSSetSamplers, reinterpret_cast<void*>(&SetSamplersHook<kHSSetSamplers, HS>)},
    {kDSSetSamplers, reinterpret_cast<void*>(&SetSamplersHook<kDSSetSamplers, DS>)},
    {kCSSetSamplers, reinterpret_cast<void*>(&SetSamplersHook<kCSSetSamplers, CS>)},
    {kPSSetShader, reinterpret_cast<void*>(&SetShaderHook<kPSSetShader, PS, ID3D11PixelShader>)},
    {kVSSetShader, reinterpret_cast<void*>(&SetShaderHook<kVSSetShader, VS, ID3D11VertexShader>)},
    {kGSSetShader, reinterpret_cast<void*>(&SetShaderHook<kGSSetShader, GS, ID3D11GeometryShader>)},
    {kHSSetShader, reinterpret_cast<void*>(&SetShaderHook<kHSSetShader, HS, ID3D11HullShader>)},
    {kDSSetShader, reinterpret_cast<void*>(&SetShaderHook<kDSSetShader, DS, ID3D11DomainShader>)},
    {kCSSetShader, reinterpret_cast<void*>(&SetShaderHook<kCSSetShader, CS, ID3D11ComputeShader>)},
    {kDrawIndexed, reinterpret_cast<void*>(&DrawIndexedHook)},
    {kDraw, reinterpret_cast<void*>(&DrawHook)},
    {kDrawIndexedInstanced, reinterpret_cast<void*>(&DrawIndexedInstancedHook)},
    {kDrawInstanced, reinterpret_cast<void*>(&DrawInstancedHook)},
    {kDrawAuto, reinterpret_cast<void*>(&DrawAutoHook)},
    {kMap, reinterpret_cast<void*>(&MapHook)},
    {kUnmap, reinterpret_cast<void*>(&UnmapHook)},
    {kUpdateSubresource, reinterpret_cast<void*>(&UpdateSubresourceHook)},
    {kIASetInputLayout, reinterpret_cast<void*>(&IASetInputLayoutHook)},
    {kIASetVertexBuffers, reinterpret_cast<void*>(&IASetVertexBuffersHook)},
    {kIASetIndexBuffer, reinterpret_cast<void*>(&IASetIndexBufferHook)},
    {kIASetPrimitiveTopology, reinterpret_cast<void*>(&IASetPrimitiveTopologyHook)},
    {kBegin, reinterpret_cast<void*>(&BeginHook)},
    {kEnd, reinterpret_cast<void*>(&EndHook)},
    {kSetPredication, reinterpret_cast<void*>(&SetPredicationHook)},
    {kOMSetRenderTargets, reinterpret_cast<void*>(&OMSetRenderTargetsHook)},
    {kOMSetBlendState, reinterpret_cast<void*>(&OMSetBlendStateHook)},
    {kOMSetDepthStencilState, reinterpret_cast<void*>(&OMSetDepthStencilStateHook)},
    {kRSSetState, reinterpret_cast<void*>(&RSSetStateHook)},
    {kRSSetViewports, reinterpret_cast<void*>(&RSSetViewportsHook)},
    {kRSSetScissorRects, reinterpret_cast<void*>(&RSSetScissorRectsHook)},
    {kClearRenderTargetView, reinterpret_cast<void*>(&ClearRenderTargetViewHook<0>)},
    {kClearDepthStencilView, reinterpret_cast<void*>(&ClearDepthStencilViewHook)},
    {kCopyResource, reinterpret_cast<void*>(&CopyResourceHook<0>)},
    {kCopySubresourceRegion, reinterpret_cast<void*>(&CopySubresourceRegionHook<0>)},
    {kResolveSubresource, reinterpret_cast<void*>(&ResolveSubresourceHook<0>)},
    {kGenerateMips, reinterpret_cast<void*>(&GenerateMipsHook<0>)},
    {kOMSetRenderTargetsAndUnorderedAccessViews, reinterpret_cast<void*>(&OMSetRenderTargetsAndUnorderedAccessViewsHook)},
    {kSOSetTargets, reinterpret_cast<void*>(&SOSetTargetsHook)},
    {kDrawIndexedInstancedIndirect, reinterpret_cast<void*>(&DrawIndexedInstancedIndirectHook<0>)},
    {kDrawInstancedIndirect, reinterpret_cast<void*>(&DrawInstancedIndirectHook<0>)},
    {kDispatch, reinterpret_cast<void*>(&DispatchHook<0>)},
    {kDispatchIndirect, reinterpret_cast<void*>(&DispatchIndirectHook<0>)},
    {kCopyStructureCount, reinterpret_cast<void*>(&CopyStructureCountHook<0>)},
    {kClearUnorderedAccessViewUint, reinterpret_cast<void*>(&ClearUnorderedAccessViewUintHook<0>)},
    {kClearUnorderedAccessViewFloat, reinterpret_cast<void*>(&ClearUnorderedAccessViewFloatHook<0>)},
    {kSetResourceMinLOD, reinterpret_cast<void*>(&SetResourceMinLODHook)},
    {kExecuteCommandList, reinterpret_cast<void*>(&ExecuteCommandListHook)},
    {kCSSetUnorderedAccessViews, reinterpret_cast<void*>(&CSSetUnorderedAccessViewsHook)},
};

// The file name (lower case) of the module an address lies in; "" for none (a heap or a hook library's trampoline).
std::string ModuleNameOf(void const* address) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            static_cast<LPCWSTR>(address), &module) || module == nullptr) {
        return {};
    }
    wchar_t path[MAX_PATH]{};
    DWORD const n = GetModuleFileNameW(module, path, MAX_PATH);
    if (n == 0) {
        return {};
    }
    std::wstring name(path, n);
    std::size_t const slash = name.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        name.erase(0, slash + 1);
    }
    std::string out;
    for (wchar_t const c : name) {
        out += static_cast<char>(c < 128 ? std::tolower(static_cast<int>(c)) : '?');
    }
    return out;
}

// ---- Halcyon's seams: the calls our hooks didn't see ---------------------------------------------------------

bool NoteWanted(ID3D11DeviceContext* c) {
    if (t_recording == nullptr || t_viaOurs != 0 || c != gContext) {
        return false;
    }
    gNotedByHalcyon.fetch_add(1, std::memory_order_relaxed);
    return true;
}

} // namespace

void NoteDrawIndexed(ID3D11DeviceContext* c, unsigned indexCount, unsigned startIndex, int baseVertex) {
    if (!NoteWanted(c)) return;
    auto* const a = RecordStruct<DrawIndexedArgs>(*t_recording, Op::DrawIndexed);
    *a = {indexCount, startIndex, baseVertex};
    ++t_recording->draws;
    TapRecordedDraw(c);   // research/78
}
void NoteDraw(ID3D11DeviceContext* c, unsigned vertexCount, unsigned startVertex) {
    if (!NoteWanted(c)) return;
    auto* const a = RecordStruct<DrawArgs>(*t_recording, Op::Draw);
    *a = {vertexCount, startVertex};
    ++t_recording->draws;
    TapRecordedDraw(c);   // research/78
}
void NoteDrawIndexedInstanced(ID3D11DeviceContext* c, unsigned indexCountPerInstance, unsigned instanceCount,
    unsigned startIndex, int baseVertex, unsigned startInstance) {
    if (!NoteWanted(c)) return;
    auto* const a = RecordStruct<DrawIndexedInstancedArgs>(*t_recording, Op::DrawIndexedInstanced);
    *a = {indexCountPerInstance, instanceCount, startIndex, baseVertex, startInstance};
    ++t_recording->draws;
    TapRecordedDraw(c);   // research/78
}
void NoteDrawInstanced(ID3D11DeviceContext* c, unsigned vertexCountPerInstance, unsigned instanceCount,
    unsigned startVertex, unsigned startInstance) {
    if (!NoteWanted(c)) return;
    auto* const a = RecordStruct<DrawInstancedArgs>(*t_recording, Op::DrawInstanced);
    *a = {vertexCountPerInstance, instanceCount, startVertex, startInstance};
    ++t_recording->draws;
    TapRecordedDraw(c);   // research/78
}
void NoteDrawAuto(ID3D11DeviceContext* c) {
    if (!NoteWanted(c)) return;
    Reserve(*t_recording, Op::DrawAuto, 0, 0, 0);
    ++t_recording->draws;
}
void NoteUpdateSubresource(ID3D11DeviceContext* c, ID3D11Resource* resource, unsigned subresource, D3D11_BOX const* box,
    void const* data, unsigned rowPitch, unsigned depthPitch) {
    if (!NoteWanted(c)) return;
    RecordUpdate(*t_recording, resource, subresource, box, data, rowPitch, depthPitch);
}
void NoteClearDepthStencilView(ID3D11DeviceContext* c, ID3D11DepthStencilView* view, unsigned flags, float depth,
    unsigned char stencil) {
    if (!NoteWanted(c)) {
        if (t_recording == nullptr && t_armed != nullptr && t_viaOurs == 0 && c == gContext && (flags & D3D11_CLEAR_DEPTH) != 0) {
            t_armed->NoteArmedDepthClear(view, flags, depth, stencil);
            Hold(view);
        }
        return;
    }
    auto* const a = RecordStruct<ClearDepthArgs>(*t_recording, Op::ClearDepthStencilView);
    *a = {view, flags, depth, stencil};
    Hold(view);
    if ((flags & D3D11_CLEAR_DEPTH) != 0) {
        if (t_recording->tail != SIZE_MAX) {
            t_recording->NoteTailDepthClear(view, flags);
        } else if (c == gContext) {
            t_recording->NoteArmedDepthClear(view, flags, depth, stencil);
        }
    }
    if (t_recording == &gStreams[0]) {
        TapDepthClear(c, view, flags, depth, 0);   // research/78: Halcyon's hook runs before the real clear
    }
}

void SetDepthClearTap(DepthClearTap tap) {
    gDepthClearTap.store(tap, std::memory_order_relaxed);
}

void SetDepthDrawTap(DepthDrawTap tap) {
    gDepthDrawTap.store(tap, std::memory_order_relaxed);
}

void SetQueryTap(QueryTap tap) {
    gQueryTap.store(tap, std::memory_order_relaxed);
}

void SetElide(bool on) {
    gElideWanted.store(on, std::memory_order_relaxed);
}

namespace {

// ---- The substitution: first-eye view bytes -> second-eye view bytes, by 16-byte chunk -------------------------

ViewLayout gLayout;
std::atomic<std::uint64_t> gMatrixSubstitutions{0};
std::atomic<std::uint64_t> gMatrixHits[4]{};   // per matrix kind: TVP, TVP transposed, inverse, inverse transposed
std::atomic<bool> gInversePair{true};
int gInverseChecked = 0;  // 0 not yet, 1 an inverse was found, -1 none (no inverse pair then)
std::size_t gInverseAt = SIZE_MAX;  // where it was found in the captured view bytes

// T(t) x M for row vectors: rows 0-2 of M unchanged, row 3 += t.x row0 + t.y row1 + t.z row2.
void TranslateRows(float const* m, float const* t, float* out) {
    std::memcpy(out, m, sizeof(float) * 16);
    for (int c = 0; c < 4; ++c) {
        out[12 + c] = m[12 + c] + t[0] * m[c] + t[1] * m[4 + c] + t[2] * m[8 + c];
    }
}
// M x T(u) for row vectors: every row r gets r.xyz += r.w * u.
void TranslateCols(float const* m, float const* u, float* out) {
    std::memcpy(out, m, sizeof(float) * 16);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 3; ++c) {
            out[r * 4 + c] = m[r * 4 + c] + m[r * 4 + 3] * u[c];
        }
    }
}
void Transpose(float const* m, float* out) {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            out[c * 4 + r] = m[r * 4 + c];
        }
    }
}
// ---- The second eye's screen-space matrices (research/37, "The right eye's shadows", 2026-11-11) -------------------
// The pixel shaders that take ScreenToShadowMatrix or ScreenToWorld (a 4x4 each, CPU-built from the first eye's view:
// core/vr/ScreenMatrix), by shader object, sorted; replaced whole (copy on write) when a shader is created.
namespace screen_matrix = mevr::vr::screen_matrix;
struct ScreenVar {
    std::uint32_t slot = 0, offset = 0;
    bool rows = true;    // stored as the engine's rows (else transposed)
    bool world = false;  // ScreenToWorld (the self-check's subject), else ScreenToShadowMatrix
};
struct ScreenShader {
    void* shader = nullptr;
    std::uint8_t count = 0;
    ScreenVar vars[4];
};
using ScreenShaders = std::vector<ScreenShader>;
std::mutex gScreenShadersMutex;
std::shared_ptr<ScreenShaders const> gScreenShaders = std::make_shared<ScreenShaders const>();
std::atomic<std::uint64_t> gScreenShaderCount{0}, gScreenShadowShaders{0}, gScreenWorldShaders{0};
std::atomic<std::uint64_t> gScreenPatched{0}, gScreenMissed{0};
std::atomic<bool> gScreenMatricesOn{true};
// This replay's C (render thread; built with the substitution), and the self-check's two candidate forms of the first
// eye's ScreenToWorld: S1 x Inv(TVP1) (translated world) and S1 x Inv(TVP1) x T(-pvt1) (world).
std::optional<screen_matrix::Mat4> gScreenFix;
std::optional<screen_matrix::Mat4> gScreenModelTranslated, gScreenModelWorld;
std::array<float, 16> gScreenTvp1{};   // the first eye's translated view-projection and pre-view translation
std::array<float, 3> gScreenPvt1{};    // of this replay (for the self-check's log)
std::string gScreenModelVerdict;   // set once, under gScreenShadersMutex
bool gScreenModelChecked = false;

bool WantScreenMatrix(std::string_view name) {
    return name == "ScreenToShadowMatrix" || name == "ScreenToWorld";
}

std::shared_ptr<ScreenShaders const> ScreenShadersNow() {
    std::lock_guard<std::mutex> const lock(gScreenShadersMutex);
    return gScreenShaders;
}

ScreenShader const* FindScreenShader(ScreenShaders const& all, void* shader) {
    auto const it = std::lower_bound(all.begin(), all.end(), shader,
        [](ScreenShader const& s, void* p) { return s.shader < p; });
    return it != all.end() && it->shader == shader ? &*it : nullptr;
}

// The correction and the self-check's forms for this replay's views (both as uploaded, rows).
void BuildScreenFix(float const* tvp1, float const* tvp2, float const* pvt1, float const* pvt2) {
    screen_matrix::Mat4 a{}, b{};
    std::memcpy(a.data(), tvp1, 64);
    std::memcpy(b.data(), tvp2, 64);
    gScreenFix = screen_matrix::SecondEyeCorrection(a, b, pvt1, pvt2);
    std::memcpy(gScreenTvp1.data(), tvp1, 64);
    std::memcpy(gScreenPvt1.data(), pvt1, 12);
    auto const s1 = screen_matrix::ScreenToClip(a);
    auto const inv1 = screen_matrix::Inverse(a);
    if (s1 && inv1) {
        gScreenModelTranslated = screen_matrix::Multiply(*s1, *inv1);
        screen_matrix::Mat4 back{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -pvt1[0], -pvt1[1], -pvt1[2], 1};
        gScreenModelWorld = screen_matrix::Multiply(*gScreenModelTranslated, back);
    } else {
        gScreenModelTranslated.reset();
        gScreenModelWorld.reset();
    }
}

// The largest difference relative to the matrix's own size, `m` as uploaded (rows or transposed).
float ScreenModelDiff(screen_matrix::Mat4 const& model, float const* m, bool rows) {
    float scale = 1e-6f, diff = 0.0f;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            float const want = model[r * 4 + c];
            float const got = rows ? m[r * 4 + c] : m[c * 4 + r];
            scale = std::fmax(scale, std::fabs(want));
            diff = std::fmax(diff, std::fabs(want - got));
        }
    }
    return diff / scale;
}

bool NearIdentity(float const* a, float const* b) {  // a x b ~ I
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            float v = 0.0f;
            for (int k = 0; k < 4; ++k) {
                v += a[r * 4 + k] * b[k * 4 + c];
            }
            if (std::abs(v - (r == c ? 1.0f : 0.0f)) > 1e-2f) {
                return false;
            }
        }
    }
    return true;
}

struct Substitution {
    struct Entry {
        std::uint8_t key[16];
        std::uint8_t value[16];
        bool used = false;
        std::uint16_t matrix = 0;  // 0: a 16-byte chunk; else 1 + the index of the 64-byte matrix this is the first row of
    };
    struct Matrix {
        std::uint8_t key[64];
        std::uint8_t value[64];
        unsigned used = 0;
        char const* what = "";
    };
    std::vector<Entry> entries;
    std::vector<Matrix> matrices;
    std::vector<std::uint16_t> index;  // open addressing over the first 12 bytes; 0 = empty, else entry + 1
    std::vector<std::uint8_t> filter;  // one bit per hash of the first 4 bytes

    static std::uint32_t Hash12(std::uint8_t const* p) {
        std::uint32_t a, b, c;
        std::memcpy(&a, p, 4);
        std::memcpy(&b, p + 4, 4);
        std::memcpy(&c, p + 8, 4);
        std::uint32_t h = a * 0x9E3779B1u;
        h ^= b + 0x7F4A7C15u + (h << 6) + (h >> 2);
        h ^= c + 0x85EBCA6Bu + (h << 6) + (h >> 2);
        return h;
    }
    static std::uint32_t Hash4(std::uint8_t const* p) {
        std::uint32_t a;
        std::memcpy(&a, p, 4);
        return (a * 0x9E3779B1u) >> 16;
    }
    static bool Trivial(std::uint8_t const* p) {  // all zero, or (0, 0, 0, 1)-like rows: never eye-dependent
        float f[3];
        std::memcpy(f, p, 12);
        return f[0] == 0.0f && f[1] == 0.0f && f[2] == 0.0f;
    }

    void Add(std::uint8_t const* key, std::uint8_t const* value) {
        if (Trivial(key) || std::memcmp(key, value, 12) == 0) {
            return;  // a difference in the 4th float only, or a key too common to be safe
        }
        for (Entry const& e : entries) {
            if (std::memcmp(e.key, key, 16) == 0) {
                return;  // a matrix's first row among them: the matrix takes precedence
            }
        }
        Entry e{};
        std::memcpy(e.key, key, 16);
        std::memcpy(e.value, value, 16);
        entries.push_back(e);
    }

    // A whole 4x4 (64 bytes, row-major as found) replaced by another where it is uploaded: the first row is the
    // index key, the rest is checked on a match.
    void AddMatrix(float const* key, float const* value, char const* what) {
        auto const* const k = reinterpret_cast<std::uint8_t const*>(key);
        if (Trivial(k)) {
            return;
        }
        for (Matrix const& m : matrices) {
            if (std::memcmp(m.key, k, 64) == 0) {
                return;
            }
        }
        Matrix m{};
        std::memcpy(m.key, k, 64);
        std::memcpy(m.value, value, 64);
        m.what = what;
        matrices.push_back(m);
        Entry e{};
        std::memcpy(e.key, k, 16);
        std::memcpy(e.value, k, 16);
        e.matrix = static_cast<std::uint16_t>(matrices.size());
        entries.push_back(e);
    }

    // The per-view matrices (research/37, experiment 6): the first eye's translated view-projection, wherever it is
    // uploaded, becomes T(pvt2 - pvt1) x TVP2: the first eye's translated geometry seen by the second eye's view;
    // its inverse becomes InvTVP2 x T(pvt1 - pvt2). Both as uploaded (rows) and transposed (columns).
    void BuildMatrices(std::uint8_t const* a, std::uint8_t const* b, std::size_t perView) {
        ViewLayout const& L = gLayout;
        if (L.translatedViewProjection == SIZE_MAX || L.preViewTranslation == SIZE_MAX ||
            L.translatedViewProjection + 64 > perView || L.preViewTranslation + 12 > perView) {
            return;
        }
        auto const* const tvp1 = reinterpret_cast<float const*>(a + L.translatedViewProjection);
        auto const* const tvp2 = reinterpret_cast<float const*>(b + L.translatedViewProjection);
        auto const* const pvt1 = reinterpret_cast<float const*>(a + L.preViewTranslation);
        auto const* const pvt2 = reinterpret_cast<float const*>(b + L.preViewTranslation);
        float const t[3] = {pvt2[0] - pvt1[0], pvt2[1] - pvt1[1], pvt2[2] - pvt1[2]};
        if (t[0] == 0.0f && t[1] == 0.0f && t[2] == 0.0f && std::memcmp(tvp1, tvp2, 64) == 0) {
            return;  // the same view: nothing to move
        }
        if (!gScreenFix) {
            BuildScreenFix(tvp1, tvp2, pvt1, pvt2);   // the first view's (one a frame in practice)
        }
        float sub[16], tvp1T[16], subT[16];
        TranslateRows(tvp2, t, sub);
        AddMatrix(tvp1, sub, "translated view-projection");
        Transpose(tvp1, tvp1T);
        Transpose(sub, subT);
        AddMatrix(tvp1T, subT, "translated view-projection, transposed");
        static unsigned sinceFailed = 0;
        if (gInverseChecked < 0 && ++sinceFailed >= 600) {
            gInverseChecked = 0;  // try again (the first view may have been the title screen's)
            sinceFailed = 0;
        }
        if (gInverseChecked == 0) {
            // The layout's guess first, then every 16-byte offset of the view: the matrix whose product with the
            // translated view-projection is the identity.
            gInverseAt = SIZE_MAX;
            if (L.invTranslatedViewProjection != SIZE_MAX && L.invTranslatedViewProjection + 64 <= perView &&
                NearIdentity(tvp1, reinterpret_cast<float const*>(a + L.invTranslatedViewProjection))) {
                gInverseAt = L.invTranslatedViewProjection;
            }
            for (std::size_t o = 0; gInverseAt == SIZE_MAX && o + 64 <= perView; o += 16) {
                if (NearIdentity(tvp1, reinterpret_cast<float const*>(a + o))) {
                    gInverseAt = o;
                }
            }
            gInverseChecked = gInverseAt != SIZE_MAX ? 1 : -1;
            if (gInverseAt != SIZE_MAX) {
                log::Info("draw replay: the inverse of the translated view-projection is at +{} of the captured view bytes{}",
                    gInverseAt, gInverseAt == L.invTranslatedViewProjection ? " (the layout's offset)" : " (found by search; the layout's offset was wrong)");
            } else {
                log::Info("draw replay: no matrix among the captured view bytes is the inverse of the translated view-projection: no inverse pair in the substitution");
            }
        }
        if (gInverseChecked < 0 || !gInversePair.load(std::memory_order_relaxed)) {
            return;
        }
        auto const* const inv1 = reinterpret_cast<float const*>(a + gInverseAt);
        auto const* const inv2 = reinterpret_cast<float const*>(b + gInverseAt);
        float const u[3] = {-t[0], -t[1], -t[2]};
        float invSub[16], inv1T[16], invSubT[16];
        TranslateCols(inv2, u, invSub);
        AddMatrix(inv1, invSub, "inverse translated view-projection");
        Transpose(inv1, inv1T);
        Transpose(invSub, invSubT);
        AddMatrix(inv1T, invSubT, "inverse translated view-projection, transposed");
    }

    void Build(ViewFields const& first, ViewFields const& second) {
        entries.clear();
        matrices.clear();
        gScreenFix.reset();
        if (first.bytes.size() != second.bytes.size() || first.perView == 0) {
            return;
        }
        std::size_t const n = first.bytes.size();
        std::uint8_t const* a = first.bytes.data();
        std::uint8_t const* b = second.bytes.data();
        for (int v = 0; v < first.views; ++v) {
            std::size_t const base = static_cast<std::size_t>(v) * first.perView;
            if (base + first.perView <= n) {
                BuildMatrices(a + base, b + base, first.perView);
            }
        }
        // Rows: every differing 16-byte chunk.
        for (std::size_t o = 0; o + 16 <= n; o += 16) {
            if (std::memcmp(a + o, b + o, 16) != 0) {
                Add(a + o, b + o);
            }
        }
        // Columns of any 4x4 that could start at a 16-byte boundary (shaders may take matrices transposed).
        for (std::size_t o = 0; o + 64 <= n; o += 16) {
            if (std::memcmp(a + o, b + o, 64) == 0) {
                continue;
            }
            for (std::size_t c = 0; c < 4; ++c) {
                std::uint8_t ca[16], cb[16];
                for (std::size_t r = 0; r < 4; ++r) {
                    std::memcpy(ca + r * 4, a + o + r * 16 + c * 4, 4);
                    std::memcpy(cb + r * 4, b + o + r * 16 + c * 4, 4);
                }
                if (std::memcmp(ca, cb, 16) != 0) {
                    Add(ca, cb);
                }
            }
        }
        std::size_t slots = 64;
        while (slots < entries.size() * 4) {
            slots *= 2;
        }
        index.assign(slots, 0);
        filter.assign(8192, 0);
        for (std::size_t i = 0; i < entries.size(); ++i) {
            std::uint32_t h = Hash12(entries[i].key) & (slots - 1);
            while (index[h] != 0) {
                h = (h + 1) & (slots - 1);
            }
            index[h] = static_cast<std::uint16_t>(i + 1);
            std::uint32_t const bit = Hash4(entries[i].key);
            filter[bit >> 3] |= static_cast<std::uint8_t>(1u << (bit & 7));
        }
    }

    // The entry whose first 12 bytes match, or null.
    Entry* Find(std::uint8_t const* chunk) {
        if (entries.empty()) {
            return nullptr;
        }
        std::uint32_t const bit = Hash4(chunk);
        if ((filter[bit >> 3] & (1u << (bit & 7))) == 0) {
            return nullptr;
        }
        std::size_t const slots = index.size();
        std::uint32_t h = Hash12(chunk) & (slots - 1);
        while (index[h] != 0) {
            Entry& e = entries[index[h] - 1];
            if (std::memcmp(e.key, chunk, 12) == 0) {
                return &e;
            }
            h = (h + 1) & (slots - 1);
        }
        return nullptr;
    }

    // Replaces in place; returns the chunks changed. A full 16-byte match takes the value whole, a 12-byte one
    // keeps the chunk's own 4th float. A matrix's first row checks the whole 64 bytes and replaces them.
    unsigned Apply(std::uint8_t* data, std::size_t size, unsigned* matrixHits = nullptr) {
        unsigned changed = 0;
        for (std::size_t o = 0; o + 16 <= size; o += 16) {
            Entry* const e = Find(data + o);
            if (e == nullptr) {
                continue;
            }
            if (e->matrix != 0) {
                Matrix& m = matrices[e->matrix - 1];
                if (o + 64 <= size && std::memcmp(data + o, m.key, 64) == 0) {
                    std::memcpy(data + o, m.value, 64);
                    ++m.used;
                    gMatrixHits[(e->matrix - 1) & 3].fetch_add(1, std::memory_order_relaxed);
                    e->used = true;
                    ++changed;
                    if (matrixHits != nullptr) {
                        ++*matrixHits;
                    }
                    o += 48;  // past the matrix: its other rows are not chunk keys
                }
                continue;
            }
            std::memcpy(data + o, e->value, std::memcmp(e->key + 12, data + o + 12, 4) == 0 ? 16 : 12);
            e->used = true;
            ++changed;
        }
        return changed;
    }
};

Substitution gSubstitution;
std::vector<std::uint8_t> gScratch;

// The replay's rect shift (research/37): while a replay goes to the right half, the width of the bound render target
// is looked up (cached per view), and a viewport, scissor or copy that addresses the left part of a target at least
// twice as wide as it is moves right by its own width.
thread_local bool t_rightHalf = false;
thread_local std::uint32_t t_boundTargetWidth = 0;
std::unordered_map<void*, std::uint32_t> gTargetWidths;   // RTV -> the texture's width (render thread)
std::atomic<std::uint64_t> gReplayedDraws{0};
std::atomic<std::uint64_t> gShiftedRects{0};

std::uint32_t TargetWidth(ID3D11RenderTargetView* view) {
    if (view == nullptr) {
        return 0;
    }
    auto const found = gTargetWidths.find(view);
    if (found != gTargetWidths.end()) {
        return found->second;
    }
    std::uint32_t width = 0;
    ID3D11Resource* resource = nullptr;
    view->GetResource(&resource);
    if (resource != nullptr) {
        ID3D11Texture2D* texture = nullptr;
        if (SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) && texture != nullptr) {
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            width = desc.Width;
            texture->Release();
        }
        resource->Release();
    }
    gTargetWidths.emplace(view, width);
    return width;
}
std::uint32_t ResourceWidth(ID3D11Resource* resource) {
    if (resource == nullptr) {
        return 0;
    }
    ID3D11Texture2D* texture = nullptr;
    std::uint32_t width = 0;
    if (SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) && texture != nullptr) {
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        width = desc.Width;
        texture->Release();
    }
    return width;
}

// ---- Walking a stream -----------------------------------------------------------------------------------------

struct Cursor {
    std::uint8_t const* at;
    std::uint8_t const* end;
    Header const* header = nullptr;
    std::uint8_t const* body = nullptr;
    bool Next() {
        if (at == nullptr || at + sizeof(Header) > end) {
            return false;
        }
        header = reinterpret_cast<Header const*>(at);
        body = at + sizeof(Header);
        at = body + header->size;
        return at <= end;
    }
};

Cursor TailOf(Stream const& s) {
    if (s.tail == SIZE_MAX || s.tail > s.bytes.size()) {
        return {nullptr, nullptr};
    }
    return {s.bytes.data() + s.tail, s.bytes.data() + s.bytes.size()};
}

bool Blocked(Stream const& s, std::string* why) {
    if (s.tail == SIZE_MAX) {
        if (why) *why = "no tail mark (the world DPG's light targets weren't seen)";
        return true;
    }
    if (s.unsupported != 0) {
        if (why) *why = std::format("{} unsupported call(s), first at vtable slot {}", s.unsupported, s.unsupportedSlot);
        return true;
    }
    if (s.bigUpdates != 0) {
        if (why) *why = std::format("{} buffer update(s) over {} KB", s.bigUpdates, kMaxRecordedUpdate >> 10);
        return true;
    }
    if (s.bigDiscardsUnshadowed != 0) {
        if (why) *why = std::format("{} dynamic buffer(s) over {} KB discarded inside the tail without a shadow copy (more than {} a frame, or no buffer for it)",
            s.bigDiscardsUnshadowed, kMaxRecordedMap >> 10, kShadowsPerBuffer);
        return true;
    }
    return false;
}

// Re-issues one recorded entry through the vtable's next entries. False if the entry is malformed.
// The engine's own constant buffers after the second eye (Codex's review and the owner's QA, 2026-11-06): the replay writes
// each substituted upload into the engine's buffer, so after it the buffer holds the SECOND eye's values while the engine's
// RHI still thinks it holds what it uploaded for the first eye, and it uploads a constant buffer again only when its own
// copy changed. Next frame, a draw whose constants the engine didn't re-upload ran with the other eye's matrices: objects
// dropped out or flickered one by one, depending on the view (a fire-lit floor, the arms after a look up and back). So the
// last FIRST-eye bytes of every buffer the replay changed are kept and written back at the replay's end.
struct ConstantRestore {
    ID3D11Resource* resource = nullptr;
    UINT subresource = 0;
    bool map = false;  // written through Map (WRITE_DISCARD) or UpdateSubresource
    bool hasBox = false;
    D3D11_BOX box{};
    UINT rowPitch = 0, depthPitch = 0;
    std::vector<std::uint8_t> bytes;
};
std::vector<ConstantRestore> gConstantRestores;   // the replay's (render thread; research/118: not thread_local)
std::atomic<std::uint64_t> gConstantsRestored{0};

bool SameBox(D3D11_BOX const& a, D3D11_BOX const& b) noexcept {
    return a.left == b.left && a.top == b.top && a.front == b.front &&
           a.right == b.right && a.bottom == b.bottom && a.back == b.back;
}

// Notes a constant upload of the replay: `original` the first eye's bytes, `changed` whether the substitution changed them.
// Keyed by {resource, subresource, hasBox, box}: a full-buffer write supersedes all entries for {resource, subresource},
// while disjoint partial-box updates coexist without clobbering each other's restore records.
void NoteConstantUpload(ID3D11Resource* resource, UINT subresource, bool map, bool hasBox, D3D11_BOX const* box, UINT rowPitch,
    UINT depthPitch, std::uint8_t const* original, std::size_t size, bool changed) {
    bool const boxed = hasBox && box != nullptr;
    if (!boxed) {
        gConstantRestores.erase(
            std::remove_if(gConstantRestores.begin(), gConstantRestores.end(),
                [&](ConstantRestore const& r) { return r.resource == resource && r.subresource == subresource; }),
            gConstantRestores.end());
        if (!changed) {
            return;
        }
        ConstantRestore entry;
        entry.resource = resource;
        entry.subresource = subresource;
        entry.map = map;
        entry.hasBox = false;
        entry.rowPitch = rowPitch;
        entry.depthPitch = depthPitch;
        entry.bytes.assign(original, original + size);
        gConstantRestores.push_back(std::move(entry));
        return;
    }
    auto it = std::find_if(gConstantRestores.begin(), gConstantRestores.end(), [&](ConstantRestore const& r) {
        return r.resource == resource && r.subresource == subresource && r.hasBox && SameBox(r.box, *box);
    });
    if (it != gConstantRestores.end()) {
        // Erase first so re-appending preserves chronological replay order across overlapping boxes.
        gConstantRestores.erase(it);
    }
    if (!changed) {
        bool const hasOther = std::any_of(gConstantRestores.begin(), gConstantRestores.end(),
            [&](ConstantRestore const& r) { return r.resource == resource && r.subresource == subresource; });
        if (!hasOther) {
            return;  // no earlier full or overlapping restore entry to shadow this unchanged slice
        }
    }
    ConstantRestore entry;
    entry.resource = resource;
    entry.subresource = subresource;
    entry.map = map;
    entry.hasBox = true;
    entry.box = *box;
    entry.rowPitch = rowPitch;
    entry.depthPitch = depthPitch;
    entry.bytes.assign(original, original + size);
    gConstantRestores.push_back(std::move(entry));
}

// Writes the first eye's bytes back into every constant buffer the replay left with the second eye's.
void RestoreConstants(ID3D11DeviceContext* c) {
    for (ConstantRestore const& r : gConstantRestores) {
        if (r.map) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            HRESULT const hr = Live<HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT,
                D3D11_MAPPED_SUBRESOURCE*)>(kMap)(c, r.resource, r.subresource, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
            if (SUCCEEDED(hr) && mapped.pData != nullptr) {
                std::memcpy(mapped.pData, r.bytes.data(), r.bytes.size());
                Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT)>(kUnmap)(c, r.resource, r.subresource);
                gConstantsRestored.fetch_add(1, std::memory_order_relaxed);
            }
        } else {
            Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_BOX const*, void const*, UINT, UINT)>(
                kUpdateSubresource)(c, r.resource, r.subresource, r.hasBox ? &r.box : nullptr, r.bytes.data(), r.rowPitch,
                r.depthPitch);
            gConstantsRestored.fetch_add(1, std::memory_order_relaxed);
        }
    }
    static bool logged = false;
    if (!logged && !gConstantRestores.empty()) {
        logged = true;
        log::Info("draw replay: put the first eye's bytes back in {} constant buffer(s) the second eye changed (logged once; "
                  "the engine re-uploads only what it changed itself)", gConstantRestores.size());
    }
    gConstantRestores.clear();
}

// The replay's view of the pixel stage for the screen-space matrices (render thread): its shader, its constant buffers,
// and each constant buffer's last upload in this replay (pointing into the recording, replayed once, changed in place).
struct ScreenUpload {
    std::uint8_t* data = nullptr;
    std::uint32_t size = 0, subresource = 0;
    bool map = false, patched = false;
    UpdateArgs const* update = nullptr;   // the UpdateSubresource's arguments (box, pitches), else a map
};
constexpr unsigned kPsBuffers = D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT;
struct ScreenTrack {
    bool on = false;
    std::shared_ptr<ScreenShaders const> shaders;
    void* ps = nullptr;
    void* cb[kPsBuffers] = {};
    // research/118 stage 1: each constant buffer's last upload, in a flat table cleared by generation (it was an
    // unordered_map insert per upload). A full table drops the upload: its draw keeps the first eye's matrices (screenMissed).
    struct Uploads {
        static constexpr unsigned kSlots = 1024;   // power of two; a replay touches a few dozen buffers
        std::array<void*, kSlots> key{};
        std::array<std::uint32_t, kSlots> gen{};
        std::array<ScreenUpload, kSlots> value{};
        std::uint32_t now = 1;
        unsigned used = 0;
        void clear() {
            ++now;
            used = 0;
        }
        // A multiplicative hash: the engine's constant buffers sit at evenly spaced addresses, and `p >> 4` masked to the
        // table piled them into a few long probe chains (research/118's first run: 2% of the render thread here).
        static unsigned Home(void* p) {
            return static_cast<unsigned>((static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(p) >> 4) * 0x9E3779B97F4A7C15ull) >> 54);
        }
        ScreenUpload* Find(void* p) {
            for (unsigned i = Home(p), n = 0; n < kSlots && gen[i] == now; i = (i + 1) & (kSlots - 1), ++n) {
                if (key[i] == p) {
                    return &value[i];
                }
            }
            return nullptr;
        }
        ScreenUpload* Slot(void* p) {
            unsigned i = Home(p);
            for (unsigned n = 0; n < kSlots && gen[i] == now; i = (i + 1) & (kSlots - 1), ++n) {
                if (key[i] == p) {
                    return &value[i];
                }
            }
            if (used >= kSlots * 3 / 4) {
                return nullptr;
            }
            ++used;
            key[i] = p;
            gen[i] = now;
            return &value[i];
        }
    } uploads;
};
ScreenTrack gReplayScreen;   // the replay's (render thread; research/118: not thread_local)

// Before the tail: on only with a correction for these views and shaders to apply it to; the stage as it stands.
void ScreenBegin(ID3D11DeviceContext* c) {
    gReplayScreen.uploads.clear();
    gReplayScreen.ps = nullptr;
    std::fill(std::begin(gReplayScreen.cb), std::end(gReplayScreen.cb), nullptr);
    gReplayScreen.shaders = ScreenShadersNow();
    gReplayScreen.on = gScreenMatricesOn.load(std::memory_order_relaxed) && gScreenFix.has_value() && !gReplayScreen.shaders->empty();
    if (!gReplayScreen.on) {
        return;
    }
    ID3D11PixelShader* ps = nullptr;
    c->PSGetShader(&ps, nullptr, nullptr);
    gReplayScreen.ps = ps;
    if (ps != nullptr) {
        ps->Release();   // only compared, never used
    }
    ID3D11Buffer* buffers[kPsBuffers] = {};
    c->PSGetConstantBuffers(0, kPsBuffers, buffers);
    for (unsigned i = 0; i < kPsBuffers; ++i) {
        gReplayScreen.cb[i] = buffers[i];
        if (buffers[i] != nullptr) {
            buffers[i]->Release();
        }
    }
}

// Every entry before it is issued: the pixel stage's shader and constant buffers.
void ScreenNoteState(Header const& h, std::uint8_t const* body) {
    if (h.stage != 1) {   // PS
        return;
    }
    auto const* const p = reinterpret_cast<Pointers const*>(body);
    if (h.op == Op::SetShader) {
        gReplayScreen.ps = p->ptrs[0];
    } else if (h.op == Op::SetConstantBuffers) {
        for (unsigned i = 0; i < h.n && p->start + i < kPsBuffers; ++i) {
            gReplayScreen.cb[p->start + i] = p->ptrs[i];
        }
    }
}

// After an upload is issued: the buffer's newest bytes in this replay.
void ScreenNoteUpload(Header const& h, std::uint8_t const* body) {
    if (h.op == Op::Unmap) {
        auto const* const a = reinterpret_cast<UnmapArgs const*>(body);
        if (a->kind != 1 || a->dataSize == 0) {
            return;
        }
        ScreenUpload* const u = gReplayScreen.uploads.Slot(a->resource);
        if (u == nullptr) {
            return;
        }
        *u = ScreenUpload{const_cast<std::uint8_t*>(reinterpret_cast<std::uint8_t const*>(a + 1)), a->dataSize, a->subresource, true,
                          false, nullptr};
    } else if (h.op == Op::UpdateSubresource) {
        auto const* const a = reinterpret_cast<UpdateArgs const*>(body);
        if (a->kind != 1 || a->dataSize == 0) {
            return;
        }
        ScreenUpload* const u = gReplayScreen.uploads.Slot(a->resource);
        if (u == nullptr) {
            return;
        }
        *u = ScreenUpload{const_cast<std::uint8_t*>(reinterpret_cast<std::uint8_t const*>(a + 1)), a->dataSize, a->subresource, false,
                          false, a};
    }
}

// The self-check, once a session: which form the first eye's ScreenToWorld has. Logged; the correction holds for any
// composite S1 x Inv(TVP1) x R, so a mismatch says the assumed S is wrong (and so the correction).
std::string MatrixText(float const* m, bool rows) {
    std::string out;
    for (int r = 0; r < 4; ++r) {
        out += r == 0 ? "[" : " [";
        for (int c = 0; c < 4; ++c) {
            out += std::format("{}{:.6g}", c == 0 ? "" : " ", rows ? m[r * 4 + c] : m[c * 4 + r]);
        }
        out += "]";
    }
    return out;
}

int gScreenModelLogs = 0;   // the self-check's matrices logged so far (render thread; a few a session)

void ScreenCheckModel(float const* m, bool rows) {
    if (!gScreenModelTranslated || !gScreenModelWorld) {
        return;
    }
    float const translated = ScreenModelDiff(*gScreenModelTranslated, m, rows);
    float const world = ScreenModelDiff(*gScreenModelWorld, m, rows);
    // The matrices themselves, the first few times (research/37, 2026-11-13: the owner's session said NEITHER, with
    // the shadows still the first eye's; the numbers say which S or R the engine used).
    if (gScreenModelLogs < 4) {
        ++gScreenModelLogs;
        log::Info("draw replay: self-check {}: ScreenToWorld as uploaded {}; S1 x Inv(TVP1) {}; with T(-pvt1) {}; off by {:.2e} "
                  "and {:.2e}; TVP1 {}; pvt1 ({:.6g}, {:.6g}, {:.6g})", gScreenModelLogs, MatrixText(m, rows),
            MatrixText(gScreenModelTranslated->data(), true), MatrixText(gScreenModelWorld->data(), true), translated, world,
            MatrixText(gScreenTvp1.data(), true), gScreenPvt1[0], gScreenPvt1[1], gScreenPvt1[2]);
    }
    if (gScreenModelChecked) {
        return;
    }
    gScreenModelChecked = true;
    std::string verdict = translated < 1e-3f ? std::format("S x Inv(TVP) (translated world), off by {:.1e}", translated)
                        : world < 1e-3f      ? std::format("S x Inv(TVP) x T(-pvt) (world), off by {:.1e}", world)
                                             : std::format("NEITHER assumed form (off by {:.2e} and {:.2e}): the correction may be wrong", translated, world);
    log::Info("draw replay: the first eye's ScreenToWorld ({}) is {}", rows ? "rows" : "transposed", verdict);
    std::lock_guard<std::mutex> const lock(gScreenShadersMutex);
    gScreenModelVerdict = std::move(verdict);
}

// Before a replayed draw whose pixel shader takes a screen-space matrix: its constant buffer's last upload gets the
// second eye's matrices (once per upload) and goes to the GPU again; the first eye's bytes are put back at the end.
void ScreenBeforeDraw(ID3D11DeviceContext* c) {
    if (!gReplayScreen.on || gReplayScreen.ps == nullptr) {
        return;
    }
    ScreenShader const* const s = FindScreenShader(*gReplayScreen.shaders, gReplayScreen.ps);
    if (s == nullptr) {
        return;
    }
    for (std::uint8_t i = 0; i < s->count; ++i) {
        std::uint32_t const slot = s->vars[i].slot;
        bool seenSlot = false;
        for (std::uint8_t j = 0; j < i; ++j) {
            seenSlot = seenSlot || s->vars[j].slot == slot;
        }
        if (seenSlot) {
            continue;   // a buffer with several of them: patched together below
        }
        void* const buffer = slot < kPsBuffers ? gReplayScreen.cb[slot] : nullptr;
        ScreenUpload* const found = buffer != nullptr ? gReplayScreen.uploads.Find(buffer) : nullptr;
        if (found == nullptr) {
            gScreenMissed.fetch_add(1, std::memory_order_relaxed);   // uploaded before the tail: the first eye's stands
            continue;
        }
        ScreenUpload& u = *found;
        if (u.patched) {
            continue;
        }
        static std::vector<std::uint8_t> original;   // reused (render thread): no allocation per patched buffer
        original.assign(u.data, u.data + u.size);
        bool any = false;
        for (std::uint8_t k = i; k < s->count; ++k) {
            ScreenVar const& v = s->vars[k];
            if (v.slot != slot || v.offset + 64 > u.size) {
                continue;
            }
            float m[16];
            std::memcpy(m, u.data + v.offset, 64);
            if (v.world) {
                ScreenCheckModel(m, v.rows);
            }
            screen_matrix::Apply(*gScreenFix, m, v.rows);
            std::memcpy(u.data + v.offset, m, 64);
            any = true;
        }
        u.patched = true;
        if (!any) {
            continue;
        }
        auto* const resource = static_cast<ID3D11Resource*>(buffer);
        // The first eye's bytes for the replay's end, unless the substitution already noted them (its entry holds them).
        bool const noted = std::any_of(gConstantRestores.begin(), gConstantRestores.end(),
            [&](ConstantRestore const& r) { return r.resource == resource && r.subresource == u.subresource; });
        if (!noted) {
            NoteConstantUpload(resource, u.subresource, u.map, u.update != nullptr && u.update->hasBox != 0,
                u.update != nullptr ? &u.update->box : nullptr, u.update != nullptr ? u.update->rowPitch : 0,
                u.update != nullptr ? u.update->depthPitch : 0, original.data(), original.size(), true);
        }
        if (u.map) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            HRESULT const hr = Live<HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT,
                D3D11_MAPPED_SUBRESOURCE*)>(kMap)(c, resource, u.subresource, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
            if (FAILED(hr) || mapped.pData == nullptr) {
                gScreenMissed.fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            std::memcpy(mapped.pData, u.data, u.size);
            Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT)>(kUnmap)(c, resource, u.subresource);
        } else {
            Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_BOX const*, void const*, UINT, UINT)>(
                kUpdateSubresource)(c, resource, u.subresource, u.update->hasBox != 0 ? &u.update->box : nullptr, u.data,
                u.update->rowPitch, u.update->depthPitch);
        }
        gScreenPatched.fetch_add(1, std::memory_order_relaxed);
    }
}

bool Issue(ID3D11DeviceContext* c, Header const& h, std::uint8_t const* body, bool& skipped) {
    skipped = false;
    switch (h.op) {
    case Op::SetConstantBuffers:
    case Op::SetShaderResources:
    case Op::SetSamplers: {
        auto const* const p = reinterpret_cast<Pointers const*>(body);
        static unsigned const slotsBy[3][kStages] = {
            {kVSSetConstantBuffers, kPSSetConstantBuffers, kGSSetConstantBuffers, kHSSetConstantBuffers, kDSSetConstantBuffers, kCSSetConstantBuffers},
            {kVSSetShaderResources, kPSSetShaderResources, kGSSetShaderResources, kHSSetShaderResources, kDSSetShaderResources, kCSSetShaderResources},
            {kVSSetSamplers, kPSSetSamplers, kGSSetSamplers, kHSSetSamplers, kDSSetSamplers, kCSSetSamplers}};
        if (h.stage >= kStages) return false;
        unsigned const slot = slotsBy[static_cast<unsigned>(h.op)][h.stage];
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, void* const*)>(slot)(c, p->start, h.n, p->ptrs);
        return true;
    }
    case Op::SetShader: {
        auto const* const p = reinterpret_cast<Pointers const*>(body);
        static unsigned const slots[kStages] = {kVSSetShader, kPSSetShader, kGSSetShader, kHSSetShader, kDSSetShader, kCSSetShader};
        if (h.stage >= kStages) return false;
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, void*, ID3D11ClassInstance* const*, UINT)>(slots[h.stage])(c, p->ptrs[0], nullptr, 0);
        return true;
    }
    case Op::IASetInputLayout:
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11InputLayout*)>(kIASetInputLayout)(
            c, static_cast<ID3D11InputLayout*>(reinterpret_cast<Pointers const*>(body)->ptrs[0]));
        return true;
    case Op::IASetVertexBuffers: {
        auto const* const a = reinterpret_cast<VertexBuffers const*>(body);
        auto const* ptrs = reinterpret_cast<ID3D11Buffer* const*>(a + 1);
        auto const* const strides = reinterpret_cast<UINT const*>(ptrs + a->count);
        auto const* const offsets = strides + a->count;
        ID3D11Buffer* shadowed[D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT];
        if (!gReplayShadowSub.empty() && a->count <= D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT) {
            for (UINT i = 0; i < a->count; ++i) {
                auto const found = gReplayShadowSub.find(ptrs[i]);
                shadowed[i] = found != gReplayShadowSub.end() ? found->second : ptrs[i];
            }
            ptrs = shadowed;
        }
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11Buffer* const*, UINT const*, UINT const*)>(
            kIASetVertexBuffers)(c, a->start, a->count, ptrs, strides, offsets);
        return true;
    }
    case Op::IASetIndexBuffer: {
        auto const* const a = reinterpret_cast<IndexBuffer const*>(body);
        auto* buffer = static_cast<ID3D11Buffer*>(a->buffer);
        if (!gReplayShadowSub.empty()) {
            auto const found = gReplayShadowSub.find(buffer);
            if (found != gReplayShadowSub.end()) {
                buffer = found->second;
            }
        }
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Buffer*, DXGI_FORMAT, UINT)>(kIASetIndexBuffer)(
            c, buffer, static_cast<DXGI_FORMAT>(a->format), a->offset);
        return true;
    }
    case Op::IASetPrimitiveTopology:
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, D3D11_PRIMITIVE_TOPOLOGY)>(kIASetPrimitiveTopology)(
            c, static_cast<D3D11_PRIMITIVE_TOPOLOGY>(*reinterpret_cast<std::uint32_t const*>(body)));
        return true;
    case Op::DrawIndexed: {
        auto const* const a = reinterpret_cast<DrawIndexedArgs const*>(body);
        if (t_replayingTail) TapDraw(c, 1);   // research/78
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT)>(kDrawIndexed)(c, a->indexCount, a->startIndex, a->baseVertex);
        gReplayedDraws.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    case Op::Draw: {
        auto const* const a = reinterpret_cast<DrawArgs const*>(body);
        if (t_replayingTail) TapDraw(c, 1);   // research/78
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT)>(kDraw)(c, a->vertexCount, a->start);
        gReplayedDraws.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    case Op::DrawIndexedInstanced: {
        auto const* const a = reinterpret_cast<DrawIndexedInstancedArgs const*>(body);
        if (t_replayingTail) TapDraw(c, 1);   // research/78
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT)>(kDrawIndexedInstanced)(
            c, a->indexCountPerInstance, a->instanceCount, a->startIndex, a->baseVertex, a->startInstance);
        gReplayedDraws.fetch_add(1, std::memory_order_relaxed);
        return true;
    }
    case Op::DrawInstanced: {
        auto const* const a = reinterpret_cast<DrawInstancedArgs const*>(body);
        if (t_replayingTail) TapDraw(c, 1);   // research/78
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT)>(kDrawInstanced)(
            c, a->vertexCountPerInstance, a->instanceCount, a->startVertex, a->startInstance);
        return true;
    }
    case Op::DrawAuto:
        if (t_replayingTail) TapDraw(c, 1);   // research/78
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*)>(kDrawAuto)(c);
        return true;
    case Op::CSSetUnorderedAccessViews: {
        auto const* const a = reinterpret_cast<UavArgs const*>(body);
        auto const* const views = reinterpret_cast<ID3D11UnorderedAccessView* const*>(a + 1);
        auto const* const counts = a->hasCounts ? reinterpret_cast<UINT const*>(views + h.n) : nullptr;
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11UnorderedAccessView* const*, UINT const*)>(
            kCSSetUnorderedAccessViews)(c, a->start, h.n, a->hasViews ? views : nullptr, counts);
        return true;
    }
    case Op::Map:
        skipped = true;  // the data a map wrote is still in the buffer; a copied one is re-written at its Unmap
        return true;
    case Op::Unmap: {
        auto const* const a = reinterpret_cast<UnmapArgs const*>(body);
        if (a->dataSize == 0) {
            skipped = true;
            return true;
        }
        auto* const resource = static_cast<ID3D11Resource*>(a->resource);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        // Preserve D3D11_MAP_WRITE_NO_OVERWRITE on non-constant dynamic ring buffers (VB/IB) so we don't wipe earlier
        // sub-allocations in the same buffer; only rename constant buffers (a->kind == 1) with WRITE_DISCARD.
        D3D11_MAP const type = (a->kind == 1 && a->mapType == D3D11_MAP_WRITE_NO_OVERWRITE)
                                   ? D3D11_MAP_WRITE_DISCARD
                                   : static_cast<D3D11_MAP>(a->mapType);
        HRESULT const hr = Live<HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT,
            D3D11_MAPPED_SUBRESOURCE*)>(kMap)(c, resource, a->subresource, type, 0, &mapped);
        if (FAILED(hr) || mapped.pData == nullptr) {
            return false;
        }
        auto* const data = const_cast<std::uint8_t*>(reinterpret_cast<std::uint8_t const*>(a + 1));
        if (a->kind == 1 && a->dataSize >= 16 && a->dataSize <= kSubstituteMaxBytes) {
            std::uint8_t original[kSubstituteMaxBytes];   // research/118: on the stack, not a heap vector per upload
            std::memcpy(original, data, a->dataSize);
            unsigned matrixHits = 0;  // in place: the stream is this frame's recording, replayed once
            auto const subs = gSubstitution.Apply(data, a->dataSize, &matrixHits);
            gSubstitutions.fetch_add(subs, std::memory_order_relaxed);
            gMatrixSubstitutions.fetch_add(matrixHits, std::memory_order_relaxed);
            NoteConstantUpload(resource, a->subresource, true, false, nullptr, 0, 0, original, a->dataSize, subs != 0 && std::memcmp(original, data, a->dataSize) != 0);
        }
        std::memcpy(mapped.pData, data, a->dataSize);
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT)>(kUnmap)(c, resource, a->subresource);
        return true;
    }
    case Op::UpdateSubresource: {
        auto const* const a = reinterpret_cast<UpdateArgs const*>(body);
        if (a->kind >= 2 || a->dataSize == 0) {
            skipped = true;  // a texture upload (one-time data), or nothing to write
            return true;
        }
        auto* const data = const_cast<std::uint8_t*>(reinterpret_cast<std::uint8_t const*>(a + 1));
        if (a->kind == 1 && a->dataSize >= 16 && a->dataSize <= kSubstituteMaxBytes) {
            std::uint8_t original[kSubstituteMaxBytes];   // research/118: on the stack, not a heap vector per upload
            std::memcpy(original, data, a->dataSize);
            unsigned matrixHits = 0;  // in place
            auto const subs = gSubstitution.Apply(data, a->dataSize, &matrixHits);
            gSubstitutions.fetch_add(subs, std::memory_order_relaxed);
            gMatrixSubstitutions.fetch_add(matrixHits, std::memory_order_relaxed);
            NoteConstantUpload(static_cast<ID3D11Resource*>(a->resource), a->subresource, false, a->hasBox != 0, &a->box, a->rowPitch,
                a->depthPitch, original, a->dataSize, subs != 0 && std::memcmp(original, data, a->dataSize) != 0);
        }
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_BOX const*, void const*, UINT, UINT)>(
            kUpdateSubresource)(c, static_cast<ID3D11Resource*>(a->resource), a->subresource, a->hasBox ? &a->box : nullptr, data,
            a->rowPitch, a->depthPitch);
        return true;
    }
    case Op::RSSetState: {
        OurCall const ours;
        EngineSetState(c, static_cast<ID3D11RasterizerState*>(reinterpret_cast<Pointers const*>(body)->ptrs[0]),
            Live<SetStateFn>(kRSSetState), Live<SetScissorFn>(kRSSetScissorRects));
        return true;
    }
    case Op::RSSetViewports: {
        auto const* const recorded = reinterpret_cast<D3D11_VIEWPORT const*>(body);
        D3D11_VIEWPORT const* final = recorded;
        UINT n = h.n;
        D3D11_VIEWPORT shifted[16];
        if (t_rightHalf && h.n >= 1 && t_boundTargetWidth != 0 && recorded[0].Width > 0.0f &&
            static_cast<float>(t_boundTargetWidth) >= 2.0f * recorded[0].Width &&
            recorded[0].TopLeftX + recorded[0].Width <= static_cast<float>(t_boundTargetWidth) / 2.0f + 0.5f) {
            n = h.n < 16 ? h.n : 16;
            std::memcpy(shifted, recorded, n * sizeof(D3D11_VIEWPORT));
            for (UINT i = 0; i < n; ++i) {
                shifted[i].TopLeftX += recorded[0].Width;
            }
            gShiftedRects.fetch_add(1, std::memory_order_relaxed);
            final = shifted;
        }
        OurCall const ours;   // the replay's calls reach our own hooks through the vtable: tracked here, not there
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, D3D11_VIEWPORT const*)>(kRSSetViewports)(c, n, final);
        if (n != 0) {
            t_viewport = final[0];
            t_haveViewport = true;
            ReissueScissor(c, Live<SetScissorFn>(kRSSetScissorRects));
        }
        return true;
    }
    case Op::RSSetScissorRects: {
        auto const* const recorded = reinterpret_cast<D3D11_RECT const*>(body);
        D3D11_RECT const* final = recorded;
        UINT n = h.n;
        D3D11_RECT shifted[16];
        if (t_rightHalf && h.n >= 1 && t_boundTargetWidth != 0) {
            LONG const width = recorded[0].right - recorded[0].left;
            if (width > 0 && static_cast<LONG>(t_boundTargetWidth) >= 2 * width && recorded[0].right <= static_cast<LONG>(t_boundTargetWidth / 2)) {
                n = h.n < 16 ? h.n : 16;
                std::memcpy(shifted, recorded, n * sizeof(D3D11_RECT));
                for (UINT i = 0; i < n; ++i) {
                    shifted[i].left += width;
                    shifted[i].right += width;
                }
                gShiftedRects.fetch_add(1, std::memory_order_relaxed);
                final = shifted;
            }
        }
        // The engine's scissor rects are its lights' screen bounds, worked out for the FIRST eye's view: replayed as they
        // are, they cut each light off wrongly in the second eye, the more the further off-centre it is (the owner's QA,
        // 2026-11-06: the scene lit by a fire flickered while the fire was off to the side, steady with it centred; gone
        // with two engine renders). The second eye takes each rect as its whole viewport: the light draws fully there.
        D3D11_RECT whole[16];
        if (final == recorded && t_haveViewport && t_viewport.Width > 0.0f && t_viewport.Height > 0.0f) {
            n = h.n < 16 ? h.n : 16;
            for (UINT i = 0; i < n; ++i) {
                whole[i].left = static_cast<LONG>(t_viewport.TopLeftX);
                whole[i].top = static_cast<LONG>(t_viewport.TopLeftY);
                whole[i].right = static_cast<LONG>(t_viewport.TopLeftX + t_viewport.Width + 0.5f);
                whole[i].bottom = static_cast<LONG>(t_viewport.TopLeftY + t_viewport.Height + 0.5f);
            }
            gWholeRects.fetch_add(1, std::memory_order_relaxed);
            final = whole;
        }
        OurCall const ours;
        RememberRects(n, final);
        SetScissorFor(c, Live<SetScissorFn>(kRSSetScissorRects), n, final);
        return true;
    }
    case Op::ScissorExempt: {
        OurCall const ours;
        t_scissorExempt = h.n != 0;
        ApplyState(c, Live<SetStateFn>(kRSSetState));
        ReissueScissor(c, Live<SetScissorFn>(kRSSetScissorRects));
        return true;
    }
    case Op::OMSetRenderTargets: {
        auto const* const p = reinterpret_cast<Pointers const*>(body);
        if (t_rightHalf) {
            t_boundTargetWidth = h.n >= 1 ? TargetWidth(static_cast<ID3D11RenderTargetView*>(p->ptrs[0])) : 0;
        }
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*, ID3D11DepthStencilView*)>(
            kOMSetRenderTargets)(c, h.n, reinterpret_cast<ID3D11RenderTargetView* const*>(p->ptrs),
            static_cast<ID3D11DepthStencilView*>(p->ptrs[h.n]));
        return true;
    }
    case Op::OMSetBlendState: {
        auto const* const a = reinterpret_cast<BlendArgs const*>(body);
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11BlendState*, FLOAT const*, UINT)>(kOMSetBlendState)(
            c, static_cast<ID3D11BlendState*>(a->state), a->factor, a->mask);
        return true;
    }
    case Op::OMSetDepthStencilState: {
        auto const* const a = reinterpret_cast<DepthStencilArgs const*>(body);
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11DepthStencilState*, UINT)>(kOMSetDepthStencilState)(
            c, static_cast<ID3D11DepthStencilState*>(a->state), a->reference);
        return true;
    }
    case Op::ClearRenderTargetView: {
        auto const* const a = reinterpret_cast<ClearTargetArgs const*>(body);
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11RenderTargetView*, FLOAT const*)>(kClearRenderTargetView)(
            c, static_cast<ID3D11RenderTargetView*>(a->view), a->colour);
        return true;
    }
    case Op::ClearDepthStencilView: {
        auto const* const a = reinterpret_cast<ClearDepthArgs const*>(body);
        if (t_replayingTail) {
            TapDepthClear(c, static_cast<ID3D11DepthStencilView*>(a->view), a->flags, a->depth, 1);   // research/78
        }
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11DepthStencilView*, UINT, FLOAT, UINT8)>(kClearDepthStencilView)(
            c, static_cast<ID3D11DepthStencilView*>(a->view), a->flags, a->depth, a->stencil);
        return true;
    }
    case Op::CopyResource: {
        auto const* const a = reinterpret_cast<CopyArgs const*>(body);
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, ID3D11Resource*)>(kCopyResource)(
            c, static_cast<ID3D11Resource*>(a->dst), static_cast<ID3D11Resource*>(a->src));
        return true;
    }
    case Op::CopySubresourceRegion: {
        auto const* const a = reinterpret_cast<CopyRegionArgs const*>(body);
        UINT x = a->x;
        if (t_rightHalf && a->hasBox && a->box.right > a->box.left) {
            std::uint32_t const boxWidth = a->box.right - a->box.left;
            std::uint32_t const dstWidth = ResourceWidth(static_cast<ID3D11Resource*>(a->dst));
            if (dstWidth >= 2 * boxWidth && a->x + boxWidth <= dstWidth / 2) {
                x += boxWidth;
                gShiftedRects.fetch_add(1, std::memory_order_relaxed);
            }
        }
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, UINT, UINT, UINT, ID3D11Resource*, UINT, D3D11_BOX const*)>(
            kCopySubresourceRegion)(c, static_cast<ID3D11Resource*>(a->dst), a->dstSub, x, a->y, a->z,
            static_cast<ID3D11Resource*>(a->src), a->srcSub, a->hasBox ? &a->box : nullptr);
        return true;
    }
    case Op::ResolveSubresource: {
        auto const* const a = reinterpret_cast<ResolveArgs const*>(body);
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, ID3D11Resource*, UINT, DXGI_FORMAT)>(
            kResolveSubresource)(c, static_cast<ID3D11Resource*>(a->dst), a->dstSub, static_cast<ID3D11Resource*>(a->src),
            a->srcSub, static_cast<DXGI_FORMAT>(a->format));
        return true;
    }
    case Op::GenerateMips:
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11ShaderResourceView*)>(kGenerateMips)(
            c, static_cast<ID3D11ShaderResourceView*>(reinterpret_cast<Pointers const*>(body)->ptrs[0]));
        return true;
    case Op::Begin:
    case Op::End: {
        // The first eye's queries keep their results; the second eye reads none but the query tap's own (research/111).
        QueryTap const tap = gQueryTap.load(std::memory_order_relaxed);
        auto* const recorded = static_cast<ID3D11Asynchronous*>(reinterpret_cast<Pointers const*>(body)->ptrs[0]);
        ID3D11Asynchronous* const ours = tap != nullptr && recorded != nullptr ? tap(c, recorded, h.op == Op::Begin) : nullptr;
        if (ours == nullptr) {
            skipped = true;
            return true;
        }
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Asynchronous*)>(h.op == Op::Begin ? kBegin : kEnd)(c, ours);
        return true;
    }
    case Op::SetPredication: {
        auto const* const a = reinterpret_cast<PredicationArgs const*>(body);
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Predicate*, BOOL)>(kSetPredication)(
            c, static_cast<ID3D11Predicate*>(a->predicate), a->value != 0 ? TRUE : FALSE);
        return true;
    }
    case Op::Dispatch: {
        auto const* const a = reinterpret_cast<DispatchArgs const*>(body);
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT)>(kDispatch)(c, a->x, a->y, a->z);
        return true;
    }
    case Op::ClearUnorderedAccessViewUint: {
        auto const* const a = reinterpret_cast<ClearUintArgs const*>(body);
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11UnorderedAccessView*, UINT const*)>(
            kClearUnorderedAccessViewUint)(c, static_cast<ID3D11UnorderedAccessView*>(a->view), a->values);
        return true;
    }
    case Op::DispatchIndirect: {
        auto const* const a = reinterpret_cast<DispatchIndirectArgs const*>(body);
        // Read the GPU arguments at this point in the replay, after its preceding clear/compute work.
        Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Buffer*, UINT)>(kDispatchIndirect)(
            c, static_cast<ID3D11Buffer*>(a->buffer), a->offset);
        return true;
    }
    case Op::Unsupported:
    case Op::kCount:
        return false;
    }
    return false;
}

// ---- The diff -------------------------------------------------------------------------------------------------

fs::path PerfDir() {
    wchar_t buffer[MAX_PATH]{};
    DWORD const n = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
    std::error_code ec;
    fs::path const base = (n > 0 && n < MAX_PATH) ? fs::path(buffer) : fs::temp_directory_path(ec);
    return base / L"MEVR" / L"perf";
}

std::string Stamp() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    return std::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

std::string Floats(std::uint8_t const* p, std::size_t n) {
    std::string out;
    for (std::size_t i = 0; i < n; ++i) {
        float f;
        std::memcpy(&f, p + i * 4, 4);
        out += std::format("{}{:.4g}", i == 0 ? "" : ", ", f);
    }
    return out;
}

// The bytes of an entry that must agree between the eyes: everything but a copied payload.
std::size_t ComparableSize(Header const& h) {
    switch (h.op) {
    case Op::UpdateSubresource: return sizeof(UpdateArgs);
    case Op::Unmap: return sizeof(UnmapArgs);
    case Op::Map: return sizeof(MapArgs);
    default: return h.size;
    }
}

} // namespace

// ---- Public ---------------------------------------------------------------------------------------------------

std::atomic<std::uint64_t> gRetaken{0};

// Takes back any of our vtable slots that another hooker overwrote since Attach (Halcyon installs its draw hooks into
// the same vtable from the swapchain's creation, after the first Present attached us: research/37, experiment 4, a
// replay with no draws). The overwriter becomes the next entry, so it still sees every call.
bool IsOwnHookFunction(void* fn) noexcept {
    for (HookEntry const& h : kHooks) {
        if (h.function == fn) {
            return true;
        }
    }
    return false;
}

bool ReattachVtableSEH(void** vtable) noexcept {
    DWORD old = 0;
    if (!VirtualProtect(vtable, kSlots * sizeof(void*), PAGE_READWRITE, &old)) {
        return false;
    }
    bool ok = false;
    __try {
        for (HookEntry const& e : kHooks) {
            if (!gInlineSlot[e.slot] && vtable[e.slot] != e.function && !IsOwnHookFunction(vtable[e.slot])) {
                gNext[e.slot] = vtable[e.slot];
                vtable[e.slot] = e.function;
                write_journal::Wrote("draw_replay.vtable", &vtable[e.slot], sizeof(void*));
            }
        }
        ok = true;
    } __finally {
        DWORD unused = 0;
        VirtualProtect(vtable, kSlots * sizeof(void*), old, &unused);
    }
    return ok;
}

void Reattach() {
    if (!gAttached.load(std::memory_order_acquire) || gVtable == nullptr) {
        return;
    }
    {
        // The inline-hooked entries: whether the vtable still names the function we hooked (research/37, experiment 6:
        // the inline hooks saw no draws, so the calls reach another function).
        static unsigned logged = 0;
        for (unsigned const slot : kVolatileSlots) {
            if (gInlineSlot[slot] && gVtable[slot] != gAttachSlot[slot] && logged < 6) {
                ++logged;
                log::Info("draw replay: slot {} now holds {} ({}); at Attach it held {} ({}), where the inline hook is",
                    slot, gVtable[slot], ModuleNameOf(gVtable[slot]), gAttachSlot[slot], ModuleNameOf(gAttachSlot[slot]));
            }
        }
    }
    unsigned displaced = 0;
    std::string detail;
    for (HookEntry const& e : kHooks) {
        if (!gInlineSlot[e.slot] && gVtable[e.slot] != e.function && !IsOwnHookFunction(gVtable[e.slot])) {
            ++displaced;
            if (detail.size() < 600) {
                std::string const module = ModuleNameOf(gVtable[e.slot]);
                detail += std::format("{}{} -> {}", detail.empty() ? "" : ", ", e.slot, module.empty() ? "no module" : module);
            }
        }
    }
    if (displaced == 0) {
        return;
    }
    if (!ReattachVtableSEH(gVtable)) {
        return;
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    static std::uint64_t lastMs = 0;
    std::uint64_t const nowMs = GetTickCount64();
    std::uint64_t const n = gRetaken.fetch_add(1, std::memory_order_relaxed);
    if (n < 5 || n % 1000 == 0) {
        log::Info("draw replay: re-hook #{}: {} of our vtable entries had been overwritten since the last look ({} ms ago): slot -> new occupant: {}; taken back above them",
            n + 1, displaced, lastMs == 0 ? 0 : nowMs - lastMs, detail);
    }
    lastMs = nowMs;
}

// research/118 stage 3's prerequisites, logged once at attach: the 11.1 context and constant-buffer offsetting.
void LogArenaCaps(ID3D11DeviceContext* context) {
    Microsoft::WRL::ComPtr<ID3D11DeviceContext1> context1;
    bool const has1 = SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())));
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    context->GetDevice(device.GetAddressOf());
    D3D11_FEATURE_DATA_D3D11_OPTIONS options{};
    HRESULT const hr = device ? device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options)) : E_FAIL;
    log::Info("draw replay: the device (research/118's arena): ID3D11DeviceContext1 {}; D3D11 options {}: constant buffer "
              "offsetting {}, partial updates {}, no-overwrite maps of dynamic constant buffers {}; feature level 0x{:X}, "
              "creation flags 0x{:X}", has1 ? "yes" : "NO", SUCCEEDED(hr) ? "read" : std::format("not read (0x{:08X})", static_cast<unsigned>(hr)),
        options.ConstantBufferOffsetting ? 1 : 0, options.ConstantBufferPartialUpdate ? 1 : 0,
        options.MapNoOverwriteOnDynamicConstantBuffer ? 1 : 0, device ? static_cast<unsigned>(device->GetFeatureLevel()) : 0u,
        device ? device->GetCreationFlags() : 0u);
}

bool Attach(ID3D11DeviceContext* context, hook::Context* hooks) {
    gContextSeen = context;
    gHooks = hooks;
    if (gAttached.load(std::memory_order_acquire)) {
        return true;
    }
    if (context == nullptr) {
        return false;
    }
    void** const vtable = *reinterpret_cast<void***>(context);
    // Halcyon's draw hooks (d3d_capture) sit below ours, so the recorder sees the game's calls and the replay runs
    // through them: they go in when the swapchain is captured, before any Present, and we're called from a
    // Present's end. They can't be seen in this vtable, though: on 2026-10-23 its DrawIndexed slot still held
    // d3d11's own entry with Halcyon's hooks installed and working (an overlay, the EA app's igo64.dll, had given
    // the context a private copy of the table before Halcyon patched the original; Halcyon's inline hooks on the
    // d3d11 entries carry its capture). So no waiting on the slot: whatever it holds, our entries go above it and
    // the calls pass down through it.
    std::string const occupant = ModuleNameOf(vtable[kDrawIndexed]);
    log::Info("draw replay: DrawIndexed's slot held an entry in {}", occupant.empty() ? "no module (a trampoline)" : occupant);
    DWORD old = 0;
    if (!VirtualProtect(vtable, kSlots * sizeof(void*), PAGE_READWRITE, &old)) {
        log::Warn("draw replay: VirtualProtect on the context's vtable failed ({}); off", GetLastError());
        return false;
    }
    for (unsigned i = 0; i < kSlots; ++i) {
        gNext[i] = vtable[i];
        gAttachSlot[i] = vtable[i];
    }
    log::Info("draw replay: context {} vtable {}: DrawIndexed {} ({}), UpdateSubresource {} ({}), ClearDepthStencilView {} ({}), VSSetShader {} ({})",
        static_cast<void*>(context), static_cast<void*>(vtable), vtable[kDrawIndexed], ModuleNameOf(vtable[kDrawIndexed]),
        vtable[kUpdateSubresource], ModuleNameOf(vtable[kUpdateSubresource]), vtable[kClearDepthStencilView],
        ModuleNameOf(vtable[kClearDepthStencilView]), vtable[kVSSetShader], ModuleNameOf(vtable[kVSSetShader]));
    unsigned hooked = 0, inlined = 0;
    std::string inlineFailures;
    for (HookEntry const& e : kHooks) {
        if (hooks != nullptr && Volatile(e.slot)) {
            void* original = nullptr;
            std::string const name = std::format("ID3D11DeviceContext[{}]", e.slot);
            VariantHook const* const variant = FindVariant(e.slot);
            void* const detour = variant != nullptr ? variant->fn[0] : e.function;
            if (hook::Install(*hooks, name.c_str(), vtable[e.slot], detour, &original) && original != nullptr) {
                if (variant != nullptr) {
                    gNextV[e.slot][0] = original;
                    gVariantTarget[e.slot][0] = vtable[e.slot];
                } else {
                    gNext[e.slot] = original;  // the trampoline: Halcyon's hook where it has one, else d3d11's body
                }
                gInlineSlot[e.slot] = true;
                ++inlined;
                continue;
            }
            inlineFailures += std::format("{} ", e.slot);
            if (variant != nullptr) {
                // The vtable fallback below puts the variant's detour 0 in the slot, which forwards through gNextV, not
                // gNext: without this it forwarded to null, and VariantSweep took our own detour for a d3d11 variant
                // and hooked it with itself (Codex review 2026-11-06, plugin#2).
                gNextV[e.slot][0] = vtable[e.slot];
                gVariantTarget[e.slot][0] = e.function;
            }
        }
        vtable[e.slot] = e.function;
        ++hooked;
    }
    VirtualProtect(vtable, kSlots * sizeof(void*), old, &old);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    gVtable = vtable;
    gContext = context;
    for (Stream& s : gStreams) {
        s.bytes.reserve(8u << 20);
    }
    gHeldList.reserve(8192);
    gHeldInfo.reserve(8192);
    LogArenaCaps(context);
    static bool registeredCleanup = false;
    if (!registeredCleanup) {
        registeredCleanup = true;
        mevr::d3d11::resources::Register("DrawReplay", [] {
            ReleaseGpuResources();
            gConstantRestores.clear();
        });
    }
    gAttached.store(true, std::memory_order_release);
    log::Info("draw replay: hooked {} entries of the immediate context's vtable and {} of d3d11's functions inline (the entries an "
        "overlay restores at every Present){}", hooked, inlined,
        inlineFailures.empty() ? "" : std::format("; inline hooks refused for slots {}(in the vtable instead)", inlineFailures));
    return true;
}

ID3D11DeviceContext* Context() {
    return gContextSeen;
}

bool Attached() {
    return gAttached.load(std::memory_order_acquire);
}

// The table's slots: a function in the vtable that no variant detour sits on yet gets one (research/37, experiment 6).
void VariantSweep() {
    if (gHooks == nullptr || gVtable == nullptr) {
        return;
    }
    for (VariantHook const& v : kVariantHooks) {
        void* const target = gVtable[v.slot];
        if (target == nullptr) {
            continue;
        }
        unsigned free = kVariants;
        bool known = false;
        for (unsigned k = 0; k < kVariants; ++k) {
            if (gVariantTarget[v.slot][k] == target) {
                known = true;
                break;
            }
            if (gVariantTarget[v.slot][k] == nullptr && free == kVariants) {
                free = k;
            }
        }
        if (known) {
            continue;
        }
        if (free == kVariants) {
            static bool warned = false;
            if (!warned) {
                warned = true;
                log::Warn("draw replay: slot {} holds a fourth variant ({}); not hooked (the replay may miss its calls)", v.slot, target);
            }
            continue;
        }
        void* original = nullptr;
        std::string const name = std::format("ID3D11DeviceContext[{}]v{}", v.slot, free);
        if (hook::Install(*gHooks, name.c_str(), target, v.fn[free], &original) && original != nullptr) {
            gNextV[v.slot][free] = original;
            gVariantTarget[v.slot][free] = target;
            log::Info("draw replay: slot {} variant {} at {} ({}) hooked", v.slot, free, target, ModuleNameOf(target));
        } else {
            gVariantTarget[v.slot][free] = target;  // don't retry every frame
            log::Warn("draw replay: slot {} variant {} at {}: the inline hook failed", v.slot, free, target);
        }
    }
}

void BeginRecording(int stream) {
    Reattach();
    VariantSweep();
    if (!Attached() || stream < 0 || stream > 1) {
        return;
    }
    Stream& s = gStreams[stream];
    s.Clear();
    gElideActive = false;
    for (auto& [resource, set] : gShadows) {
        set.used = 0;
    }
    // 2026-10-26: the entries before the tail mark (a fifth of them) are never re-issued, so the recording starts at
    // the mark; the whole stream only when an eye diff wants to align it with the engine's own second render.
    bool diff = false;
    {
        std::lock_guard<std::mutex> const lock(gDiffMutex);
        diff = gDiffPending;
    }
    if (stream == 0 && !diff) {
        t_armed = &s;
        t_recording = nullptr;
    } else {
        t_armed = nullptr;
        t_recording = &s;
    }
}

void EndRecording() {
    Stream* const s = t_recording != nullptr ? t_recording : t_armed;   // armed but never marked: an empty stream
    t_recording = nullptr;
    t_armed = nullptr;
    gElideActive = false;
    if (s == &gStreams[0]) {
        gElidedTotal.fetch_add(s->elided, std::memory_order_relaxed);
        gRecorded.fetch_add(1, std::memory_order_relaxed);
        gRecordedCalls.fetch_add(s->entries, std::memory_order_relaxed);
        gRecordedBytes.fetch_add(s->bytes.size(), std::memory_order_relaxed);
        if (s->bigDiscardsInTail != 0) {
            gTailDiscardFrames.fetch_add(1, std::memory_order_relaxed);
            gTailDiscards.fetch_add(s->bigDiscardsInTail, std::memory_order_relaxed);
        }
        gMapsSkipped.fetch_add(s->mapsSkipped, std::memory_order_relaxed);
    }
}

CaptureSuspend SuspendForCapture() {
    CaptureSuspend s;
    s.recording = t_recording;
    s.armed = t_armed;
    t_recording = nullptr;
    t_armed = nullptr;
    s.scissor = t_eyeScissor;
    if (s.scissor) {
        std::memcpy(s.fraction, t_eyeFraction, sizeof(s.fraction));
        SetEyeScissor(false, nullptr);
    }
    return s;
}

void ResumeAfterCapture(CaptureSuspend const& suspended) {
    t_recording = static_cast<Stream*>(suspended.recording);
    t_armed = static_cast<Stream*>(suspended.armed);
    ElideForget();   // the capture set state outside the recording
    if (suspended.scissor) {
        SetEyeScissor(true, suspended.fraction);
    }
}

void MarkTail() {
    bool const armed = t_recording == nullptr && t_armed != nullptr;
    if (armed) {
        t_recording = t_armed;
        t_armed = nullptr;
    }
    if (t_recording != nullptr && t_recording->tail == SIZE_MAX) {
        t_recording->tail = t_recording->bytes.size();
        t_recording->tailEntries = t_recording->entries;  // entries before the tail; the tail's are the rest
        // Stage 2: every slot unknown here; only stream 0 recording from its mark (not an eye diff's whole stream).
        gRecordShadow.Forget();
        gElideActive = armed && t_recording == &gStreams[0] && gElideWanted.load(std::memory_order_relaxed);
    }
}

bool TailReplayable(std::string* why) {
    if (!Attached()) {
        if (why) *why = "not attached";
        return false;
    }
    if (Blocked(gStreams[0], why)) {
        gNotReplayable.fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> const lock(gBlockerMutex);
        if (why) gLastBlocker = *why;
        return false;
    }
    return true;
}

// research/118, stage 0: what the tail's bytes are, and how many of its state sets only repeat what the recording itself
// set since the tail mark (core/vr/ReplayStateShadow: the sets stage 2 would leave out of the recording). Logged with the
// tail's census.
std::string TailCensus(Stream const& s) {
    namespace rs = mevr::vr::replay_state;
    constexpr unsigned kOps = static_cast<unsigned>(Op::kCount);
    std::uint64_t bytes[kOps]{};
    unsigned count[kOps]{}, repeats[kOps]{};
    unsigned uploads[3]{};             // constant uploads (UpdateSubresource, a copied Unmap): up to 512 B, to 4 KB, larger
    std::uint64_t uploadBytes[3]{};
    rs::Shadow shadow;
    unsigned entries = 0;
    std::uint64_t total = 0;
    Cursor t = TailOf(s);
    while (t.Next()) {
        Header const& h = *t.header;
        unsigned const op = static_cast<unsigned>(h.op);
        if (op >= kOps) {
            break;
        }
        ++entries;
        ++count[op];
        bytes[op] += sizeof(Header) + h.size;
        total += sizeof(Header) + h.size;
        auto const* const p = reinterpret_cast<Pointers const*>(t.body);
        bool repeat = false;
        std::uint32_t upload = 0;
        switch (h.op) {
        case Op::SetConstantBuffers:
        case Op::SetShaderResources:
        case Op::SetSamplers:
            repeat = shadow.Pointers(static_cast<rs::Table>(op), h.stage, p->start, h.n, p->ptrs);
            break;
        case Op::SetShader:
            repeat = shadow.Pointers(rs::Table::Shader, h.stage, 0, 1, p->ptrs);
            break;
        case Op::IASetInputLayout:
            repeat = shadow.InputLayout(p->ptrs[0]);
            break;
        case Op::RSSetState:
            repeat = shadow.RasterizerState(p->ptrs[0]);
            break;
        case Op::IASetVertexBuffers: {
            auto const* const a = reinterpret_cast<VertexBuffers const*>(t.body);
            auto const* const ptrs = reinterpret_cast<void* const*>(a + 1);
            auto const* const strides = reinterpret_cast<std::uint32_t const*>(ptrs + a->count);
            repeat = shadow.VertexBuffers(a->start, a->count, ptrs, strides, strides + a->count);
            break;
        }
        case Op::IASetIndexBuffer: {
            auto const* const a = reinterpret_cast<IndexBuffer const*>(t.body);
            repeat = shadow.IndexBuffer(a->buffer, a->format, a->offset);
            break;
        }
        case Op::IASetPrimitiveTopology:
            repeat = shadow.Topology(*reinterpret_cast<std::uint32_t const*>(t.body));
            break;
        case Op::OMSetBlendState: {
            auto const* const a = reinterpret_cast<BlendArgs const*>(t.body);
            repeat = shadow.BlendState(a->state, a->factor, a->mask);
            break;
        }
        case Op::OMSetDepthStencilState: {
            auto const* const a = reinterpret_cast<DepthStencilArgs const*>(t.body);
            repeat = shadow.DepthStencilState(a->state, a->reference);
            break;
        }
        case Op::OMSetRenderTargets:
        case Op::CSSetUnorderedAccessViews:
            shadow.ForgetShaderResources();   // an output bound: the runtime may have unbound SRVs
            break;
        case Op::Unsupported:
            shadow.Forget();
            break;
        case Op::UpdateSubresource: {
            auto const* const a = reinterpret_cast<UpdateArgs const*>(t.body);
            upload = a->kind == 1 ? a->dataSize : 0;
            break;
        }
        case Op::Unmap: {
            auto const* const a = reinterpret_cast<UnmapArgs const*>(t.body);
            upload = a->kind == 1 ? a->dataSize : 0;
            break;
        }
        default:
            break;
        }
        if (repeat) {
            ++repeats[op];
        }
        if (upload != 0) {
            unsigned const bin = upload <= 512 ? 0 : upload <= 4096 ? 1 : 2;
            ++uploads[bin];
            uploadBytes[bin] += upload;
        }
    }
    std::string byOp;
    {
        unsigned order[kOps];
        for (unsigned i = 0; i < kOps; ++i) {
            order[i] = i;
        }
        std::sort(std::begin(order), std::end(order), [&](unsigned a, unsigned b) { return bytes[a] > bytes[b]; });
        for (unsigned k = 0; k < 6 && bytes[order[k]] != 0; ++k) {
            byOp += std::format("{}{} {} KB ({})", k == 0 ? "" : ", ", kOpNames[order[k]], bytes[order[k]] >> 10, count[order[k]]);
        }
    }
    std::string sets;
    unsigned setCount = 0, setRepeats = 0;
    for (Op const op : {Op::SetShader, Op::SetSamplers, Op::SetShaderResources, Op::SetConstantBuffers, Op::IASetVertexBuffers,
             Op::IASetIndexBuffer, Op::IASetPrimitiveTopology, Op::IASetInputLayout, Op::RSSetState, Op::OMSetBlendState,
             Op::OMSetDepthStencilState}) {
        unsigned const i = static_cast<unsigned>(op);
        setCount += count[i];
        setRepeats += repeats[i];
        if (count[i] != 0) {
            sets += std::format("{}{} {} of {}", sets.empty() ? "" : ", ", kOpNames[i], repeats[i], count[i]);
        }
    }
    auto const pct = [](unsigned a, unsigned b) { return b == 0 ? 0.0 : 100.0 * a / b; };
    return std::format("draw replay: the tail's census (research/118): {} entries, {} KB; bytes by op: {}; constant uploads: "
                       "{} up to 512 B ({} KB), {} to 4 KB ({} KB), {} larger ({} KB); sets repeating the recording's own state: "
                       "{} of {} state sets ({:.0f}%), {:.0f}% of the entries; {}",
        entries, total >> 10, byOp, uploads[0], uploadBytes[0] >> 10, uploads[1], uploadBytes[1] >> 10, uploads[2],
        uploadBytes[2] >> 10, setRepeats, setCount, pct(setRepeats, setCount), pct(setRepeats, entries), sets);
}

int Replay(ViewFields const& first, ViewFields const& second, bool rightHalf) {
    if (!Attached()) {
        return 1;
    }
    t_rightHalf = rightHalf;
    t_boundTargetWidth = 0;
    t_scissorExempt = false;   // the tail repeats its own toggles
    Stream const& s = gStreams[0];
    if (s.tail == SIZE_MAX) {
        return 2;
    }
    gSubstitution.Build(first, second);
    {
        // Once a session: what the tail is made of (research/37: a replay that issued no draws).
        static std::uint64_t replaysSeen = 0;
        if (replaysSeen++ % 1500 == 0) {
            unsigned counts[static_cast<unsigned>(Op::kCount)]{};
            unsigned total = 0, drawsBeforeTail = 0;
            Cursor whole{s.bytes.data(), s.bytes.data() + s.bytes.size()};
            unsigned at = 0;
            while (whole.Next()) {
                bool const isDraw = whole.header->op == Op::DrawIndexed || whole.header->op == Op::Draw ||
                                    whole.header->op == Op::DrawIndexedInstanced || whole.header->op == Op::DrawInstanced;
                if (isDraw && whole.at <= s.bytes.data() + s.tail) {
                    ++drawsBeforeTail;
                }
                ++at;
            }
            Cursor t = TailOf(s);
            while (t.Next()) {
                ++counts[static_cast<unsigned>(t.header->op)];
                ++total;
            }
            std::string text;
            for (unsigned i = 0; i < static_cast<unsigned>(Op::kCount); ++i) {
                if (counts[i] != 0) {
                    text += std::format("{} {}, ", kOpNames[i], counts[i]);
                }
            }
            log::Info("draw replay: stream 0 has {} entries, tail at byte {} of {} ({} entries), {} draws before the tail; tail ops: {}",
                at, s.tail, s.bytes.size(), total, drawsBeforeTail, text);
            std::string head;   // the tail's first ops, in order (research/37: where its clears and viewports sit)
            Cursor h0 = TailOf(s);
            for (unsigned i = 0; i < 40 && h0.Next(); ++i) {
                head += kOpNames[static_cast<unsigned>(h0.header->op)];
                head += ' ';
            }
            log::Info("draw replay: the tail begins: {}", head);
            log::Info("{}", TailCensus(s));
        }
    }
    // Shadowed buffers (research/37, the strobe): until a buffer's first in-tail discard its draws bind the shadow
    // holding the contents of that time; past each discard, the next shadow, and past the last one the buffer itself.
    std::unordered_map<void*, std::vector<ID3D11Buffer*>> shadowLists;
    std::unordered_map<void*, std::size_t> shadowPos;
    gReplayShadowSub.clear();
    for (Stream::ShadowSwitch const& sw : s.shadows) {
        shadowLists[sw.resource].push_back(sw.shadow);
    }
    for (auto const& [resource, list] : shadowLists) {
        gReplayShadowSub[resource] = list.front();
        shadowPos[resource] = 0;
    }
    std::size_t nextSwitch = 0;
    unsigned entryIndex = s.tailEntries;
    Cursor cursor = TailOf(s);
    std::uint64_t issued = 0;
    struct ReplayingTail {   // research/78: the depth tap's pass 1, however the loop ends
        ReplayingTail() { t_replayingTail = true; }
        ~ReplayingTail() { t_replayingTail = false; }
    } const replayingTail;
    if (s.armedDepthClearCount != 0) {
        // Modes without a foreground DPG pass (e.g. a WorldUi shop screen in mode 7) never clear the main scene DSV
        // inside the recorded tail even if an auxiliary/shadow DSV was cleared: replay each pre-tail clear for any DSV
        // the tail binds but never clears so the second eye always starts with clean depth.
        for (unsigned i = 0; i < s.armedDepthClearCount; ++i) {
            auto const& clr = s.armedDepthClears[i];
            if (clr.view != nullptr && s.TailUsesDsv(clr.view) && !s.TailClearsDsv(clr.view)) {
                static bool s_loggedPreTailClear = false;
                if (!s_loggedPreTailClear) {
                    s_loggedPreTailClear = true;
                    log::Info("draw replay: tail bound a scene DSV without clearing it; issuing pre-tail depth clear before replaying the second eye");
                }
                Live<void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11DepthStencilView*, UINT, FLOAT, UINT8)>(kClearDepthStencilView)(
                    gContext, static_cast<ID3D11DepthStencilView*>(clr.view), clr.flags, clr.depth, clr.stencil);
            }
        }
    }
    ScreenBegin(gContext);
    while (cursor.Next()) {
        while (nextSwitch < s.shadows.size() && s.shadows[nextSwitch].atEntry <= entryIndex) {
            void* const resource = s.shadows[nextSwitch++].resource;
            std::size_t const pos = ++shadowPos[resource];
            std::vector<ID3D11Buffer*> const& list = shadowLists[resource];
            if (pos < list.size()) {
                gReplayShadowSub[resource] = list[pos];
            } else {
                gReplayShadowSub.erase(resource);   // past its last discard: the buffer's own contents
            }
        }
        bool skipped = false;
        if (gReplayScreen.on) {
            ScreenNoteState(*cursor.header, cursor.body);
            Op const op = cursor.header->op;
            if (op == Op::DrawIndexed || op == Op::Draw || op == Op::DrawIndexedInstanced || op == Op::DrawInstanced) {
                ScreenBeforeDraw(gContext);
            }
        }
        if (!Issue(gContext, *cursor.header, cursor.body, skipped)) {
            gFailures.fetch_add(1, std::memory_order_relaxed);
            log::Warn("draw replay: entry {} ({}) couldn't be re-issued; the replay is off for the session",
                issued, kOpNames[static_cast<unsigned>(cursor.header->op)]);
            t_rightHalf = false;
            gReplayShadowSub.clear();
            gReplayScreen.on = false;
            gReplayScreen.uploads.clear();
            RestoreConstants(gContext);
            return 3;
        }
        if (gReplayScreen.on) {
            ScreenNoteUpload(*cursor.header, cursor.body);
        }
        ++issued;
        ++entryIndex;
    }
    gReplayScreen.on = false;
    gReplayScreen.uploads.clear();
    gReplayShadowSub.clear();
    t_rightHalf = false;
    RestoreConstants(gContext);
    gReplays.fetch_add(1, std::memory_order_relaxed);
    gReplayedCalls.fetch_add(issued, std::memory_order_relaxed);
    return 0;
}

bool WriteDiff(ViewFields const& first, ViewFields const& second, std::string const& tag) {
    Stream const& a = gStreams[0];
    Stream const& b = gStreams[1];
    gSubstitution.Build(first, second);
    std::string blocker;
    bool const replayable = !Blocked(a, &blocker);

    std::string report;
    report += std::format("eye diff {}{}\n", Stamp(), tag.empty() ? "" : " " + tag);
    report += std::format("first eye: {} calls recorded ({} KB), {} draws, {} buffer updates, {} texture updates (skipped by a "
        "replay), {} maps copied, {} maps too big to copy; tail from entry {}: {} calls\n",
        a.entries, a.bytes.size() >> 10, a.draws, a.updates, a.textureUpdates, a.mapsCopied, a.mapsSkipped,
        a.tail == SIZE_MAX ? -1 : static_cast<int>(a.tailEntries), a.tail == SIZE_MAX ? 0u : a.entries - a.tailEntries);
    report += std::format("second eye (the engine's replay): {} calls, {} draws, {} buffer updates\n", b.entries, b.draws, b.updates);
    report += std::format("tail replayable: {}{}\n", replayable ? "yes" : "no", replayable ? "" : " (" + blocker + ")");
    report += std::format("view fields: {} view(s) x {} bytes; substitution keys {} (16-byte chunks that differ, rows and columns; "
        "{} of them the first rows of 64-byte matrices)\n", first.views, first.perView, gSubstitution.entries.size(),
        gSubstitution.matrices.size());
    for (Substitution::Entry const& e : gSubstitution.entries) {
        if (e.matrix == 0) {
            report += std::format("  key ({}) -> ({})\n", Floats(e.key, 4), Floats(e.value, 4));
        }
    }
    for (Substitution::Matrix const& m : gSubstitution.matrices) {
        report += std::format("  matrix {}: rows ({}) ({}) ({}) ({}) -> ({}) ({}) ({}) ({})\n", m.what,
            Floats(m.key, 4), Floats(m.key + 16, 4), Floats(m.key + 32, 4), Floats(m.key + 48, 4),
            Floats(m.value, 4), Floats(m.value + 16, 4), Floats(m.value + 32, 4), Floats(m.value + 48, 4));
    }
    {
        // Where the matrices are in the first eye's tail: every constant-buffer update, through the substitution.
        Cursor t = TailOf(a);
        unsigned constantUpdates = 0, withMatrix = 0;
        std::map<std::pair<std::uint32_t, std::uint32_t>, unsigned> matrixAt;
        for (Substitution::Matrix& m : gSubstitution.matrices) {
            m.used = 0;
        }
        while (t.Next()) {
            std::uint8_t const* payload = nullptr;
            std::size_t size = 0;
            if (t.header->op == Op::UpdateSubresource) {
                auto const* const u = reinterpret_cast<UpdateArgs const*>(t.body);
                if (u->kind == 1 && u->dataSize != 0) {
                    payload = reinterpret_cast<std::uint8_t const*>(u + 1);
                    size = u->dataSize;
                }
            } else if (t.header->op == Op::Unmap) {
                auto const* const u = reinterpret_cast<UnmapArgs const*>(t.body);
                if (u->kind == 1 && u->dataSize != 0) {
                    payload = reinterpret_cast<std::uint8_t const*>(u + 1);
                    size = u->dataSize;
                }
            }
            if (payload == nullptr) {
                continue;
            }
            ++constantUpdates;
            gScratch.assign(payload, payload + size);
            unsigned hits = 0;
            gSubstitution.Apply(gScratch.data(), gScratch.size(), &hits);
            withMatrix += hits != 0 ? 1 : 0;
            if (hits != 0) {
                for (std::size_t o = 0; o + 16 <= size; o += 16) {
                    if (std::memcmp(gScratch.data() + o, payload + o, 16) != 0) {
                        ++matrixAt[{static_cast<std::uint32_t>(size), static_cast<std::uint32_t>(o)}];
                        o += 48;
                    }
                }
            }
        }
        report += std::format("the first eye's tail: {} constant-buffer updates, {} of them carrying a matrix key:", constantUpdates, withMatrix);
        for (Substitution::Matrix& m : gSubstitution.matrices) {
            report += std::format(" {} x{};", m.what, m.used);
            m.used = 0;
        }
        report += "\n  the matrices sit at (update size, offset): ";
        for (auto const& [where, count] : matrixAt) {
            report += std::format("{} B +{} x{}; ", where.first, where.second, count);
        }
        for (Substitution::Entry& e : gSubstitution.entries) {
            e.used = false;
        }
        report += "\n";
    }

    // Walk both in step.
    Cursor ca = TailOf(a);
    Cursor cb = b.tail != SIZE_MAX ? TailOf(b) : Cursor{b.bytes.data(), b.bytes.data() + b.bytes.size()};  // tails both (research/37)
    unsigned index = 0, structural = 0, pairs = 0, updatesCompared = 0, updatesDiffering = 0, chunksDiffering = 0,
        chunksCovered = 0, chunksUncovered = 0;
    std::map<std::pair<void*, std::uint32_t>, unsigned> uncoveredBy;  // (the bound PS or VS, offset) -> count
    std::vector<std::string> samples;
    void* boundShader[kStages]{};
    std::string firstMismatch;
    for (;;) {
        bool const hasA = ca.Next();
        bool const hasB = cb.Next();
        if (!hasA || !hasB) {
            if (hasA != hasB) {
                ++structural;
                if (firstMismatch.empty()) {
                    firstMismatch = std::format("entry {}: the {} stream ends first", index, hasA ? "second" : "first");
                }
            }
            break;
        }
        ++pairs;
        Header const& ha = *ca.header;
        Header const& hb = *cb.header;
        if (ha.op == Op::SetShader && ha.stage < kStages) {
            boundShader[ha.stage] = reinterpret_cast<Pointers const*>(ca.body)->ptrs[0];
        }
        std::size_t const cmpA = ComparableSize(ha);
        if (ha.op != hb.op || ha.stage != hb.stage || ha.n != hb.n || cmpA != ComparableSize(hb) ||
            std::memcmp(ca.body, cb.body, std::min<std::size_t>(cmpA, std::min<std::size_t>(ha.size, hb.size))) != 0) {
            ++structural;
            if (firstMismatch.empty()) {
                firstMismatch = std::format("entry {}: first {} (stage {}, n {}, {} bytes) vs second {} (stage {}, n {}, {} bytes)",
                    index, kOpNames[static_cast<unsigned>(ha.op)], ha.stage, ha.n, ha.size,
                    kOpNames[static_cast<unsigned>(hb.op)], hb.stage, hb.n, hb.size);
            }
            if (structural > 50) {
                break;  // out of step: no point going on
            }
            ++index;
            continue;
        }
        std::uint8_t const* payloadA = nullptr;
        std::uint8_t const* payloadB = nullptr;
        std::size_t payloadSize = 0;
        std::uint32_t kind = 0;
        void* resource = nullptr;
        if (ha.op == Op::UpdateSubresource) {
            auto const* const ua = reinterpret_cast<UpdateArgs const*>(ca.body);
            auto const* const ub = reinterpret_cast<UpdateArgs const*>(cb.body);
            if (ua->dataSize == ub->dataSize && ua->dataSize != 0) {
                payloadA = reinterpret_cast<std::uint8_t const*>(ua + 1);
                payloadB = reinterpret_cast<std::uint8_t const*>(ub + 1);
                payloadSize = ua->dataSize;
                kind = ua->kind;
                resource = ua->resource;
            }
        } else if (ha.op == Op::Unmap) {
            auto const* const ua = reinterpret_cast<UnmapArgs const*>(ca.body);
            auto const* const ub = reinterpret_cast<UnmapArgs const*>(cb.body);
            if (ua->dataSize == ub->dataSize && ua->dataSize != 0) {
                payloadA = reinterpret_cast<std::uint8_t const*>(ua + 1);
                payloadB = reinterpret_cast<std::uint8_t const*>(ub + 1);
                payloadSize = ua->dataSize;
                kind = ua->kind;
                resource = ua->resource;
            }
        }
        if (payloadA != nullptr) {
            ++updatesCompared;
            bool differs = false;
            gScratch.assign(payloadA, payloadA + payloadSize);
            gSubstitution.Apply(gScratch.data(), gScratch.size());  // the whole update: matrices span four chunks
            for (std::size_t o = 0; o + 16 <= payloadSize; o += 16) {
                if (std::memcmp(payloadA + o, payloadB + o, 16) == 0) {
                    continue;
                }
                differs = true;
                ++chunksDiffering;
                if (std::memcmp(gScratch.data() + o, payloadB + o, 16) == 0) {
                    ++chunksCovered;
                } else {
                    ++chunksUncovered;
                    void* const shader = boundShader[PS] != nullptr ? boundShader[PS] : boundShader[VS];
                    ++uncoveredBy[{shader, static_cast<std::uint32_t>(o)}];
                    if (samples.size() < 60) {
                        samples.push_back(std::format("  entry {} {} {} buffer {} ({} B) +{}: first ({}) second ({}) [VS {} PS {}]",
                            index, kOpNames[static_cast<unsigned>(ha.op)], kind == 1 ? "constant" : "other", resource,
                            payloadSize, o, Floats(payloadA + o, 4), Floats(payloadB + o, 4), boundShader[VS], boundShader[PS]));
                    }
                }
            }
            if (differs) {
                ++updatesDiffering;
            }
        }
        ++index;
    }
    report += std::format("\naligned pairs {}; structural mismatches {}{}\n", pairs, structural,
        firstMismatch.empty() ? "" : "; first: " + firstMismatch);
    report += std::format("buffer updates compared {}; differing {}; differing 16-byte chunks {}: covered by the substitution {}, "
        "not covered {}\n", updatesCompared, updatesDiffering, chunksDiffering, chunksCovered, chunksUncovered);
    unsigned keysUsed = 0;
    for (Substitution::Entry const& e : gSubstitution.entries) {
        keysUsed += e.used ? 1 : 0;
    }
    report += std::format("substitution keys used {} of {}; matrix keys used in the aligned updates:", keysUsed, gSubstitution.entries.size());
    for (Substitution::Matrix const& m : gSubstitution.matrices) {
        report += std::format(" {} x{};", m.what, m.used);
    }
    report += "\n";
    if (!uncoveredBy.empty()) {
        report += "\nnot covered, by (bound shader, offset): count\n";
        std::vector<std::pair<unsigned, std::pair<void*, std::uint32_t>>> sorted;
        for (auto const& [key, count] : uncoveredBy) {
            sorted.emplace_back(count, key);
        }
        std::sort(sorted.begin(), sorted.end(), [](auto const& x, auto const& y) { return x.first > y.first; });
        for (std::size_t i = 0; i < sorted.size() && i < 40; ++i) {
            report += std::format("  shader {} +{}: {}\n", sorted[i].second.first, sorted[i].second.second, sorted[i].first);
        }
        report += "\nsamples:\n";
        for (std::string const& s : samples) {
            report += s + "\n";
        }
    }
    bool const covered = structural == 0 && chunksUncovered == 0;
    report += std::format("\nverdict: {}\n", !replayable ? "the tail can't be replayed (" + blocker + ")"
        : structural != 0 ? "the streams don't align: the replay would issue the wrong calls"
        : chunksUncovered != 0 ? "aligned; some constant bytes differ beyond the view fields (listed): the replay would get those wrong"
        : "aligned and fully covered: the replay reproduces the engine's second eye");

    std::error_code ec;
    fs::path const dir = PerfDir();
    fs::create_directories(dir, ec);
    std::string safeTag;
    for (char const ch : tag) {
        if (std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '-' || ch == '_') safeTag += ch;
    }
    fs::path const path = dir / (Stamp() + (safeTag.empty() ? "" : "-" + safeTag) + "-eyediff.txt");
    {
        std::ofstream out(path, std::ios::binary);
        out << report;
    }
    log::Info("draw replay: eye diff: {} pairs, {} structural mismatches, {} differing chunks ({} covered, {} not), tail {}: {}",
        pairs, structural, chunksDiffering, chunksCovered, chunksUncovered, replayable ? "replayable" : "not replayable",
        mevr::ini::Utf8(path));
    return replayable && covered;
}

void RequestDiff(std::string const& tag) {
    std::lock_guard<std::mutex> const lock(gDiffMutex);
    gDiffPending = true;
    gDiffTag = tag;
}

bool DiffPending() {
    std::lock_guard<std::mutex> const lock(gDiffMutex);
    return gDiffPending;
}

std::string TakeDiffTag() {
    std::lock_guard<std::mutex> const lock(gDiffMutex);
    gDiffPending = false;
    return std::move(gDiffTag);
}

void OnPresentEnd() {
    if (!Attached()) {
        return;
    }
    t_recording = nullptr;
    SweepHeld();
    gBuffers.clear();
    gMapped.clear();
    for (Stream& s : gStreams) {
        if (s.bytes.capacity() > (64u << 20)) {
            s.bytes.Free();  // an unusual frame: give the memory back
            s.bytes.reserve(8u << 20);
        }
        s.Clear();
    }
}

void SetInversePair(bool on) {
    gInversePair.store(on, std::memory_order_relaxed);
}

void SetScreenMatrices(bool on) {
    gScreenMatricesOn.store(on, std::memory_order_relaxed);
}

void NotePixelShader(void* shader, void const* bytecode, std::size_t size) {
    if (shader == nullptr) {
        return;
    }
    ScreenShader found{};
    found.shader = shader;
    bool shadow = false, world = false;
    for (mevr::d3d11::reflect::Variable const& v : mevr::d3d11::reflect::Variables(bytecode, size, &WantScreenMatrix)) {
        if (found.count == std::size(found.vars) || v.size < 64 || v.rows != 4 || v.columns != 4 ||
            (v.varClass != 2 && v.varClass != 3)) {
            continue;
        }
        ScreenVar& out = found.vars[found.count++];
        out.slot = v.slot;
        out.offset = v.offset;
        out.rows = v.varClass == 2;
        out.world = v.name == "ScreenToWorld";
        shadow = shadow || !out.world;
        world = world || out.world;
    }
    std::lock_guard<std::mutex> const lock(gScreenShadersMutex);
    ScreenShaders const& now = *gScreenShaders;
    bool const listed = FindScreenShader(now, shader) != nullptr;
    if (!listed && found.count == 0) {
        return;   // most shaders: nothing to do (an address freed and reused for a plain shader isn't listed)
    }
    auto next = std::make_shared<ScreenShaders>();
    next->reserve(now.size() + 1);
    for (ScreenShader const& s : now) {
        if (s.shader != shader) {
            next->push_back(s);
        }
    }
    if (found.count != 0) {
        next->insert(std::lower_bound(next->begin(), next->end(), shader,
                         [](ScreenShader const& s, void* p) { return s.shader < p; }),
                     found);
        std::uint64_t const n = gScreenShaderCount.fetch_add(1, std::memory_order_relaxed) + 1;
        gScreenShadowShaders.fetch_add(shadow ? 1 : 0, std::memory_order_relaxed);
        gScreenWorldShaders.fetch_add(world ? 1 : 0, std::memory_order_relaxed);
        if (n <= 2) {
            log::Info("draw replay: pixel shader {} takes {} (b{} +{}, {}): the second eye's copy is corrected in the replay",
                shader, found.vars[0].world ? "ScreenToWorld" : "ScreenToShadowMatrix", found.vars[0].slot, found.vars[0].offset,
                found.vars[0].rows ? "rows" : "transposed");
        }
    }
    gScreenShaders = std::move(next);
}

void SetViewLayout(ViewLayout const& layout) {
    gLayout = layout;
    gInverseChecked = 0;
    log::Info("draw replay: view layout: translated view-projection at +{}, its inverse at +{}, the pre-view translation at +{} of the captured view bytes",
        layout.translatedViewProjection == SIZE_MAX ? -1 : static_cast<int>(layout.translatedViewProjection),
        layout.invTranslatedViewProjection == SIZE_MAX ? -1 : static_cast<int>(layout.invTranslatedViewProjection),
        layout.preViewTranslation == SIZE_MAX ? -1 : static_cast<int>(layout.preViewTranslation));
}

unsigned RecordedDraws(int stream) {
    return stream >= 0 && stream < 2 ? gStreams[stream].draws : 0u;
}

// Time-stamp counter ticks as milliseconds, the rate measured against the performance counter since the first call.
double TicksToMs(std::uint64_t ticks) {
    static std::uint64_t const tsc0 = __rdtsc();
    static LARGE_INTEGER const qpc0 = [] { LARGE_INTEGER q; QueryPerformanceCounter(&q); return q; }();
    static LARGE_INTEGER const freq = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return q; }();
    std::uint64_t const tsc = __rdtsc();
    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);
    double const seconds = static_cast<double>(qpc.QuadPart - qpc0.QuadPart) / static_cast<double>(freq.QuadPart);
    if (seconds < 0.5 || tsc <= tsc0 || ticks == 0) {
        return 0.0;
    }
    double const rate = static_cast<double>(tsc - tsc0) / seconds;   // ticks a second
    return static_cast<double>(ticks) / rate * 1000.0;
}

Stats TakeStats() {
    Stats s;
    s.replays = gReplays.exchange(0, std::memory_order_relaxed);
    s.failures = gFailures.exchange(0, std::memory_order_relaxed);
    s.recorded = gRecorded.exchange(0, std::memory_order_relaxed);
    s.recordedCalls = gRecordedCalls.exchange(0, std::memory_order_relaxed);
    s.recordedBytes = gRecordedBytes.exchange(0, std::memory_order_relaxed);
    s.replayedCalls = gReplayedCalls.exchange(0, std::memory_order_relaxed);
    s.substitutions = gSubstitutions.exchange(0, std::memory_order_relaxed);
    s.notReplayable = gNotReplayable.exchange(0, std::memory_order_relaxed);
    s.replayedDraws = gReplayedDraws.exchange(0, std::memory_order_relaxed);
    s.shiftedRects = gShiftedRects.exchange(0, std::memory_order_relaxed);
    s.matrixSubstitutions = gMatrixSubstitutions.exchange(0, std::memory_order_relaxed);
    s.rehooks = gRetaken.exchange(0, std::memory_order_relaxed);
    s.notedByHalcyon = gNotedByHalcyon.exchange(0, std::memory_order_relaxed);
    for (int i = 0; i < 4; ++i) {
        s.matrixHits[i] = gMatrixHits[i].exchange(0, std::memory_order_relaxed);
    }
    s.seenByOurs = gSeenByOurs.exchange(0, std::memory_order_relaxed);
    s.mapsCopied = gMapsCopied.exchange(0, std::memory_order_relaxed);
    s.mapCopyBytes = gMapCopyBytes.exchange(0, std::memory_order_relaxed);
    s.mapCopyMs = TicksToMs(gMapCopyTicks.exchange(0, std::memory_order_relaxed));
    s.tailDiscardFrames = gTailDiscardFrames.exchange(0, std::memory_order_relaxed);
    s.tailDiscards = gTailDiscards.exchange(0, std::memory_order_relaxed);
    s.mapsSkipped = gMapsSkipped.exchange(0, std::memory_order_relaxed);
    s.shadowCopies = gShadowCopies.exchange(0, std::memory_order_relaxed);
    s.eyeScissorRects = gEyeScissorRects.exchange(0, std::memory_order_relaxed);
    s.eyeScissorReissued = gEyeScissorReissued.exchange(0, std::memory_order_relaxed);
    s.eyeScissorExempt = gEyeScissorExempt.exchange(0, std::memory_order_relaxed);
    s.eyeScissorUnchanged = gEyeScissorUnchanged.exchange(0, std::memory_order_relaxed);
    s.held = gHeldTotal.exchange(0, std::memory_order_relaxed);
    s.heldSet = gHeldSetSize.load(std::memory_order_relaxed);
    s.elided = gElidedTotal.exchange(0, std::memory_order_relaxed);
    s.holdCalls = gHoldCallsTotal.exchange(0, std::memory_order_relaxed);
    s.holdRepeats = gHoldRepeatsTotal.exchange(0, std::memory_order_relaxed);
    s.screenShaders = gScreenShaderCount.load(std::memory_order_relaxed);
    s.screenShadowShaders = gScreenShadowShaders.load(std::memory_order_relaxed);
    s.screenWorldShaders = gScreenWorldShaders.load(std::memory_order_relaxed);
    s.screenPatched = gScreenPatched.exchange(0, std::memory_order_relaxed);
    s.screenMissed = gScreenMissed.exchange(0, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> const screenLock(gScreenShadersMutex);
        s.screenModel = gScreenModelVerdict;
    }
    std::lock_guard<std::mutex> const lock(gBlockerMutex);
    s.lastBlocker = gLastBlocker;
    return s;
}

void SetEyeScissor(bool active, float const fraction[4]) {
    ID3D11DeviceContext* const c = Context();
    if (!Attached() || c == nullptr) {
        return;
    }
    t_eyeScissor = active && fraction != nullptr;
    if (t_eyeScissor) {
        std::memcpy(t_eyeFraction, fraction, sizeof(t_eyeFraction));
        ApplyState(c, Next<SetStateFn>(kRSSetState));
        ReissueScissor(c, Next<SetScissorFn>(kRSSetScissorRects));
    } else {
        ApplyState(c, Next<SetStateFn>(kRSSetState));   // the engine's own state and rects back
        if (t_engineRectCount != 0) {
            Next<SetScissorFn>(kRSSetScissorRects)(c, t_engineRectCount, t_engineRects);
        }
    }
}

void ScissorExempt(bool on) {
    if (!Attached() || t_scissorExempt == on) {
        return;
    }
    if (t_recording != nullptr) {
        Reserve(*t_recording, Op::ScissorExempt, 0, on ? 1 : 0, 0);
    }
    t_scissorExempt = on;
    if (on) {
        gEyeScissorExempt.fetch_add(1, std::memory_order_relaxed);
    }
    ID3D11DeviceContext* const c = Context();
    if (c != nullptr) {
        ApplyState(c, Next<SetStateFn>(kRSSetState));
        ReissueScissor(c, Next<SetScissorFn>(kRSSetScissorRects));
    }
}

std::string StatsJson() {
    return std::format("{{\"attached\": {}, \"replays\": {}, \"replayFailures\": {}}}", Attached() ? "true" : "false",
        gReplays.load(std::memory_order_relaxed), gFailures.load(std::memory_order_relaxed));
}

} // namespace mevr::host::draw_replay
