// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <span>

// The level scripts' "is the player in cover?" for a VR player (research/23 section 9, 2026-11-26). ME2 and ME3 never snap a
// VR player into cover ([Hands] noCover), so a script that waits for Shepard to be in the game's cover never gets its yes:
// ME2's Lazarus tutorials (LS7_Cover_Tutorial_A polls SFXSeqAct_IsInCover until it says "In Cover", LS15_VaultTutorial and
// LS25_CoverTutorial poll SFXSeqAct_IsPawnInCover at their crates) held the owner at the first fight. This decides, from the
// player's body, whether the player has taken cover at one of the slots a script asks about: the module answers the script's
// own check (BioPawn.IsInCover inside its Activated, or the native check's output) with it. Pure math, game independent
// (world units, Z up); unit-tested in tests/ScriptedCoverTests.cpp.
namespace mevr::vr::scripted_cover {

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

// ECoverType (Engine.CoverLink): CT_None, CT_Standing (high cover: a wall the player stands behind), CT_MidLevel (low cover:
// a crate the player crouches behind).
enum class Height : std::uint8_t { None = 0, High = 1, Low = 2 };

struct Slot {
    Vec3 at;             // the slot's place (CoverLink.GetSlotLocation: where the game's Shepard stands in that cover)
    double yawDeg = 0.0; // its facing (GetSlotRotation's yaw): from the slot into the cover
    Height height = Height::None;
    bool enabled = true;
    int id = -1;         // the caller's index (which link and slot)
};

struct Settings {
    double reachM = 1.0;        // the player must stand within this (flat) of the slot
    double pastM = 0.35;        // ...and no further than this past it toward the cover (not through or over it)
    double heightM = 1.0;       // ...and within this of its height (not a floor above or below)
    double unitsPerMeter = 100.0;
};

struct Player {
    Vec3 at;              // the player's place: the eyes over the pawn's height (game/ScriptedCover), else the pawn's location
    bool crouched = false; // the game has Shepard crouched (the physical crouch, L3, a seated player's L3)
};

enum class Why : std::uint8_t {
    NoSlot,        // no enabled slot of a cover the script asks about
    TooFar,        // the nearest slot is beyond reachM (or on another floor)
    PastCover,     // in reach, but out past the cover's front
    StandingLow,   // at low cover, standing: crouch behind it
    InCover,       // taken: the player is in cover at that slot
};
char const* Name(Why why);

struct Verdict {
    Why why = Why::NoSlot;
    int id = -1;           // the slot judged (the nearest in reach), -1 none
    double distanceM = 0.0; // the player's flat distance to it
    bool InCover() const {
        return why == Why::InCover;
    }
};

// The slot the player has taken cover at, or why none. The nearest slot in reach decides; a slot passed for low cover while
// standing still lets a high slot nearby count.
Verdict Judge(Player const& player, std::span<Slot const> slots, Settings const& settings);

} // namespace mevr::vr::scripted_cover
