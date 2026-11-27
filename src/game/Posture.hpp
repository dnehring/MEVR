// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/Floor.hpp"
#include "game/GamepadMapping.hpp"

#include <optional>
#include <string>
#include <string_view>

// Physical cover and crouch (research/23). [Hands] noCover, physicalCrouch, crouchBelow, standAbove,
// crouchDwellS in <GAME>MEVR.ini (game/hand_calibration). Both act only in VR on foot: the host's
// head-tracked view up, game mode 0 (not the Mako, conversations, menus, cutscenes), the player a BioPawn.
//
// No cover snapping (noCover): ME1 takes cover by itself when the player walks into a wall or low cover
// (no button: A only leaves it), and its cover camera is third person. In VR the player takes cover by
// crouching or leaning behind things, so engine/cover_acquire refuses the native cover test for the
// player's pawn: nothing is written, the game never enters cover. Refused entries (the game's own trace
// found cover the move pushed into) are logged once per change. A cover Shepard is already in (taken
// before, or by a script) is left the A button's way, SFXGameModeDefault.TryExitCover, retried while it
// refuses (an animated transition, the scope); after 2 s the game's own cover-lost path,
// BioPawn.LeaveCover. Without the hook (it failed) every entry is left that way at once.
//
// Physical crouch (physicalCrouch): the eyes' height as a fraction of the standing eye height
// (ik::posture): from the host's floor (STAGE / LOCAL_FLOOR) over a standing height learned from it as
// game/holsters learns it (taken at a recenter, then a slow-rising maximum), or without a floor from the
// head's drop below where it stood at the recenter over [Holsters] eyeHeightM. Below crouchBelow for
// crouchDwellS: BioPawn.ShouldCrouch(true) through ProcessEvent (what L3's ToggleCrouch calls); above
// standAbove: ShouldCrouch(false). Only on changes of the physical posture, so L3 (a toggle) and the
// game's own changes stay until the next physical crouch or stand; a change while sprinting waits (the
// game's ToggleCrouch refuses then too). A crouch we made is released (Shepard stands) when the setting
// goes off, VR goes away for 2 s, or the mod unloads.
//
// Logged: the standing height and its source, every crouch and stand with the head height, the crouch
// changing without us, the view's height above Shepard before and after (the game's crouch camera is 45
// units lower in combat: research/23); a heartbeat line; "posture" in the snapshot's mod status. Game
// thread. LE1/LE2; LE3 shares crouch with additional native/host admission (research/le3-locomotion-audit.md).
//
// ME2 (research/23 section 7): the same rules and settings, with ME2's names where the game forces them. Its crouch is
// Engine.Pawn.ShouldCrouch (ME2 has no BioPawn override and no crouch button). It takes cover only on A
// (BioPlayerController.TryAcquireCover, and CheckStormToCover from a sprint; no automatic test), so no cover snapping is one
// CallFunction post-handler: BioPlayerController.FindPlayerCover's answer inside TryAcquireCover is made false for the
// player's controller while VR on foot with noCover. A itself (use, the out-of-cover mantle) reaches the game unchanged.
// A cover already taken is left with SFXGameModeDefault.TryExitCover(bForceExit = true), never during an animated
// transition.
//
// Since lane M2W (2026-11-18, research/23 section 8): the crouch follows the player ([Hands] crouchFollow): the game's own
// change against the real posture is put back once its reason is over (ME2 stands a crouched Shepard up to walk with the
// weapon away), L3's kept; on the sequels L3 is the mod's crouch toggle ([Hands] crouchClick, kept from the game by the host);
// [Hands] crouchMinDropM (0.25) and crouchLeanRatio (1.0; both on since the owner's yes, 2026-11-18) give the threshold a
// margin and tell a lean from a crouch.
namespace mevr::game::posture {

// What the host offers this tick (Mod.cpp fills it from HostServices).
struct Link {
    // v10: the head's height above the floor (nullopt: an older host, or sizes differ).
    std::optional<vr::floor::State> floor;
    // LE3: host ownership is explicit. The callback is checked again inside script hooks.
    bool runtimeOwned = false, focused = false, menuOpen = true, calibrating = true;
    std::uint64_t sceneGeneration = 0;
    bool (*controlsAllowed)() = nullptr;
};

// Finds the script functions. False until the script packages have loaded (or not LE1).
bool TryStartup();
// noCover is on: Mod.cpp puts engine/cover_acquire's hook in (once).
bool WantsCoverHook();
void Tick(double deltaSeconds, Link const& link);
// The player is physically crouched now (the detector, while physical crouch is active: VR on foot). Whatever the game's
// crouch is: an L3 crouch while standing is false, a real crouch is true even if Shepard stood up by L3.
bool PhysicallyCrouched();
// The pad options (before the support grip publishes them): on the sequels in VR on foot, the left stick click is the mod's
// crouch toggle (modCrouchClick; the host keeps it from the game). Game thread.
void AdjustPad(gamepad::Options& options);
// The game's cover is refused for the player this tick (VR on foot with [Hands] noCover): game/vr_cover then judges the
// player's cover itself. Game thread.
bool RefusingCover();
#if !defined(MEVR_GAME_LE1)
// [Hands] noCover as it applies now (`mevr cover snap on|off` overrides it until the mod reloads), whatever the game mode: a
// level script may put the player into the game's cover during a load or a cutscene (game/ScriptedCover, lane BETA5).
bool NoCoverWanted();
#endif
// Fresh LE3 native + host admission for scoped locomotion adapters (false on other games).
bool PhysicalMovementAllowed();
std::string StatusJson();
void LogStats();
// `mevr cover snap on|off|auto` (the game's cover snapping allowed or refused, an A/B until the mod reloads), `mevr cover where`
// (Shepard's place, cover and crouch state), `mevr cover acquire` (ME2: TryAcquireCover, what A does next to cover). Game thread.
std::string CoverConsole(std::string_view args);
// Releases a crouch we made (unless the process is exiting) and stops refusing cover.
void Shutdown(bool processExiting);
// LE3 hot reload: true only when no owned native crouch needs restoration. Refusal
// retains ownership and must keep this mod generation ticking; other games return true.
bool PrepareUnload();

} // namespace mevr::game::posture
