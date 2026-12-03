// SPDX-License-Identifier: MIT
#include "core/ik/BodySlots.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <string>

namespace mevr::ik::body_slots {
namespace {

bool On(Input const& input, int slot) {
    double const d = input.distance[slot];
    return std::isfinite(d) && d >= 0.0 && input.radius[slot] > 0.0 && input.weapon[slot] != Weapon::None;
}

} // namespace

char const* Name(Weapon weapon) {
    switch (weapon) {
    case Weapon::Pistol: return "pistol";
    case Weapon::Shotgun: return "shotgun";
    case Weapon::AssaultRifle: return "assault rifle";
    case Weapon::Sniper: return "sniper rifle";
    case Weapon::Smg: return "SMG";
    case Weapon::None: break;
    }
    return "none";
}

std::optional<Weapon> ParseWeapon(std::string_view text) {
    std::string lower;
    for (char c : text) {
        if (c != ' ' && c != '\t' && c != '_' && c != '-') {
            lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    if (lower == "pistol") return Weapon::Pistol;
    if (lower == "shotgun") return Weapon::Shotgun;
    if (lower == "rifle" || lower == "assault" || lower == "assaultrifle" || lower == "ar") return Weapon::AssaultRifle;
    if (lower == "sniper" || lower == "sniperrifle") return Weapon::Sniper;
    if (lower == "smg" || lower == "submachinegun") return Weapon::Smg;
    if (lower == "none" || lower == "off") return Weapon::None;
    return std::nullopt;
}

char const* Name(Action action) {
    switch (action) {
    case Action::None: return "none";
    case Action::Draw: return "draw";
    case Action::Holster: return "holster";
    case Action::Unavailable: return "unavailable";
    case Action::AlreadyHeld: return "already held";
    case Action::HolsterArmed: return "holster armed";
    case Action::HolsterCancelled: return "holster cancelled";
    case Action::Missed: return "missed";
    case Action::ReturnArmed: return "return armed";
    case Action::ReturnCancelled: return "return cancelled";
    case Action::Return: return "return";
    case Action::SwitchRefused: return "switch refused";
    }
    return "?";
}

char const* Name(SmgPlace place) {
    return place == SmgPlace::LowerBack ? "lowerBack" : "thighRight";
}

std::optional<SmgPlace> ParseSmgPlace(std::string_view text) {
    std::string lower;
    for (char c : text) {
        if (c != ' ' && c != '\t' && c != '_' && c != '-') {
            lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    if (lower == "thighright" || lower == "thigh") return SmgPlace::ThighRight;
    if (lower == "lowerback" || lower == "back" || lower == "smallofback") return SmgPlace::LowerBack;
    return std::nullopt;
}

Slot SmgSlot(SmgPlace place) {
    if (place == SmgPlace::LowerBack) {
        // The small of the back (lane SG, 2026-11-17, research/le2-vrik.md "The SMG at the small of the back"). The sequels'
        // own lower-back attach slot (EASlot_LowerBack: BioPawn.AttachSlots' Socket_06 on the LowerBack bone, the shotgun's in
        // both games) sits on Shepard's reference skeleton 0.10 m right of the spine, 0.20 m behind and 0.60 m below the eyes
        // (scaled to the 1.65 m eye height). Centred on the spine 6 cm further back, so that point and a hand flat on the
        // back are inside the zone, and its centre is 0.29 m from the pistol's right hip (more than both radii: the zones
        // never overlap; their exit margins do, as the two shoulders' zones do). Behind the body: a lost hand is kept here.
        return {"lowerBack", Weapon::Smg, {0.00, -0.60, -0.26}, 0.12};
    }
    // The SMG (lane WP, 2026-11-16, research/le2-vrik.md "A body slot for the SMG"): a one-hander like the pistol, so low
    // on the right side, but in front of the thigh: 0.36 m from the pistol's centre (both radii plus both exit margins),
    // 0.25 m from a right hand hanging relaxed at the side, clear of the low hip-fire hand and the belly rest, in front of
    // the body where inside-out headsets still track the controller. Smaller than the hip's zone so a hand passing to the
    // pistol doesn't brush it.
    return {"thighRight", Weapon::Smg, {0.08, -0.90, 0.15}, 0.12};
}

Slot SeatedSmgSlot(SmgPlace place) {
    if (place == SmgPlace::LowerBack) {
        // Seated a chair's back covers the small of the back: beside it, behind the right hip, 0.42 m from the raised
        // seated hip slot and 0.45 m from the seated right shoulder (all seated zones 0.20).
        return {"lowerBack", Weapon::Smg, {0.30, -0.48, -0.24}, 0.20};
    }
    return {"thighRight", Weapon::Smg, {0.15, -0.60, 0.55}, 0.20};  // over the right knee, in front of the raised hip slot
}

Layout DefaultLayout(SmgPlace smg) {
    Layout layout;
    layout.slots[0] = {"hipRight", Weapon::Pistol, {0.20, -0.62, -0.05}, 0.14};
    layout.slots[1] = {"shoulderRight", Weapon::AssaultRifle, {0.18, -0.08, -0.20}, 0.20};
    // A cross-draw at the left hip (2026-10-25): the belly slot (0, -0.50, +0.12) sat in front of the right hand's rest,
    // about 0.33 m from the pistol, and was entered a dozen times a session on the way to the hip.
    layout.slots[2] = {"hipLeft", Weapon::Shotgun, {-0.20, -0.62, 0.00}, 0.14};
    layout.slots[3] = {"shoulderLeft", Weapon::Sniper, {-0.18, -0.08, -0.20}, 0.20};
    layout.slots[kSmgSlot] = SmgSlot(smg);
    layout.smgPlace = smg;
    return layout;
}

Layout SeatedLayout(Layout const& standing) {
    Layout layout = standing;
    layout.eyeHeight = kReferenceEyeHeight;  // fixed meters, never the standing body's scale
    layout.slots[0].offset = {0.28, -0.42, 0.18};
    layout.slots[2].offset = {-0.28, -0.42, 0.18};
    layout.slots[1].offset = {0.28, -0.04, -0.14};
    layout.slots[3].offset = {-0.28, -0.04, -0.14};
    layout.slots[kSmgSlot].offset = SeatedSmgSlot(standing.smgPlace).offset;
    for (Slot& slot : layout.slots) slot.radius = 0.20;
    return layout;
}

Slot SeatedGrenadeSlot() {
    return {"grenade", Weapon::None, {-0.10, -0.18, 0.08}, 0.10};
}

double Scale(Layout const& layout) {
    double const scale = layout.eyeHeight / kReferenceEyeHeight;
    return std::isfinite(scale) ? std::clamp(scale, 0.5, 1.5) : 1.0;
}

Vec3 YawForward(double yaw) {
    return {-std::sin(yaw), 0.0, -std::cos(yaw)};
}

Vec3 YawRight(double yaw) {
    return {std::cos(yaw), 0.0, -std::sin(yaw)};
}

Vec3 NeutralEye(Vec3 headPosition, Quat headOrientation, double neckBack, double neckDown) {
    // The pivot in the head's own axes: behind (+Z) and below the eyes.
    Vec3 const neck = headPosition + Rotate(headOrientation, Vec3{0.0, -neckDown, neckBack});
    double const yaw = YawOf(headOrientation.x, headOrientation.y, headOrientation.z, headOrientation.w);
    return neck + YawForward(yaw) * neckBack + Vec3{0.0, neckDown, 0.0};
}

Vec3 SlotCenter(Frame const& frame, Slot const& slot, double scale) {
    Vec3 const o = slot.offset * scale;
    return frame.anchor + YawRight(frame.yaw) * o.x + Vec3{0.0, o.y, 0.0} + YawForward(frame.yaw) * o.z;
}

Vec3 Anchor::Update(Vec3 neutralEye, double deltaSeconds) {
    if (!initialized_ || !std::isfinite(y_)) {
        y_ = neutralEye.y;
        initialized_ = true;
    } else if (heightSeconds_ > 0.0) {
        double const k = 1.0 - std::exp(-std::max(deltaSeconds, 0.0) / heightSeconds_);
        y_ += (neutralEye.y - y_) * k;
    } else {
        y_ = neutralEye.y;
    }
    return {neutralEye.x, y_, neutralEye.z};
}

void Machine::Reset() {
    inSlot_ = -1;
    phase_ = Phase::Idle;
    armedSlot_ = -1;
    armedWeapon_ = Weapon::None;
    drawn_ = Weapon::None;
    returning_ = Weapon::None;
    returnLeft_ = 0.0;
    returnWaited_ = 0.0;
    returnAwaitsDraw_ = false;
    lastSlot_ = -1;
    sinceLeft_ = 1e9;
    lastSlotHolstered_ = false;
    earlyAge_ = -1.0;
    reachEmpty_ = false;
}

// gripHolds: a squeeze that takes `slot`'s gun: draws it, or takes the one that's out of it.
void Machine::SqueezeAt(int slot, Input const& input, Step& step) {
    Weapon const weapon = input.weapon[slot];
    step.slot = slot;
    step.weapon = weapon;
    if (input.held != Weapon::None && input.held == weapon) {
        step.action = Action::AlreadyHeld;
    } else if (input.available[slot] && input.switchLosesHeld) {
        step.action = Action::SwitchRefused;  // the weapon in hand stays: nothing on its way
    } else if (input.available[slot]) {
        step.action = Action::Draw;
        drawn_ = weapon;
    } else {
        step.action = Action::Unavailable;
    }
}

void Machine::UpdateHolding(Input const& input, Step& step) {
    auto const act = [&step](Action action, int slot, Weapon weapon) {
        step.action = action;
        step.slot = slot;
        step.weapon = weapon;
    };
    double const buffer = std::isfinite(input.grabBufferS) ? std::max(input.grabBufferS, 0.0) : 0.0;

    // A new squeeze: in a slot it takes that slot's gun (draws it, or takes the one that's out of
    // it); anywhere else it takes hold of whatever is out. Either way a return in progress is over.
    // The grab buffer: a squeeze just after the hand left a slot is taken as one in it (Late).
    if (input.newSqueeze) {
        bool const wasReturning = phase_ == Phase::Returning;
        Weapon const wasReturningGun = returning_;
        phase_ = Phase::Grab;
        drawn_ = Weapon::None;
        returning_ = Weapon::None;
        earlyAge_ = -1.0;
        int slot = inSlot_;
        if (slot < 0 && buffer > 0.0 && lastSlot_ >= 0 && sinceLeft_ <= buffer && !lastSlotHolstered_ && On(input, lastSlot_)) {
            slot = lastSlot_;
            step.buffered = Step::Buffered::Late;
            step.bufferedS = sinceLeft_;
        }
        if (slot >= 0) {
            SqueezeAt(slot, input, step);
        } else {
            if (wasReturning) {
                act(Action::ReturnCancelled, -1, wasReturningGun);
            } else if (step.nearby) {
                act(Action::Missed, -1, Weapon::None);
            }
            if (buffer > 0.0) {
                earlyAge_ = 0.0;  // the hand may get to a slot in a moment, the grip still held
            }
        }
        // The reach: a squeeze with nothing in hand (and none on its way) is a fist reaching for a holster for as long as it
        // is held, not only the buffer's 0.2 s (the owner, 2026-12-01: the grip held on the way to the hip drew nothing). A
        // refusal at a slot keeps reaching: the fist may go on to another.
        reachEmpty_ = buffer > 0.0 && input.held == Weapon::None && wasReturningGun == Weapon::None;
        if (reachEmpty_ && step.action == Action::Unavailable) {
            earlyAge_ = 0.0;
        }
    } else if (earlyAge_ >= 0.0) {
        // The grab buffer: a squeeze begun just before the hand reached a slot, still held, is taken there on arrival (Early).
        earlyAge_ += std::max(input.deltaSeconds, 0.0);
        bool const reaching = reachEmpty_ && input.held == Weapon::None;
        if (!input.gripDown || phase_ != Phase::Grab || (earlyAge_ > buffer && !reaching)) {
            earlyAge_ = -1.0;
        } else if (step.entered >= 0 && inSlot_ >= 0) {
            SqueezeAt(inSlot_, input, step);
            step.buffered = Step::Buffered::Early;
            step.bufferedS = earlyAge_;
            earlyAge_ = reaching && step.action == Action::Unavailable ? 0.0 : -1.0;
        }
    }

    // A squeeze that began while we weren't running, holding a gun that's out: it's held.
    if (phase_ == Phase::Idle && input.gripDown && input.gripKept && !input.newSqueeze && input.held != Weapon::None) {
        phase_ = Phase::Grab;
    }

    // The grip opens on a squeeze we saw: let go of the gun. At its own slot (or an empty one with
    // OwnOrEmptySlot) it's holstered now; elsewhere it goes back after the grace. A squeeze and
    // release between two steps acts on the squeeze first and on the release next step.
    if (!input.gripDown && phase_ == Phase::Grab && step.action == Action::None) {
        Weapon const gun = input.held != Weapon::None ? input.held : drawn_;  // a draw on its way counts
        phase_ = Phase::Idle;
        if (gun != Weapon::None && input.holster != Holster::Off) {
            bool const ownSlot = inSlot_ >= 0 && input.weapon[inSlot_] == gun;
            bool const emptySlot = inSlot_ >= 0 && !input.available[inSlot_] && input.holster == Holster::OwnOrEmptySlot;
            if (ownSlot || emptySlot) {
                lastSlotHolstered_ = true;  // put away here: a squeeze as the hand leaves isn't a draw from it again
            }
            if ((ownSlot || emptySlot) && input.held == gun && !input.trigger && !input.switching) {
                act(Action::Holster, inSlot_, gun);
            } else if (input.releaseGrace >= 0.0 || ownSlot || emptySlot) {
                // Let go at the gun's slot while drawing (the gun not out yet, or the switch still animating:
                // the game ignores TryHolster then) or firing: it goes back once that's over, with no grace
                // (where it was let go says what was meant). A new squeeze before then keeps it.
                phase_ = Phase::Returning;
                returning_ = gun;
                returnLeft_ = ownSlot || emptySlot ? 0.0 : std::max(input.releaseGrace, 0.0);
                returnWaited_ = 0.0;
                returnAwaitsDraw_ = input.held == Weapon::None;
                act(Action::ReturnArmed, inSlot_, gun);
            }
        }
        drawn_ = Weapon::None;
        return;
    }

    // The grace: it runs while the gun is out and the trigger isn't held.
    if (phase_ == Phase::Returning && step.action == Action::None) {
        if (input.held != Weapon::None && input.held != returning_) {
            act(Action::ReturnCancelled, -1, returning_);  // the gun changed
            phase_ = Phase::Idle;
        } else if (input.held == Weapon::None) {
            returnWaited_ += std::max(input.deltaSeconds, 0.0);
            if (!returnAwaitsDraw_ || returnWaited_ > kReturnWaitForDrawSeconds) {
                act(Action::ReturnCancelled, -1, returning_);  // put away already, or never came out
                phase_ = Phase::Idle;
            }
        } else if (input.trigger) {
            returnAwaitsDraw_ = false;
            step.returnWaitsForTrigger = true;  // never in the middle of a burst
        } else if (input.switching) {
            returnAwaitsDraw_ = false;
            step.returnWaitsForSwitch = true;  // TryHolster would be ignored mid-switch: wait for its end
        } else {
            returnAwaitsDraw_ = false;
            returnLeft_ -= std::max(input.deltaSeconds, 0.0);
            if (returnLeft_ <= 0.0) {
                act(Action::Return, -1, returning_);
                phase_ = Phase::Idle;
            }
        }
        if (phase_ == Phase::Idle) {
            returning_ = Weapon::None;
        }
    }
}

Step Machine::Update(Input const& given) {
    Step step;
    // A squeeze another gesture owns (Input::claimed) is never one at a slot, and stops a reach for one.
    Input input = given;
    if (input.claimed) {
        input.newSqueeze = false;
        earlyAge_ = -1.0;
        reachEmpty_ = false;
    }

    // Which slot the hand is in: stays in its slot until past radius + margin; otherwise the one
    // it's inside with the smallest distance / radius.
    int const before = inSlot_;
    if (!input.tracked) {
        inSlot_ = -1;
    } else {
        if (inSlot_ >= 0 && !(On(input, inSlot_) && input.distance[inSlot_] <= input.radius[inSlot_] + input.exitMargin)) {
            inSlot_ = -1;
        }
        if (inSlot_ < 0) {
            double best = std::numeric_limits<double>::infinity();
            for (int i = 0; i < kSlots; ++i) {
                if (On(input, i) && input.distance[i] <= input.radius[i]) {
                    double const ratio = input.distance[i] / input.radius[i];
                    if (ratio < best) {
                        best = ratio;
                        inSlot_ = i;
                    }
                }
            }
        }
    }
    if (inSlot_ != before) {
        step.left = before;
        step.entered = inSlot_;
    }
    step.nearby = inSlot_ >= 0;
    // The grab buffer's memory of the slot the hand was last in (a new visit forgets a put-away there).
    if (inSlot_ >= 0) {
        if (step.entered >= 0) {
            lastSlotHolstered_ = false;
        }
        lastSlot_ = inSlot_;
        sinceLeft_ = 0.0;
    } else {
        sinceLeft_ = std::min(sinceLeft_ + (std::isfinite(input.deltaSeconds) ? std::max(input.deltaSeconds, 0.0) : 0.0), 1e9);
    }
    for (int i = 0; input.tracked && i < kSlots; ++i) {
        step.nearby = step.nearby || (On(input, i) && input.distance[i] <= input.radius[i] + input.exitMargin);
    }

    // Switching between the two grip modes drops whatever was in progress.
    if (input.gripHolds != holds_) {
        int const keep = inSlot_;
        Reset();
        inSlot_ = keep;
        holds_ = input.gripHolds;
    }
    if (input.gripHolds) {
        UpdateHolding(input, step);
        return step;
    }

    auto const act = [&step](Action action, int slot, Weapon weapon) {
        step.action = action;
        step.slot = slot;
        step.weapon = weapon;
    };

    // A new squeeze: whatever came before is over (its release may have fallen between steps).
    if (input.newSqueeze) {
        phase_ = Phase::Idle;
        armedSlot_ = -1;
        armedWeapon_ = Weapon::None;
        if (inSlot_ >= 0) {
            Weapon const weapon = input.weapon[inSlot_];
            bool const ownSlot = input.held != Weapon::None && input.held == weapon;
            bool const emptySlot = input.held != Weapon::None && !input.available[inSlot_] &&
                input.holster == Holster::OwnOrEmptySlot;
            if (ownSlot || emptySlot) {
                if (input.holster == Holster::Off) {
                    act(Action::AlreadyHeld, inSlot_, weapon);
                    phase_ = Phase::Grab;
                } else {
                    act(Action::HolsterArmed, inSlot_, input.held);
                    phase_ = Phase::HolsterArmed;
                    armedSlot_ = inSlot_;
                    armedWeapon_ = input.held;
                }
            } else if (input.available[inSlot_] && input.switchLosesHeld) {
                act(Action::SwitchRefused, inSlot_, weapon);
                phase_ = Phase::Grab;
            } else if (input.available[inSlot_]) {
                act(Action::Draw, inSlot_, weapon);
                phase_ = Phase::Grab;
            } else {
                act(Action::Unavailable, inSlot_, weapon);
                phase_ = Phase::Grab;
            }
        } else if (step.nearby) {
            act(Action::Missed, -1, Weapon::None);
        }
    }

    // An armed holster is called off by leaving its slot, the trigger, or the gun changing.
    if (phase_ == Phase::HolsterArmed && (inSlot_ != armedSlot_ || input.trigger || input.held != armedWeapon_)) {
        if (step.action == Action::None) {
            act(Action::HolsterCancelled, armedSlot_, armedWeapon_);
        }
        phase_ = Phase::Grab;
    }

    if (!input.gripDown) {
        if (phase_ == Phase::HolsterArmed) {
            act(Action::Holster, armedSlot_, armedWeapon_);
        }
        phase_ = Phase::Idle;
        armedSlot_ = -1;
        armedWeapon_ = Weapon::None;
    }
    return step;
}

Slot BackGrabZone(Layout const& layout, bool left) {
    Slot const& shoulder = layout.slots[left ? 3 : 1];
    return {left ? "backLeft" : "backRight", Weapon::None, shoulder.offset, std::max(shoulder.radius, 0.20) + 0.04};
}

void BackGrab::Reset() {
    right_ = {};
    left_ = {};
    fired_ = false;
}

void BackGrab::StepHand(HandState& state, BackGrabHand const& hand, bool in, double dt, double buffer) {
    if (!hand.gripDown) {
        state = {};
        return;
    }
    state.gripAge = state.gripAge < 0.0 ? 0.0 : state.gripAge + dt;
    if (!in) {
        state.armedAge = -1.0;  // left its zone: arms again only with a new grip (or one within the buffer)
        return;
    }
    if (state.armedAge >= 0.0) {
        state.armedAge += dt;
    } else if (state.gripAge <= buffer) {
        state.armedAge = 0.0;  // closed here, or just before the hand got here
    }
}

BackGrabStep BackGrab::Update(BackGrabInput const& input) {
    BackGrabStep step;
    auto const inZone = [](BackGrabHand const& hand) {
        return hand.tracked && std::isfinite(hand.distance) && hand.distance >= 0.0 && hand.radius > 0.0 &&
            hand.distance <= hand.radius;
    };
    step.rightIn = inZone(input.right);
    step.leftIn = inZone(input.left);
    if (!input.carried) {
        Reset();
        return step;
    }
    double const dt = std::isfinite(input.deltaSeconds) ? std::max(input.deltaSeconds, 0.0) : 0.0;
    double const buffer = std::isfinite(input.bufferS) ? std::max(input.bufferS, 0.0) : 0.0;
    if (input.held) {
        // Out, or on its way: no draw and no claim, but the hands are followed and a pair armed now counts as having drawn,
        // so the squeeze that drew it can't draw it again the moment "held" drops for a tick (ME3's switch away from a rifle:
        // the game is switching before the heavy weapon is in hand; that drew it six times in 0.1 s on the fixture,
        // 2026-12-03). A grip opened or a hand gone from its zone ends the pair, as without a weapon.
        StepHand(right_, input.right, step.rightIn, dt, buffer);
        StepHand(left_, input.left, step.leftIn, dt, buffer);
        fired_ = right_.armedAge >= 0.0 && left_.armedAge >= 0.0;
        return step;
    }
    double const window = std::isfinite(input.windowS) ? std::max(input.windowS, 0.0) : 0.0;
    StepHand(right_, input.right, step.rightIn, dt, buffer);
    StepHand(left_, input.left, step.leftIn, dt, buffer);
    step.claims = step.rightIn && step.leftIn;
    bool const bothArmed = right_.armedAge >= 0.0 && left_.armedAge >= 0.0;
    if (!bothArmed) {
        fired_ = false;
        return step;
    }
    double const apart = std::abs(right_.armedAge - left_.armedAge);
    if (!fired_ && apart <= window) {
        fired_ = true;
        step.draw = true;
        step.apartS = apart;
    }
    return step;
}

bool KeepsLostHand(Layout const& layout, int slot) {
    return slot == kSmgSlot && layout.smgPlace == SmgPlace::LowerBack && layout.slots[kSmgSlot].weapon != Weapon::None &&
        layout.slots[kSmgSlot].radius > 0.0;
}

bool LostHand::Keeps(double seconds, double deltaSeconds) const {
    if (!have_ || !(seconds > 0.0)) {
        return false;
    }
    return std::max(lostSeconds_, 0.0) + std::max(deltaSeconds, 0.0) <= seconds;
}

Vec3 LostHand::Kept(Frame const& frame, double deltaSeconds) {
    lostSeconds_ = std::max(lostSeconds_, 0.0) + std::max(deltaSeconds, 0.0);
    return frame.anchor + YawRight(frame.yaw) * body_.x + Vec3{0.0, body_.y, 0.0} + YawForward(frame.yaw) * body_.z;
}

void LostHand::Tracked(Vec3 hand, Frame const& frame, bool keep) {
    lostSeconds_ = -1.0;
    have_ = keep;
    if (keep) {
        Vec3 const d = hand - frame.anchor;
        body_ = {Dot(d, YawRight(frame.yaw)), d.y, Dot(d, YawForward(frame.yaw))};
    }
}

void LostHand::Reset() {
    have_ = false;
    body_ = {};
    lostSeconds_ = -1.0;
}

namespace {

// `strength` 0.5 is the designed level; 1 doubles it (amplitudes clamp at 1).
float Scaled(double strength, double level) {
    if (!(strength > 0.0)) {
        return 0.0f;
    }
    return static_cast<float>(std::clamp(strength * 2.0 * level, 0.0, 1.0));
}

} // namespace

double Depth(double distance, double radius) {
    if (!(radius > 0.0) || !std::isfinite(distance) || distance < 0.0) {
        return 0.0;
    }
    return std::clamp(1.0 - distance / radius, 0.0, 1.0);
}

Buzz Contact(double depth, double strength, bool holding) {
    double const d = std::isfinite(depth) ? std::clamp(depth, 0.0, 1.0) : 0.0;
    Buzz buzz;
    // Felt at the edge (and in the hysteresis band), firm at the center; the frequency rises with it. The edge was 0.08 until
    // 2026-12-01: the owner, seated in ME2 with the hand at the hip slot's edge (contact 0.10-0.23), felt nothing there.
    buzz.amplitude = Scaled(strength, (0.17 + 0.22 * d) * (holding ? 0.5 : 1.0));
    buzz.frequency = static_cast<float>(70.0 + 130.0 * d);
    return buzz;
}

Buzz EnterEdge(double strength) {
    return {Scaled(strength, 0.55), 160.0f, 0.05f};  // 35 ms until 2026-12-01: too short to notice at the hip
}

Buzz DrawClick(double strength) {
    return {Scaled(strength, 0.9), 320.0f, 0.02f};
}

Buzz HolsterClick(double strength) {
    return {Scaled(strength, 0.65), 200.0f, 0.02f};
}

Buzz Refused(double strength) {
    return {Scaled(strength, 0.3), 60.0f, 0.12f};
}

Buzz BackCue(double strength) {
    return {Scaled(strength, 0.7), 240.0f, 0.04f};  // 40 ms each, 50 ms of quiet between at kBackCueGapS
}

void PulseTrain::Start(int pulses, double gapSeconds) {
    left_ = std::max(pulses, 0);
    gap_ = std::isfinite(gapSeconds) ? std::max(gapSeconds, 0.0) : 0.0;
    untilNext_ = 0.0;
}

bool PulseTrain::Step(double deltaSeconds) {
    if (left_ <= 0) {
        return false;
    }
    if (untilNext_ > 0.0) {
        untilNext_ -= std::isfinite(deltaSeconds) ? std::max(deltaSeconds, 0.0) : 0.0;
        if (untilNext_ > 1e-9) {
            return false;
        }
    }
    --left_;
    untilNext_ = gap_;
    return true;
}

void StandingHeight::Update(double eyeHeight, double deltaSeconds) {
    if (!(eyeHeight >= kMin && eyeHeight <= kMax)) {
        return;  // no floor, or not this player's eyes above it
    }
    if (!(value_ > 0.0)) {
        value_ = eyeHeight;
    } else if (eyeHeight > value_) {
        value_ += (eyeHeight - value_) * (1.0 - std::exp(-std::max(deltaSeconds, 0.0) / kRiseSeconds));
    }
}

void StandingHeight::Recenter(double eyeHeight) {
    if (eyeHeight >= kMin && eyeHeight <= kMax) {
        value_ = eyeHeight;
    }
}

} // namespace mevr::ik::body_slots
