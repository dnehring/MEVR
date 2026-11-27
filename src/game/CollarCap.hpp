// SPDX-License-Identifier: MIT
#pragma once

#include "ue3/Types.hpp"

#include <string>

// The collar cap (research/29 "The collar cap", 2026-11-26; every game, game thread): in first person Shepard's head mesh is
// hidden (Halcyon's fpHideHead), and looking down past about 75 degrees the player looked into the armour's open collar ring
// (the owner: "I can look inside of his chest"). A flattened mesh of the game's own, in the body's own material, is put on
// Shepard's body mesh at the neck bone (SkeletalMeshComponent.AttachComponent, the omni-tool's way onto his mesh), lit by his
// light environment, so the engine poses, lights and depth-tests it with the body. Shown only while arm IK drives the body
// first person in the view's frame. `[CollarCap]` in the settings file; `mevr collar ...`.
namespace mevr::game::collar_cap {

// Arm IK drives this body first person in the view's frame this tick: the cap on Shepard's mesh, shown.
void Want(ue3::Object* pawn, ue3::Object* mesh);
// Every mod tick, after arm IK: hides the cap when no Want came since the last Tick.
void Tick();
// `mevr collar [on|off|auto | status | meshes | mesh <name> | size <radiusM> <thickM> | at <upM> <forwardM> | axis x|y|z |
//  material <index|name> | redo]`.
std::string Command(std::string const& args);
void LogStats();
// Snapshot JSON ("collarCap").
std::string SnapshotJson();
void Shutdown();

} // namespace mevr::game::collar_cap
