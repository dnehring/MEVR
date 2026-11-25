// SPDX-License-Identifier: MIT
// A mounted gun swung by the hands on its grips (core/vr/GunGrips, research/le3-mounted-guns.md section 8): a grab only with a
// squeeze at a handle, the rigid turn (the hand carried round the pivot turns the gun as much; behind the pivot a raised hand
// lowers the muzzle), both hands averaged, the clamps and the slew, let go the gun stays, the trigger fires only from a held
// handle, a lost hand's grace; and the seat: the camera put so the head lands at the gunner's eyes and the player's eye height,
// carried by a moving base.

#include "core/vr/GunGrips.hpp"

#include <cmath>
#include <cstdio>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/GunGripsTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace gg = mevr::vr::gun_grips;

bool Near(double a, double b, double tolerance) {
    return std::fabs(a - b) <= tolerance;
}

// A gun at the origin facing +x (yaw 0), handles 60 cm behind the pivot, 25 cm either side, 10 cm down.
gg::Input Gun() {
    gg::Input in;
    in.active = true;
    in.deltaSeconds = 1.0 / 90.0;
    in.unitsPerMeter = 100.0;
    in.pivot = {0.0, 0.0, 100.0};
    in.handles = {gg::Vec{-60.0, -25.0, -10.0}, gg::Vec{-60.0, 25.0, -10.0}};
    in.handleCount = 2;
    return in;
}

gg::Settings Instant() {
    gg::Settings s;
    s.followS = 0.0;
    s.slewDegS = 100000.0;
    return s;
}

void Frames() {
    gg::Vec const p = gg::ToWorld({0, 0, 0}, 90.0, 0.0, {100.0, 0.0, 0.0});
    CHECK(Near(p.x, 0.0, 1e-6) && Near(p.y, 100.0, 1e-6));  // yaw + turns right: forward goes to +y
    gg::Vec const q = gg::ToWorld({0, 0, 0}, 0.0, 30.0, {-100.0, 0.0, 0.0});
    CHECK(q.z < -49.0);  // the muzzle up: a point behind the pivot goes down
    gg::Vec const r = gg::ToLocal({1, 2, 3}, 37.0, -12.0, gg::ToWorld({1, 2, 3}, 37.0, -12.0, {10, -20, 30}));
    CHECK(Near(r.x, 10, 1e-6) && Near(r.y, -20, 1e-6) && Near(r.z, 30, 1e-6));
    CHECK(Near(gg::Wrap(190.0), -170.0, 1e-9) && Near(gg::Wrap(-180.0), 180.0, 1e-9));
}

void GrabAndSwing() {
    gg::Grips grips;
    gg::Settings const s = Instant();
    gg::Input in = Gun();
    gg::Output o = grips.Step(in, s);
    CHECK(o.holds[0] == -1 && o.holds[1] == -1 && !o.held);
    // The right hand at the right handle without a squeeze: near, not held.
    in.hands[gg::kRight] = {true, o.handleWorld[1], 0.0f, 0.0f};
    o = grips.Step(in, s);
    CHECK(o.atHandle[gg::kRight] && o.events[gg::kRight] == gg::Event::Near && o.holds[gg::kRight] == -1);
    // A squeeze held while arriving doesn't grab: only a squeeze at the handle.
    gg::Grips late;
    gg::Input far = Gun();
    far.hands[gg::kRight] = {true, {500, 500, 500}, 1.0f, 0.0f};
    late.Step(far, s);
    far.hands[gg::kRight].grip = o.handleWorld[1];
    CHECK(late.Step(far, s).holds[gg::kRight] == -1);
    // Squeezed: grabbed, and the gun doesn't move at the grab.
    in.hands[gg::kRight].squeeze = 1.0f;
    o = grips.Step(in, s);
    CHECK(o.holds[gg::kRight] == 1 && o.events[gg::kRight] == gg::Event::Grabbed && Near(o.yawDeg, 0.0, 1e-6) && Near(o.pitchDeg, 0.0, 1e-6));
    // The hand carried 20 degrees round the pivot: the gun turns 20 degrees with it, the handle stays in the hand.
    gg::Vec const handle = o.handleWorld[1];
    gg::Vec const swung = gg::ToWorld(in.pivot, 20.0, 0.0, gg::ToLocal(in.pivot, 0.0, 0.0, handle));
    in.hands[gg::kRight].grip = swung;
    o = grips.Step(in, s);
    CHECK(Near(o.yawDeg, 20.0, 0.01));
    CHECK(Near(o.handleWorld[1].x, swung.x, 0.1) && Near(o.handleWorld[1].y, swung.y, 0.1));
    // Raised 10 cm at 65 cm out behind the pivot: the muzzle drops about 9 degrees.
    gg::Vec raised = swung;
    raised.z += 10.0;
    in.hands[gg::kRight].grip = raised;
    o = grips.Step(in, s);
    CHECK(o.pitchDeg < -7.0 && o.pitchDeg > -11.0);
    // Let go: the gun stays where it points.
    in.hands[gg::kRight].squeeze = 0.0f;
    o = grips.Step(in, s);
    CHECK(o.events[gg::kRight] == gg::Event::Released && !o.held && Near(o.yawDeg, 20.0, 0.01));
    in.hands[gg::kRight].grip = {300, 300, 300};
    o = grips.Step(in, s);
    CHECK(Near(o.yawDeg, 20.0, 0.01));
}

void TwoHandsAndLimits() {
    gg::Grips grips;
    gg::Settings s = Instant();
    s.yawClampDeg = 30.0;
    s.pitchUpDeg = 10.0;
    s.pitchDownDeg = 5.0;
    gg::Input in = Gun();
    gg::Output o = grips.Step(in, s);
    in.hands[gg::kLeft] = {true, o.handleWorld[0], 0.0f, 0.0f};
    in.hands[gg::kRight] = {true, o.handleWorld[1], 0.0f, 0.0f};
    grips.Step(in, s);
    in.hands[gg::kLeft].squeeze = in.hands[gg::kRight].squeeze = 1.0f;
    o = grips.Step(in, s);
    CHECK(o.holds[gg::kLeft] == 0 && o.holds[gg::kRight] == 1);
    // Both carried 60 degrees round: clamped at 30.
    gg::Vec const l = gg::ToWorld(in.pivot, 60.0, 0.0, in.handles[0]);
    gg::Vec const r = gg::ToWorld(in.pivot, 60.0, 0.0, in.handles[1]);
    in.hands[gg::kLeft].grip = l;
    in.hands[gg::kRight].grip = r;
    o = grips.Step(in, s);
    CHECK(Near(o.yawDeg, 30.0, 0.01) && Near(o.targetYawDeg, 30.0, 0.01));
    // Pushed down a lot (the muzzle up): clamped at 10.
    in.hands[gg::kLeft].grip.z -= 50.0;
    in.hands[gg::kRight].grip.z -= 50.0;
    o = grips.Step(in, s);
    CHECK(Near(o.pitchDeg, 10.0, 0.01));
    // The trigger fires only from a held handle.
    in.hands[gg::kRight].trigger = 1.0f;
    CHECK(grips.Step(in, s).fire);
    gg::Grips empty;
    gg::Input free = Gun();
    free.hands[gg::kRight] = {true, {0, 0, 0}, 0.0f, 1.0f};
    CHECK(!empty.Step(free, s).fire);
    // Only the right hand fires when asked so.
    s.eitherHandFires = false;
    in.hands[gg::kRight].trigger = 0.0f;
    in.hands[gg::kLeft].trigger = 1.0f;
    CHECK(!grips.Step(in, s).fire);
}

void SlewAndGrace() {
    gg::Grips grips;
    gg::Settings s;
    s.followS = 0.0;
    s.slewDegS = 90.0;
    gg::Input in = Gun();
    in.deltaSeconds = 0.1;
    gg::Output o = grips.Step(in, s);
    in.hands[gg::kRight] = {true, o.handleWorld[1], 0.0f, 0.0f};
    grips.Step(in, s);
    in.hands[gg::kRight].squeeze = 1.0f;
    grips.Step(in, s);
    in.hands[gg::kRight].grip = gg::ToWorld(in.pivot, 45.0, 0.0, in.handles[1]);
    o = grips.Step(in, s);
    CHECK(Near(o.yawDeg, 9.0, 0.01));  // 90 deg/s for 0.1 s
    // Tracking lost briefly: the hold stays; past the grace: let go.
    in.hands[gg::kRight].tracked = false;
    o = grips.Step(in, s);
    CHECK(o.holds[gg::kRight] == 1);
    for (int i = 0; i < 6; ++i) o = grips.Step(in, s);
    CHECK(o.holds[gg::kRight] == -1);
    // Inactive (left first person, our menu): every hold ends.
    gg::Grips other;
    gg::Input g = Gun();
    gg::Output first = other.Step(g, s);
    g.hands[gg::kLeft] = {true, first.handleWorld[0], 0.0f, 0.0f};
    other.Step(g, s);
    g.hands[gg::kLeft].squeeze = 1.0f;
    CHECK(other.Step(g, s).holds[gg::kLeft] == 0);
    g.active = false;
    gg::Output off = other.Step(g, s);
    CHECK(off.events[gg::kLeft] == gg::Event::Released && off.holds[gg::kLeft] == -1 && !off.fire);
}

void SeatPlacement() {
    gg::SeatInput in;
    in.eye = {-70.0, 0.0, 999.0};
    in.floorZ = 0.0;
    in.eyeHeightM = 1.70;
    in.unitsPerMeter = 100.0;
    in.headYawDeg = 30.0;            // the head turned 30 right of the camera when he took the gun
    in.headOffset = {10.0, 5.0, -4.0};
    in.gunYawDeg = 90.0;
    in.gunLocation = {1000.0, 2000.0, 0.0};
    in.faceYawDeg = 90.0;
    gg::Seat const seat = gg::PlaceSeat(in);
    gg::Camera const cam = gg::SeatCamera(seat, in.gunLocation, in.gunYawDeg);
    CHECK(Near(cam.yawDeg, 60.0, 1e-6));  // camera + head look = the gun's facing
    // The head (the camera plus its offset along the camera's axes) at the eye and the eye height.
    double const c = std::cos(cam.yawDeg * 3.14159265358979323846 / 180.0), s = std::sin(cam.yawDeg * 3.14159265358979323846 / 180.0);
    double const hx = cam.location.x + 10.0 * c - 5.0 * s, hy = cam.location.y + 10.0 * s + 5.0 * c, hz = cam.location.z - 4.0;
    CHECK(Near(hx, -70.0, 1e-6) && Near(hy, 0.0, 1e-6) && Near(hz, 170.0, 1e-6));
    // The base turns 90 more and moves: the camera rides with it.
    gg::Camera const moved = gg::SeatCamera(seat, {1000.0, 2100.0, 50.0}, 180.0);
    CHECK(Near(moved.yawDeg, 150.0, 1e-6) && Near(moved.location.z, cam.location.z + 50.0, 1e-6));
    double const d0 = std::hypot(cam.location.x - 1000.0, cam.location.y - 2000.0);
    double const d1 = std::hypot(moved.location.x - 1000.0, moved.location.y - 2100.0);
    CHECK(Near(d0, d1, 1e-6));
}

} // namespace

int RunGunGripsTests() {
    gFailures = 0;
    Frames();
    GrabAndSwing();
    TwoHandsAndLimits();
    SlewAndGrace();
    SeatPlacement();
    std::printf("gun grips: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
