// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

// The squad's idle looks on every game (the owner, 2026-12-05: "like the elevator animations in me1, where they are looking
// around"; the rules are core/vr/SquadGaze): on foot, out of a fight and out of conversations and scenes, each squadmate near the
// player glances about on its own clock: at the player's eyes, at another squadmate or someone near, at a point round the room,
// or rests; a gaze the player holds on one of them is returned. Each glance goes to the game's own look-at chain (ME1's and ME2's
// BioPawn.SetLookAtTarget, ME3's SFXModule_LookAt.ChangeTarget; eyes, head, neck and chest share the turn as the game's looks do)
// at `[Squad] idleGazeRank`; a point round the room is a look-at target of the game's own kind (SFXGame.BioLookAtTarget), one per
// squadmate. The game's own looks win: a squadmate whose chain holds a target we did not give is left alone until it lets go.
// Everything we gave is taken back when it stands down. `[Squad] idleGaze = 1` turns it on (off by default until the owner's
// yes); `mevr gaze on|off|status` for this session. Logged as `squad gaze:`. Game thread.
namespace mevr::game::squad_gaze {

void Tick(double deltaSeconds);
// `mevr gaze [status | on | off | auto]`: auto goes back to the setting.
std::string Command(std::string_view args);
std::string StatusJson();
void Shutdown();

}  // namespace mevr::game::squad_gaze
