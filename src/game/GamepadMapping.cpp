// SPDX-License-Identifier: GPL-3.0-only
#include "game/GamepadMapping.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>

namespace mevr::game::gamepad {
namespace {

constexpr float kGripOn = 0.6f;
constexpr float kGripOff = 0.4f;

SHORT ToAxis(float value) {
    float const clamped = std::clamp(value, -1.0f, 1.0f);
    return static_cast<SHORT>(std::lround(clamped * 32767.0f));
}

BYTE ToTrigger(float value) {
    return static_cast<BYTE>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

bool Latch(bool& latched, float squeeze) {
    latched = latched ? squeeze > kGripOff : squeeze >= kGripOn;
    return latched;
}

// The stick pair pushed further from center.
void Stronger(SHORT ax, SHORT ay, SHORT bx, SHORT by, SHORT& outX, SHORT& outY) {
    long long const a = static_cast<long long>(ax) * ax + static_cast<long long>(ay) * ay;
    long long const b = static_cast<long long>(bx) * bx + static_cast<long long>(by) * by;
    outX = a >= b ? ax : bx;
    outY = a >= b ? ay : by;
}

} // namespace

// Adapted from Overlord (Aeka0, GPL-3.0): see the note at its declaration in GamepadMapping.hpp and NOTICE.md.
LeftGrip UpdateSupportGrip(SupportGrip& grip, bool gripDown, SupportInput const& input) {
    bool const available = std::isfinite(input.distance) && input.distance >= 0.0f && std::isfinite(input.acquire) &&
        std::isfinite(input.release) && input.acquire > 0.0f && input.release >= input.acquire;
    if (!gripDown) {
        grip.engaged = false;
        grip.shoulder = false;
        grip.armed = true;
        return LeftGrip::Open;
    }
    if (grip.armed) {  // a new squeeze: on the foregrip, or the shoulder button
        grip.armed = false;
        grip.engaged = available && input.distance <= input.acquire;
        grip.shoulder = !grip.engaged;
        return grip.engaged ? LeftGrip::Support : LeftGrip::Shoulder;
    }
    if (grip.engaged) {
        if (!available || input.distance > input.release) {
            grip.engaged = false;  // let go; nothing more until the grip opens
            return LeftGrip::Held;
        }
        return LeftGrip::Support;
    }
    return grip.shoulder ? LeftGrip::Shoulder : LeftGrip::Held;
}

char const* Name(RbSource source) {
    switch (source) {
    case RbSource::RightStickClick: return "the right stick click";
    case RbSource::Y: return "Y";
    case RbSource::X: return "X";
    case RbSource::B: return "B";
    case RbSource::None: break;
    }
    return "nothing (no RB)";
}

bool RbFromStickClick(RbClick& s, RbClickInput const& in) {
    using Phase = RbClick::Phase;
    bool const pressed = in.click && !s.down;
    s.down = in.click;
    bool const deflected = std::abs(in.stickX) > kRbStickCentered || std::abs(in.stickY) > kRbStickCentered;
    bool const clock = in.nowMs != 0;
    if (pressed) {
        // Halcyon counts every R3 press it sees (the host hides the chords' clicks from it): two
        // within kRbDoubleClickMs are its recenter, and the pair is used up.
        bool const counted = !in.reserved && !in.otherClick;
        bool const second = clock && counted && s.lastPressMs != 0 && in.nowMs - s.lastPressMs <= kRbDoubleClickMs;
        if (counted && clock) {
            s.lastPressMs = second ? 0 : in.nowMs;
        }
        if (!in.enabled || second || in.reserved || in.otherClick || deflected) {
            s.phase = Phase::Ignored;  // also drops a tap still waiting for the window to pass
        } else {
            s.phase = clock ? Phase::Pending : Phase::Held;
            s.pressMs = in.nowMs;
        }
    }
    switch (s.phase) {
    case Phase::Pending:
        if (in.otherClick || in.reserved) {
            s.phase = Phase::Ignored;
        } else if (!in.click) {
            s.phase = Phase::TapWait;
        } else if (in.nowMs - s.pressMs >= kRbCommitMs) {
            s.phase = Phase::Held;
        }
        break;
    case Phase::Held:
        if (!in.click) {
            s.phase = Phase::Idle;
        } else if (in.otherClick || in.reserved) {
            s.phase = Phase::Ignored;  // a chord after all: let go of RB
        }
        break;
    case Phase::TapWait:
        if (in.nowMs - s.pressMs > kRbDoubleClickMs) {
            s.phase = Phase::Tap;
            s.tapUntilMs = in.nowMs + kRbTapMs;
        }
        break;
    case Phase::Tap:
        if (in.nowMs >= s.tapUntilMs) {
            s.phase = Phase::Idle;
        }
        break;
    case Phase::Ignored:
        if (!in.click) {
            s.phase = Phase::Idle;
        }
        break;
    case Phase::Idle:
        break;
    }
    return s.phase == Phase::Held || s.phase == Phase::Tap;
}

PowerHoldStep PowerHoldFromStickClick(PowerHold& s, RbClickInput const& in) {
    using Phase = PowerHold::Phase;
    PowerHoldStep step;
    bool const pressed = in.click && !s.down;
    s.down = in.click;
    if (pressed) {
        // Counted like RbFromStickClick counts them for Halcyon's double-click recenter.
        bool const counted = !in.reserved && !in.otherClick;
        bool const second = in.nowMs != 0 && counted && s.lastPressMs != 0 && in.nowMs - s.lastPressMs <= kRbDoubleClickMs;
        if (counted && in.nowMs != 0) {
            s.lastPressMs = second ? 0 : in.nowMs;
        }
        bool const deflected = std::abs(in.stickX) > kRbStickCentered || std::abs(in.stickY) > kRbStickCentered;
        if (s.phase == Phase::Open) {
            // The wheel stays up after its press (the owner, 2026-11-29: steering it while holding the click doesn't work):
            // the next click closes it, and counts toward no double-click.
            step.close = true;
            s.phase = Phase::Ignored;
            s.lastPressMs = 0;
        } else if (!in.enabled || in.nowMs == 0 || second || in.reserved || in.otherClick || deflected) {
            s.phase = Phase::Ignored;
        } else {
            s.phase = Phase::Pending;
            s.pressMs = in.nowMs;
        }
    }
    switch (s.phase) {
    case Phase::Pending:
        if (in.otherClick || in.reserved || in.nowMs == 0) {
            s.phase = Phase::Ignored;
        } else if (!in.click) {
            s.phase = Phase::TapWait;  // a tap: it opens once no second click comes (that pair is the recenter)
        } else if (in.nowMs - s.pressMs >= kPowerHoldMs) {
            s.phase = Phase::Open;
            step.open = true;
        }
        break;
    case Phase::TapWait:
        if (!in.enabled || in.reserved || in.otherClick || in.nowMs == 0) {
            s.phase = Phase::Idle;
        } else if (in.nowMs - s.pressMs > kRbDoubleClickMs) {
            s.phase = Phase::Open;
            step.open = true;
        }
        break;
    case Phase::Open:
        break;  // up until the next click (or the game closes it: ClosedByGame)
    case Phase::Ignored:
        if (!in.click) {
            s.phase = Phase::Idle;
        }
        break;
    case Phase::Idle:
        break;
    }
    return step;
}

bool RecenterFromStickClick(RecenterClick& s, RbClickInput const& in) {
    bool const pressed = in.click && !s.down;
    s.down = in.click;
    if (!in.enabled || in.nowMs == 0) {
        s.lastPressMs = 0;
        return false;
    }
    if (!pressed || in.reserved || in.otherClick) {
        return false;  // a chord's click is no click of a double-click (as RbFromStickClick's counting)
    }
    bool const second = s.lastPressMs != 0 && in.nowMs - s.lastPressMs <= kRbDoubleClickMs;
    s.lastPressMs = second ? 0 : in.nowMs;
    return second;
}

PowerWheelClose WatchPowerWheel(PowerWheelWatch& w, PowerHoldStep const& step, bool asked, bool wheelOpen, bool click,
    std::uint64_t nowMs) {
    if (step.open && asked) {
        w.asked = true;
        w.opened = false;
        w.lateUntilMs = 0;
    }
    if (w.asked && wheelOpen) {
        w.opened = true;
    }
    if (step.close && w.asked) {
        bool const everOpen = w.opened;
        w.asked = false;
        w.opened = false;
        if (wheelOpen) {
            return PowerWheelClose::AtRelease;
        }
        // Never open on this hold: the game may open it yet. One seen open and shut since stays shut (the game closed it).
        w.lateUntilMs = !everOpen && nowMs != 0 ? nowMs + kPowerLateMs : 0;
        return PowerWheelClose::None;
    }
    if (w.lateUntilMs != 0) {
        if (click || nowMs >= w.lateUntilMs) {
            w.lateUntilMs = 0;  // a new press is the player's own; or the time is up
        } else if (wheelOpen) {
            w.lateUntilMs = 0;
            return PowerWheelClose::Late;
        }
    }
    return PowerWheelClose::None;
}

StickChordStep UpdateStickChord(StickChord& c, bool leftClick, bool rightClick, std::uint64_t nowMs) {
    StickChordStep step;
    bool const anyBefore = c.left || c.right;
    bool const anyNow = leftClick || rightClick;
    if (!anyBefore && anyNow) {  // a new sequence
        c.firstPressMs = nowMs;
        c.bothSinceMs = 0;
        c.both = c.joined = c.held = false;
    }
    if (leftClick && rightClick) {
        if (c.bothSinceMs == 0) {
            c.bothSinceMs = nowMs;
            if (!c.both) {
                c.both = true;
                c.joined = nowMs - c.firstPressMs <= kStickJoinMs;
            }
        }
        if (!c.held && nowMs - c.bothSinceMs >= kStickHoldMs) {
            c.held = true;
            step.hold = true;
        }
    } else {
        c.bothSinceMs = 0;
    }
    if (anyBefore && !anyNow) {
        step.tap = c.both && c.joined && !c.held && nowMs - c.firstPressMs <= kStickTapMs;
        c.both = c.joined = c.held = false;
    }
    c.left = leftClick;
    c.right = rightClick;
    return step;
}

void HoldCloseLatch(CloseLatch& latch) {
    latch.buttons = 0xFFFF;
    latch.leftTrigger = true;
    latch.rightTrigger = true;
}

bool ApplyCloseLatch(CloseLatch& latch, XINPUT_GAMEPAD& pad) {
    latch.buttons = static_cast<WORD>(latch.buttons & pad.wButtons);
    latch.leftTrigger = latch.leftTrigger && pad.bLeftTrigger >= kCloseLatchTriggerOff;
    latch.rightTrigger = latch.rightTrigger && pad.bRightTrigger >= kCloseLatchTriggerOff;
    pad.wButtons = static_cast<WORD>(pad.wButtons & ~latch.buttons);
    if (latch.leftTrigger) {
        pad.bLeftTrigger = 0;
    }
    if (latch.rightTrigger) {
        pad.bRightTrigger = 0;
    }
    return latch.buttons != 0 || latch.leftTrigger || latch.rightTrigger;
}

bool HoldForWheel(WheelHold& hold, bool down, bool onFoot, std::uint64_t nowMs) {
    if (down && !hold.down && onFoot && nowMs != 0) {
        hold.holding = true;
        hold.pressMs = nowMs;
    }
    hold.down = down;
    if (hold.holding && (!onFoot || nowMs < hold.pressMs || nowMs - hold.pressMs >= kWheelHoldMaxMs)) {
        hold.holding = false;  // the wheel is up (or something else took the mode), or it never came
    }
    return down || hold.holding;
}

bool GateClick(ClickGate& g, bool click, bool otherClick, std::uint64_t nowMs) {
    using Phase = ClickGate::Phase;
    bool const pressed = click && !g.down;
    g.down = click;
    if (nowMs == 0) {
        g.phase = click ? Phase::Pass : Phase::Idle;
        return click;
    }
    if (pressed) {
        g.phase = otherClick ? Phase::Blocked : Phase::Pending;
        g.pressMs = nowMs;
    }
    switch (g.phase) {
    case Phase::Pending:
        if (otherClick) {
            g.phase = Phase::Blocked;  // the both-sticks chord: never L3
        } else if (!click) {
            g.phase = Phase::Pulse;    // a quick click alone: L3 now, briefly
            g.pulseUntilMs = nowMs + kRbTapMs;
        } else if (nowMs - g.pressMs >= kStickJoinMs) {
            g.phase = Phase::Pass;
        }
        break;
    case Phase::Pass:
        if (!click) {
            g.phase = Phase::Idle;
        } else if (otherClick) {
            g.phase = Phase::Blocked;  // the right click joined late: L3 lets go and doesn't come back
        }
        break;
    case Phase::Pulse:
        if (nowMs >= g.pulseUntilMs) {
            g.phase = Phase::Idle;
        }
        break;
    case Phase::Blocked:
        if (!click) {
            g.phase = Phase::Idle;
        }
        break;
    case Phase::Idle:
        break;
    }
    return g.phase == Phase::Pass || g.phase == Phase::Pulse;
}

bool CrouchClickToggle(CrouchClick& state, bool click, bool otherClick, std::uint64_t nowMs) {
    bool const pass = GateClick(state.gate, click, otherClick, nowMs);
    bool const toggle = pass && !state.passed;
    state.passed = pass;
    return toggle;
}

char const* Name(WheelStick stick) {
    switch (stick) {
    case WheelStick::Right: return "the right stick";
    case WheelStick::Left: return "the left stick";
    case WheelStick::Either: return "either stick";
    }
    return "?";
}

std::uint64_t ToFlags64(Options const& options) {
    std::uint32_t const lo =
           (options.leftTrigger ? kFlagLeftTrigger : 0u) | (options.supportAims ? kFlagSupportAims : 0u) |
           (options.gripShoulder ? kFlagGripShoulder : 0u) | (options.leftTriggerShoulder ? kFlagLeftTriggerShoulder : 0u) |
           (options.rightGripFree ? kFlagRightGripFree : 0u) | (options.rightGripHolds ? kFlagRightGripHolds : 0u) |
           (options.nativeWheel ? kFlagNativeWheel : 0u) |
           (options.wheelPressA ? kFlagWheelPressA : 0u) |
           (options.meleeButton ? 0u : kFlagNoMeleeButton) | (options.grenadeButton ? 0u : kFlagNoGrenadeButton) |
           (options.modTurns ? kFlagModTurns : 0u) | (options.handWalk ? kFlagHandWalk : 0u) |
           (options.makoDrive ? kFlagMakoDrive : 0u) | (options.makoLever ? kFlagMakoLever : 0u) | (options.makoStick ? kFlagMakoStick : 0u) |
           (options.cockpitLook ? kFlagCockpitLook : 0u) | (options.physicalCrouch ? kFlagPhysicalCrouch : 0u) |
           (options.powerWheel ? kFlagPowerWheel : 0u) | (options.modPowerHold ? kFlagModPowerHold : 0u) |
           (options.squadPlace ? kFlagSquadPlace : 0u) | (options.handPowerWheel ? kFlagHandPowerWheel : 0u) |
           (options.modCrouchClick ? kFlagModCrouchClick : 0u) | (options.modOwnsY ? kFlagModOwnsY : 0u) |
           (options.bAsGameY ? kFlagBAsGameY : 0u) | (options.squadPowers ? kFlagSquadPowers : 0u) |
           ((static_cast<std::uint32_t>(options.wheelStick) << kWheelStickShift) & kWheelStickMask) |
           ((static_cast<std::uint32_t>(options.rbSource) << kRbSourceShift) & kRbSourceMask);
    std::uint64_t hi = 0;
    if (options.vehicleOpticsR3) hi |= kFlagVehicleOpticsR3;
    if (options.vehicleHotas) hi |= kFlagVehicleHotas;
    return static_cast<std::uint64_t>(lo) | hi;
}

std::uint32_t ToFlags(Options const& options) {
    return static_cast<std::uint32_t>(ToFlags64(options) & 0xFFFFFFFFull);
}

Options FromFlags64(float distance, float acquire, float release, std::uint64_t flags) {
    Options options;
    options.leftTrigger = (flags & kFlagLeftTrigger) != 0;
    options.supportAims = (flags & kFlagSupportAims) != 0;
    options.gripShoulder = (flags & kFlagGripShoulder) != 0;
    options.leftTriggerShoulder = (flags & kFlagLeftTriggerShoulder) != 0;
    options.rightGripFree = (flags & kFlagRightGripFree) != 0;
    options.rightGripHolds = (flags & kFlagRightGripHolds) != 0;
    options.nativeWheel = (flags & kFlagNativeWheel) != 0;
    options.wheelPressA = (flags & kFlagWheelPressA) != 0;
    options.meleeButton = (flags & kFlagNoMeleeButton) == 0;
    options.grenadeButton = (flags & kFlagNoGrenadeButton) == 0;
    options.modTurns = (flags & kFlagModTurns) != 0;
    options.handWalk = (flags & kFlagHandWalk) != 0;
    options.makoDrive = (flags & kFlagMakoDrive) != 0;
    options.makoLever = (flags & kFlagMakoLever) != 0;
    options.makoStick = (flags & kFlagMakoStick) != 0;
    options.cockpitLook = (flags & kFlagCockpitLook) != 0;
    options.physicalCrouch = (flags & kFlagPhysicalCrouch) != 0;
    options.powerWheel = (flags & kFlagPowerWheel) != 0;
    options.handPowerWheel = (flags & kFlagHandPowerWheel) != 0;
    options.modPowerHold = (flags & kFlagModPowerHold) != 0;
    options.squadPlace = (flags & kFlagSquadPlace) != 0;
    options.modCrouchClick = (flags & kFlagModCrouchClick) != 0;
    options.modOwnsY = (flags & kFlagModOwnsY) != 0;
    options.bAsGameY = (flags & kFlagBAsGameY) != 0;
    options.squadPowers = (flags & kFlagSquadPowers) != 0;
    options.vehicleOpticsR3 = (flags & kFlagVehicleOpticsR3) != 0;
    options.vehicleHotas = (flags & kFlagVehicleHotas) != 0;
    std::uint32_t const stick = static_cast<std::uint32_t>((flags & kWheelStickMask) >> kWheelStickShift);
    options.wheelStick = stick <= static_cast<std::uint32_t>(WheelStick::Either) ? static_cast<WheelStick>(stick) : WheelStick::Right;
    std::uint32_t const source = static_cast<std::uint32_t>((flags & kRbSourceMask) >> kRbSourceShift);
    options.rbSource = source <= static_cast<std::uint32_t>(RbSource::B) ? static_cast<RbSource>(source) : RbSource::None;
    options.support = {distance, acquire, release};
    return options;
}

Options FromFlags(float distance, float acquire, float release, std::uint32_t flags) {
    return FromFlags64(distance, acquire, release, static_cast<std::uint64_t>(flags));
}

XINPUT_GAMEPAD FromControllers(vr::controllers::State const& state, Latches& latches) {
    return FromControllers(state, latches, Options{});
}

XINPUT_GAMEPAD FromControllers(vr::controllers::State const& input, Latches& latches, Options const& options) {
    // The game's weapon wheel held by the left trigger (nativeWheel): everything in use while it's held stays kept from the
    // game until released or centred, so the stick that steered it doesn't turn the view once it closes.
    auto const pushed = [](float x, float y) { return x * x + y * y > kSquadStickCentred * kSquadStickCentred; };
    std::uint8_t const active = static_cast<std::uint8_t>((pushed(input.left.stickX, input.left.stickY) ? kSquadLeftStick : 0) |
        (pushed(input.right.stickX, input.right.stickY) ? kSquadRightStick : 0) | (input.right.primary ? kSquadA : 0) |
        (input.right.secondary ? kSquadB : 0) | (input.left.stickClick ? kSquadL3 : 0) | (input.right.stickClick ? kSquadR3 : 0));
    latches.squadHeld = options.nativeWheel ? active : static_cast<std::uint8_t>(latches.squadHeld & active);
    // The Mako's drive stick held: the thumbstick is the turret's, and stays so until centred after the hand lets go.
    if (options.makoStick && (active & kSquadRightStick) != 0) {
        latches.squadHeld = static_cast<std::uint8_t>(latches.squadHeld | kSquadRightStick);
    }
    // The game's own weapon wheel: one stick steers it (as the game's right stick), once it has been
    // centred since the wheel opened; nothing else of the sticks, B or the clicks reaches the game.
    float steerX = 0.0f;
    float steerY = 0.0f;
    if (options.nativeWheel) {
        bool const left = options.wheelStick == WheelStick::Left ||
            (options.wheelStick == WheelStick::Either &&
                input.left.stickX * input.left.stickX + input.left.stickY * input.left.stickY >
                    input.right.stickX * input.right.stickX + input.right.stickY * input.right.stickY);
        steerX = left ? input.left.stickX : input.right.stickX;
        steerY = left ? input.left.stickY : input.right.stickY;
        if (!latches.wheelWas) {
            latches.wheelArmed = false;
        }
        if (!pushed(steerX, steerY)) {
            latches.wheelArmed = true;
        }
    }
    latches.wheelWas = options.nativeWheel;
    std::uint8_t const block = options.nativeWheel
        ? static_cast<std::uint8_t>(kSquadLeftStick | kSquadRightStick | kSquadB | kSquadL3 | kSquadR3)
        : latches.squadHeld;
    vr::controllers::State state = input;
    if ((block & kSquadLeftStick) != 0) {
        state.left.stickX = state.left.stickY = 0.0f;
    }
    if ((block & kSquadRightStick) != 0) {
        state.right.stickX = state.right.stickY = 0.0f;
    }
    if ((block & kSquadA) != 0) {
        state.right.primary = false;
    }
    if ((block & kSquadB) != 0) {
        state.right.secondary = false;
    }
    if ((block & kSquadL3) != 0) {
        state.left.stickClick = false;
    }
    if ((block & kSquadR3) != 0) {
        state.right.stickClick = false;
    }
    // The power wheel's controls, all on the left hand: what is in use while it's open stays its own until released.
    std::uint8_t const leftActive = static_cast<std::uint8_t>((pushed(input.left.stickX, input.left.stickY) ? kPowerLeftStick : 0) |
        (input.left.stickClick ? kPowerL3 : 0) | (input.left.primary ? kPowerX : 0) |
        (input.left.trigger > kPowerPressed ? kPowerLeftTrigger : 0) | (input.left.squeeze > kPowerPressed ? kPowerLeftGrip : 0));
    latches.powerHeld = options.powerWheel ? leftActive : static_cast<std::uint8_t>(
        (latches.powerHeld & leftActive) | (options.handPowerWheel ? (leftActive & kPowerX) : 0));
    std::uint8_t const powerBlock = options.powerWheel ? kPowerAll : latches.powerHeld;
    if ((powerBlock & kPowerLeftStick) != 0) {
        state.left.stickX = state.left.stickY = 0.0f;
    }
    if ((powerBlock & kPowerL3) != 0) {
        state.left.stickClick = false;
    }
    if ((powerBlock & kPowerX) != 0) {
        state.left.primary = false;
    }
    if ((powerBlock & kPowerLeftTrigger) != 0) {
        state.left.trigger = 0.0f;
    }
    if ((powerBlock & kPowerLeftGrip) != 0) {
        state.left.squeeze = 0.0f;
    }
    if (options.nativeWheel && latches.wheelArmed) {
        state.right.stickX = steerX;
        state.right.stickY = steerY;
    }
    auto const& l = state.left;
    auto const& r = state.right;
    XINPUT_GAMEPAD pad{};
    pad.sThumbLX = ToAxis(l.stickX);
    pad.sThumbLY = ToAxis(l.stickY);
    pad.sThumbRX = ToAxis(r.stickX);
    pad.sThumbRY = ToAxis(r.stickY);
    if (options.modTurns && !options.nativeWheel) {
        pad.sThumbRX = 0;  // the mod turns the player (game/comfort): the game's own turn would add to it
    }
    if (options.makoDrive) {
        pad.sThumbLX = pad.sThumbLY = 0;  // the mod drives the Mako (game/MakoControls)
    }
    if (options.makoStick) {
        pad.sThumbRX = pad.sThumbRY = 0;  // ...and the thumbstick aims its turret (also inside the "pushed" radius above)
    }
    if (options.squadPlace || options.squadPowers) {
        // Squad placement's selector while Y is held (game/SquadPlace); the squad's power wheel's pick while it's open
        // (game/SquadPowerWheel).
        pad.sThumbRX = pad.sThumbRY = 0;
    }
    // The squad's power wheel is open (Options::squadPowers): the left trigger reaches the game as nothing, so the game's own
    // weapon wheel (LB's hold) can't open under it.
    pad.bLeftTrigger = options.leftTrigger && !options.leftTriggerShoulder && !options.squadPowers ? ToTrigger(l.trigger) : BYTE{0};
    pad.bRightTrigger = ToTrigger(r.trigger);

    WORD buttons = 0;
    bool const leftGrip = Latch(latches.leftGrip, l.squeeze);
    LeftGrip const leftBefore = latches.left;
    latches.left = UpdateSupportGrip(latches.support, leftGrip, options.support);
    // A new left squeeze away from the gun (not the support grip): counted for the mod (grenades, the vent, squad orders).
    if (leftBefore == LeftGrip::Open && latches.left != LeftGrip::Open) {
        latches.leftAway = latches.left == LeftGrip::Shoulder;
        if (latches.leftAway && options.countKept) {
            ++latches.leftAwayCount;
        }
    } else if (latches.left == LeftGrip::Open) {
        latches.leftAway = false;
    }
    if (latches.left == LeftGrip::Shoulder && options.gripShoulder) buttons |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    bool const leftTriggerDown = Latch(latches.leftTrigger, l.trigger);
    if (HoldForWheel(latches.wheelHold, options.leftTriggerShoulder && leftTriggerDown && !options.squadPowers, options.wheelHold,
            state.timeMs)) {
        buttons |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    }
    if (latches.left == LeftGrip::Support && options.supportAims) pad.bLeftTrigger = 255;
    // The right grip is RB, except a squeeze that began at a body holster (Options::rightGripFree) or
    // while the grip holds the gun (Options::rightGripHolds): that one stays off RB until the grip
    // opens, wherever the hand goes and whatever the options say meanwhile.
    bool const rightWasDown = latches.rightGrip;
    bool const rightGrip = Latch(latches.rightGrip, r.squeeze);
    if (rightGrip && !rightWasDown) {
        latches.rightHold = options.rightGripHolds;
        latches.rightFree = options.rightGripFree || options.rightGripHolds;
        if (latches.rightFree && options.countKept) {
            ++latches.rightFreeCount;
        }
    } else if (!rightGrip) {
        latches.rightFree = false;
        latches.rightHold = false;
    }
    bool rb = rightGrip && !latches.rightFree;
    // RB from Options::rbSource while the grip holds the gun. Each press is RB or its own button,
    // decided when it goes down.
    RbSource const source = options.rightGripHolds ? options.rbSource : RbSource::None;
    struct Face {
        bool down;
        RbSource as;
        WORD bit;
        std::uint8_t mask;
        bool allowed;  // reaches the game as its own button (B / X can be the physical melee's and throw's only)
    };
    // Y kept from the game for this press if it began while the mod owned Y (Options::modOwnsY: squad placement); B sent as Y
    // for this press if it began with Options::bAsGameY (ME1's medi-gel). Each decided when its button goes down.
    if (l.secondary && (latches.faceDown & 4) == 0) {
        latches.yKept = options.modOwnsY;
    } else if (!l.secondary) {
        latches.yKept = false;
    }
    if (r.secondary && (latches.faceDown & 1) == 0) {
        latches.bAsY = options.bAsGameY;
    } else if (!r.secondary) {
        latches.bAsY = false;
    }
    if (r.secondary && latches.bAsY) {
        buttons |= XINPUT_GAMEPAD_Y;
    }
    Face const faces[] = {
        {r.secondary, RbSource::B, XINPUT_GAMEPAD_B, 1, options.meleeButton},
        {l.primary, RbSource::X, XINPUT_GAMEPAD_X, 2, options.grenadeButton},
        {l.secondary, RbSource::Y, XINPUT_GAMEPAD_Y, 4, !latches.yKept},
    };
    for (Face const& face : faces) {
        bool const was = (latches.faceDown & face.mask) != 0;
        if (face.down && !was && source == face.as) {
            latches.faceRb = static_cast<std::uint8_t>(latches.faceRb | face.mask);
        } else if (!face.down || !was) {
            latches.faceRb = static_cast<std::uint8_t>(latches.faceRb & ~face.mask);
        }
        latches.faceDown = static_cast<std::uint8_t>(face.down ? (latches.faceDown | face.mask) : (latches.faceDown & ~face.mask));
        if (face.down) {
            if ((latches.faceRb & face.mask) != 0) {
                rb = true;
            } else if (face.allowed) {
                buttons |= face.bit;
            }
        }
    }
    // The right stick click stays R3 on LE1 either way: Halcyon's double-click recenter reads it, and the
    // game's R3 (ChangeMagnification, a scoped weapon's zoom step) does nothing in Halcyon's view.
    // With Options::modPowerHold the mod opens the power wheel from its hold, and it's never RB; with
    // Options::keepPowerClick too (the sequels' hosts) that press isn't R3 either (below).
    RbClickInput click;
    click.click = r.stickClick;
    click.stickX = r.stickX;
    click.stickY = r.stickY;
    click.otherClick = l.stickClick;
    click.reserved = options.stickClicksReserved;
    click.enabled = source == RbSource::RightStickClick && !options.modPowerHold && !options.vehicleOpticsR3;
    click.nowMs = state.timeMs;
    if (RbFromStickClick(latches.rbClick, click)) {
        rb = true;
    }
    if (rb) buttons |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    // A kept from the game for this press if it began while the squad's power wheel was open (Options::squadPowers: A orders on it).
    if (r.primary && !latches.aDown) {
        latches.aKept = options.squadPowers;
    } else if (!r.primary) {
        latches.aKept = false;
    }
    latches.aDown = r.primary;
    if ((r.primary && !latches.aKept) || (options.nativeWheel && options.wheelPressA)) buttons |= XINPUT_GAMEPAD_A;
    // A left click that begins while the mod owns it (Options::keepCrouchClick: its crouch toggle) is kept from the game until
    // it's let go, as the right click below; it never reaches the gate either, so no tap pulse follows its release.
    if (l.stickClick && !latches.leftClickDown) {
        latches.leftClickKept = options.modCrouchClick && options.keepCrouchClick;
    } else if (!l.stickClick) {
        latches.leftClickKept = false;
    }
    latches.leftClickDown = l.stickClick;
    if (GateClick(latches.leftClick, l.stickClick && !latches.leftClickKept, r.stickClick, state.timeMs)) {
        buttons |= XINPUT_GAMEPAD_LEFT_THUMB;
    }
    // A press that begins while the mod owns the click (Options::keepPowerClick) is kept from the game until it's let go,
    // whatever the options say meanwhile; it never reaches the gate either, so no tap pulse follows its release.
    if (r.stickClick && !latches.rightClickDown) {
        latches.rightClickKept = (options.modPowerHold && options.keepPowerClick) || options.vehicleOpticsR3;
    } else if (!r.stickClick) {
        latches.rightClickKept = false;
    }
    latches.rightClickDown = r.stickClick;
    bool const rightClick = r.stickClick && !latches.rightClickKept;
    if (options.gateRightClick ? GateClick(latches.rightClick, rightClick, l.stickClick, state.timeMs) : rightClick) {
        buttons |= XINPUT_GAMEPAD_RIGHT_THUMB;
    }
    if (l.menu) buttons |= leftGrip ? XINPUT_GAMEPAD_BACK : XINPUT_GAMEPAD_START;
    // The Mako's held controls: each press keeps the meaning it began with.
    auto const asControl = [&latches](bool down, std::uint8_t mask, bool wanted) {
        if (down && (latches.makoDown & mask) == 0) {
            latches.makoAs = static_cast<std::uint8_t>(wanted ? (latches.makoAs | mask) : (latches.makoAs & ~mask));
        } else if (!down) {
            latches.makoAs = static_cast<std::uint8_t>(latches.makoAs & ~mask);
        }
        latches.makoDown = static_cast<std::uint8_t>(down ? (latches.makoDown | mask) : (latches.makoDown & ~mask));
        return (latches.makoAs & mask) != 0;
    };
    bool const cannon = asControl(r.primary, 4, options.makoStick);
    if (cannon) {
        buttons = static_cast<WORD>((buttons & ~XINPUT_GAMEPAD_A) | XINPUT_GAMEPAD_RIGHT_SHOULDER);  // the cannon
    }
    bool const jets = asControl(l.primary, 1, options.makoLever);
    bool const boost = asControl(l.secondary, 2, options.makoLever);
    if (jets) {
        buttons = static_cast<WORD>((buttons & ~XINPUT_GAMEPAD_X) | XINPUT_GAMEPAD_A);  // jump jets, upright when flipped
    }
    if (boost) {
        buttons = static_cast<WORD>((buttons & ~XINPUT_GAMEPAD_Y) | XINPUT_GAMEPAD_LEFT_SHOULDER);  // boost
    }
    // While the mod drives the Mako, the left hand's buttons and trigger work only on the lever (the user, 2026-11-03: the jets fired
    // with the hand off it): a press that didn't begin on the lever, and the trigger without it, reach the game as nothing.
    if (options.makoDrive) {
        if (l.primary && !jets) buttons = static_cast<WORD>(buttons & ~XINPUT_GAMEPAD_X);
        if (l.secondary && !boost) buttons = static_cast<WORD>(buttons & ~XINPUT_GAMEPAD_Y);
        if (!options.makoLever) {
            pad.bLeftTrigger = 0;
            // With leftTrigger = lb (the default) the trigger is the game's LB, the Mako's boost: off the lever it reaches the game as
            // nothing too (2026-11-04; only the analog LT was cleared before). A boost begun on the lever's Y stays.
            if (options.leftTriggerShoulder && leftTriggerDown && !boost) {
                buttons = static_cast<WORD>(buttons & ~XINPUT_GAMEPAD_LEFT_SHOULDER);
            }
        }
        // The jump is the lever's X only: the right hand's A off the stick reached the game as its jump (the Mako's A) and fired
        // the jets by surprise (the user, 2026-11-03). On the stick, A is the cannon.
        if (r.primary && !cannon && !jets) buttons = static_cast<WORD>(buttons & ~XINPUT_GAMEPAD_A);
        // Nothing fires off the controls (the owner, 2026-12-21): the right trigger is the machine gun's only on the stick, and
        // a squeeze away from them is neither the cannon's RB nor the boost's LB.
        if (!options.makoStick) pad.bRightTrigger = 0;
        if (!cannon) buttons = static_cast<WORD>(buttons & ~XINPUT_GAMEPAD_RIGHT_SHOULDER);
        if (!boost && !(options.makoLever && options.leftTriggerShoulder && leftTriggerDown)) {
            buttons = static_cast<WORD>(buttons & ~XINPUT_GAMEPAD_LEFT_SHOULDER);
        }
    }
    pad.wButtons = buttons;
    return pad;
}

XINPUT_GAMEPAD Merge(XINPUT_GAMEPAD const& a, XINPUT_GAMEPAD const& b) {
    XINPUT_GAMEPAD out{};
    out.wButtons = a.wButtons | b.wButtons;
    out.bLeftTrigger = std::max(a.bLeftTrigger, b.bLeftTrigger);
    out.bRightTrigger = std::max(a.bRightTrigger, b.bRightTrigger);
    Stronger(a.sThumbLX, a.sThumbLY, b.sThumbLX, b.sThumbLY, out.sThumbLX, out.sThumbLY);
    Stronger(a.sThumbRX, a.sThumbRY, b.sThumbRX, b.sThumbRY, out.sThumbRX, out.sThumbRY);
    return out;
}

void RotateStick(SHORT& x, SHORT& y, int yawUnits) {
    if (yawUnits == 0 || (x == 0 && y == 0)) {
        return;
    }
    double const yaw = yawUnits * std::numbers::pi / 32768.0;
    double const c = std::cos(yaw);
    double const s = std::sin(yaw);
    double const rx = x * c + y * s;
    double const ry = -x * s + y * c;
    x = static_cast<SHORT>(std::clamp(std::lround(rx), -32768L, 32767L));
    y = static_cast<SHORT>(std::clamp(std::lround(ry), -32768L, 32767L));
}

} // namespace mevr::game::gamepad
