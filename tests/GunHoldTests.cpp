// SPDX-License-Identifier: MIT
// The weapon sight picture's fixed grip (core/vr/GunHold, research/126): the choice and its auto rule, one gun frame a fixed pitch
// below the grip with no yaw (the same for either hand), the controller types' default pitches, the Gun angle's bounds and sign,
// and "Use my pistol calibration".

#include "core/vr/Calibration.hpp"
#include "core/vr/GunHold.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <string>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/GunHoldTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace gh = mevr::vr::gun_hold;
namespace cal = mevr::vr::calibration;

bool Near(float a, float b, float tolerance = 0.05f) {
    return std::fabs(a - b) <= tolerance;
}

// A rotation of `deg` degrees about the axis (x, y, z) (unit).
XrQuaternionf About(float x, float y, float z, float deg) {
    float const half = deg * 3.14159265f / 360.0f;
    return {x * std::sin(half), y * std::sin(half), z * std::sin(half), std::cos(half)};
}

void TestChoice() {
    CHECK(gh::ParseSightPicture("fixed") == gh::SightPicture::Fixed);
    CHECK(gh::ParseSightPicture(" Fixed ") == gh::SightPicture::Fixed);
    CHECK(gh::ParseSightPicture("CALIBRATED") == gh::SightPicture::Calibrated);
    CHECK(gh::ParseSightPicture("auto") == gh::SightPicture::Auto);
    CHECK(gh::ParseSightPicture("") == gh::SightPicture::Auto);
    CHECK(gh::ParseSightPicture("sideways") == gh::SightPicture::Auto);
    CHECK(std::string(gh::Name(gh::SightPicture::Fixed)) == "fixed");
    CHECK(std::string(gh::Name(gh::SightPicture::Calibrated)) == "calibrated");
    CHECK(std::string(gh::Name(gh::SightPicture::Auto)) == "auto");
    // Auto (research/126 Q3): the fixed grip until this controller type has a calibrated pistol stance; with no type known (the
    // fake headset's null driver names none) the aim pose, as before, so the replayed test runs keep their guns.
    CHECK(gh::UseFixed(gh::SightPicture::Auto, false, true));
    CHECK(!gh::UseFixed(gh::SightPicture::Auto, true, true));
    CHECK(!gh::UseFixed(gh::SightPicture::Auto, false, false));
    CHECK(!gh::UseFixed(gh::SightPicture::Auto, true, false));
    CHECK(gh::UseFixed(gh::SightPicture::Fixed, true, true));
    CHECK(gh::UseFixed(gh::SightPicture::Fixed, false, true));
    CHECK(gh::UseFixed(gh::SightPicture::Fixed, false, false));
    CHECK(!gh::UseFixed(gh::SightPicture::Calibrated, true, true));
    CHECK(!gh::UseFixed(gh::SightPicture::Calibrated, false, true));
}

void TestFixedStance() {
    for (float const pitch : {0.0f, 44.4f, 56.0f, 61.0f, 70.0f, 95.0f}) {
        cal::Stance const s = gh::FixedStance(pitch);
        CHECK(s.valid);
        CHECK(Near(gh::PitchOf(s.trim), pitch));
        CHECK(Near(gh::YawOf(s.trim), 0.0f));
        // The barrel tips toward the grip's -Y (down for an upright controller), never to the side.
        XrVector3f const forward = cal::Rotate(s.trim, {0.0f, 0.0f, -1.0f});
        CHECK(pitch == 0.0f || forward.y < 0.0f);
        CHECK(Near(forward.x, 0.0f, 1e-5f));
        // The gun's up stays in the grip's YZ plane: the gun rolls with the wrist, level when the controller is.
        XrVector3f const up = cal::Rotate(s.trim, {0.0f, 1.0f, 0.0f});
        CHECK(Near(up.x, 0.0f, 1e-5f));
        CHECK(up.y > 0.0f || pitch > 90.0f);
        // A turn about +X alone: its mirror across the grip's YZ plane (x, -y, -z, w) is itself, so one stance serves either hand.
        CHECK(s.trim.y == 0.0f && s.trim.z == 0.0f);
        // Nothing moves the gun to the eye: the sight line runs through the grip.
        CHECK(s.line.x == 0.0f && s.line.y == 0.0f && s.line.z == 0.0f);
        CHECK(s.eyeRelief == 0.0f);
        CHECK(!s.hasLeft);
        // The gun frame is grip * trim, whatever the grip.
        XrQuaternionf const grip = cal::Normalize(About(0.3f, 0.9f, 0.3f, 37.0f));
        XrQuaternionf const gun = cal::GunOrientation(grip, s);
        XrQuaternionf const back = cal::Multiply(cal::Conjugate(grip), gun);
        CHECK(Near(gh::PitchOf(back), pitch));
    }
    // A non-finite pitch takes the fallback.
    CHECK(Near(gh::PitchOf(gh::FixedStance(std::numeric_limits<float>::quiet_NaN()).trim), gh::kFallbackPitchDeg));
}

void TestPitchAndYawOf() {
    // A barrel turned to the grip's +X (the right), then pitched: the yaw reads the turn, the pitch the pitch.
    XrQuaternionf const pitched = gh::FixedStance(60.0f).trim;
    XrQuaternionf const turned = cal::Multiply(pitched, About(0.0f, 1.0f, 0.0f, -10.0f));  // the turn about +Y first
    CHECK(Near(gh::YawOf(turned), 10.0f, 0.1f));
    CHECK(Near(gh::PitchOf(turned), 60.0f, 0.1f));
    CHECK(Near(gh::YawOf(cal::Multiply(pitched, About(0.0f, 1.0f, 0.0f, 10.0f))), -10.0f, 0.1f));
    CHECK(Near(gh::PitchOf(cal::Multiply(About(0.0f, 1.0f, 0.0f, -10.0f), gh::FixedStance(0.0f).trim)), 0.0f));
    // The runtime's aim pose as a pitch below its grip, whatever the grip.
    XrQuaternionf const grip = cal::Normalize(About(0.6f, 0.0f, 0.8f, -50.0f));
    XrQuaternionf const aim = cal::Multiply(grip, gh::FixedStance(44.4f).trim);
    CHECK(Near(gh::AimPosePitch(grip, aim), 44.4f));
}

void TestDefaults() {
    // The section keys as vr::calibration::ProfileKey makes them (the owner's four controller types, research/126 section 3.2).
    std::string const quest3 = cal::ProfileKey("/interaction_profiles/oculus/touch_controller", "Meta Quest 3");
    std::string const questPro = cal::ProfileKey("/interaction_profiles/oculus/touch_controller", "Meta Quest Pro");
    std::string const steamTouch = cal::ProfileKey("/interaction_profiles/oculus/touch_controller", "SteamVR/OpenXR : oculus");
    std::string const psvr2 = cal::ProfileKey("/interaction_profiles/oculus/touch_controller", "SteamVR/OpenXR : playstation_vr2");
    CHECK(quest3 == "oculus_touch_controller__meta_quest_3");
    CHECK(psvr2 == "oculus_touch_controller__steamvr_openxr_playstation_vr2");
    CHECK(gh::DefaultPitch(quest3, 44.4f) == 61.0f);
    CHECK(gh::DefaultPitch("oculus_touch_controller__meta_quest_2", std::nullopt) == 61.0f);
    CHECK(gh::DefaultPitch(questPro, 44.4f) == 70.0f);
    CHECK(gh::DefaultPitch(cal::ProfileKey("/interaction_profiles/meta/touch_controller_pro", "Meta Quest 3"), std::nullopt) == 70.0f);
    CHECK(gh::DefaultPitch(steamTouch, 44.4f) == 66.0f);
    CHECK(gh::DefaultPitch(psvr2, 44.4f) == 56.0f);
    // Not in the table: the runtime's aim pose less the margin, bounded; no aim pose: the fallback.
    std::string const index = cal::ProfileKey("/interaction_profiles/valve/index_controller", "SteamVR/OpenXR : lighthouse");
    CHECK(Near(gh::DefaultPitch(index, 44.4f), 44.4f + gh::kAimPoseMarginDeg));
    CHECK(gh::DefaultPitch(index, std::nullopt) == gh::kFallbackPitchDeg);
    CHECK(gh::DefaultPitch(index, 170.0f) == gh::kMaxPitchDeg);
    CHECK(gh::DefaultPitch(index, -60.0f) == gh::kMinPitchDeg);
    CHECK(gh::DefaultPitch(index, std::numeric_limits<float>::quiet_NaN()) == gh::kFallbackPitchDeg);
    CHECK(gh::DefaultPitch("", std::nullopt) == gh::kFallbackPitchDeg);
}

void TestAngle() {
    CHECK(gh::BoundedAngle(0.0f) == 0.0f);
    CHECK(gh::BoundedAngle(12.0f) == 12.0f);
    CHECK(gh::BoundedAngle(40.0f) == gh::kAngleLimitDeg);
    CHECK(gh::BoundedAngle(-40.0f) == -gh::kAngleLimitDeg);
    CHECK(gh::BoundedAngle(std::numeric_limits<float>::infinity()) == 0.0f);
    CHECK(gh::BoundedAngle(std::numeric_limits<float>::quiet_NaN()) == 0.0f);
    // Positive raises the barrel: less pitch below the grip.
    CHECK(gh::Pitch(61.0f, 5.0f) == 56.0f);
    CHECK(gh::Pitch(61.0f, -5.0f) == 66.0f);
    CHECK(gh::Pitch(61.0f, 90.0f) == 61.0f - gh::kAngleLimitDeg);
    // "Use my pistol calibration": the angle that gives the measured hold's pitch, its yaw left out, whole degrees, bounded.
    XrQuaternionf const measured = cal::Multiply(gh::FixedStance(55.9f).trim, About(0.0f, 1.0f, 0.0f, 8.0f));
    float const angle = gh::AngleFor(61.0f, measured);
    CHECK(angle == 5.0f);
    CHECK(Near(gh::Pitch(61.0f, angle), 56.0f));
    CHECK(gh::AngleFor(56.0f, gh::FixedStance(90.0f).trim) == -gh::kAngleLimitDeg);
    CHECK(gh::AngleFor(70.0f, gh::FixedStance(69.6f).trim) == 0.0f);
}

} // namespace

int RunGunHoldTests() {
    TestChoice();
    TestFixedStance();
    TestPitchAndYawOf();
    TestDefaults();
    TestAngle();
    return gFailures;
}
