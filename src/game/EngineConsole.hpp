// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>

namespace mevr::ue3 {
struct Object;
}

// Runtime console execution (Engine.PlayerController.ConsoleCommand) shared by production features
// (SystemSettings, GameVignette, DepthOfFieldHold, PowerWheel, Le2Traversal) and the dev console.request dispatcher.
namespace mevr::game::engine_console {

// Runs one UE3 console command on the local player controller (game thread).
// Returns false if no local player exists, ConsoleCommand isn't resolved, or FMemory isn't ready.
bool RunCommand(std::string const& command, std::string* output = nullptr);

// Runs one UE3 console command on an explicit player controller (game thread).
// Returns std::nullopt if ConsoleCommand couldn't be resolved or invoked.
std::optional<std::string> RunOn(ue3::Object* pc, std::string const& command);

} // namespace mevr::game::engine_console
