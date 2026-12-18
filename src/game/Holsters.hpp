// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Ik.hpp"
#include "core/vr/Floor.hpp"
#include "game/GamepadMapping.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Body holsters (research/19): the right hand reaches to a slot on the body and squeezes the grip
// to draw that slot's weapon. With [Holsters] gripHolds = 1 (the default) the right grip then holds
// the gun: keep squeezing to carry it, let go at its own slot to holster it, let go anywhere else and
// it goes back after releaseGrace unless squeezed again; RB moves to [Holsters] powerWheel. With 0,
// squeezing and releasing at the held gun's own slot holsters it, and the grip is RB elsewhere.
// Slots, sizes and options: [Holsters] in <GAME>MEVR.ini (game/hand_calibration).
//
// Each tick, on foot with Halcyon's world view and a tracked right controller (on the sequels a right hand that lost
// tracking at the SMG's lowerBack slot keeps its last place on the body for [Holsters] lostHandHoldS: ik::body_slots::LostHand):
//   - the body frame: arm IK's torso yaw (game/arm_ik), or our own lagging yaw from the head, held
//     while the hand is in a slot; the anchor is the eye held upright over the neck pivot, its height
//     smoothed; the offsets scale with the standing eye height measured from the floor (host v10,
//     ik::body_slots::StandingHeight), else [Holsters] eyeHeightM;
//   - the hand against each slot (ik::body_slots::Machine): enter/leave, grabs, holsters, returns;
//   - contact haptics: a continuous buzz while the hand is in a slot, deeper = stronger, an edge when
//     it crosses in, a click on a draw or holster (ik::body_slots Contact/EnterEdge/..., played by the
//     host: HostServices hapticContinuous / hapticPulseHz, v10; v9: one pulse on entry);
//   - the pad (AdjustPad): with gripHolds a right-grip squeeze is never RB and RB comes from
//     powerWheel; without it, near a slot a NEW right-grip squeeze is kept off RB. The host counts
//     the squeezes kept from the game (HostServices::rightGripFree); each new one is a grab;
//   - the game (LE1): SFXGameModeDefault.SwitchToWeapon(type) to draw (the animated switch the PC
//     number keys use), SFXGameModeDefault.TryHolster() to holster (only while drawn: it toggles),
//     the player's quick slots (BioPawn -> BioPawnBehavior -> BioEquipment) for what they carry.
//     All through ProcessEvent, never the SDK's wrappers.
// Logged once per change; a heartbeat line; the snapshot's mod status carries the slots.
// Game thread. The sequels (research/le2-vrik.md "Holsters and the reload on the sequels"): the same module with each
// game's names: the pawn's inventory chain by weapon family for what is carried, BioPlayerController.SwitchWeapon and (ME2)
// BioPawnBehavior.SetActionState(combat) to draw, SFXGameModeDefault.TryHolster to holster, BioPawn.ActionState for drawn.
// "Only holsters draw" there: ME2's buttons draw by themselves with the weapon away (FireWeapon, TightAim, TryReload,
// NextWeapon, PrevWeapon); each asks BioPlayerInput.IsCombatEnabled first, which is answered false for that call (the same
// rule as ME1's skip: RefuseGameDraw; AllowGameDraw opens it). ME3 keeps no holstered state on foot. A holster grab draws
// only where the game's own draws would (BioPlayerInput.IsCombatEnabled, which ME1's SwitchToWeapon asks itself), and ME2's
// holster is refused, felt, where its TryHolster would refuse it. The right stick click's hold opens the game's power wheel
// on every game (ME1's rule since 2026-11-05; the sequels since 2026-11-17): a tap casts nothing.
namespace mevr::game::holsters {

// What the host offers this tick (Mod.cpp fills it from HostServices).
struct Link {
    // HostServices::rightGripFree (v9): nullopt with an older host, which can't keep a grab's
    // squeeze off RB; the grab then follows the mod's own reading of the grip.
    std::optional<std::uint32_t> rightGrip;
    // HostServices::hapticPulse (v9), or null.
    void (*haptic)(int hand, float seconds, float amplitude) = nullptr;
    // v10: a pulse at a frequency, and the continuous contact buzz; null with an older host.
    void (*hapticHz)(int hand, float seconds, float amplitude, float frequencyHz) = nullptr;
    void (*hapticContinuous)(int hand, float amplitude, float frequencyHz, float seconds) = nullptr;
    // The pad mapping knows gamepad::kFlagRightGripHolds (host v10, or our own mapping): without it
    // gripHolds can't work (the grip would stay RB), so the old mapping is used.
    bool gripHoldsSupported = false;
    // v10: the head's height above the floor (nullopt: an older host, or sizes differ).
    std::optional<vr::floor::State> floor;
};

// Finds the script functions. False until the script packages have loaded (or not LE1).
bool TryStartup();
void Tick(double deltaSeconds, Link const& link);
// The pad options as holsters want them: the right grip holding the gun and RB from powerWheel
// (gripHolds), or RB kept off a new right-grip squeeze near a slot; and the weapon wheel's LB off if
// [Holsters] weaponWheel = 0. Called by game/support_grip before it publishes the flags (so after
// Tick).
void AdjustPad(gamepad::Options& options);
// True when holsters' right-stick-click squad power wheel hold is enabled in settings.
bool PowerHoldEnabled();
// For game/throwables (research/20): standing eye height, or kReferenceEyeHeight seated (scale 1), whether
// the right hand is in a weapon slot now, and the seconds since our last draw request (a draw's fast
// reach mustn't count as a melee stroke).
double EyeHeight();
bool RightHandInSlot();
double SecondsSinceDraw();
// For game/reload's clip pouch (a body slot for the LEFT hand): the body frame the slots hang from this tick (the smoothed
// neutral eye, the body yaw, OpenXR LOCAL meters) and the slots' scale, while the holsters are active (nullopt otherwise).
struct BodyFrame {
    double anchor[3] = {0.0, 0.0, 0.0};
    double yaw = 0.0;
    double scale = 1.0;
};
std::optional<BodyFrame> SlotFrame();
// The player controller's SFXGameModeDefault (the buttons' exec functions live there), or null. Game thread.
void* DefaultGameMode();
// [Holsters] onlyHolstersDraw (default 1): only a grab at a holster draws. The game's own draws with the weapon away
// (SFXPawn_Player.DrawPrimaryWeapon, from melee and grenade buttons, the weapon wheel, the holster key's toggle) are
// skipped on foot in VR with tracked controllers (a refused one buzzes the right hand). Medi-gel (UseFirstAid) and
// powers (TryUseMappedPower, EnterPowerWheel) still draw: deliberate actions that need combat mode.
// SeatedWeaponWheel additionally permits the native weapon wheel's Deactivated draw in seated play. A draw we want
// from the game (a grenade thrown with the weapon away: UseGrenade draws) goes between AllowGameDraw(true) and
// AllowGameDraw(false). Game thread.
void AllowGameDraw(bool begin);
// The game's own draws are refused now (as of holsters' last tick): its weapon stays away unless a holster draws it.
bool BlocksGameDraws();
// Seated button fallback: [Holsters] seatedWeaponWheel (default 1).
bool SeatedWeaponWheel();
// The measuring loop's draw (`mevr weapon <pistol|shotgun|assault|sniper>` through tools/console.ps1, game/ConsoleRequest):
// the holsters' own draw of a carried weapon, no grab, no haptics. Returns what happened, for the console's result.
std::string DrawByName(std::string_view name);
// The held gun put away as a let-go at its slot puts it away (the sequels: ME2's TryHolster or its own last step in a fight, ME3's
// put-down behind [Holsters] le3PutAway): `mevr weapon away` and ME3's menu Holster button (game/GameMenuRequest). `why` names
// the caller in the log. Returns what happened, for the console. Game thread. The sequels only (ME1's menu Holster is
// game/GameMenuRequest's TryHolster).
std::string PutAway(std::string_view why);
// For game/GunHand (research/89): the slots were live this tick (on foot, VR, tracked controllers, the game read); a weapon is in
// the gun hand; the slot whose sphere holds `grip` (a controller's grip, tracking space as the slots are) and carries its weapon,
// nearest first (-1: none); a slot's name for logs.
bool SlotsLive();
bool WeaponInHand();
int FreeHandSlot(ik::Vec3 const& grip);
std::string SlotName(int slot);
// For the test loop's mod status: a JSON object.
std::string StatusJson();
void LogStats();
void Shutdown();

} // namespace mevr::game::holsters
