// SPDX-License-Identifier: MIT
// The Hammerhead's gun-camera zoom (core/vr/HammerheadScope; game/HammerheadScope): the click steps 30, 12, 5, off as ME1's
// Mako V2; the rows sweep in from the top over 0.42 s with the reticle only once whole, out over 0.3 s, the capture on while
// any row shows; the render target keeps the cook's picture aspect (v057's, or v056's); the readout names the field held;
// v058's bezel stands from the press until the picture is back in, its light on the cabin rising and falling with the sweep.

#include "core/vr/HammerheadScope.hpp"

#include <cmath>
#include <cstdio>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL HammerheadScopeTests.cpp:%d %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(x) Check((x), #x, __LINE__)

namespace hs = mevr::vr::hammerhead_scope;

void Fields() {
    CHECK(hs::NextField(0.0f) == 30.0f);
    CHECK(hs::NextField(30.0f) == 12.0f);
    CHECK(hs::NextField(12.0f) == 5.0f);
    CHECK(hs::NextField(5.0f) == 0.0f);
    CHECK(hs::NextField(20.0f) == 12.0f);  // a forced field between steps goes to the next narrower one
}

void Sweep() {
    float progress = 0.0f;
    hs::Shown shown = hs::Advance(progress, false, 0.016f);
    CHECK(shown.rows == 0 && !shown.reticle && !shown.capture);
    shown = hs::Advance(progress, true, 0.0f);
    CHECK(shown.capture && shown.rows == 0);  // the capture starts before the first row shows
    int last = 0;
    bool grew = true;
    float t = 0.0f;
    while (t < hs::kSweepInSeconds - 0.02f) {
        shown = hs::Advance(progress, true, 0.016f);
        t += 0.016f;
        grew = grew && shown.rows >= last && !shown.reticle;
        last = shown.rows;
    }
    CHECK(grew);
    CHECK(last > 0);
    for (int i = 0; i < 10; ++i) shown = hs::Advance(progress, true, 0.016f);
    CHECK(shown.rows == hs::kRows && shown.reticle && shown.capture);
    shown = hs::Advance(progress, false, 0.016f);
    CHECK(!shown.reticle && shown.capture);  // the reticle goes first
    for (int i = 0; i < 30; ++i) shown = hs::Advance(progress, false, 0.016f);
    CHECK(shown.rows == 0 && !shown.capture && progress == 0.0f);
    // A hitch never jumps more than 0.1 s.
    progress = 0.0f;
    shown = hs::Advance(progress, true, 5.0f);
    CHECK(progress < 0.3f && !shown.reticle);
}

void Target() {
    int const h = hs::TargetHeight(1536);
    CHECK(h % 2 == 0);
    CHECK(std::abs(1536.0f / static_cast<float>(h) - hs::kAspect) < 0.03f);
    CHECK(hs::TargetHeight(10) == 16);
    CHECK(std::abs(1536.0f / static_cast<float>(hs::TargetHeight(1536, hs::kAspectV056)) - hs::kAspectV056) < 0.03f);
    CHECK(hs::TargetHeight(1536) > hs::TargetHeight(1536, hs::kAspectV056));  // v057's screen is taller
}

void Readout() {
    CHECK(hs::FieldIndex(30.0f) == 0);
    CHECK(hs::FieldIndex(12.0f) == 1);
    CHECK(hs::FieldIndex(5.0f) == 2);
    CHECK(hs::FieldIndex(0.0f) == -1);
    CHECK(hs::FieldIndex(20.0f) == -1);  // a forced field between the steps has no readout
}

void Blend() {
    float progress = 0.0f;
    hs::Shown shown = hs::Advance(progress, false, 0.016f);
    CHECK(!shown.housing && shown.glow == 0.0f);
    shown = hs::Advance(progress, true, 0.0f);
    CHECK(shown.housing && shown.glow == 0.0f);  // the bezel at the press, before any light
    float last = 0.0f;
    bool rose = true;
    for (int i = 0; i < 40; ++i) {
        shown = hs::Advance(progress, true, 0.016f);
        rose = rose && shown.glow >= last;
        last = shown.glow;
    }
    CHECK(rose && shown.glow == 1.0f && shown.housing);
    shown = hs::Advance(progress, false, 0.016f);
    CHECK(shown.housing && shown.glow < 1.0f && shown.glow > 0.0f);  // dims as the picture rolls in, the bezel stays
    for (int i = 0; i < 30; ++i) shown = hs::Advance(progress, false, 0.016f);
    CHECK(!shown.housing && shown.glow == 0.0f);
    CHECK(hs::SpillOpacity(0.3f, 1.0f) == 0.3f);
    CHECK(hs::SpillOpacity(0.3f, 0.0f) == 0.0f);
    CHECK(hs::SpillOpacity(0.3f, 0.5f) == 0.15f);
    CHECK(hs::SpillOpacity(0.3f, 0.501f) == hs::SpillOpacity(0.3f, 0.5f));  // quantized: no material write for a tiny change
}

} // namespace

int RunHammerheadScopeTests() {
    gFailures = 0;
    Fields();
    Sweep();
    Target();
    Readout();
    Blend();
    std::printf("HammerheadScopeTests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
