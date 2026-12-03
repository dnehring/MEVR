// SPDX-License-Identifier: MIT
// Offline tests for the power wheel in the game (research/55): the left hand's controls through an opening
// (core/vr/PowerWheel's Machine), the wheel's placement and the hand's offset in its plane, the shared power table, the
// host's latest view, and the pad mapping's power wheel option (game/GamepadMapping). The layout and pick are in
// tests/Main.cpp (TestPowerWheel).

#include "core/vr/Controllers.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/NativePower.hpp"
#include "core/vr/FootControls.hpp"
#include "game/GamepadMapping.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <limits>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/PowerWheelTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace pw = mevr::vr::power_wheel;
namespace pad = mevr::game::gamepad;

bool Close(float a, float b, float tolerance = 1e-3f) {
    return std::abs(a - b) <= tolerance;
}

// One step of the machine at `time` with X `button`, the hand at (x, y) metres, the trigger and grip as given.
pw::Event Step(pw::Machine& m, std::vector<float> const& angles, double time, bool button, float x = 0.0f, float y = 0.0f,
    float trigger = 0.0f, float grip = 0.0f, bool allowed = true, float stickX = 0.0f, float stickY = 0.0f) {
    pw::MachineInput in;
    in.time = time;
    in.allowed = allowed;
    in.button = button;
    in.handValid = true;
    in.hand = {x, y};
    in.trigger = trigger;
    in.grip = grip;
    in.stickX = stickX;
    in.stickY = stickY;
    return pw::Step(m, in, angles, pw::Settings{});
}

void TestMachine() {
    std::vector<float> const six = pw::Angles(6);  // 2 is near the top (82.8), 3 to the upper right (32.2)

    // Held: X opens it, the hand moves up (tile 2), letting go equips it.
    {
        pw::Machine m;
        CHECK(Step(m, six, 0.0, false) == pw::Event::None);
        CHECK(Step(m, six, 0.1, true) == pw::Event::Opened && m.open && m.serial == 1);
        CHECK(Step(m, six, 0.2, true, 0.0f, 0.01f) == pw::Event::None && m.selected == -1);  // inside the dead zone
        CHECK(Step(m, six, 0.3, true, 0.0f, 0.06f) == pw::Event::None && m.selected == 2);
        CHECK(Step(m, six, 0.6, false, 0.0f, 0.06f) == pw::Event::Equipped && !m.open && m.equipped == 2);
    }
    // Held and let go with nothing picked: closed unequipped.
    {
        pw::Machine m;
        Step(m, six, 0.0, true);
        CHECK(Step(m, six, 0.6, false) == pw::Event::Cancelled && !m.open);
    }
    // Tapped: it stays open; a pinch of the left trigger equips the pick.
    {
        pw::Machine m;
        Step(m, six, 0.0, true);
        CHECK(Step(m, six, 0.1, false) == pw::Event::None && m.open && m.toggled);
        Step(m, six, 0.3, false, 0.06f, 0.04f);  // to the upper right: tile 3
        CHECK(m.selected == 3);
        CHECK(Step(m, six, 0.4, false, 0.06f, 0.04f, 0.9f) == pw::Event::Equipped && m.equipped == 3);
    }
    // Tapped, then X again equips the pick; with nothing picked it just closes.
    {
        pw::Machine m;
        Step(m, six, 0.0, true);
        Step(m, six, 0.1, false);
        Step(m, six, 0.3, false, -0.06f, 0.0f);  // left: tile 0
        CHECK(Step(m, six, 0.5, true, -0.06f, 0.0f) == pw::Event::Equipped && m.equipped == 0);
        pw::Machine n;
        Step(n, six, 0.0, true);
        Step(n, six, 0.1, false);
        CHECK(Step(n, six, 0.5, true) == pw::Event::Cancelled && !n.open);
    }
    // A trigger already held when it opens confirms nothing until let go and pulled again; a grip squeeze also equips.
    {
        pw::Machine m;
        Step(m, six, 0.0, true, 0.0f, 0.0f, 0.9f);
        Step(m, six, 0.1, false, 0.0f, 0.06f, 0.9f);  // a tap; the hand up
        CHECK(m.open && m.selected == 2);
        CHECK(Step(m, six, 0.2, false, 0.0f, 0.06f, 0.9f) == pw::Event::None && m.open);
        CHECK(Step(m, six, 0.3, false, 0.0f, 0.06f, 0.0f) == pw::Event::None && m.open);
        CHECK(Step(m, six, 0.4, false, 0.0f, 0.06f, 0.0f, 0.9f) == pw::Event::Equipped && m.equipped == 2);
    }
    // The stick picks by its direction; let go, the hand (still where it was) doesn't take over until it moves on.
    {
        pw::Machine m;
        Step(m, six, 0.0, true, 0.05f, 0.0f);
        Step(m, six, 0.1, true, 0.05f, 0.0f, 0.0f, 0.0f, true, -1.0f, 0.0f);  // the stick left: tile 0
        CHECK(m.selected == 0);
        Step(m, six, 0.2, true, 0.05f, 0.0f);  // stick centred, the hand still to the right
        CHECK(m.selected == 0);
        Step(m, six, 0.3, true, 0.0f, 0.07f);  // the hand moves on, up
        CHECK(m.selected == 2);
    }
    // Leaving the allowed state closes it unequipped; nothing opens while not allowed or with no powers.
    {
        pw::Machine m;
        Step(m, six, 0.0, true);
        CHECK(Step(m, six, 0.1, true, 0.0f, 0.06f, 0.0f, 0.0f, false) == pw::Event::Cancelled && !m.open);
        pw::Machine n;
        CHECK(Step(n, six, 0.0, true, 0.0f, 0.0f, 0.0f, 0.0f, false) == pw::Event::None && !n.open);
        CHECK(Step(n, {}, 0.1, false) == pw::Event::None);
        CHECK(Step(n, {}, 0.2, true) == pw::Event::None && !n.open);
    }
}

void TestPlacement() {
    // The palm half a metre ahead of the eye and a little low: the wheel faces the eye, upright.
    XrVector3f const eye{0.0f, 1.6f, 0.0f};
    XrVector3f const palm{0.0f, 1.3f, -0.5f};
    XrPosef const wheel = pw::Place(palm, eye, 0.04f);
    float const d = std::hypot(wheel.position.y - palm.y, wheel.position.z - palm.z);
    CHECK(Close(d, 0.04f));
    CHECK(wheel.position.z > palm.z && wheel.position.y > palm.y);  // moved toward the eye
    pw::Vec2 const centre = pw::InPlane(wheel, wheel.position);
    CHECK(Close(centre.x, 0.0f) && Close(centre.y, 0.0f));
    // A point to the right of the wheel as the eye sees it (+x), and one above (+y).
    pw::Vec2 const right = pw::InPlane(wheel, {wheel.position.x + 0.1f, wheel.position.y, wheel.position.z});
    CHECK(Close(right.x, 0.1f) && Close(right.y, 0.0f));
    pw::Vec2 const up = pw::InPlane(wheel, {wheel.position.x, wheel.position.y + 0.1f, wheel.position.z});
    CHECK(Close(up.y, 0.1f * 0.5f / std::hypot(0.3f, 0.5f), 2e-3f) && Close(up.x, 0.0f));  // the wheel leans back 31 degrees to face the eye
    // Its +Z points at the eye.
    float const qx = wheel.orientation.x, qy = wheel.orientation.y, qz = wheel.orientation.z, qw = wheel.orientation.w;
    XrVector3f const z{2.0f * (qx * qz + qw * qy), 2.0f * (qy * qz - qw * qx), 1.0f - 2.0f * (qx * qx + qy * qy)};
    float const toEyeY = eye.y - wheel.position.y;
    float const toEyeZ = eye.z - wheel.position.z;
    float const length = std::hypot(toEyeY, toEyeZ);
    CHECK(Close(z.x, 0.0f) && Close(z.y, toEyeY / length) && Close(z.z, toEyeZ / length));
}

void TestSource() {
    // The omni-tool's display rides on the left grip: into its frame and back (a grip turned 90 degrees about up).
    XrPosef grip{{0.0f, 0.70710678f, 0.0f, 0.70710678f}, {0.2f, 1.2f, -0.4f}};
    XrVector3f const local = pw::ToFrame(grip, {1.2f, 1.2f, -0.4f});  // 1 m along world +x
    CHECK(Close(local.x, 0.0f) && Close(local.y, 0.0f) && Close(local.z, 1.0f));
    XrVector3f const back = pw::FromFrame(grip, local);
    CHECK(Close(back.x, 1.2f) && Close(back.y, 1.2f) && Close(back.z, -0.4f));
    // Where the eye sees the display on the wheel: straight ahead and level, the wheel 0.46 m out facing the eye.
    XrVector3f const eye{0.0f, 1.6f, 0.0f};
    XrPosef const wheel = pw::Place({0.0f, 1.6f, -0.5f}, eye, 0.04f);
    CHECK(Close(wheel.position.z, -0.46f));
    // 5 cm behind the wheel's plane and 5 cm right: seen nearer the centre than straight across (0.05 x 0.46 / 0.51).
    pw::Vec2 const behind = pw::SeenInPlane(wheel, eye, {0.05f, 1.6f, -0.51f});
    CHECK(Close(behind.x, 0.05f * 0.46f / 0.51f) && Close(behind.y, 0.0f));
    // 6 cm in front of it (between the eye and the wheel): seen further out (0.05 x 0.46 / 0.40), and 2 cm up likewise.
    pw::Vec2 const front = pw::SeenInPlane(wheel, eye, {0.05f, 1.62f, -0.40f});
    CHECK(Close(front.x, 0.05f * 0.46f / 0.40f) && Close(front.y, 0.02f * 0.46f / 0.40f));
    // On the plane itself: where it is.
    pw::Vec2 const on = pw::SeenInPlane(wheel, eye, {-0.07f, 1.55f, -0.46f});
    CHECK(Close(on.x, -0.07f) && Close(on.y, -0.05f));
    // A line along the plane (the eye beside the display) or a display behind the eye: straight across, no wild point.
    XrPosef const edgeOn = pw::Place({0.0f, 1.6f, -0.5f}, {0.0f, 1.6f, 0.0f}, 0.04f);
    pw::Vec2 const along = pw::SeenInPlane(edgeOn, {-0.5f, 1.6f, -0.46f}, {0.1f, 1.6f, -0.46f});
    CHECK(Close(along.x, 0.1f) && Close(along.y, 0.0f));
    pw::Vec2 const behindEye = pw::SeenInPlane(wheel, eye, {0.05f, 1.6f, 0.2f});
    CHECK(Close(behindEye.x, 0.05f) && Close(behindEye.y, 0.0f));
}

void TestCoach() {
    // What the card after an equip shows: the gesture when the power has one, else by how it aims.
    auto coach = [](char const* label, bool gestures) {
        pw::PowerInfo const* const p = pw::FindPower(label);
        return p == nullptr ? pw::Coach::None : pw::CoachFor(p->aim, gestures ? pw::SelfGestureFor(label) : pw::SelfGesture::None);
    };
    CHECK(coach("TK_Throw", true) == pw::Coach::Target);
    CHECK(coach("SD_Singularity", true) == pw::Coach::Place && coach("EL_EMP_Delivery", true) == pw::Coach::Place);
    CHECK(coach("KF_Barrier", true) == pw::Coach::Chest && coach("SW_Critical", true) == pw::Coach::Gun);
    CHECK(coach("TC_TakeDown", true) == pw::Coach::Raise);
    // The gestures off: a power that aims at nothing is pushed forward.
    CHECK(coach("KF_Barrier", false) == pw::Coach::Forward && coach("TK_Throw", false) == pw::Coach::Target);
    // Every kind has two lines and a name; None has none.
    for (pw::Coach c : {pw::Coach::Target, pw::Coach::Place, pw::Coach::Forward, pw::Coach::Chest, pw::Coach::Gun, pw::Coach::Raise}) {
        pw::CoachText const t = pw::CoachLines(c);
        CHECK(t.line1[0] != '\0' && t.line2[0] != '\0' && std::string(pw::Name(c)) != "none");
    }
    CHECK(pw::CoachLines(pw::Coach::None).line1[0] == '\0' && std::string(pw::Name(pw::Coach::None)) == "none");
}

void TestTableAndView() {
    pw::PowerInfo const* const thr = pw::FindPower("TK_Throw");
    CHECK(thr != nullptr && thr->icon == 1 && thr->discipline == 0);
    pw::PowerInfo const* const overload = pw::FindPower("EL_EMP_Delivery");
    CHECK(overload != nullptr && overload->discipline == 1 && overload->icon == 7);
    pw::PowerInfo const* const assassination = pw::FindPower("SW_Critical");
    CHECK(assassination != nullptr && assassination->icon == 19 && assassination->discipline == 2);
    CHECK(pw::FindPower("Rifle_Butt") == nullptr && pw::FindPower("MD_Heal") == nullptr && pw::FindPower(nullptr) == nullptr);

    pw::View view;
    view.open = 1;
    view.count = 2;
    view.selected = 1;
    pw::Publish(view);
    pw::View const latest = pw::Latest();
    CHECK(latest.open == 1 && latest.count == 2 && latest.selected == 1 && latest.size == sizeof(pw::View));
    view.open = 0;
    pw::Publish(view);
    CHECK(pw::Latest().open == 0);
}

void TestPad() {
    mevr::vr::controllers::State in;
    in.active = true;
    in.left.stickY = 1.0f;
    in.left.primary = true;
    in.left.trigger = 1.0f;
    in.left.squeeze = 1.0f;
    in.left.stickClick = true;
    in.right.stickX = 1.0f;
    in.right.primary = true;
    pad::Latches latches;
    pad::Options options;
    options.powerWheel = true;
    XINPUT_GAMEPAD const open = pad::FromControllers(in, latches, options);
    CHECK(open.sThumbLY == 0 && open.bLeftTrigger == 0);
    CHECK((open.wButtons & (XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_LEFT_THUMB)) == 0);
    CHECK(open.sThumbRX != 0 && (open.wButtons & XINPUT_GAMEPAD_A) != 0);  // the right hand stays the game's
    // Closed with everything still held: kept from the game until each is let go.
    options.powerWheel = false;
    XINPUT_GAMEPAD const held = pad::FromControllers(in, latches, options);
    CHECK(held.sThumbLY == 0 && held.bLeftTrigger == 0 && (held.wButtons & XINPUT_GAMEPAD_X) == 0);
    in.left = {};
    pad::FromControllers(in, latches, options);
    in.left.stickY = 1.0f;
    in.left.primary = true;
    XINPUT_GAMEPAD const free = pad::FromControllers(in, latches, options);
    CHECK(free.sThumbLY != 0 && (free.wButtons & XINPUT_GAMEPAD_X) != 0);
    // The flag across the boundary.
    pad::Options flagged;
    flagged.powerWheel = true;
    CHECK(pad::FromFlags(-1.0f, 0.1f, 0.2f, pad::ToFlags(flagged)).powerWheel);
    CHECK(!pad::FromFlags(-1.0f, 0.1f, 0.2f, pad::ToFlags(pad::Options{})).powerWheel);
}

// The right stick click held opens the game's power wheel, let go closes it; a tap, a chord, a press while turning and
// the second click of the double-click recenter open nothing (gamepad::PowerHoldFromStickClick).
void TestPowerHold() {
    using Phase = pad::PowerHold::Phase;
    pad::PowerHold s;
    pad::RbClickInput in;
    in.enabled = true;
    std::uint64_t now = 10000;
    auto const step = [&](bool click, std::uint64_t after) {
        now += after;
        in.click = click;
        in.nowMs = now;
        return pad::PowerHoldFromStickClick(s, in);
    };
    // A hold: nothing until kPowerHoldMs, then open once; it stays up after the release, the next click closes it (2026-11-29).
    CHECK(!step(true, 0).open && s.phase == Phase::Pending);
    CHECK(!step(true, pad::kPowerHoldMs - 1).open);
    pad::PowerHoldStep const opened = step(true, 1);
    CHECK(opened.open && !opened.close && s.phase == Phase::Open);
    CHECK(!step(true, 2000).open);  // held on: no second open
    pad::PowerHoldStep const released = step(false, 10);
    CHECK(!released.close && !released.open && s.phase == Phase::Open);
    pad::PowerHoldStep const closed = step(true, 3000);
    CHECK(closed.close && !closed.open && s.phase == Phase::Ignored);
    CHECK(!step(false, 50).open && s.phase == Phase::Idle);
    // A tap: open once the double-click window has passed, then the next click closes it.
    now += 1000;
    pad::PowerHoldStep const tapDown = step(true, 0);
    pad::PowerHoldStep const tapUp = step(false, 80);
    CHECK(!tapDown.open && !tapUp.open && s.phase == Phase::TapWait);
    CHECK(!step(false, pad::kRbDoubleClickMs - 80).open);
    CHECK(step(false, 1).open && s.phase == Phase::Open);
    CHECK(step(true, 500).close);
    step(false, 50);
    // The game closed it (a power picked): the next click opens again instead of closing nothing.
    now += 1000;
    step(true, 0);
    CHECK(step(true, pad::kPowerHoldMs).open);
    step(false, 10);
    pad::PowerWheelClosedByGame(s);
    CHECK(s.phase == Phase::Idle);
    now += 1000;
    step(true, 0);
    CHECK(step(true, pad::kPowerHoldMs).open);
    step(false, 10);
    CHECK(step(true, 200).close);
    step(false, 10);
    // A double-click (the recenter), the second click held: neither opens.
    now += 1000;
    step(true, 0);
    step(false, 60);
    CHECK(!step(true, 100).open && s.phase == Phase::Ignored);
    CHECK(!step(true, 1000).open);
    CHECK(!step(false, 10).close && s.phase == Phase::Idle);
    // With the left stick click (the both-sticks chord), before or during the hold: nothing.
    now += 1000;
    in.otherClick = true;
    CHECK(!step(true, 0).open && s.phase == Phase::Ignored);
    CHECK(!step(true, 1000).open);
    in.otherClick = false;
    step(false, 10);
    now += 1000;
    step(true, 0);
    in.otherClick = true;
    CHECK(!step(true, 50).open && s.phase == Phase::Ignored);
    in.otherClick = false;
    CHECK(!step(true, 1000).open);
    step(false, 10);
    // Pressed while turning: nothing; tilting after the press steers the wheel and keeps it.
    now += 1000;
    in.stickX = 0.9f;
    CHECK(!step(true, 0).open && s.phase == Phase::Ignored);
    CHECK(!step(true, 1000).open);
    step(false, 10);
    in.stickX = 0.0f;
    now += 1000;
    step(true, 0);
    in.stickX = 0.9f;
    CHECK(step(true, pad::kPowerHoldMs).open);
    CHECK(!step(false, 500).close);  // steering with the click let go: still up
    in.stickX = 0.0f;
    CHECK(step(true, 500).close);
    step(false, 10);
    // Not the source (or no clock): nothing opens; a wheel already open still closes at the next click.
    now += 1000;
    in.enabled = false;
    CHECK(!step(true, 0).open && !step(true, 1000).open);
    step(false, 10);
    in.enabled = true;
    now += 1000;
    step(true, 0);
    CHECK(step(true, pad::kPowerHoldMs).open);
    in.enabled = false;
    CHECK(!step(false, 10).close);
    CHECK(step(true, 300).close);
    step(false, 10);
    in.enabled = true;
    pad::PowerHold noClock;
    pad::RbClickInput none;
    none.enabled = true;
    none.click = true;
    CHECK(!pad::PowerHoldFromStickClick(noClock, none).open && !pad::PowerHoldFromStickClick(noClock, none).open);

    // The host: with modPowerHold the click is never RB (a long hold neither), still R3 for Halcyon's recenter.
    mevr::vr::controllers::State c;
    c.active = true;
    c.right.stickClick = true;
    pad::Latches latches;
    pad::Options options;
    options.rightGripHolds = true;
    options.rbSource = pad::RbSource::RightStickClick;
    options.modPowerHold = true;
    WORD seen = 0;
    for (std::uint64_t t = 1000; t <= 2000; t += 50) {
        c.timeMs = t;
        seen = static_cast<WORD>(seen | pad::FromControllers(c, latches, options).wButtons);
    }
    CHECK((seen & XINPUT_GAMEPAD_RIGHT_SHOULDER) == 0 && (seen & XINPUT_GAMEPAD_RIGHT_THUMB) != 0);
    // Without it the same hold is RB, as before.
    pad::Latches before;
    options.modPowerHold = false;
    c.right.stickClick = false;
    c.timeMs = 3000;
    pad::FromControllers(c, before, options);
    c.right.stickClick = true;
    WORD rb = 0;
    for (std::uint64_t t = 3050; t <= 4000; t += 50) {
        c.timeMs = t;
        rb = static_cast<WORD>(rb | pad::FromControllers(c, before, options).wButtons);
    }
    CHECK((rb & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0);
    // The flag across the boundary.
    pad::Options flagged;
    flagged.modPowerHold = true;
    CHECK(pad::FromFlags(-1.0f, 0.1f, 0.2f, pad::ToFlags(flagged)).modPowerHold);
    CHECK(!pad::FromFlags(-1.0f, 0.1f, 0.2f, pad::ToFlags(pad::Options{})).modPowerHold);
}

// The sequels' hosts keep a click the mod owns from the game (Options::keepPowerClick; the owner, 2026-11-17, question 14:
// ME2's and ME3's R3 open the area map). Each press is decided when it goes down; a kept tap gives no gate pulse after its
// release; LE1 (no keepPowerClick) still sends R3.
void TestPowerClickKept() {
    auto const seen = [](pad::Latches& latches, pad::Options const& options, bool click, std::uint64_t from, std::uint64_t to) {
        mevr::vr::controllers::State c;
        c.active = true;
        c.right.stickClick = click;
        WORD buttons = 0;
        for (std::uint64_t t = from; t <= to; t += 16) {
            c.timeMs = t;
            buttons = static_cast<WORD>(buttons | pad::FromControllers(c, latches, options).wButtons);
        }
        return buttons;
    };
    pad::Options sequel;
    sequel.rightGripHolds = true;
    sequel.rbSource = pad::RbSource::RightStickClick;
    sequel.modPowerHold = true;
    sequel.keepPowerClick = true;
    sequel.gateRightClick = true;  // ME2's and ME3's pad path
    // A hold (the power wheel's) and a tap: never R3, never RB; nothing after the tap's release (no gate pulse).
    {
        pad::Latches latches;
        CHECK((seen(latches, sequel, false, 1000, 1100) & XINPUT_GAMEPAD_RIGHT_THUMB) == 0);
        WORD const hold = seen(latches, sequel, true, 1116, 2600);
        CHECK((hold & (XINPUT_GAMEPAD_RIGHT_THUMB | XINPUT_GAMEPAD_RIGHT_SHOULDER)) == 0 && latches.rightClickKept);
        CHECK((seen(latches, sequel, false, 2616, 3200) & XINPUT_GAMEPAD_RIGHT_THUMB) == 0 && !latches.rightClickKept);
        WORD const tap = seen(latches, sequel, true, 3216, 3280);
        WORD const after = seen(latches, sequel, false, 3296, 4000);
        CHECK(((tap | after) & (XINPUT_GAMEPAD_RIGHT_THUMB | XINPUT_GAMEPAD_RIGHT_SHOULDER)) == 0);
    }
    // Ungated (a host without the chord's gate) the same.
    {
        pad::Options ungated = sequel;
        ungated.gateRightClick = false;
        pad::Latches latches;
        CHECK((seen(latches, ungated, true, 1000, 1800) & XINPUT_GAMEPAD_RIGHT_THUMB) == 0);
    }
    // A press keeps the meaning it began with: kept while the mod stops owning the click mid-press (a wheel opening, a stale
    // tick), and a press begun before the mod owned it (a menu, a conversation) stays R3 until it's let go.
    {
        pad::Latches latches;
        seen(latches, sequel, true, 1000, 1200);
        pad::Options notOwned = sequel;
        notOwned.modPowerHold = false;
        CHECK((seen(latches, notOwned, true, 1216, 1800) & XINPUT_GAMEPAD_RIGHT_THUMB) == 0);
        seen(latches, notOwned, false, 1816, 2000);
        CHECK((seen(latches, notOwned, true, 2016, 2400) & XINPUT_GAMEPAD_RIGHT_THUMB) != 0);  // not the mod's: the game's R3
        CHECK((seen(latches, sequel, true, 2416, 2800) & XINPUT_GAMEPAD_RIGHT_THUMB) != 0);   // still that press
        seen(latches, sequel, false, 2816, 3000);
        CHECK((seen(latches, sequel, true, 3016, 3400) & XINPUT_GAMEPAD_RIGHT_THUMB) == 0);   // a new press: the mod's
    }
    // LE1 (keepPowerClick off): the mod's click still reaches the game as R3 (Halcyon's double-click recenter reads it).
    {
        pad::Options le1 = sequel;
        le1.keepPowerClick = false;
        le1.gateRightClick = false;
        pad::Latches latches;
        CHECK((seen(latches, le1, true, 1000, 1500) & XINPUT_GAMEPAD_RIGHT_THUMB) != 0 && !latches.rightClickKept);
    }
    // Host-only: it never crosses the boundary.
    CHECK(!pad::FromFlags(-1.0f, 0.1f, 0.2f, pad::ToFlags(sequel)).keepPowerClick);
}

// The sequels' L3 is the crouch toggle the mod makes itself (the owner, 2026-11-18: ME2's L3 is the area map's and its objective
// locator, ME3's a point of interest's): the toggle through L3's own gate (gamepad::CrouchClickToggle) and the host keeping
// the press from the game (Options::modCrouchClick, keepCrouchClick); LE1 still sends L3 (its own ToggleCrouch).
void TestCrouchClick() {
    // The toggle: one per press, never for the both-sticks chord.
    auto const toggles = [](pad::CrouchClick& state, bool click, bool other, std::uint64_t from, std::uint64_t to) {
        int n = 0;
        for (std::uint64_t t = from; t <= to; t += 16) {
            n += pad::CrouchClickToggle(state, click, other, t) ? 1 : 0;
        }
        return n;
    };
    {
        pad::CrouchClick c;
        CHECK(toggles(c, false, false, 1000, 1100) == 0);
        CHECK(toggles(c, true, false, 1116, 1180) == 0);   // a quick click: nothing while it's down...
        CHECK(toggles(c, false, false, 1196, 1500) == 1);  // ... one toggle once it's let go
        CHECK(toggles(c, true, false, 2000, 2090) == 0);   // a held click: nothing in its first 100 ms...
        CHECK(toggles(c, true, false, 2106, 3000) == 1);   // ... one toggle then, however long it's held
        CHECK(toggles(c, false, false, 3016, 3500) == 0);  // the release toggles nothing
        CHECK(toggles(c, true, true, 4000, 4600) == 0);    // both sticks (our menu's hold): never a toggle
        CHECK(toggles(c, false, false, 4616, 5000) == 0);
        CHECK(toggles(c, true, true, 5000, 5100) == 0);    // the both-sticks tap (a snapshot): never a toggle
        CHECK(toggles(c, false, false, 5116, 5500) == 0);
    }
    // The host: the sequels keep the mod's L3 from the game, LE1 sends it.
    auto const seen = [](pad::Latches& latches, pad::Options const& options, bool click, std::uint64_t from, std::uint64_t to) {
        mevr::vr::controllers::State c;
        c.active = true;
        c.left.stickClick = click;
        WORD buttons = 0;
        for (std::uint64_t t = from; t <= to; t += 16) {
            c.timeMs = t;
            buttons = static_cast<WORD>(buttons | pad::FromControllers(c, latches, options).wButtons);
        }
        return buttons;
    };
    pad::Options sequel;
    sequel.modCrouchClick = true;
    sequel.keepCrouchClick = true;
    {
        pad::Latches latches;
        CHECK((seen(latches, sequel, true, 1000, 1600) & XINPUT_GAMEPAD_LEFT_THUMB) == 0 && latches.leftClickKept);
        CHECK((seen(latches, sequel, false, 1616, 2000) & XINPUT_GAMEPAD_LEFT_THUMB) == 0 && !latches.leftClickKept);
        WORD const tap = seen(latches, sequel, true, 2016, 2060);
        WORD const after = seen(latches, sequel, false, 2076, 2600);
        CHECK(((tap | after) & XINPUT_GAMEPAD_LEFT_THUMB) == 0);  // a kept tap: no gate pulse after its release
    }
    // Not the mod's (a menu, the Mako, a conversation): the game's L3, after L3's gate as before.
    {
        pad::Options notOwned = sequel;
        notOwned.modCrouchClick = false;
        pad::Latches latches;
        CHECK((seen(latches, notOwned, true, 1000, 1600) & XINPUT_GAMEPAD_LEFT_THUMB) != 0);
        // A press keeps the meaning it began with: owned again mid-press, still the game's.
        CHECK((seen(latches, sequel, true, 1616, 1800) & XINPUT_GAMEPAD_LEFT_THUMB) != 0);
    }
    // LE1 (keepCrouchClick off): L3 reaches the game whatever the mod says (ME1's own crouch toggle).
    {
        pad::Options le1 = sequel;
        le1.keepCrouchClick = false;
        pad::Latches latches;
        CHECK((seen(latches, le1, true, 1000, 1600) & XINPUT_GAMEPAD_LEFT_THUMB) != 0 && !latches.leftClickKept);
    }
    // The flag crosses the boundary; the keeping is host-only.
    CHECK(pad::FromFlags(-1.0f, 0.1f, 0.2f, pad::ToFlags(sequel)).modCrouchClick);
    CHECK(!pad::FromFlags(-1.0f, 0.1f, 0.2f, pad::ToFlags(pad::Options{})).modCrouchClick);
    CHECK(!pad::FromFlags(-1.0f, 0.1f, 0.2f, pad::ToFlags(sequel)).keepCrouchClick);
}

// What the mod closes around a hold (gamepad::WatchPowerWheel): the wheel it asked for at the release, a wheel the game
// opens late (ME3's EnterPowerWheel retries by a timer) within kPowerLateMs of that release, nothing it didn't ask for.
void TestPowerWheelWatch() {
    using Close = pad::PowerWheelClose;
    pad::PowerHoldStep const none;
    pad::PowerHoldStep open;
    open.open = true;
    pad::PowerHoldStep close;
    close.close = true;
    std::uint64_t now = 10000;
    // ME1 and ME2: open at once; held; closed at the release.
    {
        pad::PowerWheelWatch w;
        CHECK(pad::WatchPowerWheel(w, open, true, true, true, now) == Close::None && w.asked && w.opened);
        CHECK(pad::WatchPowerWheel(w, none, false, true, true, now + 500) == Close::None);
        CHECK(pad::WatchPowerWheel(w, close, false, true, false, now + 900) == Close::AtRelease && !w.asked);
        CHECK(w.lateUntilMs == 0);
        CHECK(pad::WatchPowerWheel(w, none, false, true, false, now + 950) == Close::None);  // nothing more of ours
    }
    // ME3 in an animated transition: shut at the call, open 0.2 s later while held: closed at the release.
    {
        pad::PowerWheelWatch w;
        CHECK(pad::WatchPowerWheel(w, open, true, false, true, now) == Close::None && w.asked && !w.opened);
        CHECK(pad::WatchPowerWheel(w, none, false, true, true, now + 200) == Close::None && w.opened);
        CHECK(pad::WatchPowerWheel(w, close, false, true, false, now + 600) == Close::AtRelease);
    }
    // ...or opened by its timer after the release: closed then, nobody holds it.
    {
        pad::PowerWheelWatch w;
        pad::WatchPowerWheel(w, open, true, false, true, now);
        CHECK(pad::WatchPowerWheel(w, close, false, false, false, now + 100) == Close::None && w.lateUntilMs == now + 100 + pad::kPowerLateMs);
        CHECK(pad::WatchPowerWheel(w, none, false, false, false, now + 200) == Close::None);
        CHECK(pad::WatchPowerWheel(w, none, false, true, false, now + 300) == Close::Late && w.lateUntilMs == 0);
        CHECK(pad::WatchPowerWheel(w, none, false, true, false, now + 350) == Close::None);  // once
    }
    // Refused for good (no combat here): the watch runs out and a later wheel is the player's own.
    {
        pad::PowerWheelWatch w;
        pad::WatchPowerWheel(w, open, true, false, true, now);
        pad::WatchPowerWheel(w, close, false, false, false, now + 100);
        CHECK(pad::WatchPowerWheel(w, none, false, false, false, now + 100 + pad::kPowerLateMs) == Close::None && w.lateUntilMs == 0);
        CHECK(pad::WatchPowerWheel(w, none, false, true, false, now + 2000) == Close::None);
    }
    // A new press ends the watch: what follows is that press's own.
    {
        pad::PowerWheelWatch w;
        pad::WatchPowerWheel(w, open, true, false, true, now);
        pad::WatchPowerWheel(w, close, false, false, false, now + 100);
        CHECK(pad::WatchPowerWheel(w, none, false, false, true, now + 150) == Close::None && w.lateUntilMs == 0);
        CHECK(pad::WatchPowerWheel(w, none, false, true, true, now + 200) == Close::None);
    }
    // Opened, then shut by the game before the release (a menu): nothing to close, and no late watch.
    {
        pad::PowerWheelWatch w;
        pad::WatchPowerWheel(w, open, true, true, true, now);
        pad::WatchPowerWheel(w, none, false, false, true, now + 300);
        CHECK(pad::WatchPowerWheel(w, close, false, false, false, now + 500) == Close::None && w.lateUntilMs == 0);
    }
    // Not asked (refused before the call: not on foot): the release closes nothing, even a wheel that is open.
    {
        pad::PowerWheelWatch w;
        CHECK(pad::WatchPowerWheel(w, open, false, true, true, now) == Close::None && !w.asked);
        CHECK(pad::WatchPowerWheel(w, close, false, true, false, now + 400) == Close::None && w.lateUntilMs == 0);
    }
}

}  // namespace

// The lock (research/55 section 4): taken within acquireDeg, the nearest angle winning, kept to keepDeg, held through a
// short block of the line of sight, let go after graceS of it.
// A hostile as the lock sees it: its id, the angle from the hand's ray, the distance, in sight or not, the angle from the gaze.
struct C : pw::LockCandidate {
    C(std::uint64_t i, float hand, float metres, bool inSight, float gaze = 180.0f) {
        id = i;
        angleDeg = hand;
        distanceM = metres;
        visible = inSight;
        gazeDeg = gaze;
    }
};

void TestLock() {
    pw::LockSettings s;  // acquire 9, keep 16, range 35 m, grace 0.35 s
    s.autoLock = false;  // pointing only (TestAutoLock has the resolver)
    pw::LockState state;
    // Nothing near the ray: none.
    CHECK(pw::UpdateLock(state, {C{1, 12.0f, 10.0f, true}}, 0.0, s) == 0);
    // Within acquireDeg: the smaller angle wins; out of sight or out of range: never taken.
    CHECK(pw::UpdateLock(state, {C{1, 8.0f, 10.0f, true}, C{2, 3.0f, 20.0f, true}, C{3, 1.0f, 5.0f, false}, C{4, 0.5f, 40.0f, true}}, 0.1,
              s) == 2);
    CHECK(state.target == 2 && state.since == 0.1);
    // Kept while it drifts past acquireDeg (to 14) even with another nearer the ray, and its time kept.
    CHECK(pw::UpdateLock(state, {C{1, 2.0f, 10.0f, true}, C{2, 14.0f, 20.0f, true}}, 0.2, s) == 2 && state.since == 0.1);
    // Past keepDeg: the best other.
    CHECK(pw::UpdateLock(state, {C{1, 2.0f, 10.0f, true}, C{2, 17.0f, 20.0f, true}}, 0.3, s) == 1 && state.since == 0.3);
    // A near tie: the nearer one (0.05 degree per metre).
    pw::LockState tie;
    CHECK(pw::UpdateLock(tie, {C{7, 4.0f, 30.0f, true}, C{8, 4.5f, 5.0f, true}}, 0.0, s) == 8);
    // Blocked for less than the grace: kept; longer: let go (and nothing else to take).
    pw::LockState blocked;
    CHECK(pw::UpdateLock(blocked, {C{5, 2.0f, 10.0f, true}}, 1.0, s) == 5);
    CHECK(pw::UpdateLock(blocked, {C{5, 2.0f, 10.0f, false}}, 1.1, s) == 5);
    CHECK(pw::UpdateLock(blocked, {C{5, 2.0f, 10.0f, false}}, 1.4, s) == 5);
    CHECK(pw::UpdateLock(blocked, {C{5, 2.0f, 10.0f, false}}, 1.5, s) == 0);
    // Seen again: taken again, and a fresh block starts its own grace.
    CHECK(pw::UpdateLock(blocked, {C{5, 2.0f, 10.0f, true}}, 1.6, s) == 5);
    CHECK(pw::UpdateLock(blocked, {C{5, 2.0f, 10.0f, false}}, 1.7, s) == 5 && blocked.blockedSince == 1.7);
    CHECK(pw::UpdateLock(blocked, {C{5, 2.0f, 10.0f, true}}, 1.8, s) == 5 && blocked.blockedSince < 0.0);
    // Gone from the list (dead, out of the scan): let go.
    CHECK(pw::UpdateLock(blocked, {}, 1.9, s) == 0 && blocked.target == 0);
    // Round cover (research/86 section 10.10): with coverS, a locked enemy that goes behind cover stays locked that long, and a
    // hidden one is still never taken in the first place.
    pw::LockSettings cover = s;
    cover.coverS = 3.0f;
    pw::LockState hidden;
    CHECK(pw::UpdateLock(hidden, {C{6, 2.0f, 10.0f, true}}, 0.0, cover) == 6);
    CHECK(pw::UpdateLock(hidden, {C{6, 3.0f, 10.0f, false}}, 0.5, cover) == 6);
    CHECK(pw::UpdateLock(hidden, {C{6, 3.0f, 10.0f, false}}, 3.4, cover) == 6);
    CHECK(pw::UpdateLock(hidden, {C{6, 3.0f, 10.0f, false}}, 3.6, cover) == 0);
    pw::LockState never;
    CHECK(pw::UpdateLock(never, {C{6, 1.0f, 10.0f, false}}, 0.0, cover) == 0);
}

// The automatic resolver: nothing pointed at, the hostile the hand (within 30 degrees) and the gaze (within 20) agree on best;
// pointing at another takes over; an automatic lock that's then pointed at stays, now pointed.
void TestAutoLock() {
    pw::LockSettings const s;
    // Nothing within 9 degrees of the hand: the one the gaze is on (hand 25, gaze 2) beats one nearer the hand (15) but off the
    // gaze (18); one outside both cones or out of sight is never taken.
    pw::LockState state;
    CHECK(pw::UpdateLock(state, {C{1, 15.0f, 10.0f, true, 18.0f}, C{2, 25.0f, 10.0f, true, 2.0f}, C{3, 40.0f, 5.0f, true, 30.0f}}, 0.0, s) == 2);
    CHECK(state.automatic && state.since == 0.0);
    pw::LockState none;
    CHECK(pw::UpdateLock(none, {C{3, 40.0f, 5.0f, true, 30.0f}, C{4, 1.0f, 5.0f, false, 1.0f}}, 0.0, s) == 0);
    // Kept while it drifts within the cones plus 6 degrees (hand 33, gaze 24: both past the cones, within the margin).
    CHECK(pw::UpdateLock(state, {C{2, 33.0f, 10.0f, true, 24.0f}}, 0.1, s) == 2 && state.since == 0.0);
    // Another pointed at (within 9 degrees of the hand) takes over at once.
    CHECK(pw::UpdateLock(state, {C{2, 20.0f, 10.0f, true, 2.0f}, C{5, 5.0f, 12.0f, true, 30.0f}}, 0.2, s) == 5 && !state.automatic);
    // The pointed one drifts past keepDeg (16) but stays within the automatic cones: the same target, now automatic, its
    // time kept.
    CHECK(pw::UpdateLock(state, {C{5, 20.0f, 12.0f, true, 30.0f}}, 0.3, s) == 5 && state.automatic && state.since == 0.2);
    // An automatic target pointed at becomes a pointed lock, the same target.
    CHECK(pw::UpdateLock(state, {C{5, 4.0f, 12.0f, true, 30.0f}}, 0.4, s) == 5 && !state.automatic && state.since == 0.2);
    // Out of both cones and the margin: let go.
    pw::LockState drift;
    CHECK(pw::UpdateLock(drift, {C{6, 25.0f, 10.0f, true, 25.0f}}, 0.0, s) == 6 && drift.automatic);
    CHECK(pw::UpdateLock(drift, {C{6, 37.0f, 10.0f, true, 27.0f}}, 0.1, s) == 0);
}

// Enemy first (research/86 section 10.11): the lock, else the sought enemy, else a place power's spot, else nothing; and the seek's
// order, steady for the marker.
void TestEnemyFirst() {
    using pw::AimPick;
    // Every aimed power: a lock wins, then a sought enemy, whatever the power's kind.
    CHECK(pw::PickAim(pw::Aim::Target, true, true, true) == AimPick::Locked);
    CHECK(pw::PickAim(pw::Aim::Place, true, true, true) == AimPick::Locked);
    CHECK(pw::PickAim(pw::Aim::Target, false, true, true) == AimPick::Sought);
    CHECK(pw::PickAim(pw::Aim::Place, false, true, true) == AimPick::Sought);  // a place power aimed near an enemy: the enemy
    // No enemy: a place power's spot; a target power has nothing.
    CHECK(pw::PickAim(pw::Aim::Place, false, false, true) == AimPick::Place);
    CHECK(pw::PickAim(pw::Aim::Target, false, false, true) == AimPick::None);
    CHECK(pw::PickAim(pw::Aim::Place, false, false, false) == AimPick::None);
    CHECK(pw::PickAim(pw::Aim::None, true, true, true) == AimPick::None);  // a self-cast power aims at nothing
    CHECK(std::string(pw::Name(AimPick::Sought)) == "the sought enemy");

    // The order: within 25 degrees and range, in sight or not, the smallest angle first, a near tie to the nearer.
    std::vector<C> const field{C{1, 12.0f, 10.0f, false}, C{2, 4.0f, 20.0f, false}, C{3, 30.0f, 5.0f, true}, C{4, 2.0f, 40.0f, false},
        C{5, 4.5f, 5.0f, true}};
    std::vector<pw::LockCandidate> const cands(field.begin(), field.end());
    std::vector<std::uint64_t> order = pw::SeekOrder(cands, 0, 25.0f, 35.0f, false);
    CHECK(order.size() == 3 && order[0] == 5 && order[1] == 2 && order[2] == 1);  // 5 (7.5) before 2 (16) and 1 (18): 0.6 a metre; 3 too far off, 4 out of range
    // The gaze counts with gazeToo: the smaller of the two angles.
    std::vector<pw::LockCandidate> const gazed{C{6, 40.0f, 10.0f, false, 3.0f}, C{7, 10.0f, 10.0f, false, 30.0f}};
    order = pw::SeekOrder(gazed, 0, 25.0f, 35.0f, true);
    CHECK(order.size() == 2 && order[0] == 6 && order[1] == 7);
    CHECK(pw::SeekOrder(gazed, 0, 25.0f, 35.0f, false).size() == 1);
    // The one shown stays first while no other beats it by 4 degrees, and within 25 + 5 degrees...
    std::vector<pw::LockCandidate> const between{C{8, 10.0f, 10.0f, false}, C{9, 7.0f, 10.0f, false}};
    order = pw::SeekOrder(between, 8, 25.0f, 35.0f, false);
    CHECK(order.size() == 2 && order[0] == 8 && order[1] == 9);
    // ...a clear winner takes over...
    std::vector<pw::LockCandidate> const winner{C{8, 10.0f, 10.0f, false}, C{9, 5.0f, 10.0f, false}};
    CHECK(pw::SeekOrder(winner, 8, 25.0f, 35.0f, false).front() == 9);
    // ...and it's kept just past seekDeg (28 degrees), not past the margin (31), nor out of range.
    CHECK(pw::SeekOrder({C{8, 28.0f, 10.0f, false}}, 8, 25.0f, 35.0f, false) == std::vector<std::uint64_t>{8});
    CHECK(pw::SeekOrder({C{8, 31.0f, 10.0f, false}}, 8, 25.0f, 35.0f, false).empty());
    CHECK(pw::SeekOrder({C{8, 5.0f, 40.0f, false}}, 8, 25.0f, 35.0f, false).empty());
    // Nothing within the cone: empty.
    CHECK(pw::SeekOrder({C{3, 30.0f, 5.0f, true}}, 0, 25.0f, 35.0f, false).empty());
}

// The gun's target first (the owner, 2026-11-25: "firing at a nearby enemy but the biotic aim is still at the far away one"):
// pointed at by the left hand, else the one the gun aims at, else the automatic resolver, which now weighs nearness 1 degree a
// metre; and the seek puts the gun's target first.
struct G : C {
    G(std::uint64_t i, float hand, float metres, bool inSight, float gaze, float gun) : C(i, hand, metres, inSight, gaze) { gunDeg = gun; }
};
void TestGunFirst() {
    pw::LockSettings const s;  // gunDeg 5
    // Shooting the near one (8 m, 2 degrees off the barrel) while the gaze rests on a far one (30 m, 1 degree): the near one.
    {
        pw::LockState state;
        CHECK(pw::UpdateLock(state, {G{1, 20.0f, 30.0f, true, 1.0f, 25.0f}, G{2, 28.0f, 8.0f, true, 15.0f, 2.0f}}, 0.0, s) == 2);
        CHECK(state.gun && !state.automatic);
    }
    // No gun: the automatic resolver, the near one first now (hand 24 + gaze 10 + 8 m = 42 against 20 + 2 + 30 m = 52; with
    // 0.1 a metre the far one won, 25 against 34.8).
    {
        pw::LockState state;
        CHECK(pw::UpdateLock(state, {C{1, 20.0f, 30.0f, true, 2.0f}, C{2, 24.0f, 8.0f, true, 10.0f}}, 0.0, s) == 2 && state.automatic);
    }
    // The left hand pointed at one beats the gun's.
    {
        pw::LockState state;
        CHECK(pw::UpdateLock(state, {G{1, 3.0f, 30.0f, true, 20.0f, 25.0f}, G{2, 28.0f, 8.0f, true, 15.0f, 2.0f}}, 0.0, s) == 1);
        CHECK(!state.gun && !state.automatic);
    }
    // Kept while the gun stays within 5 + 3 degrees; the gun on another (off this one past 8): that one.
    {
        pw::LockState state;
        CHECK(pw::UpdateLock(state, {G{2, 28.0f, 8.0f, true, 15.0f, 2.0f}, G{3, 20.0f, 10.0f, true, 12.0f, 20.0f}}, 0.0, s) == 2);
        CHECK(pw::UpdateLock(state, {G{2, 28.0f, 8.0f, true, 15.0f, 7.0f}, G{3, 20.0f, 10.0f, true, 12.0f, 20.0f}}, 0.1, s) == 2);
        CHECK(pw::UpdateLock(state, {G{2, 28.0f, 8.0f, true, 15.0f, 12.0f}, G{3, 20.0f, 10.0f, true, 12.0f, 1.0f}}, 0.2, s) == 3);
        CHECK(state.gun && state.since == 0.2);
    }
    // The gun lowered to cast (no gun in hand): kept 1 s, then the automatic resolver's pick.
    {
        pw::LockState state;
        CHECK(pw::UpdateLock(state, {G{2, 28.0f, 8.0f, true, 15.0f, 2.0f}, C{4, 10.0f, 20.0f, true, 3.0f}}, 0.0, s) == 2);
        CHECK(pw::UpdateLock(state, {C{2, 28.0f, 8.0f, true, 15.0f}, C{4, 10.0f, 20.0f, true, 3.0f}}, 0.9, s) == 2);
        std::uint64_t const after = pw::UpdateLock(state, {C{2, 28.0f, 8.0f, true, 15.0f}, C{4, 10.0f, 20.0f, true, 3.0f}}, 1.1, s);
        CHECK(after != 0 && !state.gun && state.automatic);
    }
    // An automatic lock gives way to the gun's target; the gun's target then pointed at stays, now pointed.
    {
        pw::LockState state;
        CHECK(pw::UpdateLock(state, {C{1, 20.0f, 30.0f, true, 1.0f}}, 0.0, s) == 1 && state.automatic);
        CHECK(pw::UpdateLock(state, {C{1, 20.0f, 30.0f, true, 1.0f}, G{2, 28.0f, 8.0f, true, 15.0f, 2.0f}}, 0.1, s) == 2 && state.gun);
        CHECK(pw::UpdateLock(state, {C{1, 20.0f, 30.0f, true, 1.0f}, G{2, 4.0f, 8.0f, true, 15.0f, 2.0f}}, 0.2, s) == 2);
        CHECK(!state.gun && !state.automatic && state.since == 0.1);
    }
    // gunDeg 0: the gun counts for nothing.
    {
        pw::LockSettings off = s;
        off.gunDeg = 0.0f;
        pw::LockState state;
        CHECK(pw::UpdateLock(state, {G{1, 20.0f, 30.0f, true, 1.0f, 25.0f}, G{2, 40.0f, 8.0f, true, 35.0f, 2.0f}}, 0.0, off) == 1);
    }
    // The seek: the gun's target first, even off the hand's cone and behind cover, even before the one the marker showed.
    {
        std::vector<pw::LockCandidate> const cands{C{1, 3.0f, 20.0f, false}, G{2, 40.0f, 6.0f, false, 40.0f, 2.0f}};
        std::vector<std::uint64_t> order = pw::SeekOrder(cands, 1, 25.0f, 35.0f, false, 5.0f);
        CHECK(order.size() == 2 && order[0] == 2 && order[1] == 1);
        CHECK(pw::SeekOrder(cands, 1, 25.0f, 35.0f, false, 0.0f) == std::vector<std::uint64_t>{1});
        // Two the gun is near: the one nearest the barrel first; out of range never.
        std::vector<pw::LockCandidate> const two{G{3, 40.0f, 10.0f, false, 40.0f, 4.0f}, G{4, 40.0f, 12.0f, false, 40.0f, 1.0f},
            G{5, 40.0f, 50.0f, false, 40.0f, 0.5f}};
        CHECK((pw::SeekOrder(two, 0, 25.0f, 35.0f, false, 5.0f) == std::vector<std::uint64_t>{4, 3}));
    }
}

// The push: the hand along its own ray, fast and far enough over the last 0.12 s; once, until it slows; the cooldown.
void TestPush() {
    pw::LockSettings const s;  // 1.6 m/s over 0.10 m, cooldown 0.6 s
    XrVector3f const forward{0.0f, 0.0f, -1.0f};
    double const dt = 1.0 / 90.0;
    // A slow reach (0.5 m/s): never.
    {
        pw::Push p;
        bool fired = false;
        for (int i = 0; i < 90; ++i) {
            fired = pw::StepPush(p, i * dt, {0.0f, 0.0f, -0.5f * static_cast<float>(i * dt)}, forward, s) || fired;
        }
        CHECK(!fired);
    }
    // A push at 2.5 m/s: fires once (about 0.04 s in, at 0.10 m of travel), not again while it keeps going.
    {
        pw::Push p;
        int fires = 0;
        int firstAt = -1;
        for (int i = 0; i < 20; ++i) {
            if (pw::StepPush(p, i * dt, {0.0f, 0.0f, -2.5f * static_cast<float>(i * dt)}, forward, s)) {
                ++fires;
                firstAt = firstAt < 0 ? i : firstAt;
            }
        }
        CHECK(fires == 1);
        CHECK(firstAt >= 3 && firstAt <= 6);
        // The hand stops (re-arms), then pushes again before the cooldown: nothing; after it: fires.
        float z = -2.5f * static_cast<float>(19 * dt);
        int i = 20;
        for (; i < 40; ++i) {
            CHECK(!pw::StepPush(p, i * dt, {0.0f, 0.0f, z}, forward, s));
        }
        CHECK(p.armed);
        double const start = i * dt;
        CHECK(start - p.lastFire < s.cooldownS);
        bool early = false;
        for (int k = 0; k < 12; ++k, ++i) {
            z -= 2.5f * static_cast<float>(dt);
            early = early || (i * dt - p.lastFire < s.cooldownS && pw::StepPush(p, i * dt, {0.0f, 0.0f, z}, forward, s));
        }
        CHECK(!early);
        // Wait out the cooldown, still, then push.
        for (; i * dt - p.lastFire < s.cooldownS + 0.1; ++i) {
            pw::StepPush(p, i * dt, {0.0f, 0.0f, z}, forward, s);
        }
        bool again = false;
        for (int k = 0; k < 20; ++k, ++i) {
            z -= 2.5f * static_cast<float>(dt);
            again = pw::StepPush(p, i * dt, {0.0f, 0.0f, z}, forward, s) || again;
        }
        CHECK(again);
    }
    // Fast but sideways, or pulled back toward the body: never.
    {
        pw::Push side;
        pw::Push back;
        bool fired = false;
        for (int i = 0; i < 30; ++i) {
            float const d = 2.5f * static_cast<float>(i * dt);
            fired = pw::StepPush(side, i * dt, {d, 0.0f, 0.0f}, forward, s) || fired;
            fired = pw::StepPush(back, i * dt, {0.0f, 0.0f, d}, forward, s) || fired;
        }
        CHECK(!fired);
    }
    // From the chest (the owner's QA, 2026-11-07): the push is fast from its first 10 cm, but the arm is only "raised" once the
    // hand is 20 cm ahead of the eyes; held, not spent, it casts the moment the arm is out. One that stops short is a miss.
    {
        pw::Push p;
        bool fired = false;
        double firedAt = -1.0;
        for (int i = 0; i < 30 && !fired; ++i) {
            float const z = -2.0f * static_cast<float>(i * dt);  // 2 m/s straight ahead from the chest (0 m)
            bool const raised = -z >= s.reachM;
            if (pw::StepPush(p, i * dt, {0.0f, 0.0f, z}, forward, s, raised)) {
                fired = true;
                firedAt = i * dt;
            }
        }
        CHECK(fired && firedAt >= s.reachM / 2.0 - 1e-6);  // cast once the hand passed 20 cm, not at the first 10
        pw::Push shortPush;
        bool firedShort = false;
        for (int i = 0; i < 40; ++i) {
            double const t = i * dt;
            float const z = t < 0.08 ? -2.0f * static_cast<float>(t) : -0.16f;  // 16 cm out at 2 m/s, then stops
            firedShort = pw::StepPush(shortPush, t, {0.0f, 0.0f, z}, forward, s, -z >= s.reachM) || firedShort;
        }
        CHECK(!firedShort && shortPush.heldMissed == 1 && !shortPush.held);
    }
    // Review core#1: qualified while tucked, then below full speed when the hand reaches casting range.
    {
        constexpr double times[]{0, .04, .08, .10, .14, .18, .22};
        constexpr float reaches[]{0, .08f, .16f, .18f, .21f, .23f, .235f};
        pw::Push p;
        unsigned fires = 0;
        for (int i = 0; i < 7; ++i) {
            bool const cast = pw::StepPush(p, times[i], {0, 0, -reaches[i]}, forward, s, reaches[i] >= s.reachM);
            CHECK(cast == (i == 4));
            if (cast) ++fires;
            if (i == 2) CHECK(p.held);
        }
        CHECK(fires == 1 && !p.held && p.heldMissed == 0);
        // The existing miss threshold wins even if canFire becomes true on that same sample.
        p = {};
        for (int i = 0; i < 3; ++i) pw::StepPush(p, times[i], {0, 0, -reaches[i]}, forward, s, false);
        CHECK(!pw::StepPush(p, .14, {0, 0, -.16f}, forward, s, false));
        CHECK(!pw::StepPush(p, .18, {0, 0, -.16f}, forward, s, true));
        CHECK(!p.held && p.heldMissed == 1);
    }
    // The ray tilted down 45 degrees: a push along it counts.
    {
        pw::Push p;
        XrVector3f const down{0.0f, -0.70710678f, -0.70710678f};
        bool fired = false;
        for (int i = 0; i < 20; ++i) {
            float const d = 2.5f * static_cast<float>(i * dt);
            fired = pw::StepPush(p, i * dt, {0.0f, -d * 0.70710678f, -d * 0.70710678f}, down, s) || fired;
        }
        CHECK(fired);
    }
}

// The lock view's latest copy, as the host reads it: what was sent, inactive once an inactive one is.
void TestLockView() {
    pw::LockView v;
    v.active = 1;
    v.icon = 4;
    v.target = {1.0f, 1.5f, -8.0f};
    pw::PublishLock(v);
    pw::LockView const got = pw::LatestLock();
    CHECK(got.active == 1 && got.icon == 4 && Close(got.target.z, -8.0f) && got.size == sizeof(pw::LockView));
    pw::PublishLock(pw::LockView{});
    CHECK(pw::LatestLock().active == 0);
}

// Self-cast gestures (research/55 section 10): the chest and the raise held, the gun slapped (or held); once per stay.
void TestSelfCast() {
    CHECK(pw::SelfGestureFor("KF_Barrier") == pw::SelfGesture::Chest && pw::SelfGestureFor("AR_ShieldBoost") == pw::SelfGesture::Chest);
    CHECK(pw::SelfGestureFor("SW_Critical") == pw::SelfGesture::Gun && pw::SelfGestureFor("LW_Marksman") == pw::SelfGesture::Gun);
    CHECK(pw::SelfGestureFor("TC_TakeDown") == pw::SelfGesture::Raise);
    CHECK(pw::SelfGestureFor("TK_Throw") == pw::SelfGesture::None && pw::SelfGestureFor(nullptr) == pw::SelfGesture::None);
    pw::SelfCastSettings const s;
    pw::SelfCastInput in;
    in.tracked = true;
    in.open = true;
    in.head.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    in.head.position = {0.0f, 1.7f, 0.0f};
    // The chest: in, held 0.35 s, cast once; out and back in, again.
    pw::SelfCastState st;
    in.hand = {0.0f, 1.42f, -0.14f};
    in.time = 0.0;
    pw::SelfCastStep a = pw::StepSelfCast(st, pw::SelfGesture::Chest, in, s);
    CHECK(a.entered && !a.cast && a.progress == 0.0f);
    in.time = 0.2;
    CHECK(!pw::StepSelfCast(st, pw::SelfGesture::Chest, in, s).cast);
    in.time = 0.36;
    CHECK(pw::StepSelfCast(st, pw::SelfGesture::Chest, in, s).cast);
    in.time = 1.0;
    CHECK(!pw::StepSelfCast(st, pw::SelfGesture::Chest, in, s).cast);  // spent until it leaves
    in.hand = {0.0f, 1.0f, -0.4f};
    in.time = 1.1;
    CHECK(!pw::StepSelfCast(st, pw::SelfGesture::Chest, in, s).cast);
    in.hand = {0.05f, 1.45f, -0.12f};
    in.time = 1.2;
    pw::StepSelfCast(st, pw::SelfGesture::Chest, in, s);
    in.time = 1.6;
    CHECK(pw::StepSelfCast(st, pw::SelfGesture::Chest, in, s).cast);
    // A closed hand (the grip or the trigger) never casts.
    pw::SelfCastState closed;
    in.open = false;
    in.time = 2.0;
    pw::StepSelfCast(closed, pw::SelfGesture::Chest, in, s);
    in.time = 3.0;
    CHECK(!pw::StepSelfCast(closed, pw::SelfGesture::Chest, in, s).cast);
    in.open = true;
    // The raise: above the eyes, held.
    pw::SelfCastState raise;
    in.hand = {0.1f, 1.85f, -0.1f};
    in.time = 4.0;
    pw::StepSelfCast(raise, pw::SelfGesture::Raise, in, s);
    in.time = 4.4;
    CHECK(pw::StepSelfCast(raise, pw::SelfGesture::Raise, in, s).cast);
    // The drawn gun's top capsule, 4 cm above the bore; a slap at 1 m/s casts on entry.
    pw::SelfCastState gun;
    in.gunValid = true;
    in.gun.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    in.gun.position = {0.2f, 1.3f, -0.3f};
    in.gunZone = pw::GunZone({0.2f, 1.3f, -0.3f}, {0.2f, 1.3f, -0.75f}, {0.0f, 1.0f, 0.0f});
    in.hand = {0.2f, 1.60f, -0.35f};
    in.time = 5.0;
    CHECK(!pw::StepSelfCast(gun, pw::SelfGesture::Gun, in, s).cast);
    in.hand = {0.2f, 1.50f, -0.35f};
    in.time = 5.1;
    CHECK(!pw::StepSelfCast(gun, pw::SelfGesture::Gun, in, s).cast);
    in.hand = {0.2f, 1.40f, -0.35f};
    in.time = 5.2;
    CHECK(pw::StepSelfCast(gun, pw::SelfGesture::Gun, in, s).cast);
    // ...a slow touch only after the dwell; and no gun, no cast.
    pw::SelfCastState slow;
    in.hand = {0.2f, 1.47f, -0.35f};
    in.time = 6.0;
    pw::StepSelfCast(slow, pw::SelfGesture::Gun, in, s);
    in.hand = {0.2f, 1.42f, -0.35f};
    in.time = 6.1;
    CHECK(!pw::StepSelfCast(slow, pw::SelfGesture::Gun, in, s).cast);
    in.time = 6.5;
    CHECK(pw::StepSelfCast(slow, pw::SelfGesture::Gun, in, s).cast);
    pw::SelfCastState none;
    in.gunValid = false;
    in.time = 7.0;
    pw::StepSelfCast(none, pw::SelfGesture::Gun, in, s);
    in.time = 8.0;
    CHECK(!pw::StepSelfCast(none, pw::SelfGesture::Gun, in, s).cast);
}

void TestSelfConfirmation() {
    CHECK(pw::RefusalFor(pw::SelfGesture::Gun, false, true, false, 0.4f) == pw::SelfRefusal::DrawWeapon);
    CHECK(pw::RefusalFor(pw::SelfGesture::Gun, true, false, false, 0.4f) == pw::SelfRefusal::WrongWeapon);  // Overkill on a pistol
    CHECK(pw::RefusalFor(pw::SelfGesture::Gun, true, true, false, 0.4f) == pw::SelfRefusal::CoolingDown);
    CHECK(pw::RefusalFor(pw::SelfGesture::Chest, false, false, false, 0.0f) == pw::SelfRefusal::Unavailable);  // the gun isn't its
    CHECK(pw::RefusalFor(pw::SelfGesture::Raise, false, true, true, 0.0f) == pw::SelfRefusal::None);
    pw::SelfCastSettings const settings;
    pw::SelfCastInput in;
    in.tracked = true;
    in.open = true;
    in.gunValid = true;
    in.gunZone = pw::GunZone({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, -0.65f}, {0.0f, 1.0f, 0.0f});
    auto const zone = in.gunZone;
    CHECK(Close(zone.start.y, 1.04f) && Close(zone.end.z, -0.65f));
    CHECK(Close(pw::ClosestPoint(zone, {0.0f, 1.2f, -0.5f}).z, -0.5f));
    CHECK(Close(pw::ClosestPoint(zone, {0.0f, 1.2f, -0.9f}).z, -0.65f));
    CHECK(Close(pw::ClosestPoint({zone.start, zone.start, 0.1f}, {}).y, 1.04f));
    auto const rolled = pw::GunZone({1.0f, 0.0f, 0.0f}, {1.6f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    CHECK(Close(rolled.start.z, 0.04f) && Close(rolled.end.x, 1.6f));
    in.hand = {0.0f, 1.6f, -0.5f};
    CHECK(pw::LookFor(pw::SelfGesture::Gun, in, zone) == pw::SelfLook::Faint);
    in.hand.y = 1.22f;
    CHECK(pw::LookFor(pw::SelfGesture::Gun, in, zone) == pw::SelfLook::Near);
    in.hand.y = 1.10f;
    CHECK(pw::LookFor(pw::SelfGesture::Gun, in, zone) == pw::SelfLook::InRange);
    in.head.position = {0.0f, 1.7f, 0.0f};
    in.head.orientation.w = 1.0f;
    in.hand = {0.0f, 1.71f, -0.14f};
    CHECK(pw::LookFor(pw::SelfGesture::Chest, in, pw::ZoneFor(pw::SelfGesture::Chest, in)) == pw::SelfLook::Faint);
    in.hand.y = 1.77f;
    CHECK(pw::LookFor(pw::SelfGesture::Raise, in, pw::ZoneFor(pw::SelfGesture::Raise, in)) == pw::SelfLook::Near);
    in.hand.y = 1.80f;
    CHECK(pw::LookFor(pw::SelfGesture::Raise, in, pw::ZoneFor(pw::SelfGesture::Raise, in)) == pw::SelfLook::InRange);
    in.hand = {0.0f, 1.10f, -0.5f};
    // Contact at the rifle's forward end works, far beyond the old controller sphere.
    pw::SelfCastState state;
    auto step = pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    CHECK(step.entered && !step.cast);
    in.time = 0.175;
    step = pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    CHECK(Close(step.progress, 0.5f) && !step.cast);
    in.time = 0.36;
    step = pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    CHECK(step.cast && step.attempt.open && step.attempt.gunDrawn && Close(step.attempt.closestM, 0.06f));
    in.open = false;
    in.time = 0.4;
    CHECK(!pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings).cast);
    in.open = true;
    in.time = 1.0;
    step = pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    CHECK(!step.cast && Close(step.progress, 1.0f));
    in.hand.y = 1.8f;
    in.time = 1.1;
    CHECK(!pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings).missed); // already reported at cast
    // Closed foregrip contacts never cast; one missed attempt when the reach retreats.
    state = {};
    in.hand.y = 1.04f;
    in.open = false;
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.time = 2.0;
    CHECK(!pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings).cast);
    in.hand.y = 1.8f;
    auto const missed = pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    CHECK(missed.missed && !missed.attempt.open && missed.attempt.gunDrawn);
    CHECK(!pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings).missed);
    // Letting go of the foregrip in place (closed, then open, the hand still in the zone) never casts, however long it rests;
    // leaving the zone and coming back open does.
    state = {};
    in.hand = {0.0f, 1.04f, -0.5f};
    in.open = false;
    in.time = 5.0;
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.open = true;
    in.time = 5.1;
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.time = 6.0;
    step = pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    CHECK(!step.cast && Close(step.progress, 0.0f));
    in.hand.y = 1.4f;
    in.time = 6.1;
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.hand.y = 1.10f;
    in.time = 7.0;
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.time = 7.4;
    CHECK(pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings).cast);
    // Moving the target onto a stationary hand is a slow touch, not an instant slap.
    state = {};
    in.open = true;
    in.time = 2.4;
    in.hand = {0.0f, 1.20f, -0.5f};
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.gunZone.start.y += 0.10f;
    in.gunZone.end.y += 0.10f;
    in.time = 2.5;
    step = pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    CHECK(step.entered && !step.cast && Close(step.entrySpeedMS, 0.0f));
    in.gunZone = zone;
    // A near miss records its closest point even though it never enters the capsule.
    state = {};
    in.hand = {0.0f, 1.25f, -0.5f};
    in.time = 2.1;
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.hand.y = 1.20f;
    in.time = 2.2;
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.hand.y = 1.8f;
    in.time = 2.3;
    CHECK(Close(pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings).attempt.closestM, 0.16f));
    // A holstered reach can request a refusal, never a cast or an orange gun target.
    state = {};
    in.open = true;
    in.gunValid = false;
    in.gunProbe = true;
    in.gun.orientation.w = 1.0f;
    // A slow or resting hand there (the omni-tool's wrist tap, hands held together) says nothing...
    in.hand = {0.0f, 0.04f, -0.2f};
    in.time = 3.0;
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.time = 3.4;
    step = pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    CHECK(!step.weaponMissing && !step.cast && !step.entered && Close(step.progress, 0.0f));
    // ...a slap is told to draw the weapon.
    state = {};
    in.hand = {0.0f, 0.34f, -0.2f};
    in.time = 3.5;
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.hand = {0.0f, 0.04f, -0.2f};
    in.time = 3.6;
    step = pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    CHECK(step.weaponMissing && !step.cast && !step.attempt.gunDrawn);
    CHECK(pw::LookFor(pw::SelfGesture::Gun, in, pw::ZoneFor(pw::SelfGesture::Gun, in)) == pw::SelfLook::Hidden);
    // Tracking loss cancels dwell and reports a miss once.
    state = {};
    in.gunValid = true;
    in.hand = {0.0f, 1.10f, -0.5f};
    pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings);
    in.tracked = false;
    CHECK(pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings).missed);
    CHECK(!pw::StepSelfCast(state, pw::SelfGesture::Gun, in, settings).missed);
    // Both outcomes last one second; the second beat fires exactly once and never late after a pause.
    for (auto kind : {pw::Confirmation::Success, pw::Confirmation::Refused}) {
        pw::ConfirmationState confirmation;
        pw::BeginConfirmation(confirmation, kind, 10.0);
        CHECK(pw::StepConfirmation(confirmation, 10.0).visible);
        CHECK(!pw::StepConfirmation(confirmation, 10.1).beat);
        auto const beat = pw::StepConfirmation(confirmation, 10.23);
        CHECK(beat.beat && beat.seconds > 0.0f && beat.strength > 1.0f);
        CHECK(!pw::StepConfirmation(confirmation, 10.3).beat);
        CHECK(!pw::StepConfirmation(confirmation, 11.0).visible);
        pw::BeginConfirmation(confirmation, kind, 20.0);
        CHECK(!pw::StepConfirmation(confirmation, 22.0).beat);
    }
    pw::View view;
    view.self.look = pw::SelfLook::InRange;
    view.self.progress = 0.5f;
    pw::Publish(view);
    CHECK(Close(pw::Latest().self.progress, 0.5f));
    CHECK(pw::Latest(0).self.look == pw::SelfLook::Hidden);
}

// The gesture's target only for a power that would cast now (the user, 2026-11-09: Overkill's showed on every gun, cooling down
// or not): not ready, no target, no tick, no ring, and a resting hand says nothing; a slap or the full dwell is answered (the mod
// refuses it, saying why).
void TestSelfNotReady() {
    pw::SelfCastSettings const s;
    pw::SelfCastInput in;
    in.tracked = true;
    in.open = true;
    in.ready = false;
    in.head.orientation.w = 1.0f;
    in.head.position = {0.0f, 1.7f, 0.0f};
    in.gunValid = true;
    in.gunDrawn = true;
    in.gunZone = pw::GunZone({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, -0.65f}, {0.0f, 1.0f, 0.0f});
    in.hand = {0.0f, 1.6f, -0.5f};
    CHECK(pw::LookFor(pw::SelfGesture::Gun, in, in.gunZone) == pw::SelfLook::Hidden);  // ready, it's Faint (TestSelfConfirmation)
    in.hand.y = 1.10f;
    CHECK(pw::LookFor(pw::SelfGesture::Gun, in, in.gunZone) == pw::SelfLook::Hidden);  // even in range
    // A hand resting on the gun: no tick, no ring, never a cast however long.
    pw::SelfCastState rest;
    in.time = 1.0;
    pw::SelfCastStep step = pw::StepSelfCast(rest, pw::SelfGesture::Gun, in, s);
    CHECK(!step.entered && !step.cast && Close(step.progress, 0.0f));
    in.time = 3.0;
    step = pw::StepSelfCast(rest, pw::SelfGesture::Gun, in, s);
    CHECK(!step.cast && Close(step.progress, 0.0f));
    // A slap (3 m/s into the capsule) is answered.
    pw::SelfCastState slap;
    in.hand.y = 1.40f;
    in.time = 4.0;
    pw::StepSelfCast(slap, pw::SelfGesture::Gun, in, s);
    in.hand.y = 1.10f;
    in.time = 4.1;
    step = pw::StepSelfCast(slap, pw::SelfGesture::Gun, in, s);
    CHECK(step.cast && !step.entered);
    // The chest: no target or ring while the hand rests there; the full dwell is answered.
    pw::SelfCastState chest;
    in.hand = {0.0f, 1.42f, -0.14f};
    in.time = 5.0;
    step = pw::StepSelfCast(chest, pw::SelfGesture::Chest, in, s);
    CHECK(!step.entered && Close(step.progress, 0.0f));
    CHECK(pw::LookFor(pw::SelfGesture::Chest, in, pw::ZoneFor(pw::SelfGesture::Chest, in)) == pw::SelfLook::Hidden);
    in.time = 5.2;
    step = pw::StepSelfCast(chest, pw::SelfGesture::Chest, in, s);
    CHECK(!step.cast && Close(step.progress, 0.0f));
    in.time = 5.36;
    CHECK(pw::StepSelfCast(chest, pw::SelfGesture::Chest, in, s).cast);
    // Ready again (the cooldown ran out): the target is back.
    in.ready = true;
    CHECK(pw::LookFor(pw::SelfGesture::Chest, in, pw::ZoneFor(pw::SelfGesture::Chest, in)) == pw::SelfLook::InRange);
}

// The left hand holding the gun (the support grip): no target on it (the user, 2026-11-09: "only show it when my left hand isn't
// holding the weapon"); let go in the capsule, still none until the hand leaves; then back.
void TestSelfHolding() {
    pw::SelfCastSettings const s;
    pw::SelfCastInput in;
    in.tracked = true;
    in.gunValid = true;
    in.gunDrawn = true;
    in.gunZone = pw::GunZone({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, -0.65f}, {0.0f, 1.0f, 0.0f});
    in.holding = true;
    in.open = false;
    in.hand = {0.0f, 0.90f, -0.5f};  // under the barrel, the foregrip's place (0.14 m from the capsule's axis)
    CHECK(pw::LookFor(pw::SelfGesture::Gun, in, in.gunZone) == pw::SelfLook::Hidden);
    in.hand = {0.0f, 1.10f, -0.5f};  // in the capsule
    pw::SelfCastState st;
    in.time = 1.0;
    pw::StepSelfCast(st, pw::SelfGesture::Gun, in, s);
    CHECK(pw::LookAfterStep(pw::SelfGesture::Gun, in, in.gunZone, st) == pw::SelfLook::Hidden);
    // Let go there: open, but it closed in this stay, so nothing invites it (and it can't cast).
    in.holding = false;
    in.open = true;
    in.time = 1.1;
    CHECK(!pw::StepSelfCast(st, pw::SelfGesture::Gun, in, s).cast);
    CHECK(pw::LookAfterStep(pw::SelfGesture::Gun, in, in.gunZone, st) == pw::SelfLook::Hidden);
    CHECK(pw::LookFor(pw::SelfGesture::Gun, in, in.gunZone) == pw::SelfLook::InRange);  // the stateless look alone would show it
    // The hand leaves: the faint target is back; it comes back in: in range.
    in.hand.y = 1.6f;
    in.time = 1.2;
    pw::StepSelfCast(st, pw::SelfGesture::Gun, in, s);
    CHECK(pw::LookAfterStep(pw::SelfGesture::Gun, in, in.gunZone, st) == pw::SelfLook::Faint);
    in.hand.y = 1.10f;
    in.time = 2.0;
    pw::StepSelfCast(st, pw::SelfGesture::Gun, in, s);
    CHECK(pw::LookAfterStep(pw::SelfGesture::Gun, in, in.gunZone, st) == pw::SelfLook::InRange);
    // Let go under the barrel (outside the capsule): near, as any open hand there.
    in.hand = {0.0f, 0.90f, -0.5f};
    in.time = 3.0;
    pw::StepSelfCast(st, pw::SelfGesture::Gun, in, s);
    CHECK(pw::LookAfterStep(pw::SelfGesture::Gun, in, in.gunZone, st) == pw::SelfLook::Near);
}

// No power, the wheel's last tile, and the gun powers' own guns (research/55 section 10).
void TestNoPowerAndGuns() {
    CHECK(pw::IsNoPower("None") && !pw::IsNoPower("TK_Throw") && !pw::IsNoPower(nullptr));
    CHECK(pw::FindPower("None") == nullptr);  // never a power the lock or the gestures act on
    CHECK(pw::NoPower().icon == pw::kNoPowerIcon && pw::NoPower().aim == pw::Aim::None);
    // The game's own icon carries ours behind it (the host draws ours while the game's frame is missing or empty).
    static_assert(pw::kNoPowerIcon < pw::kGameIconStride);
    CHECK(!pw::IsGameIcon(pw::kNoPowerIcon) && pw::GameIconOurs(pw::kNoPowerIcon) == pw::kNoPowerIcon && pw::GameIconFrame(5) == -1);
    CHECK(pw::IsGameIcon(pw::GameIcon(0, 0)) && pw::GameIconFrame(pw::GameIcon(0, 0)) == 0 && pw::GameIconOurs(pw::GameIcon(0, 0)) == 0);
    CHECK(pw::GameIconFrame(pw::GameIcon(73, 19)) == 73 && pw::GameIconOurs(pw::GameIcon(73, 19)) == 19);
    CHECK(pw::GameIconOurs(pw::GameIcon(42, 250)) == 0);  // not one of ours: the generic one
    CHECK(pw::SelfGestureFor(pw::NoPower().label) == pw::SelfGesture::None);
    CHECK(pw::RequiredWeapon("LW_Marksman") == 0 && pw::RequiredWeapon("BW_CarnageSetup") == 1);
    CHECK(pw::RequiredWeapon("AW_Suppression") == 2 && pw::RequiredWeapon("SW_Critical") == 3);
    CHECK(pw::RequiredWeapon("KF_Barrier") == -1 && pw::RequiredWeapon(nullptr) == -1);
    CHECK(std::string(pw::WeaponName(2)) == "the assault rifle" && std::string(pw::WeaponName(-1)) == "a weapon");
    // Every power slapped onto the gun names its gun.
    for (char const* label : {"LW_Marksman", "AW_Suppression", "BW_CarnageSetup", "SW_Critical"}) {
        CHECK(pw::SelfGestureFor(label) == pw::SelfGesture::Gun && pw::RequiredWeapon(label) >= 0);
    }
    // The most a class has (a Sentinel's ten with a bonus power) and No power fit the View, around the ring without overlap.
    CHECK(pw::kMaxEntries >= 11);
    std::vector<float> const angles = pw::Angles(11);
    CHECK(angles.size() == 11);
    for (std::size_t i = 1; i < angles.size(); ++i) {
        CHECK(std::abs(pw::AngleDiff(angles[i - 1], angles[i])) >= 30.0f);
    }
}

// ME2's EBioPowerType (lane BETA6): PARTY (3: First Aid, the ammo powers) is cast on yourself, the rest at a target or a place;
// the table's party powers agree.
void TestLe2PowerType() {
    CHECK(pw::Le2AimOfPowerType(pw::kLe2PowerTypeParty) == pw::Aim::None);
    for (std::uint8_t type : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{4}, std::uint8_t{5}}) {
        CHECK(pw::Le2AimOfPowerType(type) == pw::Aim::Place);
    }
    for (char const* label : {"IncendiaryAmmo", "CryoAmmo", "WarpAmmo"}) {  // PowerType 3 in the game's roster (Lazarus, 2026-11-27)
        auto const* p = pw::FindLe2Power(label);
        CHECK(p != nullptr && p->aim == pw::Le2AimOfPowerType(pw::kLe2PowerTypeParty));
    }
    // The owner's ME2 session, 2026-12-02: Shredder Ammo (ME2's AntiOrganicAmmo) and First Aid coached the push. The ammo is
    // slapped onto the gun, First Aid held to the chest with the trigger; only what aims is pushed.
    auto const* shredder = pw::FindLe2Power("AntiOrganicAmmo");
    CHECK(shredder != nullptr && std::string(shredder->name) == "Shredder Ammo" && shredder->aim == pw::Aim::None);
    CHECK(pw::SelfGestureByRule("AntiOrganicAmmo", true) == pw::SelfGesture::Gun);
    auto const* aid = pw::FindLe2Power("FirstAid");
    CHECK(aid != nullptr && aid->aim == pw::Aim::None && pw::SelfGestureByRule(aid->label, true) == pw::SelfGesture::ChestPress);
    CHECK(pw::CoachFor(aid->aim, pw::SelfGestureByRule(aid->label, true)) == pw::Coach::ChestPress);
    // The rule for what the table doesn't name: any ammo the gun, a party power the chest, an aimed power nothing (pushed).
    CHECK(pw::SelfGestureByRule("InfernoAmmo", true) == pw::SelfGesture::Gun);
    CHECK(pw::SelfGestureByRule("SomeDlcBuff", true) == pw::SelfGesture::Chest);
    CHECK(pw::SelfGestureByRule("Shockwave", false) == pw::SelfGesture::None && pw::SelfGestureByRule(nullptr, false) == pw::SelfGesture::None);
    CHECK(pw::SelfGestureByRule("Ammo", true) == pw::SelfGesture::Chest);  // the word alone isn't an ammo power's name
    CHECK(pw::SelfGestureByRule("KF_Barrier", false) == pw::SelfGesture::Chest);  // the table wins
}

// First Aid's chest press (the owner, 2026-12-02: "hold it to our chest and then click like the trigger or grip button"): the hand
// in the chest's zone, then the trigger's press casts at once, each press its own; a press off the chest is answered, never cast;
// the grip closes the hand (never casts), the trigger doesn't.
void TestChestPress() {
    pw::SelfCastSettings const s;
    pw::SelfCastInput in;
    in.tracked = true;
    in.open = true;
    in.head.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    in.head.position = {0.0f, 1.7f, 0.0f};
    pw::SelfCastState st;
    in.hand = {0.0f, 1.42f, -0.14f};  // on the chest
    in.time = 0.0;
    pw::SelfCastStep step = pw::StepSelfCast(st, pw::SelfGesture::ChestPress, in, s);
    CHECK(step.entered && !step.cast && step.progress == 0.0f);
    in.time = 1.0;  // held a second: no dwell cast
    CHECK(!pw::StepSelfCast(st, pw::SelfGesture::ChestPress, in, s).cast);
    CHECK(pw::LookFor(pw::SelfGesture::ChestPress, in, pw::ZoneFor(pw::SelfGesture::ChestPress, in)) == pw::SelfLook::InRange);
    in.pressed = true;
    in.time = 1.1;
    step = pw::StepSelfCast(st, pw::SelfGesture::ChestPress, in, s);
    CHECK(step.cast && !step.pressedAway && step.progress == 1.0f);
    in.pressed = false;
    in.time = 1.2;
    CHECK(!pw::StepSelfCast(st, pw::SelfGesture::ChestPress, in, s).cast);
    in.pressed = true;  // another press in the same stay: its own cast (cooling down, the caller refuses it)
    in.time = 1.3;
    CHECK(pw::StepSelfCast(st, pw::SelfGesture::ChestPress, in, s).cast);
    // Not ready: no tick on the way in, but the press is still answered.
    pw::SelfCastState cooling;
    in.ready = false;
    in.pressed = false;
    in.time = 2.0;
    CHECK(!pw::StepSelfCast(cooling, pw::SelfGesture::ChestPress, in, s).entered);
    in.pressed = true;
    in.time = 2.1;
    CHECK(pw::StepSelfCast(cooling, pw::SelfGesture::ChestPress, in, s).cast);
    in.ready = true;
    // A press off the chest: answered (pressedAway), not cast.
    pw::SelfCastState away;
    in.hand = {0.25f, 1.1f, -0.45f};
    in.time = 3.0;
    step = pw::StepSelfCast(away, pw::SelfGesture::ChestPress, in, s);
    CHECK(!step.cast && step.pressedAway);
    // A press as the hand arrives counts (the zone is entered before the press is read).
    in.hand = {0.0f, 1.42f, -0.14f};
    in.time = 3.1;
    CHECK(pw::StepSelfCast(away, pw::SelfGesture::ChestPress, in, s).cast);
    // The grip in the zone closes the hand: no cast until it leaves and comes back.
    pw::SelfCastState gripped;
    in.pressed = false;
    in.open = false;
    in.time = 4.0;
    pw::StepSelfCast(gripped, pw::SelfGesture::ChestPress, in, s);
    in.open = true;
    in.pressed = true;
    in.time = 4.1;
    CHECK(!pw::StepSelfCast(gripped, pw::SelfGesture::ChestPress, in, s).cast);
    in.pressed = false;
    in.hand = {0.0f, 1.0f, -0.5f};
    in.time = 4.2;
    pw::StepSelfCast(gripped, pw::SelfGesture::ChestPress, in, s);
    in.hand = {0.0f, 1.42f, -0.14f};
    in.time = 4.3;
    pw::StepSelfCast(gripped, pw::SelfGesture::ChestPress, in, s);
    in.pressed = true;
    in.time = 4.4;
    CHECK(pw::StepSelfCast(gripped, pw::SelfGesture::ChestPress, in, s).cast);
    // An untracked hand never casts or answers.
    pw::SelfCastState lost;
    in.tracked = false;
    in.time = 5.0;
    step = pw::StepSelfCast(lost, pw::SelfGesture::ChestPress, in, s);
    CHECK(!step.cast && !step.pressedAway);
    // The chest's dwell gesture ignores a press (it's the chest press's only).
    pw::SelfCastState dwell;
    in.tracked = true;
    in.time = 6.0;
    CHECK(!pw::StepSelfCast(dwell, pw::SelfGesture::Chest, in, s).cast);
    CHECK(pw::CoachLines(pw::Coach::ChestPress).line1[0] != '\0' && std::string(pw::Name(pw::Coach::ChestPress)) != "none");
    CHECK(std::string(pw::Name(pw::SelfGesture::ChestPress)) != "none");
}

void TestXOwnership() {
    namespace fc = mevr::vr::foot_controls;
    // All LE1 EGameModes, plus unknown: only the on-foot VR hand wheel owns X. The open/closed state
    // and the physical-throw toggle do not decide ownership. Late grenadeButton=1 cannot undo it.
    for (int mode = -1; mode <= 13; ++mode) {
        for (bool wheel : {false, true}) {
            for (bool world : {false, true}) {
                for (bool grenade : {false, true}) {
                    bool const owned = fc::HandWheelOwnsX(mode, wheel, true, world, true);
                    CHECK(owned == (mode == 0 && wheel && world));
                    pad::Options options;
                    options.handPowerWheel = owned;
                    options.meleeButton = false;  // shipped default: exposed the overwrite in Throwables
                    options.grenadeButton = mode == 0 && world ? grenade : true;
                    options = pad::FromFlags(-1.0f, 0.1f, 0.2f, pad::ToFlags(options));  // mod -> host
                    CHECK(options.handPowerWheel == owned);
                    pad::Latches latches;
                    mevr::vr::controllers::State input;
                    input.left.primary = true;
                    bool const expectedX = !owned && options.grenadeButton;
                    for (std::uint64_t time : {10u, 90u, 1500u}) {  // first poll, tap, hold, wheel still closed
                        input.timeMs = time;
                        auto const mapped = pad::FromControllers(input, latches, options);
                        CHECK(((mapped.wButtons & XINPUT_GAMEPAD_X) != 0) == expectedX);
                    }
                    if (owned) {
                        // X configured as the legacy game's power-wheel/RB source must also stay reserved.
                        latches = {};
                        options.rightGripHolds = true;
                        options.rbSource = pad::RbSource::X;
                        auto const mapped = pad::FromControllers(input, latches, options);
                        CHECK((mapped.wButtons & (XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_RIGHT_SHOULDER)) == 0);
                        // A mode change or turning the feature off while X is down must wait for release.
                        options.handPowerWheel = false;
                        options.grenadeButton = true;
                        options.rbSource = pad::RbSource::None;
                        CHECK((pad::FromControllers(input, latches, options).wButtons & XINPUT_GAMEPAD_X) == 0);
                        input.left.primary = false;
                        pad::FromControllers(input, latches, options);
                        input.left.primary = true;
                        CHECK((pad::FromControllers(input, latches, options).wButtons & XINPUT_GAMEPAD_X) != 0);
                    }
                }
            }
        }
    }
    CHECK(!fc::HandWheelOwnsX(0, true, false, true, true));  // old host
    CHECK(!fc::HandWheelOwnsX(0, true, true, true, false));  // no pawn
    // A marker-free old default moves once; explicit subsequent choices survive. The shared reader handles
    // Win32 casing, comments and UTF-16/BOM decoding before this pure migration plan sees the file.
    auto file = mevr::ini::Parse("[THROWABLES]\ngrenadeBUTTON = 1 ; old\nhands = right\n");
    CHECK(fc::MigrateGrenades(file).button && fc::MigrateGrenades(file).hands);
    file["Throwables"]["grenadeButton"] = "0";
    file["Throwables"]["hands"] = "left";
    CHECK(!fc::MigrateGrenades(file).button);
    file["Throwables"]["powerWheelX"] = "1";
    file["Throwables"]["grenadeButton"] = "1";
    file["Throwables"]["hands"] = "right";
    CHECK(!fc::MigrateGrenades(file).button);
    file = mevr::ini::Parse("[Throwables]\ngrenadeButton=0\nhands=both\n");
    CHECK(!fc::MigrateGrenades(file).button);
    CHECK(!fc::MigrateGrenades({}).button);
    CHECK(std::string(pw::kControlsCoach).find("X: power wheel") != std::string::npos);
    CHECK(std::string(pw::kControlsCoach).find("either hand at your left chest") != std::string::npos);
    // The sequels have no physical grenade: their card names the wheel alone (ME2 Save 4's coach showed ME1's line).
    CHECK(std::string(pw::kControlsCoachSequel) == "X: power wheel.");
}

void TestRosterPages() {
    // Unchanged LE1/LE2 normal-size layout; overflow must expose every real
    // power exactly once while keeping No power and navigation in the view.
    for (int count : {0, 1, 10, 11, 12, 20, 21, 64, 128}) {
        auto const first = pw::PowerPage(count, 0);
        std::vector<int> visited(static_cast<std::size_t>(count));
        for (int page = 0; page < first.pages; ++page) {
            auto const p = pw::PowerPage(count, page);
            CHECK(p.index == page && p.pages == first.pages);
            CHECK(p.count + 1 + (p.more >= 0 ? 1 : 0) <= pw::kMaxEntries);
            CHECK(p.more == (count > 11 ? p.count + 1 : -1));
            for (int i = 0; i < p.count; ++i) ++visited[static_cast<std::size_t>(p.first + i)];
        }
        for (auto visits : visited) CHECK(visits == 1);
        CHECK(pw::PowerPage(count, first.pages).index == 0);
        CHECK(pw::PowerPage(count, -1).index == 0);
        if (count <= 11) CHECK(first.count == count && first.first == 0 && first.more == -1);
    }
    CHECK(pw::PowerPage(-1, 0).count == 0);

    // Each existing confirmation route pages without equip; a continued held
    // control cannot activate a power on the next page or cycle repeatedly.
    for (int control = 0; control < 4; ++control) {
        pw::Machine m;
        m.open = true;
        m.selected = 11;
        m.toggled = control != 0;
        m.buttonWas = control == 0;
        m.triggerArmed = m.gripArmed = true;
        pw::MachineInput in;
        in.allowed = true;
        in.time = 1;
        in.moreIndex = 11;
        in.trigger = control == 1 ? 1.0f : 0.0f;
        in.grip = control == 2 ? 1.0f : 0.0f;
        in.button = control == 3;
        auto const angles = pw::Angles(12);
        CHECK(pw::Step(m, in, angles, {}) == pw::Event::PageChanged);
        CHECK(m.open && m.toggled && m.selected == -1 && m.equipped == -1);
        m.selected = 0;  // pointing at an actual power after the page change
        in.time = 1.1;
        CHECK(pw::Step(m, in, angles, {}) == pw::Event::None && m.open);
        in.trigger = in.grip = 0;
        in.button = false;
        in.time = 1.2;
        CHECK(pw::Step(m, in, angles, {}) == pw::Event::None && m.open);
        in.trigger = 1;
        in.time = 1.3;
        CHECK(pw::Step(m, in, angles, {}) == pw::Event::Equipped && m.equipped == 0);
    }
    pw::Machine m;
    m.open = true;
    m.selected = 11;
    pw::MachineInput lost;
    lost.moreIndex = 11;
    CHECK(pw::Step(m, lost, pw::Angles(12), {}) == pw::Event::Cancelled);
}

int RunPowerWheelTests() {
    TestRosterPages();
    CHECK(pw::NativeLocationInRange(100, 100, 200));
    CHECK(pw::NativeLocationInRange(200, 100, 200));
    CHECK(!pw::NativeLocationInRange(99, 100, 200));
    CHECK(!pw::NativeLocationInRange(201, 100, 200));
    CHECK(!pw::NativeLocationInRange(100, 200, 100));
    CHECK(!pw::NativeLocationInRange(0, 0, 0));
    CHECK(!pw::NativeLocationInRange(std::numeric_limits<double>::infinity(), 0, 200));
    // Native values may change with weapon weight, resource pickups and class
    // transitions. Presentation must neither invent availability nor reset them.
    pw::NativePowerState native{1, true, 5, 10, false, std::nullopt};
    CHECK(pw::EvaluateNativePower(native).valid);
    CHECK(pw::EvaluateNativePower(native).enabled);
    CHECK(Close(pw::EvaluateNativePower(native).cooldown, 0.5f));
    native.total = 20;
    CHECK(Close(pw::EvaluateNativePower(native).cooldown, 0.25f));
    native.total = 0;
    CHECK(pw::EvaluateNativePower(native).cooldown == 1);
    native.remaining = -0.01f;
    CHECK(pw::EvaluateNativePower(native).cooldown == 0);
    native.grenade = true;
    CHECK(!pw::EvaluateNativePower(native).valid);
    native.grenades = -1;
    CHECK(!pw::EvaluateNativePower(native).valid);
    native.grenades = 0;
    CHECK(pw::EvaluateNativePower(native).valid && !pw::EvaluateNativePower(native).enabled);
    native.grenades = 2;
    CHECK(pw::EvaluateNativePower(native).enabled);
    native.enabled = false;
    CHECK(!pw::EvaluateNativePower(native).enabled);
    native.enabled = true;
    native.rank = 0;
    CHECK(!pw::EvaluateNativePower(native).learned && !pw::EvaluateNativePower(native).enabled);
    native.rank = std::numeric_limits<float>::quiet_NaN();
    CHECK(!pw::EvaluateNativePower(native).valid);
    native.rank = 1;
    native.remaining = std::numeric_limits<float>::infinity();
    CHECK(!pw::EvaluateNativePower(native).valid);
    CHECK(pw::NativeSelfGesture(true, false, true) == pw::SelfGesture::Gun);
    CHECK(pw::NativeSelfGesture(false, true, true) == pw::SelfGesture::Raise);
    CHECK(pw::NativeSelfGesture(false, false, true) == pw::SelfGesture::Chest);
    CHECK(pw::NativeSelfGesture(false, false, false) == pw::SelfGesture::None);
    CHECK(pw::NativeSelfGesture(false, false, true, true) == pw::SelfGesture::Gun);
    TestXOwnership();
    TestMachine();
    TestPlacement();
    TestSource();
    TestCoach();
    TestTableAndView();
    TestPad();
    TestPowerHold();
    TestPowerClickKept();
    TestCrouchClick();
    TestPowerWheelWatch();
    TestLock();
    TestAutoLock();
    TestEnemyFirst();
    TestGunFirst();
    TestPush();
    TestLockView();
    TestSelfCast();
    TestSelfConfirmation();
    TestSelfNotReady();
    TestNoPowerAndGuns();
    TestSelfHolding();
    TestLe2PowerType();
    TestChestPress();
    auto const* ammo = pw::FindLe2Power("DisruptorAmmo");
    CHECK(ammo != nullptr && ammo->aim == pw::Aim::None && pw::SelfGestureFor(ammo->label) == pw::SelfGesture::Gun);
    CHECK(pw::RequiredWeapon("DisruptorAmmo") == -1);
    auto const* adrenaline = pw::FindLe2Power("AdrenalineRush");
    CHECK(adrenaline != nullptr && adrenaline->aim == pw::Aim::None &&
        pw::SelfGestureFor(adrenaline->label) == pw::SelfGesture::Chest);
    auto const* overload = pw::FindLe2Power("Overload");
    CHECK(overload != nullptr && overload->aim == pw::Aim::Target && pw::SelfGestureFor(overload->label) == pw::SelfGesture::None);
    CHECK(pw::FindLe2Power("LW_Marksman") == nullptr);
    return gFailures;
}
