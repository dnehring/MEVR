// SPDX-License-Identifier: MIT
// Offline tests for the scene-intent model (core/vr/SceneIntent): who can turn, whom a look is owed to, where a face ends up, and
// the forecast the predictor and the judge share.

#include "core/vr/SceneIntent.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/SceneIntentTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace cw = mevr::vr::conversation_world;

void TestMobility() {
    CHECK(cw::MobilityOf(76.0, false) == cw::Mobility::Standing);
    CHECK(cw::MobilityOf(55.0, false) == cw::Mobility::Seated);
    CHECK(cw::MobilityOf(-75.0, false) == cw::Mobility::Lying);  // Wilson, shot (procer_vixen_intro_d)
    CHECK(cw::MobilityOf(76.0, true) == cw::Mobility::Fixed);
    CHECK(cw::MobilityOf(55.0, true) == cw::Mobility::Seated);   // a chair keeps its facing either way
    CHECK(cw::MobilityOf(std::nullopt, false) == cw::Mobility::Standing);
    CHECK(cw::MobilityOf(std::nullopt, false, false) == cw::Mobility::Seated);  // offline: the census's walks=false
    CHECK(cw::TurnsBody(cw::Mobility::Standing) && !cw::TurnsBody(cw::Mobility::Seated) && !cw::TurnsBody(cw::Mobility::Fixed));
}

void TestExpectedFace() {
    // A body that turns: past comfort it settles 25 off, the neck covers that.
    CHECK(cw::SettledBodyOffDeg(150.0, true) == 25.0);
    CHECK(cw::SettledBodyOffDeg(50.0, true) == 50.0);
    CHECK(cw::ExpectedFaceOffDeg(150.0, true) == 10.0);
    // One that can't: the neck's 85 degrees and no more (the records: body 120-135 off, face 39 off).
    CHECK(std::abs(cw::ExpectedFaceOffDeg(127.0, false) - 42.0) < 1e-9);
    CHECK(cw::ExpectedFaceOffDeg(100.0, false) == 15.0);
    CHECK(cw::ExpectedFaceOffDeg(30.0, false) == 10.0);
    CHECK(cw::ExpectedFaceOffDeg(-140.0, false) == 55.0);  // the sign is the side, not the size
}

void TestForecast() {
    cw::Vec3 const eyes{0.0, 0.0, 0.0};
    std::vector<cw::Vec3> const playerAt{eyes};
    std::vector<cw::Vec3> const nobody;
    // A standing speaker with the player behind it turns for him.
    cw::IntentPerson p{{200.0, 0.0, 0.0}, 0.0, cw::Mobility::Standing, false};
    cw::LookForecast f = cw::ForecastLook(p, eyes, playerAt, nobody, false);
    CHECK(f.owed && f.turns && !f.faceOff && f.bodyOffDeg == 25.0);
    // The same speaker seated (Joker in his chair) with the player behind it: the chair holds the director's pose, and a look from
    // behind its front is no look owed (the owner, 2026-12-11: Thane, Samara); in front of it, owed, and the neck reaches.
    p.mobility = cw::Mobility::Seated;
    f = cw::ForecastLook(p, eyes, playerAt, nobody, false);
    CHECK(!f.owed && !f.turns && !f.faceOff && std::abs(f.faceOffDeg - 95.0) < 1e-6);
    p.sceneYawDeg = 140.0;  // the player 40 degrees off its front
    f = cw::ForecastLook(p, eyes, playerAt, nobody, false);
    CHECK(f.owed && !f.turns && !f.faceOff);
    p.mobility = cw::Mobility::Fixed;  // a stunt actor the same
    p.sceneYawDeg = 0.0;
    CHECK(!cw::ForecastLook(p, eyes, playerAt, nobody, false).owed);
    p.sceneYawDeg = 140.0;
    CHECK(cw::ForecastLook(p, eyes, playerAt, nobody, false).owed);
    p.sceneYawDeg = 0.0;
    // Standing, but the player stands where the stage composed Shepard: the composition is the stage's.
    p.mobility = cw::Mobility::Standing;
    f = cw::ForecastLook(p, eyes, playerAt, nobody, true);
    CHECK(f.owed && !f.turns && f.faceOff);
    // Facing him: nothing to forecast.
    p.sceneYawDeg = 180.0;
    f = cw::ForecastLook(p, eyes, playerAt, nobody, true);
    CHECK(f.owed && !f.faceOff && f.faceOffDeg == 10.0);
    // A bystander behind its own shoulder is owed nothing; within its glance it is, and its head reaches.
    cw::IntentPerson b{{200.0, 0.0, 0.0}, 0.0, cw::Mobility::Standing, true};
    CHECK(!cw::ForecastLook(b, eyes, playerAt, nobody, false).owed);
    b.sceneYawDeg = 130.0;  // 50 degrees off the player
    f = cw::ForecastLook(b, eyes, playerAt, nobody, false);
    CHECK(f.owed && !f.turns && !f.faceOff);
    // Udina before the Council (the owner, 2026-12-04): the scene faces him to them, the player behind: no look owed, no finding.
    std::vector<cw::Vec3> const council{{1850.0, 0.0, 0.0}, {1800.0, 300.0, 0.0}};
    cw::IntentPerson udina{{150.0, 20.0, 0.0}, 0.0, cw::Mobility::Standing, false};
    f = cw::ForecastLook(udina, eyes, playerAt, council, true);
    CHECK(f.addressesAnother && !f.owed && !f.faceOff);
    // Someone 283 m away (a hologram's pawn in its own set) is owed nothing.
    cw::IntentPerson remote{{28300.0, 0.0, 0.0}, 0.0, cw::Mobility::Seated, false};
    CHECK(!cw::ForecastLook(remote, eyes, playerAt, nobody, false).owed);
    // Someone lying on the floor is owed nothing.
    cw::IntentPerson down{{200.0, 0.0, 0.0}, 0.0, cw::Mobility::Lying, false};
    CHECK(!cw::ForecastLook(down, eyes, playerAt, nobody, false).owed);
}

void TestBehind() {
    cw::Vec3 const eyes{0.0, 0.0, 0.0};
    CHECK(!cw::SpeakerBehind(eyes, 0.0, {300.0, 50.0, 0.0}));
    CHECK(cw::SpeakerBehind(eyes, 0.0, {-300.0, 50.0, 0.0}));
    CHECK(!cw::SpeakerBehind(eyes, 0.0, {0.0, 300.0, 0.0}));  // beside him: 90 degrees
    CHECK(!cw::SpeakerBehind(eyes, 0.0, {-10.0, 5.0, 0.0}));  // on him: no bearing
    CHECK(!cw::SpeakerBehind(eyes, 0.0, {-90.0, 30.0, 0.0}));  // within arm's reach (ME3's owners 0.4-1.4 m away): none either
}

} // namespace

int RunSceneIntentTests() {
    gFailures = 0;
    TestMobility();
    TestExpectedFace();
    TestForecast();
    TestBehind();
    std::printf("scene intent tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
