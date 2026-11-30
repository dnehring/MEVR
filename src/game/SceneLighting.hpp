// SPDX-License-Identifier: MIT
#pragma once

// The director's lighting of a conversation, withheld while the conversation is shown in the world (ME2 and ME3; LE1 has no such
// track). Their conversations carry a lighting track (SFXGame.BioEvtSysTrackLighting: per key the speaker's key and fill light
// scales, a rim light's colour and its yaw and pitch from the camera, bounced and wrap lighting) that relights a person for the
// director's camera at every shot. Seen from the player's place it is the same person relit every few seconds for a camera the
// player never looks through (the owner's ME2 report 2026-11-29, Jacob: "different textures or different lighting ... on a
// cadence"). While the hold lasts each such track is switched off by the engine's own flag (Engine.InterpTrack.bDisableTrack:
// the matinee skips a disabled track), and put back as it was when the hold ends. The people keep the light they stand in.
// Game thread.
namespace mevr::game::scene_lighting {

// Switches off every lighting track there is now (a GObjects walk, at most once a second; call it each tick while the hold
// lasts: a conversation's matinees can load after it began). `why` for the log.
void Hold(char const* why);
// The tracks this hold switched off, on again (those still alive).
void Release(char const* why);
bool Holding();

} // namespace mevr::game::scene_lighting
