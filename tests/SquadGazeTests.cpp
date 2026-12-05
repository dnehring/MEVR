// SPDX-License-Identifier: MIT
// Offline tests for the squad's idle looks (core/vr/SquadGaze): staggered starts, every kind of glance in a long run, nothing
// out of reach, a moving person drawing the eye, the player's held gaze returned (and not again at once), a target that leaves
// ending its glance, a member that leaves forgotten.

#include "core/vr/SquadGaze.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/SquadGazeTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace sg = mevr::vr::squad_gaze;
constexpr double kPi = 3.14159265358979323846;

double OffFacing(sg::Member const& m, sg::Vec3 const& at) {
    return std::abs(std::remainder(std::atan2(at.y - m.head.y, at.x - m.head.x) - m.facing, 2.0 * kPi)) * 180.0 / kPi;
}

// Two squadmates side by side facing +X, the player 3 m ahead facing them, a stranger off to the side.
struct Scene {
    std::vector<sg::Member> members{{1, {0.0, -0.5, 1.6}, 0.0}, {2, {0.0, 0.5, 1.6}, 0.0}};
    std::vector<sg::Candidate> people{{1, {0.0, -0.5, 1.6}, false}, {2, {0.0, 0.5, 1.6}, false}, {7, {4.0, 4.0, 1.7}, false}};
    sg::Input At(double nowS) const {
        sg::Input in;
        in.nowS = nowS;
        in.havePlayer = true;
        in.playerEyes = {3.0, 0.0, 1.7};
        in.playerGaze = {0.0, 1.0, 0.0};  // looking off to the side: not at anyone
        in.members = members;
        in.people = people;
        return in;
    }
};

void TestKindsAndReach() {
    Scene scene;
    sg::Scheduler s(42);
    sg::Settings const settings;
    int counts[4] = {};
    bool differed = false;  // the two are not in step
    sg::Kind lastKind[2] = {sg::Kind::Rest, sg::Kind::Rest};
    int changes = 0;
    for (int i = 0; i < 6000; ++i) {  // 10 minutes at 10 Hz
        double const t = i * 0.1;
        s.Update(scene.At(t), settings);
        for (int k = 0; k < 2; ++k) {
            sg::Choice const c = s.Of(scene.members[k].id);
            ++counts[static_cast<int>(c.kind)];
            if (c.kind != sg::Kind::Rest) CHECK(OffFacing(scene.members[k], c.at) <= settings.reachDeg + 1e-9);
            if (c.kind == sg::Kind::Person) CHECK(c.target != scene.members[k].id);
            if (c.kind != lastKind[k]) ++changes;
            lastKind[k] = c.kind;
        }
        if (s.Of(1).kind != s.Of(2).kind || s.Of(1).target != s.Of(2).target) differed = true;
    }
    for (int k = 0; k < 4; ++k) CHECK(counts[k] > 300);
    CHECK(differed);
    // A glance lasts seconds: 10 minutes of two people make a few hundred picks, not thousands.
    CHECK(s.Picks() > 150 && s.Picks() < 800);
    CHECK(changes > 100);
    // Nobody looks behind: the stranger moved behind them is never picked.
    scene.people[2].head = {-5.0, 0.0, 1.7};
    sg::Scheduler behind(7);
    for (int i = 0; i < 3000; ++i) {
        behind.Update(scene.At(i * 0.1), settings);
        for (sg::Member const& m : scene.members) CHECK(behind.Of(m.id).target != 7);
    }
}

void TestStagger() {
    Scene scene;
    sg::Scheduler s(3);
    s.Update(scene.At(0.0));
    CHECK(s.Of(1).kind == sg::Kind::Rest && s.Of(2).kind == sg::Kind::Rest);  // the first glance waits its stagger
    CHECK(s.Of(99).kind == sg::Kind::Rest);
}

void TestMovingDrawsTheEye() {
    Scene scene;
    sg::Settings settings;
    settings.weightPlayer = 0.0;
    settings.weightAround = 0.0;
    settings.weightRest = 0.0;
    auto const share = [&](bool moving) {
        scene.people[2].moving = moving;
        sg::Scheduler s(11);
        int stranger = 0, total = 0;
        for (int i = 0; i < 6000; ++i) {
            s.Update(scene.At(i * 0.1), settings);
            sg::Choice const c = s.Of(1);
            if (c.kind == sg::Kind::Person) {
                ++total;
                if (c.target == 7) ++stranger;
            }
        }
        return total > 0 ? static_cast<double>(stranger) / total : 0.0;
    };
    double const still = share(false);
    double const moving = share(true);
    CHECK(still > 0.2);
    // Against two people, with the repeat penalty alternating them: about 0.5 still, 0.58 moving.
    CHECK(moving > still + 0.05);
}

void TestLookBack() {
    Scene scene;
    sg::Settings settings;
    settings.weightPlayer = 0.0;  // never by chance: only when returned
    sg::Scheduler s(5);
    sg::Input in = scene.At(0.0);
    // The player looks straight at member 1's head.
    sg::Vec3 const to{scene.members[0].head.x - in.playerEyes.x, scene.members[0].head.y - in.playerEyes.y,
                      scene.members[0].head.z - in.playerEyes.z};
    double const len = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
    sg::Vec3 const gaze{to.x / len, to.y / len, to.z / len};
    double t = 0.0;
    for (; t < 0.75; t += 0.1) {
        in = scene.At(t);
        in.playerGaze = gaze;
        s.Update(in, settings);
        CHECK(s.Of(1).kind != sg::Kind::Player);  // not yet: the gaze must be held
    }
    for (; t < 1.0; t += 0.1) {
        in = scene.At(t);
        in.playerGaze = gaze;
        s.Update(in, settings);
    }
    sg::Choice const back = s.Of(1);
    CHECK(back.kind == sg::Kind::Player && back.lookBack);
    CHECK(s.Of(2).kind != sg::Kind::Player);  // only the one looked at
    // Held for lookBackHoldS, then something else; still gazed at, it is not returned again within lookBackAgainS.
    double const returnedAt = t;
    bool ended = false, again = false;
    for (; t < returnedAt + settings.lookBackHoldS + settings.lookBackAgainS - 0.5; t += 0.1) {
        in = scene.At(t);
        in.playerGaze = gaze;
        s.Update(in, settings);
        sg::Choice const c = s.Of(1);
        if (t > returnedAt + settings.lookBackHoldS + 0.2) {
            if (c.kind != sg::Kind::Player) ended = true;
            else if (ended) again = true;
        }
    }
    CHECK(ended);
    CHECK(!again);
    for (double end = t + 2.0; t < end; t += 0.1) {
        in = scene.At(t);
        in.playerGaze = gaze;
        s.Update(in, settings);
        if (s.Of(1).lookBack) again = true;
    }
    CHECK(again);  // after the pause, a held gaze is returned again
}

void TestTargetsLeave() {
    Scene scene;
    sg::Settings settings;
    settings.weightPlayer = settings.weightAround = settings.weightRest = 0.0;
    settings.dwellMinS = settings.dwellMaxS = 30.0;
    sg::Scheduler s(9);
    double t = 0.0;
    for (; t < 2.0; t += 0.1) s.Update(scene.At(t), settings);
    sg::Choice const c = s.Of(1);
    CHECK(c.kind == sg::Kind::Person);
    // Its target walks out of range: the glance ends at once (another pick).
    for (sg::Candidate& p : scene.people) {
        if (p.id == c.target) p.head = {40.0, 0.0, 1.7};
    }
    s.Update(scene.At(t), settings);
    CHECK(s.Of(1).target != c.target);
    // A member no longer in the input is forgotten.
    scene.members.pop_back();
    s.Update(scene.At(t + 0.1), settings);
    CHECK(s.Of(2).kind == sg::Kind::Rest);
}

}  // namespace

int RunSquadGazeTests() {
    TestKindsAndReach();
    TestStagger();
    TestMovingDrawsTheEye();
    TestLookBack();
    TestTargetsLeave();
    std::printf("squad gaze tests: %d failure(s)\n", gFailures);
    return gFailures;
}
