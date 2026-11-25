// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>

// Which hand holds the gun (research/89; the owner, 2026-11-24): the rules of game/GunHand, game-independent and tested
// offline (tests/GunHandTests.cpp). The hands are spoken of by role, as the host publishes them (core/vr/Handedness): the
// gun hand and the free hand; `gunInLeft` says which physical hand the gun hand is.
//   - The free hand draws: with the weapon away, a new squeeze of the free hand's grip at a holster with a weapon it
//     carries, still held there and taken by nothing else one tick later (the grenades, the voice radio, the power wheel
//     claim theirs first), makes that hand the gun hand. The host's next sample has it as the gun hand with its grip down,
//     which the pad mapping counts as a new squeeze, so the holsters draw at that slot as for any grab.
//   - The pass: with both hands on the gun (the support grip), the gun hand lets go of its grip: the hand still on the gun
//     keeps it and becomes the gun hand. The holsters' return of the let-go gun is cancelled by the new gun hand's squeeze
//     in the next sample.
//   - Back to the right: the gun away (holstered, put away by the game, a load) for `revertS` with no draw on its way. With
//     no gun the free hand is the left again and every control is where it always was.
//   - A draw by the free hand that brings no weapon (refused, or let go first) goes back to the right too.
// Nothing changes while the host hasn't published the last change yet (`published`), so no event fires twice.
namespace mevr::vr::gun_hand {

struct Settings {
    bool on = true;          // [Controls] eitherHand
    double revertS = 0.3;    // the gun away this long: back to the right hand
    double drawWaitS = 1.5;  // a draw by the free hand waits this long for the weapon to come out
};

struct Input {
    bool eligible = false;      // on foot, first person, tracked controllers, the holsters' slots live
    bool published = false;     // this tick's sample is in role order for the gun in the left (State::gunInLeft)
    bool weaponOut = false;     // a weapon is in the gun hand (or coming out)
    bool freeGripDown = false;  // the free hand's grip (latched)
    int freeSlot = -1;          // the holster the free hand is in, carrying its weapon (-1: none)
    bool freeClaimed = false;   // another feature has the free hand's squeeze
    bool gunGripDown = false;   // the gun hand's grip (latched)
    bool supportHeld = false;   // the free hand holds the gun (the support grip)
    double deltaSeconds = 0.0;
};

enum class Event : std::uint8_t {
    None,
    Draw,         // the free hand drew: it is the gun hand now (`slot`)
    Pass,         // the gun passed to the hand that was on it
    Back,         // the gun away: the right hand is the gun hand again
    DrawNothing,  // a draw by the free hand brought no weapon: back to the right
};
char const* EventName(Event event);

struct Step {
    bool gunInLeft = false;  // what the host should publish
    Event event = Event::None;
    int slot = -1;
};

class Machine {
public:
    Step Update(Input const& in, Settings const& settings);
    bool GunInLeft() const { return left_; }
    bool DrawWaiting() const { return drawWait_ >= 0.0; }
    // The gun was caught by a hand (core/ik/GunToss): that physical hand is the gun hand now; no draw waits.
    void Take(bool left);
    void Reset();

private:
    bool left_ = false;
    bool freeWasDown_ = true;  // a squeeze held when the machine starts is not a new one
    bool gunWasDown_ = false;
    int candidate_ = -1;       // a new free squeeze at a holster, waiting one tick for another feature's claim
    double drawWait_ = -1.0;   // >= 0: a draw by the free hand on its way (seconds)
    double away_ = 0.0;        // seconds the weapon has been away
};

} // namespace mevr::vr::gun_hand
