// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// ME1 freezes the world (WorldInfo.bPlayersOnly: only the players tick) whenever its window loses focus: BioWorldInfo.Tick
// sets it while HasFocus() is false and the game mode allows a pause, and clears it when focus comes back (research/47
// "Why the Mako wouldn't let Shepard out"). In VR the desktop window's focus says little: the headset's dashboard or a click
// beside the window freezes NPCs, enemies and the Mako's exit without a word. `[Game] pauseUnfocused = 0` undoes that
// pause right after the tick that made it (a post-handler of BioWorldInfo.Tick); 1 (the default) keeps the game's own
// behaviour. Any other pause (a menu, the wheels, our main menu's PauseGame) is left alone: only m_bPausedByFocusLoss's.
// Every game since 2026-11-28 (lane BETA13, research/95 section 2): ME2's and ME3's BioWorldInfo.Tick pause the same way
// (ME2 bPlayersOnly, ME3 PauseGame(TRUE), which sets bPlayersOnly), with the same key and default. Log prefix `focus pause:`.
namespace mevr::game::focus_pause {

// Registers the handler (before the ProcessEvent hook goes in).
bool TryStartup();
// Snapshot JSON ("focusPause").
std::string StatusJson();
// The sequels' `mevr focus [away <seconds> | back | pause keep|undo|auto]`: the world's focus state, the window's focus moved to a
// window of the game's own process for a while, a session override of [Game] pauseUnfocused (not compiled into ME1's build).
std::string Command(std::string const& args);
void Shutdown();

} // namespace mevr::game::focus_pause
