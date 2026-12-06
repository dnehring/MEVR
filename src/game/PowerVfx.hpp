// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace mevr::vr::vfx {
struct DashEvent;
struct HandEvent;
}
namespace mevr::vr::vfx::bolt {
struct Event;
}
namespace mevr::ue3 {
struct Object;
}

// The power VFX's feed from the game (research/86 section 9.7, docs/trilogy-plan.md T59): the player's Biotic Charge, as the
// host's dash kit (core/vr/VfxDash) needs it. ME2 so far (SFXPowerScript_BioticCharge, in the level package BioP_Char); ME3's
// SFXPowerCustomAction_BioticCharge is the next adapter.
//
// How ME2's charge runs (its script, read with tools/conversation-scan --script; research/86 section 9.7): every phase of a power
// script begins with BioPowerScript.StartPhase (the charge calls it first, as Super); in the casting phase the charge sets the
// caster's CustomTimeDilation to its CounterTimeScaleValue (5) against the world's slow motion (TimeCurve 0.2), so the timers it
// then sets on the caster run on about real time: StartTeleport at TeleportStartDelay (the departure's particles), Teleport at
// TeleportDelay (the pawn moved to CachedTeleportLocation and hidden, a projectile flying to the target), Impact at ImpactDelay
// (1.1 to 1.8 s by the distance: the pawn shown again, the hit). This module:
//   - a CallFunction post-handler on SFXGame.BioPowerScript.StartPhase notes a charge script's phase (its class by name: the
//     charge's own class lives in a level package, so it is never resolved at start);
//   - the next tick confirms a cast: the script's Caster is the player's pawn and the pawn runs at the counter time scale; the
//     dash's clock starts at the StartPhase (real time), A is the floor under the pawn there;
//   - each tick: B from the script's CachedTeleportLocation (the floor under it), the arms from the drawn first-person skeleton,
//     all in tracking space (view_anchor), sent to the host (HostServices v45 setVfx); when the kit has ended (or the script lets
//     go of the caster), one last event with active = 0.
// The pawn's jump at the teleport is logged against TeleportDelay (the clock's [verify]). Settings: [Vfx] dash (1 by default since 2026-12-03, the owner; 0 turns it off). Logs
// `power vfx:`; snapshot `"mod"."powerVfx"`; `mevr vfx [dash [metres] [at <s> [holdS]] | off | status]` (a dash in front of the player without
// the power: the host's layer on any save); `mevr vfx bolt <throw|pull|warp> [metres] [at <s> [holdS]] | bolt feed on|off`
// (a bolt from the palm to a point ahead, without a power). Game thread.
namespace mevr::game::power_vfx {

struct Link {
    void (*publish)(vr::vfx::DashEvent const* event) = nullptr;  // HostServices v45, or null (an older host: nothing sent)
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;  // HostServices::hapticPulse, or null
    void (*publishHand)(vr::vfx::HandEvent const* hand) = nullptr;  // HostServices v46, or null (no glow, no ring)
    void (*publishBolt)(vr::vfx::bolt::Event const* event) = nullptr;  // HostServices v48, or null (no bolt)
};

// The bolt (research/86 section 10.7; core/vr/VfxBolt): each accepted cast of a bolt power (Throw, Pull, Warp; Lift, Lash, Flare
// and Singularity as their nearest kind: bolt::KindOfPower) starts one, sent to the host each tick with the caster's clock, the
// drawn left palm (else the left controller's grip, else `from`), the target (the locked actor's centre while it lives, else the
// point), and on the sequels the game's own projectile once seen (its end is the hit; until then the charge holds in the palm).
// ME1 flies nothing of the game's: ours leaves the palm at once and arrives as the game releases the power (its learned delay,
// corrected by NoteRelease). [Vfx] bolt (1 by default since 2026-11-24). Game thread.
struct BoltCast {
    char const* power = "";          // the power's shown name (core/vr/PowerWheel's table)
    ue3::Object* target = nullptr;   // the locked actor, or null (a place)
    double at[3]{};                  // the world point it was cast at (game units)
    double from[3]{};                // where it leaves when no drawn or tracked left hand is known (world)
    double releaseS = -1.0;          // ME1: the learned delay from the cast to the game's release (-1: unknown)
    // Round cover (game/PowerArc, research/86 section 10.10): the way is the curve from the palm through `bend` (world) to the
    // target, else the straight line.
    bool curved = false;
    double bend[3]{};
};
void NoteBoltCast(BoltCast const& cast);
// ME1: the game released the power the last cast started (BioPawn.ReleasePower): our bolt arrives now.
void NoteBoltRelease();
// The sequels: how many power projectiles the game has spawned within 4 m of the player (the player's casts; game thread).
// game/PowerWheel's biotic hand feels its power leave by this count's change (research/88 section 13). 0 on ME1.
std::uint64_t PlayerProjectileSpawns();
// [Vfx] bolt (or `mevr vfx bolt feed on`): the bolts are fed (ME1's prototype enemy-effect bolt then stands down).
bool BoltFeedOn();

// The biotic hand (research/88 section 7): what game/PowerWheel's Biotics mode shows this tick (biotics::StepLook's glow,
// flare and ring, the left controller's grip), published by Tick with the drawn arm's wrist and elbow. Game thread.
struct BioticHand {
    float glow = 0.0f;
    float flare = 0.0f;
    int ring = 0;
    float fill[9]{};  // vfx::kHandRingMax
    bool ready[9]{};
    XrPosef grip{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};  // the left GRIP pose (tracking space)
    bool gripValid = false;
    bool tech = false;  // the Tech tile's gestures: the omni-tool's orange (research/88 section 15)
    float arm = 0.0f;   // 0..1 the arm wrapped in its energy (the arm's overlay looked at, or the focus; research/88 section 16)
};
void SetBioticHand(BioticHand const& hand);
// The left arm where it's drawn (the first-person arm's wrist and elbow, the hand's direction), else from the controller's grip;
// the drawn bones' count (0: the grip's estimate). What the hand's light and the arm's overlay use.
int LeftArm(XrPosef const& grip, XrVector3f& wrist, XrVector3f& elbow, XrVector3f& fingers);
// The drawn left hand's palm (out of it, unit, tracking space), from its finger roots: false when the first-person hand or its
// fingers aren't drawn. The biotic arm's badges sit on the other side, the back of the hand and the forearm's top (research/106).
bool LeftPalm(XrVector3f& palm);

// The melee hand (ME3's fist with the weapon away; the owner, 2026-12-03): what game/Melee shows on the RIGHT hand this tick, the
// biotic look for the biotic classes (Adept, Vanguard), the omni-blade for the others; `glow` 0..1 as the fist is made, `flare`
// the strike. Published by Tick as the right hand's event (the left stays the Biotics mode's). Game thread.
struct MeleeHand {
    bool omniBlade = false;
    float glow = 0.0f;
    float flare = 0.0f;
    XrPosef grip{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};  // the right GRIP pose (tracking space)
    bool gripValid = false;
};
void SetMeleeHand(MeleeHand const& hand);

// Registers the StartPhase handler (before the CallFunction hook goes in). False where the layer isn't up or the function is
// missing (logged).
bool TryStartup();
// The StartPhase handler is in ([Vfx] dash = 1 and the function found): the mod then keeps the CallFunction hook in.
bool WatchesGame();
void Tick(double deltaSeconds, Link const& link);
void LogStats();
std::string StatusJson();
std::string Command(std::string_view args);
void Shutdown(Link const& link);

} // namespace mevr::game::power_vfx
