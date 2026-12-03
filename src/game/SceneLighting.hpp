// SPDX-License-Identifier: MIT
#pragma once

#include <span>

namespace mevr::ue3 {
struct Object;
}

// The director's lighting of a conversation, withheld while the conversation is shown in the world (research/le2-conversations-
// in-world.md sections 20.1 and 20.1a). ME2's and ME3's conversations carry a lighting track (SFXGame.BioEvtSysTrackLighting: per
// key a person's key and fill light scales, a rim light's colour, scale and yaw and pitch from the camera, the cinematic lighting
// type; ME3's adds a light rig), one key at the start of each line, which relights the person for the director's camera: a tinted
// key light and a rim light aimed from a camera that cuts every few seconds (the owner's ME2 reports 2026-11-29 and 2026-12-02,
// Jacob: "different lighting ... on a cadence", "I didn't see any change"). While the hold lasts:
//   - each such track is switched off by the engine's own flag (Engine.InterpTrack.bDisableTrack: the matinee skips it), from the
//     conversation's first tick (switched off later, the first line's key had already set the light, which then stayed);
//   - each person a track had lit gets the light back that the track kept from before its key (the track instance's
//     InitialLightingData, the first seen per person in the hold), written into the person's light environment
//     (Engine.BioDynamicLightEnvironmentComponent: its interpolated fields and bHasDirtyInterpProperties, as the matinee writes
//     them); written again whenever it differs;
//   - Watch logs a person's light whenever it changes (the measurement on every game; ME1 has no lighting track, so there it only
//     measures: research 20.1a).
// Put back as they were when the hold ends (the tracks on again; the light the game's own reset gives). Game thread.
namespace mevr::game::scene_lighting {

// Switches off every lighting track there is now and keeps the people's light (a GObjects walk at most once a second; call it
// each tick while the hold lasts: a conversation's matinees can load after it began). `why` for the log.
void Hold(char const* why);
// The tracks this hold switched off, on again (those still alive).
void Release(char const* why);
bool Holding();
// The light of each of `people` (pawns or other actors) logged when it changes: key, fill, rim (scale, yaw, pitch, colour, aimed
// from the camera or the key), locked, and the environment's cinematic and exploration weights. Each tick while held is fine.
void Watch(std::span<ue3::Object* const> people, char const* owner);

} // namespace mevr::game::scene_lighting
