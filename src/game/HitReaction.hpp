// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

// The game's hit flinch refused for the player in VR first person, every game (the owner, 2026-11-26: "when we're aiming down
// scope, it breaks. I'd like to stop this behavior entirely"; research/92-hit-flinch.md; the rules core/vr/HitReaction):
// - ME1: BioPawnBehavior.PlayDamageAnim's flag (m_bPlayDamageAnim, which the AnimTree's AddDamage additives play) cleared on the
//   player's behaviour right after the game's script sets it (a CallFunction post-handler);
// - ME2, ME3: a flinch custom action (the SFXCustomAction_DamageReaction family minus the knockdowns) is never started for the
//   player: BioCustomAction.CanDoCustomAction answers false for it (a CallFunction post-handler, the start's own question), so the
//   game's PlayHit, PlayShieldHit and RequestWeaponReaction start nothing; ME2's partial physics blend at a hit (BioPawn.
//   DoPhysicsBodyImpact) is off on the player's pawn (bCanPlayPhysicsHitReactions, journalled, put back).
// The damage, shields, death, sounds and the knockdowns (game/Knockdown) stay the game's. A short pulse in both hands where the
// flinch would have been ([Body] hitHaptic). `[Body] hitReactions = 1` (file-only) or `mevr flinch game` brings the game's flinch
// back (the broken run). Game thread. Logs `hit reaction:`; snapshot "mod"."hitReaction";
// `mevr flinch [status | refuse | game | auto | pawns | hit <damage> <n> | play <id>]`.
namespace mevr::game::hit_reaction {

struct Link {
    bool vr = false;                                                     // the host owns VR
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;  // HostServices v9
};

// Registers the CallFunction post-handlers (before the hook goes in). False: this game's names weren't found (logged).
bool TryStartup();
void Tick(float deltaSeconds, Link const& link);
// Puts back what this module changed (ME2's physics flag) unless the process exits.
void Shutdown(bool exiting);
std::string Console(std::string_view args);
std::string SnapshotJson();
void LogStats();

} // namespace mevr::game::hit_reaction
