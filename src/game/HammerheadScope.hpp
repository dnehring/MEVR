// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

// The Hammerhead's gun-camera zoom on its windshield (the owner, 2026-12-16: "Mako V2 style zoom"; docs/systems/mako.md "The
// Hammerhead"). Driving stays see-through; the right stick's click steps a magnified picture along the cannon's aim across the
// whole windshield (30, 12, 5 degrees, off, as ME1's Mako V2), the reticle over its centre. The picture's surface is the
// cockpit package's (v056: tools/hammerhead/scope, 20 HH56Scope rows sharing the HH56Scope material instance, the HH56Reticle);
// the mod gives that material its render target from a scene capture of its own (game/SceneCaptureRig) and sweeps the rows.
// Nothing runs without the v056 rows on the vehicle. Game thread.
namespace mevr::game::hammerhead_scope {

#if defined(MEVR_GAME_LE2)
void Tick(float deltaSeconds);
bool OpticsAvailable();                      // true while Hammerhead scope rows are active in the cockpit (claims R3)
void Stop(bool exiting);                     // the rows hidden, the capture destroyed
std::string Command(std::string_view args);  // `mevr hhscope [status|zoom [30|12|5|off]|lens <units>|on|off|auto]`
std::string Status();                        // one line for snapshots and the console
#endif

} // namespace mevr::game::hammerhead_scope
