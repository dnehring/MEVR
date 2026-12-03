// SPDX-License-Identifier: MIT
#pragma once

namespace mevr::ue3 {
struct Object;
}

// The director's colour grade, left out of a conversation (or a moment) held in the world, on all three games. Each of a
// conversation's camera actors carries its own post-process (Engine.CameraActor.CamOverridePostProcess: the scene's highlights,
// mid-tones and shadows, desaturation, a colour lookup table, bloom, depth of field; animated per shot by the matinee), which the
// game's camera copies with its weight (Engine.Camera.CamPostProcessSettings, CamOverridePostProcessAlpha) at every update while it
// looks through one; the local player blends it over the world's post-process volume when the view is built. The held view only
// moves the camera's place, so the grade made for the director's lens stayed on the room seen from the player's eyes, changing at
// every cut and gone when the scene ended (the owner, 2026-12-02: "the color grading almost goes completely wild ... when the
// cutscene ended, the lighting reverted back to what it was in gameplay"). While the view is held the weight is written 0 after each
// camera update (before the view is built; the game writes it again at its next update, so nothing needs putting back): the room
// keeps its own grade, the post-process volume's at the player's place. [Cinematics] worldGrade = 1 keeps the director's.
// Game thread (the camera update's post-handler).
namespace mevr::game::director_grade {

// The camera's override weight written 0 if it has one; `owner` for the log (a new weight, a new shot, is logged once).
void LeaveOut(ue3::Object* camera, char const* owner);
// Writes this session (the snapshot's and the log's).
unsigned Writes();

} // namespace mevr::game::director_grade
