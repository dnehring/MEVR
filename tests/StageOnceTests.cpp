// SPDX-License-Identifier: MIT
// Offline tests for stage once (core/vr/StageOnce, lane STAGE1): each person of a first-person conversation keeps one place; a
// re-stage onto another node is dropped when it ends up in a similar location inside the conversation's space, and is a real move
// (walked or carried out of the player's sight) when it is far, out of the space or past a wall; a real move never walks past the
// player.

#include "core/vr/StageOnce.hpp"

#include "core/ik/Inertial.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/StageOnceTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace cw = mevr::vr::conversation_world;

void TestSpace() {
    std::vector<cw::Vec3> none;
    CHECK(!cw::SpaceOf(none).have);
    std::vector<cw::Vec3> one{{100.0, 0.0, 0.0}};
    CHECK(!cw::SpaceOf(one).have);
    // Miranda's first meeting on Lazarus, roughly: four people within about 2.2 m of their centre.
    std::vector<cw::Vec3> people{{0.0, 0.0, 0.0}, {300.0, 0.0, 0.0}, {300.0, 300.0, 0.0}, {0.0, 300.0, 0.0}};
    cw::StageSpace const s = cw::SpaceOf(people);
    CHECK(s.have && s.people == 4);
    CHECK(std::abs(s.centre.x - 150.0) < 1e-6 && std::abs(s.centre.y - 150.0) < 1e-6);
    CHECK(std::abs(s.radiusUnits - 212.13) < 0.1);
    cw::StageOnceLimits l;
    CHECK(std::abs(cw::SpaceEdge(s, l) - (212.13 + 150.0)) < 0.1);
    // A small space is at least minRadiusUnits.
    std::vector<cw::Vec3> pair{{0.0, 0.0, 0.0}, {60.0, 0.0, 0.0}};
    CHECK(std::abs(cw::SpaceEdge(cw::SpaceOf(pair), l) - (l.minRadiusUnits + l.marginUnits)) < 1e-6);
    // A walk-and-talk moves the space with the conversation.
    cw::StageSpace const m = cw::Moved(s, {500.0, -100.0, 0.0});
    CHECK(std::abs(m.centre.x - 650.0) < 1e-6 && std::abs(m.centre.y - 50.0) < 1e-6 && std::abs(m.radiusUnits - s.radiusUnits) < 1e-9);
}

void TestJudge() {
    cw::StageOnceLimits l;
    std::vector<cw::Vec3> people{{0.0, 0.0, 0.0}, {400.0, 0.0, 0.0}};
    cw::RestageFacts f;
    f.space = cw::SpaceOf(people);  // centre (200, 0), radius 200: the edge 350 from the centre
    f.home = {0.0, 0.0, 0.0};
    f.stageAt = {0.0, 0.0, 0.0};
    // The stage asking again within keepUnits of its last: a re-aim, the same node.
    f.to = {30.0, 0.0, 0.0};
    CHECK(cw::JudgeRestage(f, l).kind == cw::Restage::Same);
    // Jacob's Node1 -> Node3 at Miranda's first meeting: 1.5 m, inside the space: dropped.
    f.to = {0.0, 150.0, 0.0};
    cw::RestageVerdict v = cw::JudgeRestage(f, l);
    CHECK(v.kind == cw::Restage::Shuffle && v.why == cw::RestageWhy::Similar);
    CHECK(std::abs(v.stageMoveUnits - 150.0) < 1e-6 && std::abs(v.homeUnits - 150.0) < 1e-6);
    // The stage walking someone across the room (Miranda's 4.3 m from Pup1_2 to Node4): far from home: a real move (here 2.6 m,
    // still inside the space: 3.28 m from its centre, its edge 3.5).
    f.to = {0.0, -260.0, 0.0};
    v = cw::JudgeRestage(f, l);
    CHECK(v.kind == cw::Restage::Real && v.why == cw::RestageWhy::Far);
    // ... the squad's formation is the player's: far is not enough for it, the space and walls still are.
    cw::StageOnceLimits squad = l;
    squad.farMoves = false;
    CHECK(cw::JudgeRestage(f, squad).kind == cw::Restage::Shuffle);
    // Out of the space: past the edge (350 from the centre at 200, 0).
    f.to = {600.0, 0.0, 0.0};
    v = cw::JudgeRestage(f, squad);
    CHECK(v.kind == cw::Restage::Real && v.why == cw::RestageWhy::OutOfSpace && std::abs(v.fromCentreUnits - 400.0) < 1e-6);
    // Past a wall or a closed door, however near.
    f.to = {0.0, 120.0, 0.0};
    f.blocked = true;
    v = cw::JudgeRestage(f, l);
    CHECK(v.kind == cw::Restage::Real && v.why == cw::RestageWhy::Blocked);
    f.blocked = false;
    // A step near the space's edge is no way out of it (Miranda's 1.2 m at her first meeting, the owner at the edge): a similar
    // location stays one wherever it lies.
    {
        cw::RestageFacts e = f;
        e.home = e.stageAt = {500.0, 0.0, 0.0};
        e.to = {620.0, 0.0, 0.0};  // 4.2 m from the centre, past its 3.5 m edge
        v = cw::JudgeRestage(e, l);
        CHECK(v.kind == cw::Restage::Shuffle && v.why == cw::RestageWhy::Similar && v.fromCentreUnits > cw::SpaceEdge(e.space, l));
    }
    // After a dropped shuffle (the stage has it on another node), the way back home is dropped too: it never left.
    f.stageAt = {0.0, 150.0, 0.0};
    f.to = {20.0, 0.0, 0.0};
    v = cw::JudgeRestage(f, l);
    CHECK(v.kind == cw::Restage::Shuffle && v.why == cw::RestageWhy::Home);
    // A string of small shuffles that walks it far from home ends in a real move (judged from home, not from the last node).
    f.stageAt = {0.0, 180.0, 0.0};
    f.to = {0.0, 260.0, 0.0};
    v = cw::JudgeRestage(f, l);
    CHECK(v.kind == cw::Restage::Real && v.why == cw::RestageWhy::Far && v.stageMoveUnits < l.similarUnits);
    // Without a space (fewer than two people placed), only the distance and walls judge.
    f.space = {};
    f.stageAt = {0.0, 0.0, 0.0};
    f.to = {0.0, 190.0, 0.0};
    CHECK(cw::JudgeRestage(f, l).kind == cw::Restage::Shuffle && cw::JudgeRestage(f, l).fromCentreUnits < 0.0);
    // The tally.
    cw::StageOnceTally t;
    f.to = {0.0, 10.0, 0.0};
    t.Count(cw::JudgeRestage(f, l));
    f.to = {0.0, 150.0, 0.0};
    t.Count(cw::JudgeRestage(f, l));
    f.to = {0.0, 900.0, 0.0};
    t.Count(cw::JudgeRestage(f, l));
    CHECK(t.asks == 3 && t.same == 1 && t.shuffles == 1 && t.real == 1 && t.distant == 1);
}

void TestFacingAndWay() {
    cw::StageOnceLimits l;
    // Standing on the node the stage has it on: the scene's facings are for its place.
    CHECK(!cw::FacingForAnotherPlace({0.0, 0.0, 0.0}, {30.0, 0.0, 0.0}, l));
    // The circle or a dropped re-stage put it elsewhere: the facing is another place's.
    CHECK(cw::FacingForAnotherPlace({0.0, 0.0, 0.0}, {150.0, 0.0, 0.0}, l));
    cw::StageOnceLimits off = l;
    off.on = false;
    CHECK(!cw::FacingForAnotherPlace({0.0, 0.0, 0.0}, {150.0, 0.0, 0.0}, off));
    // A real move's walk: straight past the player's eyes is refused, a way round them is not.
    cw::Vec3 const eyes{0.0, 0.0, 160.0};
    CHECK(cw::WalkPassesPlayer({-300.0, 20.0, 0.0}, {300.0, 20.0, 0.0}, eyes, {}, 70.0));
    CHECK(!cw::WalkPassesPlayer({-300.0, 200.0, 0.0}, {300.0, 200.0, 0.0}, eyes, {}, 70.0));
    // ... nor across where the player is walking to in the next second.
    CHECK(cw::WalkPassesPlayer({-300.0, 200.0, 0.0}, {300.0, 200.0, 0.0}, eyes, {0.0, 140.0, 0.0}, 70.0));
    CHECK(!cw::WalkPassesPlayer({-300.0, 200.0, 0.0}, {300.0, 200.0, 0.0}, eyes, {0.0, -140.0, 0.0}, 70.0));
    // A walk that ends beside the player but never passes within the clearance.
    CHECK(!cw::WalkPassesPlayer({400.0, 0.0, 0.0}, {100.0, 0.0, 0.0}, eyes, {}, 70.0));
    // Whom the stage's facing on its node points at: the candidate nearest its ray within the limit, not too near nor too far.
    std::vector<cw::Vec3> const who{{300.0, 0.0, 0.0}, {0.0, 300.0, 0.0}, {10.0, 10.0, 0.0}, {2000.0, 50.0, 0.0}};
    cw::Vec3 const node{0.0, 0.0, 0.0};
    CHECK(cw::PointedAt(node, 5.0, who, 30.0) == 0);     // straight at the first
    CHECK(cw::PointedAt(node, 80.0, who, 30.0) == 1);    // 10 degrees off the second
    CHECK(cw::PointedAt(node, 45.0, who, 30.0) == -1);   // between them, 45 degrees off each: nobody (the third too near)
    CHECK(cw::PointedAt(node, 1.0, std::vector<cw::Vec3>{{2000.0, 50.0, 0.0}}, 30.0) == -1);  // 20 m away: past the reach
    CHECK(cw::PointedAt(node, 180.0, who, 30.0) == -1);  // behind: nobody
}

// Whom the scene composed someone to address (the owner, 2026-12-04): Udina at the hearing, the Council 4 m ahead of him, the player
// 2 m to his right and Shepard's mark behind him. Faced to the Council, his lines are the Council's even though the game names the
// player their listener; faced toward the player (or toward someone beside him), they are the player's.
void TestAddressee() {
    cw::Vec3 const udina{0.0, 0.0, 0.0};
    std::vector<cw::Vec3> const council{{400.0, 0.0, 0.0}, {380.0, 120.0, 0.0}};
    std::vector<cw::Vec3> const player{{-150.0, -20.0, 0.0}, {0.0, -200.0, 0.0}};  // Shepard's mark, the drawn eyes
    CHECK(cw::AddressesAnother(udina, 0.0, player, council));             // to the Council: another's
    CHECK(cw::AddressesAnother(udina, 15.0, player, council));            // to the councillor beside: another's
    CHECK(!cw::AddressesAnother(udina, -90.0, player, council));          // to the player's eyes: his (nobody else on that ray)
    CHECK(!cw::AddressesAnother(udina, 180.0, player, council));          // to Shepard's mark: his
    CHECK(!cw::AddressesAnother(udina, -110.0, player, council));         // facing nobody: not another's
    // The hearing's real distances: the Council on its platforms 16.5 m from Udina (past PointedAt's 15 m for a stage's node).
    std::vector<cw::Vec3> const platforms{{1650.0, 30.0, 0.0}};
    CHECK(cw::AddressesAnother(udina, 0.0, player, platforms));
    CHECK(cw::PointedAt(udina, 0.0, platforms, 30.0) == -1);
    // Someone standing right beside the player on the ray: the player is within the limit, so the look is still his.
    std::vector<cw::Vec3> const beside{{30.0, -250.0, 0.0}};
    CHECK(!cw::AddressesAnother(udina, -85.0, player, beside));
    // The same composition with the player in front of the Council's line (the owner: "he's in front of me due to composition").
    std::vector<cw::Vec3> const before{{150.0, 60.0, 0.0}};
    CHECK(!cw::AddressesAnother(udina, 0.0, before, council));           // the player stands within 60 degrees of his facing
    // A look owed to the player: the pair's always (unless their stage faces them to another), a bystander's only within a glance.
    CHECK(cw::LookOwedToPlayer(false, 150.0, false));
    CHECK(!cw::LookOwedToPlayer(false, 10.0, true));
    CHECK(cw::LookOwedToPlayer(true, 40.0, false));
    CHECK(cw::LookOwedToPlayer(true, -69.0, false));
    CHECK(!cw::LookOwedToPlayer(true, 95.0, false));                       // Jacob looking at Shepard from 95 degrees off his body
    CHECK(cw::LookOwedToPlayer(false, 10.0, false, 1650.0));               // the Council's platforms are within reach
    CHECK(!cw::LookOwedToPlayer(false, 10.0, false, 28300.0));             // the Illusive Man's pawn in his own set: no exchange
}

// The census's pose pops "over 3 m" (research/103's "as is" class) as engine/ScenePose draws them: the root lock runs before the blend
// and has no upper limit, so a line that starts the pelvis 6.41 m off the pawn (Miranda's E5 walk-in, procer_vixen_intro_d) is held
// where the body stood, the blend's maxGapUnits (3 m) never seeing it (research/le2-conversations-in-world.md 22.3).
void TestRootLockHasNoUpperLimit() {
    namespace in = mevr::ik::inertial;
    in::RootLock lock;
    in::RootLockLimits const limits;
    double const dt = 1.0 / 30.0;
    (void)in::StepRootLock(lock, {0.0, 0.0, 95.0}, dt, limits);
    (void)in::StepRootLock(lock, {0.0, 0.0, 95.0}, dt, limits);
    mevr::ik::Vec3 const shift = in::StepRootLock(lock, {641.0, 0.0, 95.0}, dt, limits);
    CHECK(lock.locked && std::abs(shift.x + 641.0) < 1e-6 && std::abs(shift.y) < 1e-9);
    CHECK(in::Settings{}.maxGapUnits < 641.0);  // (the blend alone would have drawn it as is)
}

} // namespace

int RunStageOnceTests() {
    gFailures = 0;
    TestSpace();
    TestJudge();
    TestFacingAndWay();
    TestAddressee();
    TestRootLockHasNoUpperLimit();
    return gFailures;
}
