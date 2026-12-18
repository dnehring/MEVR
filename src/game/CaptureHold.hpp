// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/SceneCaptureScope.hpp"

#include <cstdint>
#include <string>

// The game's planar reflection captures held while the player is far from them (research/128, every game).
//
// A SceneCaptureReflectComponent renders the world a second time, mirrored in its plane, into the texture its floor or window
// samples, nested in an eye's render at its own FrameRate. The engine renders it wherever the player is: ME2's Freedom's
// Progress keeps the Illusive Man's office loaded 332 m from the fight, its floor's capture at 60 a second, so at 90 Hz every
// other frame drew about 1,300 more and a frame was late when an Umbra flood landed on one (research/125 7h, research/128:
// all late frames but one gone with that capture off). The engine's own MaxUpdateDist did not stop it.
//
// `[Performance] captureHoldM` (metres; 0 = off, per game; default 100 on ME2 and ME3, 0 on ME1): a reflection capture whose owner (it sits on the mirror) is farther
// than that from both the player's camera and pawn is switched off with its own SetEnabled; within 80% of it, on again (the
// engine renders a re-attached capture at once). Only captures this module switched off are switched on: a capture the game
// disabled stays as the game left it. 2D, cube and portal captures are left alone: their owner is the camera, not the surface
// that shows its picture, so their distance says nothing about whether that surface is seen.
//
// `[Performance] planarReflections` (per game; 0 on ME1, 1 on ME2 and ME3): 0 kills every planar reflection. The engine
// renders a reflection capture once a frame, from the one eye's view the frame's single scene render has (sharePass 5), and both
// eyes' floors sample that one picture at their own screen positions, so a reflective floor showed each eye a different
// reflection (the owner, 2026-12-11, the Citadel's floors, "just like shadows"). Each capture is given a black clear colour
// (its render target's too), a view distance of 1 cm and no update distance, and stays on: it renders an empty black picture
// whenever its floor is drawn (the engine's own skip), so its floor adds nothing. Never switched off: one that had not
// rendered by then kept UE3's green first clear on its floor. At 1 the game's look and on/off state come back.
//
// Game thread (the mod's tick). The object list is walked in slices (as game/Reflections does); the kept captures are checked
// four times a second, and every tick while one is held (a teleport into its room switches it on in that tick). A hot reload forgets what it held: a capture held then stays off until the level changes (dev builds).
namespace mevr::game::capture_hold {

using BlankedPublisher = void (*)(vr::scene_capture::BlankedTarget const* list, std::uint32_t count);
void Tick(float deltaSeconds, BlankedPublisher publishBlanked = nullptr);
// `mevr captures hold` (game/ConsoleRequest): the setting and each reflection capture's state.
std::string Status();
// Every capture this module switched off switched on again (the setting turned off); game thread.
void ReleaseAll();
void Shutdown(bool exiting = false);

} // namespace mevr::game::capture_hold
