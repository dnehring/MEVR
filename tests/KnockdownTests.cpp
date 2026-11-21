// SPDX-License-Identifier: MIT
// A knockdown on foot in first person (core/vr/Knockdown; the owner's answer Q4 (a), research/76-no-authored-shepard.md section 9.2):
// which custom actions are done to the player, and the dip's choreography: the body hidden at the dip's black, shown again under a
// dip once he has been up a moment, shown at once when the view stops being first person.

#include "core/vr/Knockdown.hpp"

#include <cstdio>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        ++gFailures;
        std::printf("FAILED (KnockdownTests.cpp:%d): %s\n", line, what);
    }
}
#define CHECK(x) Check((x), #x, __LINE__)

namespace kd = mevr::vr::knockdown;

void TestActions() {
    // Done to him.
    CHECK(kd::ActsOnPlayer("SFXCustomAction_PlayerKnockbackImpact"));
    CHECK(kd::ActsOnPlayer("SFXGame.SFXCustomAction_PlayerStaggerImpact"));
    CHECK(kd::ActsOnPlayer("Class SFXGame.SFXCustomAction_PlayerMeleed"));
    CHECK(kd::ActsOnPlayer("SFXCustomAction_PlayerStumbleForward"));
    CHECK(kd::ActsOnPlayer("SFXCustomAction_Ragdoll"));
    CHECK(kd::ActsOnPlayer("SFXCustomAction_SyncPawnPartner_Base"));
    CHECK(kd::ActsOnPlayer("SFXCustomAction_SyncCoverGrab"));
    CHECK(kd::ActsOnPlayer("SFXCustomAction_PlayerShortStagger"));
    CHECK(kd::ActsOnPlayer("sfxcustomaction_knockbackii"));
    // His own moves and the flinches.
    CHECK(!kd::ActsOnPlayer("SFXCustomAction_PlayerEvadeLeft"));
    CHECK(!kd::ActsOnPlayer("SFXCustomAction_PlayerMantleOverCover"));
    CHECK(!kd::ActsOnPlayer("SFXCustomAction_PlayerLadderClimbUp"));
    CHECK(!kd::ActsOnPlayer("SFXCustomAction_PlayerMeleeBase"));
    CHECK(!kd::ActsOnPlayer("SFXCustomAction_PlayerHeavyMeleeBase"));
    CHECK(!kd::ActsOnPlayer("SFXCustomAction_PlayerStandardImpact"));
    CHECK(!kd::ActsOnPlayer("SFXCustomAction_PlayerCoverSlipLeft"));
    CHECK(!kd::ActsOnPlayer("BioCustomAction_CoverMantle"));
    CHECK(!kd::ActsOnPlayer(""));
}

void TestDip() {
    kd::Settings const s;  // in 0.12, hold 0.12, out 0.30, up 0.35
    kd::State st;
    kd::Facts f;
    f.firstPerson = true;
    double const dt = 0.02;
    // Standing: nothing.
    kd::Step o = kd::Advance(st, f, dt, s);
    CHECK(!o.down && !o.hide && o.blink == 0.0f && !st.down);
    // Knocked down: a pulse at once, the dip rises, the body hidden at its black and not before.
    f.ragdoll = true;
    o = kd::Advance(st, f, dt, s);
    CHECK(o.down && !o.hide && o.blink > 0.0f && o.blink < 1.0f && st.down && st.downs == 1);
    int hides = 0;
    double hiddenAt = -1.0;
    double t = dt;
    for (int i = 0; i < 40; ++i) {
        o = kd::Advance(st, f, dt, s);
        t += dt;
        CHECK(!o.down);
        if (o.hide) {
            ++hides;
            hiddenAt = t;
            CHECK(o.blink >= 0.99f);
        }
    }
    CHECK(hides == 1 && hiddenAt >= s.inS - 1e-9 && hiddenAt < s.inS + 2 * dt && st.hidden);
    CHECK(o.blink == 0.0f && !st.dipping);  // the dip is over, the view the game's, the body still hidden
    // Getting up keeps him down; up for less than upS too.
    f.ragdoll = false;
    f.gettingUp = true;
    o = kd::Advance(st, f, dt, s);
    CHECK(!o.up && st.down);
    f.gettingUp = false;
    for (int i = 0; i < 10; ++i) {
        o = kd::Advance(st, f, dt, s);
        CHECK(!o.up && !o.show);
    }
    // Up a moment: a dip, the body shown at its black.
    int shows = 0, ups = 0;
    for (int i = 0; i < 60; ++i) {
        o = kd::Advance(st, f, dt, s);
        shows += o.show ? 1 : 0;
        ups += o.up ? 1 : 0;
        if (o.show) CHECK(o.blink >= 0.99f);
    }
    CHECK(shows == 1 && ups == 1 && !st.hidden && !st.down && o.blink == 0.0f);
}

void TestLeavingFirstPerson() {
    kd::State st;
    kd::Facts f;
    f.firstPerson = true;
    f.actedOn = true;
    for (int i = 0; i < 20; ++i) kd::Advance(st, f, 0.02);
    CHECK(st.hidden);
    // Dead or into a cutscene: shown at once, no dip.
    f.firstPerson = false;
    kd::Step const o = kd::Advance(st, f, 0.02);
    CHECK(o.show && o.up && o.blink == 0.0f && !st.hidden && !st.down);
    // A knockdown out of first person: nothing.
    kd::Step const p = kd::Advance(st, f, 0.02);
    CHECK(!p.show && !p.hide && !p.down);
}

void TestQuickUpDown() {
    // Knocked down and up again before the dip's black: the body is never hidden, one dip ends shown.
    kd::Settings s;
    s.upS = 0.0;
    kd::State st;
    kd::Facts f;
    f.firstPerson = true;
    f.ragdoll = true;
    kd::Advance(st, f, 0.04, s);
    f.ragdoll = false;
    int hides = 0, shows = 0;
    for (int i = 0; i < 40; ++i) {
        kd::Step const o = kd::Advance(st, f, 0.02, s);
        hides += o.hide ? 1 : 0;
        shows += o.show ? 1 : 0;
    }
    CHECK(hides == 0 && shows == 0 && !st.hidden && !st.dipping);
}

} // namespace

int RunKnockdownTests() {
    TestActions();
    TestDip();
    TestLeavingFirstPerson();
    TestQuickUpDown();
    std::printf("knockdown tests: %s\n", gFailures ? "FAILED" : "ok");
    return gFailures;
}
