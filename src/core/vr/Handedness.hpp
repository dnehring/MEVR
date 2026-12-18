// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/Controllers.hpp"

#include <cstdint>

// The gun in either hand (research/89; the owner, 2026-11-24: guns switch between the hands, "flip the squad powers and
// mirror them"). Every feature speaks of the gun hand as `right` and the free hand as `left` (the holsters, the trigger
// that fires, the aim ray, the sights, the support grip, the power wheel, the squad's trigger and arc...). While the gun
// is in the player's left hand the host publishes the controllers in ROLE order (ToRoles: the two hands swapped, the
// sticks and the menu button left where they are, `State::gunInLeft` set), so all of them follow the gun to the other
// hand as a mirror image, while walking and turning stay on their sticks. Only what is tied to Shepard's body (which arm a
// controller drives, its fingers, the hand the voice radio is held at) maps a role back to a side with BodyOfRole.
//
// The mod decides which hand holds the gun (game/GunHand) and tells the host each tick (HostServices v49 setGunHand); the
// host keeps the wish while it is fresh (kWishFreshMs) and swaps the next sample it publishes. Game-independent; tested
// offline (tests/GunHandTests.cpp).
namespace mevr::vr::handedness {

inline constexpr int kLeft = 0;
inline constexpr int kRight = 1;

// The body side (0 left, 1 right) whose arm a role's controller drives, and back: identity unless the gun is in the left.
inline constexpr int BodyOfRole(int role, bool gunInLeft) {
    return gunInLeft ? 1 - role : role;
}
inline constexpr int RoleOfBody(int body, bool gunInLeft) {
    return gunInLeft ? 1 - body : body;
}

// An offset in the free hand's grip axes as authored for a LEFT hand ([Hud] wristOffset): with the gun in the left hand the
// free hand is the right one, whose grip axes are the mirror image (OpenXR's grip +X is the user's right for both hands):
// x negated. Unchanged otherwise.
inline XrVector3f OtherHandOffset(XrVector3f offset, bool gunInLeft) {
    if (gunInLeft) {
        offset.x = -offset.x;
    }
    return offset;
}

// A physical sample in role order for `gunInLeft`: the two hands swapped, each stick (its axes and click) and the menu button
// kept on its own controller, `gunInLeft` set. Unchanged (and the flag false) for false. Physical() undoes it.
controllers::State ToRoles(controllers::State const& physical, bool gunInLeft);
// The physical sample a role-ordered one came from (its own flag says how it was made).
controllers::State Physical(controllers::State const& roles);

// The host's copy of the mod's wish (game/GunHand through HostServices::setGunHand), any thread. Wanted is false once the wish
// is older than kWishFreshMs (the mod stopped ticking: a load, the mod reloading).
inline constexpr std::uint64_t kWishFreshMs = 1500;
void SetWish(bool gunInLeft, std::uint64_t nowMs);
void Reset();
bool Wanted(std::uint64_t nowMs);
// What the host published last (its render thread sets it), for the mod's vibrations: a role's channel to its controller.
void NotePublished(bool gunInLeft);
bool Published();
int PhysicalOfRole(int role);

} // namespace mevr::vr::handedness
