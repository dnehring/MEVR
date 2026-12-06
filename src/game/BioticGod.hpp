// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

// "I am a biotic god" mode (research/120; off by default, the same on ME1, ME2 and ME3, the player only; [BioticGod] on = 1, the
// main menu's Controls page, or `mevr bioticgod on`): the player's biotic cooldowns run cooldownSpeed times as fast, pistols' and
// shotguns' aim error is times aimErrorScale, a shotgun's pellet cone times pelletSpreadScale and Barrier protects barrierScale
// times as much. Each mechanic is one vr::biotic_god::Effect with each game's adapter (the fields it reads and writes); every
// value it changed goes back when the mode goes off, at a level change and when the mod unloads. Logs `biotic god:`. Game thread.
namespace mevr::game::biotic_god {

// The aim error's handler (a CallFunction post handler on the same function game/Sights rewrites: called after it, so it runs
// after it). False until the script packages have loaded.
bool TryStartup();
// Each mod tick in the level: the settings (re-read once a second), then each effect while the mode is on.
void Tick();
// The script-call hook is wanted (the mode on: the aim error's handler and ME1's Barrier come through it).
bool WantsScriptHook();
// `mevr bioticgod [status|on|off|set <key> <value>|clear|help]`: on, off and set hold for this session over the settings file
// (clear drops them).
std::string Console(std::string_view args);
// The snapshot's "bioticGod" object.
std::string StatusJson();
// Every value put back (unless the process is exiting) and the state forgotten (the mod unloads).
void Shutdown(bool exiting);

} // namespace mevr::game::biotic_god
