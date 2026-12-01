// SPDX-License-Identifier: MIT
// Offline tests for the level scripts' cover check (core/vr/ScriptedCover, research/23 section 9): when a VR player has
// taken cover, by the body, at a slot a script asks about.

#include "core/vr/ScriptedCover.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/ScriptedCoverTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace sc = mevr::vr::scripted_cover;

// A crate's low slot at the origin facing +X (the crate is ahead, toward +X), a wall's high slot 3 m to the side.
std::vector<sc::Slot> Slots() {
    return {
        {{0.0, 0.0, 0.0}, 0.0, sc::Height::Low, true, 0},
        {{0.0, 300.0, 0.0}, 0.0, sc::Height::High, true, 1},
    };
}

void TestCrouchedAtLowCover() {
    auto const slots = Slots();
    sc::Settings const s;
    sc::Verdict const v = sc::Judge({{-40.0, 10.0, 5.0}, true}, slots, s);
    CHECK(v.InCover());
    CHECK(v.id == 0);
}

void TestStandingAtLowCover() {
    auto const slots = Slots();
    sc::Settings const s;
    sc::Verdict const v = sc::Judge({{-40.0, 10.0, 5.0}, false}, slots, s);
    CHECK(v.why == sc::Why::StandingLow);
    CHECK(!v.InCover());
}

void TestStandingAtHighCover() {
    auto const slots = Slots();
    sc::Settings const s;
    CHECK(sc::Judge({{-30.0, 290.0, 0.0}, false}, slots, s).InCover());
    CHECK(sc::Judge({{-30.0, 290.0, 0.0}, false}, slots, s).id == 1);
}

void TestTooFarAndOtherFloor() {
    auto const slots = Slots();
    sc::Settings const s;
    CHECK(sc::Judge({{-150.0, 0.0, 0.0}, true}, slots, s).why == sc::Why::TooFar);
    CHECK(sc::Judge({{-20.0, 0.0, 250.0}, true}, slots, s).why == sc::Why::TooFar);  // a floor above
}

void TestPastTheCover() {
    auto const slots = Slots();
    sc::Settings const s;
    // 0.6 m past the slot toward +X: on the crate's far side.
    CHECK(sc::Judge({{60.0, 0.0, 0.0}, true}, slots, s).why == sc::Why::PastCover);
    // Beside it is fine.
    CHECK(sc::Judge({{10.0, 60.0, 0.0}, true}, slots, s).InCover());
}

void TestFacingTurned() {
    // The same crate facing -Y: past means toward -Y.
    std::vector<sc::Slot> const slots{{{0.0, 0.0, 0.0}, -90.0, sc::Height::Low, true, 7}};
    sc::Settings const s;
    CHECK(sc::Judge({{0.0, 40.0, 0.0}, true}, slots, s).InCover());
    CHECK(sc::Judge({{0.0, -60.0, 0.0}, true}, slots, s).why == sc::Why::PastCover);
}

void TestDisabledAndNone() {
    std::vector<sc::Slot> const slots{{{0.0, 0.0, 0.0}, 0.0, sc::Height::Low, false, 0},
                                      {{0.0, 0.0, 0.0}, 0.0, sc::Height::None, true, 1}};
    sc::Settings const s;
    CHECK(sc::Judge({{0.0, 0.0, 0.0}, true}, slots, s).why == sc::Why::NoSlot);
    CHECK(sc::Judge({{0.0, 0.0, 0.0}, true}, {}, s).why == sc::Why::NoSlot);
}

void TestBestSlotWins() {
    // Standing between a low slot (nearer) and a high slot in reach: the high one is taken.
    std::vector<sc::Slot> const slots{{{0.0, 0.0, 0.0}, 0.0, sc::Height::Low, true, 0},
                                      {{0.0, 80.0, 0.0}, 0.0, sc::Height::High, true, 1}};
    sc::Settings const s;
    sc::Verdict const v = sc::Judge({{-10.0, 20.0, 0.0}, false}, slots, s);
    CHECK(v.InCover());
    CHECK(v.id == 1);
}

} // namespace

// A script's cover entry (SFXSeqAct_ForcePlayerIntoCover's AcquireCover): refused only for a VR player with noCover, only for
// the player's pawn, only from inside the entry; in any game mode (the fields hold no mode: a load runs the op too).
void TestScriptedEntry() {
    CHECK(sc::DecideEntry({true, true, true, true}) == sc::Entry::Refused);
    CHECK(sc::DecideEntry({false, true, true, true}) == sc::Entry::Game);  // noCover off or `mevr cover snap on`
    CHECK(sc::DecideEntry({true, false, true, true}) == sc::Entry::Game);  // no VR: the game's own cover
    CHECK(sc::DecideEntry({true, true, false, true}) == sc::Entry::Game);  // a squadmate's or an enemy's cover
    CHECK(sc::DecideEntry({true, true, true, false}) == sc::Entry::Game);  // the same question asked elsewhere
    CHECK(sc::DecideEntry({}) == sc::Entry::Game);
}

// A tutorial's question is skipped (the owner, 2026-11-29): the asking op's path names a tutorial sequence, in any case.
void TestTutorialCheck() {
    CHECK(sc::IsTutorialCheck("BioD_ProCer_120Observe.TheWorld.PersistentLevel.Main_Sequence.LS25_CoverTutorial.SFXSeqAct_IsPawnInCover_0"));
    CHECK(sc::IsTutorialCheck("BioD_ProCer_100RezRoom.TheWorld.PersistentLevel.Main_Sequence.LS7_Cover_Tutorial_A.SFXSeqAct_IsInCover_0"));
    CHECK(sc::IsTutorialCheck("biod_ProCer_110hallway.TheWorld.PersistentLevel.Main_Sequence.LS15_VaultTutorial.SFXSeqAct_IsPawnInCover_1"));
    CHECK(sc::IsTutorialCheck("TUTORIAL"));
    CHECK(!sc::IsTutorialCheck("BioD_ProCer_120Observe.TheWorld.PersistentLevel.Main_Sequence.LS27_MechWaves.SFXSeqAct_IsPawnInCover_0"));
    CHECK(!sc::IsTutorialCheck("Crate_Explosive01_Prefab.SFXSeqAct_IsPawnInCover_0"));
    CHECK(!sc::IsTutorialCheck("Tutoria"));
    CHECK(!sc::IsTutorialCheck(""));
}

// The answer that ends a tutorial's wait (2026-11-30, LS7's "leave cover" check looped on yes for good).
void TestTutorialAnswers() {
    constexpr char kWaitsForCover[] = "LS15_VaultTutorial.SFXSeqAct_IsPawnInCover_0";
    constexpr char kWaitsToLeave[] = "LS7_Cover_Tutorial_A.SFXSeqAct_IsInCover_0";
    sc::TutorialAnswers a;
    // A check that waits for cover: yes at once, then it stops asking.
    CHECK(a.Answer(kWaitsForCover, 10.0));
    CHECK(!a.Flipped());
    // A check that loops on yes: asked again at once, so no; it then moves on.
    CHECK(a.Answer(kWaitsToLeave, 20.0));
    CHECK(!a.Answer(kWaitsToLeave, 20.02));
    CHECK(a.Flipped());
    // Had no looped too, yes again (whichever answer moves it on ends it).
    CHECK(a.Answer(kWaitsToLeave, 20.04));
    // After a quiet spell the same op starts over at yes.
    CHECK(a.Answer(kWaitsToLeave, 30.0));
    CHECK(!a.Flipped());
    // The first op is still remembered apart: asked again later, yes.
    CHECK(a.Answer(kWaitsForCover, 40.0));
    // Many ops: the table wraps, a new op starts at yes.
    for (int i = 0; i < 20; ++i) {
        std::string const op = "Tutorial_" + std::to_string(i);
        CHECK(a.Answer(op, 50.0 + i));
    }
}

int RunScriptedCoverTests() {
    gFailures = 0;
    TestTutorialCheck();
    TestTutorialAnswers();
    TestScriptedEntry();
    TestCrouchedAtLowCover();
    TestStandingAtLowCover();
    TestStandingAtHighCover();
    TestTooFarAndOtherFloor();
    TestPastTheCover();
    TestFacingTurned();
    TestDisabledAndNone();
    TestBestSlotWins();
    return gFailures;
}
