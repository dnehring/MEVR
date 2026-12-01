// SPDX-License-Identifier: MIT
// The game's hit flinch refused in VR first person (core/vr/HitReaction; research/92-hit-flinch.md): which custom actions are
// flinches (and which stay knockdowns or his own moves), when a reaction is refused, and the pulse's spacing.

#include "core/vr/HitReaction.hpp"
#include "core/vr/Knockdown.hpp"

#include <cstdio>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        ++gFailures;
        std::printf("FAILED (HitReactionTests.cpp:%d): %s\n", line, what);
    }
}
#define CHECK(x) Check((x), #x, __LINE__)

namespace hr = mevr::vr::hit_reaction;

void TestFlinches() {
    // ME2's and ME3's damage reactions that are flinches, by family and by name.
    CHECK(hr::IsFlinch("SFXCustomAction_PlayerStandardImpact", true));
    CHECK(hr::IsFlinch("SFXGame.SFXCustomAction_PlayerStandardImpact", false));
    CHECK(hr::IsFlinch("Class SFXGame.SFXCustomAction_BloodyPlayerStandardImpact", false));
    CHECK(hr::IsFlinch("SFXCustomAction_PlayerShieldStandardImpact", false));
    CHECK(hr::IsFlinch("SFXCustomAction_ElectricStandardImpact", false));
    CHECK(hr::IsFlinch("SFXCustomAction_Reaction_FlinchLight", false));
    CHECK(hr::IsFlinch("SFXCustomAction_PlayerOnFire", false));
    CHECK(hr::IsFlinch("SFXCustomAction_GreatPain", false));
    CHECK(hr::IsFlinch("SFXCustomAction_ShieldBreach", false));
    // A damage reaction of the family whose name says nothing: still a flinch.
    CHECK(hr::IsFlinch("SFXCustomAction_PlayerReactionStandard", true));
    CHECK(hr::IsFlinch("SFXCustomAction_Power_Standard", true));
    // Staggers and stumbles are refused with the flinches (the owner, 2026-12-01), family or not, ME2's and ME3's.
    for (char const* name : {"SFXCustomAction_PlayerStagger", "SFXGame.SFXCustomAction_PlayerStaggerImpact",
                             "Class SFXGame.SFXCustomAction_PlayerShortStagger", "SFXCustomAction_PlayerStumbleForward",
                             "SFXCustomAction_ShieldStaggerImpact", "SFXCustomAction_Staggering", "SFXCustomAction_StaggerImpactLeft"}) {
        CHECK(hr::IsStagger(name));
        CHECK(hr::IsFlinch(name, true));
        CHECK(hr::IsFlinch(name, false));
        // Let through ([Body] hitReactions = 1), a stagger is still a knockdown's (its body hidden under a dip).
        CHECK(mevr::vr::knockdown::ActsOnPlayer(name));
    }
    CHECK(!hr::IsStagger("SFXCustomAction_PlayerStandardImpact"));
    CHECK(!hr::IsStagger("SFXCustomAction_PlayerKnockbackImpact"));
    CHECK(!hr::IsStagger(""));
    // Knockdowns keep their own path (core/vr/Knockdown), family or not.
    CHECK(!hr::IsFlinch("SFXCustomAction_PlayerKnockbackImpact", true));
    CHECK(!hr::IsFlinch("SFXCustomAction_PlayerKnockback", true));
    CHECK(!hr::IsFlinch("SFXCustomAction_ExplosiveKnockback", true));
    CHECK(!hr::IsFlinch("SFXCustomAction_PlayerMeleed", true));
    CHECK(!hr::IsFlinch("SFXCustomAction_Ragdoll", false));
    // His own moves, and the empty name.
    CHECK(!hr::IsFlinch("SFXCustomAction_PlayerMantleOverCover", false));
    CHECK(!hr::IsFlinch("SFXCustomAction_PlayerEvadeLeft", false));
    CHECK(!hr::IsFlinch("SFXCustomAction_ClassMelee", false));
    CHECK(!hr::IsFlinch("SFXCustomAction_Reload", false));
    CHECK(!hr::IsFlinch("BioCustomAction_CoverMantle", false));
    CHECK(!hr::IsFlinch("SFXCustomAction_PlayerLadderClimbUp", false));
    CHECK(!hr::IsFlinch("", true));
    // Every flinch is also not a knockdown (the two modules never both act on one action).
    for (char const* name : {"SFXCustomAction_PlayerStandardImpact", "SFXCustomAction_PlayerOnFire", "SFXCustomAction_GreatPain"}) {
        CHECK(!mevr::vr::knockdown::ActsOnPlayer(name));
    }
}

void TestRefuse() {
    hr::Facts f;
    CHECK(!hr::Refuse(f));  // not first person
    f.firstPerson = true;
    CHECK(!hr::Refuse(f));  // not the player's
    f.players = true;
    CHECK(hr::Refuse(f));
    f.refuse = false;  // [Body] hitReactions = 1: the game's flinch
    CHECK(!hr::Refuse(f));
    f.refuse = true;
    f.firstPerson = false;  // a cutscene, the 3D screen, dead
    CHECK(!hr::Refuse(f));
}

void TestPulse() {
    CHECK(hr::PulseDue(0, 1000));
    CHECK(!hr::PulseDue(1000, 1100));
    CHECK(hr::PulseDue(1000, 1150));
    CHECK(hr::PulseDue(1000, 1300, 300));
    CHECK(!hr::PulseDue(1000, 1299, 300));
    CHECK(hr::PulseDue(5000, 1000));  // a clock that went back: never stuck
}

} // namespace

int RunHitReactionTests() {
    gFailures = 0;
    TestFlinches();
    TestRefuse();
    TestPulse();
    return gFailures;
}
