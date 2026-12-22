// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// The game's own UI art for the omni-tool's rail (research/57; the owner, 2026-11-04: drawn with "ME1's screens, exactly"): once
// per process, on the game thread, the mod copies the Scaleform movies the rail is drawn from (the font library, the main wheel,
// the journal's, codex's, inventory's and character record's movies) out of the game's memory into
// %LOCALAPPDATA%\MEVR\gameart\<Package.Movie>.gfx, where the host reads them (core/gfx: their shapes drawn, their fonts made
// TrueType). Packages not loaded yet are loaded through the engine's own Object.DynamicLoadObject. The player's own game data on
// their own PC: never shipped, never committed. A file is rewritten only when its size changed. On ME2 it caches the game's power
// wheel (GUI_SF_ME2_PowerWheel.ME2_PowerWheel) for its power icons on our wheel (plugin/PowerIcons' GamePicture); on ME3 its
// power icons' movie (GUI_SF_PowerIcons.PowerIcons, the same use).
namespace mevr::game::game_art {

// Every mod tick (game thread); does its work once, a second into a level.
void Tick();
void Shutdown();
// For snapshots: what was cached.
std::string StatusJson();

} // namespace mevr::game::game_art
