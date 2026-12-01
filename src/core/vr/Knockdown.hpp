// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string_view>

// A knockdown on foot in first person (the owner's answer Q4 (a), 2026-11-21; research/76-no-authored-shepard.md section 9.2): when
// the game knocks the player down, ragdolls him, staggers him or someone grabs him, his body (below the shoulders: the head is hidden
// in first person already) is hidden under a dip from black, with a pulse in both hands, and shown again under a dip once he is up.
// The view is the game's meanwhile, as before. The rules, from plain facts each tick; the game module (game/Knockdown) reads the facts
// per game and hides, shows, pulses and publishes the dip. Engine-agnostic, tested offline (tests/KnockdownTests.cpp).
namespace mevr::vr::knockdown {

// Whether the class of the custom action the player's pawn runs (ME2, ME3: "SFXCustomAction_PlayerKnockbackImpact") is something done
// to him: a knockback or knockdown, a stagger or stumble, a blow taken (Meleed), a ragdoll, a grab or a takedown, a sync action he is
// the partner of, a get-up. His own moves (a roll, a mantle, a ladder, his melee, a cover slip) and the flinches (StandardImpact) are
// not. A stagger or stumble reaches this path only when the game's reactions are let through (`[Body] hitReactions = 1`): by default
// core/vr/HitReaction refuses it with the flinches (the owner, 2026-12-01). Case-insensitive; a class prefix or package path before
// the name is fine.
bool ActsOnPlayer(std::string_view actionClass);

struct Facts {
    bool firstPerson = false;  // VR on foot in first person: the game mode on foot, the head-tracked view, the pawn alive
    bool ragdoll = false;      // his pawn's physics is the rigid body's (PHYS_RigidBody)
    bool gettingUp = false;    // the game's ragdoll recovery or get-up runs
    bool actedOn = false;      // a custom action of ActsOnPlayer runs
};

struct Settings {
    double upS = 0.35;    // up (none of the facts) this long before he counts as up
    double inS = 0.12;    // the dip's fade to black
    double holdS = 0.12;  // ... black ...
    double outS = 0.30;   // ... and back
};

struct State {
    bool down = false;     // knocked down (the facts held)
    bool hidden = false;   // the body is hidden (as the module last applied)
    bool target = false;   // what the running dip will apply at its black
    bool dipping = false;
    double dipS = 0.0;     // time into the running dip
    double upForS = 0.0;
    std::uint32_t downs = 0;
};

struct Step {
    float blink = 0.0f;   // 0..1: black over both eyes this tick
    bool hide = false;    // hide the body now (at the dip's black)
    bool show = false;    // show it now
    bool down = false;    // he was just knocked down: pulse both hands
    bool up = false;      // he just counted as up
};

// One tick. Out of first person (a game mode off foot, the view no longer the player's), a hidden body is shown at once, no dip.
Step Advance(State& state, Facts const& facts, double dt, Settings const& settings = {});

} // namespace mevr::vr::knockdown
