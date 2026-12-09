// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/Calibration.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>

// The weapon sight picture (research/126): how the held gun's barrel sits in the hand.
//
//  - Calibrated: the guided calibration's measured stances (research/25), the pistol's for a gun in one hand and the rifle's as
//    the left hand takes a long gun, with the gun's sight moved onto the calibrated eye line (game/BodyCalibration, game/ArmIk).
//  - Fixed grip: one gun frame for every weapon, the usual VR-shooter hold. The barrel is a fixed pitch below the controller's
//    grip forward with no yaw, the gun's grip sits on the controller's grip and nothing moves it to the eye: the player brings
//    the sight to the eye. The pitch is the controller type's default (DefaultPitch) less the player's Gun angle slider.
//  - Auto (no choice made): Fixed grip for a controller type that hasn't been calibrated (it used to get the runtime's aim pose,
//    12-25 degrees above the owner's natural pistol hold), Calibrated once it has been; no type known yet: the aim pose.
//
// Pure and unit-tested (tests/GunHoldTests.cpp); the host's menu and the mod both use it.
namespace mevr::vr::gun_hold {

enum class SightPicture { Auto, Calibrated, Fixed };

// "calibrated" | "fixed" (any case); anything else, empty or "auto" included, is Auto.
inline SightPicture ParseSightPicture(std::string_view text) {
    std::string value;
    for (char const c : text) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            value.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    if (value == "calibrated") {
        return SightPicture::Calibrated;
    }
    if (value == "fixed") {
        return SightPicture::Fixed;
    }
    return SightPicture::Auto;
}

inline char const* Name(SightPicture mode) {
    switch (mode) {
    case SightPicture::Calibrated: return "calibrated";
    case SightPicture::Fixed: return "fixed";
    default: return "auto";
    }
}

// Whether the fixed grip applies: chosen, or Auto with no calibrated gun stance for a known controller type. No type known (before
// the controllers are tracked, or the fake headset's null driver, which names none): Auto keeps the runtime's aim pose, as before
// the fixed grip, so the replayed test runs' guns (one pose for grip and aim) still point along the aim.
inline bool UseFixed(SightPicture mode, bool calibrated, bool typeKnown) {
    return mode == SightPicture::Fixed || (mode == SightPicture::Auto && !calibrated && typeKnown);
}

// The Gun angle slider's range (degrees; positive raises the barrel).
inline constexpr float kAngleLimitDeg = 25.0f;
// A controller type the table doesn't know: the runtime's aim pose this much lower (the owner's Touch holds sat 12-25 degrees
// under it), else this pitch when there is no aim pose. [verify] with an Index, a Vive or a WMR controller.
inline constexpr float kAimPoseMarginDeg = 15.0f;
inline constexpr float kFallbackPitchDeg = 60.0f;
// Any default stays within these (a nonsense aim pose can't point the gun at the floor or the sky).
inline constexpr float kMinPitchDeg = 20.0f;
inline constexpr float kMaxPitchDeg = 100.0f;

// The barrel's angle below the grip's forward for a gun frame in the grip's frame (degrees; positive: the barrel tips toward the
// grip's -Y, down for a controller held upright). The guided calibration's stances measure 56-70 degrees on the owner's
// controllers (research/126 section 1.3); the runtime's aim pose on Touch is 44.4.
inline float PitchOf(XrQuaternionf const& trim) {
    XrVector3f const forward = calibration::Rotate(calibration::Normalize(trim), {0.0f, 0.0f, -1.0f});
    return static_cast<float>(std::atan2(-forward.y, -forward.z) * 180.0 / std::numbers::pi);
}

// The barrel's angle to the side for a gun frame in the grip's frame (degrees; positive: toward the grip's +X).
inline float YawOf(XrQuaternionf const& trim) {
    XrVector3f const forward = calibration::Rotate(calibration::Normalize(trim), {0.0f, 0.0f, -1.0f});
    return static_cast<float>(std::atan2(forward.x, std::hypot(forward.y, forward.z)) * 180.0 / std::numbers::pi);
}

// The runtime's aim pose as a pitch below its grip (the aim pose's orientation in the grip's frame).
inline float AimPosePitch(XrQuaternionf const& grip, XrQuaternionf const& aim) {
    return PitchOf(calibration::Multiply(calibration::Conjugate(calibration::Normalize(grip)), calibration::Normalize(aim)));
}

// The default pitch for a controller type (vr::calibration::ProfileKey: the interaction profile and the headset). From the
// owner's natural pistol holds (research/126 section 3.2), rounded: one person's, [verify] with a second player. The PS VR2's
// Sense controllers under SteamVR's Touch profile have their own; any Touch-family profile (oculus/touch_controller, the Touch
// Plus and the Touch Pro) is Touch. `aimPosePitchDeg`: the runtime's aim pose below its grip, for a type the table doesn't know.
inline float DefaultPitch(std::string_view profileKey, std::optional<float> aimPosePitchDeg) {
    auto const has = [&](std::string_view part) { return profileKey.find(part) != std::string_view::npos; };
    if (has("playstation_vr2")) {
        return 56.0f;
    }
    if (has("touch")) {
        if (has("quest_pro") || has("touch_controller_pro")) {
            return 70.0f;
        }
        if (has("steamvr")) {
            return 66.0f;
        }
        return 61.0f;
    }
    if (aimPosePitchDeg && std::isfinite(*aimPosePitchDeg)) {
        return std::clamp(*aimPosePitchDeg + kAimPoseMarginDeg, kMinPitchDeg, kMaxPitchDeg);
    }
    return kFallbackPitchDeg;
}

// The Gun angle slider, bounded (degrees; positive raises the barrel). Non-finite: 0.
inline float BoundedAngle(float angleDeg) {
    return std::isfinite(angleDeg) ? std::clamp(angleDeg, -kAngleLimitDeg, kAngleLimitDeg) : 0.0f;
}

// The pitch the fixed grip holds: the default, raised by the Gun angle.
inline float Pitch(float defaultPitchDeg, float angleDeg) {
    return defaultPitchDeg - BoundedAngle(angleDeg);
}

// "Use my pistol calibration": the Gun angle that makes the fixed grip's pitch the measured stance's (its yaw dropped), whole
// degrees within the slider's range.
inline float AngleFor(float defaultPitchDeg, XrQuaternionf const& measuredTrim) {
    return BoundedAngle(std::round(defaultPitchDeg - PitchOf(measuredTrim)));
}

// One gun frame for every weapon: the grip's frame turned about its +X so the barrel is `pitchDeg` below the grip's forward with
// no yaw. The gun's up stays in the grip's YZ plane, so its roll follows the wrist as a measured stance's does. A turn about +X
// is its own mirror across the grip's YZ plane: the same stance serves a gun in the left hand. The sight line runs through the
// grip (`line` zero): nothing moves the gun's sight onto it (game/ArmIk's StanceShift doesn't run for it).
inline calibration::Stance FixedStance(float pitchDeg) {
    float const half = (std::isfinite(pitchDeg) ? pitchDeg : kFallbackPitchDeg) * static_cast<float>(std::numbers::pi) / 360.0f;
    calibration::Stance stance;
    stance.valid = true;
    stance.eyeMeasured = false;
    stance.samples = 0;
    stance.trim = {-std::sin(half), 0.0f, 0.0f, std::cos(half)};
    stance.line = {0.0f, 0.0f, 0.0f};
    stance.eyeRelief = 0.0f;
    return stance;
}

} // namespace mevr::vr::gun_hold
