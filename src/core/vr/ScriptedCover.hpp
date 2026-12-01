// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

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

// A tutorial's question (the owner, 2026-11-29: "take cover, then move into position" makes no sense in VR; skip that part of
// the tutorial): the asking Kismet op's path names a tutorial sequence (ME2's LS7_Cover_Tutorial_A, LS15_VaultTutorial,
// LS25_CoverTutorial: "tutorial" in any case, anywhere in the path). `[Cover] scriptedTutorials = skip` (the default) answers
// those yes at once; every other script is judged from the body.
bool IsTutorialCheck(std::string_view opPath);

// The answer that ends a tutorial check's wait (2026-11-30: the owner stuck at LS7). Not every tutorial waits for "in cover":
// LS7's SFXSeqAct_IsInCover_0, after the blast, loops on "In Cover" (a Delay back to itself) and goes on only on "Not In Cover"
// (the "leave cover" step), so an answer of yes every time held the level for good. Rule: an op's first question (or one after
// `kQuietS` without asking) is answered yes; a question within `kQuietS` of the op's last answer means that answer only looped,
// so the other one is given. Either answer that moves the script on ends its asking.
class TutorialAnswers {
public:
    static constexpr double kQuietS = 3.0;
    // The answer for this op's question at `nowS` (seconds, any steady clock).
    bool Answer(std::string_view opPath, double nowS);
    // The last answer flipped (a loop was seen): for a log line.
    bool Flipped() const { return flipped_; }

private:
    static constexpr int kOps = 8;
    struct Op {
        std::uint64_t key = 0;
        double atS = -1e9;
        bool answer = true;
    };
    Op ops_[kOps]{};
    int next_ = 0;
    bool flipped_ = false;
};

// A script's cover entry for the player (lane BETA5, 2026-11-27; research/le2-tutorial-gates.md "LS65"): ME2's and ME3's
// SFXSeqAct_ForcePlayerIntoCover put Shepard at a slot and call the controller's AcquireCover, which puts the player into the
// game's cover (its camera, its cover animations and moves: what [Hands] noCover refuses a VR player everywhere else). While a
// VR player has noCover, that entry is refused in any game mode: the game's own check inside it is answered so it returns
// untouched, and the script goes on (the op sets its outputs itself, Shepard stays where it put him). Not only on foot: a save
// made in LS65's fight runs the op while it loads (game mode 8; seen on the fake headset), which left the pawn's CurrentLink set
// and its controller in a cover state. Anyone else's entry, or the player's without VR or with noCover off (`mevr cover snap
// on`), is the game's.
enum class Entry : std::uint8_t {
    Game,     // the game's own entry
    Refused,  // the player is kept out of the game's cover
};
struct EntryAsk {
    bool noCover = false;   // [Hands] noCover as it applies now (posture::NoCoverWanted)
    bool vr = false;        // the player plays in VR (the session has input focus and a controller)
    bool player = false;    // the pawn the entry is for is the player's
    bool inEntry = false;   // asked from inside the game's cover entry (ME2 AcquireCover, ME3 Internal_AcquireCover)
};
Entry DecideEntry(EntryAsk const& ask);

} // namespace mevr::vr::scripted_cover
