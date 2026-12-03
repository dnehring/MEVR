// SPDX-License-Identifier: MIT
#pragma once

// The scenes where someone acts on Shepard, on every game (the owner's answer Q4 (a), 2026-11-21; research/76-no-authored-shepard.md
// section 9): a held scene where another actor kisses, hugs, strikes or grabs him, or he falls, goes to the 3D screen, by the census
// kind (the generated table cw::OthersActOnPlayer, cw::MatineeActsOnPlayer, core/vr/ConversationWorld). The conversation modules ask
// the table themselves at a conversation's opening; this is their shared look at the level's playing matinees for the moments.
// Game thread; every engine read through ue3 (kEveryGame handles).

#include <string>

namespace mevr::game::acted_on {

// The path of a playing level matinee (SeqAct_Interp.bIsPlaying) of the table for `game` (1, 2 or 3), or empty. One pass over the
// object table: ask it when a moment would be held and at most once a second while one is.
std::string PlayingMatinee(int game);
// The path of a playing love scene's cutscene (cw::IsRomanceMatinee; the romance ride, 2026-12-02), or empty. One pass over the
// object table, as PlayingMatinee: at most twice a second, in the cinematic mode.
std::string PlayingRomanceMatinee(int game);
// The rule on (the default) or held in the world for this session (`mevr convo actedon off`: the broken run; never a setting).
bool On();
void SetOn(bool on);

} // namespace mevr::game::acted_on
