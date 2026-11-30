// SPDX-License-Identifier: MIT
// Offline tests for hand contact with other characters (core/ik/HandContact, research/73): which bones become which body parts,
// the capsules they make, and the hand pushed out of them, sliding, without popping through a capsule it was pushed past.

#include "core/ik/HandContact.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/HandContactTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace ik = mevr::ik;
namespace hc = mevr::ik::hand_contact;

bool Near(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}

bool Near(ik::Vec3 a, ik::Vec3 b, double eps = 1e-6) {
    return Near(a.x, b.x, eps) && Near(a.y, b.y, eps) && Near(a.z, b.z, eps);
}

int CountOf(std::vector<hc::BonePart> const& parts, hc::Part part) {
    int n = 0;
    for (hc::BonePart const& p : parts) {
        n += p.part == part ? 1 : 0;
    }
    return n;
}

void Classify() {
    CHECK(hc::Classify("LowerBack") == hc::Part::Spine);
    CHECK(hc::Classify("Chest2") == hc::Part::Spine);
    CHECK(hc::Classify("Pelvis") == hc::Part::Spine);
    CHECK(hc::Classify("Neck") == hc::Part::Neck);
    CHECK(hc::Classify("Head") == hc::Part::Head);
    CHECK(hc::Classify("LeftCollar") == hc::Part::Collar);
    CHECK(hc::Classify("LeftShoulder") == hc::Part::UpperArm);
    CHECK(hc::Classify("RightElbow") == hc::Part::Forearm);
    CHECK(hc::Classify("RightWrist") == hc::Part::Hand);
    CHECK(hc::Classify("LeftHip") == hc::Part::Thigh);
    CHECK(hc::Classify("LeftKnee") == hc::Part::Shin);
    CHECK(hc::Classify("LeftAnkle") == hc::Part::Foot);
    // Other rigs' names.
    CHECK(hc::Classify("mixamorig:LeftForeArm") == hc::Part::Forearm);
    CHECK(hc::Classify("mixamorig:LeftArm") == hc::Part::UpperArm);
    CHECK(hc::Classify("mixamorig:LeftUpLeg") == hc::Part::Thigh);
    CHECK(hc::Classify("Bip01_R_Hand") == hc::Part::Hand);
    CHECK(hc::Classify("clavicle_l") == hc::Part::Collar);
    // Never colliders.
    CHECK(hc::Classify("RightIndexFinger1") == hc::Part::None);
    CHECK(hc::Classify("LeftToe") == hc::Part::None);
    CHECK(hc::Classify("Eye_Left") == hc::Part::None);
    CHECK(hc::Classify("Prop01") == hc::Part::None);
    CHECK(hc::Classify("LHIK") == hc::Part::None);
    CHECK(hc::Classify("RightElbow-Swivel") == hc::Part::None);
    CHECK(hc::Classify("Camera") == hc::Part::None);
    CHECK(hc::Classify("God") == hc::Part::None);
    CHECK(hc::Classify("Root") == hc::Part::None);
    CHECK(hc::Classify("LeftShoulderTwist") == hc::Part::None);
}

// ME1's human skeleton (research/le2-vrik.md: ME2's is the same), one side of it.
struct Rig {
    std::vector<std::string> names;
    std::vector<int> parents;
    int Add(std::string name, int parent) {
        names.push_back(std::move(name));
        parents.push_back(parent);
        return static_cast<int>(names.size()) - 1;
    }
};

Rig Me1Rig(bool twist) {
    Rig r;
    int const god = r.Add("God", -1);
    int const root = r.Add("Root", god);
    r.Add("Camera", god);
    int const back = r.Add("LowerBack", root);
    int const chest = r.Add("Chest", back);
    int const chest1 = r.Add("Chest1", chest);
    int const chest2 = r.Add("Chest2", chest1);
    int const neck = r.Add("Neck", chest2);
    int const head = r.Add("Head", neck);
    r.Add("Eye_Left", head);
    int const collar = r.Add("LeftCollar", chest2);
    int const shoulder = r.Add("LeftShoulder", collar);
    int const elbowParent = twist ? r.Add("LeftShoulderTwist", shoulder) : shoulder;
    int const elbow = r.Add("LeftElbow", elbowParent);
    int const wrist = r.Add("LeftWrist", elbow);
    r.Add("LeftIndexFinger1", wrist);
    r.Add("Prop02", wrist);
    int const pelvis = r.Add("Pelvis", root);
    int const hip = r.Add("LeftHip", pelvis);
    int const knee = r.Add("LeftKnee", hip);
    int const ankle = r.Add("LeftAnkle", knee);
    r.Add("LeftToe", ankle);
    return r;
}

void Parts() {
    Rig const rig = Me1Rig(false);
    std::vector<hc::BonePart> const parts = hc::PartsFor(rig.names, rig.parents);
    CHECK(CountOf(parts, hc::Part::Spine) == 4);  // LowerBack-Chest, Chest-Chest1, Chest1-Chest2, Chest2-Neck
    CHECK(CountOf(parts, hc::Part::Neck) == 1);
    CHECK(CountOf(parts, hc::Part::Head) == 1);
    CHECK(CountOf(parts, hc::Part::Collar) == 1);
    CHECK(CountOf(parts, hc::Part::UpperArm) == 1);
    CHECK(CountOf(parts, hc::Part::Forearm) == 1);
    CHECK(CountOf(parts, hc::Part::Hand) == 1);
    CHECK(CountOf(parts, hc::Part::Thigh) == 1);
    CHECK(CountOf(parts, hc::Part::Shin) == 1);
    CHECK(parts.size() == 12);

    // A twist bone between the shoulder and the elbow is passed over: the upper arm still runs shoulder to elbow.
    Rig const twisted = Me1Rig(true);
    std::vector<hc::BonePart> const withTwist = hc::PartsFor(twisted.names, twisted.parents);
    CHECK(CountOf(withTwist, hc::Part::UpperArm) == 1);
    for (hc::BonePart const& p : withTwist) {
        if (p.part == hc::Part::UpperArm) {
            CHECK(twisted.names[static_cast<std::size_t>(p.from)] == "LeftShoulder");
            CHECK(twisted.names[static_cast<std::size_t>(p.to)] == "LeftElbow");
        }
    }
}

void Capsules() {
    std::array<ik::Vec3, 2> const at{ik::Vec3{0.0, 0.0, 0.0}, ik::Vec3{0.0, 0.0, 10.0}};
    // The skull above the head bone: from the head bone on along the neck's direction.
    std::optional<hc::Capsule> const head = hc::CapsuleOf({hc::Part::Head, 0, 1, 0.12}, at, 100.0);
    CHECK(head.has_value());
    if (head) {
        CHECK(Near(head->a, {0.0, 0.0, 10.0}));
        CHECK(Near(head->b, {0.0, 0.0, 22.0}));
        CHECK(Near(head->radius, 10.0));
    }
    std::optional<hc::Capsule> const neck = hc::CapsuleOf({hc::Part::Neck, 0, 1}, at, 100.0);
    CHECK(neck.has_value() && Near(neck->a, at[0]) && Near(neck->b, at[1]) && Near(neck->radius, 6.0));
    // Implausible segments are dropped.
    std::array<ik::Vec3, 2> const same{ik::Vec3{1.0, 1.0, 1.0}, ik::Vec3{1.0, 1.0, 1.2}};
    CHECK(!hc::CapsuleOf({hc::Part::Spine, 0, 1}, same, 100.0).has_value());
    std::array<ik::Vec3, 2> const far{ik::Vec3{0.0, 0.0, 0.0}, ik::Vec3{0.0, 0.0, 500.0}};
    CHECK(!hc::CapsuleOf({hc::Part::Spine, 0, 1}, far, 100.0).has_value());
    CHECK(!hc::CapsuleOf({hc::Part::Spine, 0, 5}, at, 100.0).has_value());
}

void Push() {
    std::vector<hc::Capsule> const body{{{0.0, 0.0, 0.0}, {0.0, 0.0, 100.0}, 13.0, hc::Part::Spine}};
    // Outside: untouched.
    hc::Result const free = hc::PushOut({30.0, 0.0, 50.0}, 5.0, body);
    CHECK(!free.touching && Near(free.point, {30.0, 0.0, 50.0}) && Near(free.depth, 0.0));
    // Inside: out to the surface along the line from the axis, the depth measured at the controller's point.
    hc::Result const in = hc::PushOut({10.0, 0.0, 50.0}, 5.0, body);
    CHECK(in.touching && Near(in.point, {18.0, 0.0, 50.0}) && Near(in.depth, 8.0) && in.capsule == 0);
    CHECK(Near(in.normal, {1.0, 0.0, 0.0}));
    // Sliding: a hand moved along the body stays on its surface.
    hc::Result const slid = hc::PushOut({10.0, 0.0, 70.0}, 5.0, body, in.point);
    CHECK(Near(slid.point, {18.0, 0.0, 70.0}));
    // Past the axis: kept on the side it came from (else it popped through to the far side).
    hc::Result const past = hc::PushOut({-3.0, 0.0, 50.0}, 5.0, body, in.point);
    CHECK(Near(past.point, {18.0, 0.0, 50.0}));
    hc::Result const fresh = hc::PushOut({-3.0, 0.0, 50.0}, 5.0, body);
    CHECK(Near(fresh.point, {-18.0, 0.0, 50.0}));
    // On the axis with no history: out somewhere, at the surface.
    hc::Result const onAxis = hc::PushOut({0.0, 0.0, 50.0}, 5.0, body);
    CHECK(onAxis.touching && Near(ik::Length(onAxis.point - ik::Vec3{0.0, 0.0, 50.0}), 18.0));
    // Two capsules that overlap (an arm against the chest): out of both.
    std::vector<hc::Capsule> const two{{{0.0, 0.0, 0.0}, {0.0, 0.0, 100.0}, 13.0, hc::Part::Spine},
                                       {{15.0, 0.0, 0.0}, {15.0, 0.0, 100.0}, 6.0, hc::Part::UpperArm}};
    hc::Result const both = hc::PushOut({12.0, 3.0, 50.0}, 5.0, two);
    CHECK(both.touching);
    for (hc::Capsule const& c : two) {
        double const d = ik::Length(both.point - hc::ClosestOnSegment(both.point, c.a, c.b));
        CHECK(d >= c.radius + 5.0 - 1e-3);
    }
    // Not finite: untouched.
    hc::Result const bad = hc::PushOut({std::nan(""), 0.0, 0.0}, 5.0, body);
    CHECK(!bad.touching);
}

void Segments() {
    // Crossing: the closest points are where the lines pass.
    hc::SegmentPair const cross = hc::ClosestBetweenSegments({0.0, 0.0, 0.0}, {10.0, 0.0, 0.0}, {5.0, -5.0, 3.0}, {5.0, 5.0, 3.0});
    CHECK(Near(cross.onP, {5.0, 0.0, 0.0}) && Near(cross.onQ, {5.0, 0.0, 3.0}) && Near(cross.s, 0.5) && Near(cross.t, 0.5));
    // Parallel: some pair at their distance apart.
    hc::SegmentPair const parallel = hc::ClosestBetweenSegments({0.0, 0.0, 0.0}, {10.0, 0.0, 0.0}, {2.0, 4.0, 0.0}, {8.0, 4.0, 0.0});
    CHECK(Near(ik::Length(parallel.onP - parallel.onQ), 4.0));
    // In line, apart: the near ends.
    hc::SegmentPair const ends = hc::ClosestBetweenSegments({0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {5.0, 0.0, 0.0}, {6.0, 0.0, 0.0});
    CHECK(Near(ends.onP, {1.0, 0.0, 0.0}) && Near(ends.onQ, {5.0, 0.0, 0.0}));
    // A point segment.
    hc::SegmentPair const point = hc::ClosestBetweenSegments({3.0, 3.0, 0.0}, {3.0, 3.0, 0.0}, {0.0, 0.0, 0.0}, {10.0, 0.0, 0.0});
    CHECK(Near(point.onQ, {3.0, 0.0, 0.0}));
}

// The gun in the hand (research/73 section 5): the palm and the gun moved together out of people and walls.
void GunPush() {
    std::vector<hc::Capsule> const body{{{0.0, 0.0, 0.0}, {0.0, 0.0, 100.0}, 13.0, hc::Part::Spine}};
    std::vector<hc::Wall> const noWalls;
    ik::Vec3 const palmOut{60.0, 0.0, 50.0};
    // The muzzle poked into a body, the hand outside it: the gun (and the hand) back out until the muzzle is at the surface.
    hc::Gun const poke{{40.0, 0.0, 55.0}, {8.0, 0.0, 55.0}, 2.5};
    hc::HeldResult const poked = hc::PushOutHeld(palmOut, 5.0, poke, body, noWalls);
    CHECK(poked.touching && poked.byGun && poked.capsule == 0 && poked.wall == -1);
    CHECK(Near(poked.delta, {7.5, 0.0, 0.0}) && Near(poked.depth, 7.5));
    CHECK(Near(poked.placed.gun->b, {15.5, 0.0, 55.0}) && Near(poked.normal, {1.0, 0.0, 0.0}));
    // A barrel across someone's body: out to the side it is on.
    hc::Gun const across{{-30.0, 10.0, 50.0}, {30.0, 10.0, 50.0}, 2.5};
    hc::HeldResult const swept = hc::PushOutHeld({-40.0, 10.0, 45.0}, 5.0, across, body, noWalls);
    CHECK(swept.touching && Near(swept.delta, {0.0, 5.5, 0.0}));
    // Past the axis: kept on the side it came from.
    hc::Gun const past{{-30.0, -3.0, 50.0}, {30.0, -3.0, 50.0}, 2.5};
    hc::Held before{{-40.0, 20.0, 45.0}, hc::Gun{{-30.0, 20.0, 50.0}, {30.0, 20.0, 50.0}, 2.5}};
    hc::HeldResult const kept = hc::PushOutHeld({-40.0, -3.0, 45.0}, 5.0, past, body, noWalls, before);
    CHECK(kept.touching && Near(kept.placed.gun->a.y, 15.5, 1e-6));
    hc::HeldResult const popped = hc::PushOutHeld({-40.0, -3.0, 45.0}, 5.0, past, body, noWalls);
    CHECK(popped.touching && Near(popped.placed.gun->a.y, -15.5, 1e-6));
    // Clear of everything: untouched.
    hc::Gun const clear{{40.0, 0.0, 55.0}, {20.0, 0.0, 55.0}, 2.5};
    hc::HeldResult const free = hc::PushOutHeld(palmOut, 5.0, clear, body, noWalls);
    CHECK(!free.touching && Near(free.delta, {0.0, 0.0, 0.0}) && Near(free.depth, 0.0));

    // A wall the gun's own trace met three quarters along it, head on: back until the muzzle's end is at the wall.
    std::vector<hc::Capsule> const nobody;
    std::vector<hc::Wall> const wall{{{50.0, 0.0, 0.0}, {-1.0, 0.0, 0.0}, false, 0.75}};
    hc::Gun const into{{20.0, 0.0, 0.0}, {60.0, 0.0, 0.0}, 2.5};
    hc::HeldResult const stopped = hc::PushOutHeld({15.0, 0.0, -5.0}, 5.0, into, nobody, wall);
    CHECK(stopped.touching && stopped.byGun && stopped.wall == 0 && Near(stopped.delta, {-12.5, 0.0, 0.0}));
    CHECK(Near(stopped.normal, {-1.0, 0.0, 0.0}));
    // A table top (z = 0, facing up) the gun points down into from halfway along it: the gun comes up as far as its muzzle went
    // in; the palm, which the trace didn't show beyond the surface, never counts (it would have lifted the hand twice as far).
    std::vector<hc::Wall> const table{{{15.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, false, 0.5}};
    hc::Gun const down{{0.0, 0.0, 5.0}, {30.0, 0.0, -5.0}, 2.5};
    hc::HeldResult const lifted = hc::PushOutHeld({-5.0, 0.0, -10.0}, 5.0, down, nobody, table);
    CHECK(lifted.touching && Near(lifted.delta, {0.0, 0.0, 7.5}));
    // The arm's trace met a wall before the hand: the palm and all of the gun held off it.
    std::vector<hc::Wall> const armWall{{{50.0, 0.0, 0.0}, {-1.0, 0.0, 0.0}, true, 0.0}};
    hc::Gun const through{{55.0, 0.0, 3.0}, {95.0, 0.0, 3.0}, 2.5};
    hc::HeldResult const back = hc::PushOutHeld({55.0, 0.0, 0.0}, 5.0, through, nobody, armWall);
    CHECK(back.touching && Near(back.delta, {-47.5, 0.0, 0.0}));
    // Only the palm (no gun): the hand alone at the wall.
    hc::HeldResult const bare = hc::PushOutHeld({55.0, 0.0, 0.0}, 5.0, std::nullopt, nobody, armWall);
    CHECK(bare.touching && !bare.byGun && Near(bare.delta, {-10.0, 0.0, 0.0}));
    // A person and a wall at once: clear of both.
    std::vector<hc::Wall> const behind{{{20.0, 0.0, 0.0}, {-1.0, 0.0, 0.0}, false, 0.0}};
    hc::Gun const both{{-25.0, 12.0, 50.0}, {25.0, 12.0, 50.0}, 2.5};
    hc::HeldResult const clearOfBoth = hc::PushOutHeld({-30.0, 12.0, 45.0}, 5.0, both, body, behind);
    CHECK(clearOfBoth.touching);
    if (clearOfBoth.placed.gun) {
        hc::Gun const& g = *clearOfBoth.placed.gun;
        hc::SegmentPair const pair = hc::ClosestBetweenSegments(g.a, g.b, body[0].a, body[0].b);
        CHECK(ik::Length(pair.onP - pair.onQ) >= 13.0 + 2.5 - 1e-3);
        CHECK(g.b.x <= 20.0 - 2.5 + 1e-3);
    }
    // Not finite: untouched.
    hc::HeldResult const bad = hc::PushOutHeld({std::nan(""), 0.0, 0.0}, 5.0, into, nobody, wall);
    CHECK(!bad.touching);

    // The gun on a hand: the bore from beside the wrist to the muzzle, scaled with the hand.
    auto const gun = hc::GunOnHand({10.0, 0.0, 0.0}, ik::Quat{}, {1.0, 0.0, 0.0}, {30.0, 0.0, 6.0}, 1.0, 2.5, 5.0);
    CHECK(gun && Near(gun->a, {10.0, 0.0, 6.0}) && Near(gun->b, {40.0, 0.0, 6.0}) && Near(gun->radius, 2.5));
    auto const big = hc::GunOnHand({0.0, 0.0, 0.0}, ik::Quat{}, {1.0, 0.0, 0.0}, {30.0, 0.0, 6.0}, 2.0, 2.5, 5.0);
    CHECK(big && Near(big->a, {0.0, 0.0, 12.0}) && Near(big->b, {60.0, 0.0, 12.0}));
    CHECK(!hc::GunOnHand({0.0, 0.0, 0.0}, ik::Quat{}, {1.0, 0.0, 0.0}, {30.0, 0.0, 6.0}, 1.0, 2.5, 40.0));
    CHECK(!hc::GunOnHand({0.0, 0.0, 0.0}, ik::Quat{}, {0.0, 0.0, 0.0}, {30.0, 0.0, 6.0}, 1.0, 2.5, 5.0));

    // The other hand against the gun (its capsule among the people's): out of the barrel, below it.
    std::vector<hc::Capsule> const onGun{{{0.0, 0.0, 6.0}, {30.0, 0.0, 6.0}, 2.5, hc::Part::Gun}};
    hc::Result const other = hc::PushOut({15.0, 0.0, 3.0}, 4.5, onGun);
    CHECK(other.touching && Near(other.point, {15.0, 0.0, -1.0}));
    CHECK(std::string(hc::PartName(hc::Part::Gun)) == "gun" && std::string(hc::PartName(hc::Part::Wall)) == "wall");
}

void Haptics() {
    CHECK(Near(hc::PressAmplitude(0.0, 5.0), 0.0));
    CHECK(Near(hc::PressAmplitude(0.001, 5.0), 0.15, 1e-3));
    CHECK(Near(hc::PressAmplitude(10.0, 5.0), 0.6));
    CHECK(Near(hc::PressAmplitude(100.0, 5.0), 0.6));
    CHECK(hc::PressAmplitude(5.0, 5.0) > 0.15 && hc::PressAmplitude(5.0, 5.0) < 0.6);
}

// The world's shaped colliders and the pin (research/81 section 3.3): a rung is a capsule the same PushOut slides the hand along.
void World() {
    CHECK(hc::IsWorld(hc::Part::Rung) && hc::IsWorld(hc::Part::Ledge) && !hc::IsWorld(hc::Part::Hand));
    // A traced wall (research/73 section 5) is the world too; the held gun is not; a rail has no body radius (no bone starts it).
    CHECK(hc::IsWorld(hc::Part::Wall) && hc::IsWorld(hc::Part::Rail) && !hc::IsWorld(hc::Part::Gun));
    CHECK(Near(hc::RadiusMeters(hc::Part::Rail), 0.0) && !hc::WorldCapsule(hc::Part::Wall, {0.0, 0.0, 0.0}, {0.0, 0.0, 50.0}, 100.0));
    CHECK(std::string(hc::PartName(hc::Part::Rail)) == "rail");
    auto const rung = hc::WorldCapsule(hc::Part::Rung, {0.0, -22.5, 100.0}, {0.0, 22.5, 100.0}, 100.0);
    CHECK(rung && Near(rung->radius, 2.0) && rung->part == hc::Part::Rung);
    CHECK(!hc::WorldCapsule(hc::Part::Rung, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.5}, 100.0));  // under a centimetre
    CHECK(!hc::WorldCapsule(hc::Part::Spine, {0.0, 0.0, 0.0}, {0.0, 0.0, 50.0}, 100.0));
    std::vector<hc::Capsule> const capsules{*rung};
    // A hand coming at the rung from the climber's side stops on it.
    hc::Result const r = hc::PushOut({-3.0, 0.0, 100.0}, 4.5, capsules);
    CHECK(r.touching && r.point.x < -6.4 && Near(r.point.z, 100.0, 1e-6));
    // The pin: the palm on the held point, the controller anywhere.
    hc::Pin pin;
    pin.active = true;
    pin.point = {0.0, 5.0, 100.0};
    mevr::ik::Vec3 const wrist = hc::PinnedWrist({-10.0, 0.0, 80.0}, {3.0, 0.0, 0.0}, pin);
    CHECK(Near(wrist.x, -3.0) && Near(wrist.y, 5.0) && Near(wrist.z, 100.0));
    pin.weight = 0.5;
    mevr::ik::Vec3 const half = hc::PinnedWrist({-10.0, 0.0, 80.0}, {3.0, 0.0, 0.0}, pin);
    CHECK(Near(half.x, -6.5) && Near(half.z, 90.0));
    pin.active = false;
    CHECK(Near(hc::PinnedWrist({-10.0, 0.0, 80.0}, {3.0, 0.0, 0.0}, pin).x, -10.0));
}

} // namespace

// The free hand against the walls that hold the palm (research/104 section 4): a floor of plane + radius, a corner, the walls
// that are not the palm's, and what must be refused.
void WallsAlone() {
    hc::Wall table;  // a table top: the plane z = 100, out of it up
    table.point = {0.0, 0.0, 100.0};
    table.normal = {0.0, 0.0, 1.0};
    table.palm = true;
    std::vector<hc::Wall> walls{table};
    // A palm 3 cm under the top (units cm, hand radius 4.5): up to 4.5 above it.
    hc::WallsResult r = hc::PushOutOfWalls({10.0, 5.0, 97.0}, 4.5, walls);
    CHECK(r.touching && Near(r.point, {10.0, 5.0, 104.5}) && Near(r.depth, 7.5) && r.wall == 0 && Near(r.normal, {0.0, 0.0, 1.0}));
    // Already clear (6 cm above): untouched. Exactly at the radius: untouched.
    r = hc::PushOutOfWalls({0.0, 0.0, 106.0}, 4.5, walls);
    CHECK(!r.touching && Near(r.point, {0.0, 0.0, 106.0}) && r.wall == -1);
    r = hc::PushOutOfWalls({0.0, 0.0, 104.5}, 4.5, walls);
    CHECK(!r.touching);
    // A wall that is not the palm's (the gun's) is not this hand's.
    walls[0].palm = false;
    r = hc::PushOutOfWalls({0.0, 0.0, 97.0}, 4.5, walls);
    CHECK(!r.touching && Near(r.point, {0.0, 0.0, 97.0}));
    walls[0].palm = true;
    // A corner: the table and a wall at x = 50 facing -x (the hand came from -x): both leave it clear.
    hc::Wall side;
    side.point = {50.0, 0.0, 0.0};
    side.normal = {-1.0, 0.0, 0.0};
    side.palm = true;
    walls.push_back(side);
    r = hc::PushOutOfWalls({48.0, 0.0, 99.0}, 4.5, walls);
    CHECK(r.touching && r.point.z >= 104.5 - 1e-9 && r.point.x <= 45.5 + 1e-9);
    // A normal that is not a unit is used as its direction; a zero normal, a NaN point or a zero radius change nothing.
    walls.assign(1, table);
    walls[0].normal = {0.0, 0.0, 3.0};
    r = hc::PushOutOfWalls({0.0, 0.0, 99.0}, 4.5, walls);
    CHECK(r.touching && Near(r.point, {0.0, 0.0, 104.5}));
    walls[0].normal = {0.0, 0.0, 0.0};
    CHECK(!hc::PushOutOfWalls({0.0, 0.0, 99.0}, 4.5, walls).touching);
    walls[0].normal = {0.0, 0.0, 1.0};
    CHECK(!hc::PushOutOfWalls({std::nan(""), 0.0, 99.0}, 4.5, walls).touching && !hc::PushOutOfWalls({0.0, 0.0, 99.0}, 0.0, walls).touching);
    // Nothing to push out of.
    CHECK(!hc::PushOutOfWalls({0.0, 0.0, 0.0}, 4.5, {}).touching);
}

int RunHandContactTests() {
    gFailures = 0;
    Classify();
    Parts();
    Capsules();
    Push();
    Segments();
    GunPush();
    Haptics();
    World();
    WallsAlone();
    std::printf("hand contact tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
