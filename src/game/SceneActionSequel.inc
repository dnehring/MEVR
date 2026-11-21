// SPDX-License-Identifier: MIT
// game/SceneAction's adapter for ME2 and ME3 (research/75-scene-actions.md section 4): a held scene is the sequels' moment
// (game/SequelConversationWorld: the cinematic mode's level matinee held in first person, ME1's worldMoments = view); its dip
// counter is the module's cut serial. Included by SceneAction.cpp only.
#include "game/SequelConversationWorld.hpp"

namespace mevr::game::scene_action {
namespace {

SceneFacts AdapterScene() {
    sequel_conversation_world::MomentFacts const m = sequel_conversation_world::Moment();
    SceneFacts s;
    s.on = m.on;
    s.held = m.held;
    s.serial = m.serial;
    s.sinceS = m.sinceS;
    s.withHim = m.withHim;
    s.frameValid = m.frameValid;
    s.frame = m.frame;
    s.cut = sequel_conversation_world::CutCount();
    return s;
}

bool AdapterSeeks() {
    return false;  // ME3: measured (research/75 section 7); ME2: not measured, the fast play-through is safe on both
}

sa::Game AdapterGame() {
#if defined(MEVR_GAME_LE2)
    return sa::Game::LE2;
#else
    return sa::Game::LE3;
#endif
}

} // namespace
} // namespace mevr::game::scene_action
