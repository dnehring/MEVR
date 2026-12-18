// SPDX-License-Identifier: MIT
// The per-eye depth layer's capture on LE1 (plugin/DepthCapture.hpp; research/78 sections 3 and 6): ME1's one-Draw frames
// (sharePass 5). The first eye renders normally while plugin/DrawReplay records its tail, and the second eye is the tail
// replayed in the render's finish; both draw into the engine's one scene depth, one after the other. Each eye's world depth
// is copied when the first eye's foreground pass begins (plugin/RenderLevers' eye-render tap, phase 3) and at the same point
// of the replay's stream (DrawReplay's clear and draw taps), its depth at the render's end after each (phases 0 and 1); the
// census and the clear sequences are logged on the first frames. Moved unchanged from plugin/DepthLayer.cpp when the sequels
// took its shared part (research/80 section 6): the same copies, the same logs.
//
// Render thread throughout: the taps run inside the frame's eye render (FSceneRenderer::Render, through plugin/DrawReplay
// and plugin/RenderLevers); the game's D3D11 device is single-threaded.

#include "plugin/DepthCapture.hpp"

#include "core/Log.hpp"
#include "halcyon/le1/mevr_bridge.h"
#include "plugin/DrawReplay.hpp"
#include "plugin/RenderLevers.hpp"
#include "plugin/TestLoop.hpp"

#include <array>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace mevr::host::depth_layer {
namespace capture {

char const* const kPassName[2] = {"first eye", "replay"};
char const* const kWorldAtForeground = "when the first eye's foreground pass begins (and at its draw in the replay)";

} // namespace capture

namespace {

using Microsoft::WRL::ComPtr;

int gGameplayFramesLogged = 0;

// ---- The frame's captures (taps) --------------------------------------------------------------------------------
struct Pass {
    core::Terms projection{};
    std::optional<std::array<float,2>> jitterNdc;
    std::optional<vr::motion_capture::View> renderView;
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
std::array<Pass, 2>& gPass = *new std::array<Pass, 2>();
int gForegroundMark = -1;             // the first eye's draws before its foreground pass began, this frame
ComPtr<ID3D11Texture2D>& gSceneDepth = *new ComPtr<ID3D11Texture2D>();  // the depth the first eye's draws bind most (learned on census frames)
std::array<Copy, 2>& gWorld = *new std::array<Copy, 2>();
std::array<Copy, 2>& gFinal = *new std::array<Copy, 2>();
core::Terms gTerms;
bool gHaveTerms = false;
bool gReplayFailed = false;
bool gFrameDone = false;            // the last eye render finished (phase 1 or 2): the next first-eye clear is a new frame's
std::uint64_t gCapturedMs = 0;
int gTapFramesLogged = 0;

UINT ExpectW() {
    UINT w = 0, h = 0;
    ExpectedSize(&w, &h);
    return w;
}
UINT ExpectH() {
    UINT w = 0, h = 0;
    ExpectedSize(&w, &h);
    return h;
}

// Whether this frame's clears are recorded for the log: the session's first frames, then the first gameplay frames'
// (the front end's tail differs from gameplay's).
bool RecordSequence() {
    return gTapFramesLogged < kTapLogFrames || (gGameplayFramesLogged < kTapLogFrames && LastFrameGameplay());
}

// The texture an eye's depth is copied from: the one its draws bind most (run 3's census) when it has the colour's size,
// else the scene depth's clear saw.
ComPtr<ID3D11Resource> SceneSource(int pass, D3D11_TEXTURE2D_DESC& desc) {
    UINT const expectW = ExpectW(), expectH = ExpectH();
    if (gSceneDepth != nullptr) {
        gSceneDepth->GetDesc(&desc);
        if (expectW == 0 || (desc.Width == expectW && desc.Height == expectH)) {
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
    UINT const expectW = ExpectW(), expectH = ExpectH();
    D3D11_TEXTURE2D_DESC desc{};
    ComPtr<ID3D11Resource> src = SceneSource(pass, desc);
    if (src == nullptr) {
        // Nothing learned yet and no clear before this point (the foreground's clear comes after it, run 4): the depth
        // target bound now, if it has the colour's size.
        src = BoundDepthTarget(context, expectW, expectH, false, desc);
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
    if (!SampleFrame()) {
        return;
    }
    UINT const expectW = ExpectW(), expectH = ExpectH();
    Pass const& p = gPass[0];
    Pass::Target const* best = nullptr;
    for (Pass::Target const& t : p.targets) {
        bool const sized = expectW == 0 ? t.width >= 512 : (t.width == expectW && t.height == expectH);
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
        SampleLabel(), CensusText(gPass[0]), CensusText(gPass[1]), gForegroundMark, static_cast<void const*>(gSceneDepth.Get()),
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
    if (Faulted() || pass < 0 || pass > 1 || context == nullptr || view == nullptr) {
        return;
    }
    if (!TapThread()) {
        return;   // a new Present thread's first frame, or a stray: the submit says which
    }
    if (pass == 0 && gFrameDone) {
        ResetPasses();
    }
    bool const record = RecordSequence();
    bool const mayCapture = MayCaptureNow();
    if (!mayCapture && !record) {
        return;   // this frame can't carry depth: nothing to look at
    }
    Settings const& settings = CurrentSettings();
    __try {
        // Run 4: the foreground's depth clear comes right after the first eye's foreground mark; in the replay the world
        // is copied before it (at the draw after it, it was already 1.0).
        if (pass == 1 && mayCapture && settings.worldAtForeground && settings.source != core::Source::FinalOnly &&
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
            UINT const expectW = ExpectW(), expectH = ExpectH();
            bool const sizeOk = expectW != 0 ? (desc.Width == expectW && desc.Height == expectH) : desc.Width >= 512;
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
            if (scene && !p.world && !settings.worldAtForeground &&
                core::TakesWorldCopy(settings.source, p.sceneClears, settings.worldClear)) {
                if (mayCapture) {
                    p.world = CopyInto(context, gWorld[pass], resource.Get(), desc);
                    p.foregroundClear = depth;
                    role = p.world ? "scene, the world copied" : "scene, the copy failed";
                } else {
                    role = "scene, the world's clear (no copy: this frame carries no depth)";
                }
            }
            // The first scene clear after the world was copied is the foreground's: compose against its value.
            if (scene && p.world && settings.worldAtForeground && !p.foregroundClearSeen) {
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
        NoteFault("a depth clear's tap");
    }
}

void DepthDrawTap(ID3D11DeviceContext* context, int pass) {
    if (Faulted() || pass < 0 || pass > 1 || context == nullptr || !TapThread()) {
        return;
    }
    if (pass == 0 && gFrameDone) {
        ResetPasses();
    }
    Settings const& settings = CurrentSettings();
    __try {
        [&] {
            Pass& p = gPass[pass];
            int const ordinal = p.draws++;
            if (SampleFrame()) {
                CensusDraw(context, p, ordinal);
            }
            // The replay's draw where the first eye's foreground began: the world's depth of the second eye, before it.
            if (pass == 1 && MayCaptureNow() && settings.worldAtForeground && settings.source != core::Source::FinalOnly &&
                core::ReplayWorldCopyDue(ordinal, gForegroundMark, p.world)) {
                CopyWorld(context, 1);
            }
        }();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteFault("a draw's tap");
    }
}

void EyeRenderTap(int phase, float const* projection, vr::motion_capture::View const* view, float const* jitterNdc) {
    if (Faulted() || !TapThread()) {
        return;
    }
    Settings const& settings = CurrentSettings();
    __try {
        [&] {
            ComPtr<ID3D11DeviceContext> context;
            if (ID3D11DeviceContext* c = draw_replay::Context()) {
                context = c;
            }
            bool const mayCapture = MayCaptureNow();
            if (phase == 3) {   // the first eye's foreground pass begins: the world's depth is whole (run 3)
                if (gFrameDone) {
                    ResetPasses();
                }
                gForegroundMark = gPass[0].draws;
                if (mayCapture && settings.worldAtForeground && settings.source != core::Source::FinalOnly && !gPass[0].world) {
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
            if ((settings.motionSnapshot || settings.temporalGuides) && view != nullptr) {
                p.renderView = *view;
                p.projection = projection ? core::TermsOf(projection) : core::Terms{};
                if (jitterNdc) p.jitterNdc = std::array{jitterNdc[0],jitterNdc[1]};
                else p.jitterNdc.reset();
            }
            // A replay with no draw after the foreground's mark: its world is its end.
            if (phase == 1 && mayCapture && settings.worldAtForeground && settings.source != core::Source::FinalOnly &&
                core::ReplayWorldCopyDue(p.draws, gForegroundMark, p.world)) {
                CopyWorld(context.Get(), 1);
            }
            D3D11_TEXTURE2D_DESC desc{};
            ComPtr<ID3D11Resource> const scene = SceneSource(pass, desc);
            if (context == nullptr || scene == nullptr || !mayCapture) {
                return;   // no copy on a frame that can't carry depth (research/78 section 6.1)
            }
            p.final = CopyInto(context.Get(), gFinal[pass], scene.Get(), desc);
            p.finalFrom = scene.Get();
            gCapturedMs = GetTickCount64();
        }();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        NoteFault("the eye render's tap");
    }
}

} // namespace

namespace capture {

void Install(bool on) {
    if (on) {
        draw_replay::SetDepthClearTap(&DepthClearTap);
        draw_replay::SetDepthDrawTap(&DepthDrawTap);
        render_levers::SetEyeRenderTap(&EyeRenderTap);
        log::Info("depth layer: {} enabled on the instance; the taps are in (sharePass = 5 gives each eye its depth)",
            "XR_KHR_composition_layer_depth");
    } else {
        draw_replay::SetDepthClearTap(nullptr);
        draw_replay::SetDepthDrawTap(nullptr);
        render_levers::SetEyeRenderTap(nullptr);
    }
}

FrameDepth Take(MevrSeams::DepthLayerFrame const& frame, D3D11_TEXTURE2D_DESC const& colour, std::uint64_t nowMs, bool) {
    Settings const& settings = CurrentSettings();
    FrameDepth fd;
    fd.matchedRasterPair = frame.exactMetricLatch;
    fd.both = gPass[0].final && gPass[1].final && !gReplayFailed && nowMs - gCapturedMs <= kCaptureFreshMs;
    fd.sizesMatch = fd.both && gFinal[0].desc.Width == gFinal[1].desc.Width && gFinal[0].desc.Height == gFinal[1].desc.Height &&
                    (frame.colour[0] == nullptr || (colour.Width == gFinal[0].desc.Width && colour.Height == gFinal[0].desc.Height)) &&
                    frame.eyeWidth[0] == frame.eyeWidth[1] && frame.eyeHeight[0] == frame.eyeHeight[1] && frame.eyeWidth[0] > 0;
    fd.worldBoth = gPass[0].world && gPass[1].world;
    for (int pass = 0; pass < 2; ++pass) {
        EyeDepth& e = fd.pass[pass];
        fd.forwardUv[pass] = {frame.forwardUv[pass][0], frame.forwardUv[pass][1]};
        e.projection = gPass[pass].projection;
        e.renderView = gPass[pass].renderView;
        e.jitterNdc = gPass[pass].jitterNdc;
        e.world = gPass[pass].world;
        e.final = gPass[pass].final;
        e.worldCopy = &gWorld[pass];
        e.finalCopy = &gFinal[pass];
        e.choice = core::ChooseSource(settings.source, gPass[pass].sceneClears, settings.worldAtForeground ? 0 : settings.worldClear,
            gPass[pass].world && gWorld[pass].view != nullptr);
        e.foregroundClear = gPass[pass].foregroundClear;
        e.srcWidth = gFinal[pass].desc.Width;
        e.srcHeight = gFinal[pass].desc.Height;
        e.sceneClears = gPass[pass].sceneClears;
    }
    fd.haveTerms = gHaveTerms;
    fd.terms = gTerms;
    return fd;
}

bool HeldView(int gameMode) {
    return MELEVR::MevrBridge::WorldUiActive() || MELEVR::MevrBridge::GalaxyHeld(gameMode);
}

bool Gameplay(int gameMode) {
    return gameMode == 0;
}

void EndFrame() {
    bool const recorded = gPass[0].record || gPass[1].record;
    if (recorded && (!gPass[0].sequence.empty() || !gPass[1].sequence.empty())) {
        std::string label;
        if (gTapFramesLogged < kTapLogFrames) {
            label = std::format("frame {}", ++gTapFramesLogged);
        } else if (gGameplayFramesLogged < kTapLogFrames && LastFrameGameplay()) {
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
}

void Drop() {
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
}

std::string WindowText() {
    return {};
}

bool OffersPeek() {
    return true;
}

bool PeekWorld(int pass, std::uint64_t nowMs, Peek* out) {
    if (out == nullptr || Faulted() || pass < 0 || pass > 1) {
        return false;
    }
    Pass const& p = gPass[pass];
    Copy const& c = gWorld[pass];
    if (!p.world || c.view == nullptr || gCapturedMs == 0 || nowMs - gCapturedMs > kCaptureFreshMs) {
        return false;
    }
    UINT const expectW = ExpectW(), expectH = ExpectH();
    out->view = c.view.Get();
    out->width = c.desc.Width;
    out->height = c.desc.Height;
    out->usedWidth = expectW > 0 ? std::min(expectW, out->width) : out->width;
    out->usedHeight = expectH > 0 ? std::min(expectH, out->height) : out->height;
    out->terms = gHaveTerms ? gTerms : p.projection;
    out->haveTerms = gHaveTerms;
    return true;
}

} // namespace capture
} // namespace mevr::host::depth_layer
