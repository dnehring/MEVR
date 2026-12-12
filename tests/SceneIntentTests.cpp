// SPDX-License-Identifier: MIT
// Offline tests for the scene-intent model (core/vr/SceneIntent): who can turn, whom a look is owed to, where a face ends up, and
// the forecast the predictor and the judge share.

#include "core/vr/SceneIntent.hpp"
#include "game/PlotEdit.hpp"

#include <cmath>
#include <cstdio>
#include <sstream>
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

void TestSetup() {
    auto const parse = [](char const* s) {
        std::istringstream words(s);
        return mevr::plot_edit::Parse(words);
    };
    auto const e = parse("167 0 11 ");
    CHECK(e && e->index == 167 && e->expected == 0 && e->desired == 11);
    CHECK(parse("9 -1 -2147483648").has_value());
    if (!e) return;
    int writes = 0;
    std::optional<std::int32_t> slot;
    auto const read = [&] { return slot; };
    auto const write = [&] { ++writes; slot = e->desired; return true; };
    using mevr::plot_edit::Apply;
    CHECK(Apply(*e, 168, read, write).ends_with("read failed"));
    slot = 1;
    CHECK(Apply(*e, 168, read, write).find("refused") != std::string::npos);
    slot = 0;
    CHECK(Apply(*e, 167, read, write).ends_with("no such loaded int slot"));
    CHECK(Apply({167, 0, 0}, 168, read, write).ends_with("unchanged"));
    CHECK(writes == 0);
    CHECK(Apply(*e, 168, read, [] { return false; }).ends_with("reload fixture"));
    CHECK(Apply(*e, 168, read, [] { return true; }).ends_with("reload fixture"));
    CHECK(Apply(*e, 168, read, write) == "mevr plot: verified int 167 = 11 (was 0)");
    CHECK(slot == 11 && writes == 1);
    for (auto const* s : {"", "-1 0 1", "2 0", "1 2 3 4", "3 4 5x", "0 0 2147483648", "2-1 1"}) {
        CHECK(!parse(s));
    }
}

void TestAttentionPlan() {
    using M = cw::Mobility;
    using R = cw::AttentionReason;
    CHECK(cw::MobilityOf(79.0, false, false) == M::Fixed);
    cw::RoleState state;
    auto const attend = [&](M m, double angle, bool spectator = false, bool elsewhere = false, double distance = 180.0) {
        auto const p = cw::PlanAttention(m, spectator, elsewhere, angle, distance, true);
        return cw::AttendToPlayer(state, spectator ? cw::Role::Bystander : cw::Role::Speaker, 3, angle, p, {});
    };
    CHECK(attend(M::Standing, 155).bodyMayTurn);
    CHECK(!attend(M::Standing, 10, false, true).look);
    CHECK(!attend(M::Standing, 10, false, false, 3100).look);
    CHECK(!attend(M::Lying, 0).look);
    for (auto m : {M::Fixed, M::Seated}) {
        auto const front = attend(m, -70);
        CHECK(front.look && !front.bodyMayTurn && front.delayS == cw::RoleLimits{}.pairDelayS);
        CHECK(!attend(m, 71).look && !attend(m, -110).look);
    }
    CHECK(attend(M::Standing, 65, true).look);
    CHECK(attend(M::Standing, 80, true).look);
    CHECK(!attend(M::Standing, 86, true).look);
    CHECK(!attend(M::Standing, 80, true).look);
    CHECK(cw::PlanAttention(M::Standing, false, false, 100, 100, false).reason == R::Composed);
    CHECK(cw::PlanAttention(M::Fixed, false, true, 5, 100, true).reason == R::OtherAddressee);
    for (auto m : {M::Standing, M::Fixed, M::Seated, M::Lying})
        for (bool spectator : {false, true})
            for (bool elsewhere : {false, true})
                for (bool allow : {false, true})
                    for (double distance : {100.0, 3000.0, 3001.0})
                        for (double angle : {-180.0, -71.0, 0.0, 70.0, 120.0}) {
                            auto const p = cw::PlanAttention(m, spectator, elsewhere, angle, distance, allow);
                            bool const free = m == M::Standing && !spectator;
                            bool const local = distance <= 3000 && !elsewhere && m != M::Lying;
                            CHECK(p.canTurn == (free && allow && local));
                            CHECK(p.owed == (local && (free || std::abs(angle) <= 70)));
                        }
}

void TestExpectedFace() {
    CHECK(cw::SettledBodyOffDeg(150.0, true) == 40.0);
    CHECK(cw::SettledBodyOffDeg(80.0, true) == 80.0);
    CHECK(!cw::InRefaceRange(20.0) && cw::InRefaceRange(400.0) && !cw::InRefaceRange(401.0));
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
    CHECK(f.owed && f.turns && !f.faceOff && f.bodyOffDeg == 40.0);
    p.at.x = 401.0;
    f = cw::ForecastLook(p, eyes, playerAt, nobody, false);
    CHECK(f.owed && !f.turns && f.faceOff);
    p.at.x = 200.0;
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
    TestSetup();
    TestAttentionPlan();
    TestExpectedFace();
    TestForecast();
    TestBehind();
    std::printf("scene intent tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
