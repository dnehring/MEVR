// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Posture.hpp"
#include "core/ik/TwoHand.hpp"
#include "core/vr/Calibration.hpp"
#include "core/vr/Controllers.hpp"

#include <optional>
#include <string>

// The guided calibration's results, as the mod uses them (research/25; the host runs the sequence,
// plugin/Calibration, and writes them). Since 2026-11-18 one calibration for the three games (research/25 section 17,
// core/vr/CalibrationFile): the measurements in %LOCALAPPDATA%\MEVR\calibration.ini, the settings in <GAME>MEVR.ini next
// to the host ASI:
//
//   <GAME>MEVR.ini [Calibration]   use = 1 (0: ignore the calibration: everything as before it existed)
//                                  eye = auto | left | right (the next calibration's aiming eye), grabOffset,
//                                  shared = 1 (this game's old sections were taken into calibration.ini)
//   calibration.ini [Calibration]  last, prompted
//   [Calibration.<key>.<GAME>]     (calibration.ini) overrides only the keys it names, for that game
//   [Calibration.<key>]     one per controller type (the interaction profile and the headset,
//                           vr::calibration::ProfileKey), written whole by each save; the host says which key is
//                           current (HostServices v15), else [Calibration] last:
//     time                  when (a section without it isn't a calibration)
//     position              standing (default for old sections) | seated; applies even before time/use of measures
//     standEyeM, crouchEyeM the eyes above the floor standing tall and crouched (meters)
//     armLengthM, shoulderWidthM   from the T pose and both arms ahead
//     eye                   left | right: the eye the sight lines run from
//     pistolTrim, rifleTrim     x, y, z, w: the gun frame (-Z the sight line, +Y up) in the right GRIP frame
//     pistolLine, rifleLine     x, y, z: the sight line's point nearest the right grip, grip frame (meters)
//     pistolSpreadDeg, ...      how far the three aims disagreed; *EyeReliefM: the grip ahead of the eye
//     rifleForegrip         x, y, z: the left grip in the gun frame (origin the right grip; meters)
//     rifleLeftTrim         x, y, z, w: the left grip's orientation in the gun frame
//     rifleHandsLine        x, y, z: unit, right grip to left grip, gun frame
//     rifleStock            x, y, z: the right grip from the eyes, head's level frame (x right, y up, z back)
//
// Re-read within a second of the file changing, and whenever the host saves or the controllers change. Game
// thread.
namespace mevr::game::body_calibration {

struct Link {
    // HostServices v15 (sizes matching): the host's state; null with an older host.
    void (*state)(vr::calibration::HostState* out) = nullptr;
};

// Each mod tick, first: the host's state, and the settings file when it changed.
void Tick(Link const& link);
// The sequence runs: the mod stands down (the host hides the controllers too; this covers the physical crouch,
// which follows the head).
bool Calibrating();
vr::calibration::PlayPosition Position();

// The stance for a weapon type (BioWeaponRanged's EBioItemWeaponRangedType: 0 pistol, 1 shotgun, 2 assault
// rifle, 3 sniper rifle), by the weapon sight picture (research/126, [Controls] sightPicture):
//  - the fixed grip (chosen, or no choice and this controller type not calibrated): one gun frame for every weapon in either
//    hand, vr::gun_hold::FixedStance at FixedPitch;
//  - calibrated: the pistol's for pistols; a long gun in one hand the pistol's too, eased onto the rifle's as the left hand
//    takes it ([Controls] shotgunOneHanded, riflesOneHanded); the rifle's otherwise. Without a rifle stance (a calibration
//    whose rifle step wasn't finished, or whose aims disagreed by more than 10 degrees), the long guns get the pistol's.
//    Nullopt: not calibrated (or [Calibration] use = 0), or the gun in the left hand: the runtime's aim pose.
std::optional<vr::calibration::Stance> StanceFor(int weaponType);
// Where a hand points (2026-12-08, the owner on a PS VR2: "the arc for different controllers is not reliable or consistent"):
// the runtime's aim pose is one fixed guess per runtime (a Quest's Touch and a PS VR2 Sense under SteamVR's Touch profile put
// it alike, 44.4 degrees under the grip) while the hand's own pointing differs per controller, so every pointing feature
// (the squad arc, the power wheel's lock and push, the voice orders' "there", the squad weapons' hand ray) takes this: the
// guided calibration's pistol line (mirrored for the left hand); else, for a known controller type, its default angle
// (vr::gun_hold::DefaultPitch, without the Gun angle slider); else the aim pose. LOCAL space, as the hand's poses.
enum class PointingSource { AimPose, TypeDefault, Calibrated };
struct Pointing {
    XrPosef pose{};  // -Z along the pointing line, from its point near the grip
    PointingSource source = PointingSource::AimPose;
};
Pointing PointingPose(vr::controllers::Hand const& hand, bool leftHand);
char const* Name(PointingSource source);
// The calibrated stances alone, whatever the sight picture (the squad arc's pointing line keeps them, research/126 Q5).
std::optional<vr::calibration::Stance> CalibratedStanceFor(int weaponType);
// The fixed grip holds the guns (research/126): no move of the gun's sight onto the eye line, no alignment assist, no
// calibrated two-hand span, no pivot at the stock point.
bool FixedGrip();
// The fixed grip's barrel pitch below the grip's forward (degrees): the controller type's default less the Gun angle.
float FixedPitch();
// StanceFor gave a long gun the pistol's stance: its grip frame (where the barrel points) is used, its sight line (a
// pistol at arm's length) isn't, so arm IK doesn't move the gun onto it.
bool StanceBorrowed(int weaponType);
// The rifle stance with both hands measured (the two-handed grip), if any (none under the fixed grip).
std::optional<vr::calibration::Stance> TwoHanded();

// Body measures (nullopt: not measured).
// StandingEyeHeight never returns a measured seated height; BodyScale supplies the Shepard fallback.
std::optional<double> StandingEyeHeight();
std::optional<double> ArmLength();
// The hand's neutral trim from the arms-ahead step (research/25 section 10; 0 left, 1 right): the relaxed hand's frame
// (OpenXR axes: -Z the fingers, +Y the thumb side) is grip * trim. Nullopt: not calibrated (the [Hands] hand angle alone).
std::optional<XrQuaternionf> HandTrim(int side);
// Physical crouch thresholds between the measured standing and crouched eye heights
// (vr::calibration::CrouchFromHeights), with the dwell of `base`; nullopt: use `base` as it is.
std::optional<ik::posture::CrouchParams> CrouchParams(ik::posture::CrouchParams const& base);
// The measured crouched eye height over the measured standing one (both measured, standing play); nullopt otherwise. The
// physical crouch's margin never asks for a crouch deeper than this (ik::posture::WithMinimumDrop).
std::optional<double> CrouchedEyeFraction();
// "At the shoulder" around the measured stock point (ik::ShoulderZoneAround); nullopt: the fixed zone.
std::optional<ik::ShoulderZone> ShoulderZone();
// The measured stock point itself (the right grip from the eyes with the rifle shouldered: x right, y up, z back, meters, in
// the head's level frame at calibration); nullopt: not calibrated.
std::optional<ik::Vec3> StockPoint();

std::string StatusJson();
void LogStats();
void Shutdown();

} // namespace mevr::game::body_calibration
