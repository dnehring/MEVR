// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/AimRay.hpp"
#include "ue3/Types.hpp"

#include <optional>
#include <string>

// ME3's Atlas on the player's hands (trilogy plan T35; research/135 section 4; the owner, 2026-12-22, after Titanfall 2: "the arms
// are emulating our movement"). Piloting one is ME3's game mode 2 (SFXGameModeAtlas), the pawn an SFXPawn_Atlas, the camera in its
// cockpit; the game hides the whole machine while Shepard drives it, aims its cannon at the middle of the view and has no use for
// the hands. Here:
// - The cannon ([Atlas] handAim): the right hand's ray, a little behind the hand ([Atlas] lagS: the machine's weight), is traced
//   into the world; the cannon's shots go to what it hits (game/HandAim's GetAdjustedAimFor handler) and the ring sits on it.
// - The arms ([Atlas] arms): the machine's two arms drawn beside the player, the cannon on the right hand and the claw on the left
//   (core/ik/MechArms), closed by the left grip. They are a copy of the machine's own mesh with everything but the arms folded
//   away (a carrier's component on the pawn, as ME2's Skycab passenger): the machine's own mesh stays hidden and whole, because
//   the game hits, bases Shepard and hooks the camera on it. Its own cannon arm is posed too, for the muzzle flash.
// - The swing ([Atlas] swing): a real stroke of the left hand is the game's melee (its custom action 133), beside B.
// Walking, turning, the rocket and getting out stay the game's. ME3 only: the module and its callers are inside MEVR_GAME_LE3.
// Game thread.
namespace mevr::game::gamepad {
struct Options;
}

namespace mevr::game::atlas_arms {

struct Link {
    bool mainMenuOpen = false;  // our VR main menu: the arms hold still
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;  // 0 left, 1 right
};

// Each mod tick, before game/hand_aim's ray.
void Tick(double deltaSeconds, Link const& link);
// The player pilots an Atlas now.
bool Piloting();
// Piloting: the left trigger is the game's own LT (the rocket), not LB, the weapon wheel on foot, which the machine has no use for.
void AdjustPad(gamepad::Options& options);
// While the hand aims the cannon: the shot's rotation (from where the weapon starts it) toward what the hand's ray hits.
bool ShotRotation(ue3::Rotator const& game, ue3::Rotator& out);
// While the hand aims: the ray for the host's ring, from the eyes through what the cannon will hit.
std::optional<vr::aim_ray::Ray> AimRay();

std::string StatusJson();
void LogStats();
// `mevr atlas [status | arms on|off|auto | aim on|off|auto | swing on|off|auto | lag <s>|auto | scale <x>|auto | melee | bones | copy | whole on|off]`.
std::string Command(std::string const& arguments);
void Shutdown();

} // namespace mevr::game::atlas_arms
