// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string_view>

// The game's hit flinch never reaches the player in VR first person (the owner, 2026-11-26: "when we're aiming down scope, it
// breaks. I'd like to stop this behavior entirely"; research/92-hit-flinch.md). Every game plays a reaction when a shot lands on
// Shepard: ME1 an additive on the upper body (BioPawnBehavior.PlayDamageAnim sets m_bPlayDamageAnim, the AnimTree's AddDamage
// nodes play it), ME2 and ME3 a custom action of the SFXCustomAction_DamageReaction family (a full-body body stance with root motion,
// ME3 a camera mode of its own and a turn toward the shooter; ME2 also a partial physics blend, DoPhysicsBodyImpact). The game module
// (game/HitReaction) refuses them at their source for the player only; the damage, the shields, death and the knockdowns (core/vr/
// Knockdown, research/76 section 10.2) stay the game's. The rules here are engine-agnostic and tested offline (tests/HitReactionTests.cpp).
namespace mevr::vr::hit_reaction {

// Whether a custom action class (ME2, ME3) is a stagger or a stumble ("SFXCustomAction_PlayerStagger", "...ShortStagger",
// "...StaggerImpact", "...StumbleForward", ME3's "...Staggering"): a heavier flinch, a body stance whose root motion carries the
// pawn, and the view with it, back (the owner, 2026-12-01: "Refuse staggers"; research/92 section 5). Case-insensitive.
bool IsStagger(std::string_view actionClass);

// Whether a custom action class (ME2, ME3) is a flinch, refused: a stagger (IsStagger), or a damage reaction (the class is of
// SFXCustomAction_DamageReaction's family: `damageReaction`, or failing that its name says so: impact, flinch, on fire, great pain, a
// shield breach) that isn't a knockdown (knockdown::ActsOnPlayer: a knockback, a blow taken, a grab... keep their own path).
// Case-insensitive; a package path or a "Class " prefix before the name is fine.
bool IsFlinch(std::string_view actionClass, bool damageReaction);

struct Facts {
    bool refuse = true;        // [Body] hitReactions = 0 (the default) or `mevr flinch refuse`
    bool firstPerson = false;  // VR on foot in first person: game mode 0, the head-tracked view, the pawn alive
    bool players = false;      // the reaction is the player's own pawn's
};

// Whether the reaction is refused (it then never starts). Out of first person (a cutscene, the 3D screen, dead) the game's.
inline bool Refuse(Facts const& facts) {
    return facts.refuse && facts.firstPerson && facts.players;
}

// A short pulse in both hands where the flinch would have been, at most one per `gapMs` (a burst of hits is one buzz train, not a
// continuous hum). `lastMs` is the last pulse's time (0: none yet); true: pulse now (the caller sets lastMs = nowMs).
inline bool PulseDue(std::uint64_t lastMs, std::uint64_t nowMs, std::uint64_t gapMs = 150) {
    return lastMs == 0 || nowMs < lastMs || nowMs - lastMs >= gapMs;
}

struct PulseShape {
    float seconds = 0.06f;
    float amplitude = 0.35f;
};

} // namespace mevr::vr::hit_reaction
