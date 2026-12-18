// SPDX-License-Identifier: MIT
#pragma once

#include "game/EngineConsole.hpp"

#include <string>

// The test loop's console (research/22): %LOCALAPPDATA%\MEVR\console.request holds console commands, one per line
// (e.g. "UMBRA OCCLUSIONCULLING"); the mod runs each through the local player's PlayerController.ConsoleCommand, as the
// game's own console would, and writes what they print to console.result (tools/console.ps1). For A/B tests without
// the game's console or a restart; works flat and in VR, wherever there is a local player. Game thread.
namespace mevr::game::console_request {

#if defined(MEVR_DEV_TOOLS)
// Looks for a request twice a second.
void Tick(float deltaSeconds);
#else
inline void Tick(float) {}
#endif

// One command through the local player's ConsoleCommand, now (game thread). False when there is no local player yet or
// the function isn't found; `output` gets what the command printed.
// Non-inline declaration (implemented in EngineConsole.cpp) so standalone unit tests can supply a mock.
bool RunCommand(std::string const& command, std::string* output);

} // namespace mevr::game::console_request
