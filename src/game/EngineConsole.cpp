// SPDX-License-Identifier: MIT
#include "game/EngineConsole.hpp"

#include "core/Log.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Memory.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

namespace mevr::game::engine_console {
namespace {

constexpr char const* kConsoleCommand = "Engine.PlayerController.ConsoleCommand";
ue3::FunctionRef gConsoleCommandRef{kConsoleCommand, ue3::kEveryGame};
bool gToldNoFunction = false;
bool gToldNoMemory = false;
bool gToldParameters = false;

ue3::Function* FindConsoleCommand() {
    ue3::Function* const fn = gConsoleCommandRef.Get();
    if (fn == nullptr && !gToldNoFunction && ue3::runtime::Up()) {
        gToldNoFunction = true;
        log::Warn("console: Engine.PlayerController.ConsoleCommand not found: console commands are ignored");
    }
    return fn;
}

} // namespace

std::optional<std::string> RunOn(ue3::Object* pc, std::string const& command) {
    if (pc == nullptr) {
        return std::nullopt;
    }
    ue3::Function* const function = FindConsoleCommand();
    if (function == nullptr) {
        return std::nullopt;
    }
    if (!ue3::memory::Ready()) {
        if (!gToldNoMemory) {
            gToldNoMemory = true;
            log::Warn("console: the engine's allocator wasn't found (see the 'reflect:' lines): commands aren't run");
        }
        return std::nullopt;
    }
    ue3::Params parms(ue3::runtime::Get(), function);
    ue3::memory::OwnedString text(ue3::memory::Widen(command));
    if (!text.Valid() || !parms.Set("Command", text.Get()) || !parms.SetBool("bWriteToLog", false) ||
        !parms.Return<ue3::FString>()) {
        if (!gToldParameters) {
            gToldParameters = true;
            log::Warn("console: ConsoleCommand's parameters aren't (Command, bWriteToLog, a string ReturnValue): commands aren't run");
        }
        return std::nullopt;
    }
    ue3::runtime::Call(pc, function, parms);  // the native directly, never a generated wrapper
    ue3::FString returned = parms.Return<ue3::FString>().value_or(ue3::FString{});
    std::string output = ue3::memory::Narrow(returned);
    ue3::memory::FreeString(returned);
    return output;
}

bool RunCommand(std::string const& command, std::string* output) {
    ue3::Object* const pc = ue3::runtime::LocalPlayerController();
    std::optional<std::string> const printed = RunOn(pc, command);
    if (!printed) {
        return false;
    }
    if (output != nullptr) {
        *output = *printed;
    }
    return true;
}

} // namespace mevr::game::engine_console

namespace mevr::game::console_request {

bool RunCommand(std::string const& command, std::string* output) {
    return engine_console::RunCommand(command, output);
}

} // namespace mevr::game::console_request
