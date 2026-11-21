// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/Traversal.hpp"

#include <string>
#include <string_view>

// A knockdown on foot in first person, every game (the owner's answer Q4 (a), 2026-11-21; research/76-no-authored-shepard.md section
// 9.2; the rules core/vr/Knockdown): the game ragdolls the player, runs his get-up, or runs a custom action that is done to him (ME2,
// ME3: a knockback, a stagger, a blow taken, a grab, a sync action he is the partner of), and his body mesh is hidden for the player
// under a dip from black, both hands pulsed; once he is up it is shown again under a dip. The view stays the game's. The dip goes
// through the traversal cue's blink (HostServices v40, plugin/TraversalCue; LE1's host draws it too since this lane). Game thread.
// Logs `knockdown:`; snapshot "mod"."knockdown"; `mevr knockdown [status | on | off | test <s> | actions | start <id> | ragdoll <s>]`.
namespace mevr::game::knockdown {

struct Link {
    bool vr = false;  // the host owns VR (the view head-tracked, controllers)
    void (*setCue)(vr::traversal::Cue const* cue) = nullptr;           // HostServices v40 (the dip)
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;  // HostServices v9
};

void Tick(float deltaSeconds, Link const& link);
// The body shown again if this module hid it (an unload; nothing called while the process exits).
void Shutdown(bool exiting);
std::string Console(std::string_view args);
std::string SnapshotJson();
void LogStats();

} // namespace mevr::game::knockdown
