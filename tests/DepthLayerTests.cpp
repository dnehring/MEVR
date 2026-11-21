// SPDX-License-Identifier: MIT
// Offline tests for the per-eye depth layer's core (core/vr/DepthLayer, research/78): the range from UE3's projection in
// every form (forward and reversed, finite and infinite), the round trip through the spec's model, the gate, the
// jump guard, the resample's texel map, the edge alignment, and the resample shader itself on WARP.

#include "core/vr/DepthLayer.hpp"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/DepthLayerTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace dl = mevr::vr::depth_layer;

bool Near(double a, double b, double tol) {
    return std::fabs(a - b) <= tol;
}

// A UE3 projection's depth terms (row vectors, w = z: P[11] = 1, P[15] = 0).
float* Projection(float out[16], float p10, float p14) {
    std::memset(out, 0, sizeof(float) * 16);
    out[0] = 1.0f;
    out[5] = 1.0f;
    out[10] = p10;
    out[11] = 1.0f;
    out[14] = p14;
    return out;
}

void TestRanges() {
    float m[16];
    // Reversed, infinite far: d = near / z, near plane 10 units (LocalPlayer.NearClipPlane), 100 units a metre.
    {
        dl::Range const r = dl::FromProjection(dl::TermsOf(Projection(m, 0.0f, 10.0f)), 100.0);
        CHECK(r.valid);
        CHECK(r.reversed);
        CHECK(r.infinite);
        CHECK(std::isinf(r.nearZ));          // depth 0 is infinitely far
        CHECK(Near(r.farZ, 0.1, 1e-9));      // depth 1 is the near plane, 0.1 m
        CHECK(Near(r.nearPlaneM, 0.1, 1e-9));
        CHECK(Near(dl::DepthOfDistance(r, 100.0, 1.0), 0.1, 1e-9));
        CHECK(Near(dl::DistanceOfDepth(r, 0.1), 1.0, 1e-9));
        // The spec's model with the exact range is exact.
        dl::RoundTrip const exact = dl::Check(r, r, 100.0);
        CHECK(exact.ok && exact.worstRelError < 1e-9 && exact.points >= 8);
        // With a 10 km stand-in for infinity: finite numbers, the reversed order kept, within 2% to 100 m.
        dl::Range const s = dl::Submittable(r, 10000.0);
        CHECK(s.valid && !s.infinite && Near(s.nearZ, 10000.0, 1e-9) && Near(s.farZ, 0.1, 1e-9) && s.nearZ > s.farZ);
        dl::RoundTrip const rt = dl::Check(r, s, 100.0);
        CHECK(rt.ok && rt.worstRelError < 0.011 && rt.worstAtM == 100.0);
        // 0 keeps infinity.
        CHECK(std::isinf(dl::Submittable(r, 0.0).nearZ));
        // VDXR's projection terms from the stand-in are finite (inf/inf would be NaN).
        double const p22 = s.farZ / (s.nearZ - s.farZ), p23 = s.farZ * s.nearZ / (s.nearZ - s.farZ);
        CHECK(std::isfinite(p22) && std::isfinite(p23));
    }
    // Forward, infinite far (FPerspectiveMatrix with MinZ == MaxZ): d = 1 - near / z.
    {
        dl::Range const r = dl::FromProjection(dl::TermsOf(Projection(m, 1.0f, -10.0f)), 100.0);
        CHECK(r.valid && !r.reversed && r.infinite);
        CHECK(Near(r.nearZ, 0.1, 1e-9) && std::isinf(r.farZ));
        CHECK(Near(dl::DepthOfDistance(r, 100.0, 1.0), 0.9, 1e-9));
        CHECK(dl::Check(r, r, 100.0).ok);
        CHECK(dl::Check(r, dl::Submittable(r, 10000.0), 100.0).ok);
    }
    // UE3's forward infinite form with Z_PRECISION, as LE1's gameplay frames have it (run 2, 2026-11-21: P[10] 0.999,
    // P[14] -9.99, "no usable depth range" on every frame): depth 0 at the near plane (10 units), 0.999 at infinity,
    // never 1. Infinity is at depth a: minDepth 0, maxDepth a, farZ +inf; submitted rescaled onto 0..1.
    {
        float const a = 0.999f, b = -9.99f;
        dl::Range const r = dl::FromProjection(dl::TermsOf(Projection(m, a, b)), 100.0);
        CHECK(r.valid && !r.reversed && r.infinite);
        CHECK(Near(r.nearZ, 0.1, 1e-6) && std::isinf(r.farZ) && Near(r.nearPlaneM, 0.1, 1e-6));
        CHECK(r.minDepth == 0.0f && r.maxDepth == a && r.rawMin == 0.0f && r.rawMax == a);
        CHECK(Near(dl::DepthOfDistance(r, 100.0, 1e30), a, 1e-6));   // the depth at infinity is a
        dl::RoundTrip const exact = dl::Check(r, r, 100.0);
        CHECK(exact.ok && exact.worstRelError < 1e-5 && exact.points >= 8);
        dl::Range const sub = dl::Submittable(r, 10000.0);
        CHECK(sub.valid && !sub.infinite && sub.minDepth == 0.0f && sub.maxDepth == 1.0f && sub.rawMax == a);
        CHECK(Near(sub.nearZ, 0.1, 1e-6) && Near(sub.farZ, 10000.0, 1e-9));
        // The sky (cleared to 1.0, past a) is the far plane; the near plane is 0.
        CHECK(dl::SubmittedDepth(sub, 1.0) == 1.0 && Near(dl::SubmittedDepth(sub, 0.0), 0.0, 1e-12));
        CHECK(dl::Rescale(1.0f, sub.rawMin, 1.0f / (sub.rawMax - sub.rawMin)) == 1.0f);
        dl::RoundTrip const rt = dl::Check(r, sub, 100.0);
        CHECK(rt.ok && rt.worstRelError < 0.011 && rt.worstAtM == 100.0);
        // The numbers for research/78's run-2 paragraph: each distance back through what is submitted.
        for (double d : {0.15, 1.0, 10.0, 100.0}) {
            double const back = dl::DistanceOfDepth(sub, dl::SubmittedDepth(sub, dl::DepthOfDistance(r, 100.0, d)));
            std::printf("depth layer: UE3's epsilon form, %g m reads back as %.6g m (%.4f%%)\n", d, back, 100.0 * std::fabs(back - d) / d);
            CHECK(std::fabs(back - d) / d < 0.011);
        }
        // A runtime that ignores minDepth/maxDepth (VDXR's projection from nearZ, farZ) reads the rescaled values
        // with [0, 1], which is what was submitted: the same distances.
        dl::Range ignoring = sub;
        ignoring.minDepth = 0.0f;
        ignoring.maxDepth = 1.0f;
        CHECK(Near(dl::DistanceOfDepth(ignoring, dl::SubmittedDepth(sub, dl::DepthOfDistance(r, 100.0, 10.0))), 10.0, 0.011 * 10.0));
        // Without the rescale (maxDepth = a read as 1) 10 m would come back as about 9.1 m.
        double const unscaled = dl::DistanceOfDepth(ignoring, dl::DepthOfDistance(r, 100.0, 10.0));
        CHECK(unscaled < 9.5);
    }
    // The reversed form's epsilon: a small a > 0, depth 1 at the near plane, a at infinity (minDepth a, nearZ +inf).
    {
        float const a = 0.001f, b = 9.99f;   // near: b / (1 - a) = 10 units
        dl::Range const r = dl::FromProjection(dl::TermsOf(Projection(m, a, b)), 100.0);
        CHECK(r.valid && r.reversed && r.infinite);
        CHECK(std::isinf(r.nearZ) && Near(r.farZ, 0.1, 1e-6) && r.minDepth == a && r.maxDepth == 1.0f);
        CHECK(dl::Check(r, r, 100.0).ok);
        dl::Range const sub = dl::Submittable(r, 10000.0);
        CHECK(sub.minDepth == 0.0f && sub.maxDepth == 1.0f && Near(sub.nearZ, 10000.0, 1e-9));
        CHECK(dl::SubmittedDepth(sub, 0.0) == 0.0);   // cleared to 0 (reversed): the far plane
        dl::RoundTrip const rt = dl::Check(r, sub, 100.0);
        CHECK(rt.ok && rt.worstRelError < 0.011);
    }
    // Forward, finite: near 0.1 m, far 50 m (z0 = -b/a = 10 units, z1 = b/(1-a) = 5000 units).
    {
        double const n = 10.0, f = 5000.0;
        float const a = static_cast<float>(f / (f - n)), b = static_cast<float>(-n * f / (f - n));
        dl::Range const r = dl::FromProjection(dl::TermsOf(Projection(m, a, b)), 100.0);
        CHECK(r.valid && !r.reversed && !r.infinite);
        CHECK(Near(r.nearZ, 0.1, 1e-5) && Near(r.farZ, 50.0, 1e-2));
        dl::RoundTrip const rt = dl::Check(r, r, 100.0);
        CHECK(rt.ok && rt.worstRelError < 1e-4);
    }
    // Reversed, finite: near 0.1 m at depth 1, far 50 m at depth 0.
    {
        double const n = 10.0, f = 5000.0;
        float const a = static_cast<float>(-n / (f - n)), b = static_cast<float>(n * f / (f - n));
        dl::Range const r = dl::FromProjection(dl::TermsOf(Projection(m, a, b)), 100.0);
        CHECK(r.valid && r.reversed && !r.infinite);
        CHECK(Near(r.nearZ, 50.0, 1e-2) && Near(r.farZ, 0.1, 1e-5));
        CHECK(dl::Check(r, r, 100.0).ok);
    }
    // The scale: twice the units per metre halves every distance.
    {
        dl::Range const r = dl::FromProjection(dl::TermsOf(Projection(m, 0.0f, 10.0f)), 200.0);
        CHECK(r.valid && Near(r.farZ, 0.05, 1e-9));
    }
    // Not usable: orthographic, no scale, no near plane.
    {
        float o[16];
        Projection(o, 0.0f, 10.0f);
        o[15] = 1.0f;
        CHECK(!dl::FromProjection(dl::TermsOf(o), 100.0).valid);
        CHECK(!dl::FromProjection(dl::TermsOf(Projection(m, 0.0f, 10.0f)), 0.0).valid);
        CHECK(!dl::FromProjection(dl::TermsOf(Projection(m, 0.0f, 0.0f)), 100.0).valid);
        CHECK(!dl::FromProjection(dl::TermsOf(Projection(m, 1.0f, 10.0f)), 100.0).valid);   // depth 0 behind the eye
        CHECK(!dl::FromProjection(dl::TermsOf(Projection(m, -0.5f, -10.0f)), 100.0).valid); // forward, a < 0: never 0..1
    }
}

void TestGate() {
    dl::Facts f;
    CHECK(dl::Decide(f) == dl::Why::Off);
    f.enabled = true;
    CHECK(dl::Decide(f) == dl::Why::NoExtension);
    f.extension = f.worldLayer = f.headValid = f.stereo2 = f.lifeSize = f.pairFresh = f.gameplay = true;
    f.depthBothEyes = f.sizesMatch = f.rangeValid = f.swapchain = true;
    CHECK(dl::Decide(f) == dl::Why::Submitted);
    dl::Facts g = f;
    g.worldLayer = false;   // the cinema screen, a flat panel
    CHECK(dl::Decide(g) == dl::Why::NotWorldLayer);
    g = f;
    g.pairFresh = false;
    CHECK(dl::Decide(g) == dl::Why::HeldPair);
    g = f;
    g.fading = true;
    CHECK(dl::Decide(g) == dl::Why::Fading);
    g = f;
    g.viewJumped = true;
    CHECK(dl::Decide(g) == dl::Why::ViewJumped);
    g = f;
    g.heldView = true;
    CHECK(dl::Decide(g) == dl::Why::HeldView);
    g = f;
    g.depthBothEyes = false;
    CHECK(dl::Decide(g) == dl::Why::NoDepthSource);
    for (int i = 0; i < static_cast<int>(dl::Why::kCount); ++i) {
        CHECK(std::strcmp(dl::Describe(static_cast<dl::Why>(i)), "?") != 0);
    }
}

// research/78 section 6.1: a frame the presentation rules out copies nothing on the next frame.
void TestMayCapture() {
    dl::Facts f;
    f.enabled = f.extension = f.worldLayer = f.stereo2 = f.lifeSize = f.gameplay = f.swapchain = f.rangeValid = true;
    // What only the copies give is assumed: a gameplay frame without depth yet still lets the next one copy.
    CHECK(dl::MayCapture(f));
    dl::Facts g = f;
    g.viewJumped = g.fading = g.threadChanged = g.threadMismatch = g.declarationRepaired = true;
    CHECK(dl::MayCapture(g));
    g = f;
    g.worldLayer = false;   // the front end of 2026-11-21's run: 1030 frames, 1992 copies before the fix
    CHECK(!dl::MayCapture(g));
    g = f;
    g.menuOpen = true;
    CHECK(!dl::MayCapture(g));
    g = f;
    g.gameplay = false;     // the Mako, a conversation's game mode
    CHECK(!dl::MayCapture(g));
    g = f;
    g.stereo2 = false;
    CHECK(!dl::MayCapture(g));
    g = f;
    g.swapchain = false;    // none can be made now
    CHECK(!dl::MayCapture(g));
    g = f;
    g.enabled = false;      // faulted
    CHECK(!dl::MayCapture(g));
    g = f;
    g.rangeValid = false;   // run 2: every gameplay frame "no usable depth range", 2790 copies (62 GB) in 10 s
    CHECK(!dl::MayCapture(g));
    // The thread reasons decide a frame, after the presentation's.
    g = f;
    g.headValid = g.pairFresh = g.depthBothEyes = g.sizesMatch = g.rangeValid = true;
    CHECK(dl::Decide(g) == dl::Why::Submitted);
    g.threadChanged = true;
    CHECK(dl::Decide(g) == dl::Why::ThreadChanged);
    g.threadChanged = false;
    g.threadMismatch = true;
    CHECK(dl::Decide(g) == dl::Why::ThreadMismatch);
}

// research/78 section 6.2: the Present's thread is followed, never pinned (2026-11-21: 19232 at the front end, 41776
// after the load, and 27,235 "off for the session" lines).
void TestThreadFollow() {
    dl::ThreadFollow t;
    // The very first frame: no submit seen yet, so nothing captures.
    CHECK(!t.Tap(19232));
    CHECK(t.Submit(19232) == dl::ThreadFollow::Verdict::First);
    for (int frame = 0; frame < 3; ++frame) {
        CHECK(t.Tap(19232));
        CHECK(t.Tap(19232));
        CHECK(t.Submit(19232) == dl::ThreadFollow::Verdict::Same);
    }
    // The load restarts the rendering thread: the new thread's first taps capture nothing, the submit says Changed.
    CHECK(!t.Tap(41776));
    CHECK(!t.Tap(41776));
    CHECK(t.Submit(41776) == dl::ThreadFollow::Verdict::Changed);
    CHECK(t.changes == 1);
    // And it carries on on the new one.
    for (int frame = 0; frame < 3; ++frame) {
        CHECK(t.Tap(41776));
        CHECK(t.Submit(41776) == dl::ThreadFollow::Verdict::Same);
    }
    CHECK(t.mismatches == 0);
    // A real mismatch inside one frame: a tap on another thread, then the Present on the frame's thread.
    CHECK(t.Tap(41776));
    CHECK(!t.Tap(5000));
    CHECK(!t.Tap(41776));    // the frame is mixed from then on
    CHECK(t.Submit(41776) == dl::ThreadFollow::Verdict::Mismatch);
    CHECK(t.mismatches == 1);
    // A frame's only tap on another thread, the Present on the usual one: a mismatch too.
    CHECK(!t.Tap(5000));
    CHECK(t.Submit(41776) == dl::ThreadFollow::Verdict::Mismatch);
    // And the next clean frame is fine again (not off for the session).
    CHECK(t.Tap(41776));
    CHECK(t.Submit(41776) == dl::ThreadFollow::Verdict::Same);
    CHECK(t.mismatches == 2);
    CHECK(t.changes == 1);
    // A frame without taps (nothing rendered) is the same thread, not a mismatch.
    CHECK(t.Submit(41776) == dl::ThreadFollow::Verdict::Same);
    // Back to the first thread (another load): Changed again.
    CHECK(t.Submit(19232) == dl::ThreadFollow::Verdict::Changed);
    CHECK(t.changes == 2);
}

// research/78 section 3.1: which copy feeds an eye.
void TestSourceChoice() {
    using S = dl::Source;
    using W = dl::SourceWhy;
    // auto with the front end's one scene clear: the render's end alone.
    dl::SourceChoice c = dl::ChooseSource(S::Compose, 1, 2, false);
    CHECK(c.source == S::FinalOnly && c.why == W::TooFewClears);
    // no clear at all (the tap never saw the scene depth): the same
    c = dl::ChooseSource(S::Compose, 0, 2, false);
    CHECK(c.source == S::FinalOnly && c.why == W::TooFewClears);
    // the second clear seen and copied: composed
    c = dl::ChooseSource(S::Compose, 3, 2, true);
    CHECK(c.source == S::Compose && c.why == W::WorldCopied);
    // seen but the copy failed
    c = dl::ChooseSource(S::Compose, 2, 2, false);
    CHECK(c.source == S::FinalOnly && c.why == W::CopyFailed);
    // world only, copied
    c = dl::ChooseSource(S::WorldOnly, 2, 2, true);
    CHECK(c.source == S::WorldOnly && c.why == W::WorldCopied);
    // final: always the render's end, whatever was copied
    c = dl::ChooseSource(S::FinalOnly, 2, 2, true);
    CHECK(c.source == S::FinalOnly && c.why == W::Setting);
    // The world copy is taken only at the configured clear, never for final.
    CHECK(dl::TakesWorldCopy(S::Compose, 2, 2));
    CHECK(!dl::TakesWorldCopy(S::Compose, 1, 2));
    CHECK(!dl::TakesWorldCopy(S::Compose, 3, 2));
    CHECK(dl::TakesWorldCopy(S::WorldOnly, 1, 1));
    CHECK(!dl::TakesWorldCopy(S::FinalOnly, 2, 2));
    // Run 3: the render's end was flat 1.0 (the far value) everywhere; composed with the world copied at the foreground's
    // start, the world shows where the end is the clear's value and the foreground (a hand at 0.5) where it drew.
    CHECK(dl::Compose(0.95f, 1.0f, 1.0f) == 0.95f);
    CHECK(dl::Compose(0.95f, 0.5f, 1.0f) == 0.5f);
    // Run 3's rule (worldClear 0: copied when the foreground begins): copied -> composed, not -> the render's end.
    c = dl::ChooseSource(S::Compose, 1, 0, true);
    CHECK(c.source == S::Compose && c.why == W::WorldCopied);
    c = dl::ChooseSource(S::Compose, 1, 0, false);
    CHECK(c.source == S::FinalOnly && c.why == W::NoWorldCopy);
    // Run 4's replay: the first eye's foreground began after 90 tail draws, its depth clear right after that point. The
    // replay copies its world at the replayed clear (90 draws so far), not at draw 90 after the clear.
    CHECK(!dl::ReplayWorldCopyDue(89, 90, false));   // draw 89, before it: too early
    CHECK(dl::ReplayWorldCopyDue(90, 90, false));    // the replayed clear with 90 draws done: now
    CHECK(!dl::ReplayWorldCopyDue(90, 90, true));    // the draw after it: already copied
    CHECK(!dl::ReplayWorldCopyDue(500, -1, false));  // no mark this frame (no foreground pass seen)
    CHECK(dl::ReplayWorldCopyDue(91, 90, false));    // a replay that skipped past it still copies at once
    for (int i = 0; i <= static_cast<int>(W::NoWorldCopy); ++i) {
        CHECK(std::strcmp(dl::Describe(static_cast<W>(i)), "?") != 0);
    }
}

void TestJumpGuard() {
    dl::JumpGuard g;
    float p[3] = {0.0f, 1.6f, 0.0f};
    float q[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    CHECK(!g.Step(p, q));
    p[0] = 0.01f;   // a normal head motion in a frame
    CHECK(!g.Step(p, q));
    p[0] = 1.0f;    // a recenter or teleport
    CHECK(g.Step(p, q));
    for (int i = 1; i < g.holdFrames; ++i) {
        CHECK(g.Step(p, q));
    }
    CHECK(!g.Step(p, q));
    float const s = std::sin(0.5f * 40.0f / 57.2957795f), c = std::cos(0.5f * 40.0f / 57.2957795f);
    float turned[4] = {0.0f, s, 0.0f, c};   // a 40-degree snap
    CHECK(g.Step(p, turned));
}

void TestTexels() {
    // Equal sizes: identity.
    for (int x = 0; x < 16; ++x) {
        CHECK(dl::SourceTexel(x, 16, 16) == x);
    }
    // 0.85 of the eye (the default render target), upscaled: monotonic, every source texel used, ends mapped to ends.
    int const src = 2040, dst = 2400;
    int last = -1, used = 0;
    bool monotonic = true;
    for (int x = 0; x < dst; ++x) {
        int const s = dl::SourceTexel(x, dst, src);
        monotonic = monotonic && s >= last;
        used += s != last ? 1 : 0;
        last = s;
    }
    CHECK(monotonic && used == src);
    CHECK(dl::SourceTexel(0, dst, src) == 0 && dl::SourceTexel(dst - 1, dst, src) == src - 1);
    // Each destination centre's source texel holds that centre: x + 0.5 in source units lies in [s, s + 1).
    for (int x = 0; x < dst; x += 37) {
        double const c = (x + 0.5) * src / dst;
        int const s = dl::SourceTexel(x, dst, src);
        CHECK(c >= s && c < s + 1);
    }
    CHECK(dl::Compose(0.3f, 0.0f, 0.0f) == 0.3f);   // foreground cleared there: the world's
    CHECK(dl::Compose(0.3f, 0.7f, 0.0f) == 0.7f);   // the foreground drew: its own
}

void TestShade() {
    CHECK(dl::Shade(0.1) == 255);
    CHECK(dl::Shade(1000.0) == 16);
    CHECK(dl::Shade(1.0) > dl::Shade(10.0));
    CHECK(dl::Shade(std::numeric_limits<double>::infinity()) == 0);
    CHECK(dl::Shade(0.0) == 0);
}

void TestAlignment() {
    int const w = 96, h = 64;
    auto scene = [&](int shiftX, int shiftY, std::vector<float>& depth, std::vector<float>& luma) {
        depth.assign(static_cast<std::size_t>(w) * h, 20.0f);
        luma.assign(static_cast<std::size_t>(w) * h, 0.2f);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                bool const box = x >= 30 && x < 60 && y >= 20 && y < 44;
                bool const disc = (x - 75) * (x - 75) + (y - 30) * (y - 30) < 100;
                if (box) depth[static_cast<std::size_t>(y) * w + x] = 2.0f;
                if (disc) depth[static_cast<std::size_t>(y) * w + x] = 5.0f;
                int const cx = x - shiftX, cy = y - shiftY;
                bool const cbox = cx >= 30 && cx < 60 && cy >= 20 && cy < 44;
                bool const cdisc = (cx - 75) * (cx - 75) + (cy - 30) * (cy - 30) < 100;
                float l = 0.2f + 0.002f * static_cast<float>((x * 7 + y * 13) % 5);   // a little texture
                if (cbox) l = 0.8f;
                if (cdisc) l = 0.55f;
                luma[static_cast<std::size_t>(y) * w + x] = l;
            }
        }
    };
    std::vector<float> depth, luma;
    scene(0, 0, depth, luma);
    dl::Alignment const a = dl::EdgeAlignment(depth, luma, w, h, 3);
    CHECK(a.valid && a.dx == 0 && a.dy == 0 && a.scoreAtZero > 3.0 && a.depthEdges > 100);
    scene(2, -1, depth, luma);   // the colour two pixels right and one up of the depth
    dl::Alignment const b = dl::EdgeAlignment(depth, luma, w, h, 3);
    CHECK(b.valid && b.dx == 2 && b.dy == -1 && b.bestScore > b.scoreAtZero);
    // Nothing to align: a flat depth.
    std::vector<float> flat(static_cast<std::size_t>(w) * h, 3.0f);
    CHECK(!dl::EdgeAlignment(flat, luma, w, h, 3).valid);
    CHECK(!dl::EdgeAlignment(depth, luma, w, h - 1, 3).valid);   // sizes disagree
}

// The resample shader on WARP: a 7x5 world and final depth (R32_TYPELESS with R32_FLOAT views) resampled into slice 1 of
// a 10x8 D32 array, read back and compared with SourceTexel and Compose. Skipped (not failed) without WARP.
void TestShaderOnWarp() {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr,
            &context))) {
        std::printf("depth layer: no WARP device, the shader test skipped\n");
        return;
    }
    char const* const src = dl::ResampleShader();
    ID3DBlob *vsBlob = nullptr, *psBlob = nullptr, *errors = nullptr;
    bool const vsOk = SUCCEEDED(D3DCompile(src, std::strlen(src), "depth", nullptr, nullptr, "VSMain", "vs_5_0", 0, 0, &vsBlob, &errors));
    if (errors != nullptr) { std::printf("%s\n", static_cast<char const*>(errors->GetBufferPointer())); errors->Release(); errors = nullptr; }
    bool const psOk = SUCCEEDED(D3DCompile(src, std::strlen(src), "depth", nullptr, nullptr, "PSMain", "ps_5_0", 0, 0, &psBlob, &errors));
    if (errors != nullptr) { std::printf("%s\n", static_cast<char const*>(errors->GetBufferPointer())); errors->Release(); }
    CHECK(vsOk && psOk);
    if (!vsOk || !psOk) {
        if (vsBlob) vsBlob->Release();
        if (psBlob) psBlob->Release();
        context->Release();
        device->Release();
        return;
    }
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs);
    device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps);
    vsBlob->Release();
    psBlob->Release();

    int const sw = 7, sh = 5, dw = 10, dh = 8;
    float const fgClear = 0.0f;
    std::vector<float> world(sw * sh), fin(sw * sh);
    for (int i = 0; i < sw * sh; ++i) {
        world[i] = 0.01f * static_cast<float>(i + 1);
        fin[i] = (i % 3 == 0) ? 0.5f + 0.001f * static_cast<float>(i) : fgClear;   // the foreground on every third texel
    }
    auto makeSource = [&](std::vector<float> const& values, ID3D11Texture2D** tex, ID3D11ShaderResourceView** srv) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = sw;
        d.Height = sh;
        d.MipLevels = 1;
        d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R32_TYPELESS;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL;
        D3D11_SUBRESOURCE_DATA init{values.data(), static_cast<UINT>(sw * sizeof(float)), 0};
        HRESULT hr = device->CreateTexture2D(&d, &init, tex);
        if (FAILED(hr)) {   // a depth-bindable texture can't take initial data on some drivers: upload through a plain one
            d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            hr = device->CreateTexture2D(&d, &init, tex);
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format = DXGI_FORMAT_R32_FLOAT;
        v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        v.Texture2D.MipLevels = 1;
        return SUCCEEDED(hr) && SUCCEEDED(device->CreateShaderResourceView(*tex, &v, srv));
    };
    ID3D11Texture2D *worldTex = nullptr, *finalTex = nullptr;
    ID3D11ShaderResourceView *worldSrv = nullptr, *finalSrv = nullptr;
    CHECK(makeSource(world, &worldTex, &worldSrv) && makeSource(fin, &finalTex, &finalSrv));

    D3D11_TEXTURE2D_DESC dd{};
    dd.Width = dw;
    dd.Height = dh;
    dd.MipLevels = 1;
    dd.ArraySize = 2;
    dd.Format = DXGI_FORMAT_D32_FLOAT;
    dd.SampleDesc.Count = 1;
    dd.Usage = D3D11_USAGE_DEFAULT;
    dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ID3D11Texture2D* dst = nullptr;
    ID3D11DepthStencilView* dsv = nullptr;
    CHECK(SUCCEEDED(device->CreateTexture2D(&dd, nullptr, &dst)));
    D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
    dv.Format = DXGI_FORMAT_D32_FLOAT;
    dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
    dv.Texture2DArray.FirstArraySlice = 1;
    dv.Texture2DArray.ArraySize = 1;
    CHECK(dst != nullptr && SUCCEEDED(device->CreateDepthStencilView(dst, &dv, &dsv)));

    D3D11_DEPTH_STENCIL_DESC ds{};
    ds.DepthEnable = TRUE;
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    ds.DepthFunc = D3D11_COMPARISON_ALWAYS;
    ID3D11DepthStencilState* dss = nullptr;
    device->CreateDepthStencilState(&ds, &dss);
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    ID3D11RasterizerState* rs = nullptr;
    device->CreateRasterizerState(&rd, &rs);
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = sizeof(dl::ResampleConstants);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ID3D11Buffer* cb = nullptr;
    device->CreateBuffer(&bd, nullptr, &cb);

    D3D11_TEXTURE2D_DESC st = dd;
    st.Format = DXGI_FORMAT_R32_TYPELESS;
    st.ArraySize = 1;
    st.Usage = D3D11_USAGE_STAGING;
    st.BindFlags = 0;
    st.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Texture2D* staging = nullptr;
    device->CreateTexture2D(&st, nullptr, &staging);
    if (dsv == nullptr || dss == nullptr || rs == nullptr || cb == nullptr || staging == nullptr || worldSrv == nullptr ||
        finalSrv == nullptr) {
        CHECK(false);
    } else {
        for (std::uint32_t pass = 0; pass < 4; ++pass) {
            // Modes 0-2 as written; pass 3 is compose with UE3's epsilon rescale (0..0.999 onto 0..1).
            std::uint32_t const mode = pass == 3 ? 0u : pass;
            float const depthMin = 0.0f, depthScale = pass == 3 ? 1.0f / 0.999f : 1.0f;
            dl::ResampleConstants k;
            k.depthMin = depthMin;
            k.depthScale = depthScale;
            k.srcWidth = sw;
            k.srcHeight = sh;
            k.dstWidth = dw;
            k.dstHeight = dh;
            k.foregroundClear = fgClear;
            k.source = mode;
            context->UpdateSubresource(cb, 0, nullptr, &k, 0, 0);
            context->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 0.123f, 0);
            context->OMSetRenderTargets(0, nullptr, dsv);
            context->OMSetDepthStencilState(dss, 0);
            context->RSSetState(rs);
            D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(dw), static_cast<float>(dh), 0.0f, 1.0f};
            context->RSSetViewports(1, &vp);
            context->IASetInputLayout(nullptr);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(vs, nullptr, 0);
            context->PSSetShader(ps, nullptr, 0);
            ID3D11ShaderResourceView* srvs[2] = {worldSrv, finalSrv};
            context->PSSetShaderResources(0, 2, srvs);
            context->PSSetConstantBuffers(0, 1, &cb);
            context->Draw(3, 0);
            ID3D11ShaderResourceView* none[2] = {};
            context->PSSetShaderResources(0, 2, none);
            context->OMSetRenderTargets(0, nullptr, nullptr);
            context->CopySubresourceRegion(staging, 0, 0, 0, 0, dst, D3D11CalcSubresource(0, 1, 1), nullptr);
            D3D11_MAPPED_SUBRESOURCE map{};
            bool all = SUCCEEDED(context->Map(staging, 0, D3D11_MAP_READ, 0, &map));
            for (int y = 0; all && y < dh; ++y) {
                auto const* row = reinterpret_cast<float const*>(static_cast<std::uint8_t const*>(map.pData) + y * map.RowPitch);
                for (int x = 0; x < dw; ++x) {
                    int const i = dl::SourceTexel(y, dh, sh) * sw + dl::SourceTexel(x, dw, sw);
                    float const raw = mode == 1 ? fin[i] : mode == 2 ? world[i] : dl::Compose(world[i], fin[i], fgClear);
                    float const want = dl::Rescale(raw, depthMin, depthScale);
                    // Exact for the identity; within a float's rounding where the compiler may fuse the rescale.
                    bool const same = pass < 3 ? row[x] == want : std::fabs(row[x] - want) <= 2e-7f;
                    if (!same) {
                        std::printf("depth layer shader: mode %u pixel (%d, %d) = %g, want %g\n", mode, x, y, row[x], want);
                        all = false;
                    }
                }
            }
            if (map.pData != nullptr) context->Unmap(staging, 0);
            CHECK(all);
        }
    }
    for (IUnknown* u : std::initializer_list<IUnknown*>{staging, cb, rs, dss, dsv, dst, worldSrv, finalSrv, worldTex, finalTex, vs, ps}) {
        if (u != nullptr) u->Release();
    }
    context->Release();
    device->Release();
}

} // namespace

int RunDepthLayerTests() {
    TestRanges();
    TestGate();
    TestMayCapture();
    TestThreadFollow();
    TestSourceChoice();
    TestJumpGuard();
    TestTexels();
    TestShade();
    TestAlignment();
    TestShaderOnWarp();
    return gFailures;
}
