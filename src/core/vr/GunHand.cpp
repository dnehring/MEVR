// SPDX-License-Identifier: MIT
#include "core/vr/GunHand.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::vr::gun_hand {

char const* EventName(Event event) {
    switch (event) {
    case Event::None: return "none";
    case Event::Draw: return "draw";
    case Event::Pass: return "pass";
    case Event::Back: return "back";
    case Event::DrawNothing: return "draw-nothing";
    }
    return "?";
}

void Machine::Reset() {
    *this = Machine{};
}

void Machine::Take(bool left) {
    left_ = left;
    drawWait_ = -1.0;
    candidate_ = -1;
    away_ = 0.0;
    gunWasDown_ = true;  // the catching grip is down: no let-go to see in the next sample
}

Step Machine::Update(Input const& in, Settings const& settings) {
    Step step;
    double const dt = std::isfinite(in.deltaSeconds) ? std::clamp(in.deltaSeconds, 0.0, 0.25) : 0.0;
    bool const freeNew = in.freeGripDown && !freeWasDown_;
    bool const gunReleased = !in.gunGripDown && gunWasDown_;
    freeWasDown_ = in.freeGripDown;
    gunWasDown_ = in.gunGripDown;
    away_ = in.weaponOut ? 0.0 : away_ + dt;
    auto const back = [&](Event why) {
        left_ = false;
        drawWait_ = -1.0;
        candidate_ = -1;
        step.event = why;
    };
    bool const settled = in.published == left_;
    // A draw by the free hand on its way: the weapon out ends it; let go (once the host has the new gun hand) or too long
    // without a weapon, it brought nothing.
    if (drawWait_ >= 0.0) {
        if (in.weaponOut) {
            drawWait_ = -1.0;
        } else {
            drawWait_ += dt;
            if ((settled && !in.gunGripDown && drawWait_ > 0.1) || drawWait_ > settings.drawWaitS) {
                back(Event::DrawNothing);
                step.gunInLeft = left_;
                return step;
            }
        }
    }
    // The gun away: the right hand again.
    if (left_ && !in.weaponOut && drawWait_ < 0.0 && away_ >= settings.revertS) {
        back(Event::Back);
        step.gunInLeft = left_;
        return step;
    }
    if (!settings.on || !in.eligible || !settled) {
        candidate_ = -1;
        step.gunInLeft = left_;
        return step;
    }
    if (!in.weaponOut && drawWait_ < 0.0) {
        if (candidate_ >= 0) {
            if (in.freeGripDown && in.freeSlot == candidate_ && !in.freeClaimed) {
                left_ = !left_;
                drawWait_ = 0.0;
                step.event = Event::Draw;
                step.slot = candidate_;
            }
            candidate_ = -1;
        } else if (freeNew && in.freeSlot >= 0 && !in.freeClaimed) {
            candidate_ = in.freeSlot;
        }
    } else {
        candidate_ = -1;
    }
    if (step.event == Event::None && in.weaponOut && gunReleased && in.supportHeld && in.freeGripDown) {
        left_ = !left_;
        step.event = Event::Pass;
    }
    step.gunInLeft = left_;
    return step;
}

} // namespace mevr::vr::gun_hand
