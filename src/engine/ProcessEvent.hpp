// SPDX-License-Identifier: MIT
#pragma once

namespace mevr::hook {
class Context;
}

namespace mevr::ue3 {
struct Object;
struct Function;
}

namespace mevr::engine::process_event {

// Runs after the original UObject::ProcessEvent for the UFunction it was registered with.
// Out-parameters in `parms` can be modified here.
using Handler = void (*)(ue3::Object* context, ue3::Function* function, void* parms, void* result);

// Register handlers at startup or dynamically; the RCU dispatch table is read lock-free while hooked.
void AddPostHandler(ue3::Function* function, Handler handler);
// Drops entries whose streamed UFunction* has been unloaded (called on world change).
void PruneDead();
void ClearHandlers();

// A development trace (game/call_trace): sees every ProcessEvent (native code calling script) after it ran, before the
// handlers. Null: off.
using Observer = void (*)(ue3::Object* context, ue3::Function* function);
void SetObserver(Observer observer);

// The host's ProcessEvent hook (HostServices::setProcessEventCallback). With it, Install/Uninstall
// just set and clear the host's callback; without, the mod hooks ProcessEvent itself.
using SetHostCallback = void (*)(Handler callback);
void UseHost(SetHostCallback set);

bool Install(hook::Context& init);
// False: the mod's own hook couldn't be removed, so this DLL must stay loaded.
bool Uninstall(hook::Context& init);

} // namespace mevr::engine::process_event
