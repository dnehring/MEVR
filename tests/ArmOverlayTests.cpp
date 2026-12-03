// SPDX-License-Identifier: MIT
// Offline tests for the arm's cooldown overlay (core/vr/ArmOverlay; research/88 section 16): the gaze on the arm (the angle,
// the hysteresis, the fades, a fast hand, the distance, not allowed), the badges' places (the open hand's on the forearm, the
// fist's on the hand, alternating sides, only the present), a badge's point beside the arm as the eye sees it, the eye's ray onto
// the panel, the timer's text.

#include "core/vr/ArmOverlay.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/ArmOverlayTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace arm = mevr::vr::arm_overlay;

bool Close(float a, float b, float tolerance = 1e-3f) {
    return std::abs(a - b) <= tolerance;
}

// The left forearm held across the body below the eyes, as when checking a watch: the elbow left, the wrist right of it.
arm::LookInput Watch() {
    arm::LookInput in;
    in.allowed = true;
    in.eye = {0.0f, 1.6f, 0.0f};
    in.elbow = {-0.25f, 1.25f, -0.35f};
    in.wrist = {0.0f, 1.25f, -0.38f};
    in.fingers = {1.0f, 0.0f, 0.0f};
    // Looking at the forearm's middle.
    float const dx = -0.125f, dy = -0.35f, dz = -0.365f;
    float const l = std::sqrt(dx * dx + dy * dy + dz * dz);
    in.gaze = {dx / l, dy / l, dz / l};
    return in;
}

void TestGaze() {
    arm::LookInput in = Watch();
    CHECK(arm::GazeDeg(in) < 1.0f);
    // Looking straight ahead: the arm is ~40 degrees below.
    in.gaze = {0.0f, 0.0f, -1.0f};
    CHECK(arm::GazeDeg(in) > 30.0f);
    // The arm behind the eye.
    in.gaze = {0.0f, 0.0f, 1.0f};
    CHECK(arm::GazeDeg(in) > 90.0f);
}

void TestLook() {
    arm::Settings const s;
    arm::LookState state;
    arm::LookInput in = Watch();
    in.time = 0.0;
    CHECK(arm::StepLook(state, in, s) == 0.0f);  // the first tick: no time has passed
    CHECK(state.on);
    in.time = 0.05;
    float const a1 = arm::StepLook(state, in, s);
    CHECK(a1 > 0.2f && a1 < 0.5f);                  // fading in over fadeInS 0.15
    in.time = 0.5;
    CHECK(Close(arm::StepLook(state, in, s), 1.0f));
    // The gaze drifts above the arm to just past showDeg: still shown (hideDeg 28); a fresh look there doesn't bring it up.
    arm::LookInput off = in;
    float deg = 0.0f;
    for (float h = 0.0f; h < 1.0f && deg <= s.showDeg + 1.0f; h += 0.005f) {
        float const dx = -0.125f, dy = -0.35f + h, dz = -0.365f;
        float const l = std::sqrt(dx * dx + dy * dy + dz * dz);
        off.gaze = {dx / l, dy / l, dz / l};
        deg = arm::GazeDeg(off, s);
    }
    CHECK(deg > s.showDeg && deg < s.hideDeg);
    off.time = 0.6;
    CHECK(Close(arm::StepLook(state, off, s), 1.0f) && state.on);
    arm::LookState fresh;
    off.time = 0.0;
    arm::StepLook(fresh, off, s);
    CHECK(!fresh.on);
    // Looking away: it fades out over fadeOutS 0.3.
    arm::LookInput away = in;
    away.gaze = {0.0f, 0.0f, -1.0f};
    away.time = 0.75;
    float const a2 = arm::StepLook(state, away, s);
    CHECK(!state.on && a2 > 0.4f && a2 < 0.7f);
    away.time = 1.2;
    CHECK(arm::StepLook(state, away, s) == 0.0f);
    // A fast hand hides it, the arm far away too, and not allowed.
    arm::LookState fast;
    arm::LookInput moving = Watch();
    moving.handSpeedMS = 2.0f;
    arm::StepLook(fast, moving, s);
    CHECK(!fast.on);
    arm::LookState far;
    arm::LookInput reach = Watch();
    reach.elbow = {-0.25f, 1.25f, -1.5f};
    reach.wrist = {0.0f, 1.25f, -1.5f};
    arm::StepLook(far, reach, s);
    CHECK(!far.on);
    arm::LookState no;
    arm::LookInput blocked = Watch();
    blocked.allowed = false;
    arm::StepLook(no, blocked, s);
    CHECK(!no.on);
    // The arm pointed along the line of sight (a power aimed at an enemy ahead): the hand is in the middle of the view, but the
    // forearm doesn't lie across it, so nothing comes up.
    arm::LookState aiming;
    arm::LookInput point;
    point.allowed = true;
    point.eye = {0.0f, 1.6f, 0.0f};
    point.gaze = {0.0f, -0.2f, -0.98f};
    point.elbow = {-0.05f, 1.45f, -0.15f};
    point.wrist = {-0.03f, 1.43f, -0.42f};
    point.fingers = {0.0f, -0.05f, -1.0f};
    CHECK(arm::GazeDeg(point, s) < s.showDeg);
    CHECK(arm::AxisDeg(point) < s.minAxisDeg);
    arm::StepLook(aiming, point, s);
    CHECK(!aiming.on);
    CHECK(arm::AxisDeg(Watch()) > 60.0f);  // the watch check holds it across
}

void TestSlots() {
    // An ME1 Adept's: lift, push, pull, shield on the open hand; fist lift and fist push.
    std::array<bool, arm::kBadges> present{true, true, true, true, false, true, true, false, false};
    auto const slots = arm::Slots(present);
    for (int g = 0; g < arm::kBadges; ++g) CHECK(slots[static_cast<std::size_t>(g)].used == present[static_cast<std::size_t>(g)]);
    // The open hand's along the forearm, push first (nearest the elbow), the shield last.
    CHECK(Close(slots[1].along, 0.22f) && Close(slots[3].along, 0.86f));
    for (int g : {0, 1, 2, 3}) CHECK(slots[static_cast<std::size_t>(g)].along > 0.2f && slots[static_cast<std::size_t>(g)].along < 0.9f);
    // The fist's past the wrist.
    CHECK(slots[6].along > 1.0f && slots[5].along > slots[6].along);
    // Neighbours on opposite sides.
    CHECK(slots[1].side == 1.0f && slots[2].side == -1.0f && slots[0].side == 1.0f && slots[3].side == -1.0f);
    // The hand's start across from the forearm's last (the shield's -1), so the two never meet at the wrist.
    CHECK(slots[6].side == 1.0f && slots[5].side == -1.0f);
    // One alone sits in the middle of its stretch.
    std::array<bool, arm::kBadges> one{};
    one[1] = true;
    CHECK(Close(arm::Slots(one)[1].along, 0.54f));
}

void TestAnchor() {
    arm::LookInput const in = Watch();
    arm::View view;
    view.elbow = in.elbow;
    view.wrist = in.wrist;
    view.fingers = in.fingers;
    arm::Slot mid{true, 0.5f, 1.0f};
    XrVector3f const p = arm::Anchor(view, mid, in.eye, 0.05f, 0.0f);
    XrVector3f const axis{-0.125f, 1.25f, -0.365f};
    XrVector3f const d{p.x - axis.x, p.y - axis.y, p.z - axis.z};
    // 5 cm from the axis, square to the forearm.
    CHECK(Close(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), 0.05f));
    XrVector3f const forearm{0.25f, 0.0f, -0.03f};
    CHECK(std::fabs(d.x * forearm.x + d.y * forearm.y + d.z * forearm.z) < 1e-3f);
    // The other side is the mirror; the lift moves it toward the eye.
    arm::Slot other = mid;
    other.side = -1.0f;
    XrVector3f const q = arm::Anchor(view, other, in.eye, 0.05f, 0.0f);
    CHECK(Close(p.x + q.x, 2.0f * axis.x) && Close(p.y + q.y, 2.0f * axis.y));
    XrVector3f const lifted = arm::Anchor(view, mid, in.eye, 0.05f, 0.04f);
    float const before = std::sqrt((p.x - in.eye.x) * (p.x - in.eye.x) + (p.y - in.eye.y) * (p.y - in.eye.y) + (p.z - in.eye.z) * (p.z - in.eye.z));
    float const after = std::sqrt((lifted.x - in.eye.x) * (lifted.x - in.eye.x) + (lifted.y - in.eye.y) * (lifted.y - in.eye.y) +
        (lifted.z - in.eye.z) * (lifted.z - in.eye.z));
    CHECK(after < before - 0.03f);
    // On the hand: along the fingers past the wrist.
    arm::Slot hand{true, 1.4f, 0.0f};
    XrVector3f const h = arm::Anchor(view, hand, in.eye, 0.05f, 0.0f);
    CHECK(h.x > in.wrist.x + 0.09f);
}

void TestProject() {
    // A plane 0.5 m ahead facing the eye (identity: +Z toward the eye at the origin).
    XrPosef plane{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -0.5f}};
    XrVector3f const eye{0.0f, 0.0f, 0.0f};
    auto const centre = arm::Project({0.0f, 0.0f, -1.0f}, eye, plane);
    CHECK(centre && Close(centre->x, 0.0f) && Close(centre->y, 0.0f));
    // A point 1 m away, 0.2 right and 0.1 down: half of that on the plane at 0.5 m.
    auto const p = arm::Project({0.2f, -0.1f, -1.0f}, eye, plane);
    CHECK(p && Close(p->x, 0.1f) && Close(p->y, -0.05f));
    // Behind the eye: none.
    CHECK(!arm::Project({0.0f, 0.0f, 1.0f}, eye, plane));
}

void TestSeparate() {
    // Two badges overlapping are pushed apart vertically only, each by half; one far away is left alone.
    std::vector<arm::Point2> c{{0.0f, 0.0f}, {0.02f, 0.01f}, {0.5f, 0.5f}};
    arm::Separate(c, 0.09f, 0.032f);
    CHECK(Close(c[0].x, 0.0f) && Close(c[1].x, 0.02f));
    CHECK(std::fabs(c[1].y - c[0].y) >= 0.032f - 1e-3f);
    CHECK(Close(c[0].y + c[1].y, 0.01f, 2e-3f));  // symmetric
    CHECK(Close(c[2].x, 0.5f) && Close(c[2].y, 0.5f));
    // Side by side (no overlap across): untouched.
    std::vector<arm::Point2> apart{{0.0f, 0.0f}, {0.1f, 0.0f}};
    arm::Separate(apart, 0.09f, 0.032f);
    CHECK(Close(apart[0].y, 0.0f) && Close(apart[1].y, 0.0f));
}

void TestText() {
    CHECK(arm::SecondsText(3.8f, 0.4f) == "3.8s");
    CHECK(arm::SecondsText(12.0f, 1.0f) == "12.0s");
    CHECK(arm::SecondsText(75.2f, 1.0f) == "75s");
    CHECK(arm::SecondsText(0.0f, 0.0f) == "READY");
    CHECK(arm::SecondsText(0.0f, 0.5f).empty());  // no count from the game: the arc alone
}

}  // namespace

// Which arm (the owner, 2026-12-02): the new design's emblems and strands on a shell, the first overlay where there is none.
void TestChoose() {
    using arm::Emblems;
    using arm::Energy;
    arm::Choice c = arm::Choose(Emblems::New, Energy::New, true);
    CHECK(c.shellEmblems && c.shellEnergy && !c.floatingBadges && !c.gazeEnergy);
    c = arm::Choose(Emblems::New, Energy::Both, true);
    CHECK(c.shellEmblems && c.shellEnergy && !c.floatingBadges && c.gazeEnergy);
    c = arm::Choose(Emblems::Old, Energy::Old, true);
    CHECK(!c.shellEmblems && !c.shellEnergy && c.floatingBadges && c.gazeEnergy);
    c = arm::Choose(Emblems::New, Energy::Old, true);
    CHECK(c.shellEmblems && !c.shellEnergy && !c.floatingBadges && c.gazeEnergy);
    // No shell for what Shepard wears (ME3, an armour without one): the first overlay stands in.
    c = arm::Choose(Emblems::New, Energy::New, false);
    CHECK(!c.shellEmblems && !c.shellEnergy && c.floatingBadges && c.gazeEnergy);
    c = arm::Choose(Emblems::Off, Energy::Off, false);
    CHECK(!c.shellEmblems && !c.shellEnergy && !c.floatingBadges && !c.gazeEnergy);
    Emblems e = Emblems::New;
    CHECK(arm::ParseEmblems("old", e) && e == Emblems::Old);
    CHECK(!arm::ParseEmblems("both", e) && e == Emblems::Old);
    Energy g = Energy::New;
    CHECK(arm::ParseEnergy("both", g) && g == Energy::Both);
    CHECK(!arm::ParseEnergy("", g) && g == Energy::Both);
    CHECK(std::string(arm::Name(Energy::Both)) == "both" && std::string(arm::Name(Emblems::New)) == "new");
}

int RunArmOverlayTests() {
    TestChoose();
    TestGaze();
    TestLook();
    TestSlots();
    TestAnchor();
    TestProject();
    TestSeparate();
    TestText();
    if (gFailures == 0) std::printf("arm overlay tests: ok\n");
    return gFailures;
}
