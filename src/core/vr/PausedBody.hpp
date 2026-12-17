// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>

// Whether the mod poses Shepard's body itself this tick (game/PausedBody). Pure: no engine, unit-tested.
//
// A paused game (WorldInfo.bPlayersOnly) still ticks the player on ME1 and ME2, so his mesh is posed each tick and the tracked
// hands go on. ME3's engine poses nobody then: the hands stood still behind its menu. The rule judges by what happens, not by
// the game: the writer wrote no pose of his since our last look for kStillTicks ticks in a row while the game is paused.
namespace mevr::vr::paused_body {

inline constexpr int kStillTicks = 2;

struct State {
    std::uint64_t seen = 0;  // the writer's count as we left it
    int still = 0;           // paused ticks in a row in which the game posed nothing
    bool posing = false;
};

// `writes`: the pose writer's count now. True: pose him this tick, then call Posed with the count after it.
inline bool Step(State& s, bool paused, bool driven, std::uint64_t writes) {
    bool const gamePosed = writes != s.seen;
    s.seen = writes;
    if (!paused || !driven || gamePosed) {
        s.still = 0;
        s.posing = false;
        return false;
    }
    if (s.still < kStillTicks) ++s.still;
    s.posing = s.still >= kStillTicks;
    return s.posing;
}

// Our own pose isn't the game's.
inline void Posed(State& s, std::uint64_t writes) { s.seen = writes; }

} // namespace mevr::vr::paused_body
