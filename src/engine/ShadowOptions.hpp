// SPDX-License-Identifier: MIT
#pragma once

namespace mevr::hook {
class Context;
}

// ME1's shadows kept off at their source (research/62 "The shadows at their source", 2026-11-29; the owner: disable them
// for good instead of switching them off after every return). BioGamerProfile.ApplyGraphicsOptions (engine/Addresses.hpp
// kApplyGraphicsOptions) sets the live DynamicShadows and LightEnvironmentShadows switches, and the engine client's copy, from
// the profile's shadow option each time the game re-applies the options (a conversation, a cinematic, a menu). The pre-hook
// hands it a copy of the options with that option off. The saved profile is never changed (the game's options page still
// shows the player's choice, and uninstalling leaves nothing to restore). ME1 only: ME3's re-apply is a profile option read
// another way (research/62), ME2 has none.
namespace mevr::engine::shadow_options {

bool Install(hook::Context& init);
bool Uninstall(hook::Context& init, bool waitForCalls);
bool Installed();
// Re-applies the game did with the player's option on (cleared by us), and in all.
unsigned Cleared();
unsigned Calls();

}  // namespace mevr::engine::shadow_options
