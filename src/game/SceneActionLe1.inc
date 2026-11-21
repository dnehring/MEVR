// SPDX-License-Identifier: MIT
// game/SceneAction's adapter for ME1 (research/75-scene-actions.md section 4): the census found no level matinee of the six
// gestures a use starts on ME1 (research/74), and the table has no LE1 row, so this adapter reports no held scene and the module
// never acts: ME1 players see nothing of it, and nothing in ME1's scene modules changes. A later ME1 row needs (research/75 "Adding
// a game"): AdapterScene() from game/ConversationWorld's moment (its gM: on, held, serial, the view with him, the held frame, the
// cut counter), the moment holding a claimed matinee (conversation_world's TickMoment asking scene_action::Claimed()), its arms
// given to the controllers (ME1's moments keep them there already), and scene_action::Tick called from the mod's LE1 tick.
// Included by SceneAction.cpp only.

namespace mevr::game::scene_action {
namespace {

SceneFacts AdapterScene() {
    return {};
}

bool AdapterSeeks() {
    return true;  // ME1's matinees are UE3's own (unverified: no ME1 row yet)
}

sa::Game AdapterGame() {
    return sa::Game::LE1;
}

} // namespace
} // namespace mevr::game::scene_action
