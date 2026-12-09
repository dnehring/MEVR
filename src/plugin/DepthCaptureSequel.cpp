// SPDX-License-Identifier: MIT
// The per-eye depth layer's capture on the sequels (plugin/DepthCapture.hpp; research/80 sections 3-4, 11 and 13): ME2's and
// ME3's two engine scene renders a Present, each with its own view state, no replay (one file for both: what differs is in
// each Halcyon tree's call sites and RenderLevers' table: ME3's taller scene depth passes SceneSized/SourceFits, its galaxy
// capture's passes inside an eye render are left to the renderer guard). Each eye render
// draws its world into the engine's one scene depth and then its foreground pass clears it (forward-Z, to 1.0) before the
// foreground DPG, as on ME1; the next eye render overwrites it. So each render's depth is copied inside that render:
//   - the world's when its foreground pass begins (plugin/RenderLevers' depth taps, RenderPhase::ForegroundBegins), from
//     the scene depth (the texture the foreground pass clears, learned at that clear: MevrSeams::SceneDepthClear);
//   - the depth at its end only where it's needed (core FinalCopyNeeded: the foreground drew after its clear, or nothing
//     cleared the world), else the world's is the eye's whole depth;
//   - which render is which eye follows Halcyon's own left-eye snapshot (MevrSeams::FirstEyeColourCaptured, core PairLatch):
//     the left colour is the backbuffer at a late pass opening, not "render 0", so neither is the left depth.
// The projection's depth terms come from each render's first view (+0x60 views, +0xD0) at its end.
//
// Render thread throughout (the taps, the clear seam, the snapshot seam and the submit). Copies on the device's immediate
// context, which is where the scene's clears arrive (logged once; a deferred context stands the copies down).

#include "plugin/DepthCapture.hpp"
#include "halcyon/MevrMetricView.h"

#include "core/Log.hpp"
#include "engine/GameAdapter.hpp"
#include "plugin/RenderLevers.hpp"
#include "plugin/RenderLeversSeams.hpp"   // render_levers::Draws(): the renderer's draw count (MevrSeams::PerfDraw)

#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>
#include <string>

namespace mevr::host::depth_layer {
namespace capture {

char const* const kPassName[2] = {"pass 0's render", "pass 1's render"};
char const* const kWorldAtForeground = "when each eye render's foreground pass begins";

} // namespace capture

namespace {

using Microsoft::WRL::ComPtr;

std::atomic<bool> gOn{false};   // the taps are in: the seams' one atomic load while the layer is off

// One eye render's captures (a slot of core PairLatch).
struct Slot {
    Copy world, final;                       // kept from frame to frame (the textures), the flags below say this frame's
    int renderIndex = -1;
    void* renderer = nullptr;
    bool worldOk = false, finalOk = false;
    bool foregroundOpen = false;             // between ForegroundBegins and ForegroundEnds
    bool foregroundCleared = false;          // the foreground pass cleared the scene depth
    float foregroundClear = 1.0f;            // to this value
    std::uint32_t drawsAtClear = 0;          // render_levers::Draws() at that clear
    std::uint32_t foregroundDraws = 0;       // draws of the foreground pass after its clear (all of its draws without one)
    bool completed = false;
    std::uint64_t completedMs = 0;
    ComPtr<ID3D11Texture2D> opening;         // the render's first scene-sized depth clear's texture
    ComPtr<ID3D11Texture2D> foregroundTexture;   // the one the foreground cleared
    ComPtr<ID3D11Texture2D> source;          // what the world copy came from
    int clears = 0;                          // scene-sized depth clears in this render
    core::Terms terms;
    std::optional<vr::motion_capture::View> renderView;
    bool haveTerms = false;
    bool foregroundSeen = false, mayAtForeground = false, mayAtEnd = false;   // research/78 "AFW with DLSS": the copies' gate
};
Slot gSlots[core::PairLatch::kSlots];
core::PairLatch gLatch;
int gCurrent = -1;                           // the slot of the eye render in progress
ComPtr<ID3D11Texture2D> gSceneDepth;         // the scene depth (the texture the last foreground pass cleared)
core::Terms gLastTerms;
bool gHaveLastTerms = false;
ComPtr<ID3D11DeviceContext> gImmediate;     // the immediate context the scene's clears came on (the bound-target fallback)
bool gContextLogged = false;
bool gDeferred = false;                      // the scene's clears arrive on a deferred context: no copies (logged once)
bool gMsaaLogged = false;
bool gNotHookedLogged = false;

// The clear sequences of the session's first frames and the first gameplay frames (research/78 section 8's lines).
int gTapFramesLogged = 0, gGameplayFramesLogged = 0;
bool gRecord = false;
std::string gSequence;

// The 10 s line's counts.
struct Window {
    std::uint64_t renders = 0, latched = 0, pairs = 0, noLeft = 0, noRight = 0, mismatch = 0, termsDiffer = 0;
    std::uint64_t worldCopies = 0, finalCopies = 0, finalsSkipped = 0, worldFromAnother = 0;
};
Window gWindow;
std::atomic<std::uint64_t> gClearsOutside{0};   // any thread's: the clears outside an eye render
Limited gPairLog, gSceneLog, gAfwSourceLog;
int gLastLeftRender = -2, gLastRightRender = -2;
#if defined(MEVR_WITH_HALCYON_LE2)
int gAfwRenders = 0;
#endif

UINT ColourWidth() {
    UINT w = 0, h = 0;
    ExpectedSize(&w, &h);
    return w;
}
UINT ColourHeight() {
    UINT w = 0, h = 0;
    ExpectedSize(&w, &h);
    return h;
}

// A scene-sized depth texture: the colour source's width, at least its height (ME3's can be taller, research/80 4.3),
// a depth format we copy. Before the first submit (no colour size yet) one 512 or more wide.
bool SceneSized(D3D11_TEXTURE2D_DESC const& d) {
    UINT const w = ColourWidth(), h = ColourHeight();
    bool const sized = w != 0 ? (d.Width == w && d.Height >= h) : d.Width >= 512;
    return sized && FamilyOf(d.Format).copy != DXGI_FORMAT_UNKNOWN;
}

bool RecordSequence() {
    return gTapFramesLogged < kTapLogFrames || (gGameplayFramesLogged < kTapLogFrames && LastFrameGameplay());
}

void Append(std::string const& text) {
    if (gRecord && gSequence.size() < 900) {
        gSequence += text;
    }
}

// The texture this render's world (or end) is copied from: the scene depth learned at a foreground clear, else this
// render's opening clear's, else the depth target bound now (the first frame).
ComPtr<ID3D11Texture2D> SourceFor(Slot const& s, ID3D11DeviceContext* context) {
    D3D11_TEXTURE2D_DESC d{};
    if (gSceneDepth != nullptr) {
        gSceneDepth->GetDesc(&d);
        if (SceneSized(d) && d.SampleDesc.Count == 1) {
            return gSceneDepth;
        }
    }
    if (s.opening != nullptr) {
        return s.opening;
    }
    if (context != nullptr) {
        ComPtr<ID3D11DepthStencilView> dsv;
        context->OMGetRenderTargets(0, nullptr, &dsv);
        ComPtr<ID3D11Resource> bound;
        ComPtr<ID3D11Texture2D> texture;
        if (dsv != nullptr) {
            dsv->GetResource(&bound);
        }
        if (bound != nullptr && SUCCEEDED(bound.As(&texture))) {
            texture->GetDesc(&d);
            if (SceneSized(d) && d.SampleDesc.Count == 1) {
                return texture;
            }
        }
    }
    return nullptr;
}

ComPtr<ID3D11DeviceContext> ImmediateOf(ID3D11Texture2D* texture) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (texture != nullptr) {
        texture->GetDevice(&device);
    }
    if (device != nullptr) {
        device->GetImmediateContext(&context);
    }
    return context;
}

bool CopyFrom(Copy& c, ID3D11Texture2D* source) {
    if (source == nullptr || gDeferred) {
        return false;
    }
    ComPtr<ID3D11DeviceContext> const context = ImmediateOf(source);
    if (context == nullptr) {
        return false;
    }
    D3D11_TEXTURE2D_DESC d{};
    source->GetDesc(&d);
    return CopyInto(context.Get(), c, source, d);
}

void OnBegin(int renderIndex, void* renderer) {
    gCurrent = gLatch.Begin();
    Slot& s = gSlots[gCurrent];
    s.renderIndex = renderIndex;
    s.renderer = renderer;
    s.worldOk = s.finalOk = s.foregroundOpen = s.foregroundCleared = s.completed = false;
    s.foregroundClear = 1.0f;
    s.drawsAtClear = s.foregroundDraws = 0;
    s.completedMs = 0;
    s.opening.Reset();
    s.foregroundTexture.Reset();
    s.source.Reset();
    s.clears = 0;
    s.haveTerms = false;
    s.renderView.reset();
    s.foregroundSeen = s.mayAtForeground = s.mayAtEnd = false;
    ++gWindow.renders;
    if (!gRecord && RecordSequence()) {
        gRecord = true;
    }
    Append(std::format("render {} (slot {}): ", renderIndex, gCurrent));
}

void OnForegroundBegins(void* renderer) {
    if (gCurrent < 0 || gSlots[gCurrent].renderer != renderer) {
        return;
    }
    Slot& s = gSlots[gCurrent];
    s.foregroundOpen = true;
    s.foregroundSeen = true;
    s.mayAtForeground = MayCaptureNow();
    Append("(foreground) ");
    Settings const& settings = CurrentSettings();
    if (!MayCaptureNow() || !core::TakesWorldCopyAtForeground(settings.source)) {
        return;   // no copy on a frame that can't carry depth (research/78 section 6.1)
    }
    ComPtr<ID3D11Texture2D> const source = SourceFor(s, gImmediate.Get());
    s.worldOk = CopyFrom(s.world, source.Get());
    s.source = source;
    gWindow.worldCopies += s.worldOk ? 1u : 0u;
}

void OnForegroundEnds(void* renderer, std::uint32_t draws) {
    if (gCurrent < 0 || gSlots[gCurrent].renderer != renderer) {
        return;
    }
    Slot& s = gSlots[gCurrent];
    s.foregroundOpen = false;
    s.foregroundDraws = s.foregroundCleared ? render_levers::Draws() - s.drawsAtClear : draws;
    Append(std::format("(foreground drew {}) ", s.foregroundDraws));
}

void OnEnd(void* renderer, float const* projection) {
    if (gCurrent < 0 || gSlots[gCurrent].renderer != renderer) {
        return;
    }
    Slot& s = gSlots[gCurrent];
    if (projection != nullptr) {
        s.terms = core::TermsOf(projection);
        s.haveTerms = true;
        gLastTerms = s.terms;
        gHaveLastTerms = true;
    }
    Settings const& settings = CurrentSettings();
    s.mayAtEnd = MayCaptureNow();
    if (MayCaptureNow()) {
        if ((settings.motionSnapshot || settings.temporalGuides
#if defined(MEVR_WITH_HALCYON_LE2)
             || settings.alternateFrameWarp
#endif
            ) && s.haveTerms) {
            vr::motion_capture::View view;
            if (render_levers::ReadRenderMotionView(renderer, view)) {
                s.renderView = view;
            }
        }
        if (core::FinalCopyNeeded(settings.source, s.foregroundCleared, s.foregroundDraws)) {
            ComPtr<ID3D11Texture2D> const source = s.foregroundTexture != nullptr ? s.foregroundTexture
                                                 : s.source != nullptr           ? s.source
                                                                                 : SourceFor(s, nullptr);
            s.finalOk = CopyFrom(s.final, source.Get());
            gWindow.finalCopies += s.finalOk ? 1u : 0u;
        } else {
            ++gWindow.finalsSkipped;
        }
    }
    s.completed = true;
    s.completedMs = GetTickCount64();
    gLatch.Completed(gCurrent);
#if defined(MEVR_WITH_HALCYON_LE2)
    if (settings.alternateFrameWarp) ++gAfwRenders;
#endif
    Append("| ");
    gCurrent = -1;
}

void RenderDepthTap(render_levers::RenderPhase phase, int renderIndex, void* renderer, float const* projection,
                    std::uint32_t foregroundDraws) {
    if (Faulted() || !TapThread()) {
        return;
    }
    __try {
        [&] {
            switch (phase) {
            case render_levers::RenderPhase::Begin: OnBegin(renderIndex, renderer); break;
            case render_levers::RenderPhase::ForegroundBegins: OnForegroundBegins(renderer); break;
            case render_levers::RenderPhase::ForegroundEnds: OnForegroundEnds(renderer, foregroundDraws); break;
            case render_levers::RenderPhase::End: OnEnd(renderer, projection); break;
            }
        }();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteFault("an eye render's tap");
    }
}

void OnClear(ID3D11DeviceContext* context, ID3D11DepthStencilView* view, unsigned flags, float depth) {
    int renderIndex = -1;
    if (!render_levers::CurrentEyeRender(&renderIndex) || gCurrent < 0) {
        gClearsOutside.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (!TapThread()) {
        return;
    }
    if (!gContextLogged) {
        gContextLogged = true;
        bool const immediate = context->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE;
        if (immediate) {
            gImmediate = context;
            log::Info("depth layer: the scene's clears arrive on the immediate context (the copies go on it)");
        } else {
            gDeferred = true;
            log::Warn("depth layer: the scene's clears arrive on a deferred context: no copies (research/80 section 3.3's "
                      "in-stream variant isn't built)");
        }
    }
    ComPtr<ID3D11Resource> resource;
    view->GetResource(&resource);
    ComPtr<ID3D11Texture2D> texture;
    if (resource == nullptr || FAILED(resource.As(&texture))) {
        return;
    }
    D3D11_TEXTURE2D_DESC d{};
    texture->GetDesc(&d);
    Slot& s = gSlots[gCurrent];
    bool const depthClear = (flags & D3D11_CLEAR_DEPTH) != 0;
    bool const sized = depthClear && SceneSized(d);
    char const* role = "other";
    if (sized && d.SampleDesc.Count != 1) {
        role = "multisampled (no depth)";
        if (!gMsaaLogged) {
            gMsaaLogged = true;
            log::Warn("depth layer: the scene depth is multisampled (x{}): no depth (a Texture2DMS path isn't built)",
                d.SampleDesc.Count);
        }
    } else if (sized) {
        ++s.clears;
        if (s.opening == nullptr && !s.foregroundOpen && !s.foregroundCleared) {
            s.opening = texture;
            role = "scene, the render's opening";
        } else if (s.foregroundOpen && !s.foregroundCleared) {
            s.foregroundCleared = true;
            s.foregroundClear = depth;
            s.foregroundTexture = texture;
            s.drawsAtClear = render_levers::Draws();
            role = "scene, the foreground's";
            // The world was copied from another texture than the one the foreground clears (a scene depth that moved
            // between frames): that copy isn't this render's world; the next frame copies the one learned here.
            if (s.worldOk && s.source.Get() != texture.Get()) {
                s.worldOk = false;
                ++gWindow.worldFromAnother;
                role = "scene, the foreground's (the world was copied from another texture: dropped)";
            }
            if (gSceneDepth.Get() != texture.Get()) {
                bool const first = gSceneDepth == nullptr;
                gSceneDepth = texture;
                if (Allow(gSceneLog, 4)) {
                    log::Info("depth layer: the scene depth is {} {}x{} fmt {} (learned at the foreground's clear{})",
                        static_cast<void const*>(texture.Get()), d.Width, d.Height, static_cast<int>(d.Format),
                        first ? "" : "; it changed");
                }
            }
        } else {
            role = "scene";
        }
    }
    Append(std::format("[{}x{} fmt {} x{} depth {:.3f} flags {} {}] ", d.Width, d.Height, static_cast<int>(d.Format),
        d.SampleDesc.Count, depth, flags, role));
}

bool EyeOf(core::SequelChoice const& c, Slot const& s, Copy const** copy) {
    *copy = c.choice.source == core::Source::FinalOnly ? (s.finalOk ? &s.final : nullptr) : (s.worldOk ? &s.world : nullptr);
    return c.usable && *copy != nullptr;
}

} // namespace

namespace capture {

void Install(bool on) {
    bool const hooked = render_levers::DepthTapsHooked();
    gOn.store(on && hooked, std::memory_order_relaxed);
    render_levers::SetRenderDepthTap(on && hooked ? &RenderDepthTap : nullptr);
    if (on && hooked) {
        log::Info("depth layer: {} enabled on the instance; the taps are in (every eye render's foreground pass and finish, "
                  "the scene depth's clears, the left eye's snapshot)", "XR_KHR_composition_layer_depth");
    } else if (on && !gNotHookedLogged) {
        gNotHookedLogged = true;
        log::Warn("depth layer: {} enabled on the instance, but the render levers' depth taps aren't hooked on this game "
                  "(their line says why): no depth", "XR_KHR_composition_layer_depth");
    }
}

FrameDepth Take(MevrSeams::DepthLayerFrame const& frame, D3D11_TEXTURE2D_DESC const& colour, std::uint64_t nowMs,
                bool beforeEyeCopy) {
    Settings const& settings = CurrentSettings();
    FrameDepth fd;
    auto const pair = beforeEyeCopy ? gLatch.PeekPair(frame.captureSequence) : gLatch.Submit(frame.captureSequence);
    if (!beforeEyeCopy) {
        switch (pair.why) {
        case core::PairLatch::Pair::Why::Valid: ++gWindow.pairs; break;
        case core::PairLatch::Pair::Why::NoLeft: ++gWindow.noLeft; break;
        case core::PairLatch::Pair::Why::NoRight: ++gWindow.noRight; break;
        case core::PairLatch::Pair::Why::SequenceMismatch: ++gWindow.mismatch; break;
        }
    }
    fd.haveTerms = gHaveLastTerms;
    fd.terms = gLastTerms;
    if (!pair.valid) {
        return fd;
    }
    Slot const* const slots[2] = {&gSlots[pair.left], &gSlots[pair.right]};
    if (settings.temporalGuides && frame.worldIdentity && slots[0]->renderView && slots[1]->renderView) {
        MevrMetricView::RasterView views[2];
        for (int pass = 0; pass < 2; ++pass) {
            auto const& v = *slots[pass]->renderView;
            views[pass] = {v.tvp, v.preViewTranslation};
        }
        MevrMetricView::RasterPair raster;
        fd.matchedRasterPair = MevrMetricView::MatchRaster(frame.worldIdentity, frame.pass0Eye, views, raster);
        if (fd.matchedRasterPair) {
            for (int pass = 0; pass < 2; ++pass) {
                fd.pass[pass].jitterNdc = raster.jitter;
                fd.forwardUv[pass] = raster.forwardUv[pass];
            }
        }
    }
    if (slots[0]->renderIndex != gLastLeftRender || slots[1]->renderIndex != gLastRightRender) {
        gLastLeftRender = slots[0]->renderIndex;
        gLastRightRender = slots[1]->renderIndex;
        if (Allow(gPairLog, 4)) {
            log::Info("depth layer: the left eye's depth is render {}'s, the right's render {}'s (the pair latch: the renderer's "
                      "left-eye snapshot {} came after render {} ended)", gLastLeftRender, gLastRightRender, frame.captureSequence,
                gLastLeftRender);
        }
    }
    D3D11_TEXTURE2D_DESC colour1{};
    if (frame.colour[1] != nullptr) {
        frame.colour[1]->GetDesc(&colour1);
    }
    bool usable = true, fits = true;
    for (int pass = 0; pass < 2; ++pass) {
        Slot const& s = *slots[pass];
        EyeDepth& e = fd.pass[pass];
        e.copyColour = true;
        if (s.haveTerms) {
            e.projection = s.terms;
            e.renderView = s.renderView;
        }
        e.world = s.worldOk;
        e.final = s.finalOk;
        e.worldCopy = &s.world;
        e.finalCopy = &s.final;
        core::SequelChoice const c = core::ChooseSequelSource(settings.source, s.worldOk, s.finalOk, s.foregroundCleared);
        e.choice = c.choice;
        e.singleDepthComplete = settings.source == core::Source::Compose &&
            ((c.choice.source == core::Source::FinalOnly && s.finalOk && !s.foregroundCleared) ||
             (c.choice.source == core::Source::WorldOnly && s.worldOk && s.foregroundCleared && s.foregroundDraws == 0));
        e.foregroundClear = s.foregroundClear;
        e.srcWidth = colour.Width;
        e.srcHeight = colour.Height;
        e.sceneClears = s.clears;
        Copy const* copy = nullptr;
        usable = usable && EyeOf(c, s, &copy) && s.completed && nowMs - s.completedMs <= kCaptureFreshMs;
        fits = fits && copy != nullptr && core::SourceFits(copy->desc.Width, copy->desc.Height, colour.Width, colour.Height,
                                                           copy->desc.SampleDesc.Count);
        // Compose reads both copies: the end must fit as well.
        if (c.choice.source == core::Source::Compose) {
            fits = fits && core::SourceFits(s.final.desc.Width, s.final.desc.Height, colour.Width, colour.Height,
                                            s.final.desc.SampleDesc.Count);
        }
    }
    fd.both = usable;
    fd.sizesMatch = usable && fits && (frame.colour[1] == nullptr || (colour1.Width == colour.Width && colour1.Height == colour.Height)) &&
                    frame.eyeWidth[0] == frame.eyeWidth[1] && frame.eyeHeight[0] == frame.eyeHeight[1] && frame.eyeWidth[0] > 0;
    fd.worldBoth = slots[0]->worldOk && slots[1]->worldOk;
    // Both eyes share the depth terms (mode 2 rewrites only P[0], P[5], P[8], P[9] of the GPU matrix): if they don't, neither
    // eye's depth is read under one range.
    if (slots[0]->haveTerms && slots[1]->haveTerms) {
        core::Terms const& a = slots[0]->terms;
        core::Terms const& b = slots[1]->terms;
        if (std::fabs(a.p10 - b.p10) > 1e-6f || std::fabs(a.p14 - b.p14) > 1e-6f * std::fmax(1.0f, std::fabs(a.p14)) ||
            a.p11 != b.p11 || a.p15 != b.p15) {
            if (!beforeEyeCopy) ++gWindow.termsDiffer;
            fd.haveTerms = false;
            if (Allow(gPairLog, 4)) {
                log::Info("depth layer: the eyes' depth terms differ (P[10] {:.7f} / {:.7f}, P[14] {:.7f} / {:.7f}): no depth",
                    a.p10, b.p10, a.p14, b.p14);
            }
        } else {
            fd.terms = slots[1]->terms;
        }
    }
    return fd;
}

bool HeldView(int gameMode) {
    bool held = MevrSeams::WorldUiOwnsGui(gameMode);
#if defined(MEVR_WITH_MAIN_MENU)
    held = held || MevrSeams::WorldViewHeld(gameMode) != 0 || MevrSeams::GalaxyOwnsPresentation(gameMode) ||
           MevrSeams::ConversationInWorld();
#endif
    return held;
}

bool Gameplay(int gameMode) {
    return engine::adapter::GameMode(gameMode) == engine::adapter::Mode::OnFoot;
}

void EndFrame() {
#if defined(MEVR_WITH_HALCYON_LE2)
    gAfwRenders = 0;
#endif
    if (gRecord && !gSequence.empty()) {
        std::string label;
        if (gTapFramesLogged < kTapLogFrames) {
            label = std::format("frame {}", ++gTapFramesLogged);
        } else if (gGameplayFramesLogged < kTapLogFrames && LastFrameGameplay()) {
            label = std::format("gameplay frame {}", ++gGameplayFramesLogged);
        }
        if (!label.empty()) {
            log::Info("depth layer: {} depth clears: {}", label, gSequence);
        }
    }
    gRecord = false;
    gSequence.clear();
    gCurrent = -1;
}

void Drop() {
#if defined(MEVR_WITH_HALCYON_LE2)
    gAfwRenders = 0;
#endif
    MevrMetricView::ClearRasterPairs();
    for (Slot& s : gSlots) {
        s = Slot{};
    }
    gLatch = core::PairLatch{};
    gCurrent = -1;
    gSceneDepth.Reset();
    gImmediate.Reset();
    gContextLogged = false;   // the new thread's first clear says again where they arrive
    gHaveLastTerms = false;
}

bool OffersPeek() {
    return true;
}

#if defined(MEVR_WITH_HALCYON_LE2)
bool PeekAlternateEye(bool single, std::uint64_t sequence, D3D11_TEXTURE2D_DESC const& colour, EyeDepth (&eyes)[2],
                      char const** failure) {
    auto reject = [failure](char const* reason) {
        if (failure) *failure = reason;
        return false;
    };
    if (Faulted()) return reject("depth-tap-fault");
    if (gAfwRenders != (single ? 1 : 2)) return reject("depth-render-count");
    int indices[] = {gLatch.lastCompleted, -1};
    if (!single) {
        auto const pair = gLatch.PeekPair(sequence);
        if (!pair.valid) {
            using Why = core::PairLatch::Pair::Why;
            if (pair.why == Why::SequenceMismatch) return reject("depth-latch-sequence");
            return reject(pair.why == Why::NoLeft ? "depth-latch-pass0" : "depth-latch-pass1");
        }
        indices[0] = pair.left;
        indices[1] = pair.right;
    }
    auto const now = GetTickCount64();
    for (int i = 0; i < (single ? 1 : 2); ++i) {
        if (indices[i] < 0 || indices[i] >= core::PairLatch::kSlots) return reject("depth-slot");
        Slot const& s = gSlots[indices[i]];
        if (!s.completed || now - s.completedMs > kCaptureFreshMs) return reject("depth-stale");
        if (!s.haveTerms || !s.renderView) return reject("depth-camera");
        core::SequelChoice const choice = core::ChooseSequelSource(core::Source::Compose, s.worldOk, s.finalOk, s.foregroundCleared);
        Copy const* picked = nullptr;
        if (!EyeOf(choice, s, &picked) || !picked || !picked->view) {
            if (Allow(gAfwSourceLog, 12)) {
                log::Info("depth layer: AFW pass {} has no depth copy (render {}: foreground hook {}, gate {} there and {} at the "
                          "end; world copy {}, final copy {}, foreground cleared {} and drew {})", i, s.renderIndex,
                          s.foregroundSeen, s.mayAtForeground, s.mayAtEnd, s.worldOk, s.finalOk, s.foregroundCleared,
                          s.foregroundDraws);
            }
            return reject("depth-source");
        }
        auto fits = [&colour](Copy const& c) {
            return c.view && core::SourceFits(c.desc.Width, c.desc.Height, colour.Width, colour.Height, c.desc.SampleDesc.Count);
        };
        if (!fits(*picked) || (choice.choice.source == core::Source::Compose && !fits(s.final)))
            return reject("depth-texture-shape");
        auto& eye = eyes[i];
        eye.renderView = s.renderView;
        eye.projection = s.terms;
        eye.choice = choice.choice;
        eye.worldCopy = picked;
        eye.finalCopy = choice.choice.source == core::Source::Compose ? &s.final : picked;
        eye.foregroundClear = s.foregroundClear;
    }
    return true;
}

bool AlternateEyeGuides(std::uint64_t world, D3D11_TEXTURE2D_DESC const& colour, EyeDepth (&eyes)[2]) {
    if (!world || !eyes[0].renderView || !eyes[1].renderView) return false;
    MevrMetricView::RasterView views[2];
    for (int pass = 0; pass < 2; ++pass) views[pass] = {eyes[pass].renderView->tvp, eyes[pass].renderView->preViewTranslation};
    // The two renders name themselves by their matrices; which eye the plan called pass 0 is tried both ways.
    MevrMetricView::RasterPair raster;
    if (!MevrMetricView::MatchRaster(world, 0, views, raster) && !MevrMetricView::MatchRaster(world, 1, views, raster))
        return false;
    for (int pass = 0; pass < 2; ++pass) {
        auto& eye = eyes[pass];
        eye.jitterNdc = raster.jitter;
        // PeekAlternateEye proved the copies fresh and of the colour's shape (the picked copy, and the final one to compose).
        eye.world = eye.final = true;
        eye.singleDepthComplete = eye.choice.source != core::Source::Compose;
        eye.srcWidth = colour.Width;
        eye.srcHeight = colour.Height;
        eye.copyColour = true;   // pass 0's colour is the renderer's render-target-only capture
    }
    return true;
}
#endif

bool PeekWorld(int pass, std::uint64_t nowMs, Peek* out) {
    if (out == nullptr || Faulted()) {
        return false;
    }
    // The pair the submit will take: the latched left render, and the last render completed after it.
    int const slot = pass == 0 ? gLatch.left : (gLatch.lastCompleted != gLatch.left ? gLatch.lastCompleted : -1);
    if (slot < 0 || slot >= core::PairLatch::kSlots) {
        return false;
    }
    Slot const& s = gSlots[slot];
    if (!s.completed || !s.worldOk || !s.world.view || nowMs - s.completedMs > kCaptureFreshMs) {
        return false;
    }
    UINT expectW = 0, expectH = 0;
    ExpectedSize(&expectW, &expectH);
    out->view = s.world.view.Get();
    out->width = s.world.desc.Width;
    out->height = s.world.desc.Height;
    out->usedWidth = expectW > 0 ? std::min(expectW, out->width) : out->width;
    out->usedHeight = expectH > 0 ? std::min(expectH, out->height) : out->height;
    out->terms = s.haveTerms ? s.terms : gLastTerms;
    out->haveTerms = s.haveTerms || gHaveLastTerms;
    return true;
}

std::string WindowText() {
    Window const w = gWindow;
    gWindow = {};
    std::uint64_t const other = render_levers::TakeDepthTapsOtherRenderer();
    return std::format("; eye renders {} (foreground or finish of another renderer {}), pairs: latched {}, submitted {}, no left {}, "
                       "no right render {}, sequence mismatch {}; terms differ {}; world copies {}, end copies {} (skipped {}: "
                       "the foreground drew nothing; world copies of another texture than the foreground's clear {}); clears outside an eye render {}",
        w.renders, other, w.latched, w.pairs, w.noLeft, w.noRight, w.mismatch, w.termsDiffer, w.worldCopies, w.finalCopies,
        w.finalsSkipped, w.worldFromAnother, gClearsOutside.exchange(0, std::memory_order_relaxed));
}

} // namespace capture
} // namespace mevr::host::depth_layer

// ---- The sequels' render-thread seams (src/halcyon/MevrSeams.h, group 4) ---------------------------------------------------
namespace MevrSeams {

namespace dl = mevr::host::depth_layer;

void SceneDepthClear(ID3D11DeviceContext* context, ID3D11DepthStencilView* view, unsigned flags, float depth) noexcept {
    if (!dl::gOn.load(std::memory_order_relaxed) || context == nullptr || view == nullptr || dl::Faulted()) {
        return;
    }
    __try {
        dl::OnClear(context, view, flags, depth);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dl::NoteFault("a depth clear's seam");
    }
}

void FirstEyeColourCaptured(ID3D11DeviceContext* context, std::uint64_t sequence) noexcept {
    (void)context;
    if (!dl::gOn.load(std::memory_order_relaxed) || dl::Faulted() || !dl::TapThread()) {
        return;
    }
    dl::gLatch.LeftTaken(sequence);
    ++dl::gWindow.latched;
    dl::Append(std::format("(left eye's snapshot {}) ", sequence));
}

} // namespace MevrSeams
