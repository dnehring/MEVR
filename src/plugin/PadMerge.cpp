// SPDX-License-Identifier: MIT
// The motion controllers as the game's pad with the mod's flags (plugin/PadMerge.hpp), for both Halcyon hosts: LE1's
// plugin/HalcyonBridge.cpp MergeMotionControllers moved here unchanged, its log lines word for word.

#include "plugin/PadMerge.hpp"

#include "core/Log.hpp"
#include "core/vr/Comfort.hpp"
#include "core/vr/ConversationWorld.hpp"

#include <Windows.h>

#include <atomic>
#include <format>
#include <mutex>
#include <optional>
#include <string>

namespace mevr::host::pad_merge {
namespace {

namespace gp = game::gamepad;

// The mod's two-handed grip input (HostServices::setSupportGrip), and the mapping's answer.
std::atomic<float> gSupportDistance{-1.0f};
std::atomic<float> gSupportAcquire{0.12f};
std::atomic<float> gSupportRelease{0.22f};
std::atomic<std::uint32_t> gSupportFlags{gp::kFlagLeftTrigger | gp::kFlagSupportAims};
std::atomic<std::uint64_t> gSupportInputMs{0};
std::atomic<bool> gSupportHeld{false};
// The body holsters: the mapping's right-grip report (gamepad::RightGripReport).
std::atomic<std::uint32_t> gRightGripReport{0};
std::atomic<bool> gLoggedRightGripFree{false};
std::atomic<bool> gLoggedRightGripHolds{false};
// The squad weapon menu (v11): the mapping's left-grip report (gamepad::LeftGripReport).
std::atomic<std::uint32_t> gLeftGripReport{0};

std::mutex gMutex;  // the latches and the log state below (XInput is polled from any thread)
gp::Latches gLatches;
bool gNativeWheelLogged = false;  // the mod holds the game's weapon wheel (v12)
bool gWheelPressALogged = false;
bool gConversationTriggersLogged = false;  // the renderer said the conversation mode's triggers are the interrupts' (ME2)
bool gPowerClickKeptLogged = false;  // the first right stick click kept from the game (Renderer::keepPowerClick)
bool gCrouchClickKeptLogged = false;  // the first left stick click kept from the game (Renderer::keepCrouchClick)
// Comfort (v17, game/comfort in the mod, research/31): whether the mod turns the player (logged when it changes), and
// walking toward the left hand: whether it's on, and the left controller's last usable flat yaw (+ left, radians).
bool gModTurnsLogged = false;
std::uint64_t gModTurnsLogMs = 0;  // the next change may be logged from then
bool gHandWalkLogged = false;
std::uint64_t gHandWalkLogMs = 0;
std::optional<double> gHandYaw;
// research/111: the last time either stick (the motion controllers' or a real pad's) was pushed past a fifth, so the head-turn
// stutter's check ([MEVR-DRAWNCAM], xr_session.cpp) can tell the stick's turns and walks from a camera that jumps by itself.
std::atomic<std::uint64_t> gStickActiveMs{0};

// The motion controllers' left stick turned so its forward is the left controller's yaw, laid flat (the mod's
// kFlagHandWalk: on foot, outside menus and wheels). The renderer's moveFollowsHead then turns the merged stick by its head
// look yaw (after this): HandWalkUnits takes that off first, so the two together turn it by the hand's yaw. The pointing
// preselect and the support grip read the controllers' poses, never this stick. gMutex held.
void WalkTowardHand(XINPUT_GAMEPAD& pad, vr::controllers::State const& controllers, bool on, Renderer const& renderer,
    std::uint64_t nowMs) {
    namespace cf = vr::comfort;
    if (on != gHandWalkLogged && nowMs >= gHandWalkLogMs) {  // at most every 2 s
        gHandWalkLogged = on;
        gHandWalkLogMs = nowMs + 2000;
        log::Info("halcyon bridge: the left stick walks toward {}", on
            ? "the left controller's pointing, laid flat (comfort: walk toward the left hand)"
            : "where the player looks again (Halcyon's moveFollowsHead)");
    }
    if (!on) {
        gHandYaw.reset();
        return;
    }
    if (controllers.left.aimValid) {
        XrQuaternionf const& q = controllers.left.aim.orientation;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        cf::Forward(q.x, q.y, q.z, q.w, x, y, z);
        if (std::optional<double> const yaw = cf::FlatYawLeft(x, y, z)) {
            gHandYaw = yaw;  // pointing (nearly) straight up or down keeps the last one
        }
    }
    if (!gHandYaw || (pad.sThumbLX == 0 && pad.sThumbLY == 0)) {
        return;
    }
    int const headLook = renderer.headLookYawUU != nullptr ? renderer.headLookYawUU() : 0;
    gp::RotateStick(pad.sThumbLX, pad.sThumbLY, cf::HandWalkUnits(*gHandYaw, headLook));
}

} // namespace

void SetSupportGrip(float distanceMeters, float acquireMeters, float releaseMeters, std::uint32_t flags) {
    gSupportDistance.store(distanceMeters, std::memory_order_relaxed);
    gSupportAcquire.store(acquireMeters, std::memory_order_relaxed);
    gSupportRelease.store(releaseMeters, std::memory_order_relaxed);
    gSupportFlags.store(flags, std::memory_order_relaxed);
    gSupportInputMs.store(GetTickCount64(), std::memory_order_release);
}

void ForgetSupportGrip() {
    gSupportInputMs.store(0, std::memory_order_release);
}

gp::Options Options(std::uint64_t nowMs) {
    std::uint64_t const at = gSupportInputMs.load(std::memory_order_acquire);
    if (at == 0 || (nowMs >= at && nowMs - at > kInputMaxAgeMs)) {
        return {};
    }
    return gp::FromFlags(gSupportDistance.load(std::memory_order_relaxed), gSupportAcquire.load(std::memory_order_relaxed),
        gSupportRelease.load(std::memory_order_relaxed), gSupportFlags.load(std::memory_order_relaxed));
}

std::uint32_t FreshFlags(std::uint64_t nowMs) {
    std::uint64_t const at = gSupportInputMs.load(std::memory_order_acquire);
    bool const fresh = at != 0 && (nowMs < at || nowMs - at <= kInputMaxAgeMs);
    return fresh ? gSupportFlags.load(std::memory_order_relaxed) : 0u;
}

bool SupportGripHeld() {
    return gSupportHeld.load(std::memory_order_relaxed);
}

std::uint32_t RightGripFree() {
    return gRightGripReport.load(std::memory_order_relaxed);
}

std::uint32_t LeftGripAway() {
    return gLeftGripReport.load(std::memory_order_relaxed);
}

void NoControllers() {
    gSupportHeld.store(false, std::memory_order_relaxed);
}

gp::Options ConversationTriggers(gp::Options options) {
    options.leftTrigger = true;           // LT (Paragon), not freed for the squad
    options.leftTriggerShoulder = false;  // not LB ([Controls] leftTrigger = lb: the squad wheel's, on foot)
    options.supportAims = false;          // a support grip still latched from gameplay pulls no LT
    options.makoDrive = false;            // the Mako's lever and stick don't keep the left hand
    options.makoLever = false;
    options.makoStick = false;
    options.powerWheel = false;           // the hand power wheel is on foot's
    // Native UI directions and A/X must not inherit gameplay ownership from the last mod tick.
    // In particular, walking toward the hand rotates ME3's reply wheel selection unless disabled.
    options.handWalk = options.modTurns = false;
    options.nativeWheel = options.wheelPressA = false;
    options.handPowerWheel = options.squadPlace = options.squadPowers = false;
    options.meleeButton = options.grenadeButton = true;
    options.modOwnsY = options.bAsGameY = false;  // Y and B are the game's there (placement and ME1's medi-gel on B: on foot)
    options.rbSource = gp::RbSource::None;
    return options;
}

XINPUT_GAMEPAD Merge(XINPUT_GAMEPAD const& real, vr::controllers::State const& controllers, Renderer const& renderer,
    std::uint64_t nowMs) {
    std::lock_guard lock(gMutex);
    {
        auto pushed = [](float v) { return std::fabs(v) > 0.2f; };
        auto pushedPad = [](SHORT v) { return v > 6553 || v < -6553; };
        if ((controllers.active && (pushed(controllers.left.stickX) || pushed(controllers.left.stickY) ||
                                    pushed(controllers.right.stickX) || pushed(controllers.right.stickY))) ||
            pushedPad(real.sThumbLX) || pushedPad(real.sThumbLY) || pushedPad(real.sThumbRX) || pushedPad(real.sThumbRY)) {
            gStickActiveMs.store(nowMs, std::memory_order_relaxed);
        }
    }
    gp::Options options = Options(nowMs);
    options.gateRightClick = renderer.gateRightClick;  // host-only, never across the boundary (lane D2's gate; LE1 false)
    options.keepPowerClick = renderer.keepPowerClick;  // host-only too (the sequels': their R3 opens the area map; LE1 false)
    options.keepCrouchClick = renderer.keepCrouchClick;  // host-only too (the sequels': their L3 is the map's; LE1 false)
    options.wheelHold = renderer.wheelHold;  // host-only too (the sequels': their LB's tap casts quick power 1; LE1 false)
    if (renderer.conversationTriggers || renderer.orbitalTriggers || renderer.vehicleControls) {
        options = ConversationTriggers(options);  // ME2's native LT/RT pair for interrupts and orbital scanning
    }
    if (renderer.conversationTriggers != gConversationTriggersLogged) {
        gConversationTriggersLogged = renderer.conversationTriggers;
        log::Info("halcyon bridge: {}", renderer.conversationTriggers
            ? "the conversation mode: the triggers are the game's LT and RT (the interrupts: LT Paragon, RT Renegade)"
            : "the conversation mode ended: the triggers are mapped as on foot again");
    }
    if (renderer.ownMenuOpen) {
        // A squeeze in the menu never draws a weapon (the menu zeroes the game's pad). One that holds
        // the gun still isn't RB, so it doesn't reach the game as RB once the menu closes.
        options.rightGripFree = false;
        options.countKept = false;
    }
    XINPUT_GAMEPAD touch = gp::FromControllers(controllers, gLatches, options);
    // A conversation held in the world (game/SequelConversationWorld) keeps ME1's sticks (the owner, 2026-11-19): the game's left
    // stick steers the dialogue wheel when it is up, the mod walks the player with it only while the wheel is down, and turns the
    // player with the right stick. The ME3 slice's swap (the right stick to the wheel) is gone.
    if (gLatches.rightClickKept && !gPowerClickKeptLogged) {
        gPowerClickKeptLogged = true;
        log::Info("halcyon bridge: first right stick click kept from the game: its hold is the power wheel's (the mod's), "
                  "so no R3 (the game's area map stays on the omni-tool's Map entry)");
    }
    if (gLatches.leftClickKept && !gCrouchClickKeptLogged) {
        gCrouchClickKeptLogged = true;
        log::Info("halcyon bridge: first left stick click kept from the game: it is the crouch toggle (the mod's, as ME1's L3), "
                  "so no L3 (the game's area map and objective locator stay on the omni-tool's Map entry)");
    }
    bool const owned = options.nativeWheel;  // the game's wheel held by the left trigger has the sticks
    WalkTowardHand(touch, controllers, options.handWalk && !owned && !renderer.ownMenuOpen, renderer, nowMs);
    if (options.modTurns != gModTurnsLogged && nowMs >= gModTurnsLogMs) {  // at most every 2 s (camera blends)
        gModTurnsLogged = options.modTurns;
        gModTurnsLogMs = nowMs + 2000;
        log::Info("halcyon bridge: {}", options.modTurns
            ? "the mod turns the player (comfort: snap or its own smooth turn): the game sees no right-stick X from the motion controllers"
            : "the game turns the player with the right stick again");
    }
    XINPUT_GAMEPAD pad = gp::Merge(real, touch);
    gLeftGripReport.store(gp::LeftGripReport(gLatches), std::memory_order_relaxed);
    if (options.nativeWheel != gNativeWheelLogged) {
        gNativeWheelLogged = options.nativeWheel;
        log::Info("halcyon bridge: the game's weapon wheel {}", options.nativeWheel
            ? std::format("held by the left trigger: {} steers it (once centred), A queues; the left stick, B and the stick "
                          "clicks are kept from the game", gp::Name(options.wheelStick))
            : std::string("let go (what was in use stays kept from the game until released or centred)"));
    }
    if (options.nativeWheel && options.wheelPressA != gWheelPressALogged) {
        gWheelPressALogged = options.wheelPressA;
        if (options.wheelPressA) {
            log::Info("halcyon bridge: A pressed for the mod (confirming the highlighted entry on release)");
        }
    }
    std::uint32_t const report = gp::RightGripReport(gLatches);
    if (gRightGripReport.exchange(report, std::memory_order_relaxed) != report && (report & 1u) != 0) {
        if (gLatches.rightHold) {
            if (!gLoggedRightGripHolds.exchange(true, std::memory_order_relaxed)) {
                log::Info("halcyon bridge: first right-grip squeeze that holds the gun: kept from the game (no RB); RB "
                          "comes from {}", gp::Name(options.rbSource));
            }
        } else if (!gLoggedRightGripFree.exchange(true, std::memory_order_relaxed)) {
            log::Info("halcyon bridge: first right-grip squeeze at a holster: kept from the game (no RB)");
        }
    }
    bool const held = gLatches.left == gp::LeftGrip::Support;
    if (gSupportHeld.exchange(held, std::memory_order_relaxed) != held) {
        log::Info("halcyon bridge: support grip {} (left hand {:.2f} m from the foregrip){}", held ? "taken" : "let go",
            gSupportDistance.load(std::memory_order_relaxed),
            held ? (Options(nowMs).supportAims ? ": LT to the game instead of LB" : ": no LT (sniper rifle)") : "");
    }
    if (controllers.left.stickClick && controllers.right.stickClick) {
        // The both-sticks chord (our menu held, a snapshot tapped), not L3 + R3. (L3 alone is held back briefly by the
        // mapping, gamepad::GateClick, so a chord pressed left first isn't a crouch.)
        pad.wButtons &= ~(XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB);
    }
    if (renderer.conversationTriggers || renderer.orbitalTriggers || renderer.vehicleControls) {
        return pad;  // native interrupts/scanning retain their trigger pair
    }
    if (renderer.ownsLeftTrigger != nullptr && renderer.ownsLeftTrigger()) {
        pad.bLeftTrigger = 0;
    }
    if (renderer.ownsTriggers != nullptr && renderer.ownsTriggers()) {
        pad.bLeftTrigger = 0;  // a quad of ours is pointed at (the calibration's prompt, the omni-tool's rail, the game's flat
        pad.bRightTrigger = 0; // screen ...): the trigger is its click there, not a shot
    }
    return pad;
}

void Reset() {
    std::lock_guard lock(gMutex);
    gSupportDistance.store(-1.0f);
    gSupportAcquire.store(0.12f);
    gSupportRelease.store(0.22f);
    gSupportFlags.store(gp::kFlagLeftTrigger | gp::kFlagSupportAims);
    gSupportInputMs.store(0);
    gSupportHeld.store(false);
    gRightGripReport.store(0);
    gLoggedRightGripFree.store(false);
    gLoggedRightGripHolds.store(false);
    gLeftGripReport.store(0);
    gLatches = {};
    gNativeWheelLogged = gWheelPressALogged = false;
    gModTurnsLogged = false;
    gModTurnsLogMs = 0;
    gHandWalkLogged = false;
    gConversationTriggersLogged = false;
    gPowerClickKeptLogged = false;
    gHandWalkLogMs = 0;
    gHandYaw.reset();
}

std::uint64_t StickActiveMs() {
    return gStickActiveMs.load(std::memory_order_relaxed);
}

} // namespace mevr::host::pad_merge
