// SPDX-License-Identifier: MIT
// core/vr/BodyHeading: which way the body faces, for the 3D cinema screen and the dialogue wheel (the owner's tester, 2026-12-20).

#include "core/vr/BodyHeading.hpp"

#include <cmath>
#include <cstdio>

namespace {

int gFailed = 0;

#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        if (!(cond)) {                                                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                 \
            ++gFailed;                                                                                  \
        }                                                                                               \
    } while (0)

namespace bh = mevr::vr::body_heading;
namespace ctl = mevr::vr::controllers;

constexpr double kPi = 3.14159265358979;

bool Near(double a, double b, double tolerance = 1e-3) {
    return std::abs(a - b) <= tolerance;
}

XrPosef HeadYawed(double yaw) {
    XrPosef p{};
    p.orientation = {0.0f, static_cast<float>(std::sin(yaw / 2.0)), 0.0f, static_cast<float>(std::cos(yaw / 2.0))};
    p.position = {0.0f, 1.7f, 0.0f};
    return p;
}

ctl::State Hands(XrVector3f left, XrVector3f right) {
    ctl::State s;
    s.active = true;
    s.left.gripValid = true;
    s.right.gripValid = true;
    s.left.grip.position = left;
    s.right.grip.position = right;
    return s;
}

void TestFacing() {
    XrVector3f const head{0.0f, 1.7f, 0.0f};
    // No hands: the head's heading.
    CHECK(Near(bh::FacingYaw(0.5, head, ctl::State{}), 0.5));
    // Hands straight ahead (-Z), the head turned 60 degrees left: halfway, 30 degrees.
    ctl::State const ahead = Hands({-0.2f, 1.1f, -0.35f}, {0.2f, 1.1f, -0.35f});
    CHECK(Near(bh::FacingYaw(kPi / 3.0, head, ahead), kPi / 6.0));
    // Hands at the head (closer than 0.15 m): the head's.
    ctl::State const close = Hands({-0.05f, 1.6f, -0.05f}, {0.05f, 1.6f, -0.05f});
    CHECK(Near(bh::FacingYaw(kPi / 3.0, head, close), kPi / 3.0));
    // Hands behind, 180 degrees from the head: ignored.
    ctl::State const behind = Hands({-0.2f, 1.1f, 0.4f}, {0.2f, 1.1f, 0.4f});
    CHECK(Near(bh::FacingYaw(0.0, head, behind), 0.0));
}

void TestTracker() {
    ctl::State const none;
    bh::Tracker t;
    CHECK(!t.Valid());
    t.Update(HeadYawed(0.0), none, 0.011);
    CHECK(t.Valid() && Near(t.Yaw(), 0.0));
    // A glance 20 degrees aside for a moment doesn't turn the body far.
    for (int i = 0; i < 20; ++i) t.Update(HeadYawed(20.0 * kPi / 180.0), none, 0.011);
    CHECK(std::abs(t.Yaw()) < 10.0 * kPi / 180.0);
    // A look held 90 degrees aside: the body ends within the deadzone of it.
    for (int i = 0; i < 400; ++i) t.Update(HeadYawed(kPi / 2.0), none, 0.011);
    CHECK(std::abs(t.Yaw() - kPi / 2.0) <= 0.6 + 1e-3);
    t.Reset();
    CHECK(!t.Valid());
}

void TestStillPlaced() {
    bh::Placed placed{{0.0f, 1.7f, 0.0f}, 0.0, true};
    CHECK(bh::StillPlaced(placed, {0.1f, 1.7f, 0.1f}, 0.3));
    CHECK(!bh::StillPlaced(placed, {0.5f, 1.7f, 0.0f}, 0.0));     // stepped away
    CHECK(!bh::StillPlaced(placed, {0.0f, 1.7f, 0.0f}, kPi / 2.0)); // turned round
    CHECK(!bh::StillPlaced(bh::Placed{}, {0.0f, 1.7f, 0.0f}, 0.0));   // never placed
    // Across the wrap: 179 and -179 degrees are 2 apart.
    bh::Placed wrapped{{0.0f, 1.7f, 0.0f}, 179.0 * kPi / 180.0, true};
    CHECK(bh::StillPlaced(wrapped, {0.0f, 1.7f, 0.0f}, -179.0 * kPi / 180.0));
}

} // namespace

int RunBodyHeadingTests() {
    gFailed = 0;
    TestFacing();
    TestTracker();
    TestStillPlaced();
    std::printf("body heading tests: %s\n", gFailed == 0 ? "ok" : "FAILED");
    return gFailed;
}
