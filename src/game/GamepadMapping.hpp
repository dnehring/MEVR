// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "core/vr/Controllers.hpp"

#include <Windows.h>
#include <Xinput.h>

#include <cstdint>

// Motion controllers as an Xbox pad, which ME LE already understands. Pure functions (tested
// offline); game/gamepad_bridge feeds the result to the game's XInput calls.
//
// Touch -> Xbox: sticks -> sticks, triggers -> triggers, grips -> LB / RB, A/B (right) -> A/B,
// X/Y (left) -> X/Y, stick clicks -> LS / RS (LS held back briefly: GateClick), left menu -> Start;
// left grip + menu -> Back. While the left trigger holds the game's own weapon wheel open
// (Options::nativeWheel) one stick steers it and A queues, the rest is kept from the game. The
// left grip on the held gun's foregrip is the support grip instead (LT held, no LB; below), and the
// right grip squeezed at a body holster draws a weapon instead of RB (Options::rightGripFree).
// With the body holsters' "grip holds the gun" (Options::rightGripHolds) the right grip is never RB;
// RB (LE1 on foot: hold = power wheel, tap = mapped power) comes from Options::rbSource instead
// (research/19, "The right grip holds the gun"). B (melee) and X (grenade) can be kept from the game
// on foot (Options::meleeButton / grenadeButton) once the physical swing and throw replace them
// (research/20).
namespace mevr::game::gamepad {

// The control that sends RB while the right grip holds the gun (Options::rightGripHolds).
enum class RbSource : std::uint8_t {
    None = 0,             // no RB at all
    RightStickClick = 1,  // R3 (the default): also still R3, which Halcyon's double-click recenter reads
    Y = 2,                // instead of Y (first aid)
    X = 3,                // instead of X (grenade)
    B = 4,                // instead of B (melee)
};
char const* Name(RbSource source);

// RB from the right stick click (RbSource::RightStickClick) is decided per press:
// - a press with the stick pushed past this (turning) isn't RB;
inline constexpr float kRbStickCentered = 0.5f;
// - nor one with the left stick clicked too (Halcyon's both-sticks menu chord), seen within the
//   first kRbCommitMs: RB only starts once the click has been held that long alone;
inline constexpr std::uint64_t kRbCommitMs = 100;
// - a click released before then is a tap: RB is sent for kRbTapMs, but only once the double-click
//   window of Halcyon's recenter (kRbDoubleClickMs, press to press) has passed without a second press;
//   a second press inside it is the recenter, and neither click is RB.
inline constexpr std::uint64_t kRbTapMs = 80;
inline constexpr std::uint64_t kRbDoubleClickMs = 400;

// The right stick click as RB, one press at a time (pure; RbFromStickClick).
struct RbClick {
    enum class Phase : std::uint8_t {
        Idle,     // no press, or a press that's over
        Pending,  // pressed, not yet held kRbCommitMs
        Held,     // RB while the click stays down
        TapWait,  // a quick click: RB once the double-click window has passed
        Tap,      // RB for kRbTapMs
        Ignored,  // this press isn't RB (deflected, chord, second click of a double-click, not the source)
    };
    Phase phase = Phase::Idle;
    bool down = false;              // the click, last step
    std::uint64_t pressMs = 0;      // this press (or the tap's press)
    std::uint64_t lastPressMs = 0;  // the last press Halcyon's double-click counts (0: none)
    std::uint64_t tapUntilMs = 0;
};
struct RbClickInput {
    bool click = false;        // the right stick click now
    float stickX = 0.0f;       // the right stick
    float stickY = 0.0f;
    bool otherClick = false;   // the left stick click (Halcyon's both-sticks menu chord)
    bool reserved = false;     // the stick clicks belong to the test loop's chord
    bool enabled = false;      // a new press may be RB (it's the RB source); a press already RB carries on
    std::uint64_t nowMs = 0;   // a millisecond clock; 0: none, so RB just follows an accepted click
};
// One step. True while the game should see RB.
bool RbFromStickClick(RbClick& state, RbClickInput const& input);

// (Since 2026-11-29 a toggle: PowerHold::Phase.) Until then: the right stick click held opened the game's power wheel and
// letting go closed it; a tap did nothing (the user,
// 2026-11-05: hold only, the cast is the left hand's push, research/55). RB can't give that: the game's binding (OnHold
// 0.3 EnterPowerWheel | OnTap 0.3 TryUseMappedPower) casts the mapped power for any RB shorter than its 0.3 s, so the
// mod calls the wheel's own functions (game/holsters) and the host sends no RB from the click (Options::modPowerHold).
// RB's guards stay: a press while turning, with the left stick click (the both-sticks chord) or as the second click of
// Halcyon's double-click recenter (press to press within kRbDoubleClickMs) never opens it.
inline constexpr std::uint64_t kPowerHoldMs = 300;  // the game's own hold time
struct PowerHold {
    // Since 2026-11-29 (the owner: the stick can't steer the wheel while its click is held) a toggle: a hold opens it at
    // kPowerHoldMs as before, a tap opens it once kRbDoubleClickMs has passed without a second press (a double click stays the
    // recenter), and it stays up after the release until the next press, which closes it.
    enum class Phase : std::uint8_t {
        Idle,     // no press, or a press that's over
        Pending,  // pressed alone, not yet held kPowerHoldMs
        TapWait,  // a tap: waiting out the double-click window before it opens
        Open,     // the wheel was opened: it closes at the next press
        Ignored,  // this press doesn't open it (or it closed the wheel): until its release
    };
    Phase phase = Phase::Idle;
    bool down = false;              // the click, last step
    std::uint64_t pressMs = 0;      // this press
    std::uint64_t lastPressMs = 0;  // the last press Halcyon's double-click counts (0: none)
};
struct PowerHoldStep {
    bool open = false;   // held kPowerHoldMs alone, or a lone tap: open the wheel now
    bool close = false;  // the next press after it opened: close it now
};
// The game closed the wheel itself (a power picked, a cutscene): an open state forgets it, so the next click opens again.
inline void PowerWheelClosedByGame(PowerHold& state) {
    if (state.phase == PowerHold::Phase::Open) state.phase = PowerHold::Phase::Idle;
}
// One step. `input.enabled`: a new press may open the wheel (one already open closes at the release either way);
// `input.nowMs` a nonzero millisecond clock (0: nothing opens, a hold can't be told from a tap).
PowerHoldStep PowerHoldFromStickClick(PowerHold& state, RbClickInput const& input);

// The controller recenter, ME1's: the right stick double-clicked. Halcyon's LE1 renderer reads it from the game's pad
// (vr_menu.cpp DetectRecenterCombo); the sequels' host asks it of the controllers (since 2026-11-27, T43: their R3 is kept
// from the game where the mod owns the click, Options::keepPowerClick, and their renderers' own recenter is a double Back,
// which needs a controller's menu button). Presses are counted as RbFromStickClick and PowerHoldFromStickClick count them for
// it: never with the other stick's click down (the both-sticks chord) or while the clicks are reserved; two within
// kRbDoubleClickMs, press to press, are the recenter, and the pair is used up (a third quick press is a new first one).
struct RecenterClick {
    bool down = false;              // the click, last step
    std::uint64_t lastPressMs = 0;  // the last counted press (0: none)
};
// One step: true at the press that completes a double-click. `input.enabled` false (or `input.nowMs` 0): nothing counts, and
// a first press waiting for its second is forgotten.
bool RecenterFromStickClick(RecenterClick& state, RbClickInput const& input);

// What the mod does with the game's power wheel around one hold (pure; game/holsters asks the game and runs it): the
// release closes the wheel the mod asked for if it's open then. A wheel the game hadn't opened by the release may still
// open on its own (ME3's EnterPowerWheel sets a timer and tries again 0.2 s later while the pawn is in an animated
// transition): opening within kPowerLateMs of that release with the click up, it's closed too (nobody holds it). A new
// press ends that watch (the press is the player's own).
inline constexpr std::uint64_t kPowerLateMs = 1000;
struct PowerWheelWatch {
    bool asked = false;             // the game was asked to open its wheel on this hold
    bool opened = false;            // ...and it was seen open
    std::uint64_t lateUntilMs = 0;  // after a release with it never open: a late opening is closed until then (0: none)
};
enum class PowerWheelClose : std::uint8_t {
    None,
    AtRelease,  // the click let go with the wheel open: close it
    Late,       // the game opened it after the release: close it
};
// One step after PowerHoldFromStickClick's: `step` its result, `asked` the game was asked to open its wheel on this step
// (with step.open), `wheelOpen` the game's power wheel mode is current now, `click` the click is down, `nowMs` the clock.
PowerWheelClose WatchPowerWheel(PowerWheelWatch& watch, PowerHoldStep const& step, bool asked, bool wheelOpen, bool click,
    std::uint64_t nowMs);

// Both stick clicks are a chord, not L3 + R3: held kStickHoldMs, Halcyon's menu opens or closes (as
// before); tapped (the second click down within kStickJoinMs of the first, both up again within
// kStickTapMs of the first press), the test loop takes a snapshot. A tap is over before a hold could
// fire, and a hold outlasts any tap, so neither is ever both. The join window is RB's commit delay:
// a second click later than that comes after R3 may already be RB (or L3 crouch), so it's no tap.
inline constexpr std::uint64_t kStickJoinMs = kRbCommitMs;
inline constexpr std::uint64_t kStickTapMs = 300;
inline constexpr std::uint64_t kStickHoldMs = 400;

struct StickChord {
    bool left = false;              // the clicks, last step
    bool right = false;
    std::uint64_t firstPressMs = 0; // the first click of this sequence (both were up before it)
    std::uint64_t bothSinceMs = 0;  // both down since (0: not both down now)
    bool both = false;              // both were down together in this sequence
    bool joined = false;            // ...the second within kStickJoinMs of the first
    bool held = false;              // the hold fired in this sequence
};
struct StickChordStep {
    bool tap = false;   // both released: a snapshot
    bool hold = false;  // both held kStickHoldMs: Halcyon's menu
};
// One step on the player's own clicks (never a replay's). `nowMs` a millisecond clock (nonzero).
StickChordStep UpdateStickChord(StickChord& chord, bool leftClick, bool rightClick, std::uint64_t nowMs);

// The buttons and triggers that are down when our main menu (or the guided calibration) gives the pad back to the game:
// the A or B that closed it, the trigger that clicked Resume. They're kept from the game until each is let go, as the
// game's wheel's Latches::squadHeld keeps its own. (The menu's Game menu and Holster buttons press nothing on the pad:
// the mod calls the game's functions, core/vr/GameMenuRequest.)
inline constexpr BYTE kCloseLatchTriggerOff = 30;  // XINPUT_GAMEPAD_TRIGGER_THRESHOLD: a trigger below this is let go
struct CloseLatch {
    WORD buttons = 0;
    bool leftTrigger = false;
    bool rightTrigger = false;
};
// Each read while the menu has the pad: everything counts as held from before.
void HoldCloseLatch(CloseLatch& latch);
// Each read after: what is still held from then is taken out of `pad` (a button let go is free again, also if pressed
// anew later). True while anything is kept.
bool ApplyCloseLatch(CloseLatch& latch, XINPUT_GAMEPAD& pad);

// L3 (crouch) waits kStickJoinMs to see whether the right click joins (the chord above): a click held
// that long alone reaches the game; one released sooner reaches it as a kRbTapMs press afterwards;
// one the right click joins never does, nor does it come back when the right click lets go first.
struct ClickGate {
    enum class Phase : std::uint8_t { Idle, Pending, Pass, Pulse, Blocked };
    Phase phase = Phase::Idle;
    bool down = false;
    std::uint64_t pressMs = 0;
    std::uint64_t pulseUntilMs = 0;
};
// One step. True while the game should see the click. `nowMs` 0 (no clock): the click passes as is.
bool GateClick(ClickGate& gate, bool click, bool otherClick, std::uint64_t nowMs);

// The left stick click as the crouch toggle the mod makes itself on the sequels (game/Posture, [Hands] crouchClick; the owner,
// 2026-11-18: ME1's L3 crouches, ME2's is the area map's and its objective locator, ME3's a point of interest's). The click goes
// through L3's own gate (GateClick, so the both-sticks chord's tap and hold never toggle and a quick click counts once let go),
// and each press the gate lets through toggles once. The host keeps the press from the game (Options::modCrouchClick,
// keepCrouchClick).
struct CrouchClick {
    ClickGate gate;
    bool passed = false;  // the gate let the click through last step
};
// One step on the player's own clicks (`otherClick` the right stick click). True on the step a toggle is due.
bool CrouchClickToggle(CrouchClick& state, bool click, bool otherClick, std::uint64_t nowMs);

// The support grip (game/support_grip): the left grip squeezed with the left hand near the held
// gun's foregrip holds the gun with both hands, and the game then sees LT held (aimed, "focused"
// fire) instead of LB. A grip squeezed anywhere else is LB, as always.
//
// Adapted from Overlord's `support_grip` (https://github.com/Aeka0/Overlord, GPL-3.0, Aeka0;
// src/client/component/vr/gameplay/support_grip.hpp): only a NEW squeeze within `acquire` takes
// hold (holding the grip while moving in never grabs), and it lets go when the grip opens or the
// hand leaves `release` (> acquire: hysteresis). Ours adds: a squeeze away from the gun is LB, and
// a hold lost by distance gives nothing (no surprise LB, which opens the power wheel) until the
// grip opens.
enum class LeftGrip {
    Open,      // not squeezed
    Shoulder,  // squeezed away from the gun: LB if Options::gripShoulder
    Support,   // holding the gun's foregrip
    Held,      // squeezed, but the hold was lost: nothing until the grip opens
};

struct SupportInput {
    // The left hand's distance from the foregrip, meters; negative or not finite: no gun to hold.
    float distance = -1.0f;
    float acquire = 0.12f;
    float release = 0.22f;
};

struct SupportGrip {
    bool armed = true;  // the grip has been open since the last squeeze: the next squeeze is new
    bool engaged = false;
    bool shoulder = false;
};

// One step with the left grip's latched state. Pure; tested offline.
LeftGrip UpdateSupportGrip(SupportGrip& grip, bool gripDown, SupportInput const& input);

// The left trigger as LB on the sequels, on foot (Options::wheelHold): their LB is Console_WeaponWheelAndQuickPower1, the weapon
// wheel from 0.3 s of holding and quick power 1 from a shorter tap (TryUsePower 0), so a short pull cast a power and spent its
// cooldown. The trigger only ever opens the weapon wheel (the owner, 2026-11-18): a pull that begins on foot keeps LB down until
// the wheel is up (the game leaves the on-foot mode), so the game never sees a tap. Where the wheel can't open, for at most
// kWheelHoldMaxMs: well past 0.3 s because the game counts in its own time, which an adrenaline rush slows.
struct WheelHold {
    bool down = false;      // the trigger last step
    bool holding = false;   // LB is kept down for this pull
    std::uint64_t pressMs = 0;
};
inline constexpr std::uint64_t kWheelHoldMaxMs = 1500;
// One step: `down` whether the trigger is LB now, `onFoot` Options::wheelHold. Returns whether LB is down. Pure; tested offline.
bool HoldForWheel(WheelHold& hold, bool down, bool onFoot, std::uint64_t nowMs);

// Grip buttons use hysteresis so a half-squeezed grip doesn't chatter.
struct Latches {
    bool leftGrip = false;
    bool rightGrip = false;
    bool leftTrigger = false;  // as a button (Options::leftTriggerShoulder)
    WheelHold wheelHold;       // ...held until the weapon wheel is up (Options::wheelHold)
    SupportGrip support;
    LeftGrip left = LeftGrip::Open;  // the last step's answer
    // The body holsters (game/holsters): the current right-grip squeeze began while
    // Options::rightGripFree or Options::rightGripHolds was set, so it isn't RB until the grip opens;
    // and how many such squeezes there have been (the mod acts on each new one).
    bool rightFree = false;
    std::uint32_t rightFreeCount = 0;
    // The current squeeze began while Options::rightGripHolds was set (it holds the gun).
    bool rightHold = false;
    // RB from Options::rbSource (rightGripHolds): the right stick click's state; for the face buttons
    // B, X, Y (bits 1, 2, 4) whether each is down and whether its current press is RB (decided when
    // it went down).
    RbClick rbClick;
    std::uint8_t faceDown = 0;
    std::uint8_t faceRb = 0;
    // L3, held back while it might be the start of the both-sticks chord.
    ClickGate leftClick;
    // The left stick click with Options::keepCrouchClick: down last step, and whether this press is kept from the game (it
    // began while the mod owned the click: its crouch toggle). A kept press never reaches leftClick's gate, so no tap pulse.
    bool leftClickDown = false;
    bool leftClickKept = false;
    // Y with Options::modOwnsY: whether this press is kept from the game (it began while the mod owned Y: squad placement).
    bool yKept = false;
    // A with Options::squadPowers: down last step, and whether this press is kept from the game (it began while the squad's power
    // wheel was open).
    bool aDown = false;
    bool aKept = false;
    // B with Options::bAsGameY: whether this press reaches the game as Y (it began while the flag was set: ME1's medi-gel).
    bool bAsY = false;
    // R3 likewise, with Options::gateRightClick (ME2's pad path: the both-sticks hold for our menu comes before any use of
    // either click, the owner 2026-11-14).
    ClickGate rightClick;
    // The right stick click with Options::keepPowerClick: down last step, and whether this press is kept from the game (it
    // began while the mod owned the click). A kept press never reaches rightClick's gate either, so no tap pulse follows it.
    bool rightClickDown = false;
    bool rightClickKept = false;
    // The left-grip squeezes that began away from the gun's foregrip (not the support grip), counted like the right grip's
    // kept squeezes; whether the current squeeze is one (HostServices::leftGripAway: the grenades, the vent, the squad's orders).
    std::uint32_t leftAwayCount = 0;
    bool leftAway = false;
    // Controls in use when the game's wheel held by the left trigger closed (kSquadLeftStick...): kept from the game until
    // each is released or centred, so the stick that steered it doesn't turn.
    std::uint8_t squadHeld = 0;
    // The game's own weapon wheel held open by the left trigger (Options::nativeWheel): whether the flag was
    // set last step, and whether the steering stick has been centred since it was set (until then the
    // game sees no steering, so a stick pushed while turning or walking doesn't pick an entry).
    bool wheelWas = false;
    bool wheelArmed = false;
    // The physical Mako controls' buttons (Options::makoLever, makoStick): which are down, and which of those presses began
    // as the control's (decided when each went down, so letting go of the control mid-press never turns a held Y into the
    // game's Y, or a held X into "leave the world").
    std::uint8_t makoDown = 0;
    std::uint8_t makoAs = 0;
    // The power wheel (Options::powerWheel): the left hand's controls in use while it was open (kPower...), kept from the
    // game until each is released or centred, so the X that equipped a power doesn't throw a grenade, nor the stick walk.
    std::uint8_t powerHeld = 0;
};

// Which stick steers the game's weapon wheel while the left trigger holds it open (Options::wheelStick).
enum class WheelStick : std::uint8_t {
    Right = 0,   // the game's own control (the default)
    Left = 1,    // the left stick, on the hand that holds the grip (sent to the game as the right stick)
    Either = 2,  // whichever is pushed further
};
char const* Name(WheelStick stick);

// The controls the game's wheel held by the left trigger keeps (Options::nativeWheel, Latches::squadHeld).
inline constexpr std::uint8_t kSquadLeftStick = 1;
inline constexpr std::uint8_t kSquadRightStick = 2;
inline constexpr std::uint8_t kSquadA = 4;
inline constexpr std::uint8_t kSquadB = 8;
inline constexpr std::uint8_t kSquadL3 = 16;
inline constexpr std::uint8_t kSquadR3 = 32;
// A stick inside this is centred (released) for that purpose.
inline constexpr float kSquadStickCentred = 0.25f;

// The power wheel's controls (Options::powerWheel): all on the left hand; none reaches the game while it's open.
inline constexpr std::uint8_t kPowerLeftStick = 1;
inline constexpr std::uint8_t kPowerL3 = 2;
inline constexpr std::uint8_t kPowerX = 4;
inline constexpr std::uint8_t kPowerLeftTrigger = 8;
inline constexpr std::uint8_t kPowerLeftGrip = 16;
inline constexpr std::uint8_t kPowerAll = 31;
inline constexpr float kPowerPressed = 0.2f;  // a trigger or grip past this is in use

// What the host reports of the left grip (HostServices::leftGripAway, v11): the count of squeezes that
// began away from the gun, shifted up one bit, and whether the current squeeze is one of them.
inline std::uint32_t LeftGripReport(Latches const& latches) {
    return (latches.leftAwayCount << 1) | (latches.leftAway ? 1u : 0u);
}

// What the host reports of the right grip (HostServices::rightGripFree): the count of squeezes kept
// from the game, shifted up one bit, and whether the current squeeze is one of them.
inline std::uint32_t RightGripReport(Latches const& latches) {
    return (latches.rightFreeCount << 1) | (latches.rightFree ? 1u : 0u);
}

struct Options {
    // The left trigger reaches the game as LT (false: it's freed for something else; the game
    // sees no LT from it).
    bool leftTrigger = true;
    // While the support grip holds, the game sees LT fully pulled (false: the grip only steadies
    // the gun, e.g. a sniper rifle, whose aimed mode is a scope camera).
    bool supportAims = true;
    // A left grip squeezed away from the gun is LB (the weapon wheel). Off with the two-handed
    // grip: in play the grip opened the wheel whenever the hand wasn't right at the foregrip.
    bool gripShoulder = true;
    // The left trigger is LB (the weapon wheel) instead of LT.
    bool leftTriggerShoulder = false;
    // A pull of it is held as LB until the weapon wheel opens (HoldForWheel). Not across the boundary: the host sets it. The
    // sequels' hosts do, on foot; LE1 leaves it off (the mod opens ME1's wheel itself).
    bool wheelHold = false;
    // The right hand is at a body holster (game/holsters): a NEW right-grip squeeze isn't RB (the
    // power wheel) until the grip opens. A squeeze already held stays RB.
    bool rightGripFree = false;
    // The right grip holds the gun (game/holsters, [Holsters] gripHolds): a NEW right-grip squeeze is
    // never RB (it's counted like a rightGripFree one); RB comes from rbSource. A squeeze keeps the
    // meaning it began with, and so does a press of rbSource.
    bool rightGripHolds = false;
    RbSource rbSource = RbSource::None;  // the mod sets it from [Holsters] powerWheel
    // The mod opens the game's power wheel from the right stick click's hold itself (PowerHoldFromStickClick,
    // kFlagModPowerHold): the click is never RB, so a tap casts nothing.
    bool modPowerHold = false;
    // Not across the boundary: stickClicksReserved, set by the host while the stick clicks belong to
    // something else (no RB from the right stick click then; nothing sets it since the test loop's chord
    // became the both-sticks tap); countKept, cleared while Halcyon's menu is open (a squeeze kept from
    // the game there isn't counted: it must never draw a weapon, nor open the squad menu).
    bool stickClicksReserved = false;
    bool countKept = true;
    // R3 goes through the same gate as L3 (ClickGate, Latches::rightClick): held back kStickJoinMs to see whether the left
    // click joins, never sent in a both-sticks chord. Not across the boundary: the host sets it. LE1 leaves it off (R3 always
    // reaches the game there: Halcyon's double-click recenter reads it and ME1's R3 is harmless); ME2's pad path sets it, so
    // the both-sticks hold for our main menu always wins over the game's use of either click (the owner, 2026-11-14:
    // "always prioritize the L3 + R3 stick click"; research/le2-menus.md "Opening the menu").
    bool gateRightClick = false;
    // A right stick click the mod owns (modPowerHold: its hold is the power wheel's) isn't R3 either: the press is kept from
    // the game until released, decided when it goes down (Latches::rightClickKept). Not across the boundary: the host sets
    // it. The sequels' hosts set it (the owner, 2026-11-17, docs/trilogy-plan.md question 14): ME2's R3 is Console_ShowMap (a
    // tap the area map, a hold the objective radar), ME3's Console_NavAssistanceOrCoverTurn (every press a point of interest
    // or the area map); the area map stays on the omni-tool's Map entry. LE1 leaves it off: Halcyon LE1's double-click
    // recenter reads R3 from the game's pad, and ME1's own R3 (ChangeMagnification) acts only while zoomed (research/19).
    bool keepPowerClick = false;
    // The mod toggles Shepard's crouch from the left stick click itself (game/Posture's CrouchClickToggle, [Hands] crouchClick):
    // on the sequels in VR on foot, where the game's L3 isn't a crouch. Travels across the boundary (kFlagModCrouchClick).
    bool modCrouchClick = false;
    // A left stick click the mod owns (modCrouchClick) isn't L3: the press is kept from the game until released, decided when
    // it goes down (Latches::leftClickKept). Not across the boundary: the host sets it. The sequels' hosts set it (the owner,
    // 2026-11-18): ME2's L3 is Console_ShowMap (a tap the area map, a hold the objective radar), ME3's
    // Console_NavAssistanceOrCoverTurn (a cover turn, a point of interest or the area map); the area map stays on the
    // omni-tool's Map entry. LE1 leaves it off: ME1's L3 is the game's own crouch toggle (Console_Crouch, ToggleCrouch).
    bool keepCrouchClick = false;
    // Y is the mod's (game/SquadPlace: squad placement from the left hand, the owner 2026-11-29): in VR on foot, every game
    // (the sequels' Y was quick power 3, ME1's its medi-gel, which bAsGameY moves to B). A press that begins while it's set is
    // kept from the game until released (Latches::yKept), whatever the flag does meanwhile. Travels across the boundary
    // (kFlagModOwnsY).
    bool modOwnsY = false;
    // B reaches the game as Y (ME1 on foot: its medi-gel, Console_FirstAid; B itself is kept from the game there, meleeButton). A
    // press keeps the meaning it began with (Latches::bAsY). Travels across the boundary (kFlagBAsGameY).
    bool bAsGameY = false;
    // The left trigger holds the game's own weapon wheel open (game/squad_weapons, ME1, kFlagNativeWheel):
    // the steering stick (wheelStick) reaches the game as the right stick once it has been centred since
    // the wheel opened; the left stick never walks, B and the stick clicks are the mod's; A still reaches
    // the game (A queues the highlighted entry), and wheelPressA adds an A the mod sends to confirm on
    // release. Whatever is in use when it closes stays kept from the game until released or centred.
    bool nativeWheel = false;
    WheelStick wheelStick = WheelStick::Right;
    bool wheelPressA = false;
    // The face buttons for melee and grenades (game/throwables, research/20): false keeps B (melee) or
    // X (grenade) from the game, so only the physical swing or throw does them. A press that is RB
    // (rbSource = b or x) is still RB. The mod clears them only on foot, so menus keep B.
    bool meleeButton = true;
    bool grenadeButton = true;
    // Comfort (game/comfort, research/31): the mod turns the player itself (snap, or smooth at its own speed), so the
    // game sees no right-stick X from the motion controllers (a real pad's still reaches it). Never while the squad
    // menu or the game's wheel owns the stick. The mod sets it only on foot.
    bool modTurns = false;
    // The left stick's forward follows the left controller's yaw (laid flat) instead of the head's: the host turns
    // the motion controllers' left stick before it merges them (needs the poses and Halcyon's head look, so it isn't
    // in FromControllers). The mod sets it only on foot, outside menus and wheels.
    bool handWalk = false;
    // The physical Mako controls (game/MakoControls, research/46). makoDrive: the mod drives, so the game sees no left stick
    // from the motion controllers (a real pad's still reaches it; the mod's values overwrite the result anyway). makoLever:
    // the left hand holds the throttle lever: X is the game's A (jump jets; upright when flipped), Y the game's LB (boost).
    // makoStick: the right hand holds the drive stick: the right stick is the turret's (kept from the game until centred), A
    // is the game's RB (the cannon); the trigger stays RT (the machine gun). Set only in the Mako.
    bool makoDrive = false;
    bool makoLever = false;
    bool makoStick = false;
    // The cockpit rides in the Mako (research/47 "Riding in the Mako"): the head looks round the cockpit, so the host's
    // renderer turns the view with the head in game mode 1 too, where it parks head look for the chase camera. Not a pad
    // mapping option; it travels with them.
    bool cockpitLook = false;
    // The player is physically crouched (game/posture's detector, on foot in VR): the host's constant eye then also covers
    // the crouch camera modes, so only the real head lowers the view (research/38 B step 2). Travels with the options.
    bool physicalCrouch = false;
    // The power wheel at the left hand is open (game/power_wheel, research/55): the left stick, L3, X, the left trigger and the
    // left grip are its own (Latches::powerHeld keeps each from the game until released or centred after it closes). The
    // right hand stays the game's. Set only on foot.
    bool powerWheel = false;
    // The hand wheel is enabled on foot, including while CLOSED: X is never a game button or an RB source.
    bool handPowerWheel = false;
    // Squad placement's B is held (game/SquadPlace): the right stick steps its selector, so the game sees it centred (no turn,
    // no camera). Set only on foot.
    bool squadPlace = false;
    // The squad's power wheel at the right hand is open (game/SquadPowerWheel, the owner 2026-12-01): the right stick picks on
    // it, so the game sees it centred, and A orders the lit power: a press that begins while it's set is kept from the game until
    // released (Latches::aKept), whatever the flag does meanwhile. The left trigger reaches the game as nothing meanwhile (no LT,
    // no LB: the game's weapon wheel would pause the world under it). Set only on foot. Travels across the boundary
    // (kFlagSquadPowers).
    bool squadPowers = false;
    // Vehicle optics (Mako / Hammerhead) owns R3 this tick (HostServices v58, widened 64-bit flag): keep R3 from the game.
    bool vehicleOpticsR3 = false;
    // Vehicle HOTAS active (HostServices v58, widened 64-bit flag).
    bool vehicleHotas = false;
    SupportInput support;
};

// Options across the host/mod boundary (HostServices::setSupportGrip): flags. A host older than a
// flag ignores it (the mapping then works as before it).
inline constexpr std::uint32_t kFlagLeftTrigger = 1;  // Options::leftTrigger
inline constexpr std::uint32_t kFlagSupportAims = 2;  // Options::supportAims
inline constexpr std::uint32_t kFlagGripShoulder = 4;         // Options::gripShoulder
inline constexpr std::uint32_t kFlagLeftTriggerShoulder = 8;  // Options::leftTriggerShoulder
inline constexpr std::uint32_t kFlagRightGripFree = 16;       // Options::rightGripFree
inline constexpr std::uint32_t kFlagRightGripHolds = 32;      // Options::rightGripHolds (host v10)
// 64 was kFlagSquadMenu (our drawn squad menu, host v11; removed 2026-11-18): retired, never reuse it.
inline constexpr std::uint32_t kFlagNativeWheel = 128;        // Options::nativeWheel (host v12)
inline constexpr std::uint32_t kRbSourceShift = 8;            // Options::rbSource in bits 8-11 (host v10)
inline constexpr std::uint32_t kRbSourceMask = 0xFu << kRbSourceShift;
inline constexpr std::uint32_t kFlagWheelPressA = 1u << 12;   // Options::wheelPressA (host v12)
inline constexpr std::uint32_t kWheelStickShift = 13;         // Options::wheelStick in bits 13-14 (host v12)
inline constexpr std::uint32_t kWheelStickMask = 3u << kWheelStickShift;
// Inverted, so 0 (an older mod, or none sent) keeps both buttons (host v14).
inline constexpr std::uint32_t kFlagNoMeleeButton = 1u << 15;    // !Options::meleeButton
inline constexpr std::uint32_t kFlagNoGrenadeButton = 1u << 16;  // !Options::grenadeButton
inline constexpr std::uint32_t kFlagModTurns = 1u << 17;         // Options::modTurns (host v17)
inline constexpr std::uint32_t kFlagHandWalk = 1u << 18;         // Options::handWalk (host v17)
inline constexpr std::uint32_t kFlagMakoDrive = 1u << 19;        // Options::makoDrive (host v23)
inline constexpr std::uint32_t kFlagMakoLever = 1u << 20;        // Options::makoLever (host v23)
inline constexpr std::uint32_t kFlagMakoStick = 1u << 21;        // Options::makoStick (host v23)
inline constexpr std::uint32_t kFlagCockpitLook = 1u << 22;      // Options::cockpitLook (a host of 2026-11-03 or later)
inline constexpr std::uint32_t kFlagPhysicalCrouch = 1u << 23;   // Options::physicalCrouch (a host of 2026-11-04 or later)
inline constexpr std::uint32_t kFlagPowerWheel = 1u << 24;       // Options::powerWheel (host v28)
inline constexpr std::uint32_t kFlagModPowerHold = 1u << 25;     // Options::modPowerHold (a host of 2026-11-05 or later)
inline constexpr std::uint32_t kFlagSquadPlace = 1u << 26;       // Options::squadPlace (a v32 host of 2026-11-05 or later)
inline constexpr std::uint32_t kFlagHandPowerWheel = 1u << 27;   // Options::handPowerWheel (2026-11-07)
inline constexpr std::uint32_t kFlagModCrouchClick = 1u << 28;   // Options::modCrouchClick (2026-11-18)
inline constexpr std::uint32_t kFlagModOwnsY = 1u << 29;       // Options::modOwnsY (2026-11-29)
inline constexpr std::uint32_t kFlagBAsGameY = 1u << 30;       // Options::bAsGameY (2026-11-29)
// The last 32-bit flag; bits 32..63 travel via HostServices v58 setPadPolicy (core/vr/PadPolicy.hpp).
inline constexpr std::uint32_t kFlagSquadPowers = 1u << 31;    // Options::squadPowers (HostServices v51, 2026-12-01)
inline constexpr std::uint64_t kFlagVehicleOpticsR3 = 1ull << 32;  // Options::vehicleOpticsR3 (HostServices v58)
inline constexpr std::uint64_t kFlagVehicleHotas = 1ull << 33;     // Options::vehicleHotas (HostServices v58)
std::uint32_t ToFlags(Options const& options);
std::uint64_t ToFlags64(Options const& options);
Options FromFlags(float distance, float acquire, float release, std::uint32_t flags);
Options FromFlags64(float distance, float acquire, float release, std::uint64_t flags);

XINPUT_GAMEPAD FromControllers(vr::controllers::State const& state, Latches& latches, Options const& options);
// Default options: no support grip, LT from the left trigger (the mapping before the support grip).
XINPUT_GAMEPAD FromControllers(vr::controllers::State const& state, Latches& latches);

// Both pads at once: buttons combined, each stick and trigger taken from whichever is pushed
// further, so a real gamepad keeps working next to the motion controllers.
XINPUT_GAMEPAD Merge(XINPUT_GAMEPAD const& a, XINPUT_GAMEPAD const& b);

// Turns a stick by `yawUnits` (Unreal units, + = right), so pushing forward moves the character
// where the player looks rather than where the game camera faces.
void RotateStick(SHORT& x, SHORT& y, int yawUnits);

} // namespace mevr::game::gamepad
