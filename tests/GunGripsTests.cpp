// SPDX-License-Identifier: MIT
// A mounted gun swung by the hands on its grips (core/vr/GunGrips, research/le3-mounted-guns.md section 8): a grab only with a
// squeeze at a handle, the rigid turn (the hand carried round the pivot turns the gun as much; behind the pivot a raised hand
// lowers the muzzle), both hands averaged, the clamps and the slew, let go the gun stays, the trigger fires only from a held
// handle, a lost hand's grace; and the seat: the camera put so the head lands at the gunner's eyes and the player's eye height,
// carried by a moving base.

#include "core/vr/GunGrips.hpp"
#include "core/ik/HandFrame.hpp"
#include "core/ik/HandleHold.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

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

// Walk up and grip (section 12): both grips closed by fresh squeezes mans the gun once; a squeeze held while arriving, one hand
// alone, a hand carried off its grip don't; the hands then adopted as holds without a squeeze edge and without moving the gun.
void WalkUpAndAdopt() {
    gg::WalkUp walk;
    gg::WalkUpSettings const s;
    gg::WalkUpInput in;
    in.active = true;
    in.deltaSeconds = 1.0 / 90.0;
    in.handles = {gg::Vec{-60.0, -25.0, 90.0}, gg::Vec{-60.0, 25.0, 90.0}};
    // The left hand arrives already squeezed: it doesn't close on the grip.
    in.hands[gg::kLeft] = {true, {-200.0, -25.0, 90.0}, 1.0f, 0.0f};
    walk.Step(in, s);
    in.hands[gg::kLeft].grip = {-62.0, -24.0, 91.0};
    gg::WalkUpOutput o = walk.Step(in, s);
    CHECK(o.closed[gg::kLeft] == -1 && o.atHandle[gg::kLeft] && o.events[gg::kLeft] == gg::Event::Near);
    // Let go and squeeze again there: closed on the left grip, not manned with one hand.
    in.hands[gg::kLeft].squeeze = 0.0f;
    walk.Step(in, s);
    in.hands[gg::kLeft].squeeze = 1.0f;
    o = walk.Step(in, s);
    CHECK(o.closed[gg::kLeft] == 0 && o.events[gg::kLeft] == gg::Event::Grabbed && !o.man);
    // The right hand at the right grip, squeezed: manned, once.
    in.hands[gg::kRight] = {true, {-58.0, 26.0, 89.0}, 0.0f, 0.0f};
    walk.Step(in, s);
    in.hands[gg::kRight].squeeze = 1.0f;
    o = walk.Step(in, s);
    CHECK(o.man && o.closed[gg::kRight] == 1);
    CHECK(!walk.Step(in, s).man);
    // The same right hand can't take the grip the left closed on: it takes the free one, or none.
    gg::WalkUp other;
    gg::WalkUpInput both = in;
    both.hands[gg::kLeft] = {true, {-60.0, -25.0, 90.0}, 0.0f, 0.0f};
    both.hands[gg::kRight] = {true, {-60.0, -20.0, 90.0}, 0.0f, 0.0f};  // nearer the LEFT grip too
    other.Step(both, s);
    both.hands[gg::kLeft].squeeze = 1.0f;
    other.Step(both, s);
    both.hands[gg::kRight].squeeze = 1.0f;
    o = other.Step(both, s);
    CHECK(o.closed[gg::kLeft] == 0 && o.closed[gg::kRight] == -1 && !o.man);  // 45 cm from the right grip: out of reach
    // A closed hand carried off its grip (on foot the gun doesn't follow) lets go.
    gg::WalkUp drift;
    gg::WalkUpInput d = in;
    d.hands[gg::kRight] = {true, {-500.0, 0.0, 0.0}, 0.0f, 0.0f};
    d.hands[gg::kLeft] = {true, {-60.0, -25.0, 90.0}, 0.0f, 0.0f};
    drift.Step(d, s);
    d.hands[gg::kLeft].squeeze = 1.0f;
    CHECK(drift.Step(d, s).closed[gg::kLeft] == 0);
    d.hands[gg::kLeft].grip = {-60.0, -60.0, 90.0};
    o = drift.Step(d, s);
    CHECK(o.closed[gg::kLeft] == -1 && o.events[gg::kLeft] == gg::Event::Released);
    // Inactive (a menu, off foot): nothing closed.
    in.active = false;
    o = walk.Step(in, s);
    CHECK(o.closed[0] == -1 && o.closed[1] == -1 && !o.man);

    // The adopted holds: no edge needed, the gun doesn't move, and the swing works from there.
    gg::Grips grips;
    gg::Settings const st = Instant();
    gg::Input g = Gun();
    grips.Seed(12.0, 3.0);
    gg::Output first = grips.Step(g, st);
    g.hands[gg::kLeft] = {true, first.handleWorld[0], 1.0f, 0.0f};
    g.hands[gg::kRight] = {true, first.handleWorld[1], 1.0f, 0.0f};
    CHECK(grips.Adopt(g, {0, 1}) == 2);
    gg::Output held = grips.Step(g, st);
    CHECK(held.held && held.holds[gg::kLeft] == 0 && held.holds[gg::kRight] == 1);
    CHECK(Near(held.yawDeg, 12.0, 1e-6) && Near(held.pitchDeg, 3.0, 1e-6));
    gg::Vec const local0 = gg::ToLocal(g.pivot, 12.0, 3.0, first.handleWorld[0]);
    gg::Vec const local1 = gg::ToLocal(g.pivot, 12.0, 3.0, first.handleWorld[1]);
    g.hands[gg::kLeft].grip = gg::ToWorld(g.pivot, 22.0, 3.0, local0);
    g.hands[gg::kRight].grip = gg::ToWorld(g.pivot, 22.0, 3.0, local1);
    CHECK(Near(grips.Step(g, st).yawDeg, 22.0, 0.05));
    // A hand whose squeeze is off isn't adopted; one adopted hand only.
    gg::Grips one;
    g.hands[gg::kLeft].squeeze = 0.0f;
    CHECK(one.Adopt(g, {0, 1}) == 1);
    CHECK(one.Step(g, st).holds[gg::kLeft] == -1);
}

// ME3's guns yaw about the Shield bone while the Gun bone (the pivot, the handles' frame) orbits it 10.7 cm out (measured at the
// Rannoch tower gun, section 12): hands carried with the true turn give that turn; a sideways move turns the gun by the hands'
// azimuth about the true axis (about the orbiting pivot it fed back).
void OrbitingPivot() {
    gg::Vec const centre{0.0, 0.0, 100.0};
    auto bone = [&](double yawDeg) { return gg::ToWorld(centre, yawDeg, 0.0, {10.7, 0.0, 30.0}); };
    gg::Settings const s = Instant();
    for (bool useCentre : {true, false}) {
        gg::Grips grips;
        gg::Input in = Gun();
        in.hasYawCentre = useCentre;
        in.yawCentre = centre;
        in.pivot = bone(0.0);
        in.handles = {gg::Vec{-33.0, -10.8, 9.5}, gg::Vec{-33.0, 10.8, 9.5}};
        gg::Output o = grips.Step(in, s);
        in.hands[gg::kLeft] = {true, o.handleWorld[0], 1.0f, 0.0f};
        in.hands[gg::kRight] = {true, o.handleWorld[1], 1.0f, 0.0f};
        CHECK(grips.Adopt(in, {0, 1}) == 2);
        // The hands where the handles are with the gun truly turned 20 degrees (the bone carried round the centre).
        in.hands[gg::kLeft].grip = gg::ToWorld(bone(20.0), 20.0, 0.0, in.handles[0]);
        in.hands[gg::kRight].grip = gg::ToWorld(bone(20.0), 20.0, 0.0, in.handles[1]);
        for (int i = 0; i < 40; ++i) {
            in.pivot = bone(grips.Yaw());  // the game poses the bone from the aim we wrote
            o = grips.Step(in, s);
        }
        // Rigid: both ways find the turn (it is a fixed point either way).
        CHECK(Near(o.yawDeg, 20.0, 0.05));
        if (useCentre) {
            CHECK(Near(o.handleWorld[1].x, in.hands[gg::kRight].grip.x, 0.1) && Near(o.handleWorld[1].y, in.hands[gg::kRight].grip.y, 0.1));
        }
    }
    // The replay's swing: both hands moved 10 cm sideways (a translation, not the gun's turn). About the yaw centre the turn is
    // the hands' mean azimuth change about it; about the orbiting pivot it fed back a little.
    double turned[2] = {0.0, 0.0};
    double expected = 0.0;
    for (bool useCentre : {true, false}) {
        gg::Grips grips;
        gg::Input in = Gun();
        in.hasYawCentre = useCentre;
        in.yawCentre = centre;
        in.pivot = bone(0.0);
        in.handles = {gg::Vec{-33.0, -10.8, 9.5}, gg::Vec{-33.0, 10.8, 9.5}};
        gg::Output o = grips.Step(in, s);
        std::array<gg::Vec, 2> const start{o.handleWorld[0], o.handleWorld[1]};
        in.hands[gg::kLeft] = {true, start[0], 1.0f, 0.0f};
        in.hands[gg::kRight] = {true, start[1], 1.0f, 0.0f};
        grips.Adopt(in, {0, 1});
        expected = 0.0;
        for (int h = 0; h < 2; ++h) {
            gg::Vec const moved{start[static_cast<std::size_t>(h)].x, start[static_cast<std::size_t>(h)].y - 10.0, start[static_cast<std::size_t>(h)].z};
            in.hands[static_cast<std::size_t>(h)].grip = moved;
            expected += gg::Wrap((std::atan2(moved.y - centre.y, moved.x - centre.x) -
                                  std::atan2(start[static_cast<std::size_t>(h)].y - centre.y, start[static_cast<std::size_t>(h)].x - centre.x)) *
                                 180.0 / 3.14159265358979323846) / 2.0;
        }
        for (int i = 0; i < 60; ++i) {
            in.pivot = bone(grips.Yaw());
            o = grips.Step(in, s);
        }
        turned[useCentre ? 0 : 1] = o.yawDeg;
    }
    CHECK(Near(turned[0], expected, 0.05));
    CHECK(std::fabs(turned[1]) > std::fabs(expected) + 0.5);  // 21.5 for 20.5 here: a degree of feedback
}

void LeaveRules() {
    gg::LeaveTimer t;
    gg::LeaveSettings s;
    double const dt = 0.1;
    CHECK(t.Step(dt, false, true, s) == gg::LeaveStep::Idle);  // never held: nothing to leave
    CHECK(t.Step(dt, true, true, s) == gg::LeaveStep::Holding);
    CHECK(t.Step(dt, false, true, s) == gg::LeaveStep::Counting);
    CHECK(t.Step(dt, true, true, s) == gg::LeaveStep::Holding);  // a regrip resets the count
    gg::LeaveStep last = gg::LeaveStep::Idle;
    int leaves = 0;
    for (int i = 0; i < 10; ++i) {
        last = t.Step(dt, false, true, s);
        leaves += last == gg::LeaveStep::Leave ? 1 : 0;
    }
    CHECK(leaves == 1 && last == gg::LeaveStep::Idle);
    // A gun that keeps the player: only let go, once; held and let go again: asked again.
    gg::LeaveTimer locked;
    locked.Step(dt, true, false, s);
    int lockedIn = 0;
    for (int i = 0; i < 10; ++i) lockedIn += locked.Step(dt, false, false, s) == gg::LeaveStep::LockedIn ? 1 : 0;
    CHECK(lockedIn == 1);
    locked.Step(dt, true, false, s);
    lockedIn = 0;
    for (int i = 0; i < 10; ++i) lockedIn += locked.Step(dt, false, false, s) == gg::LeaveStep::LockedIn ? 1 : 0;
    CHECK(lockedIn == 1);
    // The setting off: never a leave.
    gg::LeaveTimer off;
    gg::LeaveSettings no = s;
    no.releaseLeaves = false;
    off.Step(dt, true, true, no);
    bool left = false;
    for (int i = 0; i < 10; ++i) left = left || off.Step(dt, false, true, no) == gg::LeaveStep::Leave;
    CHECK(!left);
}

// The walk-up hold: the camera that shows the on-foot eyes, kept in the gun's frame; the hand-back on foot.
void HoldView() {
    gg::Vec const eye{500.0, -200.0, 170.0};
    gg::Vec const offset{12.0, -4.0, 6.0};
    for (double pitch : {0.0, 10.0}) {
        gg::Vec const cam = gg::CameraForEye(eye, 40.0, pitch, offset);
        // The renderer's head: the camera plus the offset along its axes.
        gg::Vec const head = gg::ToWorld(cam, 40.0, pitch, offset);
        CHECK(Near(head.x, eye.x, 1e-6) && Near(head.y, eye.y, 1e-6) && Near(head.z, eye.z, 1e-6));
        gg::Seat const seat = gg::HoldSeat(cam, 40.0, pitch, {450.0, -100.0, 120.0}, -30.0);
        gg::Camera const back = gg::SeatCamera(seat, {450.0, -100.0, 120.0}, -30.0);
        CHECK(Near(back.location.x, cam.x, 1e-6) && Near(back.location.y, cam.y, 1e-6) && Near(back.location.z, cam.z, 1e-6));
        CHECK(Near(back.yawDeg, 40.0, 1e-6) && Near(back.pitchDeg, pitch, 1e-9));
    }
}

void HandBackRules() {
    gg::HandBackSettings const s;
    gg::HandBackInput in;
    in.deltaSeconds = 0.05;
    in.held = {100.0, 0.0, 150.0};
    in.heldYawDeg = 10.0;
    in.gameValid = true;
    in.game = {60.0, 20.0, 150.0};  // the exit put Shepard 45 cm off
    in.gameYawDeg = 0.0;
    gg::HandBack hb;
    hb.Start();
    // Still in the gun's mode: the held camera is written, nothing placed.
    gg::HandBackOutput o = hb.Step(in, s);
    CHECK(o.write && !o.place && Near(o.camera.location.x, 100.0, 1e-9));
    // On foot, the exit animation still moving: held.
    in.onFoot = true;
    in.pawnStill = false;
    o = hb.Step(in, s);
    CHECK(o.write && !o.place);
    // Still for the settle time: placed by the offset and the yaw.
    in.pawnStill = true;
    bool placed = false;
    for (int i = 0; i < 8 && !placed; ++i) {
        o = hb.Step(in, s);
        placed = o.place;
    }
    CHECK(placed && Near(o.moveX, 40.0, 1e-9) && Near(o.moveY, -20.0, 1e-9) && Near(o.turnDeg, 10.0, 1e-9) && o.write);
    // The game's camera now where the held one is: let go at once, no ease.
    in.game = {100.5, 0.5, 140.0};
    in.gameYawDeg = 10.3;
    o = hb.Step(in, s);
    CHECK(o.done && !o.write && !o.eased && !hb.Active());
    // A pawn that won't go there: after the tries, eased to the game's camera.
    gg::HandBack stuck;
    stuck.Start();
    gg::HandBackInput st = in;
    st.game = {60.0, 20.0, 150.0};
    st.gameYawDeg = 0.0;
    int places = 0;
    bool eased = false;
    gg::HandBackOutput last;
    for (int i = 0; i < 200 && stuck.Active(); ++i) {
        last = stuck.Step(st, s);
        places += last.place ? 1 : 0;
        eased = eased || (last.write && last.camera.location.x < 99.0 && last.camera.location.x > 61.0);
    }
    CHECK(places == s.tries && eased && last.done && last.eased);
    // Never longer than maxS, whatever happens.
    gg::HandBack forever;
    forever.Start();
    gg::HandBackInput f = in;
    f.onFoot = false;
    bool timedOut = false;
    for (int i = 0; i < 200 && forever.Active(); ++i) timedOut = forever.Step(f, s).timedOut;
    CHECK(timedOut && !forever.Active());
    // A scene takes the camera (a ride that ends in one): let go in the same tick, whatever was held.
    gg::HandBack ride;
    ride.Start();
    CHECK(ride.Step(f, s).write && ride.Active());
    f.scene = true;
    o = ride.Step(f, s);
    CHECK(o.done && o.toScene && !o.write && !o.timedOut && !ride.Active());
}

// The body never leaves (section 13): who poses the driver, who hides him.
void BodyRules() {
    gg::BodySettings const s;
    gg::BodyInput in;
    in.seated = true;
    in.firstPerson = true;
    in.driver = true;
    in.frame = true;
    in.driverFromEyesM = 0.3;  // the walk-up: Shepard stays where he stood, under the eyes
    gg::BodyDecision d = gg::DecideBody(in, s);
    CHECK(d.posed && !d.hidden && d.why == gg::BodyWhy::Posed);
    // On foot: nothing of the gun's.
    gg::BodyInput foot = in;
    foot.seated = false;
    d = gg::DecideBody(foot, s);
    CHECK(!d.posed && !d.hidden && d.why == gg::BodyWhy::NotSeated);
    // The setting off: the old rule (hidden in first person).
    gg::BodyInput off = in;
    off.setting = false;
    d = gg::DecideBody(off, s);
    CHECK(!d.posed && d.hidden && d.why == gg::BodyWhy::Off);
    gg::BodySettings shown = s;
    shown.hideFallback = false;
    CHECK(!gg::DecideBody(off, shown).hidden);
    // A script's possession from 20 m away: never posed (the body would be drawn 20 m from the player), hidden.
    gg::BodyInput distant = in;
    distant.driverFromEyesM = 20.8;
    d = gg::DecideBody(distant, s);
    CHECK(!d.posed && d.hidden && d.why == gg::BodyWhy::TooFar);
    distant.driverFromEyesM = std::nan("");
    CHECK(gg::DecideBody(distant, s).why == gg::BodyWhy::TooFar);
    // Before the view is at the gun (the third-person gun camera, a seat still settling): neither posed nor hidden.
    gg::BodyInput third = in;
    third.firstPerson = false;
    d = gg::DecideBody(third, s);
    CHECK(!d.posed && !d.hidden && d.why == gg::BodyWhy::NotFirstPerson);
    // A view frame missing for a tick (a hitch): not posed this tick, but never hidden for it (no flicker).
    gg::BodyInput hitch = in;
    hitch.frame = false;
    d = gg::DecideBody(hitch, s);
    CHECK(!d.posed && !d.hidden && d.why == gg::BodyWhy::NoFrame);
    CHECK(std::string(gg::Describe(gg::BodyWhy::Posed)).find("player") != std::string::npos);
}

// The shut-down's hand-back: the pawn already put back where it stood, so no wait for an exit animation: the held view goes as
// soon as the game's own camera stands under it (0.1 s), nothing placed.
void ShutDownHandBackRules() {
    gg::HandBackSettings const s = gg::ShutDownHandBack();
    CHECK(s.settleS == 0.0 && s.settleMaxS == 0.0 && s.matchWaitS > 0.5);
    gg::HandBackInput in;
    in.deltaSeconds = 1.0 / 60.0;
    in.held = {100.0, 0.0, 150.0};
    in.heldYawDeg = 10.0;
    in.gameValid = true;
    in.onFoot = true;
    in.game = {100.4, -0.3, 120.0};  // the floor lock gives the height: only the flat place and the yaw count
    in.gameYawDeg = 10.2;
    gg::HandBack hb;
    hb.Start();
    double t = 0.0;
    bool placed = false;
    gg::HandBackOutput o;
    for (int i = 0; i < 60 && hb.Active(); ++i) {
        o = hb.Step(in, s);
        placed = placed || o.place;
        t += in.deltaSeconds;
    }
    CHECK(o.done && !o.eased && !placed && t <= 0.13);
    // The game's camera blending from the gun's third-person camera (1.4 m behind) to the on-foot one over 0.5 s: nothing is
    // placed by the mid-blend camera, the hold ends when it arrives.
    gg::HandBack blend;
    blend.Start();
    gg::HandBackInput b = in;
    placed = false;
    t = 0.0;
    for (int i = 0; i < 120 && blend.Active(); ++i) {
        double const k = std::min(1.0, t / 0.5);
        b.game = {100.4 + (1.0 - k) * -140.0, -0.3, 150.0};
        o = blend.Step(b, s);
        placed = placed || o.place;
        t += b.deltaSeconds;
    }
    CHECK(o.done && !o.eased && !placed && t > 0.5 && t < 0.7);
    // A pawn the exit left elsewhere for good: after the wait, placed (even while it still moves), no settle wait.
    gg::HandBack moved;
    moved.Start();
    gg::HandBackInput m = in;
    m.game = {60.0, 20.0, 150.0};
    m.pawnStill = false;
    bool movedPlaced = false;
    t = 0.0;
    for (int i = 0; i < 200 && moved.Active() && !movedPlaced; ++i) {
        o = moved.Step(m, s);
        movedPlaced = o.place;
        t += m.deltaSeconds;
    }
    CHECK(movedPlaced && Near(o.moveX, 40.0, 1e-9) && Near(o.moveY, -20.0, 1e-9) && t >= s.matchWaitS && t < s.matchWaitS + 0.1);
}

// The owner's answer 2 (section 14): A never walks Shepard in VR on foot; within reach it mans the gun where he stands, further
// away it is refused; the mod's own calls, a desktop player, the setting and a gun without grips keep the game's route.
void UseRules() {
    gg::UseInput in;
    in.vrOnFoot = true;
    in.walkUpOn = true;
    in.gripsFromEyesM = 0.6;
    gg::UseSettings s;
    CHECK(gg::DecideUse(in, s) == gg::UseStep::ManHere);
    in.gripsFromEyesM = 0.9;
    CHECK(gg::DecideUse(in, s) == gg::UseStep::ManHere);  // the reach's edge counts
    in.gripsFromEyesM = 0.91;
    CHECK(gg::DecideUse(in, s) == gg::UseStep::Refuse);
    in.gripsFromEyesM = 3.0;
    CHECK(gg::DecideUse(in, s) == gg::UseStep::Refuse);
    gg::UseInput o = in;
    o.ours = true;  // `mevr mountgun enter`, grabRoute = use
    CHECK(gg::DecideUse(o, s) == gg::UseStep::Game);
    o = in;
    o.vrOnFoot = false;  // the desktop game, a held view, our menu
    CHECK(gg::DecideUse(o, s) == gg::UseStep::Game);
    o = in;
    o.walkUpOn = false;  // grabToMan, firstPerson or grips off: the game's third-person gun as before
    CHECK(gg::DecideUse(o, s) == gg::UseStep::Game);
    o = in;
    o.manned = true;
    CHECK(gg::DecideUse(o, s) == gg::UseStep::Game);
    o = in;
    o.gripsFromEyesM = -1.0;  // no grip sockets: nothing to man it by, the game's route (logged)
    CHECK(gg::DecideUse(o, s) == gg::UseStep::Game);
    gg::UseSettings afar;
    afar.fromAfar = true;  // [MountedGun] useFromAfar = 1: the old walk-to-gun
    CHECK(gg::DecideUse(in, afar) == gg::UseStep::Game);
    gg::UseSettings wide;
    wide.reachM = 4.0;
    CHECK(gg::DecideUse(in, wide) == gg::UseStep::ManHere);
}

// Section 15: a moving gun keeps the player; letting go only idles it (the leave timer answers LockedIn, never Leave).
void KeepRules() {
    gg::KeepInput k;
    CHECK(gg::KeepsPlayer(k) == gg::Keep::Free);  // the Rannoch tower gun: static, leave allowed
    k.allowedToLeave = false;
    CHECK(gg::KeepsPlayer(k) == gg::Keep::NotAllowed);  // both moving guns (and Earth's barricade)
    k = gg::KeepInput{};
    k.movableBase = true;  // hard-attached to a shuttle or a matinee's actor, even standing still at the let-go
    CHECK(gg::KeepsPlayer(k) == gg::Keep::MovingBase);
    k = gg::KeepInput{};
    k.measuredMoving = true;
    CHECK(gg::KeepsPlayer(k) == gg::Keep::MovingBase);
    // Fed to the leave timer as `allowed`: a kept gun let go never leaves.
    gg::LeaveTimer t;
    gg::LeaveSettings s;
    bool const allowed = gg::KeepsPlayer(k) == gg::Keep::Free;
    CHECK(t.Step(0.1, true, allowed, s) == gg::LeaveStep::Holding);
    int leaves = 0, locked = 0;
    for (int i = 0; i < 20; ++i) {
        gg::LeaveStep const step = t.Step(0.1, false, allowed, s);
        leaves += step == gg::LeaveStep::Leave ? 1 : 0;
        locked += step == gg::LeaveStep::LockedIn ? 1 : 0;
    }
    CHECK(leaves == 0 && locked == 1);
}

namespace hh = mevr::ik::handle_hold;
namespace mik = mevr::ik;

mik::Quat AxisAngle(mik::Vec3 axis, double degrees) {
    double const l = mik::Length(axis);
    double const h = degrees * 3.14159265358979323846 / 360.0;
    double const s = std::sin(h) / l;
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(h)};
}

bool NearV(mik::Vec3 a, mik::Vec3 b, double tolerance) {
    return mik::Length(a - b) <= tolerance;
}

// The owner's answer 1 (section 14): the drawn hand closed on the handle as on the Mako's controls (one shared mechanism).
void HandleHoldRules() {
    // The fist's middle: the Mako's and fistOnGrip's formula exactly (0.8 of the way to the middle knuckle, 0.35 of that palmward).
    mik::Vec3 const knuckle{9.0, 0.5, -0.3};
    mik::Vec3 const palm{0.0, 0.0, -1.0};
    mik::Vec3 const fist = hh::FistInHand(knuckle, palm);
    CHECK(NearV(fist, knuckle * 0.8 + palm * (mik::Length(knuckle) * 0.35), 1e-12));
    // The wrist that puts it on the handle, for any turn of the hand.
    mik::Quat const turned = AxisAngle({0.3, -1.0, 0.4}, 73.0);
    mik::Vec3 const handle{120.0, -40.0, 95.0};
    mik::Vec3 const wrist = hh::WristForFist(handle, turned, fist);
    CHECK(NearV(wrist + mik::Rotate(turned, fist), handle, 1e-9));
    // The hand onto the handle's axis: the same as the Mako's sequence (the drawn grip aligned in the world, HandFromGrip with no trim
    // after), done on the hand bone in component space (the axis taken into it), for several hands, trims and component turns.
    mik::Quat const anatomy = AxisAngle({0.2, 0.9, -0.1}, 37.0);
    mik::Quat const trims[] = {mik::Quat{}, mik::GripTrim(90.0, 0.0, 0.0), mik::GripTrim(-20.0, 15.0, 30.0)};
    mik::Quat const components[] = {mik::Quat{}, AxisAngle({0.0, 0.0, 1.0}, 140.0), AxisAngle({1.0, 0.4, 0.2}, -55.0)};
    mik::Quat const hands[] = {mik::Quat{}, AxisAngle({0.0, 1.0, 0.0}, 50.0), AxisAngle({-0.5, 0.2, 1.0}, 120.0)};
    mik::Vec3 const axes[] = {{0.0, 0.0, 1.0}, {0.0, 1.0, 0.0}, {0.4, -0.3, 0.85}};
    double worst = 0.0;
    for (mik::Quat const& trim : trims) {
        for (mik::Quat const& c : components) {
            for (mik::Quat const& hand : hands) {
                for (mik::Vec3 const& a : axes) {
                    // The Mako (game/ArmIk DriveSeated): world.
                    mik::Quat const drawn = mik::Normalize(hand * trim);
                    // A thumb side exactly across the axis can go either way round (either sign of zero): not a case to compare.
                    if (std::fabs(mik::Dot(mik::Rotate(drawn, {0.0, 0.0, 1.0}), mik::Normalize(a))) < 0.05) continue;
                    mik::Quat const mako = mik::HandFromGrip(mik::Normalize(mik::Conjugate(c) * mik::AlignGripToAxis(drawn, a)), mik::Quat{}, anatomy);
                    // The shared one: from the hand bone as the free path draws it, in component space.
                    mik::Quat const free = mik::HandFromGrip(mik::Normalize(mik::Conjugate(c) * hand), trim, anatomy);
                    mik::Quat const shared = hh::HandBoneOnAxis(free, anatomy, mik::Rotate(mik::Conjugate(c), a));
                    worst = std::max(worst, mik::AngleBetween(mako, shared));
                }
            }
        }
    }
    CHECK(worst < 1e-6);
    // The thumb side ends along the axis (or against it).
    {
        mik::Quat const free = mik::HandFromGrip(hands[2], trims[2], anatomy);
        mik::Vec3 const axis = mik::Normalize(axes[2]);
        mik::Quat const on = hh::HandBoneOnAxis(free, anatomy, axis);
        mik::Quat const anatomyInGrip = mik::FromAxes({1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, {0.0, -1.0, 0.0});
        mik::Vec3 const thumb = mik::Rotate(on * anatomy * mik::Conjugate(anatomyInGrip), {0.0, 0.0, 1.0});
        CHECK(std::fabs(std::fabs(mik::Dot(thumb, axis)) - 1.0) < 1e-9);
    }
    // The mix: its ends exactly, the place straight between, the turn the short way.
    hh::Pose const a{{0.0, 0.0, 0.0}, mik::Quat{}};
    hh::Pose const b{{10.0, -4.0, 2.0}, AxisAngle({0.0, 0.0, 1.0}, 80.0)};
    hh::Pose const m0 = hh::Mix(a, b, 0.0), m1 = hh::Mix(a, b, 1.0), mh = hh::Mix(a, b, 0.5);
    CHECK(NearV(m0.wrist, a.wrist, 1e-12) && mik::AngleBetween(m0.rotation, a.rotation) < 1e-9);
    CHECK(NearV(m1.wrist, b.wrist, 1e-12) && mik::AngleBetween(m1.rotation, b.rotation) < 1e-9);
    CHECK(NearV(mh.wrist, {5.0, -2.0, 1.0}, 1e-9) && Near(mik::AngleBetween(mh.rotation, a.rotation) * 180.0 / 3.14159265358979323846, 40.0, 1e-6));
    CHECK(NearV(hh::Mix(a, b, 7.0).wrist, b.wrist, 1e-12) && NearV(hh::Mix(a, b, -1.0).wrist, a.wrist, 1e-12));
    // The ease: 0 to 1 in inS, monotone, never a step above 1.5 x dt / inS of the way (a 14 cm gap at the grab's reach, 90 Hz, 0.25
    // s: at most 0.93 cm a tick); held still at 1; back in outS; a reversal half way goes back from where it is.
    hh::Blend blend;
    hh::BlendSettings const s;
    double const dt = 1.0 / 90.0;
    double prev = 0.0, worstStep = 0.0, t = 0.0;
    while (blend.Weight() < 1.0 && t < 2.0) {
        double const w = blend.Step(dt, true, s);
        CHECK(w >= prev);
        worstStep = std::max(worstStep, w - prev);
        prev = w;
        t += dt;
    }
    CHECK(Near(t, s.inS, dt + 1e-9) && worstStep <= 1.5 * dt / s.inS + 1e-9);
    CHECK(blend.Step(dt, true, s) == 1.0);
    for (int i = 0; i < 12; ++i) blend.Step(dt, false, s);  // half way back
    double const half = blend.Weight();
    CHECK(half > 0.3 && half < 0.8);
    double const again = blend.Step(dt, true, s);
    CHECK(again > half && again - half <= 1.5 * dt / s.inS + 1e-9);  // turned round where it was: no jump
    t = 0.0;
    while (blend.Weight() > 0.0 && t < 2.0) {
        blend.Step(dt, false, s);
        t += dt;
    }
    CHECK(blend.Weight() == 0.0 && t <= s.outS + dt + 1e-9);
    hh::Blend snap;
    CHECK(snap.Step(dt, true, hh::BlendSettings{0.0, 0.0}) == 1.0 && snap.Step(dt, false, hh::BlendSettings{0.0, 0.0}) == 0.0);
}

} // namespace

int RunGunGripsTests() {
    gFailures = 0;
    Frames();
    GrabAndSwing();
    TwoHandsAndLimits();
    SlewAndGrace();
    SeatPlacement();
    WalkUpAndAdopt();
    OrbitingPivot();
    LeaveRules();
    HoldView();
    HandBackRules();
    BodyRules();
    ShutDownHandBackRules();
    UseRules();
    KeepRules();
    HandleHoldRules();
    std::printf("gun grips: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
