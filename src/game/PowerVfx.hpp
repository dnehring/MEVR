// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <string>
#include <string_view>

namespace mevr::vr::vfx {
struct DashEvent;
struct HandEvent;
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
// The pawn's jump at the teleport is logged against TeleportDelay (the clock's [verify]). Settings: [Vfx] dash (0: off until the headset check and the depth capture apart from the depth layer). Logs
// `power vfx:`; snapshot `"mod"."powerVfx"`; `mevr vfx [dash [metres] [at <s> [holdS]] | off | status]` (a dash in front of the player without
// the power: the host's layer on any save). Game thread.
namespace mevr::game::power_vfx {

struct Link {
    void (*publish)(vr::vfx::DashEvent const* event) = nullptr;  // HostServices v45, or null (an older host: nothing sent)
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;  // HostServices::hapticPulse, or null
    void (*publishHand)(vr::vfx::HandEvent const* hand) = nullptr;  // HostServices v46, or null (no glow, no ring)
};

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
};
void SetBioticHand(BioticHand const& hand);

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
