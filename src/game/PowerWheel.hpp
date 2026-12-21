// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/PowerWheel.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/GamepadMapping.hpp"
#include "ue3/Types.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The shared power wheel at the left hand (research/55; sequel adapters in PowerWheel.cpp,
// research/le3-powers.md). LE1 maps BioPower; LE2/LE3 select a live native power without writing quick slots.
// On foot in VR, [PowerWheel] in the game's MEVR.ini. X held opens it
// at the left palm, fixed in the room, facing the eyes, with the player's own powers (their behaviour's m_powers, the
// mappable ones, biotics first); the left hand's travel toward a tile, or the left stick's direction, picks one; letting go
// of X equips it. X tapped keeps it open until a pinch of the left trigger, a squeeze of the left grip or X again
// (core/vr/PowerWheel's Machine). Equipping makes it the game's mapped power (BioPlayerInput.MappedPower; the right stick click's
// tap cast it until 2026-11-05, now only the push does: research/19 "Hold only"). The lock and the push (research/55
// section 4): with the wheel closed and the left arm raised, the hostile nearest the left hand's ray (in sight from the hand,
// in range) is locked, sticky, and marked (HostServices v29, setPowerLock); a push of the left hand along its ray casts the
// equipped power through BioPlayerInput.ActivatePower at the locked hostile (a place power with none: where the ray meets
// the world; a power without aim: at once).
// While it's on in the VR world, X never reaches the game on foot (handPowerWheel plus grenadeButton off, taps and holds),
// even if Throwables keeps the old grenade button or Holsters maps X to RB. Other modes keep X. While open the left stick, L3,
// X, the left trigger and grip are its own (gamepad::Options::powerWheel). The host draws it (HostServices v28,
// setPowerWheel; plugin/PowerWheel). Game thread.
namespace mevr::game::power_wheel {

struct Link {
    void (*publish)(vr::power_wheel::View const* view) = nullptr;  // v28 setPowerWheel; null: an older host (no wheel)
    void (*publishLock)(vr::power_wheel::LockView const* view) = nullptr;  // v29 setPowerLock; null: no marker (the lock still works)
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;
    // The biotic hand's feel (core/vr/BioticHaptics): a pulse at a frequency, a hum kept alive by asking each tick; null on a
    // host before HostServices v10 (the plain pulse then).
    void (*hapticHz)(int hand, float seconds, float amplitude, float frequencyHz) = nullptr;
    void (*hapticContinuous)(int hand, float amplitude, float frequencyHz, float seconds) = nullptr;
    bool menuOpen = false;
};

// Before the ProcessEvent hook goes in (Mod.cpp): the handler that times the game's release against the bolt (research/55
// section 9).
bool TryStartup();
void Tick(double deltaSeconds, Link const& link);
// The pad options (before the support grip publishes them): X off on foot while it's on; the left hand its own while open.
void AdjustPad(gamepad::Options& options);
bool IsOpen();
// Open, or a left trigger or grip used in it still held: the squad's trigger and the left hand's other uses stand down.
bool OwnsLeftHand();
// `mevr powerwheel [open|close|pick <n>|hand <x> <y>|equip|roster]`: the wheel without tracked controllers (tests).
std::string Console(std::string_view args);
// Snapshot JSON ("powerWheel"), heartbeat line.
std::string StatusJson();
void LogStats();
// Mod shutdown: the host's wheel closed.
void Shutdown(Link const& link);

// ---- The squad's power wheel at the right hand (game/SquadPowerWheel, the owner 2026-12-01) ---------------------------------
// A squadmate's powers, read by this wheel's own roster reader for each game (ME1's behaviour's m_powers, ME2's power manager with
// its evolved instances, ME3's native powers), without No power and the Biotics fold. ME1's powers its table doesn't know keep a
// tile under their words. Game thread.
struct SquadPower {
    ue3::Object* object = nullptr;  // the squadmate's power
    ue3::Name name{};               // the game's own name: the order's nmPower
    std::string label;
    vr::power_wheel::PowerInfo const* info = nullptr;  // never null in the list
    float cooldown = 0.0f;          // 0..1 of its cooldown still to run
    bool enabled = true;            // the game would let it be used now
    std::int32_t icon = 0;          // what its tile shows: the game's own icon where there is one (vr::power_wheel::GameIcon)
};
std::vector<SquadPower> SquadRoster(ue3::Object* pawn);
// Every power on the squadmate, on the wheel or not and why (ME1: the label, m_nEnabled, the table's name; the sequels: learned,
// enabled): `mevr squadpowers roster`, and the log when the squad's wheel finds nobody with a power.
std::string SquadRosterDump(ue3::Object* pawn);

// Shepard's targeting lent to a squadmate's power (the owner, 2026-12-01: "the same as shepards targetting"): while lent, each
// tick runs the lock, the seek and a place power's spot for that power as for the equipped one (the left hand points, else the
// gun's target, else the automatic pick by the hand and the gaze; the seek by the gaze too, as the biotic gestures': the right
// hand is on the squad's wheel), the marker shows its icon and readiness, and nothing is pushed, gestured or cast by biotics.
// Lend each tick while the squad's wheel has a power lit; nullopt gives the targeting back.
struct Lent {
    vr::power_wheel::PowerInfo const* info = nullptr;
    ue3::Object* object = nullptr;  // the squadmate's power (ME3 asks it which targets it takes)
    float cooldown = 0.0f;
    bool enabled = true;
};
void Lend(std::optional<Lent> const& power);
// What the marker shows for the lent power now, as a cast would take it: the locked enemy, else the one sought (taken, its way
// planned again), else a place power's spot, else nothing. `what` names the order for the log.
struct AimTaken {
    ue3::Object* target = nullptr;
    std::optional<engine::UnrealVector> at;  // the target's chest, or the spot
    vr::power_wheel::AimPick pick = vr::power_wheel::AimPick::None;
};
AimTaken TakeLentAim(std::string const& what);

// ---- The biotic arm's refill meters (research/106 section 10, stage 4) -------------------------------------------------------
// The left hand's gesture powers' recharge, for the arm's badges: one per gesture with a power, in the gestures' order, on every game
// (ME2 and ME3 report the cooldown they share for each until their powers recharge on their own, research/107); each 0 just cast .. 1
// ready. None while no gesture tile is equipped. Game thread.
struct ArmMeters {
    int count = 0;
    float fill[9]{};
    std::int32_t icon[9]{};  // each one's power's icon (the emblems: the game's own where it has one, IconOf)
    float seconds[9]{};      // each one's seconds still to run (the game's own count)
    std::uint8_t gesture[9]{};  // each one's gesture, vr::biotics Index + 1 (its mark beside the badge); 0 with armGestureMarks = 0
    bool tech = false;       // the Tech tile is the one equipped (the omni-tool's powers, not the biotics')
    // The arm as the player sees it (the new design, research/106 v2; [PowerWheel] armEmblems, armEnergy): game/ArmFxProbe draws the
    // shell's skin with these layers (vr::vfx kSkinBands the emblems, kSkinSwirl the strands) while they aren't 0: only while a
    // gesture tile is equipped, the left hand tracked and on foot (the owner, 2026-12-02: "when we turn off biotic, we should not be
    // seeing the biotic left arm").
    std::uint8_t shellLayers = 0;
};
ArmMeters ArmMetersNow();

}  // namespace mevr::game::power_wheel
