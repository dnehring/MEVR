// SPDX-License-Identifier: MIT
#pragma once

#include "ue3/Types.hpp"

#include <string>

// The collar cap (research/29 "The collar cap", 2026-11-26; every game, game thread): in first person Shepard's head mesh is
// hidden (Halcyon's fpHideHead), so an armour whose collar is open would show its inside looking straight down (the owner: "I
// can look inside of his chest"). A loaded sphere flattened across world up (worked out in the bone's own frame), in a black
// unlit engine material, is put on Shepard's body mesh at the neck bone (SkeletalMeshComponent.AttachComponent, the omni-tool's
// way onto his mesh), so the engine poses and depth-tests it with the body. The armour's own materials draw nothing on a static
// mesh (no shaders for it). Off by default: ME1's N7 armour is already closed by the undersuit's neck. Shown only while arm IK
// drives the body first person in the view's frame. `[CollarCap]` in the settings file; `mevr collar ...`.
namespace mevr::game::collar_cap {

// Arm IK drives this body first person in the view's frame this tick: the cap on Shepard's mesh, shown.
void Want(ue3::Object* pawn, ue3::Object* mesh);
// Every mod tick, after arm IK: hides the cap when no Want came since the last Tick.
void Tick();
// `mevr collar [on|off|auto | status | meshes | mesh <name> | size <radiusM> <thickM> | at <upM> <forwardM> |
//  material <index|name|level> | bone <name> | redo]`.
std::string Command(std::string const& args);
void LogStats();
// Snapshot JSON ("collarCap").
std::string SnapshotJson();
void Shutdown();

} // namespace mevr::game::collar_cap
