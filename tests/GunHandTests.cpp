// SPDX-License-Identifier: MIT
// Offline tests for the gun in either hand (research/89): the controllers in role order (core/vr/Handedness: the hands swapped,
// the sticks kept), the rules that decide which hand holds the gun (core/vr/GunHand), and the hands mirrored in the gun's plane
// (core/ik/HandMirror, ported with its tests from the left-hand-mode branch's research/61): a right hand's mirror image is a LEFT
// hand whose finger bases land where the reflected right hand's do, for a left hand whose bone axes are authored any way.

#include "core/ik/HandFrame.hpp"
#include "core/ik/HandMirror.hpp"
#include "core/vr/GunHand.hpp"
#include "core/vr/Handedness.hpp"

#include <cmath>
#include <cstdio>
#include <string_view>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/GunHandTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace hd = mevr::vr::handedness;
namespace gh = mevr::vr::gun_hand;
namespace hm = mevr::ik::hand_mirror;
using mevr::ik::Quat;
using mevr::ik::Transform;
using mevr::ik::Vec3;

bool Near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}
bool Near(Vec3 a, Vec3 b, double tolerance) {
    return Near(a.x, b.x, tolerance) && Near(a.y, b.y, tolerance) && Near(a.z, b.z, tolerance);
}

Quat AxisAngle(Vec3 axis, double degrees) {
    Vec3 const a = mevr::ik::Normalize(axis);
    double const h = degrees * 3.14159265358979323846 / 360.0;
    double const s = std::sin(h);
    return {a.x * s, a.y * s, a.z * s, std::cos(h)};
}

void Roles() {
    mevr::vr::controllers::State s;
    s.left.trigger = 0.25f;
    s.left.primary = true;
    s.left.squeeze = 0.9f;
    s.left.stickX = -0.5f;
    s.left.stickY = 0.8f;
    s.left.stickClick = true;
    s.left.menu = true;
    s.right.trigger = 0.75f;
    s.right.stickX = 0.3f;
    s.right.grip.position = {0.3f, 1.2f, -0.4f};
    s.active = true;
    s.sequence = 7;
    // The gun in the right hand: the sample as it is, never flagged.
    auto const same = hd::ToRoles(s, false);
    CHECK(!same.gunInLeft && same.left.trigger == 0.25f && same.right.trigger == 0.75f && same.left.primary && same.sequence == 7);
    // In the left: the hands swapped (the gun hand's trigger, grip, buttons and pose are the left controller's)...
    auto const roles = hd::ToRoles(s, true);
    CHECK(roles.gunInLeft && roles.active && roles.sequence == 7);
    CHECK(roles.right.trigger == 0.25f && roles.right.primary && roles.right.squeeze == 0.9f && roles.left.trigger == 0.75f);
    CHECK(roles.left.grip.position.x == 0.3f);
    // ...the sticks and the menu button where they are: the left stick still walks, the right one still turns.
    CHECK(roles.left.stickX == -0.5f && roles.left.stickY == 0.8f && roles.left.stickClick && roles.left.menu);
    CHECK(roles.right.stickX == 0.3f && !roles.right.stickClick && !roles.right.menu);
    // Physical undoes it.
    auto const back = hd::Physical(roles);
    CHECK(!back.gunInLeft && back.left.trigger == 0.25f && back.right.trigger == 0.75f && back.left.stickX == -0.5f &&
          back.right.stickX == 0.3f && back.left.menu && back.right.grip.position.x == 0.3f);
    CHECK(hd::Physical(same).left.trigger == 0.25f);
    // Sides and roles.
    CHECK(hd::BodyOfRole(hd::kRight, false) == hd::kRight && hd::BodyOfRole(hd::kRight, true) == hd::kLeft);
    CHECK(hd::BodyOfRole(hd::kLeft, true) == hd::kRight && hd::RoleOfBody(hd::kLeft, true) == hd::kRight);
    CHECK(hd::RoleOfBody(hd::kLeft, false) == hd::kLeft);
    XrVector3f const offset{-0.03f, 0.06f, 0.05f};
    CHECK(hd::OtherHandOffset(offset, false).x == -0.03f && hd::OtherHandOffset(offset, true).x == 0.03f &&
          hd::OtherHandOffset(offset, true).y == 0.06f);
    // The host's copy of the wish: fresh for kWishFreshMs, then dropped; the vibrations follow what was published.
    hd::SetWish(true, 1000);
    CHECK(hd::Wanted(1000) && hd::Wanted(1000 + hd::kWishFreshMs) && !hd::Wanted(1001 + hd::kWishFreshMs));
    hd::SetWish(false, 5000);
    CHECK(!hd::Wanted(5000));
    hd::NotePublished(true);
    CHECK(hd::Published() && hd::PhysicalOfRole(1) == 0 && hd::PhysicalOfRole(0) == 1);
    hd::NotePublished(false);
    CHECK(!hd::Published() && hd::PhysicalOfRole(1) == 1);
}

// One tick of the machine with the given input changes.
struct Run {
    gh::Machine machine;
    gh::Settings settings;
    gh::Input in;
    Run() {
        in.eligible = true;
        in.deltaSeconds = 0.011;
    }
    gh::Step Tick() {
        gh::Step const step = machine.Update(in, settings);
        in.published = step.gunInLeft;  // the host publishes what was asked by the next tick
        return step;
    }
};

void Rules() {
    // The free hand draws: a new squeeze at a holster, still there and unclaimed one tick later.
    {
        Run r;
        r.Tick();
        r.in.freeGripDown = true;
        r.in.freeSlot = 2;
        gh::Step first = r.Tick();
        CHECK(first.event == gh::Event::None && !first.gunInLeft);  // waiting a tick for another feature's claim
        gh::Step drew = r.Tick();
        CHECK(drew.event == gh::Event::Draw && drew.gunInLeft && drew.slot == 2 && r.machine.DrawWaiting());
        // The host's next sample: the drawing hand is the gun hand, its grip down.
        r.in.gunGripDown = true;
        r.in.freeGripDown = false;
        r.in.freeSlot = -1;
        for (int i = 0; i < 10; ++i) {
            CHECK(r.Tick().gunInLeft);
        }
        r.in.weaponOut = true;
        CHECK(r.Tick().gunInLeft && !r.machine.DrawWaiting());
        // Holstered: back to the right after revertS.
        r.in.weaponOut = false;
        r.in.gunGripDown = false;
        gh::Step step;
        int ticks = 0;
        for (; ticks < 100 && step.event != gh::Event::Back; ++ticks) {
            step = r.Tick();
        }
        CHECK(step.event == gh::Event::Back && !step.gunInLeft);
        CHECK(ticks * 0.011 >= r.settings.revertS - 0.02 && ticks * 0.011 <= r.settings.revertS + 0.03);
    }
    // Claimed (the grenade, the radio): no draw.
    {
        Run r;
        r.Tick();
        r.in.freeGripDown = true;
        r.in.freeSlot = 1;
        r.Tick();
        r.in.freeClaimed = true;
        CHECK(r.Tick().event == gh::Event::None);
        CHECK(!r.Tick().gunInLeft);
    }
    // A squeeze that left the slot before the claim's tick: no draw. One held since the start isn't new.
    {
        Run r;
        r.Tick();
        r.in.freeGripDown = true;
        r.in.freeSlot = 1;
        r.Tick();
        r.in.freeSlot = -1;
        CHECK(r.Tick().event == gh::Event::None);
        Run held;
        held.in.freeGripDown = true;
        held.in.freeSlot = 1;
        held.Tick();
        CHECK(held.Tick().event == gh::Event::None && !held.machine.GunInLeft());
    }
    // A draw with a weapon already out is the holsters' (a switch in the gun hand): not the free hand's.
    {
        Run r;
        r.in.weaponOut = true;
        r.Tick();
        r.in.freeGripDown = true;
        r.in.freeSlot = 1;
        r.Tick();
        CHECK(r.Tick().event == gh::Event::None);
    }
    // The pass: both hands on the gun, the gun hand lets go: the other keeps it. Both ways.
    {
        Run r;
        r.in.weaponOut = true;
        r.in.gunGripDown = true;
        r.Tick();
        r.in.supportHeld = true;
        r.in.freeGripDown = true;
        r.Tick();
        r.in.gunGripDown = false;
        gh::Step passed = r.Tick();
        CHECK(passed.event == gh::Event::Pass && passed.gunInLeft);
        // The host's next sample: the hand that held on is the gun hand, the other free.
        r.in.gunGripDown = true;
        r.in.freeGripDown = false;
        r.in.supportHeld = false;
        CHECK(r.Tick().gunInLeft && r.Tick().gunInLeft);
        // And back to the right the same way.
        r.in.supportHeld = true;
        r.in.freeGripDown = true;
        r.Tick();
        r.in.gunGripDown = false;
        gh::Step again = r.Tick();
        CHECK(again.event == gh::Event::Pass && !again.gunInLeft);
    }
    // Let go without the other hand on the gun: no pass (the holsters put it back).
    {
        Run r;
        r.in.weaponOut = true;
        r.in.gunGripDown = true;
        r.in.freeGripDown = true;
        r.Tick();
        r.in.gunGripDown = false;
        CHECK(r.Tick().event == gh::Event::None);
    }
    // Nothing happens until the host has published the last change.
    {
        Run r;
        r.in.weaponOut = true;
        r.in.gunGripDown = true;
        r.in.supportHeld = true;
        r.in.freeGripDown = true;
        r.Tick();
        r.in.gunGripDown = false;
        CHECK(r.Tick().event == gh::Event::Pass);
        r.in.published = false;  // the host still has the old order
        r.in.gunGripDown = true;
        r.machine.Update(r.in, r.settings);
        r.in.gunGripDown = false;
        gh::Step const step = r.machine.Update(r.in, r.settings);
        CHECK(step.event == gh::Event::None && step.gunInLeft);
    }
    // A draw that brings no weapon: let go before it came out, or too long.
    {
        Run r;
        r.Tick();
        r.in.freeGripDown = true;
        r.in.freeSlot = 0;
        r.Tick();
        CHECK(r.Tick().event == gh::Event::Draw);
        r.in.freeGripDown = false;
        r.in.freeSlot = -1;
        r.in.gunGripDown = true;
        for (int i = 0; i < 15; ++i) {
            r.Tick();
        }
        r.in.gunGripDown = false;
        gh::Step step;
        for (int i = 0; i < 5 && step.event == gh::Event::None; ++i) {
            step = r.Tick();
        }
        CHECK(step.event == gh::Event::DrawNothing && !step.gunInLeft);
        Run held;
        held.Tick();
        held.in.freeGripDown = true;
        held.in.freeSlot = 0;
        held.Tick();
        CHECK(held.Tick().event == gh::Event::Draw);
        held.in.gunGripDown = true;
        gh::Step timed;
        int ticks = 0;
        for (; ticks < 300 && timed.event == gh::Event::None; ++ticks) {
            timed = held.Tick();
        }
        CHECK(timed.event == gh::Event::DrawNothing && ticks * 0.011 >= held.settings.drawWaitS - 0.02);
    }
    // Off, or not eligible: no draws; the gun away still goes back to the right.
    {
        Run r;
        r.settings.on = false;
        r.Tick();
        r.in.freeGripDown = true;
        r.in.freeSlot = 1;
        r.Tick();
        CHECK(r.Tick().event == gh::Event::None);
        Run away;
        away.in.weaponOut = true;
        away.in.gunGripDown = true;
        away.in.supportHeld = true;
        away.in.freeGripDown = true;
        away.Tick();
        away.in.gunGripDown = false;
        CHECK(away.Tick().event == gh::Event::Pass);
        away.in.eligible = false;  // a conversation: the game put the weapon away
        away.in.weaponOut = false;
        gh::Step step;
        for (int i = 0; i < 60 && step.event == gh::Event::None; ++i) {
            step = away.Tick();
        }
        CHECK(step.event == gh::Event::Back && !step.gunInLeft);
    }
    CHECK(std::string_view(gh::EventName(gh::Event::Pass)) == "pass");
}

// ---- The hands mirrored (core/ik/HandMirror; the left-hand-mode branch's tests) -----------------------------------------------

struct Bases {
    Vec3 middle, index, pinky;
};

Bases Local(Bases const& world, Vec3 wrist, Quat rotation) {
    Quat const back = mevr::ik::Conjugate(rotation);
    return {mevr::ik::Rotate(back, world.middle - wrist), mevr::ik::Rotate(back, world.index - wrist),
        mevr::ik::Rotate(back, world.pinky - wrist)};
}

void MirrorCase(Quat rightBone, Quat leftBone, hm::Plane const& plane, Quat pose, Vec3 wrist) {
    // The rest pose: a right hand at the origin, its left counterpart the reflection in the body's plane (y = 0), each bone
    // authored with its own rotation (a mirrored rig flips some local axis; any rotation must do).
    Bases const right{{9.0, 1.0, -0.5}, {8.5, 3.0, 0.5}, {7.5, -2.0, -0.5}};
    hm::Plane const body{{0.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
    Bases const left{hm::ReflectPoint(body, right.middle), hm::ReflectPoint(body, right.index), hm::ReflectPoint(body, right.pinky)};
    Bases const rightLocal = Local(right, {}, rightBone);
    Bases const leftLocal = Local(left, {}, leftBone);
    auto const aR = mevr::ik::AnatomyInHand(rightLocal.middle, rightLocal.index, rightLocal.pinky);
    auto const aL = mevr::ik::AnatomyInHand(leftLocal.middle, leftLocal.index, leftLocal.pinky);
    CHECK(aR && aL);
    if (!aR || !aL) {
        return;
    }
    // The right hand posed anywhere; mirrored in the gun's plane, the left hand's finger bases land on the reflections of the
    // right hand's.
    Transform rightHand{mevr::ik::Normalize(pose * rightBone), wrist, 1.0};
    Transform const leftHand = hm::MirrorHand(plane, rightHand, *aR, *aL);
    for (int i = 0; i < 3; ++i) {
        Vec3 const r = i == 0 ? rightLocal.middle : i == 1 ? rightLocal.index : rightLocal.pinky;
        Vec3 const l = i == 0 ? leftLocal.middle : i == 1 ? leftLocal.index : leftLocal.pinky;
        Vec3 const want = hm::ReflectPoint(plane, mevr::ik::Apply(rightHand, r));
        Vec3 const got = mevr::ik::Apply(leftHand, l);
        CHECK(Near(got, want, 1e-6));
    }
    CHECK(Near(mevr::ik::Norm(leftHand.rotation), 1.0, 1e-9));
    // Something worn on the right hand carried onto the mirrored left hand: its place mirrored, its X and Y axes reflected.
    Transform const worn{mevr::ik::Normalize(AxisAngle({0.4, -0.2, 0.9}, 71.0) * rightHand.rotation),
        mevr::ik::Apply(rightHand, {-6.0, 2.5, 4.0}), 1.0};
    Transform const carried = hm::MirrorOntoOtherHand(worn, rightHand, *aR, leftHand, *aL);
    CHECK(Near(carried.translation, hm::ReflectPoint(plane, worn.translation), 1e-6));
    CHECK(Near(mevr::ik::Rotate(carried.rotation, {1.0, 0.0, 0.0}),
        hm::ReflectDirection(plane, mevr::ik::Rotate(worn.rotation, {1.0, 0.0, 0.0})), 1e-6));
    CHECK(Near(mevr::ik::Rotate(carried.rotation, {0.0, 1.0, 0.0}),
        hm::ReflectDirection(plane, mevr::ik::Rotate(worn.rotation, {0.0, 1.0, 0.0})), 1e-6));
    // Mirrored back: the right hand again.
    Transform const back = hm::MirrorHand(plane, leftHand, *aL, *aR);
    CHECK(Near(back.translation, rightHand.translation, 1e-9));
    CHECK(mevr::ik::AngleBetween(back.rotation, rightHand.rotation) < 1e-6);
}

void Mirror() {
    hm::Plane const y0{{0.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
    CHECK(Near(hm::ReflectPoint(y0, {1.0, 2.0, 3.0}), {1.0, -2.0, 3.0}, 1e-12));
    hm::Plane const shifted{{0.0, 5.0, 0.0}, {0.0, 1.0, 0.0}};
    CHECK(Near(hm::ReflectPoint(shifted, {1.0, 2.0, 3.0}), {1.0, 8.0, 3.0}, 1e-12));
    CHECK(Near(hm::ReflectDirection(shifted, {1.0, 2.0, 3.0}), {1.0, -2.0, 3.0}, 1e-12));
    // The gun's plane: barrel X, top Z, the muzzle 20 ahead in the hand's axes; the hand turned and moved.
    {
        Transform hand{AxisAngle({0.0, 0.0, 1.0}, 90.0), {10.0, 0.0, 0.0}, 1.0};
        auto const plane = hm::GunPlane(hand, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, {20.0, 0.0, 2.0});
        CHECK(plane.has_value());
        if (plane) {
            CHECK(Near(std::abs(plane->normal.x), 1.0, 1e-9) && Near(plane->normal.y, 0.0, 1e-9));
            CHECK(Near(plane->point, {10.0, 20.0, 2.0}, 1e-9));
            CHECK(Near(hm::ReflectPoint(*plane, {12.0, 3.0, 1.0}), {8.0, 3.0, 1.0}, 1e-9));
        }
        CHECK(!hm::GunPlane(hand, {1.0, 0.0, 0.0}, {2.0, 0.0, 0.01}, {}).has_value());  // up along the barrel
        CHECK(!hm::GunPlane(hand, {}, {0.0, 0.0, 1.0}, {}).has_value());
        hand.scale = 1.5;
        auto const scaled = hm::GunPlane(hand, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, {20.0, 0.0, 2.0});
        CHECK(scaled && Near(scaled->point, {10.0, 30.0, 3.0}, 1e-9));
    }
    hm::Plane const tilted{{3.0, -4.0, 12.0}, mevr::ik::Normalize(Vec3{0.2, 0.9, -0.3})};
    Quat const rightBone = AxisAngle({0.3, -0.5, 0.8}, 37.0);
    MirrorCase(rightBone, AxisAngle({1.0, 0.0, 0.0}, 180.0) * rightBone, y0, Quat{}, {});
    MirrorCase(rightBone, AxisAngle({0.1, 0.7, 0.2}, 123.0), tilted, AxisAngle({0.0, 0.0, 1.0}, 60.0), {40.0, 25.0, 130.0});
    MirrorCase(Quat{}, AxisAngle({0.0, 1.0, 0.0}, -75.0), tilted, AxisAngle({1.0, 1.0, 0.0}, -140.0), {-5.0, 2.0, 7.0});
}

} // namespace

int RunGunHandTests() {
    gFailures = 0;
    Roles();
    Rules();
    Mirror();
    std::printf("gun hand tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
