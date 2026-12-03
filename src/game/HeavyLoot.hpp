// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <string>

namespace mevr::ue3 {
struct Object;
}

// ME3's heavy weapon as loot (the owner, 2026-12-03; docs/systems/weapons.md "ME3's heavy weapon as loot"; the rules in
// core/ik/HeavyLoot). ME3 throws a heavy weapon away whenever the player switches off it (SFXHeavyWeapon.PutDownWeapon tosses
// it in single player; without the toss it can't be put down at all). Here, with [Holsters] heavyLoot = 1:
// - Kept: the game's PutDownWeapon on the player's heavy weapon is answered (skipped) and the switch is made by the game's own
//   immediate one, BioPawn.SetWeaponImmediately (the target, or none: the weapon goes to its attach slot, still carried). An
//   empty heavy weapon is still thrown away, as the game does.
// - On the back: the grip opened with the right hand in its back zone puts it there (SetWeaponImmediately(None)); both hands
//   draw it again (game/Holsters' back grab).
// - Dropped: the grip opened anywhere else throws it from the hand with the hand's velocity (BioPawn.TossWeapon, the game's own
//   SFXDroppedPickup with a "pick up" prompt), the loadout updated (SFXPawn_Player.UpdatePlayerLoadoutInfo); the pickup starts
//   where the hand was (traced from the eyes, so never inside a wall), never expires, and once it lands is checked: through the
//   floor, still falling, or out of reach above, it is set down again in front of the player. The game's own draw of another
//   weapon after the toss is put away (only holsters draw).
// - Picked up: a squeeze with the right hand at a heavy weapon lying in the world (one we track, or the game's current use
//   target) is the game's own use of it (BioPlayerController.TryUse); the game's A still works.
// Game thread. Other games: nothing (Keeps false, Tick does nothing).
namespace mevr::game::heavy_loot {

// Resolves and registers the script-call handlers (before the CallFunction hook goes in). False: off, logged.
bool TryStartup();
// On (the setting and every handle): a heavy weapon in hand is no reason to refuse a slot's grab, the game keeps it.
bool Keeps();

struct Input {
    ue3::Object* pawn = nullptr;
    ue3::Object* controller = nullptr;
    ue3::Object* heavyHeld = nullptr;  // the heavy weapon out in the hand, or null
    ue3::Object* held = nullptr;       // whatever weapon is in the hand, or null
    bool enabled = false;              // [Holsters] heavyLoot, the grip holds guns, on foot
    bool gripDown = false;             // the right grip (latched)
    bool newSqueeze = false;           // a new right squeeze this tick
    bool trigger = false;              // the right trigger is down
    bool inBack = false;               // the right hand is in its back zone
    bool handTracked = false;
    XrVector3f grip{};                 // the right controller's grip, tracking space
    double deltaSeconds = 0.0;
};

struct Step {
    bool stowed = false;    // put on the back
    bool dropped = false;   // let fall from the hand
    bool pickedUp = false;  // a squeeze picked one up
    bool refused = false;   // a squeeze at one the game wouldn't give
    bool claims = false;    // this tick's new squeeze was for a heavy weapon in the world (no slot acts on it)
};

Step Tick(Input const& input);
// Holsters stood down (a menu, a load, no tracking): the hand's state is forgotten; dropped weapons are still kept.
void Inactive();
// For the snapshot: the dropped weapons watched, and the counts.
std::string StatusJson();

} // namespace mevr::game::heavy_loot
