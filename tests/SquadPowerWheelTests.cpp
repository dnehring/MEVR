// SPDX-License-Identifier: MIT
// Offline tests for the squad's power wheel at the right hand (core/vr/SquadPowerWheel): the two sides' layout (mirrored, top to
// bottom, inside their arcs, one squadmate round the whole wheel), the width, one opening (the click, the hand's and the stick's
// pick, A's order only once armed, nothing lit, the click again, leaving the allowed state, a roster that shrinks), the host's
// latest view.

#include "core/vr/SquadPowerWheel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/SquadPowerWheelTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace spw = mevr::vr::squad_power_wheel;
namespace pw = mevr::vr::power_wheel;

bool Close(float a, float b, float tolerance = 1e-3f) {
    return std::abs(a - b) <= tolerance;
}

// The angle in [0, 360).
float Positive(float deg) {
    while (deg < 0.0f) deg += 360.0f;
    while (deg >= 360.0f) deg -= 360.0f;
    return deg;
}

void TestLayout() {
    spw::LayoutSettings const s;
    pw::TileSettings const tile;
    // Two a side: the left side's on the left half, top to bottom (rising angle), the right's mirrored.
    spw::Layout const two = spw::MakeLayout(2, 2, tile, s);
    CHECK(two.angles.size() == 4 && two.side.size() == 4);
    CHECK(two.side[0] == 0 && two.side[1] == 0 && two.side[2] == 1 && two.side[3] == 1);
    CHECK(Positive(two.angles[0]) > 90.0f && Positive(two.angles[0]) < 270.0f);   // left half
    CHECK(Positive(two.angles[1]) > Positive(two.angles[0]));                     // the second below the first
    CHECK(std::cos(two.angles[2] * 3.14159265f / 180.0f) > 0.0f);                 // right half
    CHECK(Close(Positive(180.0f - two.angles[2]), Positive(two.angles[0]), 0.01f));  // mirrored about the vertical
    CHECK(Close(Positive(180.0f - two.angles[3]), Positive(two.angles[1]), 0.01f));
    CHECK(Close(two.halfWidthDeg, 20.0f, 0.01f));  // (44 - 4) / 2: two a side keep the widest spacing
    CHECK(Close(two.topGapDeg, s.topGapDeg) && Close(two.bottomGapDeg, s.bottomGapDeg));  // roomy
    // Every side's tiles stay inside its arc, clear of both gaps, at every count; the gaps close as a side fills, never below the
    // crowded ones; neighbours never overlap; a side's tiles all as wide.
    for (int left = 1; left <= spw::kMaxPerSide; ++left) {
        for (int right = 1; right <= spw::kMaxPerSide; ++right) {
            spw::Layout const l = spw::MakeLayout(left, right, tile, s);
            CHECK(static_cast<int>(l.angles.size()) == left + right && l.halfWidths.size() == l.angles.size());
            CHECK(l.topGapDeg >= s.crowdedTopGapDeg - 0.01f && l.bottomGapDeg >= s.crowdedBottomGapDeg - 0.01f);
            float narrowest = 1e9f;
            for (std::size_t i = 0; i < l.angles.size(); ++i) {
                float const a = Positive(l.angles[i]);
                float const fromTop = std::abs(a - 90.0f);
                float const fromBottom = std::abs(a - 270.0f);
                CHECK(fromTop - l.halfWidths[i] >= l.topGapDeg * 0.5f - 0.01f);
                CHECK(fromBottom - l.halfWidths[i] >= l.bottomGapDeg * 0.5f - 0.01f);
                CHECK((l.side[i] == 0) == (a > 90.0f && a < 270.0f));
                CHECK(l.halfWidths[i] <= tile.halfWidthDeg + 0.01f);
                narrowest = std::min(narrowest, l.halfWidths[i]);
            }
            CHECK(Close(l.halfWidthDeg, narrowest));
            for (std::size_t i = 1; i < l.angles.size(); ++i) {
                if (l.side[i] != l.side[i - 1]) continue;
                CHECK(Close(l.halfWidths[i], l.halfWidths[i - 1]));
                float const gap = std::abs(Positive(l.angles[i]) - Positive(l.angles[i - 1]));
                CHECK(gap >= l.halfWidths[i] + l.halfWidths[i - 1] + s.spacingDeg - 0.01f);
            }
        }
    }
    // A crowded side closes the gaps (7 a side: the crowded ones), and the side with fewer tiles keeps them wider.
    spw::Layout const crowded = spw::MakeLayout(7, 3, tile, s);
    CHECK(Close(crowded.topGapDeg, s.crowdedTopGapDeg) && Close(crowded.bottomGapDeg, s.crowdedBottomGapDeg));
    CHECK(crowded.halfWidths[7] > crowded.halfWidths[0]);
    CHECK(crowded.halfWidths[0] > (136.0f / 7.0f - s.spacingDeg) * 0.5f);  // wider than with the roomy gaps
    // More than a side holds is clamped.
    CHECK(spw::MakeLayout(12, 1).angles.size() == static_cast<std::size_t>(spw::kMaxPerSide + 1));
    // One squadmate: round the whole wheel, the gap at the bottom, all on one side.
    spw::Layout const one = spw::MakeLayout(5, 0, tile, s);
    CHECK(one.angles.size() == 5);
    for (int side : one.side) CHECK(side == 0);
    std::vector<float> const ring = pw::Angles(5, pw::LayoutSettings{-90.0f, s.oneSideGapDeg});
    for (std::size_t i = 0; i < ring.size(); ++i) CHECK(Close(one.angles[i], ring[i]));
    spw::Layout const second = spw::MakeLayout(0, 3, tile, s);
    for (int side : second.side) CHECK(side == 1);
    CHECK(spw::MakeLayout(0, 0).angles.empty());
}

void TestWidth() {
    CHECK(Close(spw::WidthFor(2, 3), 0.42f));
    CHECK(Close(spw::WidthFor(4, 4), 0.42f));
    CHECK(Close(spw::WidthFor(6, 2), 0.51f));
    CHECK(Close(spw::WidthFor(2, spw::kMaxPerSide), 0.60f));
    CHECK(Close(spw::WidthFor(20, 0), 0.60f));
}

spw::Input Base(double t) {
    spw::Input in;
    in.time = t;
    in.allowed = true;
    in.handValid = true;
    return in;
}

void TestOpening() {
    spw::Settings const s;
    std::vector<float> const angles = spw::MakeLayout(2, 2).angles;  // [left top, left bottom, right top, right bottom]
    spw::Machine m;
    // Nothing until the click; the click where it isn't allowed is refused.
    CHECK(spw::Step(m, Base(0.0), angles, s) == spw::Event::None);
    spw::Input in = Base(0.1);
    in.openAsked = true;
    in.allowed = false;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Refused && !m.open);
    in.allowed = true;
    CHECK(spw::Step(m, in, {}, s) == spw::Event::Refused && !m.open);  // nobody with a power
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Opened && m.open && m.serial == 1 && m.selected == -1);
    // A with nothing lit: a buzz, still open.
    in = Base(0.2);
    in.a = true;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Unpicked && m.open);
    in.a = false;
    spw::Step(m, in, angles, s);
    // The hand inside the dead zone picks nothing; toward the upper left it lights the left side's top tile.
    in = Base(0.3);
    in.hand = {-0.01f, 0.005f};
    CHECK(spw::Step(m, in, angles, s) == spw::Event::None && m.selected == -1);
    float const rad = angles[0] * 3.14159265f / 180.0f;
    in.hand = {0.06f * std::cos(rad), 0.06f * std::sin(rad)};
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Picked && m.selected == 0);
    CHECK(spw::Step(m, in, angles, s) == spw::Event::None && m.selected == 0);  // no repeat tick
    // The stick pushed toward the right side's bottom tile takes over; the hand picks again only once it moves on.
    float const rb = angles[3] * 3.14159265f / 180.0f;
    in.stickX = std::cos(rb);
    in.stickY = std::sin(rb);
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Picked && m.selected == 3);
    in.stickX = in.stickY = 0.0f;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::None && m.selected == 3);  // the hand where it was: the stick's pick kept
    // A orders the lit tile; the caller closes it.
    in.a = true;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Order && m.selected == 3 && m.open);
    spw::Close(m);
    CHECK(!m.open && m.selected == -1);
    // A held through the next opening orders nothing until it's let go and pressed again.
    in = Base(1.0);
    in.openAsked = true;
    in.a = true;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Opened && m.serial == 2);
    in = Base(1.1);
    in.a = true;
    in.hand = {0.06f * std::cos(rad), 0.06f * std::sin(rad)};
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Picked);
    CHECK(spw::Step(m, in, angles, s) == spw::Event::None);  // still held from before it opened
    in.a = false;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::None);
    in.a = true;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Order && m.selected == 0);
    // The roster shrinks under a pick: the pick goes, the wheel stays.
    in.a = false;
    in.handValid = false;
    m.selected = 3;
    std::vector<float> const two = spw::MakeLayout(1, 1).angles;
    CHECK(spw::Step(m, in, two, s) == spw::Event::None && m.open && m.selected == -1);
    // Nobody with a power any more, the click again, or no longer allowed: closed, nothing ordered.
    CHECK(spw::Step(m, in, {}, s) == spw::Event::Cancelled && !m.open);
    in = Base(2.0);
    in.openAsked = true;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Opened);
    in = Base(2.1);
    in.closeAsked = true;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Cancelled && !m.open);
    in = Base(3.0);
    in.openAsked = true;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Opened);
    in = Base(3.1);
    in.allowed = false;
    CHECK(spw::Step(m, in, angles, s) == spw::Event::Cancelled && !m.open);
    CHECK(spw::Name(spw::Event::Order) != nullptr);
}

void TestLatest() {
    spw::View v;
    v.open = 1;
    v.count = 4;
    v.selected = 2;
    spw::Publish(v);
    spw::View const got = spw::Latest();
    CHECK(got.open == 1 && got.count == 4 && got.selected == 2 && got.size == sizeof(spw::View));
}

}  // namespace

int RunSquadPowerWheelTests() {
    TestLayout();
    TestWidth();
    TestOpening();
    TestLatest();
    return gFailures;
}
