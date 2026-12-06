// SPDX-License-Identifier: MIT
#pragma once

#include <span>
#include <string>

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
//   - each person a track lit, and each of the scene's people, stands in the level's own light: the neutral light (key and fill
//     scales 1, no rim, the environment unlocked, the rim from the key, ME3's light rig none) written into the person's light
//     environment (Engine.BioDynamicLightEnvironmentComponent: its interpolated fields and bHasDirtyInterpProperties, as the
//     matinee writes them), again whenever it differs. Not the light the track kept from before its key (InitialLightingData):
//     that is the earlier scene's leftover (the owner, 2026-12-06: "custom lighting on each of the squad and NPCs ... incredibly
//     distracting"; 46 of 47 kept ME2 scenes had someone in it; docs/first-person-quality-block-plan.md section 4a);
//   - Watch logs a person's light whenever it changes (the measurement on every game; ME1 has no lighting track, so there it only
//     measures: research 20.1a).
// When the hold ends the tracks are on again and the people keep the level's light. On foot too (the owner, 2026-12-06): every
// person a lighting track touched this session, in a scene on the 3D screen as well, gets the neutral light on foot (OnFoot);
// the director's light is left alone only while a scene is shown on the screen. Game thread.
namespace mevr::game::scene_lighting {

// Switches off every lighting track there is now and gives the touched people and `people` the level's light (a GObjects walk
// at most once a second; call it each tick while the hold lasts: a conversation's matinees can load after it began). `why` for
// the log.
void Hold(char const* why, std::span<ue3::Object* const> people = {});
// The tracks this hold switched off, on again (those still alive). The people keep the level's light.
void Release(char const* why);
bool Holding();
// Not on foot and not held (a scene on the 3D screen, a cutscene): once a second, the people the live lighting tracks light are
// noted as touched; their light is left to the director.
void Survey();
// On foot (game mode 0), each tick: every person touched gets the neutral light back if theirs differs; for 10 s after a scene
// their light is logged as it changes (owner "on foot"). Writes nothing while a hold lasts.
void OnFoot();
// A person's light for a stance record: {"key": [r, g, b], "fill": [...], "rim": s, "from": "camera"|"key", "locked": b,
// "rig": b, "custom": b} (custom: not the neutral light), or "null".
std::string LightJson(ue3::Object* actor);
// The light of each of `people` (pawns or other actors) logged when it changes: key, fill, rim (scale, yaw, pitch, colour, aimed
// from the camera or the key), locked, and the environment's cinematic and exploration weights. Each tick while held is fine.
void Watch(std::span<ue3::Object* const> people, char const* owner);

} // namespace mevr::game::scene_lighting
