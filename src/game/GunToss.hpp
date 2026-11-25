// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"
#include "core/vr/Controllers.hpp"
#include "engine/XrToUnreal.hpp"

#include <optional>
#include <string>

namespace mevr::ue3 {
struct Object;
}
namespace mevr::game::gamepad {
struct Options;
}

// The gun as a prop, every game (research/89 section 9; the owner 2026-11-24: "flip a gun in the air and catch it", Half-Life:
// Alyx's way). The rules and the flight are core/ik/GunToss; this module ties them to the game:
//   - The toss: on foot, first person, the gun hand lets go of its grip away from a holster, alone on the gun, while the hand
//     moves at least [GunToss] tossSpeedMS (1.6) or the wrist turns at least tossSpinDegS (540: a flip). The game keeps the
//     weapon drawn: the holsters wait (their let-go return never starts), nothing fires (the gun hand's trigger kept from the
//     game, gamepad::Options::rightTrigger), the sights, the reticle, the kick and the gun's contact stand down (game/weapon's
//     readings paused), both hands are empty hands.
//   - The flight: the gun's own bones (Prop01 and what hangs on it, the bones game/arm_ik found for the gun in the left hand)
//     are written where the flying gun is (engine::bone_pose::Request::prop), one `Engine.Actor.Trace` a tick against the world
//     (pawns and the player's own things passed over) for its bounces; on a floor it comes to rest on its side.
//   - The catch: a fresh squeeze of either grip with the gun's handle within catchRadiusM (0.10; pickupRadiusM 0.14 lying) takes
//     it, the squeeze up to catchBufferS (0.15 s) early; the gun eases into the hand's hold over blendS. Caught by the free hand,
//     that hand is the gun hand (game/GunHand, with [Controls] eitherHand). A click in the hand on the catch, a tap on a bounce.
//   - Back to its holster: lying returnS (4 s), the player returnDistanceM (2 m) away, or maxFlightS in the air: the holsters
//     take over again with the grip open, so their let-go return puts it away; it lies where it is until the game has.
//     Put away by anything else (a cinematic, a switch, a load): the toss is over at once.
// Off by default until the headset check: `[GunToss] on = 1` (appended once with its keys). Console `mevr guntoss [status | on |
// off | auto | throw <speed m/s> [spin deg/s] [up m/s] | drop]`. Logs `gun toss:`; snapshot `"mod"."gunToss"`. Game thread.
namespace mevr::game::gun_toss {

// One tick of arm IK's drive, first person with the controllers: what the toss needs of it (game/arm_ik calls Update).
struct Frame {
    double deltaSeconds = 0.0;
    ue3::Object* pawn = nullptr;               // the player's pawn: the tracer
    ik::Affine componentToWorld;               // Shepard's mesh, now
    engine::TrackingFrame tracking;            // tracking space to the world
    vr::controllers::State controllers;        // as published (role order)
    std::optional<ik::Transform> drawnCarrier; // the bone the gun hangs on as drawn (component space, scaled, last write)
    bool canCarry = false;                     // the gun's bones are known
    bool firstPerson = false;                  // on foot, the hands in the view
};
void Update(Frame const& frame);

// Where the gun's bone is while the toss has it (the world), and how much (1: there; less while a catch eases it in).
struct Pose {
    ik::Transform carrier;
    double weight = 0.0;
};
std::optional<Pose> Prop();
// Flying, lying or going back: the hold, the shots and the sights stand down.
bool OutOfHand();
// The holsters wait: flying or lying (not once it is to go back: then their let-go return puts it away), or a catch by the
// other hand until the host has swapped the hands.
bool HoldsForHolsters();

// Each mod tick (after arm IK): the haptics of this tick's events; a toss whose first person went away ends here.
struct Haptics {
    void (*pulseHz)(int hand, float seconds, float amplitude, float frequencyHz) = nullptr;
};
void Tick(double deltaSeconds, Haptics const& haptics);
void AdjustPad(gamepad::Options& options);

std::string Command(std::string const& args);
std::string StatusJson();
void LogStats();
void Shutdown();

} // namespace mevr::game::gun_toss
