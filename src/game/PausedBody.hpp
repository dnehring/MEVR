// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// Shepard's body goes on following the player while the game is paused, on a game whose pause stops posing him (ME3: the pause
// menu on the omni-tool, the wheels; the owner, 2026-12-16: "the game actually pauses, so I can't use my hand to engage with the
// menu"). ME1 and ME2 pose him through their pause themselves, so nothing is done there (core/vr/PausedBody judges by the pose
// writer's count, not by the game). Posing is Engine.SkeletalMeshComponent.ForceSkelUpdate on his mesh: the pose hook then
// writes the arms, the torso and the fingers as in any tick, and what hangs on his arm (the omni-tool, the wrist screen's
// anchor, the fingertip that touches it) moves with it. The world stays paused and his animations don't advance.
//
// `mevr pose paused [on|off|auto]` (off: the broken run), logs `paused body:`. Game thread.
namespace mevr::game::paused_body {

// Once a game tick, after everything that publishes a pose, a finger or a screen.
void Tick();
std::string Command(std::string const& rest);
// The heartbeat's line (nothing while it never had to pose him).
void LogStats();

} // namespace mevr::game::paused_body
