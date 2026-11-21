// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

// Scene actions in the game (research/75-scene-actions.md; core vr::scene_action): in a held first-person scene whose running
// matinee is in the generated table, the matinee is held before Shepard's hand key, his body is the player's (arm IK on the
// controllers), the scene's own prop is taken from where it stands with a grip, and the gesture (the glass at the mouth, tilted,
// held) moves the matinee to its effect key; put down, the matinee runs on to its end, so everything after it is the game's own.
// B or no grab within offerS lets the authored animation play from where it was held. Every game compiles it; each game's
// adapter says what a held scene is (the sequels: game/SequelConversationWorld's moments; ME1: none yet, its adapter reports no
// held scene, so ME1 players see nothing of it). [SceneActions] in the settings file; console `mevr action ...`.
namespace mevr::game::scene_action {

struct Link {
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;                      // HostServices v9, or null
    void (*hapticHz)(int hand, float seconds, float amplitude, float frequencyHz) = nullptr;  // or null
};

// After the scene module's tick (game/SequelConversationWorld on the sequels).
void Tick(double deltaSeconds, Link const& link);
// Everything put back (the matinee resumed, the prop where it stood): the mod's unload.
void Shutdown();
// The held scene's matinee is an action's (held by it): the scene module holds this cinematic in first person even before a
// track moves Shepard (the matinee is held before his move).
bool Claimed();
// The player's arms are the controllers' in the held scene (not the scene's animation): arm IK and the head drive ask.
bool OwnsArms();
// `mevr action [status | on | off | auto | table | offer <kind> | grab [left|right] | complete | cancel]`.
std::string Console(std::string_view args);
// The snapshot's and the records' block (`"mod"."sceneAction"`, records' `player.sceneAction`): JSON, "null" when idle.
std::string Json();

} // namespace mevr::game::scene_action
