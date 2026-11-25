// SPDX-License-Identifier: MIT
#pragma once

#include <string>

namespace mevr::game::gun_hand {

// The gun in either hand, every game (research/89; the owner, 2026-11-24: guns switch between the hands, the squad's and the
// powers' controls mirrored to the free hand). Each mod tick (at its end, after every feature that claims the free hand's
// squeeze) the rules of core/vr/GunHand decide which hand holds the gun, and the host is told (HostServices v49 setGunHand),
// which publishes the controllers in role order while the gun is in the left hand (core/vr/Handedness): the gun hand fires,
// aims, holsters and is the sights' and the kick's; the free hand has the squad's trigger, the power wheel, the biotics, the
// support grip, the grenades and the voice radio, mirrored; the sticks stay where they are.
//   - Draw with the free hand: with the weapon away, squeeze the free hand's grip at a holster: that hand draws it.
//   - Pass: hold the gun with both hands (the support grip), let go with the gun hand: the other keeps it.
//   - Holstered (or put away by the game) for 0.3 s: the right hand is the gun hand again.
// Settings `[Controls] eitherHand` (1; 0 keeps the gun in the right hand). Console `mevr gunhand [status | left | right | auto]`
// (left/right: the gun in that hand now, held until auto, for tests without controllers). Logs `gun hand:`; snapshot
// `"mod"."gunHand"`. Game thread.
struct Link {
    void (*setGunHand)(int gunInLeft) = nullptr;  // the host's (null: an older host; the gun stays in the right hand)
};
void Tick(double deltaSeconds, Link const& link);
// The gun is in the left hand (what the host was last told).
bool GunInLeft();
// Either hand may hold the gun now ([Controls] eitherHand, a host that swaps the hands, the writer able to mirror the hold).
bool EitherHand();
// The tossed gun was caught by that physical hand (game/GunToss): it is the gun hand from the host's next sample on.
void CaughtBy(bool left);
std::string Command(std::string const& args);
std::string StatusJson();
void LogStats();
void Shutdown(Link const& link);

} // namespace mevr::game::gun_hand
