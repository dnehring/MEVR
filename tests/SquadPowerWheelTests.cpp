// SPDX-License-Identifier: MIT
// Offline tests for the squad's power wheel at the right hand (core/vr/SquadPowerWheel): the two sides' layout (mirrored, top to
// bottom, inside their arcs, one squadmate round the whole wheel), the width, one opening (the click, the hand's and the stick's
// pick, A's order only once armed, nothing lit, the click again, leaving the allowed state, a roster that shrinks), the host's
// latest view.

#include "core/vr/SquadPowerWheel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>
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
            CHECK(l.row.size() == l.angles.size() && l.innerRadii.size() == l.angles.size() && l.outerRadii.size() == l.angles.size());
            for (std::size_t i = 0; i < l.angles.size(); ++i) {
                // A side's tiles all as wide; one row on a side, or two alternating outer and inner, staggered.
                for (std::size_t j = i + 1; j < l.angles.size(); ++j) {
                    if (l.side[i] != l.side[j]) continue;
                    CHECK(Close(l.halfWidths[i], l.halfWidths[j]));
                    float const gap = std::abs(pw::AngleDiff(l.angles[i], l.angles[j]));
                    CHECK(gap > 1.0f);  // every tile its own direction (the stick picks by it)
                    if (l.row[i] == l.row[j]) {
                        CHECK(gap >= l.halfWidths[i] + l.halfWidths[j] + s.spacingDeg - 0.01f);  // no overlap in a row
                    }
                }
                if (i > 0 && l.side[i] == l.side[i - 1] && l.row[i] != 0) {
                    CHECK(l.row[i] != l.row[i - 1]);  // staggered
                }
                // The rows apart: the inner one inside the outer by the gap, never inside the band's start.
                if (l.row[i] == 2) {
                    CHECK(l.innerRadii[i] >= s.twoRowInnerPx - 0.01f);
                    CHECK(l.outerRadii[i] + s.rowGapPx <= tile.outerRadius - (l.outerRadii[i] - l.innerRadii[i]) + 0.01f);
                } else {
                    CHECK(Close(l.outerRadii[i], tile.outerRadius));
                }
                // Two rows exactly where one row would be too narrow.
                int const count = l.side[i] == 0 ? left : right;
                spw::Layout const single = spw::MakeLayout(left, right, tile, spw::LayoutSettings{.twoRowsBelowHalfDeg = 0.0f});
                CHECK((l.row[i] != 0) == (count >= 2 && single.halfWidths[i] < s.twoRowsBelowHalfDeg));
                if (l.row[i] != 0) {
                    CHECK(l.halfWidths[i] > single.halfWidths[i]);  // two rows: wider tiles
                }
            }
        }
    }
    // A crowded side closes the gaps (7 a side: the crowded ones); one in one row keeps them wider than they would be with the
    // roomy gaps; past five a side the tiles take two rows.
    spw::Layout const crowded = spw::MakeLayout(7, 3, tile, s);
    CHECK(Close(crowded.topGapDeg, s.crowdedTopGapDeg) && Close(crowded.bottomGapDeg, s.crowdedBottomGapDeg));
    CHECK(crowded.row[0] == 1 && crowded.row[1] == 2 && crowded.row[7] == 0 && crowded.twoRows);
    CHECK(!spw::MakeLayout(5, 5, tile, s).twoRows && spw::MakeLayout(6, 1, tile, s).twoRows);
    CHECK(spw::MakeLayout(8, 8, tile, s).halfWidthDeg > s.twoRowsBelowHalfDeg);
    // The width follows the fuller row: two rows of four are as wide as one row of four.
    CHECK(Close(spw::MakeLayout(8, 8, tile, s).widthM, 0.42f) && Close(spw::MakeLayout(5, 2, tile, s).widthM, 0.465f));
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

// The hand picks the tile it is over: in one row as by direction, in two rows the inner tile nearer the palm and the outer one
// further out along almost the same direction.
void TestPickNearest() {
    spw::Layout const one = spw::MakeLayout(2, 2);
    std::vector<pw::Vec2> const c1 = spw::Centres(one, 0.42f);
    float const r = (222.0f + 410.0f) * 0.5f / spw::kCanvasPx * 0.42f;
    CHECK(Close(std::hypot(c1[0].x, c1[0].y), r));
    CHECK(spw::PickNearest({0.01f, 0.0f}, c1, -1, 0.025f, 0.012f) == -1);  // the dead zone
    CHECK(spw::PickNearest({0.01f, 0.0f}, c1, 2, 0.025f, 0.012f) == 2);    // ...keeps the pick
    for (std::size_t i = 0; i < c1.size(); ++i) {
        CHECK(spw::PickNearest(c1[i], c1, -1, 0.025f, 0.012f) == static_cast<int>(i));
        // At a third of the way out along a tile's direction (past the dead zone), still that tile: as power_wheel::Pick.
        pw::Vec2 const third{c1[i].x / 3.0f, c1[i].y / 3.0f};
        CHECK(spw::PickNearest(third, c1, -1, 0.025f, 0.012f) == pw::Pick(third, one.angles, -1, pw::PickSettings{0.025f, 0.0f}));
    }
    // Two rows: each tile's own centre picks it; the hysteresis keeps a pick until another is nearer by keepM.
    spw::Layout const two = spw::MakeLayout(8, 3);
    std::vector<pw::Vec2> const c2 = spw::Centres(two, two.widthM);
    CHECK(two.row[0] == 1 && two.row[1] == 2);
    float const outer = std::hypot(c2[0].x, c2[0].y);
    float const inner = std::hypot(c2[1].x, c2[1].y);
    CHECK(inner < outer - 0.03f);  // the inner row a few centimetres nearer the palm
    for (std::size_t i = 0; i < c2.size(); ++i) {
        CHECK(spw::PickNearest(c2[i], c2, -1, 0.025f, 0.012f) == static_cast<int>(i));
    }
    pw::Vec2 const between{(c2[0].x + c2[1].x) * 0.5f, (c2[0].y + c2[1].y) * 0.5f};
    CHECK(spw::PickNearest(between, c2, 0, 0.025f, 0.012f) == 0 && spw::PickNearest(between, c2, 1, 0.025f, 0.012f) == 1);
    // The machine with the centres: the hand on an inner tile lights it.
    spw::Machine m;
    spw::Input in;
    in.allowed = true;
    in.openAsked = true;
    CHECK(spw::Step(m, in, two.angles, spw::Settings{}, &c2) == spw::Event::Opened);
    in.openAsked = false;
    in.handValid = true;
    in.hand = c2[3];
    CHECK(spw::Step(m, in, two.angles, spw::Settings{}, &c2) == spw::Event::Picked && m.selected == 3 && two.row[3] == 2);
}

// The weapons' band (2026-12-03): after the powers, each side's weapons on its own side, beyond the powers with room between (the
// powers' rings scaled down and the wheel as much wider, so the powers keep their size in the room); the stick part way picks a
// power and held at the rim a weapon, the hand reaching out picks a weapon; no weapons: the layout as before.
void TestWeapons() {
    spw::LayoutSettings const s;
    pw::TileSettings const tile;
    spw::Layout const plain = spw::MakeLayout(4, 3, tile, s);
    spw::Layout const same = spw::MakeLayout(4, 3, {}, {}, tile, s);
    CHECK(same.angles == plain.angles && same.outerRadii == plain.outerRadii && Close(same.widthM, plain.widthM) && same.scale == 1.0f);
    CHECK(same.powers == 7 && same.weapon.size() == 7 && same.weapon[0] == -1);

    std::vector<int> const leftWeapons{0, 2, 3};
    std::vector<int> const rightWeapons{1, 2};
    spw::Layout const l = spw::MakeLayout(4, 3, leftWeapons, rightWeapons, tile, s);
    CHECK(l.angles.size() == 12 && l.side.size() == 12 && l.halfWidths.size() == 12 && l.innerRadii.size() == 12 &&
          l.outerRadii.size() == 12 && l.row.size() == 12 && l.weapon.size() == 12);
    CHECK(l.powers == 7 && Close(l.scale, s.weaponsScale));
    CHECK(Close(l.widthM, plain.widthM / s.weaponsScale));
    float powersOuter = 0.0f;
    for (int i = 0; i < l.powers; ++i) {
        // The powers in the room as before: their radius in pixels times metres per pixel unchanged.
        CHECK(Close(l.outerRadii[static_cast<std::size_t>(i)] * l.widthM, plain.outerRadii[static_cast<std::size_t>(i)] * plain.widthM, 1e-2f));
        CHECK(l.weapon[static_cast<std::size_t>(i)] == -1 && l.angles[static_cast<std::size_t>(i)] == plain.angles[static_cast<std::size_t>(i)]);
        powersOuter = std::max(powersOuter, l.outerRadii[static_cast<std::size_t>(i)]);
    }
    for (std::size_t i = 7; i < 12; ++i) {
        CHECK(l.row[i] == 3);
        // Beyond where a lit power grows to (10% of its depth about its middle and 16 px out, at the wheel's scale) with room to
        // spare, inside the canvas's half.
        float const grown = powersOuter + 0.05f * (tile.outerRadius - tile.innerRadius) * l.scale + 16.0f * l.scale;
        CHECK(l.innerRadii[i] > grown + 15.0f && l.outerRadii[i] < spw::kCanvasPx * 0.5f - 20.0f);
        CHECK(l.halfWidths[i] <= s.weaponMaxHalfDeg + 1e-4f);
    }
    // The left side's weapons on the left half, top to bottom, in its order; the right side's on the right half.
    CHECK(l.weapon[7] == 0 && l.weapon[8] == 2 && l.weapon[9] == 3 && l.weapon[10] == 1 && l.weapon[11] == 2);
    for (std::size_t i = 7; i < 10; ++i) {
        CHECK(l.side[i] == 0 && Positive(l.angles[i]) > 90.0f && Positive(l.angles[i]) < 270.0f);
    }
    CHECK(Positive(l.angles[7]) < Positive(l.angles[8]) && Positive(l.angles[8]) < Positive(l.angles[9]));
    for (std::size_t i = 10; i < 12; ++i) {
        CHECK(l.side[i] == 1 && (Positive(l.angles[i]) < 90.0f || Positive(l.angles[i]) > 270.0f));
    }
    // Neighbouring weapons don't overlap.
    CHECK(std::abs(l.angles[8] - l.angles[7]) >= l.halfWidths[7] + l.halfWidths[8]);

    // The hand on a weapon's centre lights it; the stick only ever lights a power.
    std::vector<pw::Vec2> const centres = spw::Centres(l, l.widthM);
    for (std::size_t i = 0; i < centres.size(); ++i) {
        CHECK(spw::PickNearest(centres[i], centres, -1, 0.025f, 0.012f) == static_cast<int>(i));
    }
    spw::Machine m;
    spw::Input in;
    in.allowed = true;
    in.openAsked = true;
    in.stickTiles = l.powers;
    CHECK(spw::Step(m, in, l.angles, spw::Settings{}, &centres) == spw::Event::Opened);
    in.openAsked = false;
    in.handValid = true;
    in.hand = centres[8];
    CHECK(spw::Step(m, in, l.angles, spw::Settings{}, &centres) == spw::Event::Picked && m.selected == 8);
    for (std::size_t i = 7; i < 12; ++i) {
        pw::Vec2 const d{std::cos(l.angles[i] * 3.14159265f / 180.0f), std::sin(l.angles[i] * 3.14159265f / 180.0f)};
        in.stickX = d.x;
        in.stickY = d.y;
        spw::Step(m, in, l.angles, spw::Settings{}, &centres);
        CHECK(m.selected >= 0 && m.selected < l.powers);  // at the rim, but not held there yet: a power
    }

    // The stick's push depth (2026-12-03): part way a power, at the rim held stickRimHoldS a weapon in that direction, kept down
    // to stickRim - stickRimRelease; a quick flick to the rim stays on the powers.
    spw::Settings const st;
    auto push = [&](std::size_t tile, float depth, double time) {
        pw::Vec2 const d{std::cos(l.angles[tile] * 3.14159265f / 180.0f), std::sin(l.angles[tile] * 3.14159265f / 180.0f)};
        in.time = time;
        in.stickX = d.x * depth;
        in.stickY = d.y * depth;
        spw::Step(m, in, l.angles, st, &centres);
        return m.selected;
    };
    for (std::size_t w = 7; w < 12; ++w) {
        double const t0 = 10.0 * static_cast<double>(w);
        in.stickX = in.stickY = 0.0f;
        in.time = t0;
        spw::Step(m, in, l.angles, st, &centres);
        CHECK(push(w, 0.7f, t0 + 0.1) < l.powers);
        CHECK(l.side[static_cast<std::size_t>(m.selected)] == l.side[w]);  // the power on the weapon's side
        CHECK(push(w, 1.0f, t0 + 0.2) < l.powers);                         // a flick to the rim: still the power
        CHECK(push(w, 1.0f, t0 + 0.2 + st.stickRimHoldS) == static_cast<int>(w));
        CHECK(push(w, 0.85f, t0 + 0.6) == static_cast<int>(w));            // eased back a little: still out there
        // On its way in (2026-12-04: a let-go stick springs back through the powers' depth) the weapon stays lit...
        CHECK(push(w, 0.7f, t0 + 0.65) == static_cast<int>(w) && m.stickOuter);
        CHECK(push(w, 0.4f, t0 + 0.66) == static_cast<int>(w) && m.stickOuter);
        // ...back in, the latch lets go and the weapon is still lit for A...
        CHECK(push(w, 0.0f, t0 + 0.67) == static_cast<int>(w) && !m.stickOuter);
        // ...and part way again picks the powers.
        CHECK(push(w, 0.7f, t0 + 0.7) < l.powers);
    }
    // Out among the weapons, round the rim to another without the hold; let go and A orders it.
    {
        double const t0 = 200.0;
        in.stickX = in.stickY = 0.0f;
        in.time = t0;
        spw::Step(m, in, l.angles, st, &centres);
        push(7, 1.0f, t0 + 0.1);
        CHECK(push(7, 1.0f, t0 + 0.1 + st.stickRimHoldS) == 7);
        CHECK(push(11, 1.0f, t0 + 0.5) == 11);
        CHECK(push(11, 0.0f, t0 + 0.55) == 11);
        in.stickX = in.stickY = 0.0f;
        in.time = t0 + 0.6;
        spw::Step(m, in, l.angles, st, &centres);  // A let go since the opening
        in.a = true;
        in.time = t0 + 0.65;
        CHECK(spw::Step(m, in, l.angles, st, &centres) == spw::Event::Order && m.selected == 11);
        in.a = false;
    }
    // No weapons: the rim is just the powers.
    {
        spw::Machine pm;
        spw::Input pin;
        pin.allowed = true;
        pin.openAsked = true;
        pin.stickTiles = plain.powers;
        spw::Step(pm, pin, plain.angles, st);
        pin.openAsked = false;
        pin.stickX = 1.0f;
        for (double t = 0.0; t < 1.0; t += 0.1) {
            pin.time = t;
            spw::Step(pm, pin, plain.angles, st);
            CHECK(pm.selected >= 0 && pm.selected < plain.powers && !pm.stickOuter);
        }
    }

    // One squadmate: the powers round the wheel, the weapons centred at the top; weapons on both sides with powers on one: split.
    spw::Layout const one = spw::MakeLayout(5, 0, {0, 1}, {}, tile, s);
    CHECK(one.angles.size() == 7 && one.side[5] == 0 && Close((one.angles[5] + one.angles[6]) * 0.5f, 90.0f, 0.5f));
    spw::Layout const split = spw::MakeLayout(5, 0, {0}, {3}, tile, s);
    CHECK(split.angles.size() == 7 && Positive(split.angles[5]) > 90.0f && Positive(split.angles[6]) < 90.0f);
    // At most kMaxWeaponsPerSide a side.
    CHECK(spw::MakeLayout(2, 2, {0, 1, 2, 3, 4, 0, 1}, {}, tile, s).angles.size() == static_cast<std::size_t>(4 + spw::kMaxWeaponsPerSide));
    CHECK(std::string_view(spw::WeaponLabel(4)) == "SMG" && std::string_view(spw::WeaponLabel(9)) == "Weapon");
    CHECK(std::string_view(spw::WeaponShortLabel(2)) == "Assault" && std::string_view(spw::WeaponShortLabel(0)) == "Pistol");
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

// The wheel leans back at least kMinTiltDeg (2026-12-04): from the gun's height it no longer stands upright; from low it faces
// the eye as before; its centre stays towardM from the palm.
float Leans(XrPosef const& pose) {
    XrVector3f const face = pw::FromFrame(pose, {0.0f, 0.0f, 1.0f});
    return std::asin(std::clamp(face.y - pose.position.y, -1.0f, 1.0f)) * 57.29578f;
}

void TestTilt() {
    XrVector3f const eye{0.0f, 1.6f, 0.0f};
    XrPosef const level = spw::Place({0.1f, 1.55f, -0.4f}, eye, 0.04f);
    CHECK(Close(Leans(level), spw::kMinTiltDeg, 0.5f));
    CHECK(Close(Leans(spw::Place({0.1f, 1.55f, -0.4f}, eye, 0.04f, 0.0f)), Leans(pw::Place({0.1f, 1.55f, -0.4f}, eye, 0.04f)), 0.01f));
    XrVector3f const lowPalm{-0.1f, 1.0f, -0.3f};
    XrPosef const low = spw::Place(lowPalm, eye, 0.04f);
    XrPosef const facing = pw::Place(lowPalm, eye, 0.04f);
    CHECK(Close(Leans(low), Leans(facing), 0.01f) && Leans(low) > spw::kMinTiltDeg);
    XrVector3f const d{level.position.x - 0.1f, level.position.y - 1.55f, level.position.z + 0.4f};
    CHECK(Close(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), 0.04f, 1e-4f));
    // Still upright: its right edge level.
    XrVector3f const right = pw::FromFrame(level, {1.0f, 0.0f, 0.0f});
    CHECK(Close(right.y, level.position.y, 1e-4f));
}

}  // namespace

int RunSquadPowerWheelTests() {
    TestLayout();
    TestWidth();
    TestOpening();
    TestPickNearest();
    TestWeapons();
    TestLatest();
    TestTilt();
    return gFailures;
}
