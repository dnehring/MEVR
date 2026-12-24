// SPDX-License-Identifier: MIT
// Offline tests for the math that has to be right before it reaches a headset. No game, no
// runtime: `ctest -C Release --test-dir build`.

#include "core/DevChannels.hpp"
#include "core/vr/PauseOwner.hpp"
#include "core/vr/PausedBody.hpp"
#include "core/DiskBudget.hpp"
#include "core/Ini.hpp"
#include "core/PngFile.hpp"
#include "core/ik/ArmLength.hpp"
#include "core/ik/ArmPose.hpp"
#include "core/ik/BodyFollow.hpp"
#include "core/ik/BodySlots.hpp"
#include "core/ik/BoneNames.hpp"
#include "core/ik/CameraHook.hpp"
#include "core/ik/Fingers.hpp"
#include "core/ik/GunKick.hpp"
#include "core/ik/HandFrame.hpp"
#include "core/ik/Ik.hpp"
#include "core/ik/PoseGraft.hpp"
#include "core/ik/Posture.hpp"
#include "core/ik/Rigid.hpp"
#include "core/ik/Throwing.hpp"
#include "core/ik/TorsoPose.hpp"
#include "core/ik/TouchReference.hpp"
#include "core/ik/TwoHand.hpp"
#include "core/ik/Vent.hpp"
#include "core/vr/Calibration.hpp"
#include "core/vr/CheekyNeuralRendering.hpp"
#include "core/vr/Colour.hpp"
#include "core/vr/ColourStrip.hpp"
#include "core/vr/Upscale.hpp"
#include "core/vr/CombatStance.hpp"
#include "core/vr/Sprint.hpp"
#include "core/vr/CockpitHazard.hpp"
#include "core/vr/MakoGunner.hpp"
#include "core/vr/Comfort.hpp"
#include "core/vr/GameMenuRequest.hpp"
#include "core/vr/GamePointer.hpp"
#include "core/vr/Haptics.hpp"
#include "core/vr/HudPieces.hpp"
#include "core/vr/ScreenReticle.hpp"
#include "core/vr/MakoControls.hpp"
#include "core/vr/ImageConvert.hpp"
#include "core/vr/InteractLabel.hpp"
#include "core/vr/LayerComposite.hpp"
#include "core/vr/MenuPointer.hpp"
#include "core/vr/MenuSettings.hpp"
#include "core/vr/RenderTarget.hpp"
#include "core/vr/MetricStereo.hpp"
#include "core/vr/OverlayPlacement.hpp"
#include "plugin/WorldPanels.hpp"
#include "core/vr/PoseRecording.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/Recenter.hpp"
#include "core/vr/SceneCaptureScope.hpp"
#include "core/vr/CineScreen.hpp"
#include "core/vr/PresentationHold.hpp"
#include "core/vr/TransitionFade.hpp"
#include "core/vr/GalaxyHologram.hpp"
#include "core/vr/GalaxyMap.hpp"
#include "core/vr/GalaxyRay.hpp"
#include "core/vr/OmniRail.hpp"
#include "core/vr/WorldUi.hpp"
#include "core/vr/Spectator.hpp"
#include "core/vr/ScopeCapture.hpp"
#include "core/vr/Ads.hpp"
#include "core/vr/ScopeArt.hpp"
#include "core/vr/Sights.hpp"
#include "core/vr/SquadContext.hpp"
#include "core/vr/SquadGesture.hpp"
#include "core/vr/SquadParser.hpp"
#include "core/vr/SquadRetreat.hpp"
#include "core/vr/SquadStanding.hpp"
#include "core/vr/SquadMenu.hpp"
#include "core/vr/FrameProbe.hpp"
#include "core/vr/RecentFrames.hpp"
#include "core/vr/FakeHeadset.hpp"
#include "core/Json.hpp"
#include "core/vr/TestRequest.hpp"
#include "core/vr/ViewLevel.hpp"
#include "core/vr/ActionCamera.hpp"
#include "core/vr/ViewSync.hpp"
#include "core/vr/WheelCrop.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/GamepadMapping.hpp"
#include "game/HeadSim.hpp"
#include "TestTemp.hpp"

#include <Windows.h>
#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

// Unreal units for a number of degrees (65536 = 360).
int Units(double degrees) {
    return static_cast<int>(std::lround(degrees * 65536.0 / 360.0));
}

bool Near(int actual, int expected, int tolerance = 2) {
    return std::abs(actual - expected) <= tolerance;
}

XrQuaternionf AxisAngle(double x, double y, double z, double degrees) {
    double const half = degrees * std::numbers::pi / 360.0;
    double const s = std::sin(half);
    return {static_cast<float>(x * s), static_cast<float>(y * s), static_cast<float>(z * s),
        static_cast<float>(std::cos(half))};
}

void TestXrToUnreal() {
    using mevr::engine::ToUnrealRotation;
    auto const identity = ToUnrealRotation({0, 0, 0, 1});
    CHECK(identity.pitch == 0 && identity.yaw == 0 && identity.roll == 0);

    // OpenXR yaw is about +Y with positive = turn left; UE3 yaw positive = turn right.
    auto const left = ToUnrealRotation(AxisAngle(0, 1, 0, 90));
    CHECK(Near(left.yaw, -Units(90)) && Near(left.pitch, 0) && Near(left.roll, 0));

    // Pitch is about +X with positive = look up, same sign as UE3.
    auto const up = ToUnrealRotation(AxisAngle(1, 0, 0, 30));
    CHECK(Near(up.pitch, Units(30)) && Near(up.yaw, 0) && Near(up.roll, 0));

    // Roll about the viewing axis (-Z): positive OpenXR angle about +Z tilts the head left
    // (right ear up); UE3 roll positive tilts the right ear down.
    auto const tilt = ToUnrealRotation(AxisAngle(0, 0, 1, 20));
    CHECK(Near(tilt.roll, -Units(20)) && Near(tilt.pitch, 0) && Near(tilt.yaw, 0));

    // A rotator's axes and back, roll included (the cockpit riding in the Mako, research/47).
    using mevr::engine::UnrealRotation;
    for (UnrealRotation const r : {UnrealRotation{0, 0, 0}, UnrealRotation{Units(10), Units(-120), Units(25)}, UnrealRotation{Units(-30), Units(170), Units(-60)},
             UnrealRotation{Units(45), Units(30), Units(170)}}) {
        UnrealRotation const back = mevr::engine::BasisRotation(mevr::engine::ToBasis(r));
        CHECK(Near(back.pitch, r.pitch) && Near(mevr::engine::Unwind(back.yaw, r.yaw), r.yaw) && Near(mevr::engine::Unwind(back.roll, r.roll), r.roll));
    }
    // A part's yaw in a pitched and rolled vehicle: the composed frame turns as the vehicle, then the part.
    {
        using namespace mevr::engine;
        Basis const vehicle = ToBasis(UnrealRotation{Units(15), Units(90), Units(10)});
        UnrealRotation const composed = BasisRotation(Compose(vehicle, ToBasis(UnrealRotation{0, 0, 0})));
        CHECK(Near(composed.pitch, Units(15)) && Near(composed.yaw, Units(90)) && Near(composed.roll, Units(10)));
    }
}

void TestHeadSim() {
    using namespace mevr::game::head_sim;
    using mevr::engine::ToUnrealRotation;

    // Every pattern starts looking straight ahead, and stays a unit quaternion.
    for (Pattern pattern : {Pattern::Off, Pattern::Sweep, Pattern::Nod}) {
        auto const start = ToUnrealRotation(PoseAt(pattern, 0.0).orientation);
        CHECK(start.pitch == 0 && start.yaw == 0 && start.roll == 0);
        for (double t = 0.0; t < 10.0; t += 0.37) {
            XrQuaternionf const q = PoseAt(pattern, t).orientation;
            double const norm = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
            CHECK(std::abs(norm - 1.0) < 1e-5);
        }
    }

    // Sweep at t = 2 s: yaw 25 degrees left (sin peak of the 8 s period), pitch back at 0.
    auto const sweep = ToUnrealRotation(PoseAt(Pattern::Sweep, 2.0).orientation);
    CHECK(Near(sweep.yaw, -Units(25)) && Near(sweep.pitch, 0) && Near(sweep.roll, 0));

    // Sweep at t = 1 s: yaw 25 sin(pi/4) left and pitch 12 up together, still no roll. This is
    // the yaw-then-pitch order the UE3 rotator uses, so the decomposition must recover both.
    auto const both = ToUnrealRotation(PoseAt(Pattern::Sweep, 1.0).orientation);
    CHECK(Near(both.yaw, -Units(25.0 * std::sin(std::numbers::pi / 4.0))));
    CHECK(Near(both.pitch, Units(12)));
    CHECK(Near(both.roll, 0));

    // Nod: pitch only, peaking at 20 degrees up at a quarter of its 3 s period.
    auto const nod = ToUnrealRotation(PoseAt(Pattern::Nod, 0.75).orientation);
    CHECK(Near(nod.pitch, Units(20)) && Near(nod.yaw, 0) && Near(nod.roll, 0));
}

bool NearD(double actual, double expected, double tolerance = 1e-3) {
    return std::abs(actual - expected) <= tolerance;
}

void TestOffsets() {
    using namespace mevr::engine;
    // 1 m forward in LOCAL (OpenXR -Z) is 100 units along the body's facing.
    auto const ahead = ToUnrealOffset({0.0f, 0.0f, -1.0f}, 0);
    CHECK(NearD(ahead.x, 100.0) && NearD(ahead.y, 0.0) && NearD(ahead.z, 0.0));
    auto const aheadTurned = ToUnrealOffset({0.0f, 0.0f, -1.0f}, Units(90));  // body faces +Y
    CHECK(NearD(aheadTurned.x, 0.0, 0.01) && NearD(aheadTurned.y, 100.0, 0.01));
    auto const right = ToUnrealOffset({1.0f, 0.0f, 0.0f}, 0);
    CHECK(NearD(right.x, 0.0) && NearD(right.y, 100.0));
    auto const up = ToUnrealOffset({0.0f, 1.0f, 0.0f}, Units(45));
    CHECK(NearD(up.z, 100.0) && NearD(up.x, 0.0) && NearD(up.y, 0.0));

    // A controller 30 cm right of and 40 cm below the head, for a body facing world +Y.
    auto const hand = ToWorld({0.3f, 1.2f, 0.0f}, {0.0f, 1.6f, 0.0f}, {1000.0, 2000.0, 300.0}, Units(90));
    CHECK(NearD(hand.x, 1000.0 - 30.0, 0.01) && NearD(hand.y, 2000.0, 0.01) && NearD(hand.z, 260.0, 0.01));

    // The view's right axis: +Y facing +X; -X after turning right 90; down after rolling right.
    auto const r0 = RightAxis({0, 0, 0});
    CHECK(NearD(r0.x, 0.0) && NearD(r0.y, 1.0) && NearD(r0.z, 0.0));
    auto const r90 = RightAxis({0, Units(90), 0});
    CHECK(NearD(r90.x, -1.0, 1e-4) && NearD(r90.y, 0.0, 1e-4));
    auto const rolled = RightAxis({0, 0, Units(90)});
    CHECK(NearD(rolled.z, -1.0, 1e-4) && NearD(rolled.y, 0.0, 1e-4));

    // Eyes sit along the head's own right axis.
    XrPosef head{};
    head.orientation = {0, 0, 0, 1};
    head.position = {0.0f, 1.6f, 0.0f};
    auto const rightEye = OffsetRight(head, 0.032f);
    CHECK(NearD(rightEye.position.x, 0.032) && NearD(rightEye.position.y, 1.6) && NearD(rightEye.position.z, 0.0));
    head.orientation = AxisAngle(0, 1, 0, 90);  // turned left: the right side now faces -Z
    auto const turned = OffsetRight(head, 0.032f);
    CHECK(NearD(turned.position.x, 0.0, 1e-5) && NearD(turned.position.z, -0.032, 1e-5));
}

XrQuaternionf Multiply(XrQuaternionf const& a, XrQuaternionf const& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

// Yaw (+ right) then pitch (+ up) in degrees, as an OpenXR orientation (yaw about +Y is + left).
XrQuaternionf YawPitch(double yawRight, double pitchUp) {
    return Multiply(AxisAngle(0, 1, 0, -yawRight), AxisAngle(1, 0, 0, pitchUp));
}

bool NearV(mevr::engine::UnrealVector const& a, mevr::engine::UnrealVector const& b, double tolerance = 1e-4) {
    return NearD(a.x, b.x, tolerance) && NearD(a.y, b.y, tolerance) && NearD(a.z, b.z, tolerance);
}

bool NearB(mevr::engine::Basis const& a, mevr::engine::Basis const& b, double tolerance = 1e-4) {
    return NearV(a.forward, b.forward, tolerance) && NearV(a.right, b.right, tolerance) && NearV(a.up, b.up, tolerance);
}

void TestTrackingFrame() {
    using namespace mevr::engine;
    double const s30 = 0.5, c30 = std::sqrt(3.0) / 2.0;

    // Rotator axes: yaw turns right (+Y), pitch looks up (+Z).
    CHECK(NearV(ToBasis(UnrealRotation{0, Units(90), 0}).forward, {0.0, 1.0, 0.0}));
    Basis const pitched = ToBasis(UnrealRotation{Units(30), 0, 0});
    CHECK(NearV(pitched.forward, {c30, 0.0, s30}) && NearV(pitched.up, {-s30, 0.0, c30}));

    // An OpenXR orientation's axes are the axes of the rotator it converts to, roll included.
    for (XrQuaternionf const q : {YawPitch(40, 15), YawPitch(-120, -50), Multiply(YawPitch(10, 20), AxisAngle(0, 0, 1, 25))}) {
        CHECK(NearB(ToBasis(q), ToBasis(ToUnrealRotation(q)), 2e-4));
    }

    // Inverse undoes, Compose chains, ToRotation reads a direction back.
    Basis const any = ToBasis(UnrealRotation{Units(-20), Units(130), Units(15)});
    CHECK(NearB(Compose(any, Inverse(any)), Basis{}));
    auto const back = ToRotation(ToBasis(UnrealRotation{Units(-20), Units(130), 0}).forward);
    CHECK(Near(back.pitch, Units(-20)) && Near(back.yaw, Units(130)) && back.roll == 0);
    CHECK(ToRotation({0.0, -2.0, 0.0}).yaw == -Units(90));

    // Unwind keeps a rotator's winding next to the game's own.
    CHECK(Unwind(100, 65536 * 3 + 50) == 65536 * 3 + 100);
    CHECK(Unwind(-32000, 32000) == 33536);
    CHECK(Unwind(Units(10), -65536 + Units(5)) == -65536 + Units(10));

    // Our renderer (body yaw): the same mapping as ToWorld / the old hand aim (yaw + aim yaw).
    XrPosef head{};
    head.orientation = {0, 0, 0, 1};
    head.position = {0.0f, 1.6f, 0.0f};
    TrackingFrame const body = FromBodyYaw({1000.0, 2000.0, 300.0}, Units(90), head);
    CHECK(NearV(ToWorld(body, {0.3f, 1.2f, 0.0f}), ToWorld({0.3f, 1.2f, 0.0f}, head.position, {1000.0, 2000.0, 300.0}, Units(90)), 0.01));
    auto const aimBody = ToRotation(OrientationToWorld(body, YawPitch(30, 10)).forward);
    CHECK(Near(aimBody.yaw, Units(120), 3) && Near(aimBody.pitch, Units(10), 3));

    // Halcyon's view: the game camera turned by head look. With look equal to the head's yaw and
    // pitch, tracking space is the camera itself, and a controller pointing where the head looks
    // points along the rendered view.
    UnrealRotation const camera{Units(-10), Units(70), 0};
    XrPosef gaze{};
    gaze.orientation = YawPitch(40, 15);
    gaze.position = {0.1f, 1.5f, -0.2f};
    UnrealRotation const look{Units(15), Units(40), 0};
    TrackingFrame const view = FromCameraView({100.0, 200.0, 300.0}, camera, look, {0.0, 0.0, 0.0}, gaze, 50.0);
    CHECK(NearB(view.rotation, ToBasis(camera), 2e-4));
    CHECK(NearV(OrientationToWorld(view, gaze.orientation).forward, Compose(ToBasis(camera), ToBasis(look)).forward, 2e-4));
    // The head itself sits at the camera; 0.5 m to its right in tracking space is along the camera's right.
    CHECK(NearV(ToWorld(view, gaze.position), {100.0, 200.0, 300.0}));
    UnrealVector const cameraRight = ToBasis(camera).right;
    CHECK(NearV(ToWorld(view, {0.6f, 1.5f, -0.2f}),
        {100.0 + 25.0 * cameraRight.x, 200.0 + 25.0 * cameraRight.y, 300.0 + 25.0 * cameraRight.z}, 0.01));

    // Head-locked view (no look): whatever the head does, the view's center is the camera's
    // forward, so a controller aimed with the head points along the camera.
    TrackingFrame const locked = FromCameraView({0.0, 0.0, 0.0}, camera, {}, {0.0, 0.0, 0.0}, gaze, 50.0);
    CHECK(NearV(OrientationToWorld(locked, gaze.orientation).forward, ToBasis(camera).forward, 2e-4));

    // The view offset moves the head along the camera's own axes (forward, right, up).
    TrackingFrame const moved = FromCameraView({100.0, 200.0, 300.0}, UnrealRotation{0, Units(90), 0}, {},
        {0.0, 10.0, 5.0}, head, 50.0);
    CHECK(NearV(moved.headWorld, {90.0, 200.0, 305.0}));
}

bool NearX(XrVector3f const& a, XrVector3f const& b, double tolerance = 1e-4) {
    return NearD(a.x, b.x, tolerance) && NearD(a.y, b.y, tolerance) && NearD(a.z, b.z, tolerance);
}

// The aim ray (core/vr/AimRay) goes from the world back into tracking space: ToTracking and
// DirectionToTracking undo ToWorld and OrientationToWorld, for every kind of frame.
void TestToTracking() {
    using namespace mevr::engine;
    XrPosef gaze{};
    gaze.orientation = YawPitch(40, 15);
    gaze.position = {0.1f, 1.5f, -0.2f};
    TrackingFrame const view = FromCameraView({100.0, 200.0, 300.0}, UnrealRotation{Units(-10), Units(70), Units(5)},
        UnrealRotation{Units(15), Units(40), 0}, {3.0, -2.0, 1.0}, gaze, 50.0);
    TrackingFrame const body = FromBodyYaw({1000.0, 2000.0, 300.0}, Units(-135), gaze);
    TrackingFrame const origin = AtOrigin(view, {-50.0, 20.0, 160.0}, kUnitsPerMeter);
    XrVector3f const points[] = {{0.0f, 0.0f, 0.0f}, {0.3f, 1.2f, -0.4f}, {-0.6f, 0.9f, 0.5f}, gaze.position};
    XrQuaternionf const orientations[] = {{0, 0, 0, 1}, YawPitch(-70, 30), Multiply(YawPitch(10, -20), AxisAngle(0, 0, 1, 35))};
    for (TrackingFrame const& frame : {view, body, origin}) {
        for (XrVector3f const& p : points) {
            CHECK(NearX(ToTracking(frame, ToWorld(frame, p)), p, 1e-4));
        }
        // A world point back and forth.
        UnrealVector const world{-321.0, 45.5, 99.0};
        CHECK(NearV(ToWorld(frame, ToTracking(frame, world)), world, 0.01));
        for (XrQuaternionf const& q : orientations) {
            // An aim pose's forward (-Z), right (+X) and up (+Y) come back as themselves.
            Basis const axes = OrientationToWorld(frame, q);
            mevr::ik::Quat const iq{q.x, q.y, q.z, q.w};
            auto const along = [&](mevr::ik::Vec3 v) {
                mevr::ik::Vec3 const r = mevr::ik::Rotate(iq, v);
                return XrVector3f{static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.z)};
            };
            CHECK(NearX(DirectionToTracking(frame, axes.forward), along({0.0, 0.0, -1.0})));
            CHECK(NearX(DirectionToTracking(frame, axes.right), along({1.0, 0.0, 0.0})));
            CHECK(NearX(DirectionToTracking(frame, axes.up), along({0.0, 1.0, 0.0})));
        }
    }
    // Directions come back unit length, whatever their length in the world; zero stays zero.
    XrVector3f const d = DirectionToTracking(view, {30.0, -40.0, 0.0});
    CHECK(NearD(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), 1.0, 1e-6));
    CHECK(NearX(DirectionToTracking(view, {0.0, 0.0, 0.0}), {0.0f, 0.0f, 0.0f}));
    // Concretely: our renderer facing world +Y, a point 50 units along +Y and 20 up from the head
    // is half a meter ahead (-Z) and 0.2 m up in tracking space.
    XrPosef level{};
    level.orientation = {0, 0, 0, 1};
    TrackingFrame const facingY = FromBodyYaw({0.0, 0.0, 0.0}, Units(90), level);
    CHECK(NearX(ToTracking(facingY, {0.0, 50.0, 20.0}), {0.0f, 0.2f, -0.5f}, 1e-4));
    // No scale: everything maps to the head.
    TrackingFrame flat = facingY;
    flat.unitsPerMeter = 0.0;
    CHECK(NearX(ToTracking(flat, {10.0, 20.0, 30.0}), level.position));
}

// Hand targets (game/HandTargets): controllers measured from tracking space's origin, placed at
// Shepard's head bone. Leaning must move the view, not the hands.
void TestHandTargetsOrigin() {
    using namespace mevr::engine;
    // Halcyon-style views of one camera (facing world +X), head-locked, 150 units per meter of
    // lean: upright at the origin, then leaning 0.2 m forward with the view moved 30 units along.
    UnrealRotation const camera{0, 0, 0};
    XrPosef upright{};
    upright.orientation = {0, 0, 0, 1};
    XrPosef leaning = upright;
    leaning.position = {0.0f, 0.0f, -0.2f};
    TrackingFrame const viewUpright = FromCameraView({0.0, 0.0, 0.0}, camera, {}, {0.0, 0.0, 0.0}, upright, 150.0);
    TrackingFrame const viewLeaning = FromCameraView({0.0, 0.0, 0.0}, camera, {}, {30.0, 0.0, 0.0}, leaning, 150.0);
    CHECK(NearV(viewLeaning.headWorld, {30.0, 0.0, 0.0}));
    // The view puts the origin in the same place either way.
    CHECK(NearV(OriginWorld(viewUpright), {0.0, 0.0, 0.0}));
    CHECK(NearV(OriginWorld(viewLeaning), {0.0, 0.0, 0.0}, 1e-3));

    UnrealVector const headBone{100.0, 20.0, 160.0};
    XrVector3f const grip{0.2f, -0.4f, -0.3f};  // still: right, below and ahead of the origin
    UnrealVector const handUpright = ToWorld(AtOrigin(viewUpright, headBone, kUnitsPerMeter), grip);
    UnrealVector const handLeaning = ToWorld(AtOrigin(viewLeaning, headBone, kUnitsPerMeter), grip);
    CHECK(NearV(handUpright, handLeaning, 1e-3));
    CHECK(NearV(handUpright, {100.0 + 30.0, 20.0 + 20.0, 160.0 - 40.0}, 1e-3));  // 1 m = 100 units around the bone
    // Measured from the live head instead (the old mapping), the still hand moved 20 units back.
    TrackingFrame fromHead = viewLeaning;
    fromHead.headWorld = headBone;
    fromHead.unitsPerMeter = kUnitsPerMeter;
    CHECK(NearD(ToWorld(fromHead, grip).x - handUpright.x, -20.0, 1e-3));

    // The turn into the world is the view's, untouched: a turned camera turns the hands about the bone.
    TrackingFrame const turned = FromCameraView({0.0, 0.0, 0.0}, UnrealRotation{0, Units(90), 0}, {}, {0.0, 0.0, 0.0},
        upright, 150.0);
    TrackingFrame const body = AtOrigin(turned, headBone, kUnitsPerMeter);
    CHECK(NearB(body.rotation, turned.rotation));
    CHECK(NearV(ToWorld(body, grip), {100.0 - 20.0, 20.0 + 30.0, 160.0 - 40.0}, 1e-3));
    XrQuaternionf const q = YawPitch(25, -10);
    CHECK(NearB(OrientationToWorld(body, q), OrientationToWorld(turned, q)));
}

void TestGamepad() {
    using namespace mevr::game::gamepad;
    mevr::vr::controllers::State state;
    Latches latches;
    state.left.stickY = 1.0f;
    state.right.stickX = -1.0f;
    state.right.trigger = 1.0f;
    state.left.squeeze = 0.7f;
    auto pad = FromControllers(state, latches);
    CHECK(pad.sThumbLY == 32767 && pad.sThumbLX == 0);
    CHECK(pad.sThumbRX == -32767);
    CHECK(pad.bRightTrigger == 255 && pad.bLeftTrigger == 0);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0);

    // Hysteresis: a half-squeezed grip stays pressed, a released one lets go.
    state.left.squeeze = 0.5f;
    CHECK((FromControllers(state, latches).wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0);
    state.left.squeeze = 0.3f;
    CHECK((FromControllers(state, latches).wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0);
    state.left.squeeze = 0.5f;  // not enough to press again
    CHECK((FromControllers(state, latches).wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0);

    // Buttons, and menu as Start, or Back with the left grip held.
    state = {};
    latches = {};
    state.right.primary = state.right.secondary = state.left.primary = state.left.secondary = true;
    state.left.menu = true;
    pad = FromControllers(state, latches);
    WORD const faces = XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y;
    CHECK((pad.wButtons & faces) == faces);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_START) != 0 && (pad.wButtons & XINPUT_GAMEPAD_BACK) == 0);
    state.left.squeeze = 1.0f;
    pad = FromControllers(state, latches);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_BACK) != 0 && (pad.wButtons & XINPUT_GAMEPAD_START) == 0);

    // Merge: buttons combine; each stick and trigger comes from the pad pushed further.
    XINPUT_GAMEPAD a{};
    XINPUT_GAMEPAD b{};
    a.wButtons = XINPUT_GAMEPAD_A;
    b.wButtons = XINPUT_GAMEPAD_B;
    a.sThumbLX = 1000;
    b.sThumbLY = -20000;
    a.bLeftTrigger = 10;
    b.bLeftTrigger = 200;
    auto const merged = Merge(a, b);
    CHECK(merged.wButtons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B));
    CHECK(merged.sThumbLX == 0 && merged.sThumbLY == -20000);
    CHECK(merged.bLeftTrigger == 200);

    // Looking 90 degrees right, "forward" becomes the game camera's right.
    SHORT x = 0;
    SHORT y = 32767;
    RotateStick(x, y, Units(90));
    CHECK(Near(x, 32767) && Near(y, 0));
    x = 0;
    y = 32767;
    RotateStick(x, y, -Units(90));
    CHECK(Near(x, -32767) && Near(y, 0));
    x = 0;
    y = 0;
    RotateStick(x, y, Units(45));
    CHECK(x == 0 && y == 0);
    x = 0;
    y = 32767;
    RotateStick(x, y, Units(180));
    CHECK(Near(x, 0) && Near(y, -32767));
}

void TestSupportGrip() {
    using namespace mevr::game::gamepad;
    SupportInput onGrip{0.05f, 0.12f, 0.22f};
    SupportInput between{0.18f, 0.12f, 0.22f};
    SupportInput away{0.30f, 0.12f, 0.22f};
    SupportInput none{};  // no gun

    // A new squeeze near the foregrip holds; between acquire and release it keeps holding; past
    // release it lets go, and nothing (no LB) until the grip opens.
    SupportGrip grip;
    CHECK(UpdateSupportGrip(grip, false, onGrip) == LeftGrip::Open);
    CHECK(UpdateSupportGrip(grip, true, onGrip) == LeftGrip::Support);
    CHECK(UpdateSupportGrip(grip, true, between) == LeftGrip::Support);
    CHECK(UpdateSupportGrip(grip, true, away) == LeftGrip::Held);
    CHECK(UpdateSupportGrip(grip, true, onGrip) == LeftGrip::Held);  // back in range: no re-grab while squeezed
    CHECK(UpdateSupportGrip(grip, false, onGrip) == LeftGrip::Open);
    CHECK(UpdateSupportGrip(grip, true, onGrip) == LeftGrip::Support);  // a new squeeze

    // A squeeze between acquire and release (or away from the gun) is LB, and stays LB even when
    // the hand then moves onto the foregrip: only a new squeeze grabs.
    grip = {};
    CHECK(UpdateSupportGrip(grip, true, between) == LeftGrip::Shoulder);
    CHECK(UpdateSupportGrip(grip, true, onGrip) == LeftGrip::Shoulder);
    CHECK(UpdateSupportGrip(grip, false, onGrip) == LeftGrip::Open);
    grip = {};
    CHECK(UpdateSupportGrip(grip, true, none) == LeftGrip::Shoulder);

    // The gun goes away while held (holstered, arm IK off): let go, no LB.
    grip = {};
    CHECK(UpdateSupportGrip(grip, true, onGrip) == LeftGrip::Support);
    CHECK(UpdateSupportGrip(grip, true, none) == LeftGrip::Held);
    // Bad thresholds (release below acquire) mean no gun to hold.
    grip = {};
    CHECK(UpdateSupportGrip(grip, true, SupportInput{0.05f, 0.2f, 0.1f}) == LeftGrip::Shoulder);
    grip = {};
    CHECK(UpdateSupportGrip(grip, true, SupportInput{std::nanf(""), 0.12f, 0.22f}) == LeftGrip::Shoulder);

    // Through the pad: held = LT fully pulled and no LB; the left trigger setting.
    mevr::vr::controllers::State state;
    Latches latches;
    Options options;
    options.support = onGrip;
    state.left.squeeze = 1.0f;
    state.left.trigger = 0.4f;
    auto pad = FromControllers(state, latches, options);
    CHECK(latches.left == LeftGrip::Support);
    CHECK(pad.bLeftTrigger == 255 && (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0);
    options.supportAims = false;  // a sniper rifle: steadies only
    pad = FromControllers(state, latches, options);
    CHECK(pad.bLeftTrigger == 102 && (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0);
    options.leftTrigger = false;  // the left trigger freed
    pad = FromControllers(state, latches, options);
    CHECK(pad.bLeftTrigger == 0);
    options.supportAims = true;
    pad = FromControllers(state, latches, options);
    CHECK(pad.bLeftTrigger == 255);  // the grip still aims with the trigger freed
    // Grip opens, then a squeeze away from the gun: LB, and the trigger is still not LT.
    state.left.squeeze = 0.0f;
    FromControllers(state, latches, options);
    state.left.squeeze = 1.0f;
    options.support = away;
    pad = FromControllers(state, latches, options);
    CHECK(latches.left == LeftGrip::Shoulder && (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0 && pad.bLeftTrigger == 0);
    // Left grip + menu is still Back while the grip holds the gun.
    state = {};
    latches = {};
    options = {};
    options.support = onGrip;
    state.left.squeeze = 1.0f;
    state.left.menu = true;
    pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_BACK) != 0);

    // The grip only takes the gun (gripShoulder off): squeezed away from it, no LB.
    state = {};
    latches = {};
    options = {};
    options.gripShoulder = false;
    options.support = away;
    state.left.squeeze = 1.0f;
    pad = FromControllers(state, latches, options);
    CHECK(latches.left == LeftGrip::Shoulder && (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0);
    // The left trigger as LB (the weapon wheel): pulled = LB, and no LT.
    state = {};
    latches = {};
    options = {};
    options.gripShoulder = false;
    options.leftTriggerShoulder = true;
    state.left.trigger = 1.0f;
    pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0 && pad.bLeftTrigger == 0);
    state.left.trigger = 0.0f;
    pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0);
    // The sequels on foot (wheelHold): a pull of any length is LB until the wheel is up, never the tap that casts quick power 1.
    {
        auto const step = [&](float trigger, bool onFoot, std::uint64_t ms) {
            state.left.trigger = trigger;
            state.timeMs = ms;
            options.wheelHold = onFoot;
            return (FromControllers(state, latches, options).wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
        };
        latches = {};
        CHECK(step(1.0f, true, 1000));
        CHECK(step(0.0f, true, 1050));    // let go at once: still LB
        CHECK(step(0.0f, true, 1400));    // past the game's 0.3 s, the wheel not up yet
        CHECK(!step(0.0f, false, 1420));  // the wheel is up: let go, so it closes
        CHECK(!step(0.0f, true, 1500));   // back on foot: nothing left over
        CHECK(step(1.0f, true, 2000));    // a hold: LB through the wheel, until let go
        CHECK(step(1.0f, false, 2400));
        CHECK(step(1.0f, false, 9000));
        CHECK(!step(0.0f, false, 9100));
        CHECK(step(1.0f, true, 10000));   // the wheel never comes: let go at the cap
        CHECK(step(0.0f, true, 10000 + kWheelHoldMaxMs - 1));
        CHECK(!step(0.0f, true, 10000 + kWheelHoldMaxMs));
        CHECK(step(1.0f, true, 20000));   // the mod takes the trigger mid-pull (the biotics' focus armed): still no tap
        options.leftTriggerShoulder = false;
        CHECK(step(1.0f, true, 20050));
        CHECK(!step(1.0f, false, 20400));
        options.leftTriggerShoulder = true;
        CHECK(step(1.0f, false, 30000));  // off foot (a menu's page button): as pressed
        CHECK(!step(0.0f, false, 30040));
        options.wheelHold = false;
        state.timeMs = 0;
    }
    // ...and across the host boundary.
    {
        Options wheel;
        wheel.gripShoulder = false;
        wheel.leftTriggerShoulder = true;
        Options const back = FromFlags(0.0f, 0.12f, 0.22f, ToFlags(wheel));
        CHECK(!back.gripShoulder && back.leftTriggerShoulder);
    }

    // The flags across the host boundary.
    Options flagged;
    flagged.leftTrigger = false;
    flagged.supportAims = true;
    Options const back = FromFlags(0.1f, 0.12f, 0.22f, ToFlags(flagged));
    CHECK(!back.leftTrigger && back.supportAims && back.support.distance == 0.1f);
    CHECK(ToFlags(Options{}) == (kFlagLeftTrigger | kFlagSupportAims | kFlagGripShoulder));
}

void TestTwoHand() {
    using namespace mevr::ik;
    constexpr double kPi = std::numbers::pi;
    auto const closeTo = [](Vec3 a, Vec3 b, double tolerance = 1e-6) { return Length(a - b) < tolerance; };

    // Slerp: ends, middle, and the short way round.
    Quat const quarter = FromTo({1.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
    CHECK(AngleBetween(Slerp({}, quarter, 0.0), {}) < 1e-9);
    CHECK(AngleBetween(Slerp({}, quarter, 1.0), quarter) < 1e-9);
    CHECK(std::abs(AngleBetween(Slerp({}, quarter, 0.5), {}) - kPi / 4.0) < 1e-9);
    Quat const flipped{-quarter.x, -quarter.y, -quarter.z, -quarter.w};
    CHECK(std::abs(AngleBetween(Slerp({}, flipped, 0.5), {}) - kPi / 4.0) < 1e-9);

    // A rifle in the right hand: barrel along hand X, foregrip 30 units ahead and 5 below.
    Vec3 const span{30.0, 0.0, -5.0};
    Quat const rear{};  // hand axes = component axes
    Vec3 const rearAt{0.0, 0.0, 0.0};
    // The left hand exactly where the one-hand pose has the foregrip: no swing.
    auto same = TwoHandRotation(rear, span, rearAt, span, 8.0);
    CHECK(same && AngleBetween(*same, rear) < 1e-9);
    // The left hand moved up and left: the span now points at it; the barrel turned with it.
    Vec3 const left{20.0, 15.0, 10.0};
    auto turned = TwoHandRotation(rear, span, rearAt, left, 8.0);
    CHECK(turned.has_value());
    if (turned) {
        Vec3 const spanNow = Rotate(*turned, span);
        CHECK(closeTo(Normalize(spanNow), Normalize(left)));
        // Roll stays the right hand's: a swing about an axis perpendicular to both directions,
        // so the hand's axis perpendicular to that plane (the swing axis) doesn't move.
        Vec3 const axis = Normalize(Cross(span, left));
        CHECK(closeTo(Rotate(*turned, axis), axis));
    }
    // The barrel follows the line between the hands: rotating the right hand rotates the span,
    // and the result still points the span at the left hand, keeping the new roll.
    Quat const rolled = FromTo({0.0, 1.0, 0.0}, {0.0, 0.0, 1.0});  // 90 degrees about X
    auto rolledTurn = TwoHandRotation(rolled, span, rearAt, left, 8.0);
    CHECK(rolledTurn && closeTo(Normalize(Rotate(*rolledTurn, span)), Normalize(left)));
    // Hands too close (or on top of each other): no axis, keep the right hand's aim.
    CHECK(!TwoHandRotation(rear, span, rearAt, {5.0, 0.0, 0.0}, 8.0));
    CHECK(!TwoHandRotation(rear, {0.0, 0.0, 0.0}, rearAt, left, 8.0));
    CHECK(!TwoHandRotation(rear, span, rearAt, {std::nan(""), 0.0, 0.0}, 8.0));
    // Opposite: the left hand behind the right turns the gun around (a well-defined half turn).
    auto behind = TwoHandRotation(rear, {30.0, 0.0, 0.0}, rearAt, {-30.0, 0.0, 0.0}, 8.0);
    CHECK(behind && closeTo(Normalize(Rotate(*behind, {1.0, 0.0, 0.0})), {-1.0, 0.0, 0.0}));

    // Foregrip candidates: on a rifle whose muzzle is 60 units ahead.
    Vec3 const barrel{1.0, 0.0, 0.0};
    Vec3 const muzzle{60.0, 0.0, 4.0};
    CHECK(OnGun({30.0, 0.0, -5.0}, barrel, muzzle));
    CHECK(!OnGun({1.0, 1.0, 1.0}, barrel, muzzle));           // on the right hand itself
    // The gun at the shoulder (OpenXR axes: +Y up, -Z forward).
    {
        Vec3 const head{0.0, 1.6, 0.0}, ahead{0.0, 0.0, -1.0}, up{0.0, 1.0, 0.0};
        CHECK(Shouldered(head, ahead, up, {0.12, 1.42, -0.15}, false));    // cheek weld: right of and under the eyes
        CHECK(!Shouldered(head, ahead, up, {0.25, 1.05, -0.30}, false));   // at the hip
        CHECK(!Shouldered(head, ahead, up, {0.15, 1.40, -0.60}, false));   // held out at arm's length
        CHECK(!Shouldered(head, ahead, up, {0.12, 1.62, -0.15}, false));   // at eye height, not under it
        CHECK(Shouldered(head, ahead, up, {0.12, 1.21, -0.15}, true));     // just past the bound, already in: kept
        CHECK(!Shouldered(head, ahead, up, {0.12, 1.21, -0.15}, false));   // ...but not entered
        CHECK(Shouldered(head, {0.0, -0.5, -0.8}, up, {0.12, 1.42, -0.15}, false));  // looking down the sights
        CHECK(!Shouldered(head, up, up, {0.12, 1.42, -0.15}, false));      // straight up: no facing
    }
    CHECK(!OnGun({30.0, 40.0, 0.0}, barrel, muzzle));         // far off the barrel (a hand at the side)
    CHECK(!OnGun({80.0, 0.0, 4.0}, barrel, muzzle));          // past the muzzle
    CHECK(OnGun({-10.0, 0.0, -10.0}, barrel, muzzle));        // a pistol cupped from just behind and below
    CHECK(!OnGun({-40.0, 0.0, 0.0}, barrel, muzzle));         // far behind the grip
    GunOffsets const o = OffsetsOnGun({30.0, 0.0, -5.0}, barrel, muzzle);
    CHECK(std::abs(o.along - 30.0) < 1e-9 && std::abs(o.off - 9.0) < 1e-9);
    // Under the grip: down against the thumb side, a little forward, whatever the lengths.
    Vec3 const under = UnderGrip({2.0, 0.0, 0.0}, {0.0, 0.0, 3.0});
    CHECK(closeTo(under, {2.0, 0.0, -8.0}));
    CHECK(OnGun(under, barrel, muzzle));

    // The native off-hand IK's state from its strength.
    CHECK(ClassifyNativeIk(0.0) == NativeIk::Off && ClassifyNativeIk(0.01) == NativeIk::Off);
    CHECK(ClassifyNativeIk(0.5) == NativeIk::Blending && ClassifyNativeIk(0.98) == NativeIk::Blending);
    CHECK(ClassifyNativeIk(0.99) == NativeIk::On && ClassifyNativeIk(1.0) == NativeIk::On);
    CHECK(ClassifyNativeIk(std::nan("")) == NativeIk::Unknown);
    CHECK(std::string(Name(NativeIk::On)) == "on" && std::string(Name(NativeIk::Unknown)) == "unknown");
}

// A view whose FOV identifies it in the checks below.
mevr::vr::view_sync::RenderedView View(float id, int eye = -1) {
    XrPosef pose{};
    pose.orientation.w = 1.0f;
    return {pose, id, eye};
}

float PeekId(std::size_t& depth) {
    auto const view = mevr::vr::view_sync::PeekForPresent(depth);
    return view ? view->fovXDegrees : -1.0f;
}

// Image/view pairing between the game thread (push, wait) and the render thread (peek at
// Present, then consume). Each case starts from Reset.
void TestViewSync() {
    namespace vs = mevr::vr::view_sync;
    std::size_t depth = 0;

    // Steady lockstep: one view per frame, consumed by that frame's Present.
    vs::Reset();
    vs::PushRendered(View(1));
    CHECK(vs::HasPendingFrame());
    CHECK(PeekId(depth) == 1 && depth == 1);
    vs::NotifyPresented();
    CHECK(!vs::HasPendingFrame());
    CHECK(vs::WaitForPresent(0));

    // The game ran a frame ahead (after a timeout): each image still gets its own view.
    vs::Reset();
    vs::PushRendered(View(1));
    vs::PushRendered(View(2));
    CHECK(PeekId(depth) == 1 && depth == 2);
    vs::NotifyPresented();
    CHECK(vs::HasPendingFrame());
    CHECK(!vs::WaitForPresent(0));  // frame 2 not presented yet
    CHECK(PeekId(depth) == 2 && depth == 1);
    vs::NotifyPresented();
    CHECK(!vs::HasPendingFrame());

    // Never more than the engine's one-frame lead: older views are stale.
    vs::Reset();
    vs::PushRendered(View(1));
    vs::PushRendered(View(2));
    vs::PushRendered(View(3));
    CHECK(PeekId(depth) == 2 && depth == 2);

    // A frame that pushed but never presented, in the real call order: every later image is
    // paired with the previous frame's view and every lockstep wait times out, until the game
    // thread's drift recovery (3 timeouts in a row, as in Mod.cpp) drops one view.
    vs::Reset();
    vs::PushRendered(View(1));  // its Present never comes
    unsigned timeouts = 0;
    bool recovered = false;
    for (int frame = 2; frame <= 6; ++frame) {
        vs::PushRendered(View(static_cast<float>(frame)));
        float const paired = PeekId(depth);  // what the render thread shows image `frame` with
        if (recovered) {
            CHECK(paired == static_cast<float>(frame) && depth == 1);  // aligned again
        } else {
            CHECK(paired == static_cast<float>(frame - 1));  // off by one while drifting
        }
        vs::NotifyPresented();
        if (vs::WaitForPresent(0)) {
            timeouts = 0;
        } else if (++timeouts == 3) {
            vs::DropOldest();
            timeouts = 0;
            recovered = true;
        }
    }
    CHECK(recovered);
    CHECK(!vs::HasPendingFrame());

    // A second view in the same frame replaces the first; still one entry to consume.
    vs::Reset();
    vs::PushRendered(View(1, 0));
    vs::ReplaceNewest(View(5, 1));
    auto const replaced = vs::PeekForPresent(depth);
    CHECK(replaced && replaced->fovXDegrees == 5 && replaced->eye == 1 && depth == 1);
    vs::NotifyPresented();
    CHECK(!vs::HasPendingFrame());

    // Frames without a player view use the fallback; it's never waited on and a real view
    // replaces it.
    vs::Reset();
    vs::PublishFallback(View(9));
    CHECK(!vs::HasPendingFrame());
    CHECK(PeekId(depth) == -1 && depth == 0);
    CHECK(vs::Fallback() && vs::Fallback()->fovXDegrees == 9);
    vs::PushRendered(View(1));
    CHECK(!vs::Fallback());

    // Presents with nothing queued (VR off, loading) release any waiter and are counted.
    vs::Reset();
    auto const before = vs::PresentCount();
    vs::NotifyPresented();
    CHECK(vs::PresentCount() == before + 1);
    CHECK(!vs::HasPendingFrame());
    vs::Reset();
}

void TestBoneNames() {
    using mevr::ik::HandSide;
    using mevr::ik::IsHeadBone;
    // Hands, whatever the convention.
    CHECK(HandSide("Hand_R") == 1 && HandSide("hand_l") == 0);
    CHECK(HandSide("R_Hand") == 1 && HandSide("L_Wrist") == 0);
    CHECK(HandSide("RightHand") == 1 && HandSide("leftHand") == 0);
    CHECK(HandSide("Bip01_R_Hand") == 1);
    // Not hands.
    CHECK(HandSide("Handle_R") == -1);
    CHECK(HandSide("Finger1_R") == -1 && HandSide("Hand_R_Thumb") == -1 && HandSide("Hand_R_End") == -1);
    CHECK(HandSide("Hand") == -1);  // no side
    CHECK(HandSide("Spine2") == -1);
    // The head.
    CHECK(IsHeadBone("Head") && IsHeadBone("head") && IsHeadBone("Bip01_Head"));
    CHECK(!IsHeadBone("HeadEnd") && !IsHeadBone("Head_Nub") && !IsHeadBone("Eye_Left") && !IsHeadBone("Forehead"));
    auto const tokens = mevr::ik::NameTokens("Bip01_R_Finger12");
    CHECK(tokens.size() == 5 && tokens[0] == "bip" && tokens[2] == "r" && tokens[3] == "finger" && tokens[4] == "12");
}

void TestIk() {
    using namespace mevr::ik;
    double const upper = 0.30;
    double const lower = 0.28;
    Vec3 const shoulder{0.2, 1.4, 0.0};
    Vec3 const pole{0.5, 0.9, 0.2};  // down, out to the right, back

    // Reachable: hand on target, bones keep their lengths, elbow on the pole's side.
    Vec3 const target{0.3, 1.2, -0.4};
    auto const arm = SolveTwoBone(shoulder, target, upper, lower, pole);
    CHECK(arm.reached);
    CHECK(Length(arm.end - target) < 1e-5);
    CHECK(std::abs(Length(arm.mid - shoulder) - upper) < 1e-9);
    CHECK(std::abs(Length(arm.end - arm.mid) - lower) < 1e-5);
    Vec3 const line = Normalize(target - shoulder);
    Vec3 const elbowOffset = (arm.mid - shoulder) - line * Dot(arm.mid - shoulder, line);
    Vec3 const poleOffset = (pole - shoulder) - line * Dot(pole - shoulder, line);
    CHECK(Dot(elbowOffset, poleOffset) > 0.0);

    // Out of reach: a straight arm pointing at the target.
    Vec3 const distant{0.2, 1.4, -2.0};
    auto const straight = SolveTwoBone(shoulder, distant, upper, lower, pole);
    CHECK(!straight.reached);
    CHECK(std::abs(Length(straight.end - shoulder) - (upper + lower)) < 1e-4);
    CHECK(Length(Normalize(straight.end - shoulder) - Normalize(distant - shoulder)) < 1e-6);

    // Pole on the line: still a valid bend (lengths kept).
    auto const degenerate = SolveTwoBone(shoulder, Vec3{0.2, 1.4, -0.4}, upper, lower, Vec3{0.2, 1.4, -1.0});
    CHECK(std::abs(Length(degenerate.mid - shoulder) - upper) < 1e-9);

    // Body yaw: holds inside the deadzone, is dragged along past it.
    BodyYaw body(0.6, 0.0);  // no recentering, to test the deadzone alone
    CHECK(NearD(body.Update(0.0, 0.1), 0.0));
    CHECK(NearD(body.Update(0.5, 0.1), 0.0));
    CHECK(NearD(body.Update(1.0, 0.1), 0.4));
    CHECK(NearD(body.Update(-1.0, 0.1), -0.4));
    BodyYaw easing(0.6, 1.0);  // recenters a fraction per second
    easing.Update(0.0, 0.1);
    double const eased = easing.Update(0.4, 0.5);
    CHECK(eased > 0.0 && eased < 0.4);

    // YawOf matches the OpenXR convention (positive = turned left about +Y).
    XrQuaternionf const left = AxisAngle(0, 1, 0, 90);
    CHECK(NearD(YawOf(left.x, left.y, left.z, left.w), std::numbers::pi / 2.0, 1e-5));
    XrQuaternionf const lookUp = AxisAngle(1, 0, 0, 30);
    CHECK(NearD(YawOf(lookUp.x, lookUp.y, lookUp.z, lookUp.w), 0.0, 1e-5));
    // Turned 30 degrees left, then looking straight down or up: still 30 degrees, from the up vector.
    for (double pitch : {-90.0, -89.0, 89.0, 90.0}) {
        double const yaw = std::numbers::pi / 6.0;
        XrQuaternionf const qy = AxisAngle(0, 1, 0, 30);
        XrQuaternionf const qp = AxisAngle(1, 0, 0, pitch);
        XrQuaternionf const q{  // qy * qp
            qy.w * qp.x + qy.x * qp.w + qy.y * qp.z - qy.z * qp.y,
            qy.w * qp.y - qy.x * qp.z + qy.y * qp.w + qy.z * qp.x,
            qy.w * qp.z + qy.x * qp.y - qy.y * qp.x + qy.z * qp.w,
            qy.w * qp.w - qy.x * qp.x - qy.y * qp.y - qy.z * qp.z,
        };
        CHECK(NearD(YawOf(q.x, q.y, q.z, q.w), yaw, 1e-4));
    }

    // Zero-length bones don't produce NaNs.
    auto const collapsed = SolveTwoBone(shoulder, target, 0.0, lower, pole);
    CHECK(std::isfinite(collapsed.mid.x) && std::isfinite(collapsed.end.x));

    // Upper body: shoulders level and symmetric about the neck, below and behind the head.
    auto const torso = EstimateUpperBody(Vec3{0.0, 1.7, 0.0}, 0.0);
    CHECK(NearD(torso.leftShoulder.y, torso.rightShoulder.y));
    CHECK(torso.rightShoulder.x > 0.0 && torso.leftShoulder.x < 0.0);
    CHECK(NearD(torso.rightShoulder.x, -torso.leftShoulder.x));
    CHECK(torso.neck.y < 1.7 && torso.neck.z > 0.0);  // forward is -Z, so behind is +Z
    auto const turned = EstimateUpperBody(Vec3{0.0, 1.7, 0.0}, std::numbers::pi / 2.0);  // facing left (-X)
    CHECK(NearD(turned.forward.x, -1.0, 1e-9) && NearD(turned.right.z, -1.0, 1e-9));
    Vec3 const elbowHint = ElbowPole(torso, +1);
    CHECK(elbowHint.y < torso.rightShoulder.y && elbowHint.x > torso.rightShoulder.x);
}

mevr::ik::Quat AxisAngleQ(double x, double y, double z, double degrees) {
    double const half = degrees * std::numbers::pi / 360.0;
    double const s = std::sin(half) / std::sqrt(x * x + y * y + z * z);
    return {x * s, y * s, z * s, std::cos(half)};
}

bool NearV(mevr::ik::Vec3 a, mevr::ik::Vec3 b, double tolerance = 1e-9) {
    return mevr::ik::Length(a - b) <= tolerance;
}

bool NearT(mevr::ik::Transform const& a, mevr::ik::Transform const& b, double tolerance = 1e-9) {
    return NearV(a.translation, b.translation, tolerance) && mevr::ik::AngleBetween(a.rotation, b.rotation) <= tolerance &&
        std::abs(a.scale - b.scale) <= tolerance;
}

void TestRigid() {
    using namespace mevr::ik;
    // Rotations act as expected and compose right to left.
    Quat const yaw90 = AxisAngleQ(0, 0, 1, 90);
    CHECK(NearV(Rotate(yaw90, {1, 0, 0}), {0, 1, 0}, 1e-12));
    Quat const pitch = AxisAngleQ(0, 1, 0, 30);
    Vec3 const v{0.3, -1.2, 2.5};
    CHECK(NearV(Rotate(yaw90 * pitch, v), Rotate(yaw90, Rotate(pitch, v)), 1e-12));
    CHECK(NearV(Rotate(yaw90 * Conjugate(yaw90), v), v, 1e-12));
    // FromTo, including opposite directions.
    for (auto const& [a, b] : {std::pair<Vec3, Vec3>{{1, 0, 0}, {0, 0, 1}}, {{1, 2, 3}, {-2, 0.5, 1}}, {{0, 1, 0}, {0, -1, 0}}}) {
        CHECK(NearV(Rotate(FromTo(a, b), Normalize(a)), Normalize(b), 1e-9));
    }
    // FromAxes recovers a rotation from its axes, on every branch of the matrix conversion.
    for (Quat const q : {AxisAngleQ(1, 2, 3, 40), AxisAngleQ(1, 0, 0, 179), AxisAngleQ(0, 1, 0, 179), AxisAngleQ(0, 0, 1, 179),
             AxisAngleQ(-1, 1, 0.2, 200), Quat{}}) {
        Quat const back = FromAxes(Rotate(q, {1, 0, 0}), Rotate(q, {0, 1, 0}), Rotate(q, {0, 0, 1}));
        CHECK(AngleBetween(back, q) < 1e-7);
    }
    // Bone atoms: compose, invert, relative.
    Transform const local{AxisAngleQ(1, 1, 0, 25), {3, 4, 5}, 1.0};
    Transform const parent{AxisAngleQ(0, 0, 1, -70), {-10, 2, 7}, 2.0};
    Vec3 const p{1, -2, 0.5};
    CHECK(NearV(Apply(Compose(local, parent), p), Apply(parent, Apply(local, p)), 1e-9));
    CHECK(NearV(Apply(Inverse(parent), Apply(parent, p)), p, 1e-9));
    CHECK(NearT(Compose(Relative(local, parent), parent), local, 1e-9));
    // UE3 FMatrix layout: rows are the images of the axes, row 3 the origin.
    Affine a;
    for (int r = 0; r < 3; ++r) {
        Vec3 const axis = Rotate(parent.rotation, Vec3{r == 0 ? 1.0 : 0.0, r == 1 ? 1.0 : 0.0, r == 2 ? 1.0 : 0.0}) * parent.scale;
        a.m[r][0] = axis.x;
        a.m[r][1] = axis.y;
        a.m[r][2] = axis.z;
    }
    a.m[3][0] = parent.translation.x;
    a.m[3][1] = parent.translation.y;
    a.m[3][2] = parent.translation.z;
    CHECK(NearV(TransformPoint(a, p), Apply(parent, p), 1e-9));
    auto const inverse = InverseAffine(a);
    CHECK(inverse.has_value() && NearV(TransformPoint(*inverse, TransformPoint(a, p)), p, 1e-9));
    auto const rotation = RotationOf(a);
    CHECK(rotation.has_value() && AngleBetween(*rotation, parent.rotation) < 1e-7);
    Affine mirrored = a;
    for (int c = 0; c < 3; ++c) {
        mirrored.m[0][c] = -mirrored.m[0][c];
    }
    CHECK(!RotationOf(mirrored).has_value());
    Affine stretched = a;
    for (int c = 0; c < 3; ++c) {
        stretched.m[1][c] *= 1.5;
    }
    CHECK(!RotationOf(stretched).has_value());
    Affine singular = a;
    for (int c = 0; c < 3; ++c) {
        singular.m[2][c] = 0.0;
    }
    CHECK(!InverseAffine(singular).has_value());
}

// OpenXR orientations as UE3 rotations: rotating then mapping equals mapping then rotating.
void TestOrientation() {
    using mevr::engine::ToUnrealOffset;
    using mevr::engine::ToUnrealOrientation;
    using mevr::ik::Vec3;
    XrQuaternionf const samples[] = {AxisAngle(0, 1, 0, 90), AxisAngle(1, 0, 0, 30), AxisAngle(0, 0, 1, 20), {0.2f, -0.5f, 0.4f, 0.74f}};
    XrVector3f const vectors[] = {{0, 0, -1}, {1, 0, 0}, {0.3f, -0.7f, 0.2f}};
    for (int yaw : {0, Units(90), Units(-37)}) {
        for (XrQuaternionf q : samples) {
            double const n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
            q = {static_cast<float>(q.x / n), static_cast<float>(q.y / n), static_cast<float>(q.z / n), static_cast<float>(q.w / n)};
            for (XrVector3f const& v : vectors) {
                Vec3 const turned = mevr::ik::Rotate(mevr::ik::Quat{q.x, q.y, q.z, q.w}, {v.x, v.y, v.z});
                auto const expected = ToUnrealOffset({static_cast<float>(turned.x), static_cast<float>(turned.y), static_cast<float>(turned.z)}, yaw);
                auto const mapped = ToUnrealOffset(v, 0);
                Vec3 const actual = mevr::ik::Rotate(ToUnrealOrientation(q, yaw), {mapped.x, mapped.y, mapped.z});
                CHECK(NearV(actual, {expected.x, expected.y, expected.z}, 1e-3));
            }
        }
    }
    // Turning left in OpenXR (about +Y) turns UE3 forward (+X) to the left (-Y).
    Vec3 const forward = mevr::ik::Rotate(ToUnrealOrientation(AxisAngle(0, 1, 0, 90), 0), {1, 0, 0});
    CHECK(NearV(forward, {0, -1, 0}, 1e-6));
}

void TestArmChains() {
    using mevr::ik::FindArmChain;
    // ME-style names (the LeftWrist / -Swivel bones the AnimTree's limb controls name), with roll
    // and swivel helpers in and beside the chain.
    std::vector<std::string> const me{"Root", "Pelvis", "Spine", "Spine1", "Neck", "Head", "LeftCollar", "LeftShoulder",
        "LeftShoulder-Swivel", "LeftElbow", "LeftWrist", "LeftHandIndex1", "RightCollar", "RightShoulder", "RightShoulderRoll",
        "RightElbow", "RightForearmRoll", "RightWrist", "RightHandIndex1", "LHIK"};
    std::vector<int> const meParents{-1, 0, 1, 2, 3, 4, 3, 6, 6, 7, 9, 10, 3, 12, 13, 13, 15, 15, 17, 17};
    auto const right = FindArmChain(me, meParents, 1);
    CHECK(right && right->upper == 13 && right->fore == 15 && right->hand == 17);
    auto const left = FindArmChain(me, meParents, 0);
    CHECK(left && left->upper == 7 && left->fore == 9 && left->hand == 10);
    // Mixamo: "Shoulder" is the clavicle there; the nearest arm-named ancestor wins.
    std::vector<std::string> const mixamo{"Hips", "Spine", "RightShoulder", "RightArm", "RightForeArm", "RightHand"};
    std::vector<int> const chainParents{-1, 0, 1, 2, 3, 4};
    auto const mx = FindArmChain(mixamo, chainParents, 1);
    CHECK(mx && mx->upper == 3 && mx->fore == 4 && mx->hand == 5);
    // Biped.
    std::vector<std::string> const biped{"Bip01", "Bip01 Spine", "Bip01 L Clavicle", "Bip01 L UpperArm", "Bip01 L Forearm", "Bip01 L Hand"};
    auto const bp = FindArmChain(biped, chainParents, 0);
    CHECK(bp && bp->upper == 3 && bp->fore == 4 && bp->hand == 5);
    CHECK(!FindArmChain(biped, chainParents, 1));  // no right arm
    // Unfamiliar names: the hand's nearest joints.
    std::vector<std::string> const plain{"root", "j1", "j2", "j3", "R_Hand"};
    std::vector<int> const plainParents{-1, 0, 1, 2, 3};
    auto const fallback = FindArmChain(plain, plainParents, 1);
    CHECK(fallback && fallback->upper == 2 && fallback->fore == 3 && fallback->hand == 4);
    // An IK helper named like a hand, listed first, and a prop under the wrist don't win.
    std::vector<std::string> const helpers{"Root", "RightHand_IK", "Spine", "RightShoulder", "RightElbow", "RightWrist", "RightHandProp"};
    auto const real = FindArmChain(helpers, std::vector<int>{-1, 0, 0, 2, 3, 4, 5}, 1);
    CHECK(real && real->upper == 3 && real->fore == 4 && real->hand == 5);
    // A child listed before its parent is rejected (walks could loop).
    CHECK(!FindArmChain(plain, std::vector<int>{-1, 0, 4, 2, 3}, 1));

    // Legs (the seated driver, research/47): LE1's names with the limb controls' swivel and IK bones beside them.
    using mevr::ik::FindLegChain;
    std::vector<std::string> const legs{"Root", "Pelvis", "LeftHip", "LeftHip-Swivel", "LeftKnee", "LeftAnkle", "LeftToe", "LFIK",
        "RightHip", "RightKnee", "RightAnkle", "RFIK"};
    std::vector<int> const legParents{-1, 0, 1, 1, 2, 4, 5, 0, 1, 8, 9, 0};
    auto const leftLeg = FindLegChain(legs, legParents, 0);
    CHECK(leftLeg && leftLeg->upper == 2 && leftLeg->fore == 4 && leftLeg->hand == 5);
    auto const rightLeg = FindLegChain(legs, legParents, 1);
    CHECK(rightLeg && rightLeg->upper == 8 && rightLeg->fore == 9 && rightLeg->hand == 10);
    std::vector<std::string> const mixLegs{"Hips", "LeftUpLeg", "LeftLeg", "LeftFoot"};
    CHECK(!FindLegChain(mixLegs, std::vector<int>{-1, 0, 1, 2}, 0));  // "LeftLeg" alone isn't a knee: no guessing
    std::vector<std::string> const bipLegs{"Bip01", "Bip01 L Thigh", "Bip01 L Calf", "Bip01 L Foot"};
    auto const bip = FindLegChain(bipLegs, std::vector<int>{-1, 0, 1, 2}, 0);
    CHECK(bip && bip->upper == 1 && bip->fore == 2 && bip->hand == 3);
    CHECK(!FindLegChain(bipLegs, std::vector<int>{-1, 0, 1, 2}, 1));
}

void TestArmPose() {
    using namespace mevr::ik;
    // A right arm in UE3-like component axes (X forward, Y right, Z up, centimetres), animated
    // with the elbow bent forward. Each bone's X axis points at its child, rolled arbitrarily.
    Vec3 const shoulder{0, 18, 145};
    Vec3 const elbow{5, 20, 117};
    Vec3 const wrist{25, 20, 105};
    Quat const upperRot = AxisAngleQ(elbow.x - shoulder.x, elbow.y - shoulder.y, elbow.z - shoulder.z, 33) * FromTo({1, 0, 0}, elbow - shoulder);
    Quat const foreRot = AxisAngleQ(wrist.x - elbow.x, wrist.y - elbow.y, wrist.z - elbow.z, -50) * FromTo({1, 0, 0}, wrist - elbow);
    Quat const handRot = AxisAngleQ(0.2, 1, 0.4, 70);
    std::vector<Transform> pose{
        {{}, {0, 0, 0}, 1.0},                                         // 0 root
        {{}, {0, 0, 140}, 1.0},                                       // 1 spine
        {upperRot, shoulder, 1.0},                                    // 2 upper arm
        {upperRot * AxisAngleQ(1, 0, 0, 15), (shoulder + elbow) * 0.5, 1.0},  // 3 upper-arm twist (child of 2)
        {foreRot, elbow, 1.0},                                        // 4 forearm
        {handRot, wrist, 1.0},                                        // 5 hand
        {handRot * AxisAngleQ(0, 0, 1, 20), wrist + Rotate(handRot, {8, 1, 0}), 1.0},  // 6 finger (child of 5)
        {{}, {0, -18, 145}, 1.0},                                     // 7 left shoulder (other branch)
    };
    std::vector<int> const parents{-1, 0, 1, 2, 2, 4, 5, 1};
    ArmChain const chain{2, 4, 5};
    BodyFrame const body;  // X forward, Y right, Z up
    std::vector<Transform> const before = pose;

    // In front of the chest: reachable.
    ArmGoal goal;
    goal.wrist = {35, 10, 130};
    ArmResult const result = PoseArm(pose, parents, chain, 1, body, goal);
    CHECK(result.ok && result.reached);
    CHECK(NearV(pose[5].translation, goal.wrist, 1e-6));
    CHECK(NearV(pose[2].translation, shoulder));  // the shoulder stays
    CHECK(std::abs(Length(pose[4].translation - shoulder) - Length(elbow - shoulder)) < 1e-6);
    CHECK(std::abs(Length(pose[5].translation - pose[4].translation) - Length(wrist - elbow)) < 1e-6);
    // Skinning stays rigid: each bone's offset in its parent's frame is unchanged...
    for (int i : {4, 5}) {
        Vec3 const oldOffset = Apply(Inverse(before[parents[i]]), before[i].translation);
        Vec3 const newOffset = Apply(Inverse(pose[parents[i]]), pose[i].translation);
        CHECK(NearV(oldOffset, newOffset, 1e-6));
    }
    // ...and bones hanging from a segment keep their whole transform relative to it.
    CHECK(NearT(Relative(pose[3], pose[2]), Relative(before[3], before[2]), 1e-9));
    CHECK(NearT(Relative(pose[6], pose[5]), Relative(before[6], before[5]), 1e-9));
    CHECK(NearT(pose[7], before[7], 0.0) && NearT(pose[1], before[1], 0.0) && NearT(pose[0], before[0], 0.0));
    // The elbow stays a hinge: it turns only about the animated bend axis, in the upper arm's frame.
    Quat const oldBend = Relative(before[4], before[2]).rotation;
    Quat const newBend = Relative(pose[4], pose[2]).rotation;
    Quat const change = Normalize(newBend * Conjugate(oldBend));
    Vec3 const changeAxis = Normalize(Vec3{change.x, change.y, change.z});
    Vec3 const hinge = Rotate(Conjugate(upperRot), Normalize(Cross(elbow - shoulder, wrist - elbow)));
    CHECK(Length(Cross(changeAxis, hinge)) < 1e-6);
    // The elbow bends toward the pole: out to the right and down.
    Vec3 const reach = Normalize(goal.wrist - shoulder);
    Vec3 const bend = (pose[4].translation - shoulder) - reach * Dot(pose[4].translation - shoulder, reach);
    CHECK(Dot(bend, ElbowPoleDirection(goal.wrist - shoulder, body, 1)) > 0.0);
    // Solving again from the result changes nothing.
    std::vector<Transform> const solved = pose;
    CHECK(PoseArm(pose, parents, chain, 1, body, goal).ok);
    for (std::size_t i = 0; i < pose.size(); ++i) {
        CHECK(NearT(pose[i], solved[i], 1e-7));
    }

    // A hand rotation goal: the hand takes it, the finger follows the hand.
    pose = before;
    goal.hasRotation = true;
    goal.rotation = AxisAngleQ(0, 1, 0, -40);
    CHECK(PoseArm(pose, parents, chain, 1, body, goal).ok);
    CHECK(AngleBetween(pose[5].rotation, goal.rotation) < 1e-9 && NearV(pose[5].translation, goal.wrist, 1e-6));
    CHECK(NearT(Relative(pose[6], pose[5]), Relative(before[6], before[5]), 1e-9));

    // Out of reach: a straight arm pointing at the target.
    pose = before;
    goal = {};
    goal.wrist = {200, 18, 145};
    ArmResult const outOfReach = PoseArm(pose, parents, chain, 1, body, goal);
    double const armLength = Length(elbow - shoulder) + Length(wrist - elbow);
    CHECK(outOfReach.ok && !outOfReach.reached);
    CHECK(std::abs(Length(pose[5].translation - shoulder) - armLength) < 1e-4);
    CHECK(NearV(Normalize(pose[5].translation - shoulder), Normalize(goal.wrist - shoulder), 1e-6));

    // A straight animated arm (no bend plane) still solves cleanly.
    pose = before;
    pose[5].translation = elbow + Normalize(elbow - shoulder) * Length(wrist - elbow);
    pose[6].translation = pose[5].translation + Vec3{1, 0, 0};
    goal.wrist = {30, 15, 125};
    ArmResult const fromStraight = PoseArm(pose, parents, chain, 1, body, goal);
    CHECK(fromStraight.ok && NearV(pose[5].translation, goal.wrist, 1e-6));
    for (Transform const& t : pose) {
        CHECK(std::isfinite(t.translation.x) && std::isfinite(t.rotation.w));
    }

    // Failures write nothing.
    pose = before;
    goal.wrist = {std::nan(""), 0, 0};
    CHECK(!PoseArm(pose, parents, chain, 1, body, goal).ok);
    goal.wrist = {35, 10, 130};
    CHECK(!PoseArm(pose, parents, ArmChain{4, 2, 5}, 1, body, goal).ok);  // out of order
    CHECK(!PoseArm(pose, parents, ArmChain{2, 4, 7}, 1, body, goal).ok);  // not one branch
    for (std::size_t i = 0; i < pose.size(); ++i) {
        CHECK(NearT(pose[i], before[i], 0.0));
    }

    // The pole: out and down for a forward reach, perpendicular to it, mirrored for the left arm.
    Vec3 const poleRight = ElbowPoleDirection({1, 0, 0}, body, 1);
    Vec3 const poleLeft = ElbowPoleDirection({1, 0, 0}, body, 0);
    CHECK(poleRight.y > 0.0 && poleRight.z < 0.0 && std::abs(poleRight.x) < 1e-9);
    CHECK(poleLeft.y < 0.0 && poleLeft.z < 0.0);
    Vec3 const overhead = ElbowPoleDirection({0, 0, 1}, body, 1);
    CHECK(std::abs(overhead.z) < 1e-9 && NearD(Length(overhead), 1.0));

    // A given pole: the middle joint bends toward it (a seated leg's knee up and forward), the end still on the target.
    pose = before;
    goal = {};
    goal.wrist = {35, 10, 130};
    goal.hasPole = true;
    goal.pole = {0, 0, 1};
    CHECK(PoseArm(pose, parents, chain, 1, body, goal).ok);
    CHECK(NearV(pose[5].translation, goal.wrist, 1e-6));
    Vec3 const toward = Normalize(goal.wrist - shoulder);
    Vec3 const bent = (pose[4].translation - shoulder) - toward * Dot(pose[4].translation - shoulder, toward);
    Vec3 const upAcross = Normalize(goal.pole - toward * Dot(goal.pole, toward));
    CHECK(Dot(Normalize(bent), upAcross) > 0.999);
}

// Out of reach, the arm stretches up to 1.25x (Overlord) so the hand lands on the target.
void TestArmStretch() {
    using namespace mevr::ik;
    Vec3 const shoulder{0, 18, 145};
    std::vector<Transform> const before{
        {{}, {0, 0, 140}, 1.0},
        {FromTo({1, 0, 0}, {0.2, 0, -1}), shoulder, 1.0},
        {FromTo({1, 0, 0}, {1, 0, -0.3}), {5, 18, 117}, 1.0},
        {{}, {25, 18, 111}, 1.0},
    };
    std::vector<int> const parents{-1, 0, 1, 2};
    ArmChain const chain{1, 2, 3};
    double const length = Length(before[2].translation - shoulder) + Length(before[3].translation - before[2].translation);
    ArmGoal goal;
    goal.maxStretch = kMaxArmStretch;
    // 1.2 arm lengths ahead: reached, both segments 1.2x.
    std::vector<Transform> pose = before;
    goal.wrist = shoulder + Vec3{1, 0, 0} * (1.2 * length);
    ArmResult const stretched = PoseArm(pose, parents, chain, 1, BodyFrame{}, goal);
    CHECK(stretched.ok && stretched.reached && NearD(stretched.stretch, 1.2, 1e-3));
    CHECK(NearV(pose[3].translation, goal.wrist, 1e-6));
    double const upper = Length(pose[2].translation - shoulder), lower = Length(pose[3].translation - pose[2].translation);
    CHECK(NearD(upper / Length(before[2].translation - shoulder), lower / Length(before[3].translation - before[2].translation), 1e-6));
    // 1.4 arm lengths: capped at 1.25x, a straight arm pointing at it.
    pose = before;
    goal.wrist = shoulder + Vec3{1, 0, 0} * (1.4 * length);
    ArmResult const capped = PoseArm(pose, parents, chain, 1, BodyFrame{}, goal);
    CHECK(capped.ok && !capped.reached && NearD(capped.stretch, kMaxArmStretch, 1e-9));
    CHECK(NearD(Length(pose[3].translation - shoulder), 1.25 * length, 1e-3));
    // No stretch asked (the default) or within reach: lengths unchanged.
    pose = before;
    goal.maxStretch = 1.0;
    goal.wrist = shoulder + Vec3{1, 0, 0} * (1.2 * length);
    CHECK(PoseArm(pose, parents, chain, 1, BodyFrame{}, goal).stretch == 1.0);
    CHECK(NearD(Length(pose[3].translation - shoulder), length, 1e-4));
    pose = before;
    goal.maxStretch = kMaxArmStretch;
    goal.wrist = shoulder + Vec3{0.5, 0, -0.5} * (0.6 * length);
    CHECK(PoseArm(pose, parents, chain, 1, BodyFrame{}, goal).stretch == 1.0);
}

// A UE3-like upper body (X forward, Y right, Z up, units ~cm): legs hang from the pelvis, the
// spine from it too; clavicles, neck and arms from the top of the spine.
struct TorsoRig {
    std::vector<std::string> names{"Root", "Pelvis", "LowerBack", "Chest", "Chest2", "LeftCollar", "RightCollar", "Neck",
        "Head", "LeftShoulder", "LeftElbow", "LeftWrist", "RightShoulder", "RightElbow", "RightWrist", "Eye_Left",
        "Eye_Right", "LeftHip"};
    std::vector<int> parents{-1, 0, 1, 2, 3, 4, 4, 4, 7, 5, 9, 10, 6, 12, 13, 8, 8, 1};
    std::vector<mevr::ik::Transform> pose;
    TorsoRig() {
        using mevr::ik::Vec3;
        std::vector<Vec3> const at{{0, 0, 0}, {0, 0, 100}, {0, 0, 105}, {0, 0, 120}, {0, 0, 135}, {0, -5, 145}, {0, 5, 145},
            {0, 0, 150}, {0, 0, 165}, {0, -18, 145}, {2, -18, 117}, {12, -16, 95}, {0, 18, 145}, {2, 18, 117}, {12, 16, 95},
            {8, -3, 170}, {8, 3, 170}, {0, -10, 90}};
        for (std::size_t i = 0; i < at.size(); ++i) {
            pose.push_back({AxisAngleQ(0.3, 1, 0.2, 10.0 * static_cast<double>(i)), at[i], 1.0});
        }
    }
};

void TestTorsoPose() {
    using namespace mevr::ik;
    TorsoRig rig;
    auto const left = FindArmChain(rig.names, rig.parents, 0);
    auto const right = FindArmChain(rig.names, rig.parents, 1);
    CHECK(left && right);
    auto const chain = FindTorsoChain(rig.names, rig.parents, *left, *right);
    CHECK(chain.has_value());
    CHECK(chain->spine == (std::vector<int>{2, 3, 4}));
    CHECK(chain->collars[0] == 5 && chain->collars[1] == 6);
    BodyFrame const body;
    std::vector<Transform> const before = rig.pose;
    auto const mid = [](std::vector<Transform> const& p) { return (p[9].translation + p[12].translation) * 0.5; };
    auto const eyes = [](std::vector<Transform> const& p) { return (p[15].translation + p[16].translation) * 0.5; };

    // Already there: nothing moves.
    TorsoGoal goal;
    goal.reference = {15, 16};
    goal.head = eyes(before);
    goal.forward = {1, 0, 0};
    std::vector<Transform> pose = before;
    TorsoResult r = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
    CHECK(r.ok && !r.limited && r.bonesWritten > 0);
    for (std::size_t i = 0; i < pose.size(); ++i) {
        CHECK(NearT(pose[i], before[i], 1e-6));
    }

    // A pose the spine can reach: the upper body turned 20 degrees right and leaned 15 forward
    // about the lowest spine joint. The shoulders land there and face the new way; the legs and
    // the pelvis stay; everything above the spine moves rigidly.
    Vec3 const pivot = before[2].translation;
    Quat const turn = Normalize(AxisAngleQ(0, 1, 0, 15) * AxisAngleQ(0, 0, 1, 20));
    goal.head = pivot + Rotate(turn, eyes(before) - pivot);
    goal.forward = Rotate(AxisAngleQ(0, 0, 1, 20), {1, 0, 0});
    Vec3 const expected = pivot + Rotate(turn, mid(before) - pivot);
    pose = before;
    r = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
    CHECK(r.ok && !r.limited);
    CHECK(Length(mid(pose) - expected) < 1.0);
    CHECK(Length(r.wantedShoulders - expected) < 1.0);
    CHECK(std::acos(std::clamp(Dot(r.facing, goal.forward), -1.0, 1.0)) * 180.0 / std::numbers::pi < 2.0);
    CHECK(NearD(r.twistDegrees, 20.0, 1e-6));
    for (int i : {0, 1, 2, 17}) {
        CHECK(NearV(pose[i].translation, before[i].translation, 1e-9));
    }
    CHECK(NearT(pose[0], before[0], 0.0) && NearT(pose[1], before[1], 0.0) && NearT(pose[17], before[17], 0.0));
    for (int i : {5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}) {
        CHECK(NearT(Relative(pose[i], pose[4]), Relative(before[i], before[4]), 1e-6));
    }
    CHECK(NearD(Length(pose[13].translation - pose[12].translation), Length(before[13].translation - before[12].translation), 1e-9));

    // Too far: the bend stops at its limit, toward the goal.
    pose = before;
    goal.head = eyes(before) + Vec3{100, 0, -60};
    goal.forward = {1, 0, 0};
    r = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
    CHECK(r.ok && r.limited && r.bendDegrees <= 35.0 + 1e-6 && r.bendDegrees > 30.0);
    CHECK(mid(pose).x > mid(before).x + 20.0);
    // Facing backwards: the twist stops at 60 degrees.
    pose = before;
    goal.head = eyes(before);
    goal.forward = {-1, 0.01, 0};
    r = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
    CHECK(r.ok && r.limited && NearD(std::abs(r.twistDegrees), 60.0, 1e-6));

    // Failures write nothing.
    pose = before;
    goal.reference = {-1, -1};
    CHECK(!PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal).ok);
    goal.reference = {17, -1};  // a leg isn't above the spine
    CHECK(!PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal).ok);
    goal.reference = {8, -1};
    goal.head = {std::nan(""), 0, 0};
    CHECK(!PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal).ok);
    for (std::size_t i = 0; i < pose.size(); ++i) {
        CHECK(NearT(pose[i], before[i], 0.0));
    }

    // The clavicle shrugs toward a hand target far above, within its limit; a near one: nothing.
    pose = before;
    double const shrug = PoseCollar(pose, rig.parents, 6, *right, {0, 18, 250});
    CHECK(shrug > 1.0 && shrug <= 15.0 + 1e-9);
    CHECK(pose[12].translation.z > before[12].translation.z + 0.5);
    CHECK(NearT(pose[9], before[9], 0.0));
    CHECK(NearT(Relative(pose[14], pose[6]), Relative(before[14], before[6]), 1e-9));
    pose = before;
    CHECK(PoseCollar(pose, rig.parents, 6, *right, {20, 18, 120}) == 0.0);

    // A fraction of a turn: the same axis, that part of the angle.
    Quat const half = Fraction(AxisAngleQ(0, 0, 1, 90), 0.5);
    CHECK(AngleBetween(half, AxisAngleQ(0, 0, 1, 45)) < 1e-9);
    CHECK(AngleBetween(Fraction(Quat{0, 0, 0, -1}, 0.5), Quat{}) < 1e-9);
}

// LE1's camera hook bones (research/18): found by name, outside what the torso and arms write, and
// GetCameraLocation's formula.
void TestCameraHook() {
    using namespace mevr::ik;
    std::vector<std::string> const names{"God", "Root", "Pelvis", "CAMERA", "Camera_End", "Godot", "camera"};
    CHECK(FindCameraHookBones(names) == (std::vector<int>{0, 3, 6}));
    CHECK(FindCameraHookBones(std::vector<std::string>{}).empty());

    // A torso rig with a root above it and a Camera bone beside Root, as on Shepard (God > Root,
    // God > Camera): the spine, the clavicles and the arms never reach it, and a full solve
    // leaves it where it was.
    TorsoRig rig;
    std::vector<std::string> names2{"God"};
    std::vector<int> parents{-1};
    std::vector<Transform> pose{{AxisAngleQ(0, 0, 1, 5), {0, 0, 0}, 1.0}};
    for (std::size_t i = 0; i < rig.names.size(); ++i) {
        names2.push_back(rig.names[i]);
        parents.push_back(rig.parents[i] + 1);
        pose.push_back(rig.pose[i]);
    }
    names2.push_back("Camera");
    parents.push_back(0);
    pose.push_back({AxisAngleQ(0, 1, 0, 30), {5, 0, 170}, 1.0});
    int const camera = static_cast<int>(names2.size()) - 1;
    auto const left = FindArmChain(names2, parents, 0);
    auto const right = FindArmChain(names2, parents, 1);
    CHECK(left && right);
    auto const chain = FindTorsoChain(names2, parents, *left, *right);
    CHECK(chain.has_value());
    std::vector<int> const hooks = FindCameraHookBones(names2);
    CHECK(hooks == (std::vector<int>{0, camera}));
    std::vector<int> const roots{chain->spine.front(), chain->collars[0], chain->collars[1], left->upper, right->upper};
    CHECK(InSubtrees(parents, roots, hooks).empty());
    CHECK(InSubtrees(parents, std::vector<int>{0}, hooks) == hooks);  // a whole-body move would reach both
    CHECK(InSubtrees(parents, std::vector<int>{1}, hooks).empty());   // Root's subtree: not them
    CHECK(InSubtrees(parents, roots, std::vector<int>{left->hand, -1, 999}) == (std::vector<int>{left->hand}));
    std::vector<Transform> const before = pose;
    TorsoGoal goal;
    goal.reference = {16, 17};  // the eyes, shifted by the God bone in front
    goal.head = (before[16].translation + before[17].translation) * 0.5 + Vec3{40, 10, -30};
    goal.forward = Rotate(AxisAngleQ(0, 0, 1, 40), {1, 0, 0});
    TorsoResult const r = PoseTorso(pose, parents, *chain, *left, *right, BodyFrame{}, goal);
    CHECK(r.ok && r.bonesWritten > 0);
    CHECK(NearT(pose[camera], before[camera], 0.0) && NearT(pose[0], before[0], 0.0));
    CHECK(Length(pose[left->hand].translation - before[left->hand].translation) > 1.0);

    // GetCameraLocation: the hook plus HookOffset turned by yaw only, minus Offset turned by
    // pitch and yaw. Level, facing +X: the combat camera's defaults.
    double const quarter = std::numbers::pi / 2.0;
    CHECK(NearV(CameraFromHook({0, 0, 0}, {-30, 20, 90}, {80, -44, 15}, 0.0, 0.0), {-110, 64, 75}, 1e-9));
    CHECK(NearV(CameraFromHook({1, 2, 3}, {-30, 20, 90}, {80, -44, 15}, 0.0, quarter), Vec3{1, 2, 3} + Vec3{-64, -110, 75}, 1e-9));
    // Looking straight up: Offset's forward goes up, HookOffset stays level.
    CHECK(NearV(CameraFromHook({0, 0, 0}, {10, 0, 0}, {10, 0, 0}, quarter, 0.0), {10, 0, -10}, 1e-9));
    // In the view's level axes: facing +Y, +Y is forward and -X is right.
    CHECK(NearV(InViewAxes({0, 5, 0}, quarter), {5, 0, 0}, 1e-9));
    CHECK(NearV(InViewAxes({-5, 0, 2}, quarter), {0, 5, 2}, 1e-9));
    CHECK(NearV(InViewAxes({3, 4, 0}, 0.0), {3, 4, 0}, 1e-12));

    // The log's change test.
    CameraModeKey const a{1, 7, {-30, 20, 90}, {80, -44, 15}};
    CameraModeKey b = a;
    CHECK(!CameraModeChanged(a, b));
    b.offset.x += 0.4;
    CHECK(!CameraModeChanged(a, b));
    b.offset.x += 0.2;
    CHECK(CameraModeChanged(a, b));
    b = a;
    b.hookOffset.z -= 45;  // crouch
    CHECK(CameraModeChanged(a, b));
    b = a;
    b.mode = 2;
    CHECK(CameraModeChanged(a, b));
    b = a;
    b.hookName = 8;
    CHECK(CameraModeChanged(a, b));
}

// The body under the player (research/29): an offline replay of the torso on Shepard's layout (God >
// Root > Pelvis > spine and legs; God > Camera) for the cases the user reported ("turning my head and
// walking ... as if my shoulders are in a different location"): the old solve (spine alone) against
// the new one (the whole body turns and steps under the view, core/ik/BodyFollow + TorsoGoal::body).
struct BodyRig {
    std::vector<std::string> names{"God"};
    std::vector<int> parents{-1};
    std::vector<mevr::ik::Transform> pose{{mevr::ik::Quat{}, {0, 0, 0}, 1.0}};
    int camera = -1;
    BodyRig() {
        TorsoRig rig;
        for (std::size_t i = 0; i < rig.names.size(); ++i) {
            names.push_back(rig.names[i]);
            parents.push_back(rig.parents[i] + 1);
            pose.push_back(rig.pose[i]);
        }
        names.push_back("Camera");
        parents.push_back(0);
        pose.push_back({AxisAngleQ(0, 1, 0, 30), {5, 0, 170}, 1.0});
        camera = static_cast<int>(names.size()) - 1;
    }
};

// The idle sway (research/72, 2026-11-14): LE1's idle animation moves Root (at hip height) in the mesh's space with the feet
// planted. The body follower's slide puts Root under the view, so the hips stay and the feet slid the other way; standing
// still, the torso's feet correction puts them back where the animation planted them.
void TestIdleSway() {
    using namespace mevr::ik;
    BodyRig rig;
    auto const left = FindArmChain(rig.names, rig.parents, 0);
    auto const right = FindArmChain(rig.names, rig.parents, 1);
    auto const chain = FindTorsoChain(rig.names, rig.parents, *left, *right);
    CHECK(left && right && chain);
    int const root = 1, head = 9;
    rig.names.push_back("LeftAnkle");
    rig.parents.push_back(root);
    rig.pose.push_back({Quat{}, {0, -10, 9}, 1.0});
    int const ankle = static_cast<int>(rig.names.size()) - 1;
    Vec3 const rest = rig.pose[root].translation;
    // The animation's sway: Root and everything under it 3 forward and 6 to the side, the ankle planted (moved back).
    std::vector<Transform> swayed = rig.pose;
    Vec3 const sway{3, 6, 0};
    for (int i = 0; i < static_cast<int>(swayed.size()); ++i) {
        if (!InSubtrees(rig.parents, std::vector<int>{root}, std::vector<int>{i}).empty()) {
            swayed[static_cast<std::size_t>(i)].translation = swayed[static_cast<std::size_t>(i)].translation + sway;
        }
    }
    swayed[static_cast<std::size_t>(ankle)].translation = rig.pose[static_cast<std::size_t>(ankle)].translation;
    BodyFrame const body;
    TorsoGoal goal;
    goal.reference = {head, -1};
    goal.head = swayed[head].translation;
    goal.forward = {1, 0, 0};
    goal.body = root;
    goal.bodyTurns = false;
    goal.bodyMoves = true;
    goal.bodyAt = rest;                  // the player's feet under the view: where Root rests
    goal.maxBodyShift = 75.0;
    goal.maxTwistDegrees = 30.0;
    goal.bodyRest = rest;
    goal.maxPlant = 20.0;
    // Standing still: Root back at rest, the foot slid by -sway, and the correction is +sway: it stands where it was planted.
    goal.plantWeight = 1.0;
    std::vector<Transform> pose = swayed;
    TorsoResult const still = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
    CHECK(still.ok && NearD(still.bodySway, Length(sway), 1e-9) && Length(still.feetCorrection - sway) < 1e-9);
    CHECK(Length(pose[root].translation - rest) < 1e-9);
    CHECK(Length(pose[ankle].translation + still.feetCorrection - rig.pose[ankle].translation) < 1e-9);
    CHECK(NearT(pose[0], swayed[0], 0.0) && NearT(pose[rig.camera], swayed[rig.camera], 0.0));
    // Starting to move: half; the cap; moving or no slide: none.
    goal.plantWeight = 0.5;
    pose = swayed;
    CHECK(Length(PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal).feetCorrection - sway * 0.5) < 1e-9);
    goal.plantWeight = 1.0;
    goal.maxPlant = 4.0;
    pose = swayed;
    TorsoResult const capped = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
    CHECK(NearD(Length(capped.feetCorrection), 4.0, 1e-9) && Dot(capped.feetCorrection, sway) > 0.0);
    goal.maxPlant = 20.0;
    goal.plantWeight = 0.0;
    pose = swayed;
    CHECK(Length(PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal).feetCorrection) == 0.0);
    goal.plantWeight = 1.0;
    goal.bodyMoves = false;
    pose = swayed;
    CHECK(Length(PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal).feetCorrection) == 0.0);
    // The body turned (the hips taking what the spine can't): the correction turns with it.
    goal.bodyMoves = true;
    goal.bodyTurns = true;
    goal.forward = Rotate(AxisAngleQ(0, 0, 1, 90.0), {1, 0, 0});
    pose = swayed;
    TorsoResult const turned = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
    CHECK(turned.ok && std::abs(turned.bodyTurnDegrees) > 1.0);
    CHECK(Length(turned.feetCorrection - Rotate(AxisAngleQ(0, 0, 1, turned.bodyTurnDegrees), sway)) < 1e-6);
}

void TestBodyFollow() {
    using namespace mevr::ik;
    BodyRig rig;
    auto const left = FindArmChain(rig.names, rig.parents, 0);
    auto const right = FindArmChain(rig.names, rig.parents, 1);
    CHECK(left && right);
    auto const chain = FindTorsoChain(rig.names, rig.parents, *left, *right);
    CHECK(chain.has_value());
    int const pelvis = 2, hip = 18, head = 9;
    CHECK(chain->spine.front() == 3 && rig.parents[3] == pelvis);
    std::vector<int> const hooks = FindCameraHookBones(rig.names);
    CHECK(InSubtrees(rig.parents, std::vector<int>{pelvis}, hooks).empty());  // a whole-body move never reaches them
    std::vector<Transform> const before = rig.pose;
    BodyFrame const body;
    auto const yawOf = [](Vec3 v) { return std::atan2(v.y, v.x) * 180.0 / std::numbers::pi; };
    auto const facingError = [&](TorsoResult const& r, Vec3 wanted) { return std::abs(std::remainder(yawOf(r.facing) - yawOf(wanted), 360.0)); };
    auto const mid = [&](std::vector<Transform> const& p) { return (p[left->upper].translation + p[right->upper].translation) * 0.5; };

    // 1. The pawn faces away from the player. Explore mode turns Shepard to where the stick runs (with
    // moveFollowsHead: the head's yaw plus the stick's angle), so backing up turns him 180 degrees from the
    // player and strafing 90; standing, he keeps the last way he ran. The old spine twist stops at 60
    // degrees: the shoulders stay 120 / 30 degrees off the player's.
    for (double const away : {90.0, 180.0, -135.0}) {
        Vec3 const wanted = Rotate(AxisAngleQ(0, 0, 1, away - (away == 180.0 ? 0.5 : 0.0)), {1, 0, 0});
        TorsoGoal goal;
        goal.reference = {head, -1};
        goal.head = before[head].translation;
        goal.forward = wanted;
        std::vector<Transform> pose = before;
        TorsoResult const old = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
        CHECK(old.ok && old.limited && facingError(old, wanted) > std::abs(away) - 61.0);
        goal.body = pelvis;
        goal.maxTwistDegrees = 30.0;
        pose = before;
        TorsoResult const now = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
        CHECK(now.ok && facingError(now, wanted) < 2.0);
        CHECK(std::abs(now.twistDegrees) <= 30.0 + 1e-6 && std::abs(now.bodyTurnDegrees) > std::abs(away) - 32.0);
        CHECK(now.firstBone == pelvis);
        // The legs went with the hips (rigidly), Root, God and Camera didn't move at all.
        CHECK(NearT(Relative(pose[hip], pose[pelvis]), Relative(before[hip], before[pelvis]), 1e-6));
        CHECK(NearT(pose[0], before[0], 0.0) && NearT(pose[1], before[1], 0.0) && NearT(pose[rig.camera], before[rig.camera], 0.0));
    }

    // 1b. The right stick's turn standing, a full circle and more, with a pawn that doesn't turn (ME3's; the owner, 2026-11-26:
    // the hands "reset" every few seconds of a turn). Without the last turn the short side flips at 180 degrees: the body jumps
    // 60 degrees and the twist changes sign. With it the body goes on turning the way it went, 5 degrees a tick at most.
    for (bool const remember : {false, true}) {
        TorsoGoal goal;
        goal.reference = {head, -1};
        goal.head = before[head].translation;
        goal.body = pelvis;
        goal.maxTwistDegrees = 30.0;
        double lastTurn = 0.0, biggestStep = 0.0;
        bool twistFlipped = false;
        double lastTwist = 0.0;
        for (double view = 0.0; view <= 420.0; view += 5.0) {
            goal.forward = Rotate(AxisAngleQ(0, 0, 1, view), {1, 0, 0});
            goal.lastBodyTurnDegrees = remember ? lastTurn : std::numeric_limits<double>::quiet_NaN();
            std::vector<Transform> pose = before;
            TorsoResult const r = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
            CHECK(r.ok && facingError(r, goal.forward) < 2.0);
            biggestStep = (std::max)(biggestStep, std::abs(std::remainder(r.bodyTurnDegrees - lastTurn, 360.0)));
            twistFlipped = twistFlipped || (view > 40.0 && lastTwist * r.twistDegrees < 0.0);
            lastTurn = r.bodyTurnDegrees;
            lastTwist = r.twistDegrees;
        }
        CHECK(remember ? biggestStep <= 5.0 + 1e-6 && !twistFlipped : biggestStep > 50.0 && twistFlipped);
    }

    // 2. The view isn't where the animation put Shepard's head: Halcyon's camera hangs off the animated
    // `Camera` bone plus per-state offsets, and wandered -21..+25 units forward of the head bone within
    // minutes (LE1MEVR.log, 2026-10-23 00:14-00:18). The hands are mapped from the view, so the old relative
    // goal (Shepard's eyes moved as far as the headset moved: here not at all) left his shoulders 25 units
    // behind the player's. Now the feet go under the view and his head to the head's pivot.
    {
        Vec3 const view = before[head].translation + Vec3{25, 4, 0};
        TorsoGoal goal;
        goal.reference = {head, -1};
        goal.relative = true;
        goal.head = {};  // the headset at the recenter point
        goal.forward = {1, 0, 0};
        std::vector<Transform> pose = before;
        TorsoResult const old = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
        CHECK(old.ok && Length(old.newReference - view) > 24.0);
        goal.relative = false;
        goal.head = view;
        goal.body = pelvis;
        goal.bodyMoves = true;
        goal.bodyAt = before[pelvis].translation + Vec3{25, 4, 0};  // the feet under the head (at rest)
        goal.maxBodyShift = 75.0;
        goal.maxTwistDegrees = 30.0;
        pose = before;
        TorsoResult const now = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
        CHECK(now.ok && !now.shiftLimited && Length(now.newReference - view) < 1.0);
        CHECK(NearD(Length(now.bodyShift), std::hypot(25.0, 4.0), 1e-9) && now.bendDegrees < 2.0);
        CHECK(Length(mid(pose) - (mid(before) + Vec3{25, 4, 0})) < 1.5);
        CHECK(NearT(pose[rig.camera], before[rig.camera], 0.0) && NearT(pose[0], before[0], 0.0) && NearT(pose[1], before[1], 0.0));
        // A slide past its limit stops there (logged as capped), along the way.
        goal.bodyAt = before[pelvis].translation + Vec3{100, 0, 30};
        goal.maxBodyShift = 50.0;
        pose = before;
        TorsoResult const capped = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
        CHECK(capped.ok && capped.shiftLimited && NearD(Length(capped.bodyShift), 50.0, 1e-9) && capped.bodyShift.z == 0.0);
        CHECK(NearD(Length(capped.wantedBodyShift), 100.0, 1e-9));
        // A body drawn away from its pawn (research/69: the script has Shepard's actor elsewhere): no limit, and lifted
        // by the floors' difference.
        goal.bodyAt = before[pelvis].translation + Vec3{2000, -300, 0};
        goal.head = before[head].translation + Vec3{2000, -300, 120};
        goal.maxBodyShift = 1e9;
        goal.bodyRise = 120.0;
        pose = before;
        TorsoResult const away = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
        CHECK(away.ok && !away.shiftLimited && NearD(away.bodyShift.x, 2000.0, 1e-6) && NearD(away.bodyShift.y, -300.0, 1e-6) &&
              NearD(away.bodyShift.z, 120.0, 1e-6));
        CHECK(Length(mid(pose) - (mid(before) + Vec3{2000, -300, 120})) < 2.0);
        CHECK(NearT(pose[rig.camera], before[rig.camera], 0.0) && NearT(pose[0], before[0], 0.0));
        // The body bone must hang below the skeleton's root and above the spine.
        goal.body = 0;
        CHECK(!PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal).ok);
        goal.body = hip;
        CHECK(!PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal).ok);
    }

    // 3. A physical step: the head 0.6 m forward over a second (100 units per meter, life-size). The old
    // solve leans the spine (35 degrees at most) about LowerBack: Shepard bends over and his head stays
    // short of the view. Now the feet follow the head (core/ik/BodyFollow): the body steps, the spine
    // leans the last leanRadius, and the lean settles once the head stops.
    {
        double const unitsPerMeter = 100.0;
        BodyFollow follow;
        FollowState state;
        int const steps = 90;
        for (int i = 0; i <= steps; ++i) {
            FollowInput in;
            in.pivot = {0.0, 1.6, -0.6 * i / steps};  // -Z is forward in tracking space
            in.deltaSeconds = 1.0 / 90.0;
            in.haveRecenters = true;
            state = follow.Update(in);
            CHECK(state.anchored == (i == 0 ? FollowAnchor::Start : FollowAnchor::None));
        }
        CHECK(NearD(std::hypot(state.lean.x, state.lean.z), 0.20, 0.02));  // leaning at the radius while walking
        CHECK(NearD(state.feet.z, -0.4, 0.03));
        // Tracking -Z is the body's +X here: the view (Shepard's head at rest plus the step) and the feet.
        Vec3 const view = before[head].translation + Vec3{0.6 * unitsPerMeter, 0, 0};
        TorsoGoal goal;
        goal.reference = {head, -1};
        goal.relative = true;
        goal.head = {0.6 * unitsPerMeter, 0, 0};
        goal.forward = {1, 0, 0};
        std::vector<Transform> pose = before;
        TorsoResult const old = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
        CHECK(old.ok && old.limited && Length(old.newReference - view) > 20.0);
        goal.relative = false;
        goal.head = view;
        goal.body = pelvis;
        goal.bodyMoves = true;
        goal.bodyAt = before[pelvis].translation + Vec3{-state.feet.z * unitsPerMeter, state.feet.x * unitsPerMeter, 0};
        goal.maxBodyShift = 0.75 * unitsPerMeter;
        goal.maxTwistDegrees = 30.0;
        pose = before;
        TorsoResult const now = PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
        // Horizontally the head lands within a few units (the old: 21 behind); the rest is the lean's drop and
        // the spine's curl (the solve aims the shoulders; the head sits above them).
        auto const flat = [](Vec3 v) { return std::hypot(v.x, v.y); };
        CHECK(flat(old.newReference - view) > 20.0);
        CHECK(now.ok && !now.limited && flat(now.newReference - view) < 6.0 && now.bendDegrees < 20.0);
        // Standing still for three seconds: the leftover lean settles under the head.
        for (int i = 0; i < 270; ++i) {
            FollowInput in;
            in.pivot = {0.0, 1.6, -0.6};
            in.deltaSeconds = 1.0 / 90.0;
            in.haveRecenters = true;
            state = follow.Update(in);
        }
        CHECK(std::hypot(state.lean.x, state.lean.z) < 0.09);
    }

    // 4. Turning the head in place swings the eyes around the neck (about 13 cm for 90 degrees): the old
    // relative goal moved Shepard's eyes, so his spine leaned sideways. The head's pivot doesn't move.
    {
        Vec3 const pivot{0.1, 1.6, -0.2};
        NeckModel const neck;
        for (double const turn : {0.0, 90.0, -120.0}) {
            Quat const look = Normalize(AxisAngleQ(0, 1, 0, turn) * AxisAngleQ(1, 0, 0, -20));  // turned, and looking down
            Vec3 const eyes = pivot + Rotate(look, Vec3{0.0, neck.down, -neck.back});
            CHECK(NearV(HeadPivot(eyes, look, neck), pivot, 1e-9));
            if (turn == 90.0) {
                Vec3 const eyesAhead = pivot + Rotate(AxisAngleQ(1, 0, 0, -20), Vec3{0.0, neck.down, -neck.back});
                CHECK(Length(eyes - eyesAhead) > 0.11);  // what the old goal followed
            }
        }
    }

    // 5. A recenter re-origins tracking space at the head: the head's yaw jumps from 90 degrees to 0. The old
    // body yaw (never reset while the torso ran) was left at the deadzone's edge, 34 degrees off, and eased
    // back over seconds; the new one re-anchors at once. A jump we aren't told about (no counter) too.
    {
        double const quarter = std::numbers::pi / 2.0;
        BodyYaw old;
        old.Reset(quarter);
        CHECK(NearD(old.Update(0.0, 1.0 / 90.0), 0.6, 1e-3));
        BodyFollow follow;
        FollowInput in;
        in.pivot = {0.3, 1.6, 0.2};
        in.headYaw = in.facingYaw = quarter;
        in.haveRecenters = true;
        in.recenters = 3;
        in.deltaSeconds = 1.0 / 90.0;
        CHECK(follow.Update(in).anchored == FollowAnchor::Start);
        CHECK(NearD(follow.Update(in).yaw, quarter, 1e-9));
        in.recenters = 4;
        in.headYaw = in.facingYaw = 0.0;
        in.pivot = {0.0, 1.6, 0.09};
        FollowState state = follow.Update(in);
        CHECK(state.anchored == FollowAnchor::Recenter && NearD(state.yaw, 0.0, 1e-12) && NearD(state.feet.x, 0.0, 1e-12));
        // No counter: the head's pivot jumping a meter re-anchors.
        in.haveRecenters = false;
        in.pivot = {1.2, 1.6, 0.09};
        state = follow.Update(in);
        CHECK(state.anchored == FollowAnchor::Jump && NearD(state.feet.x, 1.2, 1e-12));
        // Reset (the torso wasn't driven: a cutscene, a menu): the next update starts over.
        follow.Reset();
        CHECK(follow.Update(in).anchored == FollowAnchor::Start);
        // A small move follows without re-anchoring: within the radius the feet stay (nearly) put.
        in.pivot = {1.3, 1.6, 0.09};
        state = follow.Update(in);
        CHECK(state.anchored == FollowAnchor::None && NearD(state.feet.x, 1.2, 0.01));
    }

    // 6. The legs keep the run (2026-11-04). The pawn's run, strafe and backpedal animations point where it faces
    // (body.forward, +X here); the old whole-body turn took the hips (and the legs) toward the view by all the spine's
    // 30 degrees couldn't: strafing (the shoulders 90 degrees from the pawn) the legs ran 60 degrees off where the body
    // went. Moving, the legs keep the pawn's facing and the spine twists up to 60 from them; the body turns only the rest.
    {
        double const deg = std::numbers::pi / 180.0;
        CHECK(NearD(LegsTurn(90.0 * deg, 60.0 * deg), 30.0 * deg, 1e-12));
        CHECK(LegsTurn(-45.0 * deg, 60.0 * deg) == 0.0 && NearD(LegsTurn(-180.0 * deg, 60.0 * deg), -120.0 * deg, 1e-12));
        CHECK(LegsTurn(std::numeric_limits<double>::quiet_NaN(), 1.0) == 0.0);

        // Moving or standing: the speed with hysteresis (60 on, 30 off, units a second), the weight blending at 4 a second.
        LegsFollow legs;
        LegsInput in;
        in.deltaSeconds = 1.0 / 90.0;
        in.facing = 90.0 * deg;
        LegsState s = legs.Update(in);  // standing: the first update goes straight to the standing rule
        CHECK(!s.moving && s.weight == 0.0 && NearD(s.legsTurn, 30.0 * deg, 1e-12));
        in.speed = 400.0;
        for (int i = 0; i < 9; ++i) {
            s = legs.Update(in);
            CHECK(s.moving && s.started == (i == 0));
        }
        CHECK(NearD(s.weight, 0.4, 1e-9));
        for (int i = 0; i < 20; ++i) {
            s = legs.Update(in);
        }
        CHECK(s.weight == 1.0 && NearD(s.spineFromLegs, 60.0 * deg, 1e-12));
        in.speed = 45.0;  // slowing: still moving above the stop speed
        CHECK(legs.Update(in).moving);
        in.speed = 20.0;
        CHECK(!legs.Update(in).moving);
        in.speed = 45.0;  // below the move speed: still standing
        CHECK(!legs.Update(in).moving);
        in.speed = std::numeric_limits<double>::quiet_NaN();  // unreadable: standing
        CHECK(!legs.Update(in).moving);
        // Off: never moving.
        LegsSettings offSettings;
        offSettings.on = false;
        LegsFollow off(offSettings);
        in.speed = 400.0;
        CHECK(!off.Update(in).moving && off.Last().weight == 0.0);

        // Running backward: the facing near 180 degrees keeps the side it came from, so noise around 180 never flips the
        // legs 2 x 60 degrees from one side to the other; 30 degrees past 180 it takes the short side again.
        legs.Reset();
        in.speed = 400.0;
        for (double const f : {150.0, 179.0, -179.0, -170.0}) {
            in.facing = f * deg;
            s = legs.Update(in);
        }
        CHECK(s.weight == 1.0);  // a reset goes straight to where it belongs
        CHECK(NearD(s.facing, 190.0 * deg, 1e-9) && NearD(s.legsTurn, 130.0 * deg, 1e-9) && NearD(s.spineFromLegs, 60.0 * deg, 1e-9));
        in.facing = 179.5 * deg;
        CHECK(NearD(legs.Update(in).facing, 179.5 * deg, 1e-9));
        in.facing = -145.0 * deg;  // 215: past the band
        s = legs.Update(in);
        CHECK(NearD(s.facing, -145.0 * deg, 1e-9) && NearD(s.legsTurn, -85.0 * deg, 1e-9));
        // Reset (a re-anchor, the torso not driven): no side kept.
        legs.Reset();
        in.facing = -179.0 * deg;
        CHECK(NearD(legs.Update(in).facing, -179.0 * deg, 1e-9));

        // The pose. Strafing: the shoulders wanted 90 degrees from the pawn's facing.
        auto const legsYaw = [&](std::vector<Transform> const& p) {
            return YawBetween(before[hip].translation - before[pelvis].translation, p[hip].translation - p[pelvis].translation, body.up) / deg;
        };
        auto const poseFor = [&](double away, double weight, double legsTurnDeg, std::vector<Transform> const& start, std::vector<Transform>& pose) {
            TorsoGoal goal;
            goal.reference = {head, -1};
            goal.head = start[head].translation;
            goal.forward = Rotate(AxisAngleQ(0, 0, 1, away), {1, 0, 0});
            goal.body = pelvis;
            goal.maxTwistDegrees = 30.0;
            goal.legsWeight = weight;
            goal.legsTurnDegrees = legsTurnDeg;
            goal.legsTwistDegrees = 60.0;
            pose = start;
            return PoseTorso(pose, rig.parents, *chain, *left, *right, body, goal);
        };
        for (double const away : {90.0, -90.0, 179.5, 45.0}) {
            Vec3 const wanted = Rotate(AxisAngleQ(0, 0, 1, away), {1, 0, 0});
            double const turn = LegsTurn(away * deg, 60.0 * deg) / deg;
            std::vector<Transform> standing;
            TorsoResult const old = poseFor(away, 0.0, turn, before, standing);
            std::vector<Transform> moving;
            TorsoResult const now = poseFor(away, 1.0, turn, before, moving);
            CHECK(old.ok && now.ok && facingError(old, wanted) < 2.0 && facingError(now, wanted) < 2.0);
            // Standing: exactly the old rule (the legs 30 from the shoulders); moving: the legs 60 closer to the run.
            CHECK(NearD(old.bodyTurnDegrees, old.standingTurnDegrees, 1e-9) && NearD(std::abs(old.bodyTurnDegrees), std::abs(away) - 30.0, 0.5));
            CHECK(NearD(now.bodyTurnDegrees, turn, 1e-6) && NearD(legsYaw(moving), turn, 1e-6) && !now.limited);
            CHECK(NearD(now.standingTurnDegrees, old.standingTurnDegrees, 1e-9) && std::abs(now.shouldersFromLegsDegrees) < 1e-6);
            // The legs went rigidly with the body bone; God, Root and Camera never move.
            CHECK(NearT(Relative(moving[hip], moving[pelvis]), Relative(before[hip], before[pelvis]), 1e-6));
            CHECK(NearT(moving[0], before[0], 0.0) && NearT(moving[1], before[1], 0.0) && NearT(moving[rig.camera], before[rig.camera], 0.0));
        }
        // Weight 0 is the old pose exactly, whatever legsTurnDegrees says.
        {
            std::vector<Transform> a;
            std::vector<Transform> b;
            poseFor(120.0, 0.0, 0.0, before, a);
            TorsoGoal goal;
            goal.reference = {head, -1};
            goal.head = before[head].translation;
            goal.forward = Rotate(AxisAngleQ(0, 0, 1, 120.0), {1, 0, 0});
            goal.body = pelvis;
            goal.maxTwistDegrees = 30.0;
            b = before;
            CHECK(PoseTorso(b, rig.parents, *chain, *left, *right, body, goal).ok);
            for (std::size_t i = 0; i < a.size(); ++i) {
                CHECK(NearT(a[i], b[i], 0.0));
            }
        }
        // Half way (the weight blending as a move starts): the body's turn half way between the two rules.
        {
            std::vector<Transform> half;
            TorsoResult const r = poseFor(90.0, 0.5, 30.0, before, half);
            CHECK(r.ok && NearD(r.bodyTurnDegrees, 0.5 * (r.standingTurnDegrees + 30.0), 1e-6) && facingError(r, Rotate(AxisAngleQ(0, 0, 1, 90.0), {1, 0, 0})) < 2.0);
            // The short way round: the standing rule +149.5, the legs -120.5 (the side kept past 180 degrees): half way is
            // 194.5 = -165.5, through 180, never back through 0.
            std::vector<Transform> wrap;
            TorsoResult const w = poseFor(179.5, 0.5, -120.5, before, wrap);
            CHECK(w.ok && NearD(w.bodyTurnDegrees, -165.5, 0.5) && facingError(w, Rotate(AxisAngleQ(0, 0, 1, 179.5), {1, 0, 0})) < 2.0);
        }
        // A combat stance: the animation already turned the shoulders 30 degrees from the legs (into the gun). Moving with
        // the view 80 degrees the other way: the legs keep the pawn's facing up to the limit (the body 20), and the spine
        // twists 90 from the animated shoulders (60 from the legs) without stopping short.
        {
            std::vector<Transform> stance = before;
            int const lowerBack = chain->spine.front();
            Quat const turn = AxisAngleQ(0, 0, 1, 30.0);
            Vec3 const at = stance[lowerBack].translation;
            for (std::size_t i = 0; i < stance.size(); ++i) {
                int b = static_cast<int>(i);
                while (b >= 0 && b != lowerBack) {
                    b = rig.parents[b];
                }
                if (b == lowerBack) {
                    stance[i].rotation = Normalize(turn * stance[i].rotation);
                    stance[i].translation = at + Rotate(turn, stance[i].translation - at);
                }
            }
            std::vector<Transform> pose;
            TorsoResult const r = poseFor(-80.0, 1.0, LegsTurn(-80.0 * deg, 60.0 * deg) / deg, stance, pose);
            CHECK(r.ok && !r.limited && NearD(r.shouldersFromLegsDegrees, 30.0, 0.5) && NearD(r.bodyTurnDegrees, -20.0, 1e-6));
            CHECK(facingError(r, Rotate(AxisAngleQ(0, 0, 1, -80.0), {1, 0, 0})) < 2.0 && NearD(r.twistDegrees, -90.0, 2.0));
            // Standing it would have been the old rule: what the spine's 30 can't take of the 110 from the animated shoulders.
            CHECK(NearD(r.standingTurnDegrees, -80.0, 0.5));
        }
    }
}

// The arm-length calibration's T pose (tracking space, meters).
void TestArmLength() {
    using namespace mevr::ik;
    ArmLengthSample sample{{0.02, 1.62, -0.05}, {-0.80, 1.45, 0.0}, {0.82, 1.45, 0.0}};
    auto const arms = ArmLengthFromTPose(sample);
    CHECK(arms.has_value());
    // The head projects onto the grip line at x = 0.02: shoulders at -0.16 and 0.20.
    CHECK(NearD(arms->left, 0.64, 1e-9) && NearD(arms->right, 0.62, 1e-9) && NearD(arms->mean, 0.63, 1e-9));
    // Not a T pose: hands together, or both hands to one side of the head.
    CHECK(!ArmLengthFromTPose({{0, 1.6, 0}, {-0.1, 1.2, -0.3}, {0.1, 1.2, -0.3}}).has_value());
    CHECK(!ArmLengthFromTPose({{0, 1.6, 0}, {0.1, 1.45, 0}, {1.6, 1.45, 0}}).has_value());
    CHECK(!ArmLengthFromTPose({{0, 1.6, 0}, {-3.0, 1.45, 0}, {3.0, 1.45, 0}}).has_value());  // 2.8 m arms
}

// The first aim ray's muzzle sat 2.12 m from the head in tracking space (2026-10-08): the hands
// were mapped into the world at 100 units per meter, the view (Halcyon's) at 50, so mapped back
// through the view every offset doubled. At the view's own scale, and in its frame, a point goes
// back exactly where the controller was.
void TestReachScale() {
    using namespace mevr::engine;
    XrPosef head{};
    head.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    head.position = {0.0f, 1.6f, 0.0f};
    TrackingFrame const view = FromCameraView({100.0, 200.0, 300.0}, UnrealRotation{0, Units(30), 0}, {}, {0.0, 0.0, 0.0}, head, 50.0);
    XrVector3f const grip{0.10f, 0.55f, -0.30f};  // a hand 1.09 m from the head, hanging low
    double const handFromHead = std::hypot(grip.x - head.position.x, grip.y - head.position.y, grip.z - head.position.z);
    // The old mapping: 100 units per meter about the same point.
    TrackingFrame old = view;
    old.unitsPerMeter = kUnitsPerMeter;
    XrVector3f const back = ToTracking(view, ToWorld(old, grip));
    double const oldDistance = std::hypot(back.x - head.position.x, back.y - head.position.y, back.z - head.position.z);
    CHECK(NearD(oldDistance, 2.0 * handFromHead, 1e-4));
    // First person now: the view's own frame at its own scale.
    TrackingFrame const firstPerson{view.head, view.headWorld, view.rotation, view.unitsPerMeter};
    CHECK(NearX(ToTracking(view, ToWorld(firstPerson, grip)), grip, 1e-5));

    // The torso's heading leans toward the hands the short way round.
    double const pi = std::numbers::pi;
    CHECK(NearD(mevr::ik::BlendYaw(0.0, 1.0, 0.5), 0.5));
    CHECK(NearD(std::abs(mevr::ik::BlendYaw(3.0, -3.0, 0.5)), pi, 1e-9));  // across the seam, not through 0
    CHECK(NearD(mevr::ik::BlendYaw(0.3, 2.0, 0.0), 0.3) && NearD(mevr::ik::BlendYaw(0.3, 2.0, 1.0), 2.0));
}


} // namespace

void TestHandFrame() {
    using namespace mevr::ik;
    auto const same = [](Vec3 a, Vec3 b) { return Length(a - b) < 1e-6; };
    // A hand bone whose axes are the anatomical ones: fingers +X, thumb side +Y.
    auto const plain = AnatomyInHand({9.0, 0.0, 0.0}, {8.0, 2.0, 0.5}, {8.0, -2.0, 0.5});
    CHECK(plain.has_value());
    CHECK(same(Rotate(*plain, {1.0, 0.0, 0.0}), {1.0, 0.0, 0.0}));
    CHECK(same(Rotate(*plain, {0.0, 1.0, 0.0}), {0.0, 1.0, 0.0}));
    // The fingers follow where the grip points, the thumb side its up, with no trim.
    Quat const grip = Normalize(Quat{0.1, -0.3, 0.2, 0.9});
    Quat const hand = HandFromGrip(grip, Quat{}, *plain);
    CHECK(same(Rotate(hand, {1.0, 0.0, 0.0}), Rotate(grip, {1.0, 0.0, 0.0})));
    CHECK(same(Rotate(hand, {0.0, 1.0, 0.0}), Rotate(grip, {0.0, 0.0, 1.0})));
    // A bone with other axes (fingers along -Z, thumb side +X): its fingers still follow the grip.
    auto const turned = AnatomyInHand({0.0, 0.0, -9.0}, {2.0, 0.3, -8.0}, {-2.0, 0.3, -8.0});
    CHECK(turned.has_value());
    Quat const hand2 = HandFromGrip(grip, Quat{}, *turned);
    CHECK(same(Rotate(hand2, {0.0, 0.0, -1.0}), Rotate(grip, {1.0, 0.0, 0.0})));
    CHECK(same(Rotate(hand2, {1.0, 0.0, 0.0}), Rotate(grip, {0.0, 0.0, 1.0})));
    // Degenerate fingers: no frame.
    CHECK(!AnatomyInHand({0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {-1.0, 0.0, 0.0}).has_value());
    CHECK(!AnatomyInHand({9.0, 0.0, 0.0}, {9.0, 0.0, 0.0}, {8.0, 0.0, 0.0}).has_value());
    // Trims: +pitch tilts the fingers down, +yaw turns them right (+Y), +roll the top to the right.
    CHECK(Rotate(GripTrim(30.0, 0.0, 0.0), {1.0, 0.0, 0.0}).z < -0.4);
    CHECK(Rotate(GripTrim(0.0, 30.0, 0.0), {1.0, 0.0, 0.0}).y > 0.4);
    CHECK(Rotate(GripTrim(0.0, 0.0, 30.0), {0.0, 0.0, 1.0}).y > 0.4);
    CHECK(same(Rotate(GripTrim(0.0, 0.0, 0.0), {1.0, 2.0, 3.0}), {1.0, 2.0, 3.0}));
    // A hand closed on a handle, as on a pistol grip: its thumb side (Z) onto the handle's axis or the opposite, whichever is
    // nearer, turned the least way; the fingers (X) across it.
    Quat const level{};  // the fingers along +X, the thumb side up (+Z)
    Vec3 const leaning = Normalize(Vec3{0.4, 0.0, 1.0});  // a stick leaning forward
    Quat const onStick = AlignGripToAxis(level, leaning);
    CHECK(same(Rotate(onStick, {0.0, 0.0, 1.0}), leaning));
    CHECK(same(Rotate(onStick, {0.0, 1.0, 0.0}), {0.0, 1.0, 0.0}));  // still as far round: about the hand's own side axis
    CHECK(std::abs(Dot(Rotate(onStick, {1.0, 0.0, 0.0}), leaning)) < 1e-9);  // the fingers across the stick
    CHECK(same(Rotate(AlignGripToAxis(level, {0.1, 0.0, -1.0}), {0.0, 0.0, 1.0}), Normalize(Vec3{-0.1, 0.0, 1.0})));  // the nearer sign
    Quat const onBar = AlignGripToAxis(grip, {0.0, 1.0, 0.0});  // a bar across
    CHECK(same(Rotate(onBar, {0.0, 0.0, 1.0}), {0.0, Rotate(grip, {0.0, 0.0, 1.0}).y < 0.0 ? -1.0 : 1.0, 0.0}));
    CHECK(AngleBetween(AlignGripToAxis(onStick, leaning), onStick) < 1e-6);  // already on it: unchanged
}

// A held gun's barrel follows the controller's aim (core/ik/HandFrame HandForBarrel).
void TestHandForBarrel() {
    using namespace mevr::ik;
    auto const same = [](Vec3 a, Vec3 b, double tolerance = 1e-9) { return Length(a - b) < tolerance; };
    auto const about = [](Vec3 axis, double degrees) {
        Vec3 const a = Normalize(axis);
        double const half = degrees * std::numbers::pi / 360.0;
        return Quat{a.x * std::sin(half), a.y * std::sin(half), a.z * std::sin(half), std::cos(half)};
    };
    // How a gun might sit on a hand bone: barrel and up in the bone's axes (not perpendicular).
    Vec3 const barrel{0.3, -0.9, 0.2};
    Vec3 const gunUp{0.1, 0.25, 0.95};
    // Aims made by turning the hand: the solve finds that very turn, whatever the lengths.
    for (Quat const hand : {Quat{}, about({1, 2, 3}, 40), about({0, 1, 0}, 179), about({-1, 0.3, 0.5}, 250)}) {
        auto const solved = HandForBarrel(barrel, gunUp, Rotate(hand, barrel) * 3.0, Rotate(hand, gunUp) * 0.2);
        CHECK(solved.has_value() && AngleBetween(*solved, hand) < 1e-7);
    }
    // An up that isn't perpendicular to the aim: the barrel goes exactly along the aim, and the
    // gun's up stays in the plane of the aim and the wanted up, on its side.
    Vec3 const aim{0.0, 1.0, 0.0};
    Vec3 const up{0.0, 0.5, 1.0};
    auto const hand = HandForBarrel(barrel, gunUp, aim, up);
    CHECK(hand.has_value());
    CHECK(same(Rotate(*hand, Normalize(barrel)), aim));
    Vec3 const turnedUp = Rotate(*hand, gunUp);
    CHECK(std::abs(turnedUp.x) < 1e-9 && turnedUp.z > 0.0);
    // The gun's own up needn't be perpendicular to its barrel either: only its part across the
    // barrel counts, which ends up straight up here.
    Vec3 const across = Normalize(gunUp - Normalize(barrel) * Dot(gunUp, Normalize(barrel)));
    CHECK(same(Rotate(*hand, across), {0.0, 0.0, 1.0}));
    // No roll information or no direction: nothing.
    CHECK(!HandForBarrel(barrel, barrel * 2.0, aim, up).has_value());
    CHECK(!HandForBarrel(barrel, gunUp, aim, aim).has_value());
    CHECK(!HandForBarrel(barrel, gunUp, {0.0, 0.0, 0.0}, up).has_value());
    CHECK(!HandForBarrel({0.0, 0.0, 0.0}, gunUp, aim, up).has_value());
}

// A held gun: fixed on the controller, its roll from the hand (thumb side), never the model's axes.
void TestGunHold() {
    using namespace mevr::ik;
    double const pi = std::numbers::pi;
    auto const same = [](Vec3 a, Vec3 b, double tolerance = 1e-9) { return Length(a - b) < tolerance; };
    auto const degrees = [pi](Vec3 a, Vec3 b) {
        return std::acos(std::clamp(Dot(Normalize(a), Normalize(b)), -1.0, 1.0)) * 180.0 / pi;
    };
    auto const about = [pi](Vec3 axis, double angle) {
        Vec3 const a = Normalize(axis);
        double const half = angle * pi / 360.0;
        return Quat{a.x * std::sin(half), a.y * std::sin(half), a.z * std::sin(half), std::cos(half)};
    };

    // Overlord's Touch reference: forward pitched 20.6 degrees down from the grip's, the origin
    // about 10 cm ahead of the grip and 3.4 cm below, 7 mm to the side (mirrored per hand).
    double const s = std::sin(20.6 * pi / 180.0), c = std::cos(20.6 * pi / 180.0);
    Transform const right = TouchReferenceInGrip(1);
    Transform const left = TouchReferenceInGrip(0);
    CHECK(same(Rotate(right.rotation, {0.0, 0.0, -1.0}), {0.0, -s, -c}, 1e-12));
    CHECK(same(Rotate(right.rotation, {0.0, 1.0, 0.0}), {0.0, c, -s}, 1e-12));
    CHECK(same(right.translation, {0.007, -0.0342, -0.0960}, 5e-4));
    CHECK(NearD(left.translation.x, -right.translation.x, 1e-12) && NearD(left.translation.z, right.translation.z, 1e-12));
    CHECK(NearD(Length(right.translation), Length(Vec3{0.007, -0.00182941, 0.1019482}), 1e-9));
    // The same rotation in UE-style grip axes (X = -Z, Y = +X, Z = +Y): a 20.6 degree pitch down.
    auto const ue = [](Vec3 v) { return Vec3{-v.z, v.x, v.y}; };
    for (Vec3 const v : {Vec3{0.0, 0.0, -1.0}, Vec3{1.0, 0.0, 0.0}, Vec3{0.0, 1.0, 0.0}}) {
        CHECK(same(ue(Rotate(right.rotation, v)), Rotate(TouchReferenceRotationUe(), ue(v)), 1e-12));
    }

    // A hand bone whose axes are the anatomical ones: the gun's top is the thumb side (+Y).
    Quat const plain{};
    auto const up = GunUpInHand({1.0, 0.0, 0.0}, plain);
    CHECK(up.has_value() && same(*up, {0.0, 1.0, 0.0}));
    // A barrel tilted toward the thumb: the up stays perpendicular to it, on the thumb side.
    auto const tilted = GunUpInHand({1.0, 0.5, 0.0}, plain);
    CHECK(tilted.has_value() && std::abs(Dot(*tilted, Normalize(Vec3{1.0, 0.5, 0.0}))) < 1e-12 && tilted->y > 0.8);
    // The roll trim turns the top to the right (up x barrel), seen from behind.
    auto const rolled = GunUpInHand({1.0, 0.0, 0.0}, plain, 90.0);
    CHECK(rolled.has_value() && same(*rolled, Cross({0.0, 1.0, 0.0}, {1.0, 0.0, 0.0}), 1e-12));
    // No roll information: a barrel along the thumb side, or none.
    CHECK(!GunUpInHand({0.0, 2.0, 0.0}, plain).has_value());
    CHECK(!GunUpInHand({0.0, 0.0, 0.0}, plain).has_value());

    // LE1's numbers (2026-10-08 log): Shepard's right hand frame from its finger bases, and the
    // pistol's and the rifle's grips. Same barrel; their model ups 90 degrees apart.
    auto const hand = AnatomyInHand({2.3, -8.6, 1.8}, {1.8, -8.1, 4.2}, {0.9, -8.1, -2.6});
    CHECK(hand.has_value());
    Vec3 const pistolBarrel{0.190, -0.965, -0.181}, pistolModelUp{-0.160, 0.151, -0.975};
    Vec3 const rifleBarrel{0.189, -0.965, -0.179}, rifleModelUp{0.968, 0.214, -0.130};
    auto const pistolUp = GunUpInHand(pistolBarrel, *hand);
    auto const rifleUp = GunUpInHand(rifleBarrel, *hand);
    CHECK(pistolUp.has_value() && rifleUp.has_value());
    CHECK(degrees(*pistolUp, *rifleUp) < 1.0);          // both guns held the same way
    CHECK(degrees(*pistolUp, pistolModelUp) > 170.0);   // the pistol's model up was upside down
    CHECK(std::abs(degrees(*rifleUp, rifleModelUp) - 90.0) < 15.0);  // the rifle's on its side

    // With HandForBarrel: the barrel goes along the aim, the thumb side to the controller's up,
    // and rolling the controller about its aim rolls the hand (and the gun) by the same angle.
    Vec3 const aim = Normalize(Vec3{0.8, 0.3, -0.2});
    Vec3 const aimUp = Normalize(Cross(Cross(aim, Vec3{0.0, 0.0, 1.0}), aim));  // up, across the aim
    auto const held = HandForBarrel(pistolBarrel, *pistolUp, aim, aimUp);
    CHECK(held.has_value() && same(Rotate(*held, Normalize(pistolBarrel)), aim, 1e-9));
    CHECK(same(Rotate(*held, *pistolUp), aimUp, 1e-9));
    Vec3 const thumb = Rotate(*held, Rotate(*hand, {0.0, 1.0, 0.0}));
    CHECK(Dot(thumb, aimUp) > 0.9);  // the thumb side is on top
    for (double roll : {30.0, -75.0, 180.0}) {
        Quat const twist = about(aim, roll);
        auto const turned = HandForBarrel(pistolBarrel, *pistolUp, aim, Rotate(twist, aimUp));
        CHECK(turned.has_value() && AngleBetween(*turned, Normalize(twist * *held)) < 1e-7);
    }
}

bool NearXr(XrVector3f a, XrVector3f b, double tolerance = 1e-4) {
    return NearD(a.x, b.x, tolerance) && NearD(a.y, b.y, tolerance) && NearD(a.z, b.z, tolerance);
}

void TestOverlayPlacement() {
    using namespace mevr::vr::overlay;
    double const pi = std::numbers::pi;

    // Headings: 0 facing -Z, + turned left (about +Y), from any quaternion with that forward.
    CHECK(NearD(HeadingOf({0.0f, 0.0f, 0.0f, 1.0f}), 0.0));
    CHECK(NearD(HeadingOf(AxisAngle(0, 1, 0, 90)), pi / 2.0));
    CHECK(NearD(HeadingOf(AxisAngle(0, 1, 0, -30)), -pi / 6.0));
    CHECK(NearD(HeadingOf(YawRotation(1.0f)), 1.0));
    // Looking straight down keeps the heading of the top of the head.
    CHECK(NearD(HeadingOf(AxisAngle(1, 0, 0, -90)), 0.0));
    CHECK(NearD(WrapAngle(static_cast<float>(1.5 * pi)), -0.5 * pi) && NearD(WrapAngle(static_cast<float>(-pi)), pi));

    // Facing: the quad's front (+Z) points along the normal, its top stays up.
    XrQuaternionf const identity = Facing({0.0f, 0.0f, 1.0f});
    CHECK(NearXr(Rotate(identity, {1.0f, 2.0f, 3.0f}), {1.0f, 2.0f, 3.0f}));
    XrVector3f const n{0.6f, 0.0f, -0.8f};
    XrQuaternionf const faced = Facing(n);
    CHECK(NearXr(Rotate(faced, {0.0f, 0.0f, 1.0f}), n) && Rotate(faced, {0.0f, 1.0f, 0.0f}).y > 0.99f);
    CHECK(NearXr(Rotate(Facing({0.0f, 1.0f, 0.0f}), {0.0f, 0.0f, 1.0f}), {0.0f, 1.0f, 0.0f}));  // up along normal

    // The panel: straight ahead, below eye height, tilted to face the eye.
    PanelSettings settings;
    settings.distance = 1.5f;
    settings.drop = 0.25f;
    settings.followAfter = static_cast<float>(50.0 * pi / 180.0);
    settings.followDelay = 1.0f;
    Panel panel;
    XrPosef pose = panel.Pose(settings);
    CHECK(NearXr(pose.position, {0.0f, -0.25f, -1.5f}));
    double const len = std::sqrt(0.25 * 0.25 + 1.5 * 1.5);
    CHECK(NearXr(Rotate(pose.orientation, {0.0f, 0.0f, 1.0f}),
        {0.0f, static_cast<float>(0.25 / len), static_cast<float>(1.5 / len)}));

    // A 30 degree glance never moves it; 90 degrees for half a second neither.
    XrQuaternionf const glance = AxisAngle(0, 1, 0, 30);
    for (int i = 0; i < 300; ++i) {
        panel.Update(glance, true, settings, 1.0f / 60.0f);
    }
    CHECK(NearD(panel.Yaw(), 0.0) && !panel.Following());
    XrQuaternionf const turned = AxisAngle(0, 1, 0, 90);
    for (int i = 0; i < 30; ++i) {
        panel.Update(turned, true, settings, 1.0f / 60.0f);
    }
    CHECK(NearD(panel.Yaw(), 0.0) && !panel.Following());
    // Held past the delay: it follows, then settles at the head's heading, to the left (-X).
    for (int i = 0; i < 40; ++i) {
        panel.Update(turned, true, settings, 1.0f / 60.0f);
    }
    CHECK(panel.Following());
    for (int i = 0; i < 240; ++i) {
        panel.Update(turned, true, settings, 1.0f / 60.0f);
    }
    CHECK(!panel.Following() && std::abs(panel.Yaw() - pi / 2.0) < 0.04);
    pose = panel.Pose(settings);
    CHECK(NearXr(pose.position, {-1.5f, -0.25f, 0.0f}, 0.07));
    // Losing tracking doesn't count toward following; following off never follows.
    Panel still;
    for (int i = 0; i < 600; ++i) {
        still.Update(turned, false, settings, 1.0f / 60.0f);
    }
    CHECK(!still.Following() && NearD(still.Yaw(), 0.0));
    PanelSettings never = settings;
    never.followAfter = 0.0f;
    for (int i = 0; i < 600; ++i) {
        still.Update(turned, true, never, 1.0f / 60.0f);
    }
    CHECK(!still.Following() && NearD(still.Yaw(), 0.0));
    // Recenter and re-place.
    panel.Reset();
    CHECK(NearD(panel.Yaw(), 0.0));
    panel.FaceHeading(AxisAngle(0, 1, 0, -45));
    CHECK(NearD(panel.Yaw(), -pi / 4.0));

    // The reticle: 10 m along the ray, facing the eye, constant angular size.
    Billboard reticle;
    CHECK(PlaceOnRay({0.2f, -0.3f, -0.4f}, {0.0f, 0.0f, -2.0f}, 10.0f, {0.0f, 0.0f, 0.0f},
        static_cast<float>(2.0 * pi / 180.0), reticle));
    CHECK(NearXr(reticle.pose.position, {0.2f, -0.3f, -10.4f}));
    XrVector3f const p = reticle.pose.position;
    double const range = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
    CHECK(NearD(reticle.size, 2.0 * range * std::tan(pi / 180.0), 1e-4));
    CHECK(NearXr(Rotate(reticle.pose.orientation, {0.0f, 0.0f, 1.0f}),
        {static_cast<float>(-p.x / range), static_cast<float>(-p.y / range), static_cast<float>(-p.z / range)}));
    CHECK(!PlaceOnRay({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 10.0f, {0.0f, 0.0f, 0.0f}, 0.03f, reticle));
}

void TestMenuPointer() {
    using namespace mevr::vr::menu_pointer;
    XrPosef head{};
    head.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    head.position = {0.0f, 1.6f, 0.0f};
    Quad quad = HeadLocked(head, {0.0f, 0.0f, -1.35f}, 0.88f, 0.70f);
    CHECK(NearXr(quad.pose.position, {0.0f, 1.6f, -1.35f}));
    Hit hit;
    // Straight ahead from in front of the head: the middle.
    CHECK(Intersect(quad, {0.0f, 1.6f, -0.3f}, {0.0f, 0.0f, -1.0f}, hit));
    CHECK(NearD(hit.u, 0.5) && NearD(hit.v, 0.5) && NearD(hit.distance, 1.05));
    // Toward the upper-left quarter point: u and v count from the top-left corner.
    CHECK(Intersect(quad, {0.0f, 1.6f, 0.0f}, {-0.22f, 0.175f, -1.35f}, hit));
    CHECK(NearD(hit.u, 0.25) && NearD(hit.v, 0.25));
    // Outside the quad, pointing away, from behind it, or no direction: no hit.
    CHECK(!Intersect(quad, {0.0f, 1.6f, 0.0f}, {0.5f, 0.0f, -1.0f}, hit));
    CHECK(!Intersect(quad, {0.0f, 1.6f, 0.0f}, {0.0f, 0.0f, 1.0f}, hit));
    CHECK(!Intersect(quad, {0.0f, 1.6f, -2.0f}, {0.0f, 0.0f, 1.0f}, hit));
    CHECK(!Intersect(quad, {0.0f, 1.6f, 0.0f}, {0.0f, 0.0f, 0.0f}, hit));
    // Head-locked, the quad follows the head: turned 90 degrees left, it sits along -X.
    head.orientation = AxisAngle(0, 1, 0, 90);
    quad = HeadLocked(head, {0.0f, 0.0f, -1.35f}, 0.88f, 0.70f);
    CHECK(Intersect(quad, {0.0f, 1.6f, 0.0f}, {-1.0f, 0.0f, 0.0f}, hit));
    CHECK(NearD(hit.u, 0.5) && NearD(hit.v, 0.5) && NearD(hit.distance, 1.35));
    // Angled toward the head's right (-Z in the tracking space here): right of the middle.
    CHECK(Intersect(quad, {0.0f, 1.6f, 0.0f}, {-1.35f, 0.0f, -0.2f}, hit) && hit.u > 0.6f);

    // World-locked: a quad submitted in the tracking space itself (identity space pose). Placed
    // 1.5 m along +X from a player who faced +X (yawed -90 degrees), upright, facing back at them.
    XrPosef const identity{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    XrPosef placed{};
    placed.orientation = AxisAngle(0, 1, 0, -90);
    placed.position = {1.5f, 1.6f, 0.2f};
    Quad const world = InTracking(identity, placed, 1.0f, 0.5f);
    CHECK(NearXr(world.pose.position, {1.5f, 1.6f, 0.2f}));
    // A controller beside the head, pointing at the middle: u, v = 0.5, wherever the head looks.
    CHECK(Intersect(world, {0.3f, 1.6f, 0.2f}, {1.0f, 0.0f, 0.0f}, hit));
    CHECK(NearD(hit.u, 0.5) && NearD(hit.v, 0.5) && NearD(hit.distance, 1.2));
    // Its right edge is toward +Z (the player's right when facing +X), its top is up.
    CHECK(Intersect(world, {0.3f, 1.6f, 0.2f}, {1.2f, 0.2f, 0.4f}, hit));
    CHECK(NearD(hit.u, 0.9) && NearD(hit.v, 0.1));
    // From behind (past the quad) or beside it: no hit.
    CHECK(!Intersect(world, {2.0f, 1.6f, 0.2f}, {-1.0f, 0.0f, 0.0f}, hit));
    CHECK(!Intersect(world, {0.3f, 1.6f, 1.5f}, {1.0f, 0.0f, 0.0f}, hit));
    // A VIEW-space quad through InTracking is the same as HeadLocked.
    XrPosef local{};
    local.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    local.position = {0.1f, -0.2f, -1.35f};
    Quad const a = InTracking(head, local, 0.88f, 0.70f);
    Quad const b = HeadLocked(head, local.position, 0.88f, 0.70f);
    CHECK(NearXr(a.pose.position, b.pose.position) && NearD(a.pose.orientation.y, b.pose.orientation.y));
    // Composition: the head's rotation applies to the offset and to the quad's own orientation.
    CHECK(NearXr(a.pose.position, {-1.35f, 1.4f, -0.1f}));
    CHECK(NearXr(mevr::vr::overlay::Rotate(a.pose.orientation, {0.0f, 0.0f, 1.0f}), {1.0f, 0.0f, 0.0f}));
    // An aim pose's forward is its -Z.
    XrPosef aim{};
    aim.orientation = AxisAngle(0, 1, 0, 90);
    XrVector3f const forward = AimDirection(aim);
    CHECK(NearD(forward.x, -1.0) && NearD(forward.z, 0.0));
}

// The game pointer (research/42): a controller's ray on the flat screen as the game's mouse.
void TestGamePointer() {
    using namespace mevr::vr::game_pointer;
    XrPosef const identity{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    // The flat screen as Halcyon places it head-locked for a level head at 1.6 m: 2.35 m wide, 16:9, 1.4 m ahead.
    XrPosef head{};
    head.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    head.position = {0.0f, 1.6f, 0.0f};
    XrPosef local{};
    local.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    local.position = {0.0f, 0.0f, -1.4f};
    float const w = 2.35f, h = 2.35f * 9.0f / 16.0f;
    Quad const quad = mevr::vr::menu_pointer::InTracking(head, local, w, h);

    // UV to a pixel: the top-left corner is (0, 0), the bottom-right the last pixel, the middle the middle.
    int x = -1, y = -1;
    ToPixel(0.0f, 0.0f, 2560, 1440, x, y);
    CHECK(x == 0 && y == 0);
    ToPixel(1.0f, 1.0f, 2560, 1440, x, y);
    CHECK(x == 2559 && y == 1439);
    ToPixel(0.5f, 0.5f, 2560, 1440, x, y);
    CHECK(x == 1280 && y == 720);
    ToPixel(-0.5f, 2.0f, 100, 50, x, y);  // out of range input is clamped
    CHECK(x == 0 && y == 49);
    ToPixel(0.5f, 0.5f, 0, 0, x, y);      // a degenerate area never divides by zero
    CHECK(x == 0 && y == 0);

    // The point on the quad: the middle is the centre; (0, 0) the top-left corner, in the tracking space.
    XrVector3f const centre = PointOnQuad(quad, 0.5f, 0.5f);
    CHECK(NearXr(centre, {0.0f, 1.6f, -1.4f}));
    XrVector3f const corner = PointOnQuad(quad, 0.0f, 0.0f);
    CHECK(NearXr(corner, {-w / 2.0f, 1.6f + h / 2.0f, -1.4f}));
    // A dot of 0.6 degrees at 1.4 m is about 1.5 cm.
    CHECK(NearD(DotSize({0.0f, 1.6f, 0.0f}, centre, 0.6f * 3.14159265f / 180.0f), 0.01466, 1e-4));

    // The pointer's state machine. The right hand beside the head, aimed at the quad's middle.
    Settings settings;
    settings.smoothing = 1.0f;  // no smoothing: exact pixels
    Pointer pointer(settings);
    Input in;
    in.active = true;
    in.width = 2560;
    in.height = 1440;
    in.dt = 1.0f / 90.0f;
    in.hands[1].aimValid = true;
    in.hands[1].aim.orientation = {0.0f, 0.0f, 0.0f, 1.0f};  // -Z: straight at the quad
    in.hands[1].aim.position = {0.0f, 1.6f, -0.2f};
    Output out = pointer.Step(quad, in);
    CHECK(out.hit && out.onQuad && out.hand == 1 && out.moved && !out.pressed && !out.pressEdge);
    CHECK(out.x == 1280 && out.y == 720 && NearD(out.distance, 1.2));
    CHECK(NearXr(out.point, centre));
    // The same aim again: within the dead band, no move.
    out = pointer.Step(quad, in);
    CHECK(out.hit && !out.moved && out.x == 1280 && out.y == 720);
    // Aimed a little to the right and down (more than a pixel): a move, and the pixel to the right and below.
    in.hands[1].aim.position = {0.02f, 1.59f, -0.2f};
    out = pointer.Step(quad, in);
    CHECK(out.hit && out.moved && out.x > 1280 && out.y > 720);
    int const heldX = out.x, heldY = out.y;
    // The trigger: below the on-threshold nothing, at it a press (one edge), held no edge, down to the off-threshold
    // still held, below it released (one edge).
    in.hands[1].trigger = 0.5f;
    out = pointer.Step(quad, in);
    CHECK(!out.pressed && !out.pressEdge);
    in.hands[1].trigger = 0.6f;
    out = pointer.Step(quad, in);
    CHECK(out.pressed && out.pressEdge && out.x == heldX && out.y == heldY);
    out = pointer.Step(quad, in);
    CHECK(out.pressed && !out.pressEdge);
    in.hands[1].trigger = 0.45f;
    out = pointer.Step(quad, in);
    CHECK(out.pressed && !out.pressEdge);
    in.hands[1].trigger = 0.3f;
    out = pointer.Step(quad, in);
    CHECK(!out.pressed && out.pressEdge);
    // A press that slides off the quad is held until the trigger lets go, and the button up comes at the last point.
    in.hands[1].trigger = 1.0f;
    out = pointer.Step(quad, in);
    CHECK(out.pressed && out.pressEdge);
    in.hands[1].aim.orientation = AxisAngle(0, 1, 0, 80);  // far off to the left
    out = pointer.Step(quad, in);
    CHECK(out.hit && !out.onQuad && out.pressed && !out.pressEdge && !out.moved);
    in.hands[1].trigger = 0.0f;
    out = pointer.Step(quad, in);
    CHECK(!out.hit && !out.pressed && out.pressEdge && out.left);
    out = pointer.Step(quad, in);
    CHECK(!out.hit && !out.pressEdge && !out.left);
    // A press can't start off the quad.
    in.hands[1].trigger = 1.0f;
    out = pointer.Step(quad, in);
    CHECK(!out.hit && !out.pressed && !out.pressEdge);
    in.hands[1].trigger = 0.0f;
    pointer.Step(quad, in);

    // The other hand takes over when it is on the quad and the pointing one isn't; the pointing hand keeps it while on.
    in.hands[0].aimValid = true;
    in.hands[0].aim.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    in.hands[0].aim.position = {-0.3f, 1.5f, -0.2f};
    out = pointer.Step(quad, in);
    CHECK(out.hit && out.hand == 0 && out.moved && out.x < 1280 && out.y > 720);
    in.hands[1].aim.orientation = {0.0f, 0.0f, 0.0f, 1.0f};  // the right hand is back on the quad too
    out = pointer.Step(quad, in);
    CHECK(out.hit && out.hand == 0);
    // ... unless it pulls its trigger on the quad while the left doesn't.
    in.hands[1].trigger = 1.0f;
    out = pointer.Step(quad, in);
    CHECK(out.hit && out.hand == 1 && out.pressed && out.pressEdge && out.x > 1280);
    // Through the press the hand stays, even with the left trigger pulled.
    in.hands[0].trigger = 1.0f;
    out = pointer.Step(quad, in);
    CHECK(out.hand == 1 && out.pressed);
    in.hands[0].trigger = 0.0f;
    in.hands[1].trigger = 0.0f;
    pointer.Step(quad, in);

    // The wheel: the right stick forward accumulates notches at wheelPerSecond (8 here, at 16 steps a second: an
    // exact half notch a step); six steps at full deflection give 3, in whole notches as they come; inside the dead
    // zone nothing, and letting go drops the fraction.
    in.hands[0].aimValid = false;
    Settings wheelSettings = settings;
    wheelSettings.wheelPerSecond = 8.0f;
    pointer = Pointer(wheelSettings);
    in.dt = 1.0f / 16.0f;
    in.rightStickY = 1.0f;
    int notches = 0;
    for (int i = 0; i < 6; ++i) {
        notches += pointer.Step(quad, in).wheelNotches;
    }
    CHECK(notches == 3);
    in.rightStickY = -1.0f;
    notches = 0;
    for (int i = 0; i < 2; ++i) {
        notches += pointer.Step(quad, in).wheelNotches;
    }
    CHECK(notches == -1);
    in.rightStickY = 0.15f;
    notches = 0;
    for (int i = 0; i < 90; ++i) {
        notches += pointer.Step(quad, in).wheelNotches;
    }
    CHECK(notches == 0);

    // No controllers, or no quad: everything released; an open press reports its button up once.
    in.rightStickY = 0.0f;
    in.hands[1].trigger = 1.0f;
    out = pointer.Step(quad, in);
    CHECK(out.pressed && out.pressEdge);
    in.active = false;
    out = pointer.Step(quad, in);
    CHECK(!out.hit && !out.pressed && out.pressEdge && out.left);
    in.active = true;
    out = pointer.Step(quad, in);  // the trigger is still pulled: a fresh latch closes it again, a new press
    CHECK(out.pressed && out.pressEdge);
    Quad none;
    out = pointer.Step(none, in);
    CHECK(!out.hit && out.pressEdge && !out.pressed);
    out = pointer.Release();
    CHECK(!out.pressEdge);

    // World-locked: the quad fixed in the room where it appeared (yawed 90 degrees left of the tracking space's
    // forward, 1.4 m along -X), the hand pointing at it from the head's place: the middle.
    XrPosef placed{};
    placed.orientation = AxisAngle(0, 1, 0, 90);
    placed.position = {-1.4f, 1.6f, 0.0f};
    Quad const world = mevr::vr::menu_pointer::InTracking(identity, placed, w, h);
    Pointer pointer2(settings);
    in.hands[1].trigger = 0.0f;
    in.hands[1].aim.position = {0.0f, 1.6f, 0.0f};
    in.hands[1].aim.orientation = AxisAngle(0, 1, 0, 90);  // -Z turned to -X
    out = pointer2.Step(world, in);
    CHECK(out.hit && out.x == 1280 && out.y == 720 && NearD(out.distance, 1.4));
    CHECK(NearXr(out.point, {-1.4f, 1.6f, 0.0f}));
    // Aimed toward the quad's right edge (the player's right when facing -X is -Z; a smaller yaw turns -Z that
    // way): u past the middle.
    in.hands[1].aim.orientation = AxisAngle(0, 1, 0, 70);
    out = pointer2.Step(world, in);
    CHECK(out.hit && out.x > 1280 && out.u > 0.5f);

    // Touch (research/53 section 6.2): a panel 0.4 x 0.3 m half a metre ahead of the eyes, facing them; the fingertip presses it.
    XrPosef panelPose{};
    panelPose.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    panelPose.position = {0.0f, 1.6f, -0.5f};
    Quad const panel{panelPose, 0.4f, 0.3f};
    Input touch;
    touch.active = true;
    touch.width = 1000;
    touch.height = 750;
    touch.dt = 1.0f / 90.0f;
    touch.hands[1].tipValid = true;
    Settings pressAtOnce;
    pressAtOnce.touchScroll = false;  // these checks: a press at the surface at once (scrolling's tap, hold and drag below)
    Pointer finger(pressAtOnce);
    auto tipAt = [&](float x, float y, float depth) {  // depth: in front of the panel, meters
        touch.hands[1].tip = {x, 1.6f + y, -0.5f + depth};
        return finger.Step(panel, touch);
    };
    out = tipAt(0.05f, 0.0f, 0.10f);  // out of reach
    CHECK(!out.hit && !out.touch);
    out = tipAt(0.05f, 0.0f, 0.03f);  // hovering: the pointer under the fingertip, nothing pressed
    CHECK(out.hit && out.touch && !out.pressed && NearD(out.u, 0.625) && NearD(out.v, 0.5) && NearD(out.touchDistance, 0.03));
    out = tipAt(0.05f, 0.0f, 0.002f);  // at the surface: pressed
    CHECK(out.pressed && out.pressEdge && out.touch);
    out = tipAt(0.05f, 0.0f, -0.01f);  // pushed through a little: still pressed, no new edge
    CHECK(out.pressed && !out.pressEdge);
    out = tipAt(0.05f, 0.0f, 0.01f);  // back out but within the release distance: held
    CHECK(out.pressed);
    out = tipAt(0.05f, 0.0f, 0.03f);  // pulled back: let go
    CHECK(!out.pressed && out.pressEdge && out.hit);
    // Click on contact (the omni-tool's rail, 2026-11-06): an angled poke that slides 3 cm along the surface as it pushes
    // through clicks once, where it touched (with scrolling it became a drag and never clicked); no second click until the
    // finger pulls back out, then a new poke clicks again.
    {
        Settings railSettings;
        railSettings.touchClickOnContact = true;
        railSettings.touchScroll = false;
        Pointer rail(railSettings);
        auto at = [&](float x, float depth) {
            touch.hands[1].tip = {x, 1.6f, -0.5f + depth};
            return rail.Step(panel, touch);
        };
        out = at(0.050f, 0.04f);  // hovering
        CHECK(out.touch && !out.pressed);
        out = at(0.055f, 0.003f);  // reaches the surface: the button down at once, at the contact
        CHECK(out.pressed && out.pressEdge && NearD(out.u, 0.6375, 1e-3));
        float const contactU = out.u;
        out = at(0.065f, -0.01f);  // sliding through it: the button up, still at the contact
        CHECK(!out.pressed && out.pressEdge && NearD(out.u, contactU, 1e-6));
        int edges = 0;
        for (float tipX = 0.07f; tipX <= 0.085f; tipX += 0.005f) {  // further through and along: no more clicks
            out = at(tipX, -0.03f);
            edges += out.pressEdge ? 1 : 0;
        }
        CHECK(edges == 0 && !out.pressed);
        out = at(0.085f, 0.04f);  // pulled back out
        CHECK(!out.pressed && !out.pressEdge);
        out = at(-0.05f, 0.04f);   // hovering over another button
        out = at(-0.05f, 0.004f);  // a new poke there: clicks again
        CHECK(out.pressed && out.pressEdge && NearD(out.u, 0.375, 1e-3));
    }
    // Scrolling by touch (the default): a tap clicks on letting go, a hold presses, a drag scrolls and never clicks.
    {
        Pointer tap;
        auto at = [&](Pointer& p, float x, float y, float depth) {
            touch.hands[1].tip = {x, 1.6f + y, -0.5f + depth};
            return p.Step(panel, touch);
        };
        out = at(tap, 0.05f, 0.0f, 0.03f);   // hovering
        out = at(tap, 0.05f, 0.0f, 0.002f);  // at the surface: waiting, nothing pressed yet
        CHECK(out.touchWaiting && !out.pressed && !out.pressEdge);
        out = at(tap, 0.05f, 0.0f, 0.03f);   // let go at once: the button down...
        CHECK(out.pressed && out.pressEdge && !out.touchWaiting);
        out = at(tap, 0.05f, 0.0f, 0.03f);   // ...and up on the next step
        CHECK(!out.pressed && out.pressEdge);
        // A tap clicks where the fingertip reached the surface (x 0.05 m: 625 px), though it slid 8 mm while touching and
        // pulled out further aside (research/57 section 6: the game's targets on a wrist screen are 0.8-1.4 cm).
        Pointer pin;
        auto atContact = [](Output const& o) { return std::abs(o.x - 625) <= 1 && std::abs(o.y - 375) <= 1; };
        out = at(pin, 0.05f, 0.0f, 0.03f);
        out = at(pin, 0.05f, 0.0f, 0.002f);
        CHECK(out.touchWaiting && atContact(out));
        out = at(pin, 0.054f, 0.0f, 0.0f);
        out = at(pin, 0.058f, 0.0f, 0.0f);  // slid 8 mm (20 px), under the drag's 2 cm
        CHECK(out.touchWaiting && atContact(out));
        out = at(pin, 0.065f, 0.0f, 0.03f);  // pulled out further aside: the button down at the contact
        CHECK(out.pressed && out.pressEdge && atContact(out));
        out = at(pin, 0.07f, 0.0f, 0.03f);   // the button up there too
        CHECK(!out.pressed && out.pressEdge && atContact(out));
        out = at(pin, 0.07f, 0.0f, 0.03f);   // then the pointer follows the hovering finger again
        CHECK(out.x > 640);
        Pointer hold;
        out = at(hold, 0.05f, 0.0f, 0.03f);
        out = at(hold, 0.05f, 0.0f, 0.002f);
        CHECK(out.touchWaiting && !out.pressed);
        bool pressedByHold = false;
        for (int i = 0; i < 20 && !pressedByHold; ++i) {  // 20 steps of 1/90 s: past touchHoldS (0.15 s) held still
            out = at(hold, 0.05f, 0.0f, 0.0f);
            pressedByHold = out.pressed && out.pressEdge;
        }
        CHECK(pressedByHold);
        out = at(hold, 0.05f, 0.0f, 0.03f);  // pulled back: let go
        CHECK(!out.pressed && out.pressEdge);
        Pointer drag;
        out = at(drag, 0.05f, 0.05f, 0.03f);
        out = at(drag, 0.05f, 0.05f, 0.002f);  // at the surface, 5 cm above the centre
        int dragged = 0;
        bool everPressed = false;
        for (int i = 1; i <= 10; ++i) {  // drags 6.5 cm down along the surface: a notch per 1.3 cm, scrolling up
            out = at(drag, 0.05f, 0.05f - 0.0065f * static_cast<float>(i), 0.0f);
            dragged += out.wheelNotches;
            everPressed = everPressed || out.pressed;
        }
        CHECK(out.dragging && !everPressed);
        CHECK(dragged >= 3 && dragged <= 5);  // the first 2 cm decide it's a drag
        out = at(drag, 0.05f, -0.015f, 0.03f);  // let go: no click
        CHECK(!out.pressed && !out.pressEdge && !out.dragging);
        // A drag up scrolls down.
        Pointer up;
        out = at(up, 0.0f, -0.05f, 0.03f);
        out = at(up, 0.0f, -0.05f, 0.002f);
        int upNotches = 0;
        for (int i = 1; i <= 10; ++i) {
            upNotches += at(up, 0.0f, -0.05f + 0.0065f * static_cast<float>(i), 0.0f).wheelNotches;
        }
        CHECK(upNotches <= -3);
        // An angled poke (2026-11-06): sliding 3 cm along while it pushes 2 cm through is a click where it touched, once,
        // not a scroll; it clicks again only after pulling back out.
        Pointer poke;
        out = at(poke, 0.05f, 0.0f, 0.03f);
        out = at(poke, 0.05f, 0.0f, 0.002f);  // at the surface: waiting
        CHECK(out.touchWaiting && !out.pressed);
        float const touchedU = out.u;
        int downs = 0, ups = 0, pokeNotches = 0;
        bool everDragged = false;
        for (int i = 1; i <= 6; ++i) {  // 5 mm along and 3.3 mm deeper each step
            out = at(poke, 0.05f + 0.005f * static_cast<float>(i), 0.0f, 0.002f - 0.0037f * static_cast<float>(i));
            downs += out.pressEdge && out.pressed ? 1 : 0;
            ups += out.pressEdge && !out.pressed ? 1 : 0;
            pokeNotches += out.wheelNotches;
            everDragged = everDragged || out.dragging;
            if (out.pressEdge) {
                CHECK(NearD(out.u, touchedU, 1e-6));  // the click stays where it touched
            }
        }
        CHECK(downs == 1 && ups == 1 && pokeNotches == 0 && !everDragged);
        out = at(poke, 0.08f, 0.0f, 0.03f);  // pulled back out: nothing more
        CHECK(!out.pressEdge);
    }
    // From behind: a hand coming through the panel never presses.
    Pointer behind;
    touch.hands[1].tip = {0.0f, 1.6f, -0.52f};
    out = behind.Step(panel, touch);
    CHECK(out.touch && !out.pressed);
    touch.hands[1].tip = {0.0f, 1.6f, -0.501f};
    out = behind.Step(panel, touch);
    CHECK(!out.pressed);
    // Only the touchable part (the visible crop) takes a touch; the margin around it still does.
    Pointer cropped;
    touch.touchU0 = 0.25f;
    touch.touchU1 = 0.75f;
    touch.hands[1].tip = {0.16f, 1.6f, -0.47f};  // u 0.9
    out = cropped.Step(panel, touch);
    CHECK(!out.touch && !out.hit);
    touch.hands[1].tip = {0.105f, 1.6f, -0.47f};  // u 0.7625: inside
    out = cropped.Step(panel, touch);
    CHECK(out.touch);
    touch.touchU0 = 0.0f;
    touch.touchU1 = 1.0f;
    // A fingertip near the panel takes over from the other hand's ray, trigger and all.
    Pointer both;
    touch.hands[0].aimValid = true;
    touch.hands[0].aim.position = {0.0f, 1.6f, 0.0f};
    touch.hands[0].aim.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    touch.hands[0].trigger = 1.0f;
    touch.hands[1].tip = {-0.1f, 1.6f, -0.48f};
    out = both.Step(panel, touch);
    CHECK(out.touch && out.hand == 1 && !out.pressed && NearD(out.u, 0.25));
    // With touch off the ray works as before.
    Settings noTouch;
    noTouch.touch = false;
    Pointer rays(noTouch);
    out = rays.Step(panel, touch);
    CHECK(!out.touch && out.hand == 0 && out.pressed);
}

XrPosef HeadAt(double yawDeg, XrVector3f position, double pitchDeg = 0.0) {
    XrQuaternionf const yaw = AxisAngle(0, 1, 0, yawDeg);
    XrQuaternionf const pitch = AxisAngle(1, 0, 0, pitchDeg);
    XrPosef head{};
    head.orientation = {yaw.w * pitch.x + yaw.x * pitch.w + yaw.y * pitch.z - yaw.z * pitch.y,
        yaw.w * pitch.y - yaw.x * pitch.z + yaw.y * pitch.w + yaw.z * pitch.x,
        yaw.w * pitch.z + yaw.x * pitch.y - yaw.y * pitch.x + yaw.z * pitch.w,
        yaw.w * pitch.w - yaw.x * pitch.x - yaw.y * pitch.y - yaw.z * pitch.z};  // yaw * pitch
    head.position = position;
    return head;
}

void TestWorldPanel() {
    using namespace mevr::vr::overlay;
    double const pi = std::numbers::pi;
    float const step = 1.0f / 60.0f;
    WorldPanelSettings const settings;  // 70 degrees for a second, 5 frames' gap
    XrVector3f const local{0.0f, 0.0f, -1.4f};  // Halcyon's flat screen, head-locked

    // Appears: in front of the head where it is, its yaw only (looking down 40 degrees, turned 30 left).
    WorldPanel panel;
    std::uint64_t frame = 100;
    XrPosef head = HeadAt(30, {0.1f, 1.7f, -0.2f}, -40);
    CHECK(panel.Update(1, frame, head, true, settings, step) == Placement::Appeared);
    XrPosef const pose = panel.PoseOf(local);
    double const s30 = std::sin(pi / 6.0), c30 = std::cos(pi / 6.0);
    CHECK(NearXr(pose.position, {static_cast<float>(0.1 - 1.4 * s30), 1.7f, static_cast<float>(-0.2 - 1.4 * c30)}));
    CHECK(Rotate(pose.orientation, {0.0f, 1.0f, 0.0f}).y > 0.9999f);  // level, upright
    CHECK(NearXr(Rotate(pose.orientation, {0.0f, 0.0f, 1.0f}), {static_cast<float>(s30), 0.0f, static_cast<float>(c30)}));
    XrVector3f const placedAt = pose.position;

    // Looking around within 70 degrees and leaning (6DOF): it stays put, so leaning gives parallax.
    for (int i = 0; i < 300; ++i) {
        head = HeadAt(30 + 60 * std::sin(i * 0.05), {0.1f + 0.3f * static_cast<float>(std::sin(i * 0.1)), 1.7f, -0.2f});
        CHECK(panel.Update(1, ++frame, head, true, settings, step) == Placement::Kept);
    }
    CHECK(NearXr(panel.PoseOf(local).position, placedAt) && !panel.Following());

    // Turned past 70 degrees for a moment: still put. Held past a second: it eases round, eyes and all.
    head = HeadAt(30 + 100, {0.5f, 1.7f, 0.3f});
    for (int i = 0; i < 30; ++i) {
        CHECK(panel.Update(1, ++frame, head, true, settings, step) == Placement::Kept);
    }
    CHECK(NearXr(panel.PoseOf(local).position, placedAt));
    bool followed = false;
    for (int i = 0; i < 40; ++i) {
        followed = panel.Update(1, ++frame, head, true, settings, step) == Placement::Followed || followed;
    }
    CHECK(followed && panel.Following());
    for (int i = 0; i < 300; ++i) {
        panel.Update(1, ++frame, head, true, settings, step);
    }
    CHECK(!panel.Following() && std::abs(WrapAngle(panel.Yaw() - static_cast<float>(130.0 * pi / 180.0))) < 0.04f);
    CHECK(NearXr(panel.Anchor(), {0.5f, 1.7f, 0.3f}, 0.03));

    // Hidden for a while, then shown again: placed in front of the head anew.
    frame += 20;
    head = HeadAt(-10, {0.0f, 1.6f, 0.0f});
    CHECK(panel.Update(1, frame, head, true, settings, step) == Placement::Appeared);
    CHECK(NearXr(panel.Anchor(), {0.0f, 1.6f, 0.0f}) && NearD(panel.Yaw(), -10.0 * pi / 180.0));
    // A blink of a frame or two (within gapFrames) doesn't re-place it.
    head = HeadAt(20, {0.2f, 1.6f, 0.0f});
    frame += 3;
    CHECK(panel.Update(1, frame, head, true, settings, step) == Placement::Kept);
    CHECK(NearD(panel.Yaw(), -10.0 * pi / 180.0));
    // Another kind of panel takes the slot (a cutscene becomes a conversation): re-placed.
    CHECK(panel.Update(2, ++frame, head, true, settings, step) == Placement::KindChanged);
    CHECK(NearD(panel.Yaw(), 20.0 * pi / 180.0) && NearXr(panel.Anchor(), {0.2f, 1.6f, 0.0f}));
    // ... unless the head hasn't moved: then it stays exactly where it was.
    head = HeadAt(22, {0.21f, 1.6f, 0.0f});
    CHECK(panel.Update(1, ++frame, head, true, settings, step) == Placement::Kept);
    CHECK(NearD(panel.Yaw(), 20.0 * pi / 180.0));
    // Recenter: placed afresh next frame, even with the head where it was.
    panel.Recenter();
    CHECK(panel.Update(1, ++frame, head, true, settings, step) == Placement::Recentered);
    CHECK(NearD(panel.Yaw(), 22.0 * pi / 180.0));

    // No head when it appears: placed at the origin facing -Z, then in front of the head once found.
    WorldPanel blind;
    CHECK(blind.Update(0, 5, head, false, settings, step) == Placement::Appeared);
    CHECK(NearXr(blind.PoseOf(local).position, {0.0f, 0.0f, -1.4f}));
    CHECK(blind.Update(0, 6, head, false, settings, step) == Placement::Kept);
    CHECK(blind.Update(0, 7, head, true, settings, step) == Placement::HeadFound);
    CHECK(NearD(blind.Yaw(), 22.0 * pi / 180.0));
    // Following off: never follows.
    WorldPanelSettings never = settings;
    never.followAfter = 0.0f;
    head = HeadAt(150, {0.0f, 1.6f, 0.0f});
    for (std::uint64_t f = 8; f < 600; ++f) {
        CHECK(blind.Update(0, f, head, true, never, step) == Placement::Kept);
    }
    CHECK(NearD(blind.Yaw(), 22.0 * pi / 180.0));
    // The cinema screen (ScreenPanelSettings): placed once for the sequence. A lean, a turn past 70 degrees held for
    // seconds and a 2 s gap (a movie on the flat panel) leave it where it is; only Recenter moves it.
    {
        WorldPanelSettings const screen = ScreenPanelSettings();
        WorldPanel cinema;
        std::uint64_t f = 1000;
        CHECK(cinema.Update(4, f, HeadAt(0, {0.0f, 1.6f, 0.0f}), true, screen, step) == Placement::Appeared);
        XrVector3f const at = cinema.PoseOf({0.0f, 0.0f, -3.5f}).position;
        for (int i = 0; i < 600; ++i) {   // 10 s: leaning 0.4 m and looking 120 degrees away
            XrPosef const h = HeadAt(i < 300 ? 25.0 * std::sin(i * 0.05) : 120.0, {0.4f * static_cast<float>(std::sin(i * 0.02)), 1.6f, 0.2f});
            CHECK(cinema.Update(4, ++f, h, true, screen, step) == Placement::Kept);
        }
        f += 180;   // 2 s on the flat panel at 90 Hz
        CHECK(cinema.Update(4, f, HeadAt(40, {0.5f, 1.5f, 0.3f}), true, screen, step) == Placement::Kept);
        CHECK(NearXr(cinema.PoseOf({0.0f, 0.0f, -3.5f}).position, at) && NearD(cinema.Yaw(), 0.0));
        f += 400;   // a new sequence after gameplay: placed where the head is now
        CHECK(cinema.Update(4, f, HeadAt(40, {0.5f, 1.5f, 0.3f}), true, screen, step) == Placement::Appeared);
        cinema.Recenter();
        CHECK(cinema.Update(4, ++f, HeadAt(10, {0.5f, 1.5f, 0.3f}), true, screen, step) == Placement::Recentered);
    }
    // Two placements in one frame (the sequels' flat screen and their 3D cinema screen; the owner's ME2 title, 2026-11-18: "the
    // full-screen menu snaps after the head"): in one slot their kinds alternate, each a kind change, and a 6-degree turn
    // re-places it at the head; each in its own slot (world_panels::SlotOf) both stay put.
    {
        namespace wp = mevr::host::world_panels;
        WorldPanelSettings const screen = ScreenPanelSettings();
        WorldPanel shared;
        std::uint64_t f = 2000;
        shared.Update(1, f, HeadAt(0, {0.0f, 1.6f, 0.0f}), true, settings, step);
        shared.Update(4, f, HeadAt(0, {0.0f, 1.6f, 0.0f}), true, screen, step);
        bool replaced = false;
        for (int i = 1; i <= 10; ++i) {
            XrPosef const h = HeadAt(6.0 * i, {0.0f, 1.6f, 0.0f});
            ++f;
            replaced = shared.Update(1, f, h, true, settings, step) != Placement::Kept || replaced;
            replaced = shared.Update(4, f, h, true, screen, step) != Placement::Kept || replaced;
        }
        CHECK(replaced);  // why the two callers have slots of their own
        CHECK(wp::SlotOf(wp::Kind::CinemaScreen) != wp::SlotOf(wp::Kind::GameMenu));
        CHECK(wp::SlotOf(wp::Kind::CinemaScreen) != wp::SlotOf(wp::Kind::HalcyonMenu));
        CHECK(wp::SlotOf(wp::Kind::GameMenu) == wp::SlotOf(wp::Kind::Cutscene));  // LE1's flat screen: one slot, as before
        CHECK(wp::SlotOf(wp::Kind::CinemaScreen) < wp::kSlotCount && wp::SlotOf(wp::Kind::HalcyonMenu) < wp::kSlotCount);
        WorldPanel flat;
        WorldPanel cinema;
        f += 100;
        CHECK(flat.Update(1, f, HeadAt(0, {0.0f, 1.6f, 0.0f}), true, settings, step) == Placement::Appeared);
        CHECK(cinema.Update(4, f, HeadAt(0, {0.0f, 1.6f, 0.0f}), true, screen, step) == Placement::Appeared);
        for (int i = 1; i <= 10; ++i) {
            XrPosef const h = HeadAt(6.0 * i, {0.0f, 1.6f, 0.0f});
            ++f;
            CHECK(flat.Update(1, f, h, true, settings, step) == Placement::Kept);
            CHECK(cinema.Update(4, f, h, true, screen, step) == Placement::Kept);
        }
        CHECK(NearD(flat.Yaw(), 0.0) && NearD(cinema.Yaw(), 0.0));
    }
    // Offsets in the panel's frame (Halcyon's menu offsets): right is the panel's right.
    WorldPanel facingX;
    facingX.Update(0, 1, HeadAt(-90, {0.0f, 1.6f, 0.0f}), true, settings, step);
    CHECK(NearXr(facingX.PoseOf({0.3f, -0.1f, -1.0f}).position, {1.0f, 1.5f, 0.3f}));
}

// ---- Test loop: recordings, snapshot images, request files ------------------------------------

mevr::vr::recording::Frame RecordedFrame(std::int64_t timeNs, float x) {
    mevr::vr::recording::Frame frame;
    frame.timeNs = timeNs;
    frame.headValid = true;
    frame.views[0].pose = {{0.0f, 0.0f, 0.0f, 1.0f}, {x - 0.032f, 1.6f, 0.0f}};
    frame.views[1].pose = {{0.0f, 0.0f, 0.0f, 1.0f}, {x + 0.032f, 1.6f, 0.0f}};
    frame.views[0].fov = {-0.9f, 0.8f, 0.85f, -0.95f};
    frame.views[1].fov = {-0.8f, 0.9f, 0.85f, -0.95f};
    frame.controllersActive = true;
    for (int h = 0; h < 2; ++h) {
        auto& hand = frame.hands[h];
        hand.gripValid = hand.aimValid = true;
        hand.grip = {AxisAngle(0, 1, 0, 10.0 * h), {x + (h == 0 ? -0.2f : 0.2f), 1.1f, -0.3f}};
        hand.aim = {AxisAngle(1, 0, 0, -20.0), {x, 1.2f, -0.35f}};
        hand.trigger = 0.25f * static_cast<float>(h + 1);
        hand.squeeze = 0.5f;
        hand.stickX = -0.5f;
        hand.stickY = 1.0f;
        hand.primary = h == 1;
        hand.stickClick = h == 0;
        hand.menu = h == 0;
        hand.triggerTouchKnown = hand.thumbTouchKnown = h == 1;  // the left one sensorless (an old recording's controllers)
        hand.triggerTouch = h == 1;
        hand.thumbTouch = false;
    }
    return frame;
}

bool SamePose(XrPosef const& a, XrPosef const& b, double tolerance = 1e-5) {
    return NearD(a.orientation.x, b.orientation.x, tolerance) && NearD(a.orientation.y, b.orientation.y, tolerance) &&
        NearD(a.orientation.z, b.orientation.z, tolerance) && NearD(a.orientation.w, b.orientation.w, tolerance) &&
        NearD(a.position.x, b.position.x, tolerance) && NearD(a.position.y, b.position.y, tolerance) &&
        NearD(a.position.z, b.position.z, tolerance);
}

void TestPoseRecording() {
    using namespace mevr::vr::recording;
    std::vector<std::uint8_t> bytes;
    EncodeHeader(1234567890123, bytes);
    CHECK(bytes.size() == kHeaderBytes);
    Frame const a = RecordedFrame(0, 0.0f);
    Frame b = RecordedFrame(10'000'000, 1.0f);  // 10 ms later, 1 m to the right
    b.hands[1].aimValid = false;
    b.hands[0].primary = true;
    Frame c = RecordedFrame(20'000'000, 2.0f);
    c.headValid = false;
    EncodeFrame(a, bytes);
    CHECK(bytes.size() == kHeaderBytes + kFrameBytes);
    EncodeFrame(b, bytes);
    EncodeFrame(c, bytes);

    // Round trip: every field back as written.
    Recording rec;
    std::string error;
    bool truncated = true;
    CHECK(Decode(bytes.data(), bytes.size(), rec, &error, &truncated));
    CHECK(!truncated && rec.createdUnixMs == 1234567890123 && rec.frames.size() == 3);
    if (rec.frames.size() == 3) {
        Frame const& r = rec.frames[0];
        CHECK(r.timeNs == 0 && r.headValid && r.controllersActive);
        CHECK(SamePose(r.views[0].pose, a.views[0].pose) && SamePose(r.views[1].pose, a.views[1].pose));
        CHECK(r.views[1].fov.angleLeft == a.views[1].fov.angleLeft && r.views[0].fov.angleDown == a.views[0].fov.angleDown);
        for (int h = 0; h < 2; ++h) {
            CHECK(SamePose(r.hands[h].grip, a.hands[h].grip) && SamePose(r.hands[h].aim, a.hands[h].aim));
            CHECK(r.hands[h].trigger == a.hands[h].trigger && r.hands[h].squeeze == a.hands[h].squeeze);
            CHECK(r.hands[h].stickX == a.hands[h].stickX && r.hands[h].stickY == a.hands[h].stickY);
            CHECK(r.hands[h].primary == a.hands[h].primary && r.hands[h].stickClick == a.hands[h].stickClick &&
                r.hands[h].menu == a.hands[h].menu && r.hands[h].secondary == a.hands[h].secondary);
            CHECK(r.hands[h].gripValid && r.hands[h].aimValid);
            CHECK(r.hands[h].triggerTouch == a.hands[h].triggerTouch && r.hands[h].thumbTouch == a.hands[h].thumbTouch &&
                r.hands[h].triggerTouchKnown == a.hands[h].triggerTouchKnown && r.hands[h].thumbTouchKnown == a.hands[h].thumbTouchKnown);
        }
        CHECK(!rec.frames[1].hands[1].aimValid && rec.frames[1].hands[0].primary && !rec.frames[2].headValid);
    }
    CHECK(rec.DurationNs() == 20'000'000);

    // A partial last frame (the game closed mid-write) is dropped, not an error.
    std::vector<std::uint8_t> cut(bytes.begin(), bytes.end() - 100);
    CHECK(Decode(cut.data(), cut.size(), rec, &error, &truncated) && truncated && rec.frames.size() == 2);
    // Not a recording, or no frames.
    std::vector<std::uint8_t> junk(64, 0x41);
    CHECK(!Decode(junk.data(), junk.size(), rec, &error));
    CHECK(!Decode(bytes.data(), kHeaderBytes, rec, &error));
    CHECK(Decode(bytes.data(), bytes.size(), rec));

    // Sampling: halfway between a and b, positions interpolate, inputs hold the earlier frame.
    Frame s;
    CHECK(Sample(rec, 5'000'000, false, s));
    CHECK(s.headValid && NearD(s.views[0].pose.position.x, 0.5 - 0.032) && NearD(s.views[1].pose.position.x, 0.5 + 0.032));
    CHECK(NearD(s.hands[0].grip.position.x, 0.5 - 0.2) && !s.hands[0].primary);
    // The right aim pose is only valid in a: taken from a, not blended toward b's.
    CHECK(s.hands[1].aimValid && NearD(s.hands[1].aim.position.x, 0.0));
    // Orientations stay unit length.
    XrQuaternionf const& q = s.hands[1].grip.orientation;
    CHECK(NearD(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w, 1.0));
    // Between b and c, the head is only valid in b: held from b.
    CHECK(Sample(rec, 15'000'000, false, s) && s.headValid && NearD(s.views[0].pose.position.x, 1.0 - 0.032));
    CHECK(s.hands[0].primary);
    // Past the end: the last frame, and false; with loop, wrapped to the start.
    CHECK(!Sample(rec, 30'000'000, false, s) && s.timeNs == 20'000'000);
    CHECK(Sample(rec, 25'000'000, true, s) && NearD(s.views[0].pose.position.x, 0.5 - 0.032));
    // Before the start: the first frame.
    CHECK(Sample(rec, -5, false, s) && NearD(s.views[0].pose.position.x, -0.032));
    Recording empty;
    CHECK(!Sample(empty, 0, true, s));

    // Through a real file: the Writer streams what Load reads back (in this run's own temp folder, tests/TestTemp.hpp).
    std::filesystem::path const file = mevr::tests::TempRoot() / "mevr-tests-roundtrip.mevrrec";
    {
        Writer writer;
        CHECK(writer.Open(file, 42));
        CHECK(writer.Append(a) && writer.Append(b) && writer.Append(c) && writer.Frames() == 3);
    }
    Recording loaded;
    CHECK(Load(file, loaded, &error) && loaded.createdUnixMs == 42 && loaded.frames.size() == 3);
    if (loaded.frames.size() == 3) {
        CHECK(SamePose(loaded.frames[1].hands[0].grip, b.hands[0].grip) && loaded.frames[2].timeNs == c.timeNs);
    }
    CHECK(!Load(file.parent_path() / "mevr-tests-missing.mevrrec", loaded, &error));
}

void TestImageConvert() {
    using namespace mevr::vr::image;
    // FP16: 1.0, 0.5, 0, -2, a subnormal, infinity.
    CHECK(HalfToFloat(0x3C00) == 1.0f && HalfToFloat(0x3800) == 0.5f && HalfToFloat(0x0000) == 0.0f);
    CHECK(HalfToFloat(0xC000) == -2.0f && NearD(HalfToFloat(0x0001), 5.96046e-8, 1e-12));
    CHECK(std::isinf(HalfToFloat(0x7C00)));
    // sRGB transfer: ends, mid grey (linear 0.2140 is sRGB 0.5), and back.
    CHECK(LinearToSrgb8(0.0f) == 0 && LinearToSrgb8(1.0f) == 255 && LinearToSrgb8(4.0f) == 255 && LinearToSrgb8(-1.0f) == 0);
    CHECK(LinearToSrgb8(0.2140f) == 128 || LinearToSrgb8(0.2140f) == 127);
    CHECK(NearD(SrgbToLinear(LinearToSrgb(0.3f)), 0.3, 1e-5));

    // 8-bit: BGRA is swizzled; opaque forces alpha.
    std::uint8_t const bgra[8] = {10, 20, 30, 40, 1, 2, 3, 4};
    std::uint32_t out[2] = {};
    Options opaque;
    opaque.opaque = true;
    CHECK(ConvertRow(format::kB8G8R8A8UnormSrgb, bgra, 2, opaque, out));
    CHECK(out[0] == Pack(30, 20, 10, 255) && out[1] == Pack(3, 2, 1, 255));
    CHECK(ConvertRow(format::kR8G8B8A8Unorm, bgra, 2, Options{}, out) && out[0] == Pack(10, 20, 30, 40));
    // Premultiplied half-covered white: straight white at half alpha (in linear light: sRGB 188 is
    // linear 0.5).
    std::uint8_t const premul[4] = {188, 188, 188, 128};
    Options pre;
    pre.premultiplied = true;
    CHECK(ConvertRow(format::kR8G8B8A8UnormSrgb, premul, 1, pre, out));
    CHECK((out[0] & 0xFF) >= 254 && (out[0] >> 24) == 128);
    // Fully transparent premultiplied: no colour.
    std::uint8_t const clear[4] = {0, 0, 0, 0};
    CHECK(ConvertRow(format::kR8G8B8A8UnormSrgb, clear, 1, pre, out) && out[0] == 0);
    // FP16 scRGB: linear 0.5 encodes; the white scale maps 2.0 to 1.0.
    std::uint16_t const half[8] = {0x3800, 0x3800, 0x3800, 0x3C00, 0x4000, 0x0000, 0x0000, 0x3C00};
    Options hdr;
    hdr.whiteScale = 0.5f;
    CHECK(ConvertRow(format::kR16G16B16A16Float, half, 2, hdr, out));
    CHECK((out[0] & 0xFF) == LinearToSrgb8(0.25f) && (out[0] >> 24) == 255);
    CHECK((out[1] & 0xFF) == 255 && ((out[1] >> 8) & 0xFF) == 0);
    // 10:10:10:2: max red, opaque.
    std::uint32_t const r10 = 0x3FFu | (3u << 30);
    CHECK(ConvertRow(format::kR10G10B10A2Unorm, &r10, 1, Options{}, out) && out[0] == Pack(255, 0, 0, 255));
    CHECK(!ConvertRow(2, bgra, 1, Options{}, out) && !Supported(2) && BytesPerPixel(10) == 8);

    // Over: opaque source replaces, transparent keeps, half white over black is linear 0.5 (sRGB 188).
    CHECK(Over(Pack(1, 2, 3, 255), Pack(9, 9, 9, 255)) == Pack(9, 9, 9, 255));
    CHECK(Over(Pack(1, 2, 3, 255), Pack(9, 9, 9, 0)) == Pack(1, 2, 3, 255));
    std::uint32_t const grey = Over(Pack(0, 0, 0, 255), Pack(255, 255, 255, 128));
    CHECK((grey >> 24) == 255 && (grey & 0xFF) >= 187 && (grey & 0xFF) <= 189);
}

void TestLayerComposite() {
    using namespace mevr::vr::composite;
    using mevr::vr::image::Pack;
    // A 90-degree square FOV.
    XrFovf const fov{-0.785398f, 0.785398f, 0.785398f, -0.785398f};
    XrVector3f const center = EyeRay(fov, 0.5f, 0.5f);
    CHECK(NearD(center.x, 0.0) && NearD(center.y, 0.0) && center.z == -1.0f);
    XrVector3f const corner = EyeRay(fov, 0.0f, 0.0f);  // top left
    CHECK(NearD(corner.x, -1.0) && NearD(corner.y, 1.0));

    // A 1 m quad 2 m ahead, facing the eye.
    Image texture{2, 2, {Pack(255, 0, 0, 255), Pack(0, 255, 0, 255), Pack(0, 0, 255, 255), Pack(255, 255, 255, 255)}};
    Quad quad;
    quad.pose.position = {0.0f, 0.0f, -2.0f};
    quad.width = 1.0f;
    quad.height = 1.0f;
    quad.image = &texture;
    float u = 0.0f, v = 0.0f;
    CHECK(HitQuad(quad, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, u, v) && NearD(u, 0.5) && NearD(v, 0.5));
    // Up-left of the center: the texture's top-left quarter (v counts down).
    CHECK(HitQuad(quad, {0.0f, 0.0f, 0.0f}, {-0.125f, 0.125f, -1.0f}, u, v) && NearD(u, 0.25) && NearD(v, 0.25));
    CHECK(!HitQuad(quad, {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, -1.0f}, u, v));   // misses
    CHECK(!HitQuad(quad, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, u, v));    // points away
    CHECK(!HitQuad(quad, {0.0f, 0.0f, -3.0f}, {0.0f, 0.0f, 1.0f}, u, v));   // from behind

    // Into a black 40x40 eye image: the quad spans tan = 0.25 either side, i.e. the middle 10 pixels.
    Image eye{40, 40, std::vector<std::uint32_t>(1600, Pack(0, 0, 0, 255))};
    Eye view;
    view.fov = fov;
    std::size_t const covered = Draw(eye, view, quad);
    CHECK(covered == 100);
    CHECK(eye.At(16, 16) == Pack(255, 0, 0, 255));   // top left: red
    CHECK(eye.At(23, 16) == Pack(0, 255, 0, 255));   // top right: green
    CHECK(eye.At(16, 23) == Pack(0, 0, 255, 255));   // bottom left: blue
    CHECK(eye.At(10, 10) == Pack(0, 0, 0, 255));     // outside: untouched
    // The eye turned 90 degrees left sees nothing of it.
    Image eye2{40, 40, std::vector<std::uint32_t>(1600, Pack(0, 0, 0, 255))};
    view.pose.orientation = AxisAngle(0, 1, 0, 90);
    CHECK(Draw(eye2, view, quad) == 0);
    // Both turned: the quad at the origin facing +X (its +Z turned 90 degrees about +Y), the eye
    // 2 m along +X looking back along -X (its -Z turned the same way).
    quad.pose.orientation = AxisAngle(0, 1, 0, 90);
    quad.pose.position = {0.0f, 0.0f, 0.0f};
    view.pose.position = {2.0f, 0.0f, 0.0f};
    CHECK(Draw(eye2, view, quad) == 100);
    // Alpha: a half-transparent white quad shows grey over black.
    Image white{1, 1, {Pack(255, 255, 255, 128)}};
    quad.image = &white;
    Image eye3{40, 40, std::vector<std::uint32_t>(1600, Pack(0, 0, 0, 255))};
    CHECK(Draw(eye3, view, quad) == 100);
    CHECK((eye3.At(20, 20) & 0xFF) >= 187 && (eye3.At(20, 20) & 0xFF) <= 189);
    quad.blend = false;  // opaque: alpha ignored
    CHECK(Draw(eye3, view, quad) == 100 && eye3.At(20, 20) == Pack(255, 255, 255, 255));
}

// The colour correction (core/vr/Colour, research/27): the CPU reference the shader mirrors (tools/colour-preview
// checks the shader against it on a GPU), the presets, the headset detection and the settings file.
void TestTonemap() {
    namespace cv = mevr::vr::colour;
    auto approx = [](float a, float b, float tolerance = 1e-4f) { return std::abs(a - b) <= tolerance; };

    // Names and the file's spellings.
    CHECK(cv::ParseTonemap("aces") == cv::Tonemap::Aces && cv::ParseTonemap(" Hable ") == cv::Tonemap::Hable);
    CHECK(cv::ParseTonemap("REINHARD") == cv::Tonemap::Reinhard && cv::ParseTonemap("off") == cv::Tonemap::Clip);
    CHECK(cv::ParseTonemap("clip") == cv::Tonemap::Clip && !cv::ParseTonemap("filmicx").has_value());
    CHECK(std::string(cv::Name(cv::Tonemap::Hable)) == "hable");
    CHECK(!cv::TonemapActive(cv::Hdr{}) && cv::TonemapActive(cv::Hdr{cv::Tonemap::Aces, 0.0f, 4.0f}));
    cv::Hdr wild{cv::Tonemap::Aces, 9.0f, 0.1f};
    CHECK(approx(cv::ClampedHdr(wild).exposure, 3.0f) && approx(cv::ClampedHdr(wild).white, 1.0f));

    // The constants carry the exposure as a multiplier and the mode in seed.y; the old overload is the clip.
    cv::Constants const plain = cv::MakeConstants(cv::Settings{}, 0.0f, true, 0);
    CHECK(plain.seed[1] == 0u && approx(plain.misc[2], 1.0f));
    cv::Constants const aces = cv::MakeConstants(cv::Settings{}, 0.0f, true, 0, cv::Hdr{cv::Tonemap::Aces, 1.0f, 4.0f});
    CHECK(aces.seed[1] == 1u && approx(aces.misc[2], 2.0f) && approx(aces.misc[3], 4.0f));

    // The clip: unchanged at or below 1, divided by the largest channel above it (hue kept).
    CHECK(approx(cv::Tone(plain, {0.25f, 0.5f, 1.0f})[1], 0.5f));
    cv::Rgb const clipped = cv::Tone(plain, {4.0f, 2.0f, 1.0f});
    CHECK(approx(clipped[0], 1.0f) && approx(clipped[1], 0.5f) && approx(clipped[2], 0.25f));
    // An encoded (8-bit) source gets the clip whatever the mode: its values never pass 1.
    cv::Constants const acesEncoded = cv::MakeConstants(cv::Settings{}, 0.0f, false, 0, cv::Hdr{cv::Tonemap::Aces, 0.0f, 4.0f});
    CHECK(approx(cv::Tone(acesEncoded, {0.5f, 0.5f, 0.5f})[0], 0.5f));

    // ACES: black stays black, monotonic, paper white lands near 0.80, highlights roll off below 1.
    cv::Constants const aces0 = cv::MakeConstants(cv::Settings{}, 0.0f, true, 0, cv::Hdr{cv::Tonemap::Aces, 0.0f, 4.0f});
    CHECK(approx(cv::Tone(aces0, {0.0f, 0.0f, 0.0f})[0], 0.0f));
    CHECK(approx(cv::Tone(aces0, {1.0f, 1.0f, 1.0f})[0], 0.8038f, 0.002f));
    float last = 0.0f;
    bool monotonic = true;
    for (float x = 0.0f; x <= 16.0f; x += 0.125f) {
        float const y = cv::Tone(aces0, {x, x, x})[0];
        monotonic = monotonic && y >= last - 1e-6f && y <= 1.0f;
        last = y;
    }
    CHECK(monotonic && cv::Tone(aces0, {8.0f, 8.0f, 8.0f})[0] > 0.98f);
    // Exposure: +1 stop doubles the input before the curve.
    CHECK(approx(cv::Tone(aces, {0.5f, 0.5f, 0.5f})[0], cv::Tone(aces0, {1.0f, 1.0f, 1.0f})[0]));

    // Hable and Reinhard: `white` reaches 1.0 exactly, below it the curve is below the identity's clip.
    cv::Constants const hable = cv::MakeConstants(cv::Settings{}, 0.0f, true, 0, cv::Hdr{cv::Tonemap::Hable, 0.0f, 4.0f});
    cv::Constants const reinhard = cv::MakeConstants(cv::Settings{}, 0.0f, true, 0, cv::Hdr{cv::Tonemap::Reinhard, 0.0f, 4.0f});
    CHECK(approx(cv::Tone(hable, {4.0f, 4.0f, 4.0f})[0], 1.0f, 1e-5f));
    CHECK(approx(cv::Tone(reinhard, {4.0f, 4.0f, 4.0f})[0], 1.0f, 1e-5f));
    CHECK(cv::Tone(hable, {1.0f, 1.0f, 1.0f})[0] < 1.0f && cv::Tone(hable, {1.0f, 1.0f, 1.0f})[0] > 0.5f);
    CHECK(cv::Tone(reinhard, {1.0f, 1.0f, 1.0f})[0] < 1.0f && cv::Tone(reinhard, {1.0f, 1.0f, 1.0f})[0] > 0.5f);
    CHECK(approx(cv::Tone(hable, {0.0f, 0.0f, 0.0f})[0], 0.0f, 1e-5f) && approx(cv::Tone(reinhard, {0.0f, 0.0f, 0.0f})[0], 0.0f));

    // Hue kept (research/27 section 7d): the curve on the largest channel and the pixel scaled by the ratio, so the
    // channels' ratios survive; hue 0 is the per-channel result; grey is the same either way.
    cv::Hdr const defaults{};
    CHECK(approx(defaults.hue, 1.0f) && approx(defaults.desat, 0.15f) && approx(defaults.sat, 0.7f));
    cv::Hdr const wildHue{cv::Tonemap::Aces, 0.0f, 4.0f, 2.0f, -1.0f, 3.0f};
    CHECK(approx(cv::ClampedHdr(wildHue).hue, 1.0f) && approx(cv::ClampedHdr(wildHue).desat, 0.0f) && approx(cv::ClampedHdr(wildHue).sat, 1.0f));
    cv::Constants const kept = cv::MakeConstants(cv::Settings{}, 0.0f, true, 0, cv::Hdr{cv::Tonemap::Aces, 0.0f, 4.0f, 1.0f, 0.0f, 1.0f});
    cv::Constants const perChannel = cv::MakeConstants(cv::Settings{}, 0.0f, true, 0, cv::Hdr{cv::Tonemap::Aces, 0.0f, 4.0f, 0.0f, 0.0f, 1.0f});
    CHECK(approx(kept.hdr[0], 1.0f) && approx(kept.hdr[1], 0.0f) && approx(kept.hdr[2], 1.0f) && approx(perChannel.hdr[0], 0.0f));
    cv::Rgb const k1 = cv::Tone(kept, {2.0f, 1.0f, 0.5f});
    CHECK(approx(k1[0], cv::Tone(aces0, {2.0f, 2.0f, 2.0f})[0]) && approx(k1[1], 0.5f * k1[0]) && approx(k1[2], 0.25f * k1[0]));
    cv::Rgb const p1 = cv::Tone(perChannel, {2.0f, 1.0f, 0.5f});
    CHECK(approx(p1[0], cv::Tone(aces0, {2.0f, 2.0f, 2.0f})[0]) && approx(p1[1], cv::Tone(aces0, {1.0f, 1.0f, 1.0f})[0]));
    CHECK(approx(p1[2], cv::Tone(aces0, {0.5f, 0.5f, 0.5f})[0]) && !approx(p1[2] / p1[0], 0.25f, 0.05f));
    CHECK(approx(cv::Tone(kept, {3.0f, 3.0f, 3.0f})[0], cv::Tone(perChannel, {3.0f, 3.0f, 3.0f})[0]));
    CHECK(approx(cv::Tone(kept, {0.0f, 0.0f, 0.0f})[2], 0.0f));
    // The path to white: a pixel far above its curve moves toward the curve's grey (its largest channel stays at
    // the curve); a pixel below the curve's value is untouched.
    cv::Constants const toWhite = cv::MakeConstants(cv::Settings{}, 0.0f, true, 0, cv::Hdr{cv::Tonemap::Aces, 0.0f, 4.0f, 1.0f, 0.15f, 1.0f});
    cv::Rgb const w1 = cv::Tone(toWhite, {8.0f, 4.0f, 2.0f});
    CHECK(approx(w1[0], cv::Tone(aces0, {8.0f, 8.0f, 8.0f})[0]) && w1[2] / w1[0] > 0.55f && w1[2] / w1[0] < 0.75f);
    cv::Rgb const w2 = cv::Tone(toWhite, {0.5f, 0.25f, 0.125f});
    CHECK(approx(w2[1], 0.5f * w2[0]) && approx(w2[2], 0.25f * w2[0]));
    // The chroma before the curve: half way toward Rec. 709 luminance.
    cv::Constants const chroma = cv::MakeConstants(cv::Settings{}, 0.0f, true, 0, cv::Hdr{cv::Tonemap::Aces, 0.0f, 4.0f, 1.0f, 0.0f, 0.5f});
    cv::Rgb const s1 = cv::Tone(chroma, {2.0f, 1.0f, 0.5f});
    CHECK(approx(s1[1] / s1[0], 0.6852f, 0.002f) && approx(s1[2] / s1[0], 0.5278f, 0.002f));
    cv::Resolved const r2 = cv::Resolve(cv::ParseSection("toneHue=0.5\r\ntoneDesat=0.3\r\ntoneSat=0.8\r\n"), cv::Section{}, cv::Detection{});
    CHECK(approx(r2.hdr.hue, 0.5f) && approx(r2.hdr.desat, 0.3f) && approx(r2.hdr.sat, 0.8f));

    // The file: tonemap, exposure and white from [Colour], the headset's section first.
    cv::Section common = cv::ParseSection("tonemap=aces\r\nexposure=0.5\r\nwhite=6\r\n");
    cv::Section headset = cv::ParseSection("tonemap=hable\r\n");
    cv::Resolved const r = cv::Resolve(common, headset, cv::Detection{});
    CHECK(r.hdr.tonemap == cv::Tonemap::Hable && approx(r.hdr.exposure, 0.5f) && approx(r.hdr.white, 6.0f));
    CHECK(cv::Resolve(cv::Section{}, cv::Section{}, cv::Detection{}).hdr.tonemap == cv::Tonemap::Clip);

    // The shader text names the hook and the modes.
    std::string const prelude = cv::ShaderPrelude();
    CHECK(prelude.find("#define MEVR_TONE(c) MevrTone(c)") != std::string::npos);
    CHECK(prelude.find("MevrAces") != std::string::npos && prelude.find("MevrHableCurve") != std::string::npos);
}

void TestColour() {
    namespace cv = mevr::vr::colour;
    auto grey = [](cv::Constants const& k, float v) { return cv::Grade(k, {v, v, v})[0]; };
    auto approx = [](float a, float b, float tolerance = 1e-5f) { return std::abs(a - b) <= tolerance; };

    // Neutral is the identity, and is detected as neutral (so the raw path runs).
    CHECK(cv::IsNeutral(cv::Settings{}));
    CHECK(cv::IsNeutral(cv::Preset(cv::Profile::Neutral)) && cv::IsNeutral(cv::Preset(cv::Profile::Auto)));
    CHECK(!cv::IsNeutral(cv::Preset(cv::Profile::Quest)) && !cv::IsNeutral(cv::Preset(cv::Profile::Vivid)));
    cv::Settings almost;
    almost.contrast = 1.0003f;  // within half a slider step
    CHECK(cv::IsNeutral(almost));
    almost.contrast = 1.01f;
    CHECK(!cv::IsNeutral(almost));
    {
        cv::Constants const k = cv::MakeConstants(cv::Settings{}, 0.0f, false, 0);
        bool identity = true;
        for (int i = 0; i <= 255; ++i) {
            float const v = static_cast<float>(i) / 255.0f;
            cv::Rgb const out = cv::Grade(k, {v, 1.0f - v, 0.5f * v});
            identity = identity && approx(out[0], v) && approx(out[1], 1.0f - v) && approx(out[2], 0.5f * v);
            cv::Rgb const stored = cv::Correct(k, {v, v, v}, 7, 9, false);
            identity = identity && cv::ToUnorm8(stored[0]) == i;
        }
        CHECK(identity);
    }

    // Each operation: its direction, and what it keeps.
    {
        cv::Settings s;
        s.contrast = 1.2f;
        cv::Constants const k = cv::MakeConstants(s, 0.0f, false, 0);
        CHECK(approx(grey(k, 0.0f), 0.0f) && approx(grey(k, 1.0f), 1.0f) && approx(grey(k, 0.5f), 0.5f));
        CHECK(grey(k, 0.25f) < 0.25f && grey(k, 0.75f) > 0.75f);
        float const slope = (grey(k, 0.501f) - grey(k, 0.499f)) / 0.002f;  // the slope at mid-grey is the setting
        CHECK(approx(slope, 1.2f, 0.01f));
        s.contrast = 0.8f;
        cv::Constants const flat = cv::MakeConstants(s, 0.0f, false, 0);
        CHECK(grey(flat, 0.25f) > 0.25f && grey(flat, 0.75f) < 0.75f && approx(grey(flat, 0.0f), 0.0f));
    }
    {
        cv::Settings s;
        s.gamma = 0.8f;  // Virtual Desktop's direction: below 1 darker
        cv::Constants const k = cv::MakeConstants(s, 0.0f, false, 0);
        CHECK(approx(grey(k, 0.5f), std::pow(0.5f, 1.25f)) && approx(grey(k, 0.0f), 0.0f) && approx(grey(k, 1.0f), 1.0f));
        s.gamma = 1.25f;
        CHECK(grey(cv::MakeConstants(s, 0.0f, false, 0), 0.5f) > 0.5f);
    }
    {
        cv::Settings s;
        s.black = -0.05f;  // deeper: 0.05 and below become black, white stays
        cv::Constants const k = cv::MakeConstants(s, 0.0f, false, 0);
        CHECK(approx(grey(k, 0.05f), 0.0f) && approx(grey(k, 0.03f), 0.0f) && approx(grey(k, 1.0f), 1.0f));
        CHECK(approx(grey(k, 0.525f), 0.5f));
        s.black = 0.05f;  // lifted
        cv::Constants const lifted = cv::MakeConstants(s, 0.0f, false, 0);
        CHECK(approx(grey(lifted, 0.0f), 0.05f / 1.05f) && approx(grey(lifted, 1.0f), 1.0f));
    }
    {
        cv::Settings s;
        s.brightness = 1.2f;
        s.gain = {1.0f, 0.5f, 1.0f};
        cv::Constants const k = cv::MakeConstants(s, 0.0f, false, 0);
        cv::Rgb const out = cv::Grade(k, {0.5f, 0.5f, 0.9f});
        CHECK(approx(out[0], 0.6f) && approx(out[1], 0.3f) && approx(out[2], 1.0f));  // the blue clips
    }
    {
        cv::Settings s;
        s.saturation = 0.0f;
        cv::Constants const k = cv::MakeConstants(s, 0.0f, false, 0);
        cv::Rgb const out = cv::Grade(k, {1.0f, 0.0f, 0.0f});
        CHECK(approx(out[0], 0.2126f) && approx(out[1], 0.2126f) && approx(out[2], 0.2126f));
        s.saturation = 1.5f;
        cv::Rgb const more = cv::Grade(cv::MakeConstants(s, 0.0f, false, 0), {0.6f, 0.4f, 0.4f});
        float const y = 0.2126f * 0.6f + 0.7152f * 0.4f + 0.0722f * 0.4f;
        CHECK(approx(more[0], y + 1.5f * (0.6f - y)) && approx(more[1], y + 1.5f * (0.4f - y)));
        cv::Rgb const greyStays = cv::Grade(cv::MakeConstants(s, 0.0f, false, 0), {0.3f, 0.3f, 0.3f});
        CHECK(approx(greyStays[0], 0.3f) && approx(greyStays[2], 0.3f));
    }

    // The presets: monotonic, black and white kept, darker mid-tones, more contrast.
    for (cv::Profile const p : {cv::Profile::Quest, cv::Profile::Vivid}) {
        cv::Constants const k = cv::MakeConstants(cv::Preset(p), 0.0f, false, 0);
        bool monotonic = true;
        float last = -1.0f;
        for (int i = 0; i <= 255; ++i) {
            float const v = grey(k, static_cast<float>(i) / 255.0f);
            monotonic = monotonic && v >= last;
            last = v;
        }
        CHECK(monotonic);
        CHECK(approx(grey(k, 0.0f), 0.0f) && approx(grey(k, 1.0f), 1.0f));
        CHECK(grey(k, 0.5f) < 0.5f);
        cv::Rgb const red = cv::Grade(k, {0.6f, 0.3f, 0.3f});
        CHECK(red[0] - red[1] > 0.3f * 1.05f);  // more colour
    }
    CHECK(cv::Preset(cv::Profile::Vivid).saturation > cv::Preset(cv::Profile::Quest).saturation);

    // Out-of-range values are clamped; NaN is the identity.
    {
        cv::Settings s;
        s.brightness = 9.0f;
        s.contrast = -1.0f;
        s.saturation = std::nanf("");
        s.gamma = 0.01f;
        s.black = 1.0f;
        s.gain = {0.0f, 2.0f, std::numeric_limits<float>::infinity()};
        cv::Settings const c = cv::Clamped(s);
        CHECK(c.brightness == 1.5f && c.contrast == 0.5f && c.saturation == 1.0f && c.gamma == 0.5f && c.black == 0.2f);
        CHECK(c.gain[0] == 0.5f && c.gain[1] == 1.5f && c.gain[2] == 1.0f);
    }

    // The constants as the shader reads them.
    {
        cv::Settings s;
        s.gamma = 0.8f;
        s.contrast = 1.1f;
        s.brightness = 1.2f;
        s.gain = {1.0f, 0.9f, 1.1f};
        cv::Constants const k = cv::MakeConstants(s, 0.5f, true, 3u);
        CHECK(approx(k.tone[1], 1.25f) && approx(k.tone[2], 0.2f) && approx(k.gain[1], 1.08f) && approx(k.gain[2], 1.32f));
        CHECK(approx(k.misc[0], 0.5f / 255.0f) && k.misc[1] == 1.0f && k.seed[0] == 3u);
        CHECK(cv::MakeConstants(s, 0.5f, false, 0).misc[1] == 0.0f);
    }

    // The linear path is the encoded path wrapped in a decode and an encode.
    {
        cv::Constants const k = cv::MakeConstants(cv::Preset(cv::Profile::Quest), 0.0f, true, 0);
        cv::Constants const e = cv::MakeConstants(cv::Preset(cv::Profile::Quest), 0.0f, false, 0);
        bool same = true;
        for (int i = 0; i <= 255; i += 5) {
            float const v = static_cast<float>(i) / 255.0f;
            cv::Rgb const lin = cv::Correct(k, {cv::Decode(v), cv::Decode(v), cv::Decode(v)}, 1, 1, true);
            cv::Rgb const enc = cv::Correct(e, {v, v, v}, 1, 1, false);
            same = same && approx(cv::Encode(lin[0]), enc[0], 2e-5f);
        }
        CHECK(same);
        CHECK(approx(cv::Encode(cv::Decode(0.5f)), 0.5f) && approx(cv::Decode(1.0f), 1.0f) && cv::Encode(0.0f) == 0.0f);
    }

    // The dither: triangular in (-1, 1), mean 0, the same at the same pixel, different per seed.
    {
        double sum = 0.0;
        int inner = 0;
        bool inRange = true;
        int const n = 256 * 256;
        for (std::uint32_t y = 0; y < 256; ++y) {
            for (std::uint32_t x = 0; x < 256; ++x) {
                float const d = cv::Dither(x, y, 0);
                inRange = inRange && d > -1.0f && d < 1.0f;
                sum += d;
                inner += std::abs(d) < 0.5f ? 1 : 0;
            }
        }
        CHECK(inRange);
        CHECK(std::abs(sum / n) < 0.01);
        CHECK(std::abs(static_cast<double>(inner) / n - 0.75) < 0.02);  // triangular: 3/4 within half its reach
        CHECK(cv::Dither(10, 20, 0) == cv::Dither(10, 20, 0) && cv::Dither(10, 20, 0) != cv::Dither(10, 20, 1));
    }
    // ... and what it is for: a level between two 8-bit steps averages closer to its value over an area.
    {
        cv::Constants const without = cv::MakeConstants(cv::Settings{}, 0.0f, false, 0);
        cv::Constants const with = cv::MakeConstants(cv::Settings{}, 0.5f, false, 0);
        float const v = (100.0f + 0.4f) / 255.0f;
        double plain = 0.0;
        double dithered = 0.0;
        int maxStep = 0;
        for (std::uint32_t y = 0; y < 128; ++y) {
            for (std::uint32_t x = 0; x < 128; ++x) {
                plain += cv::ToUnorm8(cv::Correct(without, {v, v, v}, x, y, false)[0]);
                int const q = cv::ToUnorm8(cv::Correct(with, {v, v, v}, x, y, false)[0]);
                dithered += q;
                maxStep = std::max(maxStep, std::abs(q - 100));
            }
        }
        double const target = 100.4;
        CHECK(std::abs(plain / (128.0 * 128.0) - target) > 0.35);
        CHECK(std::abs(dithered / (128.0 * 128.0) - target) < 0.15);
        CHECK(maxStep <= 1);  // never more than one step from the value
    }

    // Profiles by name.
    CHECK(cv::ParseProfile("Quest") == cv::Profile::Quest && cv::ParseProfile(" quest streamed ") == cv::Profile::Quest);
    CHECK(cv::ParseProfile("AUTO") == cv::Profile::Auto && cv::ParseProfile("custom") == cv::Profile::Custom);
    CHECK(!cv::ParseProfile("sepia").has_value());
    for (cv::Profile const p : {cv::Profile::Auto, cv::Profile::Neutral, cv::Profile::Quest, cv::Profile::Vivid, cv::Profile::Custom}) {
        CHECK(cv::ParseProfile(cv::Name(p)) == p);
    }

    // Headsets, as the runtimes name them (the user's PS VR2 on SteamVR in our logs; the others from research/27).
    {
        cv::Detection const psvr2 = cv::Detect("SteamVR/OpenXR", "SteamVR/OpenXR : playstation_vr2");
        CHECK(psvr2.display == cv::Display::Oled && psvr2.automatic == cv::Profile::Neutral);
        CHECK(cv::Detect("Oculus", "Meta Quest 3").automatic == cv::Profile::Quest);
        CHECK(cv::Detect("Oculus", "Oculus Quest2").automatic == cv::Profile::Quest);
        CHECK(cv::Detect("VirtualDesktopXR", "Meta Quest Pro").automatic == cv::Profile::Quest);
        CHECK(cv::Detect("VirtualDesktopXR", "").automatic == cv::Profile::Quest);
        CHECK(cv::Detect("SteamVR/OpenXR", "SteamVR/OpenXR : oculus").display == cv::Display::QuestStreamed);
        CHECK(cv::Detect("SteamVR/OpenXR", "SteamVR/OpenXR : vrlink").automatic == cv::Profile::Quest);
        CHECK(cv::Detect("SteamVR/OpenXR", "SteamVR/OpenXR : lighthouse").automatic == cv::Profile::Neutral);
        CHECK(cv::Detect("SteamVR/OpenXR", "SteamVR/OpenXR : pico").automatic == cv::Profile::Neutral);
        CHECK(cv::Detect("Oculus", "Oculus Rift S").display == cv::Display::Wired);
        CHECK(cv::Detect("Windows Mixed Reality Runtime", "Reverb G2").automatic == cv::Profile::Neutral);
        CHECK(cv::Detect("", "").automatic == cv::Profile::Neutral);
        CHECK(!psvr2.why.empty());
        // SteamVR's own direct mode (ME2's query waits off by default, research/125 section 7c): not a streamed headset,
        // not another runtime, not before the system is named.
        CHECK(cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : playstation_vr2"));
        CHECK(cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : lighthouse"));
        CHECK(cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : holographic"));
        CHECK(cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : pimax"));
        CHECK(!cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : oculus"));
        CHECK(!cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : vrlink"));
        CHECK(!cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : alvr_server"));
        CHECK(!cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : virtualdesktop"));
        CHECK(!cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : Quest 3"));
        CHECK(!cv::WiredSteamVr("SteamVR/OpenXR", "SteamVR/OpenXR : "));
        CHECK(!cv::WiredSteamVr("SteamVR/OpenXR", ""));
        CHECK(!cv::WiredSteamVr("Oculus", "Oculus Rift S"));
        CHECK(!cv::WiredSteamVr("Oculus", "Meta Quest 3"));
        CHECK(!cv::WiredSteamVr("Windows Mixed Reality Runtime", "Reverb G2"));
        CHECK(!cv::WiredSteamVr("", ""));
    }
    CHECK(cv::HeadsetKey("SteamVR/OpenXR", "SteamVR/OpenXR : playstation_vr2") == "steamvr_openxr_playstation_vr2");
    CHECK(cv::HeadsetKey("Oculus", "Meta Quest 3") == "oculus__meta_quest_3");
    CHECK(cv::HeadsetKey("VirtualDesktopXR", "Meta Quest 3") == "virtualdesktopxr__meta_quest_3");
    CHECK(cv::HeadsetKey("Oculus", "").empty());

    // The settings file: [Colour] for any headset, [Colour.<key>] for this one, key by key.
    {
        cv::Section const parsed = cv::ParseSection("Profile = Quest ; the preset\r\nContrast=1.2\n;gamma=0.5\n\n[next]\nblack = -0.02\n");
        CHECK(parsed.size() == 3 && parsed.at("profile") == "Quest" && parsed.at("contrast") == "1.2" && parsed.at("black") == "-0.02");
        cv::Detection const psvr2 = cv::Detect("SteamVR/OpenXR", "SteamVR/OpenXR : playstation_vr2");
        cv::Detection const quest = cv::Detect("Oculus", "Meta Quest 3");
        cv::Resolved const none = cv::Resolve({}, {}, psvr2);
        CHECK(none.chosen == cv::Profile::Auto && none.effective == cv::Profile::Neutral && cv::IsNeutral(none.settings));
        CHECK(!none.compare && none.dither == 0.5f);
        cv::Resolved const automatic = cv::Resolve({{"profile", "auto"}}, {}, quest);
        CHECK(automatic.effective == cv::Profile::Quest && automatic.settings.gamma == cv::Preset(cv::Profile::Quest).gamma);
        cv::Section const common{{"profile", "vivid"}, {"contrast", "1.3"}, {"compare", "1"}, {"dither", "7"}};
        cv::Section const own{{"profile", "custom"}, {"saturation", "1.4"}, {"contrast", "nonsense"}};
        cv::Resolved const custom = cv::Resolve(common, own, quest);
        CHECK(custom.chosen == cv::Profile::Custom && custom.effective == cv::Profile::Custom);
        CHECK(custom.settings.saturation == 1.4f && custom.settings.contrast == 1.3f);  // a bad value falls through to [Colour]
        CHECK(custom.compare && custom.dither == 2.0f);
        cv::Resolved const common_only = cv::Resolve(common, {{"profile", "sepia"}}, quest);
        CHECK(common_only.chosen == cv::Profile::Vivid && common_only.settings.contrast == cv::Preset(cv::Profile::Vivid).contrast);
        CHECK(common_only.custom.contrast == 1.3f);  // the custom values are kept for when Custom is chosen
    }
}

void TestColourStrip() {
    namespace cv = mevr::vr::colour;
    cv::Strip const s = cv::TestStrip(1024, 576);
    CHECK(s.width == 1024 && s.height == 576 && s.pixels.size() == 1024u * 576u);
    int const band = 576 / cv::kStripBands;
    auto at = [&](int x, int b) { return s.pixels[static_cast<std::size_t>(b * band + band / 2) * 1024 + x]; };
    auto grey = [](std::uint32_t p) { return static_cast<int>(p & 0xFFu); };
    CHECK(grey(at(0, 0)) == 0 && grey(at(1023, 0)) == 255 && grey(at(512, 0)) == 128);   // 17 steps
    CHECK(grey(at(0, 1)) == 0 && grey(at(1023, 1)) == 255);                              // the ramp
    CHECK(grey(at(0, 2)) == 0 && grey(at(1023, 2)) == 30 && grey(at(100, 2)) == 2);      // near black
    CHECK(grey(at(0, 3)) == 225 && grey(at(1023, 3)) == 255);                            // near white
    CHECK(at(0, 4) == (115u | (82u << 8) | (68u << 16) | 0xFF000000u));                  // dark skin
    CHECK(at(0, 5) == (255u | 0xFF000000u) && at(1023, 5) == (128u | (128u << 8) | 0xFF000000u));  // red .. half yellow
    bool opaque = true;
    for (std::uint32_t const p : s.pixels) {
        opaque = opaque && (p >> 24) == 0xFFu;
    }
    CHECK(opaque);
    CHECK(cv::TestStrip(10, 10).width == 96);
}

void TestPng() {
    using mevr::vr::image::Pack;
    // COM for WIC, as the snapshot worker has it.
    HRESULT const co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::vector<std::uint32_t> pixels;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 5; ++x) {
            pixels.push_back(Pack(static_cast<std::uint8_t>(x * 50), static_cast<std::uint8_t>(y * 100), 7,
                static_cast<std::uint8_t>(255 - x * 40)));
        }
    }
    std::filesystem::path const file = mevr::tests::TempRoot() / "mevr-tests-snapshot.png";
    std::string error;
    CHECK(mevr::png::Write(file, 5, 3, pixels.data(), &error));
    int width = 0, height = 0;
    std::vector<std::uint32_t> back;
    CHECK(mevr::png::Read(file, width, height, back, &error));
    CHECK(width == 5 && height == 3 && back == pixels);  // lossless, RGBA order and alpha kept
    CHECK(!mevr::png::Write(file, 0, 3, pixels.data(), &error) && !error.empty());
    CHECK(!mevr::png::Read(file.parent_path() / "mevr-tests-missing.png", width, height, back, &error));
    if (SUCCEEDED(co)) {
        CoUninitialize();
    }
}

void TestFrameProbe() {
    using namespace mevr::vr::frame_probe;
    CHECK(std::string(PointName(kStart)) == "start" && std::string(PointName(kEnd)) == "end" &&
        std::string(PointName(kPointCount)) == "?");
    CHECK(GpuIndex(kStart) == 0 && GpuIndex(kPass0) == 1 && GpuIndex(kEnd) == 4 && GpuIndex(kWaitBegin) == -1);

    Clocks clocks;
    clocks.qpcFrequency = 1e7;
    clocks.cycleFrequency = 3e9;
    clocks.gpuFrequency = 1e9;
    clocks.originQpc = 1000;
    // One sync: its offset everywhere. Two: a straight line between them (drift).
    clocks.syncBegin = {1000, 5.0, true};
    CHECK(NearD(GpuOffsetAt(clocks, 999999), 5.0));
    clocks.syncEnd = {1000 + 100'000'000, 5.002, true};  // 10 s later, 2 ms of drift
    CHECK(NearD(GpuOffsetAt(clocks, 1000 + 50'000'000), 5.001, 1e-9));
    clocks.syncEnd.valid = false;

    Frame frame;
    frame.qpc[kStart] = 1000 + 100'000;    // 10 ms after the origin
    frame.qpc[kPresent] = 1000 + 180'000;  // 18 ms
    frame.cycles[kStart] = 3'000'000;
    frame.cycles[kPresent] = 6'000'000;    // 1 ms busy
    frame.draws[kStart] = 0xFFFFFFF0u;
    frame.draws[kPresent] = 0x10u;         // 32 draws across the counter's wrap
    double const originSeconds = 1000.0 / 1e7;
    frame.gpu[GpuIndex(kStart)] = static_cast<std::uint64_t>(std::llround((originSeconds + 0.0105 + 5.0) * 1e9));
    frame.gpuValid = true;
    frame.xrFrame = true;
    frame.displayPeriodNs = 11'111'111;
    frame.swapchainWaitQpc = 5'000;        // 0.5 ms
    frame.accessViolations = 3;
    frame.pass0Marks = 1;
    std::string const header = FrameCsvHeader();
    std::string const row = FrameCsvRow(7, frame, clocks);
    std::string const noStages = std::string(kStageRenders * kStageCount, ',') + ",0\n";   // the GPU stages: none
    CHECK(header.starts_with("frame,t_start,busy_start,draws_start,t_pass0,") &&
          header.find("render_thread,previous_render_thread,cpu_valid,occ_umbra_reads_pass0,") != std::string::npos &&
          header.find(",occ_other_render_draws_present,gst_render_r0,gst_umbra_base_r0,") != std::string::npos &&
          header.ends_with(",gst_second_eye_r2,gst_dropped\n"));
    CHECK(std::count(header.begin(), header.end(), ',') == std::count(row.begin(), row.end(), ','));
    CHECK(row.starts_with("7,10.0000,0.0000,0,,,,18.0000,1.0000,32,"));
    CHECK(row.find(",10.5000,") != std::string::npos);  // the GPU start, on the CPU's clock
    CHECK(row.ends_with(",1,1,1,11.1111,0.5000,3,1,0,0,1" + std::string(2 * kOcclusionCounterCount, ',') + noStages));
    // The occlusion counters: deltas from the frame's start (across the wrap), empty at a point the frame never reached.
    frame.occlusionValid = true;
    frame.occlusion[0][kUmbraReads] = 0xFFFFFFFFu;
    frame.occlusion[OcclusionIndex(kPresent)][kUmbraReads] = 4;
    frame.occlusion[OcclusionIndex(kPresent)][kHeldRefused] = 9;
    std::string const counted = FrameCsvRow(7, frame, clocks);
    CHECK(counted.ends_with(",1" + std::string(kOcclusionCounterCount, ',') + ",5,0,0,0,0,0,0,9,0,0,0" + noStages));
    CHECK(std::count(header.begin(), header.end(), ',') == std::count(counted.begin(), counted.end(), ','));
    // The GPU stages (research/125 7j): ends pair with their open begins per stage and render, repeats add up, a nested
    // stage counts inside its parent too, an end without a begin and a begin without an end add nothing.
    CHECK(std::string(GpuStageName(kStageRender)) == "render" && std::string(GpuStageName(kStageSecondEye)) == "second_eye" &&
          std::string(GpuStageName(kStageCount)) == "?");
    auto stamp = [&frame](int stage, int render, bool end, std::uint64_t ticks) {
        frame.stages[frame.stageCount] = {static_cast<std::uint8_t>(stage), static_cast<std::uint8_t>(render), end};
        frame.stageGpu[frame.stageCount++] = ticks;
    };
    stamp(kStageFinish, 0, true, 900'000);         // the capture began inside a finish: nothing
    stamp(kStageRender, 0, false, 1'000'000);
    stamp(kStageDpgPass, 0, false, 1'100'000);
    stamp(kStageDpgPass, 0, true, 1'600'000);      // 0.5 ms
    stamp(kStageDpgPass, 0, false, 1'700'000);
    stamp(kStageDpgPass, 0, true, 1'800'000);      // + 0.1 ms
    stamp(kStageRender, 2, false, 2'000'000);      // a capture inside the first render
    stamp(kStageRender, 2, true, 2'250'000);       // 0.25 ms
    stamp(kStageSecondEye, 0, false, 2'500'000);   // never ends: nothing
    stamp(kStageRender, 0, true, 3'000'000);       // 2 ms, the capture and the passes included
    frame.stagesDropped = 2;
    StageMs const stages = StageDurations(frame, clocks.gpuFrequency);
    CHECK(NearD(stages[0][kStageRender], 2.0) && NearD(stages[0][kStageDpgPass], 0.6) && NearD(stages[2][kStageRender], 0.25));
    CHECK(stages[0][kStageFinish] < 0.0 && stages[0][kStageSecondEye] < 0.0 && stages[1][kStageRender] < 0.0);
    CHECK(StageDurations(frame, 0.0)[0][kStageRender] < 0.0);
    std::string const staged = FrameCsvRow(7, frame, clocks);
    CHECK(staged.ends_with(",2.0000,,,0.6000,,,,," + std::string(kStageCount, ',') + "0.2500" + std::string(kStageCount, ',') + "2\n"));
    CHECK(std::count(header.begin(), header.end(), ',') == std::count(staged.begin(), staged.end(), ','));
    frame.stageCount = 0;
    frame.stagesDropped = 0;
    frame.occlusionValid = false;
    frame.gpuValid = false;
    CHECK(FrameCsvRow(7, frame, clocks).find(",10.5000,") == std::string::npos);
    // A loading thread has an unrelated CPU counter. Keep the 8 ms wall interval, omit misleading busy times.
    frame.cpuValid = false;
    frame.renderThread = 200;
    frame.previousRenderThread = 100;
    frame.cycles[kPresent] = 1;
    std::string const boundary = FrameCsvRow(7, frame, clocks);
    CHECK(boundary.starts_with("7,10.0000,,0,,,,18.0000,,32,"));
    CHECK(boundary.ends_with(",200,100,0" + std::string(2 * kOcclusionCounterCount, ',') + noStages));
    CHECK(std::count(header.begin(), header.end(), ',') == std::count(boundary.begin(), boundary.end(), ','));
    PresentOwnership ownership;
    CHECK(!ownership.TryEnter(0));
    CHECK(ownership.TryEnter(100));
    CHECK(!ownership.TryEnter(200) && !ownership.TryEnter(100));
    ownership.Leave(200);  // a failed contender cannot release the owner
    CHECK(ownership.Owner() == 100);
    ownership.Leave(100);
    CHECK(ownership.TryEnter(200));
    ownership.Leave(200);

    Tick tick;
    tick.beginQpc = 1000 + 10'000;       // 1 ms
    tick.engineEndQpc = 1000 + 90'000;   // the engine: 8 ms
    tick.endQpc = 1000 + 100'000;        // ours: 1 ms
    tick.beginCycles = 0;
    tick.engineEndCycles = 15'000'000;   // 5 ms busy
    tick.endCycles = 18'000'000;         // 1 ms busy
    CHECK(TickCsvHeader().starts_with("tick,t_begin,engine_ms,engine_busy_ms,host_ms,host_busy_ms,"));
    CHECK(TickCsvRow(2, tick, clocks) == "2,1.0000,8.0000,5.0000,1.0000,1.0000,,,,,,,0\n");
    // A long queued call before the old t_begin must be inside the hook, not mislabeled as outside it.
    tick.hookBeginQpc = 1000 - 900'000;  // -90 ms relative to capture origin
    tick.drainBeginQpc = 1000 - 890'000;
    tick.hookBeginCycles = 0;
    tick.drainBeginCycles = 0;
    tick.queuedCalls = 2;
    CHECK(TickCsvRow(2, tick, clocks) == "2,1.0000,8.0000,5.0000,1.0000,1.0000,-90.0000,100.0000,6.0000,-89.0000,90.0000,0.0000,2\n");
    QueuedCall call;
    call.tick = 2;
    call.object = 123;
    call.function = 456;
    call.beginQpc = tick.drainBeginQpc;
    call.endQpc = tick.beginQpc;
    call.endCycles = 3'000'000;
    call.outcome = 1;
    CHECK(QueuedCallCsvRow(0, call, clocks) == "0,2,123,456,-89.0000,1.0000,90.0000,1.0000,1\n");
}

// Our fake headset's pure half (core/vr/FakeHeadset, research/125): a profile, the projection tangents, the vsync clock.
void TestFakeHeadset() {
    using namespace mevr::vr::fake_headset;
    std::string error;
    auto const p = ParseProfile(R"j({"name":"psvr2","eyeWidth":3400,"eyeHeight":3468,"panelWidth":4000,"panelHeight":2040,
        "hz":90,"ipdMm":59,"fovDeg":{"out":61.5,"in":43.4,"up":53,"down":53},"model":"PS VR2 (MEVR fake)"})j", &error);
    CHECK(p.has_value());
    if (p) {
        CHECK(p->eyeWidth == 3400 && p->eyeHeight == 3468 && p->panelWidth == 4000 && p->panelHeight == 2040);
        CHECK(std::abs(p->ipdMeters - 0.059) < 1e-9 && p->hz == 90.0 && p->compositeCopy && !p->provisional);
        CHECK(p->model == "PS VR2 (MEVR fake)" && p->trackingSystem == "mevrfake");
        Tangents const l = ProjectionRaw(p->fov, false), r = ProjectionRaw(p->fov, true);
        CHECK(std::abs(l.left + 1.8418f) < 0.001f && std::abs(l.right - 0.9457f) < 0.001f);  // tan 61.5, tan 43.4
        CHECK(std::abs(r.left + 0.9457f) < 0.001f && std::abs(r.right - 1.8418f) < 0.001f);  // mirrored
        CHECK(l.top < 0 && std::abs(l.top + l.bottom) < 1e-6f);
    }
    auto const d = ParseProfile(R"({"eyeWidth":2000,"eyeHeight":2100,"composite":"none"})");
    CHECK(d && d->panelWidth == 4000 && d->panelHeight == 2100 && !d->compositeCopy && d->hz == 90.0);
    CHECK(!ParseProfile(R"({"hz":500})", &error) && !error.empty());
    CHECK(!ParseProfile(R"({"fovDeg":{"out":95}})"));
    CHECK(!ParseProfile("[1]") && !ParseProfile("{"));

    VsyncClock const clock(10.0, 0.01);
    CHECK(clock.IndexAfter(10.0) == 1);       // exactly on a vsync: the next one
    CHECK(clock.IndexAfter(10.004) == 1);
    CHECK(clock.IndexAfter(10.0101) == 2);
    CHECK(clock.IndexAfter(10.0351) == 4);    // a late frame skips whole periods
    CHECK(clock.IndexAfter(9.995) == 0);      // before the origin
    CHECK(std::abs(clock.NextAfter(10.0351) - 10.04) < 1e-9);

    // The panel's late-frame policies (research/125 "Late frames"), at a 10 ms period from 10 s.
    CHECK(ParseLatePolicy("free") == LatePolicy::Free && ParseLatePolicy("hold") == LatePolicy::Hold && !ParseLatePolicy("x"));
    CHECK(std::string(LatePolicyName(LatePolicy::Adaptive)) == "adaptive");
    {
        PanelPacer hold(10.0, 0.01, LatePolicy::Hold);
        auto w = hold.Present(10.004, false);
        CHECK(std::abs(w.at - 10.01) < 1e-9 && !w.late);
        w = hold.Present(10.0215, false);  // late: the vsync at 10.02 passed, it waits for 10.03
        CHECK(std::abs(w.at - 10.03) < 1e-9 && w.late && w.skipped == 1);
        w = hold.Present(10.0255, false);  // a second present before 10.03's: the next one
        CHECK(std::abs(w.at - 10.04) < 1e-9 && w.doubled);
    }
    {
        PanelPacer adaptive(10.0, 0.01, LatePolicy::Adaptive);
        auto w = adaptive.Present(10.004, false);
        CHECK(std::abs(w.at - 10.01) < 1e-9 && !w.late && w.scanned);
        w = adaptive.Present(10.0215, false);  // due at 10.02, came at 10.0215: scans out at once
        CHECK(std::abs(w.at - 10.0215) < 1e-9 && w.late);
        w = adaptive.Present(10.025, false);  // the next refresh is a period after the late one
        CHECK(std::abs(w.at - 10.0315) < 1e-9 && !w.late);
        w = adaptive.Present(10.0316, true);  // a repeat is a frame like any other here
        CHECK(std::abs(w.at - 10.0415) < 1e-9 && w.scanned);
    }
    {
        PanelPacer free(10.0, 0.01, LatePolicy::Free);
        auto w = free.Present(10.009, true);  // the compositor timed out: let it through at once, no scan
        CHECK(std::abs(w.at - 10.009) < 1e-9 && !w.scanned);
        w = free.Present(10.0092, true);  // a second repeat waits for the refresh
        CHECK(std::abs(w.at - 10.01) < 1e-9 && w.scanned);
        w = free.Present(10.0195, true);  // repeat, passed again (one per scan)
        CHECK(!w.scanned && std::abs(w.at - 10.0195) < 1e-9);
        w = free.Present(10.0205, false);  // the late frame: at once
        CHECK(std::abs(w.at - 10.0205) < 1e-9 && w.late && w.scanned);
        w = free.Present(10.022, false);
        CHECK(std::abs(w.at - 10.0305) < 1e-9 && !w.late);
    }

    // The head of a pose recording, read without OpenXR (written here by the recording's own encoder): a 90 deg/s yaw and
    // 1 m/s along x for one second, one frame without a head.
    std::vector<std::uint8_t> bytes;
    mevr::vr::recording::EncodeHeader(0, bytes);
    double const pi = 3.14159265358979323846;
    for (int i = 0; i <= 90; ++i) {
        double const t = i / 90.0;
        mevr::vr::recording::Frame f;
        f.timeNs = static_cast<std::int64_t>(t * 1e9);
        f.headValid = i != 45;
        double const half = 0.5 * (pi / 2) * t;
        for (int e = 0; e < 2; ++e) {
            f.views[e].pose.orientation = {0.0f, static_cast<float>(std::sin(half)), 0.0f, static_cast<float>(std::cos(half))};
            f.views[e].pose.position = {static_cast<float>(t + (e == 0 ? -0.03 : 0.03)), 0.0f, 0.0f};
        }
        mevr::vr::recording::EncodeFrame(f, bytes);
    }
    auto const track = ReadHeadTrack(bytes.data(), bytes.size(), &error);
    CHECK(track && track->keys.size() == 90 && track->DurationNs() == 1'000'000'000);
    if (track) {
        HeadPose const h = SampleHead(*track, 500'000'000, false);
        CHECK(std::abs(h.p[0] - 0.5) < 1e-3 && std::abs(h.p[1]) < 1e-6);         // the middle of the eyes
        CHECK(std::abs(h.q[1] - std::sin(pi / 8)) < 1e-3);                        // 45 deg of yaw
        CHECK(std::abs(h.velocity[0] - 1.0) < 1e-2);
        CHECK(std::abs(h.angularVelocity[1] - pi / 2) < 1e-2 && std::abs(h.angularVelocity[0]) < 1e-6);
        CHECK(!track->seamless && std::abs(track->periodNs - (1e9 + 1e9 / 89)) < 2);   // one mean step after the last
        HeadPose const wrapped = SampleHead(*track, 1'250'000'000, true);        // looped: 1.25 s less the period
        CHECK(std::abs(wrapped.p[0] - (0.25 - 1.0 / 89)) < 1e-3);
        HeadPose const held = SampleHead(*track, 5'000'000'000, false);          // past the end: the last key
        CHECK(std::abs(held.p[0] - 1.0) < 1e-3);
        HeadPose const seam = SampleHead(*track, 1'002'000'000, true);           // ends 1 m apart: no velocity at the wrap
        CHECK(seam.velocity[0] == 0.0 && seam.angularVelocity[1] == 0.0);
    }
    // A seamless loop (a full turn recorded without repeating its first pose) keeps its velocity across the seam, and the
    // seam is one more step of the turn.
    std::vector<std::uint8_t> turn;
    mevr::vr::recording::EncodeHeader(0, turn);
    for (int i = 0; i < 90; ++i) {
        double const half = 0.5 * (2 * pi) * (i / 90.0);
        mevr::vr::recording::Frame f;
        f.timeNs = static_cast<std::int64_t>(i / 90.0 * 1e9);
        f.headValid = true;
        for (auto& v : f.views) {
            v.pose.orientation = {0.0f, static_cast<float>(std::sin(half)), 0.0f, static_cast<float>(std::cos(half))};
        }
        mevr::vr::recording::EncodeFrame(f, turn);
    }
    auto const turnTrack = ReadHeadTrack(turn.data(), turn.size());
    CHECK(turnTrack && turnTrack->seamless && std::abs(turnTrack->periodNs - 1'000'000'000) < 2);
    if (turnTrack) {
        HeadPose const atSeam = SampleHead(*turnTrack, 994'444'444, true);  // halfway from the last key (356 deg) to 360
        CHECK(std::abs(atSeam.angularVelocity[1] - 2 * pi) < 0.05);
        CHECK(std::abs(std::abs(atSeam.q[3]) - std::cos(pi / 180.0)) < 1e-3);  // 358 deg: |w| = cos 1 deg
    }
    CHECK(!ReadHeadTrack(bytes.data(), 20) && !ReadHeadTrack(reinterpret_cast<std::uint8_t const*>("not a recording at all, no"), 27));
}

// The last 30 s every bug report carries (core/vr/RecentFrames, research/123): the ring, the summary and who set the pace.
void TestRecentFrames() {
    using namespace mevr::vr::recent_frames;
    Ring<int, 4> ring;
    for (int i = 0; i < 6; ++i) ring.Push(i);
    CHECK((ring.Copy() == std::vector<int>{2, 3, 4, 5}));
    ring.Clear();
    CHECK(ring.Copy().empty());

    // 20 s of frames at a steady interval, each handed `period`, with `busy` ms of render-thread work; ticks alike.
    auto make = [](float interval, float period, float busy, float tickHost, std::vector<Frame>& frames, std::vector<Tick>& ticks) {
        frames.clear();
        ticks.clear();
        double t = 100.0;
        while (t < 120.0) {
            t += interval * 1e-3;
            frames.push_back({t, interval, period, 2.0f, 0.4f, busy});
            ticks.push_back({t, interval, tickHost - 1.0f, tickHost});
        }
    };
    std::vector<Frame> frames;
    std::vector<Tick> ticks;
    make(11.111f, 11.111f, 6.0f, 5.0f, frames, ticks);
    Summary s = Summarize(frames, ticks, 120.0);
    CHECK(NearD(s.fps, 90.0, 0.2) && NearD(s.headsetHz, 90.0, 0.1) && NearD(s.busyMedianMs, 6.0, 1e-3));
    CHECK(Judge(s).pace == Pace::FullRate);

    // The 0.5.2 report of 2026-12-06: ME2 held at 60 fps against 90 Hz while the render thread worked 1.5 ms of each frame.
    make(16.667f, 11.111f, 1.5f, 4.0f, frames, ticks);
    s = Summarize(frames, ticks, 120.0);
    Verdict v = Judge(s);
    CHECK(v.pace == Pace::Outside && NearD(s.fps, 60.0, 0.2) && s.overShare > 0.9 && s.throttledShare == 0.0);
    CHECK(v.text.find("60.0 fps against the headset's 90 Hz") != std::string::npos);

    // SteamVR's half-rate lock (research/22): a 22.2 ms period handed out, the headset's own 11.1 ms only now and then.
    make(22.222f, 22.222f, 8.0f, 8.0f, frames, ticks);
    for (std::size_t i = 0; i < frames.size(); i += 10) frames[i].periodMs = 11.111f;
    s = Summarize(frames, ticks, 120.0);
    CHECK(NearD(s.headsetHz, 90.0, 0.1) && NearD(s.periodMedianMs, 22.222, 1e-3) && s.throttledShare > 0.85);
    CHECK(Judge(s).pace == Pace::Throttled && Judge(s).text.find("Per 22.2 ms frame") != std::string::npos);

    make(16.667f, 11.111f, 15.5f, 5.0f, frames, ticks);
    CHECK(Judge(Summarize(frames, ticks, 120.0)).pace == Pace::RenderThread);
    make(16.667f, 11.111f, 3.0f, 15.0f, frames, ticks);
    CHECK(Judge(Summarize(frames, ticks, 120.0)).pace == Pace::GameThread);

    // Only the window counts: 30 s before "now"; nothing in it is no frames.
    s = Summarize(frames, ticks, 200.0);
    CHECK(s.frames == 0 && Judge(s).pace == Pace::NoFrames);
    make(16.667f, 11.111f, 3.0f, 15.0f, frames, ticks);
    s = Summarize(frames, ticks, 135.0);
    CHECK(s.frames > 0 && s.frames < frames.size());

    // The file: the pace's name, the verdict (escaped), the records relative to the window's start.
    make(16.667f, 11.111f, 1.5f, 4.0f, frames, ticks);
    s = Summarize(frames, ticks, 120.0);
    v = Judge(s);
    std::string const json = Json(s, v, frames, ticks, 120.0);
    CHECK(json.find("\"pace\": \"outside\"") != std::string::npos);
    CHECK(json.find("\"frameColumns\"") != std::string::npos && json.find("\"tickColumns\"") != std::string::npos);
    auto const parsed = mevr::json::Parse(json);
    CHECK(parsed.has_value() && parsed->String("verdict") == v.text && parsed->Get("frames").Items().size() == s.frames);
}

void TestTestRequest() {
    using namespace mevr::vr::test_request;
    Request r = Parse("C:\\Users\\me\\AppData\\Local\\MEVR\\recordings\\a b.mevrrec loop=1 Inputs=yes");
    CHECK(r.argument == "C:\\Users\\me\\AppData\\Local\\MEVR\\recordings\\a b.mevrrec");
    CHECK(r.Flag("loop", false) && r.Flag("inputs", false) && !r.Flag("missing", false) && r.Flag("missing", true));
    r = Parse("\xEF\xBB\xBF" "count=5\r\ninterval=0.5\ndelay=x\n\"C:\\a path\\x.mevrrec\"\n");
    CHECK(r.argument == "C:\\a path\\x.mevrrec");
    CHECK(NearD(r.Number("count", 1), 5) && NearD(r.Number("interval", 0), 0.5) && NearD(r.Number("delay", 2), 2));
    CHECK(r.Has("COUNT") && r.Get("tag", "none") == "none");
    r = Parse("stop");
    CHECK(r.argument == "stop" && r.options.empty());
    r = Parse("   ");
    CHECK(r.argument.empty() && r.options.empty());
    // A path with '=' in it stays the argument (a key is letters, digits and _ only).
    r = Parse("C:\\x=y\\z.mevrrec");
    CHECK(r.argument == "C:\\x=y\\z.mevrrec");

    CHECK(JsonString("a\"b\\c\nd") == "\"a\\\"b\\\\c\\nd\"");
    CHECK(JsonString(std::string_view("\x01", 1)) == "\"\\u0001\"");
    CHECK(JsonNumber(1.5) == "1.5" && JsonNumber(std::nan("")) == "null");
}

mevr::ik::Quat ToIk(XrQuaternionf const& q) {
    return {q.x, q.y, q.z, q.w};
}

bool NearIk(mevr::ik::Vec3 const& a, mevr::ik::Vec3 const& b, double tolerance = 1e-6) {
    return NearD(a.x, b.x, tolerance) && NearD(a.y, b.y, tolerance) && NearD(a.z, b.z, tolerance);
}

void TestBodySlotGeometry() {
    using namespace mevr::ik;
    using namespace mevr::ik::body_slots;
    // Axes of a body yaw: 0 faces -Z with +X to the right; 90 degrees left faces -X.
    CHECK(NearIk(YawForward(0.0), {0.0, 0.0, -1.0}));
    CHECK(NearIk(YawRight(0.0), {1.0, 0.0, 0.0}));
    double const left90 = std::numbers::pi / 2.0;
    CHECK(NearIk(YawForward(left90), {-1.0, 0.0, 0.0}));
    CHECK(NearIk(YawRight(left90), {0.0, 0.0, -1.0}));

    // The neutral eye: an upright head is its own anchor; pitching or rolling about the neck pivot
    // doesn't move it; turning doesn't either.
    Vec3 const head{0.3, 1.6, -0.2};
    CHECK(NearIk(NeutralEye(head, ToIk(YawPitch(0, 0))), head));
    CHECK(NearIk(NeutralEye(head, ToIk(YawPitch(35, 0))), head));
    // Looking 60 degrees down about the neck pivot: the eyes move down and forward; the anchor is
    // where they'd be upright again.
    Quat const down = ToIk(YawPitch(20, -60));
    Vec3 const pivot = head + Rotate(ToIk(YawPitch(20, 0)), Vec3{0.0, -0.08, 0.08});
    Vec3 const pitchedEye = pivot - Rotate(down, Vec3{0.0, -0.08, 0.08});
    CHECK(NearIk(NeutralEye(pitchedEye, down), head, 1e-6));

    // Slot centers: the default right hip, facing -Z, is to the right, below and a little behind;
    // facing 90 degrees left, "right" is -Z; offsets scale with the eye height.
    Layout layout = DefaultLayout();
    CHECK(layout.slots[0].weapon == Weapon::Pistol && layout.slots[1].weapon == Weapon::AssaultRifle &&
          layout.slots[2].weapon == Weapon::Shotgun && layout.slots[3].weapon == Weapon::Sniper);
    Frame frame{{0.0, 1.6, 0.0}, 0.0};
    Vec3 const hip = SlotCenter(frame, layout.slots[0], 1.0);
    CHECK(NearIk(hip, {0.20, 1.6 - 0.62, 0.05}));
    frame.yaw = left90;
    CHECK(NearIk(SlotCenter(frame, layout.slots[0], 1.0), {0.05, 1.6 - 0.62, -0.20}));
    layout.eyeHeight = kReferenceEyeHeight * 1.2;
    CHECK(NearD(Scale(layout), 1.2, 1e-9));
    layout.eyeHeight = 10.0;  // nonsense is clamped
    CHECK(Scale(layout) <= 1.5);
    // The shoulders are behind the head and don't contain it; the default slots don't overlap,
    // except the two shoulders behind the neck (as GoldenEye VR's do; the nearer one wins).
    frame.yaw = 0.0;
    for (int i : {1, 3}) {
        Vec3 const c = SlotCenter(frame, DefaultLayout().slots[i], 1.0);
        CHECK(c.z > 0.1);
        CHECK(Length(c - frame.anchor) > DefaultLayout().slots[i].radius);
    }
    for (int i = 0; i < kSlots; ++i) {
        for (int j = i + 1; j < kSlots; ++j) {
            if (i == 1 && j == 3) {
                continue;
            }
            Slot const& a = DefaultLayout().slots[i];
            Slot const& b = DefaultLayout().slots[j];
            CHECK(Length(SlotCenter(frame, a, 1.0) - SlotCenter(frame, b, 1.0)) > a.radius + b.radius);
        }
    }
    // The shouldered aim point (support grip's "at the shoulder") isn't near any slot.
    Vec3 const shouldered = frame.anchor + Vec3{0.15, -0.15, -0.10};
    for (Slot const& slot : DefaultLayout().slots) {
        CHECK(Length(shouldered - SlotCenter(frame, slot, 1.0)) > slot.radius + DefaultLayout().exitMargin);
    }
    // The shotgun is a left-hip cross-draw, well clear of the pistol (the belly slot was 0.29 m away and in the right
    // hand's path to the hip), and a right hand resting in front of the belly is in no slot.
    {
        Slot const& pistol = DefaultLayout().slots[0];
        Slot const& shotgun = DefaultLayout().slots[2];
        CHECK(shotgun.weapon == Weapon::Shotgun && std::string_view(shotgun.name) == "hipLeft");
        double const apart = Length(SlotCenter(frame, pistol, 1.0) - SlotCenter(frame, shotgun, 1.0));
        CHECK(apart > pistol.radius + shotgun.radius + 2.0 * DefaultLayout().exitMargin);
        Vec3 const resting = frame.anchor + Vec3{0.08, -0.55, -0.15};  // in front of the belly, a little right
        for (Slot const& slot : DefaultLayout().slots) {
            CHECK(Length(resting - SlotCenter(frame, slot, 1.0)) > slot.radius);
        }
    }
    // The SMG's slot (the sequels' fifth family) at the front of the right thigh: clear of the pistol by both radii and both
    // exit margins, of the shotgun's cross-draw, and of a right hand hanging relaxed at the side (which touches no slot).
    {
        Slot const& pistol = DefaultLayout().slots[0];
        Slot const& shotgun = DefaultLayout().slots[2];
        Slot const& smg = DefaultLayout().slots[kSmgSlot];
        CHECK(smg.weapon == Weapon::Smg && std::string_view(smg.name) == "thighRight");
        double const margins = 2.0 * DefaultLayout().exitMargin;
        CHECK(Length(SlotCenter(frame, pistol, 1.0) - SlotCenter(frame, smg, 1.0)) > pistol.radius + smg.radius + margins);
        CHECK(Length(SlotCenter(frame, shotgun, 1.0) - SlotCenter(frame, smg, 1.0)) > shotgun.radius + smg.radius + margins);
        Vec3 const hanging = frame.anchor + Vec3{0.25, -0.85, 0.03};  // the right hand hanging at the side
        Vec3 const hipFire = frame.anchor + Vec3{0.15, -0.45, -0.30};  // a low hip-fire hand
        for (Slot const& slot : DefaultLayout().slots) {
            CHECK(Length(hanging - SlotCenter(frame, slot, 1.0)) > slot.radius);
            CHECK(Length(hipFire - SlotCenter(frame, slot, 1.0)) > slot.radius + DefaultLayout().exitMargin);
        }
    }

    // The anchor's height follows with a time constant; its horizontal position at once.
    Anchor anchor(0.08);
    CHECK(NearIk(anchor.Update({0.0, 1.6, 0.0}, 0.011), {0.0, 1.6, 0.0}));
    Vec3 const crouch = anchor.Update({0.1, 1.2, 0.0}, 0.08);
    CHECK(NearD(crouch.x, 0.1, 1e-9));
    CHECK(NearD(crouch.y, 1.6 - 0.4 * (1.0 - std::exp(-1.0)), 1e-6));
    for (int i = 0; i < 100; ++i) {
        anchor.Update({0.1, 1.2, 0.0}, 0.011);
    }
    CHECK(NearD(anchor.Update({0.1, 1.2, 0.0}, 0.011).y, 1.2, 1e-3));

    // Weapon names.
    CHECK(ParseWeapon("Pistol") == Weapon::Pistol);
    CHECK(ParseWeapon(" rifle ") == Weapon::AssaultRifle);
    CHECK(ParseWeapon("assault_rifle") == Weapon::AssaultRifle);
    CHECK(ParseWeapon("SNIPER") == Weapon::Sniper);
    CHECK(ParseWeapon("SMG") == Weapon::Smg);
    CHECK(ParseWeapon("sub-machine gun") == Weapon::Smg);
    CHECK(ParseWeapon("off") == Weapon::None);
    CHECK(!ParseWeapon("rocket"));
}

void TestBodySlotMachine() {
    using namespace mevr::ik::body_slots;
    // Two slots: 0 a pistol (r 0.14), 1 an assault rifle (r 0.20); 2 and 3 off.
    auto const input = [](double d0, double d1) {
        Input in;
        in.distance = {d0, d1, -1.0, -1.0};
        in.radius = {0.14, 0.20, 0.13, 0.20};
        in.weapon = {Weapon::Pistol, Weapon::AssaultRifle, Weapon::None, Weapon::None};
        in.available = {true, true, false, false};
        in.exitMargin = 0.05;
        return in;
    };
    Machine m;
    // Approaching: near (RB kept off) before in; in at the radius; out only past radius + margin.
    Step s = m.Update(input(0.30, 1.0));
    CHECK(!s.nearby && m.InSlot() == -1);
    s = m.Update(input(0.18, 1.0));
    CHECK(s.nearby && m.InSlot() == -1 && s.entered == -1);
    s = m.Update(input(0.13, 1.0));
    CHECK(s.entered == 0 && m.InSlot() == 0 && s.action == Action::None);
    s = m.Update(input(0.17, 1.0));
    CHECK(m.InSlot() == 0 && s.left == -1);  // within the hysteresis
    s = m.Update(input(0.20, 1.0));
    CHECK(s.left == 0 && m.InSlot() == -1);

    // A new squeeze in a slot draws its weapon, once; the grip held after that does nothing more.
    m.Reset();
    Input in = input(0.05, 1.0);
    in.held = Weapon::AssaultRifle;
    m.Update(in);
    in.gripDown = in.newSqueeze = true;
    s = m.Update(in);
    CHECK(s.action == Action::Draw && s.slot == 0 && s.weapon == Weapon::Pistol);
    CHECK(m.CurrentPhase() == Phase::Grab && m.Busy());
    in.newSqueeze = false;
    s = m.Update(in);
    CHECK(s.action == Action::None);
    in.gripDown = false;
    s = m.Update(in);
    CHECK(s.action == Action::None && m.CurrentPhase() == Phase::Idle);

    // A grip held while the hand moves into a slot never grabs (no new squeeze).
    m.Reset();
    in = input(0.5, 1.0);
    in.gripDown = true;
    m.Update(in);
    in.distance[0] = 0.05;
    s = m.Update(in);
    CHECK(s.entered == 0 && s.action == Action::None);

    // A slot whose weapon the player doesn't carry refuses.
    m.Reset();
    in = input(1.0, 0.1);
    in.available[1] = false;
    m.Update(in);
    in.gripDown = in.newSqueeze = true;
    s = m.Update(in);
    CHECK(s.action == Action::Unavailable && s.slot == 1);

    // A squeeze near a slot but in none: missed (nothing drawn).
    m.Reset();
    in = input(0.16, 1.0);
    in.gripDown = in.newSqueeze = true;
    s = m.Update(in);
    CHECK(s.nearby && s.action == Action::Missed);

    // Holster: squeeze and release at the held gun's own slot.
    m.Reset();
    in = input(0.05, 1.0);
    in.held = Weapon::Pistol;
    m.Update(in);
    in.gripDown = in.newSqueeze = true;
    s = m.Update(in);
    CHECK(s.action == Action::HolsterArmed && m.CurrentPhase() == Phase::HolsterArmed);
    in.newSqueeze = false;
    in.gripDown = false;
    s = m.Update(in);
    CHECK(s.action == Action::Holster && s.slot == 0 && s.weapon == Weapon::Pistol);
    // ... in one quick tap between steps too.
    m.Reset();
    in.gripDown = false;
    in.newSqueeze = true;
    m.Update(input(0.05, 1.0));
    s = m.Update(in);
    CHECK(s.action == Action::Holster);
    // ... cancelled by leaving the slot (past the hysteresis) before the release.
    m.Reset();
    in = input(0.05, 1.0);
    in.held = Weapon::Pistol;
    m.Update(in);
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = false;
    in.distance[0] = 0.25;
    s = m.Update(in);
    CHECK(s.action == Action::HolsterCancelled);
    in.distance[0] = 0.05;  // back in the slot and released: still nothing
    m.Update(in);
    in.gripDown = false;
    s = m.Update(in);
    CHECK(s.action == Action::None);
    // ... cancelled by the trigger.
    m.Reset();
    in = input(0.05, 1.0);
    in.held = Weapon::Pistol;
    m.Update(in);
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = false;
    in.trigger = true;
    s = m.Update(in);
    CHECK(s.action == Action::HolsterCancelled);
    in.gripDown = false;
    CHECK(m.Update(in).action == Action::None);
    // ... off: the held gun's slot does nothing.
    m.Reset();
    in = input(0.05, 1.0);
    in.held = Weapon::Pistol;
    in.holster = Holster::Off;
    in.gripDown = in.newSqueeze = true;
    s = m.Update(in);
    CHECK(s.action == Action::AlreadyHeld);
    in.newSqueeze = in.gripDown = false;
    CHECK(m.Update(in).action == Action::None);
    // ... an empty slot holsters only with OwnOrEmptySlot.
    m.Reset();
    in = input(1.0, 0.05);
    in.available[1] = false;
    in.held = Weapon::Pistol;
    in.gripDown = in.newSqueeze = true;
    CHECK(m.Update(in).action == Action::Unavailable);
    in.newSqueeze = in.gripDown = false;
    CHECK(m.Update(in).action == Action::None);
    m.Reset();
    in.holster = Holster::OwnOrEmptySlot;
    in.gripDown = in.newSqueeze = true;
    CHECK(m.Update(in).action == Action::HolsterArmed);
    in.newSqueeze = in.gripDown = false;
    CHECK(m.Update(in).action == Action::Holster);

    // Overlapping slots: the smaller distance / radius wins.
    m.Reset();
    s = m.Update(input(0.12, 0.15));  // 0.86 vs 0.75
    CHECK(m.InSlot() == 1);
    // Lost tracking: out of every slot, not near.
    in = input(0.05, 1.0);
    in.tracked = false;
    s = m.Update(in);
    CHECK(s.left == 1 && m.InSlot() == -1 && !s.nearby);
}

// The right grip holds the gun (ik::body_slots::Machine with gripHolds).
void TestBodySlotHolding() {
    using namespace mevr::ik::body_slots;
    // Two slots: 0 a pistol (r 0.14), 1 an assault rifle (r 0.20); 2 and 3 off.
    auto const base = [](double d0, double d1) {
        Input in;
        in.distance = {d0, d1, -1.0, -1.0};
        in.radius = {0.14, 0.20, 0.13, 0.20};
        in.weapon = {Weapon::Pistol, Weapon::AssaultRifle, Weapon::None, Weapon::None};
        in.available = {true, true, false, false};
        in.gripHolds = true;
        in.releaseGrace = 0.3;
        in.deltaSeconds = 0.011;
        return in;
    };
    Machine m;
    // Squeeze at the hip: draw the pistol; keep squeezing (carry it away): nothing more, and the long
    // hold doesn't hold the body yaw once the hand is out of the slot.
    Input in = base(0.05, 1.0);
    m.Update(in);
    in.gripDown = in.newSqueeze = true;
    Step s = m.Update(in);
    CHECK(s.action == Action::Draw && s.weapon == Weapon::Pistol && m.CurrentPhase() == Phase::Grab);
    in.newSqueeze = false;
    in.held = Weapon::Pistol;
    in.distance[0] = 0.6;
    for (int i = 0; i < 100; ++i) {
        s = m.Update(in);
        CHECK(s.action == Action::None);
    }
    CHECK(!m.Busy());
    // Let go away from the slot: the return is armed; squeezing again in time keeps the gun.
    in.gripDown = false;
    s = m.Update(in);
    CHECK(s.action == Action::ReturnArmed && s.weapon == Weapon::Pistol && m.CurrentPhase() == Phase::Returning);
    CHECK(m.ReturnLeft() > 0.28);
    in.gripDown = in.newSqueeze = true;
    s = m.Update(in);
    CHECK(s.action == Action::ReturnCancelled && m.CurrentPhase() == Phase::Grab);
    in.newSqueeze = false;
    // Let go again and wait: it goes back after the grace (0.3 s), once.
    in.gripDown = false;
    CHECK(m.Update(in).action == Action::ReturnArmed);
    in.deltaSeconds = 0.1;
    CHECK(m.Update(in).action == Action::None);
    CHECK(m.Update(in).action == Action::None);
    s = m.Update(in);  // 0.3 - 3 * 0.1: about zero, either side with floating point
    if (s.action == Action::None) {
        s = m.Update(in);
    }
    CHECK(s.action == Action::Return && s.weapon == Weapon::Pistol && m.CurrentPhase() == Phase::Idle);
    CHECK(m.Update(in).action == Action::None);
    // Never mid-burst: the trigger held stops the grace's clock.
    m.Reset();
    in = base(0.6, 1.0);
    in.held = Weapon::Pistol;
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = false;
    in.gripDown = false;
    in.trigger = true;
    CHECK(m.Update(in).action == Action::ReturnArmed);
    in.deltaSeconds = 0.5;
    for (int i = 0; i < 5; ++i) {
        s = m.Update(in);
        CHECK(s.action == Action::None && s.returnWaitsForTrigger);
    }
    in.trigger = false;
    s = m.Update(in);
    CHECK(s.action == Action::Return);

    // Let go at the gun's own slot: holstered at once. At another slot: the grace, as anywhere.
    m.Reset();
    in = base(0.05, 1.0);
    in.held = Weapon::Pistol;
    in.deltaSeconds = 0.011;
    m.Update(in);
    in.gripDown = in.newSqueeze = true;
    s = m.Update(in);
    CHECK(s.action == Action::AlreadyHeld && s.weapon == Weapon::Pistol);  // taking the gun that's out
    in.newSqueeze = false;
    in.gripDown = false;
    s = m.Update(in);
    CHECK(s.action == Action::Holster && s.slot == 0 && s.weapon == Weapon::Pistol);
    m.Reset();
    in = base(0.6, 1.0);
    in.held = Weapon::Pistol;
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = false;
    in.distance[1] = 0.05;  // carried to the rifle's slot, let go there
    m.Update(in);
    in.gripDown = false;
    s = m.Update(in);
    CHECK(s.action == Action::ReturnArmed && s.slot == 1 && s.weapon == Weapon::Pistol);
    // A squeeze at another gun's slot while holding one draws that one; let go there and it's
    // holstered (it's at its own slot by then).
    m.Reset();
    in = base(1.0, 0.05);
    in.held = Weapon::Pistol;
    in.gripDown = in.newSqueeze = true;
    CHECK(m.Update(in).action == Action::Draw);
    in.newSqueeze = false;
    in.gripDown = false;
    in.held = Weapon::AssaultRifle;
    s = m.Update(in);
    CHECK(s.action == Action::Holster && s.weapon == Weapon::AssaultRifle);

    // Let go at the own slot while firing: it goes back once the trigger is let go (no grace).
    m.Reset();
    in = base(0.05, 1.0);
    in.held = Weapon::Pistol;
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = false;
    in.gripDown = false;
    in.trigger = true;
    CHECK(m.Update(in).action == Action::ReturnArmed);
    in.trigger = false;
    CHECK(m.Update(in).action == Action::Return);

    // Let go while the draw is still on its way (nothing out yet): it waits for the gun, then the grace.
    m.Reset();
    in = base(0.05, 1.0);
    in.gripDown = in.newSqueeze = true;
    CHECK(m.Update(in).action == Action::Draw);
    in.newSqueeze = false;
    in.gripDown = false;
    in.distance[0] = 0.6;
    CHECK(m.Update(in).action == Action::ReturnArmed);
    in.deltaSeconds = 0.2;
    CHECK(m.Update(in).action == Action::None);  // not out yet: waiting
    in.held = Weapon::Pistol;
    CHECK(m.Update(in).action == Action::None);
    s = m.Update(in);
    CHECK(s.action == Action::Return && s.weapon == Weapon::Pistol);
    // ...but not forever.
    m.Reset();
    in = base(0.05, 1.0);
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = in.gripDown = false;
    in.distance[0] = 0.6;
    m.Update(in);
    in.deltaSeconds = 1.0;
    m.Update(in);
    m.Update(in);
    CHECK(m.Update(in).action == Action::ReturnCancelled && m.CurrentPhase() == Phase::Idle);
    // The gun put away (by the game) or swapped during the grace: the return is off.
    m.Reset();
    in = base(0.6, 1.0);
    in.held = Weapon::Pistol;
    in.deltaSeconds = 0.011;
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = in.gripDown = false;
    m.Update(in);
    in.held = Weapon::None;
    CHECK(m.Update(in).action == Action::ReturnCancelled);
    m.Reset();
    in.held = Weapon::Pistol;
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = in.gripDown = false;
    m.Update(in);
    in.held = Weapon::AssaultRifle;
    CHECK(m.Update(in).action == Action::ReturnCancelled);

    // Let go at the own slot while the draw still animates (held already, the game mid-switch: TryHolster would be
    // ignored): it's kept until the switch is over, then holstered, with no grace.
    m.Reset();
    in = base(0.05, 1.0);
    in.deltaSeconds = 0.011;
    in.gripDown = in.newSqueeze = true;
    CHECK(m.Update(in).action == Action::Draw);
    in.newSqueeze = false;
    in.held = Weapon::Pistol;
    in.switching = true;
    in.gripDown = false;
    s = m.Update(in);
    CHECK(s.action == Action::ReturnArmed && s.slot == 0 && m.CurrentPhase() == Phase::Returning);
    for (int i = 0; i < 20; ++i) {  // 0.22 s of switching: nothing, and it says why
        s = m.Update(in);
        CHECK(s.action == Action::None && s.returnWaitsForSwitch && m.CurrentPhase() == Phase::Returning);
    }
    in.switching = false;
    s = m.Update(in);
    CHECK(s.action == Action::Return && s.weapon == Weapon::Pistol && m.CurrentPhase() == Phase::Idle);
    // ...and a squeeze again before the switch ends keeps the gun (the deferral is off).
    m.Reset();
    in = base(0.05, 1.0);
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = false;
    in.held = Weapon::Pistol;
    in.switching = true;
    in.gripDown = false;
    CHECK(m.Update(in).action == Action::ReturnArmed);
    in.gripDown = in.newSqueeze = true;
    s = m.Update(in);
    CHECK(s.action != Action::Return && s.action != Action::Holster && m.CurrentPhase() == Phase::Grab);
    in.newSqueeze = false;
    in.switching = false;
    for (int i = 0; i < 10; ++i) {
        CHECK(m.Update(in).action == Action::None && m.CurrentPhase() == Phase::Grab);
    }
    // Away from the slots the grace's clock stops while the switch runs.
    m.Reset();
    in = base(0.6, 1.0);
    in.held = Weapon::Pistol;
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = in.gripDown = false;
    in.switching = true;
    CHECK(m.Update(in).action == Action::ReturnArmed);
    in.deltaSeconds = 0.5;
    CHECK(m.Update(in).action == Action::None && m.ReturnLeft() > 0.28);
    in.switching = false;
    CHECK(m.Update(in).action == Action::Return);

    // releaseGrace < 0: let go away from a slot and the gun stays out; holster = 0: never by hand.
    m.Reset();
    in = base(0.6, 1.0);
    in.held = Weapon::Pistol;
    in.releaseGrace = -1.0;
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = in.gripDown = false;
    CHECK(m.Update(in).action == Action::None && m.CurrentPhase() == Phase::Idle);
    m.Reset();
    in = base(0.05, 1.0);
    in.held = Weapon::Pistol;
    in.holster = Holster::Off;
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = in.gripDown = false;
    CHECK(m.Update(in).action == Action::None && m.CurrentPhase() == Phase::Idle);

    // A squeeze and release between two steps at a slot: the draw now, the let-go next step.
    m.Reset();
    in = base(0.05, 1.0);
    in.newSqueeze = true;
    in.gripDown = false;
    CHECK(m.Update(in).action == Action::Draw);
    in.newSqueeze = false;
    CHECK(m.Update(in).action == Action::ReturnArmed);

    // A squeeze we didn't see (it began in a menu): taken as held once a gun is out (gripKept), so
    // letting go still puts it away; without gripKept it isn't ours.
    m.Reset();
    in = base(0.6, 1.0);
    in.held = Weapon::Pistol;
    in.gripDown = true;
    in.gripKept = true;
    m.Update(in);
    CHECK(m.CurrentPhase() == Phase::Grab);
    in.gripDown = false;
    CHECK(m.Update(in).action == Action::ReturnArmed);
    m.Reset();
    in.gripDown = true;
    in.gripKept = false;
    m.Update(in);
    in.gripDown = false;
    CHECK(m.Update(in).action == Action::None);

    // A squeeze away from the slots with nothing out: no action, no RB; near a slot: missed.
    m.Reset();
    in = base(0.6, 1.0);
    in.gripDown = in.newSqueeze = true;
    CHECK(m.Update(in).action == Action::None);
    in.newSqueeze = in.gripDown = false;
    CHECK(m.Update(in).action == Action::None);
    in = base(0.17, 1.0);
    in.gripDown = in.newSqueeze = true;
    CHECK(m.Update(in).action == Action::Missed);

    // Switching modes drops what was in progress.
    m.Reset();
    in = base(0.6, 1.0);
    in.held = Weapon::Pistol;
    in.gripDown = in.newSqueeze = true;
    m.Update(in);
    in.newSqueeze = in.gripDown = false;
    m.Update(in);
    CHECK(m.CurrentPhase() == Phase::Returning);
    in.gripHolds = false;
    CHECK(m.Update(in).action == Action::None && m.CurrentPhase() == Phase::Idle);
}

void TestContactHaptics() {
    using namespace mevr::ik::body_slots;
    CHECK(NearD(Depth(0.0, 0.14), 1.0, 1e-9));
    CHECK(NearD(Depth(0.07, 0.14), 0.5, 1e-9));
    CHECK(Depth(0.16, 0.14) == 0.0);  // the hysteresis band
    CHECK(Depth(-1.0, 0.14) == 0.0 && Depth(0.1, 0.0) == 0.0);
    // Deeper: stronger and higher; the edge is faint but felt.
    Buzz const edge = Contact(0.0, 0.5, false);
    Buzz const mid = Contact(0.5, 0.5, false);
    Buzz const center = Contact(1.0, 0.5, false);
    CHECK(edge.amplitude > 0.05f && edge.amplitude < mid.amplitude && mid.amplitude < center.amplitude);
    CHECK(edge.frequency < mid.frequency && mid.frequency < center.frequency);
    CHECK(center.amplitude <= 0.4f);  // a buzz, not a jolt
    CHECK(std::abs(Contact(1.0, 0.5, true).amplitude - center.amplitude * 0.5f) < 1e-6f);
    // Strength scales everything; 0 is silence; it never exceeds 1.
    CHECK(Contact(1.0, 0.0, false).amplitude == 0.0f && DrawClick(0.0).amplitude == 0.0f);
    CHECK(std::abs(Contact(0.5, 1.0, false).amplitude - 2.0f * mid.amplitude) < 1e-6f);
    CHECK(DrawClick(1.0).amplitude <= 1.0f);
    // The events: the edge above the contact; the click crisp and short; the holster click the draw's
    // mirror at lower amplitude and frequency; a refusal dull and longer.
    CHECK(EnterEdge(0.5).amplitude > center.amplitude && EnterEdge(0.5).seconds <= 0.05f);
    CHECK(DrawClick(0.5).seconds <= 0.03f && DrawClick(0.5).frequency > center.frequency);
    CHECK(HolsterClick(0.5).amplitude < DrawClick(0.5).amplitude && HolsterClick(0.5).frequency < DrawClick(0.5).frequency);
    CHECK(Refused(0.5).seconds > DrawClick(0.5).seconds && Refused(0.5).frequency < edge.frequency);
}

void TestStandingHeight() {
    using namespace mevr::ik::body_slots;
    StandingHeight h;
    CHECK(!h.Valid());
    h.Update(0.2, 0.011);  // no floor (the head at the origin): ignored
    h.Update(3.0, 0.011);
    CHECK(!h.Valid());
    h.Update(1.60, 0.011);
    CHECK(h.Valid() && NearD(h.Value(), 1.60, 1e-9));
    // Crouching never lowers it.
    for (int i = 0; i < 1000; ++i) {
        h.Update(1.0, 0.011);
    }
    CHECK(NearD(h.Value(), 1.60, 1e-9));
    // Standing taller raises it slowly: a 0.1 s tiptoe barely moves it; staying there gets there.
    h.Update(1.75, 0.1);
    CHECK(h.Value() > 1.60 && h.Value() < 1.61);
    for (int i = 0; i < 1000; ++i) {
        h.Update(1.70, 0.011);
    }
    CHECK(NearD(h.Value(), 1.70, 0.01));
    // A recenter takes the sample as the standing height, down too (another player, or the last
    // estimate was a jump); an implausible one is ignored.
    h.Recenter(1.55);
    CHECK(NearD(h.Value(), 1.55, 1e-9));
    h.Recenter(0.1);
    CHECK(NearD(h.Value(), 1.55, 1e-9));
    h.Reset();
    CHECK(!h.Valid());
}

void TestCrouchFraction() {
    using namespace mevr::ik::posture;
    CHECK(NearD(FractionFromFloor(1.2, 1.6).value_or(-1.0), 0.75, 1e-12));
    CHECK(!FractionFromFloor(1.2, 0.0));
    CHECK(!FractionFromFloor(std::nan(""), 1.6));
    // No floor: the head 0.4 m below where it stood (tracking space), over an assumed 1.65 m.
    CHECK(NearD(FractionFromRecenter(-0.4, 0.0, 1.65).value_or(-1.0), 1.25 / 1.65, 1e-12));
    // A recenter that didn't put the standing head at 0 (another space origin): only the drop counts.
    CHECK(NearD(FractionFromRecenter(0.3, 0.3, 1.65).value_or(-1.0), 1.0, 1e-12));
    CHECK(!FractionFromRecenter(0.0, std::nan(""), 1.65));
    // Settings are clamped: stand above at least 0.02 over crouch below, the dwell 0..2 s.
    CrouchParams p;
    p.crouchBelow = 0.9;
    p.standAbove = 0.5;
    p.dwellSeconds = -1.0;
    CrouchParams const s = Sanitize(p);
    CHECK(NearD(s.crouchBelow, 0.9, 1e-12) && NearD(s.standAbove, 0.92, 1e-12) && NearD(s.dwellSeconds, 0.0, 1e-12));
    p.crouchBelow = 0.1;
    p.standAbove = 2.0;
    p.dwellSeconds = 9.0;
    CrouchParams const t = Sanitize(p);
    CHECK(NearD(t.crouchBelow, 0.3, 1e-12) && NearD(t.standAbove, 0.99, 1e-12) && NearD(t.dwellSeconds, 2.0, 1e-12));
}

void TestCrouchDetector() {
    using namespace mevr::ik::posture;
    CrouchParams const p;  // 0.75 / 0.85 / 0.2 s
    double const dt = 1.0 / 90.0;
    CrouchDetector d;
    // Standing tall, then a quick dip below the threshold (a duck shorter than the dwell): nothing.
    CHECK(d.Update(1.0, dt, p) == CrouchEvent::None);
    for (int i = 0; i < 10; ++i) {  // 0.11 s
        CHECK(d.Update(0.7, dt, p) == CrouchEvent::None);
    }
    CHECK(d.Update(0.9, dt, p) == CrouchEvent::None && d.Dwell() == 0.0 && !d.Crouched());
    // Staying down: a crouch once the head has been below 0.75 for 0.2 s, exactly once.
    int crouches = 0;
    int ticks = 0;
    for (int i = 0; i < 60; ++i) {
        CrouchEvent const e = d.Update(0.7, dt, p);
        crouches += e == CrouchEvent::Crouch ? 1 : 0;
        ticks += crouches == 0 ? 1 : 0;
    }
    CHECK(crouches == 1 && d.Crouched());
    CHECK(ticks >= 17 && ticks <= 18);  // 18 ticks of 1/90 s reach 0.2 s
    // Hysteresis: rising to 0.8 (between the thresholds) keeps the crouch however long.
    for (int i = 0; i < 200; ++i) {
        CHECK(d.Update(0.8, dt, p) == CrouchEvent::None);
    }
    CHECK(d.Crouched());
    // A lost measurement holds the state and restarts the dwell.
    for (int i = 0; i < 10; ++i) {
        d.Update(0.95, dt, p);
    }
    CHECK(d.Dwell() > 0.0);
    CHECK(d.Update(std::nullopt, dt, p) == CrouchEvent::None && d.Dwell() == 0.0 && d.Crouched());
    // Standing up past 0.85 for the dwell: a stand.
    int stands = 0;
    for (int i = 0; i < 30; ++i) {
        stands += d.Update(0.95, dt, p) == CrouchEvent::Stand ? 1 : 0;
    }
    CHECK(stands == 1 && !d.Crouched());
    // Hovering around one threshold doesn't flap: only a full dwell past it counts.
    int events = 0;
    for (int i = 0; i < 300; ++i) {
        events += d.Update(i % 4 < 2 ? 0.74 : 0.76, dt, p) != CrouchEvent::None ? 1 : 0;
    }
    CHECK(events == 0 && !d.Crouched());
    // No dwell: at once. A reset starts crouched if asked.
    CrouchParams quick = p;
    quick.dwellSeconds = 0.0;
    CHECK(d.Update(0.5, dt, quick) == CrouchEvent::Crouch);
    d.Reset(true);
    CHECK(d.Crouched() && d.Update(1.0, dt, quick) == CrouchEvent::Stand);
}

void TestCrouchArbiter() {
    using namespace mevr::ik::posture;
    // Crouch while the game stands: ask; the game takes it; it's ours.
    CrouchArbiter a;
    ArbiterStep s = a.Update({CrouchEvent::None, false, true});
    CHECK(s.action == CrouchAction::None && !s.external);
    s = a.Update({CrouchEvent::Crouch, false, true});
    CHECK(s.action == CrouchAction::Crouch);
    a.Applied(true);
    CHECK(a.Owns() && !a.Pending());
    // Nothing more while nothing changes.
    s = a.Update({CrouchEvent::None, true, true});
    CHECK(s.action == CrouchAction::None && !s.external);
    // L3 stands Shepard up while the player stays crouched: seen, kept, no longer ours.
    s = a.Update({CrouchEvent::None, false, true});
    CHECK(s.external && s.action == CrouchAction::None && !a.Owns());
    for (int i = 0; i < 5; ++i) {
        CHECK(a.Update({CrouchEvent::None, false, true}).action == CrouchAction::None);
    }
    // The player stands: the game already stands: nothing to ask.
    s = a.Update({CrouchEvent::Stand, false, true});
    CHECK(s.action == CrouchAction::None && s.alreadyThere && !a.Owns());
    // L3 crouches him while the player stands: kept.
    s = a.Update({CrouchEvent::None, true, true});
    CHECK(s.external && s.action == CrouchAction::None);
    // The player crouches too: already there, and from now on it's the player's (a stand releases it).
    s = a.Update({CrouchEvent::Crouch, true, true});
    CHECK(s.alreadyThere && a.Owns());
    s = a.Update({CrouchEvent::Stand, true, true});
    CHECK(s.action == CrouchAction::Stand);
    a.Applied(false);
    CHECK(!a.Owns() && !a.Pending());
    // A crouch while sprinting waits, then goes once the game takes changes again.
    s = a.Update({CrouchEvent::Crouch, false, false});
    CHECK(s.deferred && s.action == CrouchAction::None && a.Pending() == std::optional<bool>(true));
    s = a.Update({CrouchEvent::None, false, false});
    CHECK(s.deferred);
    s = a.Update({CrouchEvent::None, false, true});
    CHECK(s.action == CrouchAction::Crouch);
    a.Applied(true);
    CHECK(a.Owns());
    // A stand that's overtaken by a crouch before it could go: only the latest counts.
    s = a.Update({CrouchEvent::Stand, true, false});
    CHECK(s.deferred && a.Pending() == std::optional<bool>(false));
    s = a.Update({CrouchEvent::Crouch, true, false});
    CHECK(s.alreadyThere && !a.Pending() && a.Owns());
    // A change the game doesn't take is asked kMaxTries times, then dropped.
    s = a.Update({CrouchEvent::Stand, true, true});
    int asks = 0;
    for (int i = 0; i < 10 && a.Pending(); ++i) {
        if (s.action == CrouchAction::Stand) {
            ++asks;
            a.Applied(true);  // bWantsToCrouch didn't change
        }
        s = a.Update({CrouchEvent::None, true, true});
    }
    CHECK(asks == CrouchArbiter::kMaxTries && s.gaveUp && !a.Pending());
    // While inactive (a conversation) a change by the game is seen, and nothing waits.
    CrouchArbiter b;
    b.Update({CrouchEvent::Crouch, false, true});
    b.Applied(true);
    CHECK(b.Owns());
    b.Observe(true);
    CHECK(b.Owns());
    b.Observe(false);  // the conversation stood him up
    CHECK(!b.Owns());
    // Releasing a crouch of ours outside a physical change (the setting off): nothing stays ours.
    CrouchArbiter c;
    c.Update({CrouchEvent::Crouch, false, true});
    c.Applied(true);
    c.Applied(false);
    CHECK(!c.Owns());
    // A new pawn: nothing seen, nothing ours.
    c.Update({CrouchEvent::Crouch, false, true});
    c.Applied(true);
    c.Forget();
    CHECK(!c.Owns() && !c.Pending());
    CHECK(!c.Update({CrouchEvent::None, true, true}).external);
}

void TestHapticChannel() {
    using namespace mevr::vr::haptics;
    using Kind = Command::Kind;
    Channel c;
    std::uint64_t t = 10000;
    CHECK(c.Step(t).kind == Kind::None);
    // A continuous buzz is sent in chunks: once, then again only when the chunk is nearly over or
    // the amplitude changes.
    c.Continuous(0.3f, 120.0f, 0.15f, t);
    Command cmd = c.Step(t);
    CHECK(cmd.kind == Kind::Play && std::abs(cmd.seconds - 0.1f) < 1e-6f && cmd.amplitude == 0.3f && cmd.frequency == 120.0f);
    CHECK(c.Step(t + 11).kind == Kind::None);
    c.Continuous(0.305f, 120.0f, 0.15f, t + 22);  // a tiny change waits
    CHECK(c.Step(t + 22).kind == Kind::None);
    c.Continuous(0.5f, 150.0f, 0.15f, t + 33);  // a real one doesn't
    cmd = c.Step(t + 33);
    CHECK(cmd.kind == Kind::Play && cmd.amplitude == 0.5f);
    c.Continuous(0.5f, 150.0f, 0.15f, t + 70);
    CHECK(c.Step(t + 70).kind == Kind::None);
    c.Continuous(0.5f, 150.0f, 0.15f, t + 100);
    CHECK(c.Step(t + 100).kind == Kind::Play);  // 33 ms left of the chunk sent at +33: re-sent
    // A pulse interrupts it; the buzz resumes when the pulse is over.
    c.Pulse(0.02f, 0.9f, 320.0f);
    cmd = c.Step(t + 110);
    CHECK(cmd.kind == Kind::Play && cmd.amplitude == 0.9f && cmd.frequency == 320.0f);
    c.Continuous(0.5f, 150.0f, 0.15f, t + 115);
    CHECK(c.Step(t + 115).kind == Kind::None);
    CHECK(c.Step(t + 131).kind == Kind::Play);
    // Not asked again: the last chunk ends with the request (chunks never outlast it) and nothing
    // more is sent; the vibration just ends.
    cmd = c.Step(t + 200);
    CHECK(cmd.kind == Kind::Play && cmd.seconds <= 0.066f);
    CHECK(c.Step(t + 240).kind == Kind::None);
    CHECK(c.Step(t + 270).kind == Kind::None && !c.ContinuousActive(t + 270));
    // Amplitude 0 stops it now; Clear (the mod unloaded) too.
    c.Continuous(0.3f, 0.0f, 0.15f, t + 400);
    CHECK(c.Step(t + 400).kind == Kind::Play);
    c.Continuous(0.0f, 0.0f, 0.0f, t + 411);
    CHECK(c.Step(t + 411).kind == Kind::Stop);
    c.Continuous(0.3f, 0.0f, 0.15f, t + 500);
    CHECK(c.Step(t + 500).kind == Kind::Play);
    c.Clear();
    CHECK(c.Step(t + 511).kind == Kind::Stop);
    CHECK(c.Step(t + 522).kind == Kind::None);
    // A request can't keep it going for long: at most kMaxContinuousSeconds.
    c.Continuous(0.3f, 0.0f, 10.0f, t + 600);
    CHECK(!c.ContinuousActive(t + 600 + 501) && c.ContinuousActive(t + 600 + 499));
}

void TestRightGripFree() {
    using namespace mevr::game::gamepad;
    mevr::vr::controllers::State state;
    Latches latches;
    Options options;
    // Without the flag the right grip is RB as always.
    state.right.squeeze = 1.0f;
    CHECK((FromControllers(state, latches, options).wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0);
    // The flag appearing while the grip is held changes nothing (the squeeze began elsewhere).
    options.rightGripFree = true;
    CHECK((FromControllers(state, latches, options).wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0);
    CHECK(RightGripReport(latches) == 0);
    // A new squeeze with the flag: no RB, counted, until the grip opens, wherever the hand goes.
    state.right.squeeze = 0.0f;
    FromControllers(state, latches, options);
    state.right.squeeze = 1.0f;
    CHECK((FromControllers(state, latches, options).wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) == 0);
    CHECK(RightGripReport(latches) == ((1u << 1) | 1u));
    options.rightGripFree = false;  // the hand left the holster, grip still held
    CHECK((FromControllers(state, latches, options).wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) == 0);
    state.right.squeeze = 0.0f;
    FromControllers(state, latches, options);
    CHECK(RightGripReport(latches) == (1u << 1));
    // The next squeeze away from a holster is RB again.
    state.right.squeeze = 1.0f;
    CHECK((FromControllers(state, latches, options).wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0);
    CHECK(RightGripReport(latches) == (1u << 1));
    // The flag crosses the host boundary.
    Options flagged;
    flagged.rightGripFree = true;
    CHECK((ToFlags(flagged) & kFlagRightGripFree) != 0);
    CHECK(FromFlags(-1.0f, 0.12f, 0.22f, ToFlags(flagged)).rightGripFree);
    CHECK(!FromFlags(-1.0f, 0.12f, 0.22f, kFlagLeftTrigger).rightGripFree);
}

// The right grip holds the gun (research/19): never RB, every squeeze counted; RB from rbSource.
void TestRightGripHolds() {
    using namespace mevr::game::gamepad;
    constexpr WORD kRb = XINPUT_GAMEPAD_RIGHT_SHOULDER;
    mevr::vr::controllers::State state;
    Latches latches;
    Options options;
    options.rightGripHolds = true;
    options.rbSource = RbSource::Y;
    // Every squeeze is kept from the game and counted, anywhere.
    state.right.squeeze = 1.0f;
    CHECK((FromControllers(state, latches, options).wButtons & kRb) == 0);
    CHECK(latches.rightHold && RightGripReport(latches) == ((1u << 1) | 1u));
    // The option dropping mid-squeeze (a menu, the Mako) doesn't make the held grip RB.
    Options legacy;
    CHECK((FromControllers(state, latches, legacy).wButtons & kRb) == 0);
    state.right.squeeze = 0.0f;
    FromControllers(state, latches, options);
    CHECK(!latches.rightHold && RightGripReport(latches) == (1u << 1));
    // A new squeeze without the option is RB, as always.
    state.right.squeeze = 1.0f;
    CHECK((FromControllers(state, latches, legacy).wButtons & kRb) != 0);
    state.right.squeeze = 0.0f;
    FromControllers(state, latches, legacy);
    // Halcyon's menu: still not RB, but not counted (it must never draw a weapon).
    Options menu = options;
    menu.countKept = false;
    state.right.squeeze = 1.0f;
    CHECK((FromControllers(state, latches, menu).wButtons & kRb) == 0);
    CHECK(RightGripReport(latches) == ((1u << 1) | 1u));
    state.right.squeeze = 0.0f;
    FromControllers(state, latches, options);

    // Y as the RB source: Y is RB, not Y; X and B keep their own buttons.
    state = {};
    latches = {};
    state.left.secondary = true;
    state.left.primary = true;
    state.right.secondary = true;
    auto pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & kRb) != 0 && (pad.wButtons & XINPUT_GAMEPAD_Y) == 0);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_X) != 0 && (pad.wButtons & XINPUT_GAMEPAD_B) != 0);
    // A press keeps its meaning: Y held stays RB when the option drops (the power wheel stays open).
    pad = FromControllers(state, latches, legacy);
    CHECK((pad.wButtons & kRb) != 0 && (pad.wButtons & XINPUT_GAMEPAD_Y) == 0);
    state.left.secondary = false;
    pad = FromControllers(state, latches, legacy);
    CHECK((pad.wButtons & kRb) == 0);
    // ...and a Y pressed without the option is Y.
    state.left.secondary = true;
    pad = FromControllers(state, latches, legacy);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_Y) != 0 && (pad.wButtons & kRb) == 0);
    pad = FromControllers(state, latches, options);  // held on: still Y
    CHECK((pad.wButtons & XINPUT_GAMEPAD_Y) != 0 && (pad.wButtons & kRb) == 0);

    // The flags cross the boundary; an unknown source reads as none.
    Options const back = FromFlags(-1.0f, 0.12f, 0.22f, ToFlags(options));
    CHECK(back.rightGripHolds && back.rbSource == RbSource::Y);
    CHECK(FromFlags(-1.0f, 0.12f, 0.22f, kFlagRightGripHolds | (0xFu << kRbSourceShift)).rbSource == RbSource::None);
    CHECK(ToFlags(Options{}) == (kFlagLeftTrigger | kFlagSupportAims | kFlagGripShoulder));
}

// The right stick click as RB (the default RB source): commit delay, tap after the double-click
// window, Halcyon's double-click recenter, the stick pushed over, the chords.
// ME1's controller recenter on the sequels' controllers (T43): the right stick double-clicked, counted as Halcyon LE1 counts
// R3 on the game's pad and as RbFromStickClick and PowerHoldFromStickClick count it (so the power wheel's hold never opens on
// the second press).
void TestRecenterFromStickClick() {
    using namespace mevr::game::gamepad;
    RecenterClick s;
    RbClickInput in;
    in.enabled = true;
    std::uint64_t t = 1000;
    auto const step = [&](bool click, std::uint64_t advance) {
        t += advance;
        in.click = click;
        in.nowMs = t;
        return RecenterFromStickClick(s, in);
    };
    // Two quick clicks: the recenter at the second press, 180 ms after the first.
    CHECK(!step(true, 0));
    CHECK(!step(false, 60));
    CHECK(step(true, 120));
    CHECK(!step(true, 50));    // held: once
    CHECK(!step(false, 10));
    // The pair is used up: a third press 100 ms later is a new first one, a fourth inside the window recenters again.
    CHECK(!step(true, 90));
    CHECK(!step(false, 30));
    CHECK(step(true, 100));
    CHECK(!step(false, 30));
    // Press to press, kRbDoubleClickMs: 400 is a double-click, 401 isn't (the second press is a new first one).
    t += 2000;
    CHECK(!step(true, 0));
    CHECK(!step(false, 100));
    CHECK(step(true, 300));
    CHECK(!step(false, 10));
    t += 2000;
    CHECK(!step(true, 0));
    CHECK(!step(false, 100));
    CHECK(!step(true, 301));
    CHECK(!step(false, 10));
    CHECK(step(true, 100));   // ...and that one's pair
    CHECK(!step(false, 10));
    // A long first press (the power wheel's hold, 0.3 s) still counts press to press, as on ME1.
    t += 2000;
    CHECK(!step(true, 0));
    CHECK(!step(true, 350));
    CHECK(!step(false, 10));
    CHECK(!step(true, 100));  // 460 ms press to press: no
    CHECK(!step(false, 10));
    // The both-sticks chord: a press with the left click down is never counted, nor does it end a pending first press.
    t += 2000;
    CHECK(!step(true, 0));
    CHECK(!step(false, 50));
    in.otherClick = true;
    CHECK(!step(true, 50));
    CHECK(!step(false, 50));
    in.otherClick = false;
    CHECK(step(true, 50));    // 200 ms after the first counted press
    CHECK(!step(false, 10));
    // Reserved clicks (the test loop's chord) count nothing.
    t += 2000;
    in.reserved = true;
    CHECK(!step(true, 0));
    CHECK(!step(false, 50));
    CHECK(!step(true, 50));
    CHECK(!step(false, 10));
    in.reserved = false;
    // Not enabled (Halcyon's own menu open): nothing counts, and the first press waiting is forgotten.
    t += 2000;
    CHECK(!step(true, 0));
    CHECK(!step(false, 50));
    in.enabled = false;
    CHECK(!step(true, 50));
    CHECK(!step(false, 10));
    in.enabled = true;
    CHECK(!step(true, 50));   // a new first press
    CHECK(!step(false, 10));
    CHECK(step(true, 100));
    CHECK(!step(false, 10));
    // No clock: nothing counts.
    in.nowMs = 0;
    s = {};
    in.click = true;
    CHECK(!RecenterFromStickClick(s, in));
    in.click = false;
    CHECK(!RecenterFromStickClick(s, in));
    in.click = true;
    CHECK(!RecenterFromStickClick(s, in));
}

void TestRbFromStickClick() {
    using namespace mevr::game::gamepad;
    using Phase = RbClick::Phase;
    RbClick s;
    RbClickInput in;
    in.enabled = true;
    std::uint64_t t = 1000;
    auto const step = [&](bool click, std::uint64_t advance) {
        t += advance;
        in.click = click;
        in.nowMs = t;
        return RbFromStickClick(s, in);
    };
    // A hold: no RB for the first kRbCommitMs, then RB until the click opens.
    CHECK(!step(true, 0) && s.phase == Phase::Pending);
    CHECK(!step(true, 50));
    CHECK(step(true, 60) && s.phase == Phase::Held);
    CHECK(step(true, 500));
    CHECK(!step(false, 10) && s.phase == Phase::Idle);
    // A quick click: RB only after the double-click window, for kRbTapMs.
    t += 1000;
    CHECK(!step(true, 0));
    CHECK(!step(false, 40) && s.phase == Phase::TapWait);
    CHECK(!step(false, 300));
    CHECK(step(false, 100) && s.phase == Phase::Tap);  // 440 ms after the press
    CHECK(step(false, 50));
    CHECK(!step(false, 40) && s.phase == Phase::Idle);
    // A double-click (Halcyon's recenter): neither click is RB.
    t += 1000;
    CHECK(!step(true, 0));
    CHECK(!step(false, 60));
    CHECK(!step(true, 120) && s.phase == Phase::Ignored);  // second press 180 ms after the first
    CHECK(!step(true, 200));
    CHECK(!step(false, 10) && s.phase == Phase::Idle);
    // ...and the pair is used up (as in Halcyon): a third click 100 ms later is a fresh first click,
    // whose tap a fourth click inside the window cancels (another recenter).
    CHECK(!step(true, 90) && s.phase == Phase::Pending);
    CHECK(!step(false, 30) && s.phase == Phase::TapWait);
    CHECK(!step(true, 100) && s.phase == Phase::Ignored);
    CHECK(!step(false, 30));
    CHECK(!step(false, 600) && s.phase == Phase::Idle);
    t += 1000;
    step(false, 0);
    // The stick pushed over (turning) when clicked: not RB, even if held.
    in.stickX = 0.9f;
    CHECK(!step(true, 0) && s.phase == Phase::Ignored);
    in.stickX = 0.0f;
    CHECK(!step(true, 300));
    CHECK(!step(false, 10));
    // Halcyon's both-sticks chord: the left click joining within the commit delay cancels it.
    t += 1000;
    CHECK(!step(true, 0));
    in.otherClick = true;
    CHECK(!step(true, 30) && s.phase == Phase::Ignored);
    CHECK(!step(true, 500));
    in.otherClick = false;
    CHECK(!step(false, 10));
    // The test loop's chord reserves the clicks.
    t += 1000;
    in.reserved = true;
    CHECK(!step(true, 0) && s.phase == Phase::Ignored);
    CHECK(!step(true, 300));
    in.reserved = false;
    CHECK(!step(false, 10));
    // Not the RB source: a new press is ignored, but one already held carries on.
    t += 1000;
    CHECK(!step(true, 0));
    CHECK(step(true, 150));
    in.enabled = false;
    CHECK(step(true, 100));
    CHECK(!step(false, 10));
    CHECK(!step(true, 1000) && s.phase == Phase::Ignored);
    CHECK(!step(false, 10));
    in.enabled = true;
    // No clock: RB follows an accepted click.
    s = {};
    in.nowMs = 0;
    in.click = true;
    CHECK(RbFromStickClick(s, in));
    in.click = false;
    CHECK(!RbFromStickClick(s, in));

    // Through the pad: R3 stays R3 (Halcyon reads it) and is RB once committed.
    mevr::vr::controllers::State state;
    Latches latches;
    Options options;
    options.rightGripHolds = true;
    options.rbSource = RbSource::RightStickClick;
    state.timeMs = 5000;
    state.right.stickClick = true;
    auto pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0 && (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) == 0);
    state.timeMs += 120;
    pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0 && (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0);
    // Without gripHolds the stick click is only R3.
    latches = {};
    state.timeMs += 2000;
    Options legacy;
    pad = FromControllers(state, latches, legacy);
    state.timeMs += 300;
    pad = FromControllers(state, latches, legacy);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) == 0);
}

// ---- The squad's weapons (core/vr/SquadMenu: the pointing, the wheel's panel; game/GamepadMapping's chord and gate) ----

void TestSquadPointing() {
    using namespace mevr::vr::squad_menu;
    float const deg = 3.14159265f / 180.0f;
    XrVector3f const origin{0.0f, 1.2f, 0.0f};
    XrVector3f const ahead{0.0f, 0.0f, -1.0f};
    // A target straight ahead is 0 degrees off; one 5 m ahead and 1 m right is about 11.3 degrees off.
    CHECK(AngleToRay(origin, ahead, {0.0f, 1.2f, -5.0f}) < 1e-3f);
    CHECK(std::abs(AngleToRay(origin, ahead, {1.0f, 1.2f, -5.0f}) / deg - 11.31f) < 0.05f);
    // Degenerate: a point at the origin or no direction is as far off as can be.
    CHECK(AngleToRay(origin, ahead, origin) > 3.1f);
    CHECK(AngleToRay(origin, {0.0f, 0.0f, 0.0f}, {0.0f, 1.2f, -5.0f}) > 3.1f);

    Target targets[2];
    targets[0] = {true, {-0.4f, 1.2f, -5.0f}};  // 4.6 degrees left
    targets[1] = {true, {0.6f, 1.2f, -5.0f}};   // 6.8 degrees right
    CHECK(PickPointed(origin, ahead, targets, 2, 10.0f * deg, 40.0f) == 0);
    // Pointing a little right picks the right one.
    XrVector3f const right = {std::sin(6.0f * deg), 0.0f, -std::cos(6.0f * deg)};
    CHECK(PickPointed(origin, right, targets, 2, 10.0f * deg, 40.0f) == 1);
    // A narrow cone misses both; a short reach misses both.
    CHECK(PickPointed(origin, ahead, targets, 2, 3.0f * deg, 40.0f) == -1);
    CHECK(PickPointed(origin, ahead, targets, 2, 10.0f * deg, 4.0f) == -1);
    // Pointing away: nobody within the cone, but the nearest to the ray is still known.
    XrVector3f const leftward{-1.0f, 0.0f, 0.0f};
    CHECK(PickPointed(origin, leftward, targets, 2, 10.0f * deg, 40.0f) == -1);
    CHECK(NearestToRay(origin, leftward, targets, 2) == 0);
    // Two squadmates in line (within a degree): the nearer one.
    targets[0] = {true, {0.0f, 1.2f, -12.0f}};
    targets[1] = {true, {0.05f, 1.2f, -4.0f}};
    CHECK(PickPointed(origin, ahead, targets, 2, 10.0f * deg, 40.0f) == 1);
    // An invalid target (no position) is never picked.
    targets[1].valid = false;
    CHECK(PickPointed(origin, ahead, targets, 2, 10.0f * deg, 40.0f) == 0);
    targets[0].valid = false;
    CHECK(PickPointed(origin, ahead, targets, 2, 10.0f * deg, 40.0f) == -1);
    CHECK(NearestToRay(origin, ahead, targets, 2) == -1);
}

void TestWheelPanelPlacement() {
    using namespace mevr::vr::squad_menu;
    XrVector3f const head{0.0f, 1.6f, 0.0f};
    XrVector3f const hand{-0.2f, 1.1f, -0.4f};
    XrPosef const pose = PlaceAtHand(hand, head, 0.27f);
    XrVector3f const d{pose.position.x - hand.x, pose.position.y - hand.y, pose.position.z - hand.z};
    CHECK(NearD(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), 0.27, 0.005));
    CHECK(d.y > 0.2f);                // mostly above the hand
    CHECK(d.x < 0.0f && d.z < 0.0f);  // and a little further out, away from the head
    // Its front (+Z) faces the eyes, its +X is level (no roll).
    XrVector3f const z = mevr::vr::overlay::Rotate(pose.orientation, {0.0f, 0.0f, 1.0f});
    XrVector3f const x = mevr::vr::overlay::Rotate(pose.orientation, {1.0f, 0.0f, 0.0f});
    XrVector3f const toHead{head.x - pose.position.x, head.y - pose.position.y, head.z - pose.position.z};
    float const n = std::sqrt(toHead.x * toHead.x + toHead.y * toHead.y + toHead.z * toHead.z);
    CHECK(NearD((z.x * toHead.x + z.y * toHead.y + z.z * toHead.z) / n, 1.0, 1e-3));
    CHECK(NearD(x.y, 0.0, 1e-4));
    float const q = pose.orientation.x * pose.orientation.x + pose.orientation.y * pose.orientation.y +
        pose.orientation.z * pose.orientation.z + pose.orientation.w * pose.orientation.w;
    CHECK(NearD(q, 1.0, 1e-4));
    // A hand straight under the head still gives a usable pose.
    XrPosef const under = PlaceAtHand({0.0f, 1.0f, 0.0f}, head, 0.27f);
    CHECK(std::isfinite(under.position.x) && std::isfinite(under.orientation.w));
}

void TestStickChord() {
    using namespace mevr::game::gamepad;
    StickChord c;
    std::uint64_t t = 10000;
    auto const step = [&](bool l, bool r, std::uint64_t advance) {
        t += advance;
        return UpdateStickChord(c, l, r, t);
    };
    // A tap: both down within the join window, both up within 300 ms of the first press: a snapshot.
    CHECK(!step(true, false, 0).tap);
    CHECK(!step(true, true, 40).tap);
    CHECK(!step(true, true, 100).hold);
    CHECK(!step(false, true, 60).tap);
    StickChordStep s = step(false, false, 30);
    CHECK(s.tap && !s.hold);
    // A hold: Halcyon's menu once at 400 ms, and no snapshot when they're let go.
    t += 1000;
    step(true, true, 0);
    CHECK(!step(true, true, 390).hold);
    s = step(true, true, 20);
    CHECK(s.hold && !s.tap);
    CHECK(!step(true, true, 500).hold);  // once per hold
    s = step(false, false, 10);
    CHECK(!s.tap && !s.hold);
    // Too slow to be a tap (350 ms), too short to be a hold: nothing.
    t += 1000;
    step(true, true, 0);
    s = step(false, false, 350);
    CHECK(!s.tap && !s.hold);
    // The second click too late (150 ms after the first): no tap, even if quick after.
    t += 1000;
    step(false, true, 0);
    step(true, true, 150);
    s = step(false, false, 60);
    CHECK(!s.tap);
    // One stick alone is never a chord.
    t += 1000;
    step(true, false, 0);
    s = step(false, false, 50);
    CHECK(!s.tap && !s.hold);
}

void TestSquadContext() {
    using namespace mevr::vr::squad_context;
    // ---- The scene: Shepard at the origin facing +X, Garrus and Wrex along, three enemy groups.
    Scene scene;
    scene.time = 100.0;
    scene.player = {0.0f, 0.0f, 0.0f};
    scene.head = {0.0f, 0.0f, 1.6f};
    scene.headYawDeg = 0.0f;
    scene.combat = true;
    scene.shepardWeapon = 2;
    Member garrus;
    garrus.letter = 'G';
    garrus.present = true;
    garrus.carried = (1u << 3) | (1u << 2);
    garrus.inHand = 3;
    garrus.powers = {{"OVR", 0.0f}, {"DMP", 9.0f}};
    Member wrex;
    wrex.letter = 'W';
    wrex.present = true;
    wrex.carried = 1u << 1;
    wrex.inHand = 1;
    wrex.powers = {{"THR", 0.0f}};
    Member tali;
    tali.letter = 'T';
    scene.party = {garrus, wrex, tali};
    auto const hostile = [](PawnId id, float x, float y, float z, char const* type, char const* surface = "") {
        Hostile h;
        h.id = id;
        h.position = {x, y, z};
        h.type = type;
        h.surface = surface;
        return h;
    };
    // Left, far, above, on the bridge: three troopers. Ahead near level: a destroyer. Right, mid, level: two troopers.
    scene.hostiles = {hostile(11, 25.0f, -20.0f, 4.0f, "geth trooper", "bridge"), hostile(12, 26.0f, -21.0f, 4.0f, "geth trooper", "bridge"),
        hostile(13, 24.0f, -19.0f, 4.2f, "geth trooper", "bridge"), hostile(21, 8.0f, 1.0f, 0.0f, "geth destroyer"),
        hostile(31, 18.0f, 14.0f, 0.0f, "geth trooper"), hostile(32, 19.0f, 15.0f, 0.0f, "geth trooper")};
    scene.aimTarget = 21;
    scene.gazeTarget = 12;
    // Geometry helpers.
    CHECK(std::abs(BearingDeg({0, 0, 0}, 0.0f, {10.0f, 10.0f, 0.0f}) - 45.0f) < 0.01f);
    CHECK(std::abs(BearingDeg({0, 0, 0}, 90.0f, {10.0f, 10.0f, 0.0f}) + 45.0f) < 0.01f);
    CHECK(std::abs(BearingDeg({0, 0, 0}, 170.0f, {-10.0f, -1.0f, 0.0f}) - 15.71f) < 0.1f);  // wraps
    CHECK(AngleTo({{0, 0, 0}, {1, 0, 0}}, {5, 0, 0}) < 0.01f && std::abs(AngleTo({{0, 0, 0}, {1, 0, 0}}, {0, 5, 0}) - 90.0f) < 0.01f);
    CHECK(AngleTo({{0, 0, 0}, {0, 0, 0}}, {5, 0, 0}) == 180.0f && AngleTo({{1, 1, 1}, {1, 0, 0}}, {1, 1, 1}) == 180.0f);
    CHECK(WeaponFromCode("SR") == 3 && WeaponFromCode("PI") == 0 && !WeaponFromCode("XX") && std::string(WeaponCode(7)) == "-");
    // ---- Groups: three, left to right, with the words and the flags.
    GroupSettings gs;
    Grouper grouper;
    auto const& groups = grouper.Update(scene, gs);
    CHECK(groups.size() == 3);
    CHECK(groups[0].id == 1 && groups[1].id == 2 && groups[2].id == 3);
    CHECK(Count(groups[0]) == 3 && Count(groups[1]) == 1 && Count(groups[2]) == 2);
    CHECK(groups[0].type == "geth trooper" && groups[1].type == "geth destroyer" && groups[0].surface == "bridge" && groups[1].surface.empty());
    CHECK(groups[0].sector == Sector::Left && groups[0].band == Band::Far && groups[0].elevation == Elevation::Above);
    CHECK(groups[1].sector == Sector::Ahead && groups[1].band == Band::Near && groups[1].elevation == Elevation::Level);
    CHECK(groups[2].sector == Sector::Right && groups[2].band == Band::Mid && groups[2].elevation == Elevation::Level);
    CHECK(groups[0].farthest && groups[0].leftmost && groups[0].highest && groups[0].biggest && !groups[0].nearest);
    CHECK(groups[1].nearest && !groups[1].biggest && groups[2].rightmost && !groups[2].highest);
    CHECK(GroupOf(groups, 12) == 1 && GroupOf(groups, 21) == 2 && GroupOf(groups, 32) == 3 && GroupOf(groups, 99) == 0 && GroupOf(groups, 0) == 0);
    CHECK(Find(groups, 2) != nullptr && Find(groups, 4) == nullptr);
    // A trooper of E1 dies, the destroyer steps aside, a new enemy appears far right: ids stay, the newcomer is E4.
    scene.hostiles[0].health = 0.0f;
    scene.hostiles[3].position = {9.0f, -1.0f, 0.0f};
    scene.hostiles.push_back(hostile(41, 40.0f, 40.0f, 0.0f, "krogan"));
    grouper.Update(scene, gs);
    CHECK(groups.size() == 4 && groups[0].id == 1 && Count(groups[0]) == 2 && groups[1].id == 2 && groups[2].id == 3 && groups[3].id == 4);
    CHECK(!groups[0].biggest && groups[0].members.size() == 2 && groups[3].farthest && groups[3].rightmost);
    // E2 wiped out: its id isn't reused; a later cluster is E5.
    scene.hostiles[3].health = 0.0f;
    grouper.Update(scene, gs);
    CHECK(groups.size() == 3 && Find(groups, 2) == nullptr);
    scene.hostiles.push_back(hostile(51, 6.0f, 0.0f, 0.0f, "geth destroyer"));
    grouper.Update(scene, gs);
    CHECK(groups.size() == 4 && Find(groups, 5) != nullptr && Find(groups, 5)->nearest);
    // Another level keeps a cluster apart: the same spot 4 m up is its own group.
    scene.hostiles.push_back(hostile(61, 6.5f, 0.5f, 4.0f, "geth hopper"));
    grouper.Update(scene, gs);
    CHECK(groups.size() == 5 && GroupOf(groups, 61) != GroupOf(groups, 51));
    // Reset: ids from 1 again, in the left-to-right order.
    grouper.Reset();
    grouper.Update(scene, gs);
    CHECK(groups[0].id == 1 && groups.back().id == static_cast<int>(groups.size()));
    // maxGroups keeps the nearest.
    GroupSettings two = gs;
    two.maxGroups = 2;
    Grouper g2;
    auto const& near2 = g2.Update(scene, two);
    CHECK(near2.size() == 2 && (GroupOf(near2, 51) != 0) && (GroupOf(near2, 61) != 0));
    // Nothing alive: no groups.
    Scene empty = scene;
    for (Hostile& h : empty.hostiles) h.health = 0.0f;
    Grouper g3;
    CHECK(g3.Update(empty, gs).empty());
    // ---- Deixis: the original three groups again.
    scene.hostiles = {hostile(11, 25.0f, -20.0f, 4.0f, "geth trooper", "bridge"), hostile(12, 26.0f, -21.0f, 4.0f, "geth trooper", "bridge"),
        hostile(13, 24.0f, -19.0f, 4.2f, "geth trooper", "bridge"), hostile(21, 8.0f, 1.0f, 0.0f, "geth destroyer"),
        hostile(31, 18.0f, 14.0f, 0.0f, "geth trooper"), hostile(32, 19.0f, 15.0f, 0.0f, "geth trooper")};
    grouper.Reset();
    grouper.Update(scene, gs);
    CHECK(groups.size() == 3 && groups[0].id == 1);
    auto const rayAt = [&](Vec3 const& from, Vec3 const& to) {
        return Ray{from, {to.x - from.x, to.y - from.y, to.z - from.z}};
    };
    Vec3 const e1 = groups[0].centre, e2 = groups[1].centre, e3 = groups[2].centre;
    DeixisSettings ds;
    PoseHistory poses;
    // The head looks at E3 until 0.3 s before the word, then at E1; the right hand points at E1 around the word.
    for (double t = 98.0; t <= 100.5; t += 1.0 / 90.0) {
        PoseSample s;
        s.time = t;
        s.head = rayAt(scene.head, t < 99.7 ? e3 : e1);
        s.rightValid = t >= 99.8 && t <= 100.3;
        s.rightAim = rayAt({0.3f, 0.3f, 1.2f}, e1);
        poses.Push(s);
    }
    CHECK(poses.Size() > 200);
    auto cands = Resolve(poses, 100.0, groups, scene, ds);
    CHECK(cands.size() >= 2 && cands[0].group == 1 && cands[0].score > 0.5f && cands[1].group == 3 && cands[1].score < cands[0].score);
    // Head only: looking at E1 the whole second before the word.
    PoseHistory headOnly;
    for (double t = 98.0; t <= 100.5; t += 1.0 / 90.0) {
        PoseSample s;
        s.time = t;
        s.head = rayAt(scene.head, e1);
        headOnly.Push(s);
    }
    cands = Resolve(headOnly, 100.0, groups, scene, ds);
    CHECK(!cands.empty() && cands[0].group == 1 && cands[0].score > 0.5f && cands[0].score <= 1.0f);
    // A hand held on a group all along scores 1; a head is worth less than a hand.
    PoseHistory handOnly;
    for (double t = 98.0; t <= 100.5; t += 1.0 / 90.0) {
        PoseSample s;
        s.time = t;
        s.leftValid = true;
        s.leftAim = rayAt({-0.3f, 0.3f, 1.2f}, e2);
        handOnly.Push(s);
    }
    cands = Resolve(handOnly, 100.0, groups, scene, ds);
    CHECK(cands.size() == 1 && cands[0].group == 2 && cands[0].score > 0.99f);
    auto const headScore = Resolve(headOnly, 100.0, groups, scene, ds)[0].score;
    CHECK(headScore < cands[0].score);
    // Nobody looked anywhere near: no candidates. No history: none. No groups: none.
    PoseHistory away;
    for (double t = 98.0; t <= 100.5; t += 1.0 / 90.0) {
        PoseSample s;
        s.time = t;
        s.head = Ray{scene.head, {-1.0f, 0.0f, 0.0f}};
        away.Push(s);
    }
    CHECK(Resolve(away, 100.0, groups, scene, ds).empty());
    CHECK(Resolve(PoseHistory(), 100.0, groups, scene, ds).empty());
    CHECK(Resolve(poses, 100.0, {}, scene, ds).empty());
    // The history keeps 4 s.
    PoseHistory keep(4.0);
    for (double t = 0.0; t <= 10.0; t += 0.5) {
        PoseSample s;
        s.time = t;
        keep.Push(s);
    }
    std::vector<PoseSample> got;
    keep.Between(0.0, 10.0, got);
    CHECK(got.size() == 9 && got.front().time == 6.0 && got.back().time == 10.0);
    // The up bias: a head aimed 5 degrees under a target still scores it well; the hand has no bias.
    PoseHistory low;
    for (double t = 99.0; t <= 100.2; t += 1.0 / 90.0) {
        PoseSample s;
        s.time = t;
        Ray r = rayAt(scene.head, e2);
        float const flat = std::sqrt(r.direction.x * r.direction.x + r.direction.y * r.direction.y);
        r.direction.z -= flat * std::tan(5.0f * 3.14159265f / 180.0f);
        s.head = r;
        low.Push(s);
    }
    cands = Resolve(low, 100.0, groups, scene, ds);
    CHECK(!cands.empty() && cands[0].group == 2 && cands[0].score > 0.4f);
    // ---- Actions: the line both ways.
    Action a;
    a.who = {Who::Member, 'G'};
    a.weapon = 3;
    a.order = Order::Attack;
    a.target = {Target::Pointed, 1};
    CHECK(Line(a) == "G|SR|-|attack|PT1");
    auto p = ParseLine("G|SR|-|attack|PT1");
    CHECK(p && p->who.kind == Who::Member && p->who.letter == 'G' && p->weapon == 3 && p->power.empty() && p->order == Order::Attack &&
        p->target.kind == Target::Pointed && p->target.index == 1);
    p = ParseLine(" all | - | - | regroup | - ");
    CHECK(p && p->who.kind == Who::All && p->weapon == -1 && p->order == Order::Regroup && p->target.kind == Target::None);
    CHECK(Line(*p) == "ALL|-|-|regroup|-");
    p = ParseLine("LAST|-|-|attack|OTHER");
    CHECK(p && p->who.kind == Who::Last && p->target.kind == Target::Other && Line(*p) == "LAST|-|-|attack|OTHER");
    p = ParseLine("W|-|thr|use|E12");
    CHECK(p && p->power == "THR" && p->order == Order::Use && p->target.kind == Target::Group && p->target.index == 12);
    p = ParseLine("L|-|-|follow|SELF");
    CHECK(p && p->target.kind == Target::Self && Line(*p) == "L|-|-|follow|SELF");
    p = ParseLine("G|-|-|move|AIM");
    CHECK(p && p->target.kind == Target::Aim);
    p = ParseLine("G|-|-|repeat|GAZE");
    CHECK(p && p->order == Order::Repeat && p->target.kind == Target::Gaze);
    CHECK(!ParseLine("G|SR|-|attack") && !ParseLine("") && !ParseLine("GW|-|-|attack|E1") && !ParseLine("G|XX|-|attack|E1"));
    CHECK(!ParseLine("G|-|ov3|attack|E1") && !ParseLine("G|-|-|dance|E1") && !ParseLine("G|-|-|attack|E0") && !ParseLine("G|-|-|attack|PTx"));
    CHECK(!ParseLine("G|-|-|attack|Q1") && !ParseLine("G|-|-|attack|E99999"));
    CHECK(ParseOrder("Attack") == Order::Attack && ParseOrder("-") == Order::None && !ParseOrder("charge"));
    // ---- Validation and resolution.
    std::vector<Deictic> deictics = {{1, "those", {{1, 0.81f}, {3, 0.12f}}}};
    std::vector<Command> history;
    Resolved r = Validate(*ParseLine("G|SR|-|attack|PT1"), scene, groups, deictics, history);
    CHECK(r.ok && r.who == 'G' && !r.all && r.weapon == 3 && r.power.empty() && r.order == Order::Attack && r.group == 1 && r.runnerUp == 3);
    CHECK(r.problem.empty() && !r.notReady);
    // A power not ready: the soft refusal, with the seconds.
    r = Validate(*ParseLine("G|-|DMP|use|E2"), scene, groups, deictics, history);
    CHECK(r.ok && r.notReady && std::abs(r.readyInS - 9.0f) < 0.01f && r.group == 2 && r.order == Order::Use);
    // A power alone is a use.
    r = Validate(*ParseLine("G|-|OVR|-|E2"), scene, groups, deictics, history);
    CHECK(r.ok && r.order == Order::Use && r.power == "OVR" && !r.notReady);
    // Not with you, down, no such weapon, no such power, no such group, PT with nothing.
    CHECK(!Validate(*ParseLine("T|-|-|attack|E1"), scene, groups, deictics, history).ok);
    CHECK(!Validate(*ParseLine("W|SR|-|attack|E1"), scene, groups, deictics, history).ok);
    CHECK(!Validate(*ParseLine("W|-|OVR|use|E1"), scene, groups, deictics, history).ok);
    CHECK(!Validate(*ParseLine("W|-|-|attack|E7"), scene, groups, deictics, history).ok);
    CHECK(!Validate(*ParseLine("W|-|-|attack|PT2"), scene, groups, deictics, history).ok);
    Scene down = scene;
    down.party[1].alive = false;
    r = Validate(*ParseLine("W|-|-|attack|E1"), down, groups, deictics, history);
    CHECK(!r.ok && r.problem == "W is down");
    // Everyone: no weapon or power; a target by the gun or the look when none is given.
    r = Validate(*ParseLine("ALL|-|-|regroup|-"), scene, groups, deictics, history);
    CHECK(r.ok && r.all && r.who == 0 && r.group == 0 && r.order == Order::Regroup);
    CHECK(!Validate(*ParseLine("ALL|SR|-|attack|E1"), scene, groups, deictics, history).ok);
    r = Validate(*ParseLine("ALL|-|-|attack|-"), scene, groups, deictics, history);
    CHECK(r.ok && r.group == 2);  // the gun's target (the destroyer) first
    Scene noAim = scene;
    noAim.aimTarget = 0;
    r = Validate(*ParseLine("ALL|-|-|attack|-"), noAim, groups, deictics, history);
    CHECK(r.ok && r.group == 1);  // then the look (trooper 12 is in E1)
    noAim.gazeTarget = 0;
    {
        // Then the nearest enemy (2026-11-29: a vague order is carried out); none at all: refused.
        int nearest = 0;
        float nearestM = 1e9f;
        for (Group const& g : groups) {
            if (g.distanceM < nearestM) { nearestM = g.distanceM; nearest = g.id; }
        }
        r = Validate(*ParseLine("ALL|-|-|attack|-"), noAim, groups, deictics, history);
        CHECK(r.ok && r.group == nearest && nearest != 0);
        CHECK(!Validate(*ParseLine("ALL|-|-|attack|-"), noAim, {}, deictics, history).ok);
    }
    r = Validate(*ParseLine("W|-|-|attack|AIM"), scene, groups, deictics, history);
    CHECK(r.ok && r.group == 2 && r.runnerUp == 0);  // no other destroyer group
    r = Validate(*ParseLine("W|-|-|attack|GAZE"), scene, groups, deictics, history);
    CHECK(r.ok && r.group == 1 && r.runnerUp == 3);  // the other trooper group
    // A move needs no target; "move there" takes the point.
    r = Validate(*ParseLine("W|-|-|move|-"), scene, groups, deictics, history);
    CHECK(r.ok && r.group == 0);
    r = Validate(*ParseLine("W|-|-|move|PT1"), scene, groups, deictics, history);
    CHECK(r.ok && r.group == 1);
    // Nothing at all.
    CHECK(!Validate(*ParseLine("W|-|-|-|-"), scene, groups, deictics, history).ok);
    // LAST and OTHER need a history; "you too" copies the order to another member; OTHER prefers the same type.
    CHECK(!Validate(*ParseLine("LAST|-|-|attack|E1"), scene, groups, deictics, history).ok);
    CHECK(!Validate(*ParseLine("W|-|-|attack|LAST"), scene, groups, deictics, history).ok);
    CHECK(!Validate(*ParseLine("W|-|-|repeat|-"), scene, groups, deictics, history).ok);
    Command done;
    done.who = 'G';
    done.action = *ParseLine("G|-|OVR|use|E1");
    done.group = 1;
    done.time = 86.0;
    history.push_back(done);
    r = Validate(*ParseLine("W|-|-|attack|LAST"), scene, groups, deictics, history);
    CHECK(r.ok && r.who == 'W' && r.group == 1);
    r = Validate(*ParseLine("LAST|-|-|attack|OTHER"), scene, groups, deictics, history);
    CHECK(r.ok && r.who == 'G' && r.group == 3);  // the other troopers, not the destroyer
    r = Validate(*ParseLine("G|-|-|repeat|-"), scene, groups, deictics, history);
    CHECK(r.ok && r.who == 'G' && r.power == "OVR" && r.order == Order::Use && r.group == 1);
    r = Validate(*ParseLine("W|-|-|repeat|-"), scene, groups, deictics, history);
    CHECK(!r.ok);  // Wrex has no Overload
    // ---- The block, line by line.
    std::string const block = Block(scene, groups, deictics, history, "Garrus, equip your sniper and take out those troops on the bridge");
    CHECK(block ==
        "NOW combat\n"
        "PARTY G:AR,SR* | OVR ok, DMP 9s\n"
        "PARTY W:SG* | THR ok\n"
        "SHEP AR*\n"
        "E1 geth trooper x3 | left far above | bridge | farthest leftmost highest biggest\n"
        "E2 geth destroyer x1 | ahead near level | nearest\n"
        "E3 geth trooper x2 | right mid level | rightmost\n"
        "AIM E2 | GAZE E1\n"
        "PT1 \"those\" = E1 .81, E3 .12\n"
        "LAST G use E1 OVR 14s\n"
        "SAY Garrus, equip your sniper and take out those troops on the bridge\n");
    // Explore, holstered, a squadmate down, no powers, nothing pointed at, no history, nothing said.
    Scene quiet = scene;
    quiet.combat = false;
    quiet.shepardWeapon = -1;
    quiet.party[1].alive = false;
    quiet.party[1].powers.clear();
    quiet.aimTarget = 0;
    quiet.gazeTarget = 0;
    quiet.hostiles[0].visible = quiet.hostiles[1].visible = quiet.hostiles[2].visible = false;
    Grouper gq;
    std::string const quietBlock = Block(quiet, gq.Update(quiet, gs), {{2, "there", {}}}, {}, "");
    CHECK(quietBlock ==
        "NOW explore\n"
        "PARTY G:AR,SR* | OVR ok, DMP 9s\n"
        "PARTY W:SG* | - | down\n"
        "SHEP holstered\n"
        "E1 geth trooper x3 | left far above | bridge | farthest leftmost highest biggest | hidden\n"
        "E2 geth destroyer x1 | ahead near level | nearest\n"
        "E3 geth trooper x2 | right mid level | rightmost\n"
        "PT2 \"there\" = nothing\n");
    // Two commands in the history: the newest first.
    Command older = done;
    older.who = 0;
    older.action = *ParseLine("ALL|-|-|follow|-");
    older.group = 0;
    older.time = 70.0;
    std::vector<Command> three = {older, done, done};
    three[2].time = 95.0;
    std::string const hist = Block(scene, groups, {}, three, "");
    CHECK(hist.find("LAST G use E1 OVR 5s; G use E1 OVR 14s\n") != std::string::npos && hist.find("follow") == std::string::npos);
    // ---- The prefix from a roster.
    RosterEntry ge;
    ge.letter = 'G';
    ge.name = "Garrus Vakarian";
    ge.aliases = {"Garrus", "Vakarian", "the turian"};
    ge.weapons = (1u << 3) | (1u << 2) | (1u << 0);
    ge.powers = {{"OVR", "overload"}, {"DMP", "damping"}};
    RosterEntry le;
    le.letter = 'L';
    le.name = "Liara T'Soni";
    std::string const prefix = Prefix({ge, le});
    CHECK(prefix.find("WHO|WEAPON|POWER|ORDER|TARGET") != std::string::npos);
    CHECK(prefix.find("G Garrus Vakarian: Garrus, Vakarian, the turian. Weapons PI, AR, SR. Powers OVR overload, DMP damping.\n") != std::string::npos);
    CHECK(prefix.find("L Liara T'Soni. Weapons -. Powers -.\n") != std::string::npos);
}

void TestSquadGesture() {
    using namespace mevr::vr::squad_gesture;
    using mevr::vr::squad_context::Order;
    Settings s;
    Machine m;
    auto const tick = [&](bool newSqueeze, bool squeezed, Hit hit, int group = 0, float distance = 0.0f, int pointed = -1, bool usable = true,
                          double dt = 0.1) {
        Input in;
        in.dt = dt;
        in.usable = usable;
        in.newSqueeze = newSqueeze;
        in.squeezed = squeezed;
        in.pointedMember = pointed;
        in.hit = hit;
        in.hitGroup = group;
        in.hitDistanceM = distance;
        return m.Advance(in, s);
    };
    // Nothing without a new squeeze; a squeeze that another feature claimed never reaches here (newSqueeze false).
    Step st = tick(false, true, Hit::Enemy, 1);
    CHECK(!st.started && !st.order.given && !m.holding);
    // Squeeze pointing at nobody, sweep to an enemy, let go: everyone attacks that group.
    st = tick(true, true, Hit::None);
    CHECK(st.started && m.holding && m.member == -1);
    st = tick(false, true, Hit::Enemy, 2);
    CHECK(!st.started && st.hitChanged && !st.order.given);
    st = tick(false, true, Hit::Enemy, 2);
    CHECK(!st.hitChanged);
    st = tick(false, true, Hit::Enemy, 3);
    CHECK(st.hitChanged);
    st = tick(false, false, Hit::Enemy, 3);
    CHECK(st.order.given && st.order.order == Order::Attack && st.order.group == 3 && st.order.member == -1 && !m.holding);
    // Squeeze pointing at squadmate 1, let go on the ground far away: that squadmate moves there.
    st = tick(true, true, Hit::Squadmate, 0, 0.0f, 1);
    CHECK(st.started && m.member == 1);
    tick(false, true, Hit::Ground, 0, 12.0f);
    st = tick(false, false, Hit::Ground, 0, 12.0f);
    CHECK(st.order.given && st.order.order == Order::Move && st.order.toPoint && st.order.member == 1 && st.order.group == 0);
    // The ground near Shepard: regroup. The sky: regroup. A squadmate at release (nobody at the start): that one follows.
    tick(true, true, Hit::None);
    st = tick(false, false, Hit::Ground, 0, 1.0f);
    CHECK(st.order.given && st.order.order == Order::Follow && !st.order.toPoint && st.order.member == -1);
    tick(true, true, Hit::None);
    st = tick(false, false, Hit::None);
    CHECK(st.order.given && st.order.order == Order::Follow);
    tick(true, true, Hit::None);
    st = tick(false, false, Hit::Squadmate, 0, 0.0f, 0);
    CHECK(st.order.given && st.order.order == Order::Follow && st.order.member == 0);
    // The start's squadmate wins over the release's.
    tick(true, true, Hit::Squadmate, 0, 0.0f, 1);
    st = tick(false, false, Hit::Squadmate, 0, 0.0f, 0);
    CHECK(st.order.given && st.order.member == 1);
    // A blip: squeezed and let go within minHoldS: nothing.
    st = tick(true, true, Hit::Enemy, 1, 0.0f, -1, true, 0.01);
    CHECK(st.started);
    st = tick(false, false, Hit::Enemy, 1, 0.0f, -1, true, 0.01);
    CHECK(st.cancelled && !st.order.given && std::string(st.why) == "a blip" && !m.holding);
    // Held too long: called off, and letting go afterwards gives nothing.
    st = tick(true, true, Hit::Enemy, 1);
    for (int i = 0; i < 90 && !st.cancelled; ++i) {
        st = tick(false, true, Hit::Enemy, 1);
    }
    CHECK(st.cancelled && std::string(st.why) == "held too long" && !m.holding);
    st = tick(false, false, Hit::Enemy, 1);
    CHECK(!st.order.given && !st.cancelled);
    // No longer usable while holding: called off.
    tick(true, true, Hit::Enemy, 1);
    st = tick(false, true, Hit::Enemy, 1, 0.0f, -1, false);
    CHECK(st.cancelled && !m.holding);
    // Turned off: no start; turned off while holding: called off.
    s.enabled = false;
    st = tick(true, true, Hit::Enemy, 1);
    CHECK(!st.started && !m.holding);
    s.enabled = true;
    tick(true, true, Hit::Enemy, 1);
    s.enabled = false;
    st = tick(false, true, Hit::Enemy, 1);
    CHECK(st.cancelled && std::string(st.why) == "turned off");
    s.enabled = true;
    // Not usable: no start.
    st = tick(true, true, Hit::Enemy, 1, 0.0f, -1, false);
    CHECK(!st.started);
    CHECK(std::string(Name(Hit::Ground)) == "the ground" && std::string(Name(Hit::Enemy)) == "an enemy");
}

void TestSquadParser() {
    using namespace mevr::vr::squad_parser;
    namespace sc = mevr::vr::squad_context;
    // Helpers.
    auto const toks = Tokens("Garrus, EQUIP your sniper! and... take-out those");
    CHECK(toks.size() == 8 && toks[0] == "garrus" && toks[1] == "equip" && toks[5] == "take" && toks[6] == "out" && toks[7] == "those");
    CHECK(Similarity("garrus", "garrus") == 1.0f && std::abs(Similarity("garrus", "gareth") - 0.5f) < 0.01f && Similarity("", "abc") == 0.0f);
    CHECK(Singular("troopers") == "trooper" && Singular("geth") == "geth" && Singular("enemies") == "enemy" && Singular("boss") == "boss");
    // The scene: Garrus and Wrex along; the groups as in TestSquadContext.
    sc::Scene scene;
    scene.combat = true;
    sc::Member garrus;
    garrus.letter = 'G';
    garrus.present = true;
    garrus.carried = (1u << 3) | (1u << 2);
    garrus.powers = {{"OVR", 0.0f}, {"DMP", 9.0f}};
    sc::Member wrex;
    wrex.letter = 'W';
    wrex.present = true;
    wrex.carried = 1u << 1;
    wrex.powers = {{"THR", 0.0f}};
    sc::Member liara;
    liara.letter = 'L';
    scene.party = {garrus, wrex, liara};
    auto const group = [](int id, char const* type, int count, sc::Sector sector, sc::Band band, sc::Elevation elevation, char const* surface, float distance) {
        sc::Group g;
        g.id = id;
        g.type = type;
        g.members.assign(static_cast<std::size_t>(count), 0);
        g.sector = sector;
        g.band = band;
        g.elevation = elevation;
        g.surface = surface;
        g.distanceM = distance;
        return g;
    };
    std::vector<sc::Group> groups = {group(1, "geth trooper", 3, sc::Sector::Left, sc::Band::Far, sc::Elevation::Above, "bridge", 32.0f),
        group(2, "geth destroyer", 1, sc::Sector::Ahead, sc::Band::Near, sc::Elevation::Level, "", 8.0f),
        group(3, "geth trooper", 2, sc::Sector::Right, sc::Band::Mid, sc::Elevation::Level, "", 23.0f)};
    groups[0].farthest = groups[0].leftmost = groups[0].highest = groups[0].biggest = true;
    groups[1].nearest = true;
    groups[2].rightmost = true;
    std::vector<sc::RosterEntry> roster(3);
    roster[0].letter = 'G';
    roster[0].name = "Garrus Vakarian";
    roster[0].aliases = {"Garrus", "Vakarian", "the turian"};
    roster[0].powers = {{"OVR", "overload"}, {"DMP", "damping"}, {"SAB", "sabotage"}};
    roster[1].letter = 'W';
    roster[1].name = "Urdnot Wrex";
    roster[1].aliases = {"Wrex", "the krogan", "big guy"};
    roster[1].powers = {{"THR", "throw"}, {"WRP", "warp"}, {"LFT", "lift"}};
    roster[2].letter = 'L';
    roster[2].name = "Liara T'Soni";
    roster[2].aliases = {"Liara", "the asari"};
    roster[2].powers = {{"SNG", "singularity"}, {"STS", "stasis"}};
    Settings st;
    auto const parse = [&](char const* text) { return Parse(text, scene, groups, roster, st); };
    auto const line = [](Parsed const& p, std::size_t i) { return i < p.clauses.size() ? sc::Line(p.clauses[i].action) : std::string("(none)"); };
    // ME2 adds SMGs to the shared vocabulary without reassigning ME1's four weapon codes.
    CHECK(sc::WeaponFromCode("SMG") == 4 && std::string(sc::WeaponCode(4)) == "SMG");
    CHECK(line(parse("Garrus, equip your submachine gun"), 0) == "G|SMG|-|-|-");
    CHECK(line(parse("Garrus, equip your smg"), 0) == "G|SMG|-|-|-");
    // The example: two clauses, the deictic kept with its position, the description picking the bridge group.
    Parsed p = parse("Garrus, equip your sniper and take out those troops on the bridge");
    CHECK(!p.empty && p.clauses.size() == 2 && line(p, 0) == "G|SR|-|-|-" && line(p, 1) == "G|-|-|attack|E1");
    CHECK(p.deictics.size() == 1 && p.deictics[0].index == 1 && p.deictics[0].word == "those" && p.deictics[0].position == 7 && !p.deictics[0].place);
    CHECK(p.confidence > 0.99f && !p.correction && !p.cancel && p.clauses[1].unresolved.empty());
    // Name, power, deictic.
    p = parse("Wrex, throw that one");
    CHECK(p.clauses.size() == 1 && line(p, 0) == "W|-|THR|use|PT1" && p.deictics.size() == 1 && p.deictics[0].word == "that one" && p.confidence > 0.99f);
    // Everyone, follow; a name with "on me"; "the krogan"; "big guy".
    CHECK(line(parse("everyone fall back"), 0) == "ALL|-|-|follow|-");
    CHECK(line(parse("Garrus, on me"), 0) == "G|-|-|follow|-");
    CHECK(line(parse("the krogan, hold position"), 0) == "W|-|-|hold|-");
    CHECK(line(parse("big guy, come here"), 0) == "W|-|-|follow|-");
    // Descriptions: sector, flag, elevation, type, surface; "the left ones" with no verb attacks.
    CHECK(line(parse("the ones on the left"), 0) == "ALL|-|-|attack|E1");
    CHECK(line(parse("attack the nearest"), 0) == "ALL|-|-|attack|E2");
    CHECK(line(parse("Wrex, shoot the destroyer"), 0) == "W|-|-|attack|E2");
    CHECK(line(parse("everybody move up to the catwalk"), 0) == "ALL|-|-|move|E1");
    p = parse("take out the troopers");
    CHECK(line(p, 0) == "ALL|-|-|attack|E3" && p.confidence < 0.8f && p.clauses[0].unresolved.find("2 groups") != std::string::npos);
    CHECK(line(parse("kill the troopers up top"), 0) == "ALL|-|-|attack|E1");
    CHECK(line(parse("the troopers on the right"), 0) == "ALL|-|-|attack|E3");
    // Explicit targets.
    CHECK(line(parse("attack my target"), 0) == "ALL|-|-|attack|AIM");
    CHECK(line(parse("Garrus, overload what I'm looking at"), 0) == "G|-|OVR|use|GAZE");
    CHECK(line(parse("now the others"), 0) == "ALL|-|-|attack|OTHER");
    CHECK(line(parse("Wrex, same target"), 0) == "W|-|-|attack|LAST");
    // A place: move there. "You too, Wrex" and "again": repeat.
    p = parse("Wrex, go over there");
    CHECK(line(p, 0) == "W|-|-|move|PT1" && p.deictics.size() == 1 && p.deictics[0].place && p.deictics[0].word == "over there");
    CHECK(line(parse("Garrus, over there"), 0) == "G|-|-|move|PT1");
    CHECK(line(parse("you too, Wrex"), 0) == "W|-|-|repeat|-");
    CHECK(line(parse("do it again"), 0) == "ALL|-|-|repeat|-");
    // A correction and a cancel.
    p = parse("no, the ones on the right");
    CHECK(p.correction && line(p, 0) == "ALL|-|-|attack|E3");
    p = parse("belay that");
    CHECK(p.cancel && !p.empty && p.clauses.size() == 1 && p.clauses[0].action.order == sc::Order::Cancel);
    // A fuzzy name: Gareth is Garrus (Wrex is nowhere near); a name that isn't along stays unknown.
    p = parse("Gareth, overload");
    CHECK(line(p, 0) == "G|-|OVR|use|-");
    CHECK(p.confidence >= 0.4f && p.confidence < 0.6f);
    CHECK(p.notes.find("'gareth' taken as G") != std::string::npos);
    p = parse("Liara, singularity on the big group");
    CHECK(p.clauses.size() == 1 && p.clauses[0].action.power == "SNG" && p.clauses[0].action.target.kind == sc::Target::Group &&
        p.clauses[0].action.target.index == 1 && p.clauses[0].unresolved.find("who") != std::string::npos && p.confidence < 0.6f);
    // A weapon with an attack: both; a weapon alone: an equip.
    CHECK(line(parse("Garrus, shoot him with your sniper"), 0) == "G|SR|-|attack|PT1");
    CHECK(line(parse("Wrex, switch to the shotgun"), 0) == "W|SG|-|-|-");
    // Unknown words lower the confidence and are listed; nothing at all is empty.
    p = parse("Garrus, do the thing with the flibbertigibbet");
    CHECK(!p.empty && p.confidence < 0.6f && p.clauses[0].unresolved.find("flibbertigibbet") != std::string::npos);
    p = parse("");
    CHECK(p.empty && p.clauses.empty() && p.confidence == 0.0f);
    p = parse("um okay");
    CHECK(p.empty && p.confidence == 0.0f);
    // The carried squadmate: "Garrus, hold, then follow me" keeps Garrus for both; everyone resets it.
    p = parse("Garrus, hold, then follow me");
    CHECK(p.clauses.size() == 2 && line(p, 0) == "G|-|-|hold|-" && line(p, 1) == "G|-|-|follow|-");
    p = parse("Garrus attack those and everyone else fall back");
    CHECK(p.clauses.size() == 2 && line(p, 0) == "G|-|-|attack|PT1" && line(p, 1) == "ALL|-|-|follow|-");
    // Deictic indices count across clauses.
    p = parse("Wrex throw that one and Garrus overload those");
    CHECK(p.deictics.size() == 2 && p.deictics[1].index == 2 && line(p, 1) == "G|-|OVR|use|PT2");
    // Standing modifiers: until, stay, no matter what, then come back; "hold the bridge" holds the group's place.
    p = parse("Garrus, hold the bridge until it's clear, then come back");
    CHECK(p.clauses.size() == 1 && line(p, 0) == "G|-|-|hold|E1" && p.clauses[0].standing.until == StandingHint::Until::Calm &&
        p.clauses[0].standing.comeBack && !p.clauses[0].standing.stay && p.confidence > 0.99f);
    p = parse("Wrex, hold there no matter what");
    CHECK(line(p, 0) == "W|-|-|hold|PT1");
    CHECK(p.clauses[0].standing.noRetreat);
    CHECK(p.deictics.size() == 1 && p.deictics[0].place);
    p = parse("everyone, take out the destroyer until it's dead and stay there");
    CHECK(p.clauses.size() == 1 && line(p, 0) == "ALL|-|-|attack|E2" && p.clauses[0].standing.until == StandingHint::Until::GroupGone &&
        p.clauses[0].standing.stay);
    p = parse("Garrus, move up to the catwalk and stay there until I say so");
    CHECK(p.clauses.size() == 1 && line(p, 0) == "G|-|-|move|E1" && p.clauses[0].standing.stay &&
        p.clauses[0].standing.until == StandingHint::Until::Relieved);
    p = parse("stay there");
    CHECK(line(p, 0) == "ALL|-|-|hold|-" && p.clauses[0].standing.stay);
    p = parse("Garrus, hold here, then regroup");
    CHECK(p.clauses.size() == 1 && line(p, 0) == "G|-|-|hold|-" && p.clauses[0].standing.comeBack);
    // Vocatives split clauses; "target" attacks; "support X" takes X as the one to support, not the actor.
    sc::Scene two = scene;
    two.party[2].present = true;  // Liara along
    sc::Member ashley;
    ashley.letter = 'A';
    ashley.present = true;
    ashley.carried = (1u << 3) | (1u << 2);
    two.party.push_back(ashley);
    std::vector<sc::RosterEntry> four = roster;
    four.emplace_back();
    four.back().letter = 'A';
    four.back().name = "Ashley Williams";
    four.back().aliases = {"Ashley", "Ash", "Williams", "Chief"};
    std::vector<sc::Group> five = groups;
    five.push_back(group(4, "krogan warlord", 1, sc::Sector::Ahead, sc::Band::Mid, sc::Elevation::Level, "", 15.0f));
    p = Parse("liara, target that krogan, ashley, switch to your sniper and support liara", two, five, four, st);
    CHECK(p.clauses.size() == 3);
    CHECK(line(p, 0) == "L|-|-|attack|E4" && line(p, 1) == "A|SR|-|-|-" && line(p, 2) == "A|-|-|attack|-" && p.clauses[2].supportOf == 'L');
    CHECK(p.confidence > 0.99f && p.deictics.size() == 1 && p.deictics[0].word == "that");
    p = Parse("ashley, cover liara", two, five, four, st);
    CHECK(p.clauses.size() == 1 && p.clauses[0].action.who.letter == 'A' && p.clauses[0].supportOf == 'L');
    p = Parse("back up wrex", two, five, four, st);
    CHECK(p.clauses.size() == 1 && line(p, 0) == "ALL|-|-|attack|-" && p.clauses[0].supportOf == 'W');
    p = Parse("garrus, support", two, five, four, st);
    CHECK(p.clauses.size() == 1 && p.clauses[0].supportOf == 0 && p.confidence < 0.6f);
    p = Parse("wrex, target those, garrus, hold here", two, five, four, st);
    CHECK(p.clauses.size() == 2 && line(p, 0) == "W|-|-|attack|PT1" && line(p, 1) == "G|-|-|hold|-");
    // The known aliases (the game names them "ASHLEY"): surnames, short forms and ranks are the squadmate; a word of
    // under four letters is a name only when said exactly ("as" is not Ash).
    std::vector<sc::RosterEntry> known = four;
    for (sc::RosterEntry& e : known) e.aliases = sc::KnownAliases(e.letter == 'A' ? "ASHLEY" : e.letter == 'G' ? "GARRUS" : e.letter == 'W' ? "Wrex" : "liara");
    CHECK(known[0].aliases.size() == 2 && known[0].aliases[1] == "Vakarian" && sc::KnownAliases("SQUADMATE").empty());
    p = Parse("t'soni, hold here", two, five, known, st);  // the present two are Liara and Ashley
    CHECK(p.clauses.size() == 1 && line(p, 0) == "L|-|-|hold|-" && p.confidence > 0.99f);
    p = Parse("chief, hold here", two, five, known, st);
    CHECK(p.clauses.size() == 1 && line(p, 0) == "A|-|-|hold|-");
    p = Parse("williams and tsoni, take those out", two, five, known, st);
    CHECK(p.clauses.size() == 1 && line(p, 0) == "ALL|-|-|attack|PT1");
    p = Parse("as soon as you can, liara, hold here", two, five, known, st);
    CHECK(p.clauses.size() == 1 && line(p, 0) == "L|-|-|hold|-");
    // A weapon and an enemy of the same word: "your sniper" is the gun, "that sniper" the geth (2026-11-09, the user's chains).
    std::vector<sc::Group> withSniper = groups;
    withSniper.push_back(group(5, "geth sniper", 1, sc::Sector::Left, sc::Band::Far, sc::Elevation::Above, "bridge", 35.0f));
    p = Parse("garrus, equip your sniper, and take out that sniper on the bridge", scene, withSniper, roster, st);
    CHECK(p.clauses.size() == 2 && line(p, 0) == "G|SR|-|-|-" && line(p, 1) == "G|-|-|attack|E5");
    p = Parse("garrus, take out that sniper with your sniper", scene, withSniper, roster, st);
    CHECK(p.clauses.size() == 1 && line(p, 0) == "G|SR|-|attack|E5");
    p = Parse("garrus, use your sniper on the troopers on the bridge", scene, withSniper, roster, st);
    CHECK(p.clauses.size() == 1 && line(p, 0) == "G|SR|-|attack|E1");
    p = Parse("wrex, shotgun, rush the sniper", scene, withSniper, roster, st);
    CHECK(p.clauses.size() == 1 && line(p, 0) == "W|SG|-|attack|E5");
    // The recognizer's own spelling of the owner's orders (2026-11-09): past tenses, "-ing", a filler at the start. Each was
    // an unresolved word that pulled the line under the 0.6 bar and sent it to the model.
    p = parse("yeah wrex rushed them");  // ("Rex" is an alias the game roster adds; this test roster has none)
    CHECK(p.clauses.size() == 1 && line(p, 0) == "W|-|-|attack|PT1" && p.clauses[0].confidence >= 0.6f);
    p = parse("you garrus switched to your sniper rifle");
    CHECK(p.clauses.size() == 1 && line(p, 0) == "G|SR|-|-|-" && p.clauses[0].confidence >= 0.95f);
    p = parse("you wrex moved to that position");
    CHECK(p.clauses.size() == 1 && line(p, 0) == "W|-|-|move|PT1" && p.clauses[0].confidence >= 0.6f);
    p = parse("mm garrus, move up");
    CHECK(p.clauses.size() == 1 && line(p, 0) == "G|-|-|move|AHEAD" && p.clauses[0].confidence >= 0.95f);
    p = parse("garrus, took them out");
    CHECK(p.clauses.size() == 1 && line(p, 0) == "G|-|-|attack|PT1");
    p = parse("wrex, go left");  // a direction is never a stem
    CHECK(p.clauses.size() == 1 && line(p, 0).rfind("W|-|-|move|", 0) == 0 && line(p, 0) != "W|-|-|move|PT1");
}
void TestSquadStanding() {
    using namespace mevr::vr::squad_standing;
    using mevr::vr::squad_context::Vec3;
    Settings s;
    auto const seen = [](double dt, Vec3 position, int nearPoint = 0, int nearMember = 0, bool combat = false, float health = 1.0f, bool alive = true,
                          bool groupAlive = true) {
        Observation o;
        o.dt = dt;
        o.alive = alive;
        o.health = health;
        o.position = position;
        o.hostilesNearPoint = nearPoint;
        o.hostilesNearMember = nearMember;
        o.groupAlive = groupAlive;
        o.combat = combat;
        return o;
    };
    Vec3 const bridge{30.0f, -20.0f, 4.0f};
    // "Hold the bridge": the first tick orders the move; standing there, nothing; drifting away past 4 m, a move again, but
    // not within reassertS of the last one.
    Standing hold;
    hold.intent = {'G', Kind::HoldAt, bridge, 0, Until::Calm};
    Issue is = hold.Advance(seen(0.1, {0.0f, 0.0f, 0.0f}, 2, 0, true), s);
    CHECK(is.kind == Issue::MoveTo && is.point.x == bridge.x && std::string(is.why) == "the order" && hold.phase == Phase::Active);
    is = hold.Advance(seen(0.1, {29.0f, -20.0f, 4.0f}, 2, 0, true), s);
    CHECK(is.kind == Issue::None);
    is = hold.Advance(seen(0.1, {20.0f, -20.0f, 4.0f}, 2, 0, true), s);
    CHECK(is.kind == Issue::None);  // drifted, but reassertS hasn't passed
    int moves = 0;
    for (int i = 0; i < 40; ++i) {
        is = hold.Advance(seen(0.1, {20.0f, -20.0f, 4.0f}, 2, 0, true), s);
        if (is.kind == Issue::MoveTo) {
            ++moves;
            CHECK(std::string(is.why) == "drifted");
        }
    }
    CHECK(moves == 1);  // once in reassertS
    // The fighting stops: no hostiles near the point and no combat for calmS, then they come back (Follow) and it's done.
    for (int i = 0; i < 120 && !hold.Done(); ++i) {
        is = hold.Advance(seen(0.1, {30.0f, -20.0f, 4.0f}, 0, 0, false), s);
    }
    CHECK(hold.Done() && is.kind == Issue::Follow && std::string(is.why) == "the fighting stopped");
    CHECK(hold.Advance(seen(0.1, bridge), s).kind == Issue::None);  // done is done
    // Combat elsewhere keeps the hold: calm needs both no hostiles near the point and no combat.
    Standing hold2;
    hold2.intent = {'W', Kind::HoldAt, bridge, 0, Until::Calm};
    hold2.Advance(seen(0.1, bridge, 1), s);
    for (int i = 0; i < 200; ++i) {
        is = hold2.Advance(seen(0.1, bridge, 0, 0, true), s);
    }
    CHECK(!hold2.Done() && hold2.phase == Phase::Active);
    // "Stay there": ends on calm without a follow.
    Standing stay;
    stay.intent = {'W', Kind::HoldAt, bridge, 0, Until::Calm};
    stay.intent.returnAfter = false;
    stay.Advance(seen(0.1, bridge, 1), s);
    for (int i = 0; i < 100 && !stay.Done(); ++i) {
        is = stay.Advance(seen(0.1, bridge, 0, 0, false), s);
    }
    CHECK(stay.Done() && is.kind == Issue::None && std::string(is.why) == "the fighting stopped");
    // A quiet spot held with nobody ever near: ends as "quiet".
    Standing quiet;
    quiet.intent = {'G', Kind::HoldAt, bridge, 0, Until::Calm};
    for (int i = 0; i < 100 && !quiet.Done(); ++i) {
        is = quiet.Advance(seen(0.1, bridge), s);
    }
    CHECK(quiet.Done() && std::string(is.why) == "quiet" && is.kind == Issue::Follow);
    // Overwhelmed: three hostiles at the squadmate: a follow, done. Hurt: the same.
    Standing ow;
    ow.intent = {'G', Kind::HoldAt, bridge, 0, Until::Calm};
    ow.Advance(seen(0.1, bridge, 3, 0, true), s);
    is = ow.Advance(seen(0.1, bridge, 3, 3, true), s);
    // A retreat: to a point back toward Shepard (no cover offered here), held there until it's calm; a second one only after the cooldown.
    CHECK(!ow.Done() && is.kind == Issue::Retreat && std::string(is.why) == "overwhelmed" && ow.intent.kind == Kind::HoldAt && ow.retreats == 1);
    CHECK(!is.cover && is.point.x < bridge.x && std::abs(is.point.x - ow.intent.point.x) < 0.01f);
    is = ow.Advance(seen(0.1, bridge, 3, 3, true), s);
    CHECK(is.kind != Issue::Retreat && ow.retreats == 1 && !ow.Done());
    for (int i = 0; i < 120 && !ow.Done(); ++i) {
        is = ow.Advance(seen(0.1, ow.intent.point, 0, 0, false), s);
    }
    CHECK(ow.Done() && is.kind == Issue::Follow && std::string(is.why) == "the fighting stopped");
    // With cover offered, the slot behind them is the point. Without retreatToCover, the old follow and done.
    Standing toCover;
    toCover.intent = {'G', Kind::HoldAt, bridge, 0, Until::Calm};
    toCover.Advance(seen(0.1, bridge, 3, 0, true), s);
    Observation o = seen(0.1, bridge, 3, 3, true);
    o.shepard = {0.0f, 0.0f, 0.0f};
    o.threats = {{40.0f, -20.0f, 4.0f}};
    o.cover = {{24.0f, -16.0f, 4.0f}};
    is = toCover.Advance(o, s);
    CHECK(is.kind == Issue::Retreat && is.cover && is.point.x == 24.0f && toCover.intent.point.x == 24.0f);
    Settings noCover = s;
    noCover.retreatToCover = false;
    Standing follow;
    follow.intent = {'G', Kind::HoldAt, bridge, 0, Until::Calm};
    follow.Advance(seen(0.1, bridge, 3, 0, true), noCover);
    is = follow.Advance(seen(0.1, bridge, 3, 3, true), noCover);
    CHECK(follow.Done() && is.kind == Issue::Follow && std::string(is.why) == "overwhelmed");
    Standing hurt;
    hurt.intent = {'G', Kind::HoldAt, bridge, 0, Until::Calm};
    hurt.Advance(seen(0.1, bridge, 3, 0, true), s);
    is = hurt.Advance(seen(0.1, bridge, 3, 1, true, 0.2f), s);
    CHECK(!hurt.Done() && is.kind == Issue::Retreat && std::string(is.why) == "hurt");
    // "No matter what": no retreat; they hold while hurt and overwhelmed.
    Standing brave;
    brave.intent = {'W', Kind::HoldAt, bridge, 0, Until::Calm};
    brave.intent.mayRetreat = false;
    brave.Advance(seen(0.1, bridge, 3, 0, true), s);
    is = brave.Advance(seen(0.1, bridge, 3, 5, true, 0.1f), s);
    CHECK(!brave.Done() && is.kind == Issue::None);
    // Down: done, nothing issued.
    is = brave.Advance(seen(0.1, bridge, 3, 5, true, 0.0f, false), s);
    CHECK(brave.Done() && is.kind == Issue::None && std::string(is.why) == "down");
    // Attack a group: ordered at once, again every reassertS while it lives, over when it's gone (no follow by default
    // here: the caller decides; returnAfter true gives one).
    Standing attack;
    attack.intent = {'G', Kind::AttackGroup, {}, 3, Until::GroupGone};
    attack.intent.returnAfter = false;
    is = attack.Advance(seen(0.1, {0.0f, 0.0f, 0.0f}, 0, 0, true), s);
    CHECK(is.kind == Issue::Attack && is.group == 3 && std::string(is.why) == "the order");
    int reissued = 0;
    for (int i = 0; i < 100; ++i) {
        is = attack.Advance(seen(0.1, {0.0f, 0.0f, 0.0f}, 0, 0, true), s);
        reissued += is.kind == Issue::Attack ? 1 : 0;
    }
    CHECK(reissued == 2 && !attack.Done());  // at 4 s and 8 s
    is = attack.Advance(seen(0.1, {0.0f, 0.0f, 0.0f}, 0, 0, true, 1.0f, true, false), s);
    CHECK(attack.Done() && is.kind == Issue::None && std::string(is.why) == "the group is gone");
    // For a while: time's up after untilS. Relieved: never by itself, but stale after maxAgeS.
    Standing timed;
    timed.intent = {'G', Kind::HoldAt, bridge, 0, Until::Seconds, 5.0f};
    timed.Advance(seen(0.1, bridge, 1, 0, true), s);
    for (int i = 0; i < 100 && !timed.Done(); ++i) {
        is = timed.Advance(seen(0.1, bridge, 1, 0, true), s);
    }
    CHECK(timed.Done() && is.kind == Issue::Follow && std::string(is.why) == "time's up");
    Standing relieved;
    relieved.intent = {'G', Kind::HoldAt, bridge, 0, Until::Relieved};
    relieved.Advance(seen(0.1, bridge), s);
    for (int i = 0; i < 1000 && !relieved.Done(); ++i) {
        is = relieved.Advance(seen(0.1, bridge), s);
    }
    CHECK(!relieved.Done());
    for (int i = 0; i < 1000 && !relieved.Done(); ++i) {
        is = relieved.Advance(seen(0.1, bridge), s);
    }
    CHECK(relieved.Done() && std::string(is.why) == "stale");
    CHECK(std::string(Name(Kind::HoldAt)) == "hold" && std::string(Name(Until::Calm)) == "until it's calm" && std::string(Name(Phase::Done)) == "done");
}
void TestSquadRetreat() {
    using namespace mevr::vr::squad_retreat;
    using mevr::vr::squad_context::Vec3;
    Settings s;
    Vec3 const shepard{0.0f, 0.0f, 0.0f};
    Vec3 const member{10.0f, 0.0f, 0.0f};
    std::vector<Vec3> const threats = {{20.0f, 0.0f, 0.0f}};
    // No cover: the ideal point, 7.5 m back (stopped 2.5 m short of Shepard), on the squadmate's level.
    Choice c = Pick(member, shepard, threats, {}, s);
    CHECK(!c.cover && std::abs(c.point.x - 2.5f) < 0.01f && std::abs(c.point.y) < 0.01f && c.point.z == 0.0f);
    // Cover near the ideal point and farther from the threat than the squadmate: taken; cover toward the threat: not.
    std::vector<Vec3> cover = {{12.0f, 0.0f, 0.0f}, {4.0f, 1.5f, 0.0f}, {3.0f, -6.0f, 0.0f}};
    c = Pick(member, shepard, threats, cover, s);
    CHECK(c.cover && c.coverIndex == 1 && c.point.x == 4.0f);
    // Cover too close to Shepard is skipped; cover farther than coverSearchM from the ideal is skipped.
    cover = {{1.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}};
    c = Pick(member, shepard, threats, cover, s);
    CHECK(!c.cover && std::abs(c.point.x - 2.5f) < 0.01f);
    // No threats: toward Shepard.
    c = Pick({0.0f, 10.0f, 0.0f}, shepard, {}, {}, s);
    CHECK(!c.cover && std::abs(c.point.y - 2.5f) < 0.01f && std::abs(c.point.x) < 0.01f);
    // The threat beyond Shepard: the pulls cancel sideways to nothing, so toward Shepard; full retreatM when Shepard is far.
    c = Pick({30.0f, 0.0f, 0.0f}, shepard, {{40.0f, 0.0f, 0.0f}}, {}, s);
    CHECK(std::abs(c.point.x - 22.0f) < 0.01f);
    // On Shepard's spot with a threat: straight away from it.
    c = Pick(shepard, shepard, {{5.0f, 0.0f, 0.0f}}, {}, s);
    CHECK(std::abs(c.point.x + 8.0f) < 0.01f);
    // A threat behind (between the squadmate and Shepard): the pulls cancel; falls back toward Shepard.
    c = Pick(member, shepard, {{5.0f, 0.0f, 0.0f}}, {}, s);
    CHECK(c.point.x < member.x);
}
void TestGameMenuRequest() {
    using namespace mevr::vr::game_menu;
    // The values cross the host/mod boundary: unknown ones are None.
    CHECK(FromValue(0) == Action::None && FromValue(1) == Action::PauseMenu && FromValue(2) == Action::Holster);
    CHECK(FromValue(10) == Action::None && FromValue(0xFFFFFFFFu) == Action::None);  // 9 is Leave (research/28 "Leave")
    // The omni-tool's rail (research/57): the five screens by their game functions, and closing them.
    CHECK(FromValue(3) == Action::Equipment && FromValue(7) == Action::Map && FromValue(8) == Action::CloseScreens);
    CHECK(IsScreen(Action::Squad) && IsScreen(Action::Codex) && !IsScreen(Action::PauseMenu) && !IsScreen(Action::CloseScreens));
    CHECK(std::string(ShowFunction(Action::Equipment)) == "ShowEquipmentGui" && std::string(ShowFunction(Action::Journal)) == "ShowJournalGui");
    CHECK(ShowFunction(Action::Holster) == nullptr && ShowFunction(Action::None) == nullptr);
    // The slot: taken once; a newer request replaces one not yet taken; Polled once the mod has asked.
    Slot slot;
    CHECK(!slot.Polled());
    CHECK(slot.Put(Action::PauseMenu) == Action::None);
    CHECK(slot.Put(Action::Holster) == Action::PauseMenu);
    CHECK(slot.Take() == Action::Holster);
    CHECK(slot.Polled());
    CHECK(slot.Take() == Action::None);
    CHECK(slot.Put(Action::Equipment, Origin::OmniRail) == Action::None);
    std::uint32_t const rail = slot.TakeValue();
    CHECK(DecodeAction(rail) == Action::Equipment && DecodeOrigin(rail) == Origin::OmniRail);
    CHECK(slot.TakeValue() == 0);
    CHECK(DecodeAction(0xFFFFFFFFu) == Action::None && DecodeOrigin(0xFFFFFFFFu) == Origin::Menu);
    CHECK(DecodeOrigin(Encode(Action::PauseMenu, Origin::OmniRail)) == Origin::OmniRail);
    CHECK(DecodeOrigin(Encode(Action::PauseMenu, Origin::Menu)) == Origin::Menu);  // Computer shares the action
    Schedule railSchedule;
    Take(railSchedule, DecodeAction(rail), DecodeOrigin(rail));
    CHECK(Advance(railSchedule, false, true).run == Action::None);
    CHECK(Advance(railSchedule, false, false).run == Action::None);
    Step const railStep = Advance(railSchedule, false, false);
    CHECK(railStep.run == Action::Equipment && railStep.origin == Origin::OmniRail);
    Take(railSchedule, Action::Journal, Origin::OmniRail);
    Take(railSchedule, Action::PauseMenu);  // a replacing main-menu request does not inherit rail origin
    CHECK(railSchedule.origin == Origin::Menu);
    // Nothing taken: nothing runs.
    Schedule s;
    Step st = Advance(s, false, false);
    CHECK(st.run == Action::None && st.dropped == Action::None);
    Take(s, Action::None);
    CHECK(s.action == Action::None);
    // Taken while the game is still paused by the menu: waits for kSettleTicks ticks unpaused in a row.
    Take(s, Action::PauseMenu);
    st = Advance(s, false, true);
    CHECK(st.run == Action::None && st.dropped == Action::None);
    for (int i = 0; i < kSettleTicks - 1; ++i) {
        st = Advance(s, false, false);
        CHECK(st.run == Action::None);
    }
    st = Advance(s, false, false);
    CHECK(st.run == Action::PauseMenu && st.dropped == Action::None);
    CHECK(s.action == Action::None);
    CHECK(Advance(s, false, false).run == Action::None);  // once only
    // A pause in between starts the count again.
    Take(s, Action::Holster);
    st = Advance(s, false, false);
    CHECK(st.run == Action::None);  // kSettleTicks is 2
    st = Advance(s, false, true);
    CHECK(st.run == Action::None);
    int ticks = 0;
    do {
        st = Advance(s, false, false);
        ++ticks;
    } while (st.run == Action::None && ticks < 100);
    CHECK(st.run == Action::Holster && ticks == kSettleTicks);
    // Our menu opening again calls it off.
    Take(s, Action::PauseMenu);
    st = Advance(s, true, true);
    CHECK(st.run == Action::None && st.dropped == Action::PauseMenu && st.reopened);
    CHECK(s.action == Action::None);
    // Paused for good (another pause holds): dropped after kGiveUpTicks, not reopened.
    Take(s, Action::Holster);
    for (int i = 0; i < kGiveUpTicks - 1; ++i) {
        st = Advance(s, false, true);
        CHECK(st.run == Action::None && st.dropped == Action::None);
    }
    st = Advance(s, false, true);
    CHECK(st.dropped == Action::Holster && !st.reopened && st.run == Action::None);
    // A new request replaces a waiting one.
    Take(s, Action::Holster);
    Advance(s, false, true);
    Take(s, Action::PauseMenu);
    for (int i = 0; i < kSettleTicks - 1; ++i) {
        Advance(s, false, false);
    }
    CHECK(Advance(s, false, false).run == Action::PauseMenu);
}

void TestCloseLatch() {
    using namespace mevr::game::gamepad;
    CloseLatch latch;
    // Never held: nothing is kept.
    XINPUT_GAMEPAD pad{};
    pad.wButtons = XINPUT_GAMEPAD_A;
    pad.bRightTrigger = 255;
    CHECK(!ApplyCloseLatch(latch, pad) && pad.wButtons == XINPUT_GAMEPAD_A && pad.bRightTrigger == 255);
    // The menu had the pad; it closes with A and the right trigger down: both kept, B (not down then) isn't later.
    HoldCloseLatch(latch);
    pad = {};
    pad.wButtons = XINPUT_GAMEPAD_A;
    pad.bRightTrigger = 200;
    pad.sThumbLX = 1234;
    CHECK(ApplyCloseLatch(latch, pad) && pad.wButtons == 0 && pad.bRightTrigger == 0 && pad.sThumbLX == 1234);
    pad.wButtons = XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B;
    pad.bRightTrigger = 200;
    CHECK(ApplyCloseLatch(latch, pad) && pad.wButtons == XINPUT_GAMEPAD_B && pad.bRightTrigger == 0);
    // A let go: free; pressed again it reaches the game. The trigger still kept until it drops below the threshold.
    pad.wButtons = 0;
    pad.bRightTrigger = 40;
    CHECK(ApplyCloseLatch(latch, pad) && pad.bRightTrigger == 0);
    pad.bRightTrigger = 10;
    CHECK(!ApplyCloseLatch(latch, pad) && pad.bRightTrigger == 10);
    pad.wButtons = XINPUT_GAMEPAD_A;
    pad.bRightTrigger = 255;
    CHECK(!ApplyCloseLatch(latch, pad) && pad.wButtons == XINPUT_GAMEPAD_A && pad.bRightTrigger == 255);
}

void TestClickGate() {
    using namespace mevr::game::gamepad;
    using Phase = ClickGate::Phase;
    ClickGate g;
    std::uint64_t t = 5000;
    auto const step = [&](bool click, bool other, std::uint64_t advance) {
        t += advance;
        return GateClick(g, click, other, t);
    };
    // Held alone: L3 from 100 ms on, until let go.
    CHECK(!step(true, false, 0) && g.phase == Phase::Pending);
    CHECK(!step(true, false, 60));
    CHECK(step(true, false, 50) && g.phase == Phase::Pass);
    CHECK(step(true, false, 300));
    CHECK(!step(false, false, 10) && g.phase == Phase::Idle);
    // A quick click alone: a short L3 right after it's let go.
    CHECK(!step(true, false, 100));
    CHECK(step(false, false, 40) && g.phase == Phase::Pulse);
    CHECK(step(false, false, 50));
    CHECK(!step(false, false, 40) && g.phase == Phase::Idle);
    // The right click joining within 100 ms: never L3.
    CHECK(!step(true, false, 100));
    CHECK(!step(true, true, 40) && g.phase == Phase::Blocked);
    CHECK(!step(true, false, 200));  // the right click let go first: L3 doesn't come back
    CHECK(!step(false, false, 10));
    // The right click joining late: L3 lets go and stays off.
    CHECK(!step(true, false, 100));
    CHECK(step(true, false, 150));
    CHECK(!step(true, true, 50) && g.phase == Phase::Blocked);
    CHECK(!step(true, false, 50));
    CHECK(!step(false, false, 10));
    // Pressed while the right click is held: never L3.
    CHECK(!step(true, true, 100) && g.phase == Phase::Blocked);
    CHECK(!step(false, false, 10));
    // No clock: it passes as is.
    g = {};
    CHECK(GateClick(g, true, false, 0));
    CHECK(!GateClick(g, false, false, 0));

    // Through the pad: L3 shows up 100 ms after the press; in a both-sticks chord it never does.
    mevr::vr::controllers::State state;
    Latches latches;
    state.timeMs = 9000;
    state.left.stickClick = true;
    auto pad = FromControllers(state, latches);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) == 0);
    state.timeMs += 110;
    pad = FromControllers(state, latches);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) != 0);
    state.left.stickClick = false;
    state.timeMs += 10;
    pad = FromControllers(state, latches);
    state.timeMs += 1000;
    state.left.stickClick = true;
    pad = FromControllers(state, latches);
    state.right.stickClick = true;
    state.timeMs += 30;
    pad = FromControllers(state, latches);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) == 0);
    state.timeMs += 300;
    pad = FromControllers(state, latches);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) == 0);
    // LE1 (no gateRightClick): R3 reaches the game at once, in the chord too (Halcyon's double-click recenter reads it).
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0);
}

// ME2's pad path (Options::gateRightClick, the owner 2026-11-14: "always prioritize the L3 + R3 stick click"): the both-sticks
// hold opens our menu before the game or the mod sees either click, whichever goes down first; each click alone still works.
void TestStickChordFirst() {
    using namespace mevr::game::gamepad;
    Options options;
    options.gateRightClick = true;
    mevr::vr::controllers::State state;
    state.active = true;
    Latches latches;
    StickChord chord;
    state.timeMs = 20000;
    bool sawL3 = false, sawR3 = false;
    int holds = 0, taps = 0;
    auto const step = [&](bool l, bool r, std::uint64_t advance) {
        state.timeMs += advance;
        state.left.stickClick = l;
        state.right.stickClick = r;
        XINPUT_GAMEPAD const pad = FromControllers(state, latches, options);
        sawL3 = sawL3 || (pad.wButtons & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
        sawR3 = sawR3 || (pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;
        StickChordStep const s = UpdateStickChord(chord, l, r, state.timeMs);
        holds += s.hold ? 1 : 0;
        taps += s.tap ? 1 : 0;
        return pad;
    };
    auto const reset = [&] {
        sawL3 = sawR3 = false;
        holds = taps = 0;
    };
    // R3 first, L3 40 ms later, both held 0.5 s: the menu once, neither click reaches the game.
    step(false, true, 0);
    step(true, true, 40);
    for (int i = 0; i < 10; ++i) step(true, true, 50);
    step(false, false, 20);
    for (int i = 0; i < 10; ++i) step(false, false, 20);
    CHECK(holds == 1 && taps == 0 && !sawL3 && !sawR3);
    // L3 first, R3 80 ms later: the same.
    reset();
    state.timeMs += 1000;
    step(true, false, 0);
    step(true, true, 80);
    for (int i = 0; i < 10; ++i) step(true, true, 50);
    step(true, false, 20);   // R3 let go first: L3 doesn't come back
    step(true, false, 200);
    step(false, false, 20);
    for (int i = 0; i < 10; ++i) step(false, false, 20);
    CHECK(holds == 1 && !sawL3 && !sawR3);
    // A quick tap of both (a snapshot): neither click reaches the game.
    reset();
    state.timeMs += 1000;
    step(true, false, 0);
    step(true, true, 30);
    step(true, true, 100);
    step(false, false, 60);
    for (int i = 0; i < 10; ++i) step(false, false, 20);
    CHECK(taps == 1 && holds == 0 && !sawL3 && !sawR3);
    // R3 alone: held, it reaches the game 100 ms after the press; tapped, as a short press right after it's let go.
    reset();
    state.timeMs += 1000;
    XINPUT_GAMEPAD pad = step(false, true, 0);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) == 0);
    pad = step(false, true, 60);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) == 0);
    pad = step(false, true, 50);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0);
    pad = step(false, false, 20);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) == 0);
    state.timeMs += 1000;
    step(false, true, 0);
    pad = step(false, false, 40);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0);
    pad = step(false, false, 100);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) == 0);
    CHECK(holds == 0 && taps == 0 && !sawL3);
    // R3 held alone past the join window, then L3: R3 lets go and stays off; L3 never shows; the chord still opens the menu.
    reset();
    state.timeMs += 1000;
    step(false, true, 0);
    pad = step(false, true, 150);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0);
    sawR3 = false;
    for (int i = 0; i < 10; ++i) step(true, true, 50);
    step(false, false, 20);
    CHECK(holds == 1 && !sawL3 && !sawR3);
}

void TestLeftGripReport() {
    using namespace mevr::game::gamepad;
    // The left grip's report: squeezes away from the gun count; one on the foregrip doesn't.
    Latches grip;
    mevr::vr::controllers::State hands;
    hands.active = true;
    Options away;
    away.support = {0.5f, 0.12f, 0.22f};  // the hand half a metre from the foregrip
    hands.left.squeeze = 1.0f;
    FromControllers(hands, grip, away);
    CHECK(LeftGripReport(grip) == ((1u << 1) | 1u));
    FromControllers(hands, grip, away);
    CHECK(LeftGripReport(grip) == ((1u << 1) | 1u));  // the same squeeze
    hands.left.squeeze = 0.0f;
    FromControllers(hands, grip, away);
    CHECK(LeftGripReport(grip) == (1u << 1));
    Options onGun;
    onGun.support = {0.05f, 0.12f, 0.22f};
    hands.left.squeeze = 1.0f;
    FromControllers(hands, grip, onGun);
    CHECK(LeftGripReport(grip) == (1u << 1) && grip.left == LeftGrip::Support);
    hands.left.squeeze = 0.0f;
    FromControllers(hands, grip, onGun);
    // Not counted while Halcyon's menu is open (countKept off).
    Options inMenu = away;
    inMenu.countKept = false;
    hands.left.squeeze = 1.0f;
    FromControllers(hands, grip, inMenu);
    CHECK((LeftGripReport(grip) >> 1) == 1u);
}

void TestNativeWheelGeometry() {
    namespace wheel = mevr::vr::squad_menu::wheel;
    using wheel::Entry;
    // Every entry's centre angle reads back as that entry (the HUD movie's own tables).
    int seen = 0;
    for (int member = 0; member < wheel::kMembers; ++member) {
        for (int slot = 1; slot <= wheel::kSlots; ++slot) {
            int const angle = wheel::StickAngleOf({member, slot});
            CHECK(angle >= 0 && angle < 360);
            CHECK((wheel::EntryAtStickAngle(angle) == Entry{member, slot}));
            ++seen;
        }
    }
    CHECK(seen == 12);
    // The movie's arrow angle is 361 - nAngle: its boundaries, checked from both sides.
    auto const at = [](int arrow) { return wheel::EntryAtStickAngle(361 - arrow); };
    CHECK((at(1) == Entry{2, 1}));    // member 2's slot 1 wraps through the arrow's 0
    CHECK((at(11) == Entry{2, 1}));
    CHECK((at(12) == Entry{0, 4}));
    CHECK((at(168) == Entry{0, 1}));
    CHECK((at(169) == Entry{1, 4}));
    CHECK((at(269) == Entry{1, 1}));
    CHECK((at(270) == Entry{2, 4}));
    CHECK((at(346) == Entry{2, 2}));
    CHECK((at(347) == Entry{2, 1}));
    CHECK((at(360) == Entry{2, 1}));
    CHECK(wheel::EntryAtStickAngle(0) == wheel::EntryAtStickAngle(1));  // clamped like the movie
    CHECK(!wheel::EntryAtStickAngle(-1).Valid());                      // no wheel
    CHECK(wheel::StickAngleOf({}) == -1 && wheel::StickAngleOf({3, 1}) == -1 && wheel::StickAngleOf({0, 5}) == -1);
    // Slots <-> weapon types, as BioSFHandler_HUD.HandleEvent 11 converts them.
    CHECK(wheel::WeaponOfSlot(1) == 3 && wheel::WeaponOfSlot(2) == 0 && wheel::WeaponOfSlot(3) == 2 && wheel::WeaponOfSlot(4) == 1);
    for (int weapon = 0; weapon < 4; ++weapon) {
        CHECK(wheel::WeaponOfSlot(wheel::SlotOfWeapon(weapon)) == weapon);
    }
    CHECK(wheel::WeaponOfSlot(0) == -1 && wheel::SlotOfWeapon(4) == 0);
}

void TestNativeWheelMachine() {
    namespace wheel = mevr::vr::squad_menu::wheel;
    using wheel::Phase;
    wheel::Machine m;
    wheel::Input in;
    in.dt = 0.02f;
    in.usable = true;
    in.onFoot = true;
    // Pointing: the enter goes out with the pull; the wheel opens when the game's mode says so.
    in.triggerDown = true;
    in.newPull = true;
    in.pointed = true;
    wheel::Step s = m.Update(in);
    CHECK(s.enter && s.openedPointing && m.CurrentPhase() == Phase::Opening && m.Holding());
    in.newPull = false;
    s = m.Update(in);
    CHECK(!s.enter && !s.opened && m.CurrentPhase() == Phase::Opening);
    in.onFoot = false;
    in.wheelActive = true;
    s = m.Update(in);
    CHECK(s.opened && m.CurrentPhase() == Phase::Open);
    // Let go with a carried entry highlighted: A for a moment, then the exit once it's queued.
    in.highlightValid = true;
    in.highlightCarried = true;
    in.triggerDown = false;
    s = m.Update(in);
    CHECK(s.holdA && s.confirmed && !s.exit && m.CurrentPhase() == Phase::Confirming);
    s = m.Update(in);
    CHECK(s.holdA);  // 0.02 s < 0.08 s
    in.dt = 0.1f;
    s = m.Update(in);
    CHECK(!s.holdA && !s.exit);  // A let go; the queue hasn't taken it yet
    in.choiceRecorded = true;
    s = m.Update(in);
    CHECK(s.exit && m.CurrentPhase() == Phase::Closing);
    in.wheelActive = false;
    in.onFoot = true;
    s = m.Update(in);
    CHECK(s.closed && m.CurrentPhase() == Phase::Idle && !m.Holding());

    // At nobody: it opens at once too (no hold), without a preselect.
    m.Reset();
    in = {};
    in.dt = 0.1f;
    in.usable = true;
    in.onFoot = true;
    in.triggerDown = true;
    in.newPull = true;
    s = m.Update(in);
    CHECK(s.enter && !s.openedPointing && m.CurrentPhase() == Phase::Opening);
    // A trigger held from before (no new pull): nothing.
    m.Reset();
    in.newPull = false;
    s = m.Update(in);
    CHECK(!s.enter && m.CurrentPhase() == Phase::Idle);
    // Not on foot (the Mako, a conversation): no wheel.
    in.newPull = true;
    in.onFoot = false;
    s = m.Update(in);
    CHECK(!s.enter && m.CurrentPhase() == Phase::Idle);
    // Not usable (both hands on the gun, no world view): no wheel.
    in.onFoot = true;
    in.usable = false;
    s = m.Update(in);
    CHECK(!s.enter && m.CurrentPhase() == Phase::Idle);

    // The game never enters the wheel (combat disabled in a hub): given up after the timeout.
    m.Reset();
    in = {};
    in.dt = 0.1f;
    in.usable = true;
    in.onFoot = true;
    in.triggerDown = true;
    in.newPull = true;
    in.pointed = true;
    m.Update(in);
    in.newPull = false;
    int updates = 0;
    bool failed = false;
    while (!failed && updates < 20) {
        failed = m.Update(in).openFailed;
        ++updates;
    }
    CHECK(failed && updates >= 6 && updates <= 7 && m.CurrentPhase() == Phase::Idle);
    // ...but if the wheel comes up late after all (the game paused in it), it's taken over: letting go closes it.
    in.onFoot = false;
    in.wheelActive = true;
    s = m.Update(in);
    CHECK(s.opened && s.adopted && !s.enter && !s.exit && m.CurrentPhase() == Phase::Open && m.Holding());
    in.triggerDown = false;
    s = m.Update(in);
    CHECK(s.exit && s.cancelled && !s.holdA && m.CurrentPhase() == Phase::Closing);
    in.wheelActive = false;
    in.onFoot = true;
    CHECK(m.Update(in).closed && m.CurrentPhase() == Phase::Idle);
    // Late with the trigger already up: shut at once, nothing given.
    m.Reset();
    in = {};
    in.dt = 0.1f;
    in.usable = true;
    in.onFoot = true;
    in.triggerDown = in.newPull = true;
    m.Update(in);
    in.newPull = false;
    in.triggerDown = false;
    for (int i = 0; i < 8; ++i) {
        m.Update(in);
    }
    CHECK(m.CurrentPhase() == Phase::Idle);
    in.onFoot = false;
    in.wheelActive = true;
    in.highlightValid = in.highlightCarried = true;
    s = m.Update(in);
    CHECK(s.opened && s.adopted && s.exit && !s.holdA && !s.confirmed && m.CurrentPhase() == Phase::Closing);
    // Too late (past kLateOpenSeconds): left alone, until a new pull takes it over.
    m.Reset();
    in = {};
    in.dt = 0.1f;
    in.usable = true;
    in.onFoot = true;
    in.triggerDown = in.newPull = true;
    m.Update(in);
    in.newPull = false;
    for (int i = 0; i < 8; ++i) {
        m.Update(in);
    }
    in.dt = 1.0f;
    for (int i = 0; i < 11; ++i) {
        m.Update(in);
    }
    in.triggerDown = false;
    in.onFoot = false;
    in.wheelActive = true;
    s = m.Update(in);
    CHECK(!s.opened && !s.adopted && m.CurrentPhase() == Phase::Idle);
    in.triggerDown = in.newPull = true;
    s = m.Update(in);
    CHECK(s.opened && s.adopted && !s.enter && m.CurrentPhase() == Phase::Open);
    // A wheel up that someone else opened (a pad's LB) isn't touched without a new pull.
    m.Reset();
    in = {};
    in.dt = 0.1f;
    in.usable = true;
    in.wheelActive = true;
    for (int i = 0; i < 5; ++i) {
        CHECK(!m.Update(in).opened && m.CurrentPhase() == Phase::Idle);
    }
    in.wheelActive = false;
    in.onFoot = true;
    in.triggerDown = true;  // as the failed open above left it, for the next case
    in.pointed = true;

    // A quick pull-and-let-go that the game still opens: shut at once, nothing given.
    m.Reset();
    in.newPull = true;
    m.Update(in);
    in.newPull = false;
    in.triggerDown = false;
    m.Update(in);
    in.wheelActive = true;
    in.highlightValid = true;
    in.highlightCarried = true;
    s = m.Update(in);
    CHECK(s.opened && s.exit && !s.holdA && m.CurrentPhase() == Phase::Closing);

    // B closes without an A; a B held from before the wheel opened doesn't.
    m.Reset();
    in = {};
    in.dt = 0.02f;
    in.usable = true;
    in.onFoot = true;
    in.triggerDown = true;
    in.newPull = true;
    in.pointed = true;
    in.b = true;
    m.Update(in);
    in.newPull = false;
    in.wheelActive = true;
    m.Update(in);
    s = m.Update(in);
    CHECK(!s.exit && m.CurrentPhase() == Phase::Open);
    in.b = false;
    m.Update(in);
    in.b = true;
    in.highlightValid = true;
    in.highlightCarried = true;
    s = m.Update(in);
    CHECK(s.exit && s.cancelled && !s.holdA && m.CurrentPhase() == Phase::Closing);
    // The mode doesn't leave: one more exit, then given up.
    in.dt = 0.3f;
    s = m.Update(in);
    s = m.Update(in);
    CHECK(s.exit && !s.exitStuck);
    s = m.Update(in);
    s = m.Update(in);
    CHECK(s.exitStuck && m.CurrentPhase() == Phase::Idle);

    // confirmOnRelease off, or an entry they don't carry, or one already queued: no A.
    for (int variant = 0; variant < 3; ++variant) {
        m.Reset();
        in = {};
        in.dt = 0.02f;
        in.usable = true;
        in.onFoot = true;
        in.triggerDown = true;
        in.newPull = true;
        in.pointed = true;
        m.Update(in);
        in.newPull = false;
        in.wheelActive = true;
        m.Update(in);
        in.highlightValid = true;
        in.highlightCarried = variant != 1;
        in.confirmOnRelease = variant != 0;
        in.choiceRecorded = variant == 2;
        in.triggerDown = false;
        s = m.Update(in);
        CHECK(s.exit && !s.holdA && m.CurrentPhase() == Phase::Closing);
        CHECK(s.cancelled == (variant != 2));
    }
    // The game closes it by itself (LB let go, the pause menu): back to idle, nothing to call.
    m.Reset();
    in = {};
    in.usable = true;
    in.onFoot = true;
    in.triggerDown = true;
    in.newPull = true;
    in.pointed = true;
    m.Update(in);
    in.newPull = false;
    in.wheelActive = true;
    m.Update(in);
    in.wheelActive = false;
    s = m.Update(in);
    CHECK(s.closedByGame && !s.exit && m.CurrentPhase() == Phase::Idle);
}

void TestNativeWheelPad() {
    using namespace mevr::game::gamepad;
    // The flags cross the boundary.
    Options options;
    options.nativeWheel = true;
    options.wheelStick = WheelStick::Either;
    options.wheelPressA = true;
    Options const back = FromFlags(-1.0f, 0.12f, 0.22f, ToFlags(options));
    CHECK(back.nativeWheel && back.wheelPressA && back.wheelStick == WheelStick::Either);
    CHECK((ToFlags(back) & 64u) == 0);  // bit 6 (our drawn menu's kFlagSquadMenu) is retired: nothing sets it
    CHECK(FromFlags(-1.0f, 0.12f, 0.22f, kFlagLeftTrigger).wheelStick == WheelStick::Right);
    CHECK(FromFlags(-1.0f, 0.12f, 0.22f, 3u << kWheelStickShift).wheelStick == WheelStick::Right);  // unknown: right

    // A right stick pushed (turning) when the wheel opens steers nothing until it has been centred.
    options.wheelPressA = false;
    options.wheelStick = WheelStick::Right;
    mevr::vr::controllers::State state;
    state.active = true;
    state.timeMs = 30000;
    state.right.stickX = 0.9f;
    state.left.stickY = 0.8f;
    Latches latches;
    auto pad = FromControllers(state, latches, options);
    CHECK(pad.sThumbRX == 0 && pad.sThumbLY == 0);
    state.right.stickX = 0.1f;
    state.timeMs += 20;
    FromControllers(state, latches, options);
    state.right.stickX = -0.9f;
    state.timeMs += 20;
    pad = FromControllers(state, latches, options);
    CHECK(pad.sThumbRX < -20000 && pad.sThumbLY == 0);  // steers; the left stick never walks
    // A reaches the game (it queues the highlighted entry); B and the clicks don't; the mod's own A too.
    state.right.primary = true;
    state.right.secondary = true;
    state.right.stickClick = true;
    pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_A) != 0);
    CHECK((pad.wButtons & (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_RIGHT_THUMB)) == 0);
    state.right.primary = false;
    options.wheelPressA = true;
    pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_A) != 0);
    options.wheelPressA = false;
    // Closed: the steering stick and B stay kept until centred and let go.
    options.nativeWheel = false;
    state.timeMs += 20;
    pad = FromControllers(state, latches, options);
    CHECK(pad.sThumbRX == 0 && (pad.wButtons & XINPUT_GAMEPAD_B) == 0);
    // The mod's A only with the wheel flag.
    options.wheelPressA = true;
    state.right.secondary = false;
    pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_A) == 0);

    // The left stick steering: it reaches the game as the right stick; the right stick is kept.
    Latches left;
    Options leftOptions;
    leftOptions.nativeWheel = true;
    leftOptions.wheelStick = WheelStick::Left;
    mevr::vr::controllers::State hands;
    hands.active = true;
    hands.timeMs = 40000;
    FromControllers(hands, left, leftOptions);  // centred: armed
    hands.left.stickX = 0.7f;
    hands.left.stickY = 0.7f;
    hands.right.stickX = -0.9f;
    pad = FromControllers(hands, left, leftOptions);
    CHECK(pad.sThumbRX > 20000 && pad.sThumbRY > 20000 && pad.sThumbLX == 0 && pad.sThumbLY == 0);
    // Either: the one pushed further.
    leftOptions.wheelStick = WheelStick::Either;
    pad = FromControllers(hands, left, leftOptions);
    CHECK(pad.sThumbRX > 20000);  // the left (0.99) beats the right (0.9)
    hands.right.stickX = -1.0f;
    hands.left.stickX = 0.3f;
    hands.left.stickY = 0.3f;
    pad = FromControllers(hands, left, leftOptions);
    CHECK(pad.sThumbRX < -30000);
}

void TestWheelCrop() {
    namespace crop = mevr::vr::wheel_crop;
    // The default: the stage shown whole, top left. A near-square VR frame fits the stage's width.
    crop::Rect const vr = crop::DefaultCrop(3072, 3188);
    CHECK(NearD(vr.x, 282.0 * 2.4 / 3072.0, 1e-4) && NearD(vr.width, 716.0 * 2.4 / 3072.0, 1e-4));
    CHECK(NearD(vr.y, 61.0 * 2.4 / 3188.0, 1e-4) && NearD(vr.height, 588.0 * 2.4 / 3188.0, 1e-4));
    crop::Rect const flat = crop::DefaultCrop(1920, 1080);  // 16:9: the stage itself
    CHECK(NearD(flat.x, 282.0 / 1280.0, 1e-4) && NearD(flat.y, 61.0 / 720.0, 1e-4) && NearD(flat.height, 588.0 / 720.0, 1e-4));
    CHECK(!crop::DefaultCrop(0, 100).Valid());

    // Measuring: what appeared when the wheel opened.
    crop::Grid before;
    before.columns = 48;
    before.rows = 50;
    before.cells.assign(48 * 50, 0);
    auto const set = [](crop::Grid& g, std::uint32_t x0, std::uint32_t y0, std::uint32_t x1, std::uint32_t y1, std::uint8_t v) {
        for (std::uint32_t y = y0; y <= y1; ++y) {
            for (std::uint32_t x = x0; x <= x1; ++x) {
                g.cells[y * g.columns + x] = v;
            }
        }
    };
    set(before, 40, 44, 46, 49, 200);  // the radar, there all along
    set(before, 20, 30, 22, 31, 30);   // a faint HUD element
    crop::Grid wheel = before;
    set(wheel, 11, 4, 36, 22, 180);    // the wheel
    set(wheel, 2, 46, 3, 47, 255);     // a small HUD change elsewhere (4 cells)
    set(wheel, 40, 44, 46, 49, 90);    // the radar dimmed: not "appeared"
    auto const measured = crop::MeasureCrop(before, wheel);
    CHECK(measured.has_value());
    if (measured) {
        CHECK(measured->cells == 26u * 19u && measured->changed == 26u * 19u + 4u);
        CHECK(NearD(measured->rect.x, 10.0 / 48.0, 1e-5) && NearD(measured->rect.y, 3.0 / 50.0, 1e-5));
        CHECK(NearD(measured->rect.width, 28.0 / 48.0, 1e-5) && NearD(measured->rect.height, 21.0 / 50.0, 1e-5));
    }
    // At the frame's edge the padding is clipped.
    crop::Grid edge = before;
    set(edge, 0, 0, 5, 5, 255);
    auto const corner = crop::MeasureCrop(before, edge);
    CHECK(corner.has_value() && corner->rect.x == 0.0f && corner->rect.y == 0.0f && NearD(corner->rect.width, 7.0 / 48.0, 1e-5));
    // Nothing big enough, or grids that don't match: no measurement.
    crop::Grid speck = before;
    set(speck, 5, 5, 7, 7, 255);  // 9 cells
    CHECK(!crop::MeasureCrop(before, speck).has_value());
    crop::Grid other;
    other.columns = 10;
    other.rows = 10;
    other.cells.assign(100, 255);
    CHECK(!crop::MeasureCrop(before, other).has_value());

    // To pixels: rounded, inside the frame, at least 16 wide.
    crop::Pixels const p = crop::ToPixels({0.25f, 0.5f, 0.5f, 0.25f}, 1000, 800);
    CHECK(p.x == 250 && p.y == 400 && p.width == 500 && p.height == 200);
    crop::Pixels const tiny = crop::ToPixels({0.995f, 0.0f, 0.001f, 1.5f}, 1000, 800);
    CHECK(tiny.width == 16 && tiny.x + tiny.width <= 1000 && tiny.y == 0 && tiny.height == 800);
}

// ---- Physical grenades and melee (core/ik/Throwing, research/20) ----------------------------------

// A hand moving at constant velocity, sampled at 90 Hz: the release estimate is that velocity.
void TestThrowVelocity() {
    namespace thr = mevr::ik::throwing;
    using mevr::ik::Vec3;
    thr::MotionHistory history;
    Vec3 const v{1.0, 2.0, -6.0};
    double const dt = 1.0 / 90.0;
    for (int i = 0; i < 30; ++i) {
        history.Add(i * dt, v * (i * dt));
    }
    double const now = 29 * dt;
    auto const fit = history.FitVelocity(now - 0.05, now);
    CHECK(fit && std::abs(fit->x - 1.0) < 1e-6 && std::abs(fit->y - 2.0) < 1e-6 && std::abs(fit->z + 6.0) < 1e-6);
    thr::Release const r = thr::EstimateRelease(history, now);
    CHECK(r.valid && std::abs(r.speed - mevr::ik::Length(v)) < 1e-6 && r.samples >= 10);
    // A sample at the same time (or earlier) is ignored; a jump breaks the history.
    CHECK(!history.Add(now, {}));
    CHECK(history.Count() == 30);
    CHECK(history.Add(now + dt, {5.0, 5.0, 5.0}));
    CHECK(history.Count() == 1);
    // A gap breaks it too.
    CHECK(history.Add(now + dt + 0.2, {5.0, 5.0, 5.0}));

    // A throw: the hand speeds up to 8 m/s forward, then slows to 3 m/s before the grip opens 67 ms
    // later (the release comes late): the estimate is the peak, not the slow tail or an average.
    thr::MotionHistory throwing;
    double t = 0.0;
    Vec3 p{0.0, 0.0, 0.0};
    double peakTime = 0.0;
    for (int i = 0; i < 31; ++i) {
        double speed = 0.0;
        if (i < 25) {
            speed = 8.0 * i / 24.0;  // into the throw
            peakTime = t;
        } else {
            speed = std::max(3.0, 8.0 - (i - 24) * 1.0);  // the follow-through, slowing
        }
        p = p + Vec3{0.0, 0.0, -speed * dt};
        throwing.Add(t, p);
        t += dt;
    }
    double const release = t - dt;
    thr::Release const late = thr::EstimateRelease(throwing, release);
    CHECK(late.valid && late.speed > 7.0 && late.speed < 8.5);
    CHECK(late.velocity.z < -7.0 && std::abs(late.velocity.x) < 1e-6);
    CHECK(std::abs((release - late.peakAgo) - peakTime) < 0.03);
    // A plain average over the window would have been well under the peak.
    auto const average = throwing.FitVelocity(release - 0.12, release);
    CHECK(average && mevr::ik::Length(*average) < late.speed - 0.5);

    // Times from sequences: evenly spaced at the learned period, whatever the observation jitter; the
    // same sequence twice is no new sample; a gap starts over.
    thr::SampleClock clock;
    auto const first = clock.Update(100, 10.0);
    CHECK(first && std::abs(*first - 10.0) < 1e-9);
    CHECK(!clock.Update(100, 10.004).has_value());
    double previous = *first;
    double observed = 10.0;
    for (int i = 1; i <= 200; ++i) {
        observed += (i % 2 == 0) ? 0.009 : 0.0132;  // seen unevenly
        auto const at = clock.Update(100 + static_cast<std::uint64_t>(i), observed);
        CHECK(at.has_value());
        if (at && i > 100) {
            CHECK(std::abs((*at - previous) - 0.0111) < 0.0012);
        }
        previous = at ? *at : previous;
    }
    CHECK(std::abs(clock.Period() - 0.0111) < 0.0005);
    auto const restarted = clock.Update(400, observed + 1.0);
    CHECK(restarted && std::abs(*restarted - (observed + 1.0)) < 1e-9);
}

void TestThrowGrip() {
    namespace thr = mevr::ik::throwing;
    thr::GripLatch latch;
    CHECK(!thr::UpdateGrip(latch, 0.5f, 0.0));
    CHECK(thr::UpdateGrip(latch, 0.65f, 0.0));
    CHECK(thr::UpdateGrip(latch, 1.0f, 0.0));
    // Opening a little while slow keeps it; the same while fast lets go early (0.3 below the peak).
    CHECK(thr::UpdateGrip(latch, 0.75f, 0.5));
    CHECK(!thr::UpdateGrip(latch, 0.69f, 3.0));
    // At the latch's own "off" it lets go at any speed; early release off (0) waits for it.
    thr::GripLatch slow;
    thr::GripParams params;
    params.earlyDrop = 0.0f;
    thr::UpdateGrip(slow, 1.0f, 0.0, params);
    CHECK(thr::UpdateGrip(slow, 0.5f, 5.0, params));
    CHECK(!thr::UpdateGrip(slow, 0.4f, 0.0, params));
}

// The physical vent (core/ik/Vent, research/45): the left hand on the gun's receiver, a fast pull back, let go.
// A shot's kick of the gun model (core/ik/GunKick, research/24 section 8): the impulse, the spring, the cap, the shaping, the
// motion of the hand, and the un-kick game/weapon applies to its readings.
void TestGunKick() {
    namespace gk = mevr::ik::gun_kick;
    using mevr::ik::Quat;
    using mevr::ik::Vec3;
    gk::Tuning const t;
    // The impulse: a rifle's 0.1 degrees gives about the min, a shotgun's 3 the max, monotonic, scaled, finite.
    gk::Offset const rifle = gk::ShotKick(0.1, 1.0, t);
    gk::Offset const pistol = gk::ShotKick(1.0, 1.0, t);
    gk::Offset const shotgun = gk::ShotKick(3.0, 1.0, t);
    CHECK(rifle.angleDeg > 0.8 && rifle.angleDeg < 1.0 && rifle.backM > 0.004 && rifle.backM < 0.005);
    CHECK(pistol.angleDeg > rifle.angleDeg && shotgun.angleDeg > pistol.angleDeg);
    CHECK(NearD(shotgun.angleDeg, t.maxAngleDeg, 1e-9) && NearD(shotgun.backM, t.maxBackM, 1e-9));
    CHECK(NearD(gk::ShotKick(10.0, 1.0, t).angleDeg, t.maxAngleDeg, 1e-9));  // a full-strength shot is the max
    CHECK(NearD(gk::ShotKick(std::numeric_limits<double>::quiet_NaN(), 1.0, t).angleDeg, t.minAngleDeg, 1e-9));
    CHECK(NearD(gk::ShotKick(-1.0, 1.0, t).angleDeg, t.minAngleDeg, 1e-9));
    CHECK(gk::ShotKick(3.0, 0.0, t).angleDeg == 0.0 && gk::ShotKick(3.0, 0.0, t).backM == 0.0);
    CHECK(NearD(gk::ShotKick(3.0, 5.0, t).angleDeg, gk::kMaxScale * t.maxAngleDeg, 1e-9));  // the scale is clamped
    CHECK(NearD(gk::ShotKick(0.1, 0.5, t).angleDeg, 0.5 * rifle.angleDeg, 1e-9));

    // The soft cap: as is below the knee, continuous there, never past the cap, monotonic, mirrored.
    CHECK(gk::SoftCap(2.0, 6.0, 0.6) == 2.0 && gk::SoftCap(3.6, 6.0, 0.6) == 3.6);
    CHECK(NearD(gk::SoftCap(3.6 + 1e-6, 6.0, 0.6), 3.6, 1e-5));
    CHECK(gk::SoftCap(1000.0, 6.0, 0.6) <= 6.0 && gk::SoftCap(1000.0, 6.0, 0.6) > 5.99);
    CHECK(gk::SoftCap(5.0, 6.0, 0.6) > gk::SoftCap(4.0, 6.0, 0.6) && gk::SoftCap(5.0, 6.0, 0.6) < 5.0);
    CHECK(gk::SoftCap(-5.0, 6.0, 0.6) == -gk::SoftCap(5.0, 6.0, 0.6));
    CHECK(gk::SoftCap(std::numeric_limits<double>::infinity(), 6.0, 0.6) == 0.0 && gk::SoftCap(1.0, 0.0, 0.6) == 0.0);

    // The spring: from rest a shot's kick rises, peaks at its peak 1/omega after the shot, and is back to a tenth by ~120 ms.
    {
        gk::Spring s;
        CHECK(!s.Moving() && s.Value(t).angleDeg == 0.0);
        s.Kick(shotgun, t);
        CHECK(s.Moving() && s.Raw().angleDeg == 0.0);  // a push of velocity: no jump
        double peakAngle = 0.0;
        double peakAt = 0.0;
        double const dt = 1.0 / 1000.0;
        double tenthAt = -1.0;
        for (int i = 1; i <= 400; ++i) {
            s.Step(dt, t);
            double const a = s.Raw().angleDeg;
            if (a > peakAngle) {
                peakAngle = a;
                peakAt = i * dt;
            }
            if (tenthAt < 0.0 && peakAngle > 0.0 && i * dt > peakAt + 0.005 && a < 0.1 * peakAngle) {
                tenthAt = i * dt;
            }
        }
        CHECK(NearD(peakAngle, shotgun.angleDeg, 1e-3) && NearD(peakAt, 1.0 / t.omega, 1.5e-3));
        CHECK(tenthAt > 0.08 && tenthAt < 0.15);  // "a fast spring back, about 80-150 ms"
        CHECK(!s.Moving() && s.Raw().angleDeg == 0.0 && s.Raw().backM == 0.0);  // settled to exactly nothing
        // The same kick in one step or many (the exact solution).
        gk::Spring a;
        gk::Spring b;
        a.Kick(rifle, t);
        b.Kick(rifle, t);
        a.Step(0.04, t);
        for (int i = 0; i < 40; ++i) {
            b.Step(0.001, t);
        }
        CHECK(NearD(a.Raw().angleDeg, b.Raw().angleDeg, 1e-9) && NearD(a.Raw().backM, b.Raw().backM, 1e-12));
        // Bad steps do nothing; a long hitch is stable.
        a.Step(-1.0, t);
        a.Step(std::numeric_limits<double>::quiet_NaN(), t);
        CHECK(NearD(a.Raw().angleDeg, b.Raw().angleDeg, 1e-9));
        a.Step(10.0, t);
        CHECK(!a.Moving());
    }
    // Automatic fire stacks under the cap: an assault rifle at 10 shots a second kicks more than one shot but stays small; a
    // hundred shotgun shots at once stay at the cap.
    {
        gk::Spring s;
        double most = 0.0;
        for (int shot = 0; shot < 20; ++shot) {
            s.Kick(rifle, t);
            for (int i = 0; i < 100; ++i) {
                s.Step(0.001, t);
                most = std::max(most, s.Value(t).angleDeg);
            }
        }
        CHECK(most > rifle.angleDeg * 1.02 && most < 2.0 * rifle.angleDeg && most <= t.capAngleDeg);
        gk::Spring spam;
        for (int shot = 0; shot < 100; ++shot) {
            spam.Kick(shotgun, t);
        }
        double top = 0.0;
        double topBack = 0.0;
        for (int i = 0; i < 300; ++i) {
            spam.Step(0.001, t);
            top = std::max(top, spam.Value(t).angleDeg);
            topBack = std::max(topBack, spam.Value(t).backM);
        }
        CHECK(top <= t.capAngleDeg && top > 0.9 * t.capAngleDeg && topBack <= t.capBackM);
        spam.Reset();
        CHECK(!spam.Moving());
    }
    // Shaped: both hands halve it; the gun at the eye keeps the turn but not the push toward the eye.
    {
        gk::Offset const k{4.0, 0.02};
        gk::Offset const one = gk::Shaped(k, 0.0, 0.0, t);
        gk::Offset const two = gk::Shaped(k, 1.0, 0.0, t);
        gk::Offset const eye = gk::Shaped(k, 0.0, 1.0, t);
        CHECK(one.angleDeg == 4.0 && one.backM == 0.02);
        CHECK(NearD(two.angleDeg, 2.0, 1e-12) && NearD(two.backM, 0.01, 1e-12));
        CHECK(eye.angleDeg == 4.0 && eye.backM == 0.0);
        CHECK(NearD(gk::Shaped(k, 0.5, 0.5, t).backM, 0.02 * 0.75 * 0.5, 1e-12));
        CHECK(gk::Shaped(k, std::numeric_limits<double>::quiet_NaN(), -3.0, t).angleDeg == 4.0);
    }
    // The hand's motion: the muzzle turns toward the gun's top by the angle, the gun moves back along the barrel.
    Quat const hand = AxisAngleQ(0.3, -0.5, 0.8, 63.0);
    Vec3 const barrelInHand = mevr::ik::Normalize(Vec3{0.9, 0.1, -0.2});
    Vec3 const upInHand = mevr::ik::Normalize(Vec3{0.2, 0.0, 0.9});
    double const angle = 3.0 * std::numbers::pi / 180.0;
    double const back = 2.0;
    auto const motion = gk::HandMotion(hand, barrelInHand, upInHand, angle, back);
    CHECK(motion.has_value());
    if (motion) {
        Vec3 const barrel = mevr::ik::Rotate(hand, barrelInHand);
        Vec3 up = mevr::ik::Rotate(hand, upInHand);
        up = mevr::ik::Normalize(up - barrel * mevr::ik::Dot(up, barrel));
        Vec3 wrist{10.0, -4.0, 30.0};
        Quat rotation = hand;
        Vec3 const p = wrist;
        gk::ApplyToHand(*motion, wrist, rotation);
        Vec3 const kicked = mevr::ik::Rotate(rotation, barrelInHand);
        CHECK(NearD(std::acos(std::clamp(mevr::ik::Dot(kicked, barrel), -1.0, 1.0)), angle, 1e-9));
        CHECK(NearD(mevr::ik::Dot(kicked, up), std::sin(angle), 1e-9));  // up, toward the top
        CHECK(NearV(wrist, p - barrel * back, 1e-9));
        // A point on the gun (the muzzle, 40 units out) as drawn, then un-kicked back where the controller holds it.
        Vec3 const muzzleInHand{40.0, 0.0, 3.0};
        Vec3 const held = p + mevr::ik::Rotate(hand, muzzleInHand);
        Vec3 const drawn = wrist + mevr::ik::Rotate(rotation, muzzleInHand);
        CHECK(mevr::ik::Length(drawn - held) > 1.0);
        gk::Written const w = gk::ToWritten(*motion, wrist);
        CHECK(NearV(gk::UnkickPoint(w, drawn), held, 1e-9));
        CHECK(NearV(gk::RekickPoint(w, held), drawn, 1e-9));
        CHECK(NearV(gk::UnkickDirection(w, kicked), barrel, 1e-12) && NearV(gk::RekickDirection(w, barrel), kicked, 1e-12));
        CHECK(NearD(gk::AngleDeg(w), 3.0, 1e-9) && NearD(gk::MoveLength(w), back, 1e-9));
        // Out of reach the hand is written short of its kicked goal, along the barrel: the un-kicked muzzle stays on its line.
        gk::Written const shortHand = gk::ToWritten(*motion, wrist + barrel * 1.5);
        Vec3 const off = gk::UnkickPoint(shortHand, drawn + barrel * 1.5) - held;
        CHECK(mevr::ik::Length(mevr::ik::Cross(off, barrel)) < 1e-9);
        // The left hand on the foregrip moves with the gun when held, half way at half the blend, not at all at 0.
        Vec3 const foregripInHand{25.0, 0.0, -2.0};
        Vec3 left = p + mevr::ik::Rotate(hand, foregripInHand);
        Quat leftRotation = hand;
        gk::ApplyToHeld(*motion, p, 1.0, left, &leftRotation);
        CHECK(NearV(left, wrist + mevr::ik::Rotate(rotation, foregripInHand), 1e-9));
        CHECK(mevr::ik::AngleBetween(leftRotation, rotation) < 1e-9);
        Vec3 const before = p + mevr::ik::Rotate(hand, foregripInHand);
        Vec3 still = before;
        gk::ApplyToHeld(*motion, p, 0.0, still, nullptr);
        CHECK(NearV(still, before, 0.0));
        Vec3 half = before;
        gk::ApplyToHeld(*motion, p, 0.5, half, nullptr);
        double const full = mevr::ik::Length(left - before);
        CHECK(mevr::ik::Length(half - before) > 0.45 * full && mevr::ik::Length(half - before) < 0.55 * full);
    }
    // No plane, nothing finite: no motion.
    CHECK(!gk::HandMotion(hand, {1.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, angle, back));
    CHECK(!gk::HandMotion(hand, {0.0, 0.0, 0.0}, upInHand, angle, back));
    CHECK(!gk::HandMotion(hand, barrelInHand, upInHand, std::numeric_limits<double>::quiet_NaN(), back));
    // Zero kick: the identity, so the un-kick leaves readings as they are.
    if (auto const none = gk::HandMotion(hand, barrelInHand, upInHand, 0.0, 0.0)) {
        gk::Written const w = gk::ToWritten(*none, {1.0, 2.0, 3.0});
        CHECK(NearV(gk::UnkickPoint(w, {7.0, -8.0, 9.0}), {7.0, -8.0, 9.0}, 1e-12) && gk::AngleDeg(w) < 1e-9);
    } else {
        CHECK(false);
    }
}

void TestVent() {
    namespace vnt = mevr::ik::vent;
    vnt::Zone const zone;
    vnt::Params params;
    // The zone: a box around the right hand in the gun's frame, with a shallow bottom (a pistol's cupped support hand is below).
    CHECK(vnt::InZone({0.05, 0.05, 0.02}, zone));
    CHECK(vnt::InZone({-0.05, 0.0, -0.02}, zone));
    CHECK(!vnt::InZone({0.20, 0.05, 0.0}, zone));    // the foregrip, ahead
    CHECK(!vnt::InZone({0.0, -0.08, 0.0}, zone));    // under the grip
    CHECK(!vnt::InZone({0.05, 0.05, 0.12}, zone));   // too far beside
    CHECK(!vnt::InZone({0.15, 0.0, 0.0}, zone) && vnt::InZone({0.15, 0.0, 0.0}, zone, 0.02));  // hysteresis
    CHECK(!vnt::InZone({std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0}, zone));
    // Refusals.
    CHECK(std::string(vnt::Refusal(0.1, 0.0, params)) == "the gun is cool");
    CHECK(std::string(vnt::Refusal(0.8, 1.0, params)) == "cooldown");
    CHECK(std::string(vnt::Refusal(-1.0, 0.0, params)) == "the heat is unknown");
    CHECK(vnt::Refusal(0.3, 0.0, params) == nullptr);

    double const dt = 1.0 / 90.0;
    double t = 0.0;
    vnt::Machine machine;
    auto step = [&](vnt::OnGun p, float squeeze, bool newSqueeze, double heat = 0.8, bool valid = true) {
        vnt::Input in;
        in.now = t;
        in.onGunValid = valid;
        in.onGun = p;
        in.newSqueeze = newSqueeze;
        in.squeeze = squeeze;
        in.heat = heat;
        vnt::Step const s = machine.Update(in, zone, params);
        t += dt;
        return s;
    };
    // The hand rests at `p` with the grip open (the test's hand teleports between places; a rest keeps that jump out of the
    // release window, and the machine clips the window to the hold anyway).
    auto settle = [&](vnt::OnGun p) {
        for (int i = 0; i < 14; ++i) {
            step(p, 0.0f, false);
        }
    };
    // The hand comes to the receiver (entered), a new squeeze there takes it, nothing else does.
    settle({0.30, 0.0, 0.0});
    CHECK(!machine.InZone());
    CHECK(step({0.30, 0.0, 0.0}, 1.0f, true).event == vnt::Event::None);  // a squeeze at the foregrip: not ours
    vnt::Step s = step({0.06, 0.05, 0.02}, 0.0f, false);
    CHECK(s.entered && machine.InZone() && !machine.Holding());
    settle({0.06, 0.05, 0.02});
    CHECK(step({0.06, 0.05, 0.02}, 1.0f, false).event == vnt::Event::None);  // an old squeeze moving in takes nothing
    s = step({0.06, 0.05, 0.02}, 1.0f, true);
    CHECK(s.event == vnt::Event::Grabbed && machine.Holding());
    // A rack: back along the gun at ~1.5 m/s for 80 ms (0.12 m), letting go. Vented, and the cooldown starts.
    vnt::OnGun p{0.06, 0.05, 0.02};
    for (int i = 0; i < 7; ++i) {
        p.along -= 1.5 * dt;
        p.up += 0.3 * dt;
        CHECK(step(p, 1.0f, false).event == vnt::Event::None);
    }
    p.along -= 1.5 * dt;
    s = step(p, 0.0f, false);
    CHECK(s.event == vnt::Event::Vented);
    CHECK(s.release.valid && s.release.speed > 1.2 && s.release.speed < 1.9);
    CHECK(s.back > 1.2 && s.travel > 0.10);
    CHECK(!machine.Holding() && machine.Vents() == 1 && machine.CooldownLeft(t) > 3.5);
    // Within the cooldown a new squeeze is refused.
    s = step({0.06, 0.05, 0.02}, 1.0f, true);
    CHECK(s.event == vnt::Event::Refused && std::string(s.why) == "cooldown");
    t += 5.0;
    step({0.06, 0.05, 0.02}, 0.0f, false);  // the long gap restarts the history
    // A cool gun: refused.
    s = step({0.06, 0.05, 0.02}, 1.0f, true, 0.1);
    CHECK(s.event == vnt::Event::Refused && std::string(s.why) == "the gun is cool");
    // A slow release: nothing.
    settle({0.06, 0.05, 0.02});
    CHECK(step({0.06, 0.05, 0.02}, 1.0f, true).event == vnt::Event::Grabbed);
    p = {0.06, 0.05, 0.02};
    for (int i = 0; i < 9; ++i) {
        p.along -= 0.2 * dt;
        step(p, 1.0f, false);
    }
    s = step(p, 0.0f, false);
    CHECK(s.event == vnt::Event::Slow && std::string(s.why) == "too slow" && machine.Vents() == 1);
    // A fast stroke FORWARD along the gun (toward the muzzle) is no rack.
    settle({0.0, 0.05, 0.02});
    CHECK(step({0.0, 0.05, 0.02}, 1.0f, true).event == vnt::Event::Grabbed);
    p = {0.0, 0.05, 0.02};
    for (int i = 0; i < 7; ++i) {
        p.along += 1.5 * dt;
        step(p, 1.0f, false);
    }
    s = step(p, 0.0f, false);
    CHECK(s.event == vnt::Event::Slow && std::string(s.why) == "not back along the gun");
    // Pulled straight away from the gun (up), no backward component: no rack either.
    settle({0.04, 0.05, 0.02});
    CHECK(step({0.04, 0.05, 0.02}, 1.0f, true).event == vnt::Event::Grabbed);
    p = {0.04, 0.05, 0.02};
    for (int i = 0; i < 7; ++i) {
        p.up += 1.5 * dt;
        step(p, 1.0f, false);
    }
    s = step(p, 0.0f, false);
    CHECK(s.event == vnt::Event::Slow && std::string(s.why) == "not back along the gun");
    // Held too long: lapsed, and the release afterwards does nothing; the next squeeze works again.
    for (int i = 0; i < 5; ++i) {
        step({0.06, 0.05, 0.02}, 0.0f, false);
    }
    CHECK(step({0.06, 0.05, 0.02}, 1.0f, true).event == vnt::Event::Grabbed);
    bool lapsed = false;
    for (int i = 0; i < 160 && !lapsed; ++i) {
        lapsed = step({0.06, 0.05, 0.02}, 1.0f, false).event == vnt::Event::Lapsed;
    }
    CHECK(lapsed && !machine.Holding());
    p = {0.06, 0.05, 0.02};
    for (int i = 0; i < 7; ++i) {
        p.along -= 1.5 * dt;
        step(p, 1.0f, false);
    }
    CHECK(step(p, 0.0f, false).event == vnt::Event::None && machine.Vents() == 1);
    // The gun's frame goes away while held: lost.
    for (int i = 0; i < 5; ++i) {
        step({0.06, 0.05, 0.02}, 0.0f, false);
    }
    CHECK(step({0.06, 0.05, 0.02}, 1.0f, true).event == vnt::Event::Grabbed);
    s = step({0.06, 0.05, 0.02}, 1.0f, false, 0.8, false);
    CHECK(s.event == vnt::Event::Lost && !machine.Holding() && !machine.InZone());
    // Haptics scale with the strength and clamp.
    CHECK(vnt::VentPulse(0.5).amplitude > 0.8f && vnt::VentPulse(0.0).amplitude == 0.0f && vnt::VentPulse(2.0).amplitude <= 1.0f);
    CHECK(vnt::EdgeTick(0.5).amplitude < vnt::VentPulse(0.5).amplitude);
}

// The visible rack (research/45 section 6): the hand's pull as the part's clamped offset, the spring forward, the part's choice.
void TestVentRack() {
    namespace vnt = mevr::ik::vent;
    double const dt = 1.0 / 90.0;
    // The machine's travel: how far the hand came back along the gun since it took the receiver.
    {
        vnt::Zone const zone;
        vnt::Params const params;
        vnt::Machine machine;
        double t = 0.0;
        auto step = [&](vnt::OnGun p, float squeeze, bool newSqueeze) {
            vnt::Input in;
            in.now = t;
            in.onGunValid = true;
            in.onGun = p;
            in.newSqueeze = newSqueeze;
            in.squeeze = squeeze;
            in.heat = 0.8;
            vnt::Step const s = machine.Update(in, zone, params);
            t += dt;
            return s;
        };
        for (int i = 0; i < 14; ++i) {
            step({0.06, 0.05, 0.0}, 0.0f, false);
        }
        CHECK(machine.Travel() == 0.0);
        CHECK(step({0.06, 0.05, 0.0}, 1.0f, true).event == vnt::Event::Grabbed);
        step({0.04, 0.05, 0.0}, 1.0f, false);
        CHECK(std::abs(machine.Travel() - 0.02) < 1e-9);
        step({0.08, 0.05, 0.0}, 1.0f, false);  // forward of the grab: negative (the part clamps it to its rest place)
        CHECK(machine.Travel() < 0.0);
    }
    // The pull as the part's offset: model units per meter, clamped to 0..its travel; nonsense is 0.
    CHECK(std::abs(vnt::RackTarget(0.02, 100.0, 3.0) - 2.0) < 1e-12);
    CHECK(vnt::RackTarget(0.10, 100.0, 3.0) == 3.0);
    CHECK(vnt::RackTarget(-0.05, 100.0, 3.0) == 0.0);
    CHECK(vnt::RackTarget(std::numeric_limits<double>::quiet_NaN(), 100.0, 3.0) == 0.0);
    CHECK(vnt::RackTarget(0.02, 0.0, 3.0) == 0.0 && vnt::RackTarget(0.02, 100.0, 0.0) == 0.0);

    // The part follows while held, never past its travel; let go, it snaps home fast and stops there (no swing past it).
    vnt::RackParams const p;  // 3 units, 9 Hz, damping 0.5
    vnt::Rack rack;
    CHECK(rack.AtRest() && rack.Update(dt, false, 0.0, p) == vnt::RackEvent::None);
    for (int i = 0; i <= 8; ++i) {
        CHECK(rack.Update(dt, true, 0.5 * i, p) == vnt::RackEvent::None);
    }
    CHECK(rack.Holding() && rack.Offset() == 3.0 && rack.Peak() == 3.0);
    rack.Update(dt, true, 1.5, p);  // the hand eases forward: so does the part
    CHECK(rack.Offset() == 1.5 && rack.Peak() == 3.0);
    rack.Update(dt, true, 3.0, p);
    CHECK(rack.Update(dt, false, 0.0, p) == vnt::RackEvent::Released);
    CHECK(!rack.Holding() && rack.Offset() < 3.0 && rack.Offset() > 0.0);
    double lowest = rack.Offset();
    bool home = false;
    int frames = 1;
    for (; frames < 90 && !home; ++frames) {
        vnt::RackEvent const e = rack.Update(dt, false, 0.0, p);
        CHECK(rack.Offset() >= 0.0 && rack.Offset() <= lowest + 1e-9);  // only forward: no bounce back, never past the rest place
        lowest = rack.Offset();
        home = e == vnt::RackEvent::Home;
    }
    CHECK(home && rack.AtRest() && rack.Offset() == 0.0 && rack.Velocity() == 0.0);
    CHECK(frames <= 8);  // a snap: home in a few frames at 90 Hz
    CHECK(rack.ReturnSeconds() > 0.01 && rack.ReturnSeconds() < 0.09);
    CHECK(rack.Update(dt, false, 0.0, p) == vnt::RackEvent::None);
    // Any frame time gives the same snap (the spring runs in 2 ms steps); a long frame is clamped.
    {
        vnt::Rack a;
        vnt::Rack b;
        a.Update(dt, true, 3.0, p);
        b.Update(dt, true, 3.0, p);
        a.Update(dt, false, 0.0, p);
        b.Update(dt, false, 0.0, p);
        a.Update(1.0 / 45.0, false, 0.0, p);
        b.Update(1.0 / 90.0, false, 0.0, p);
        b.Update(1.0 / 90.0, false, 0.0, p);
        CHECK(a.Offset() > 0.0 && std::abs(a.Offset() - b.Offset()) < 0.02);  // mid-flight, the same place
        vnt::Rack c;
        c.Update(dt, true, 2.0, p);
        c.Update(dt, false, 0.0, p);
        CHECK(c.Update(5.0, false, 0.0, p) == vnt::RackEvent::Home && c.AtRest());  // 5 s is 0.1 s: home well within it
    }
    // Let go at the rest place: released, nothing to return. A hold that never pulled.
    {
        vnt::Rack r;
        r.Update(dt, true, 0.0, p);
        CHECK(r.Update(dt, false, 0.0, p) == vnt::RackEvent::Released && r.AtRest() && r.Peak() == 0.0);
    }
    // A stiffer spring returns sooner; the travel setting clamps the follow.
    {
        vnt::RackParams soft = p;
        soft.returnHz = 4.0;
        vnt::RackParams tight = p;
        tight.maxUnits = 1.0;
        vnt::Rack r;
        r.Update(dt, true, 3.0, tight);
        CHECK(r.Offset() == 1.0);
        vnt::Rack s1;
        vnt::Rack s2;
        s1.Update(dt, true, 3.0, p);
        s2.Update(dt, true, 3.0, soft);
        s1.Update(dt, false, 0.0, p);
        s2.Update(dt, false, 0.0, soft);
        for (int i = 0; i < 30; ++i) {
            s1.Update(dt, false, 0.0, p);
            s2.Update(dt, false, 0.0, soft);
        }
        CHECK(s1.ReturnSeconds() < s2.ReturnSeconds());
    }

    // The part's choice. A pistol like the 2026-10-25 one (research/21 section 13): Root with the sockets, the upper barrel's
    // front with a child, the guard and the grip.
    std::vector<std::string> const pistol{"Root", "Barrel_Upper_front", "Barrel_Upper_tip", "Barrel_Lower_front", "Guard", "handle"};
    std::vector<int> const pistolParents{-1, 0, 1, 0, 0, 0};
    std::vector<int> const sockets{0, 0, 0};  // Flash_1, Tracer, Cooldown: all on Root
    CHECK(vnt::Subtree(pistolParents, 1) == std::vector<int>({1, 2}));
    CHECK(vnt::Subtree(pistolParents, 0).size() == pistol.size());
    vnt::PartChoice c = vnt::ChoosePart(pistol, pistolParents, sockets, "auto", 0);
    CHECK(c.bone == 1 && c.bones == std::vector<int>({1, 2}) && std::string(c.source) == "the type's list" && c.maxUnits == 3.0);
    // The setting names one (case-insensitive; the first the model has wins); none; a name the model lacks; the root refused.
    c = vnt::ChoosePart(pistol, pistolParents, sockets, "Slide, barrel_lower_front", 0);
    CHECK(c.bone == 3 && std::string(c.source) == "the setting");
    CHECK(vnt::ChoosePart(pistol, pistolParents, sockets, "none", 0).bone == -1);
    c = vnt::ChoosePart(pistol, pistolParents, sockets, "Slide", 0);
    CHECK(c.bone == -1 && c.why.find("none of") != std::string::npos);
    c = vnt::ChoosePart(pistol, pistolParents, sockets, "Root", 0);
    CHECK(c.bone == -1 && c.why.find("root") != std::string::npos);
    // A socket on the part (or below it) protects it: the muzzle must not move.
    std::vector<int> const muzzleOnTip{0, 2};
    c = vnt::ChoosePart(pistol, pistolParents, muzzleOnTip, "auto", 0);
    CHECK(c.bone == -1 && c.why.find("socket") != std::string::npos);
    // ASLa (research/21 section 16): its sight housing over the grip racks; the sniper's scope parts never do, and a model
    // without a part by name stands down with why.
    std::vector<std::string> const rifle{"Root", "handle", "Trigger_Guard", "squash_left", "squash_right", "Scope"};
    std::vector<int> const rifleParents{-1, 0, 0, 0, 0, 0};
    c = vnt::ChoosePart(rifle, rifleParents, sockets, "auto", 2);
    CHECK(c.bone == 5 && c.maxUnits == 3.0);
    std::vector<std::string> const sniper{"Root", "handle", "Scope_Eye", "Scope_Lens"};
    std::vector<int> const sniperParents{-1, 0, 0, 0};
    c = vnt::ChoosePart(sniper, sniperParents, sockets, "auto", 3);
    CHECK(c.bone == -1 && !c.why.empty());
    // ...unless a bone is named for a moving part (and not for a sight or a grip): auto takes it.
    std::vector<std::string> const bolted{"Root", "handle", "Scope_Eye", "Bolt_Handle", "HeatSink_Cover"};
    std::vector<int> const boltedParents{-1, 0, 0, 0, 0};
    c = vnt::ChoosePart(bolted, boltedParents, sockets, "auto", 3);
    CHECK(c.bone == 4 && std::string(c.source) == "its name" && c.maxUnits == 4.0);
    // The setting may still name a sight's bone on purpose.
    CHECK(vnt::ChoosePart(sniper, sniperParents, sockets, "Scope_Eye", 3).bone == 2);
    // Too many bones below one: refused.
    std::vector<std::string> many{"Root", "Part"};
    std::vector<int> manyParents{-1, 0};
    for (int i = 0; i < vnt::kMaxPartBones; ++i) {
        many.push_back("Child" + std::to_string(i));
        manyParents.push_back(1);
    }
    CHECK(vnt::ChoosePart(many, manyParents, sockets, "Part", 0).bone == -1);
    CHECK(vnt::ChoosePart({}, {}, {}, "auto", 0).bone == -1);
}

void TestGrenadeMachine() {
    namespace thr = mevr::ik::throwing;
    using mevr::ik::Vec3;
    double const dt = 1.0 / 90.0;
    thr::GrenadeMachine machine;
    thr::Input in;
    in.radius = 0.10;
    double t = 0.0;
    auto step = [&](Vec3 left, double leftDistance, float leftSqueeze, bool newLeft) {
        in.now = t;
        in.hands[0].tracked = true;
        in.hands[0].position = left;
        in.hands[0].distance = leftDistance;
        in.hands[0].squeeze = leftSqueeze;
        in.hands[0].newSqueeze = newLeft;
        in.hands[1].tracked = true;
        in.hands[1].position = {0.3, -0.3, -0.3};
        in.hands[1].distance = 0.5;
        thr::Step const s = machine.Update(in);
        t += dt;
        return s;
    };
    // A squeeze outside the slot takes nothing; entering is reported; a new squeeze inside takes one.
    CHECK(step({}, 0.20, 1.0f, true).event == thr::Event::None);
    thr::Step s = step({}, 0.05, 1.0f, false);
    CHECK(s.entered[0] == 1 && s.event == thr::Event::None && machine.InSlot(0));
    // A grip already held while the hand moves in never grabs (only a new squeeze does).
    CHECK(step({}, 0.05, 1.0f, false).event == thr::Event::None && machine.Holder() < 0);
    in.canGrab = false;
    s = step({}, 0.05, 1.0f, true);
    CHECK(s.event == thr::Event::Refused && s.hand == 0 && machine.Holder() < 0);
    in.canGrab = true;
    s = step({}, 0.05, 1.0f, true);
    CHECK(s.event == thr::Event::Grabbed && s.hand == 0 && machine.Holder() == 0);
    // The other hand can't take a second one meanwhile.
    in.now = t;
    in.hands[1].newSqueeze = true;
    in.hands[1].distance = 0.01;
    CHECK(machine.Update(in).event == thr::Event::None);
    in.hands[1].newSqueeze = false;
    t += dt;
    // Holding it out of the slot (exit hysteresis: 0.14 is still inside, 0.16 is out).
    CHECK(step({}, 0.14, 1.0f, false).left[0] == 0);
    CHECK(step({}, 0.16, 1.0f, false).left[0] == 1);
    // A fast throw forward and up, released: thrown, with the hand's velocity.
    Vec3 p{};
    for (int i = 0; i < 12; ++i) {
        p = p + Vec3{0.0, 0.03, -0.06};  // 2.7 m/s up, 5.4 m/s forward
        CHECK(step(p, 0.5, 1.0f, false).event == thr::Event::None);
    }
    p = p + Vec3{0.0, 0.03, -0.06};
    s = step(p, 0.5, 0.2f, false);
    CHECK(s.event == thr::Event::Thrown && s.hand == 0 && machine.Holder() < 0);
    CHECK(s.release.valid && std::abs(s.release.speed - std::sqrt(2.7 * 2.7 + 5.4 * 5.4)) < 0.1);
    CHECK(s.release.velocity.z < 0.0 && s.release.velocity.y > 0.0);

    // A slow release puts it back.
    step(p, 0.05, 1.0f, false);
    s = step(p, 0.05, 1.0f, true);
    CHECK(s.event == thr::Event::Grabbed);
    for (int i = 0; i < 10; ++i) {
        p = p + Vec3{0.0, 0.0, -0.005};  // 0.45 m/s
        step(p, 0.05, 1.0f, false);
    }
    s = step(p, 0.05, 0.1f, false);
    CHECK(s.event == thr::Event::Cancelled && s.release.speed < 1.0);

    // Losing tracking while holding puts it back (no throw).
    s = step(p, 0.05, 1.0f, true);
    CHECK(s.event == thr::Event::Grabbed);
    in.now = t;
    in.hands[0].tracked = false;
    s = machine.Update(in);
    CHECK(s.event == thr::Event::Dropped && machine.Holder() < 0);
    t += dt;
    // A hand not allowed to take grenades doesn't.
    in.hands[0].allowed = false;
    step(p, 0.05, 1.0f, false);
    s = step(p, 0.05, 1.0f, true);
    CHECK(s.event == thr::Event::None && machine.Holder() < 0);
}

// Melee is the gesture only (research/20 "Gesture only", 2026-11-05): which melee a strike is, and the shared wait.
void TestMeleeRoute() {
    namespace thr = mevr::ik::throwing;
    using R = thr::MeleeRoute;
    // The weapon out: either hand, open or not.
    CHECK(thr::RouteMelee(true, true, false, true) == R::Weapon && thr::RouteMelee(true, false, false, false) == R::Weapon);
    // Away: only the right fist.
    CHECK(thr::RouteMelee(false, true, true, true) == R::Fist);
    CHECK(thr::RouteMelee(false, true, false, true) == R::OpenHand);
    CHECK(thr::RouteMelee(false, false, true, true) == R::LeftUnarmed);
    CHECK(thr::RouteMelee(false, true, true, false) == R::FistOff);
    CHECK(thr::Refusal(R::Weapon) == nullptr && thr::Refusal(R::Fist) == nullptr);
    CHECK(thr::Refusal(R::OpenHand) != nullptr && thr::Refusal(R::LeftUnarmed) != nullptr && thr::Refusal(R::FistOff) != nullptr);
    // No spamming: whichever of our cooldown and the game's ends later.
    CHECK(thr::MeleeWait(10.0, 10.8, 0.0) > 0.79 && thr::MeleeWait(10.0, 10.8, 0.0) < 0.81);
    CHECK(thr::MeleeWait(10.0, 10.8, 1.38) > 1.37 && thr::MeleeWait(10.0, 10.8, 1.38) < 1.39);  // the rifle butt's
    CHECK(thr::MeleeWait(11.0, 10.8, 0.0) == 0.0 && thr::MeleeWait(11.0, 10.8, -1.0) == 0.0);
    // The reach gate: from the nearer of head and pawn to the target's surface (the 2026-12-20 husk: 2.2 m from the pawn,
    // 1.9 m from the head, radius 0.4 -> 1.5 m, in a 2.0 m reach).
    CHECK(std::abs(thr::MeleeReachMeters(1.9, 2.2, 0.4) - 1.5) < 1e-9);
    CHECK(std::abs(thr::MeleeReachMeters(2.5, 2.2, 0.4) - 1.8) < 1e-9);  // the pawn nearer
    CHECK(std::abs(thr::MeleeReachMeters(std::nan(""), 2.2, 0.0) - 2.2) < 1e-9);
    CHECK(thr::MeleeReachMeters(0.2, 0.3, 0.5) == 0.0);
}

void TestSwing() {
    TestMeleeRoute();
    namespace thr = mevr::ik::throwing;
    using mevr::ik::Vec3;
    double const dt = 1.0 / 90.0;
    thr::SwingParams params;  // 3 m/s, 0.12 m
    thr::SwingDetector swing;
    thr::SwingInput in;
    in.tracked = true;
    double t = 0.0;
    Vec3 p{0.2, -0.3, -0.2};
    auto run = [&](Vec3 velocity, int frames) {
        int strikes = 0;
        char const* refused = nullptr;
        for (int i = 0; i < frames; ++i) {
            p = p + velocity * dt;
            in.now = t;
            in.position = p;
            thr::SwingStep const s = swing.Update(in, params);
            strikes += s.strike ? 1 : 0;
            refused = s.refused != nullptr ? s.refused : refused;
            t += dt;
        }
        return std::make_pair(strikes, refused);
    };
    // Holding still, then aiming around slowly (1.5 m/s): nothing.
    CHECK(run({}, 20).first == 0);
    CHECK(run({1.5, 0.0, 0.0}, 20).first == 0);
    CHECK(run({}, 10).first == 0);
    // A punch forward at 4 m/s for 0.1 s (0.4 m): one strike, however long it lasts.
    auto const punch = run({0.0, 0.0, -4.0}, 9);
    CHECK(punch.first == 1);
    CHECK(run({0.0, 0.0, -4.0}, 5).first == 0);
    // Pulling back fast isn't a strike (backward); then the cooldown blocks the next punch.
    CHECK(run({}, 5).first == 0);
    auto const pull = run({0.0, 0.0, 4.0}, 9);
    CHECK(pull.first == 0 && pull.second != nullptr);
    CHECK(run({}, 5).first == 0);
    auto const early = run({0.0, 0.0, -4.0}, 9);
    CHECK(early.first == 0 && early.second != nullptr && std::string(early.second) == "cooldown");
    // After the cooldown a sideways swipe (a pistol whip across the body) strikes.
    CHECK(run({}, 72).first == 0);
    CHECK(run({-4.5, -1.0, -0.5}, 9).first == 1);
    // Fast jitter (back and forth every other frame) never travels far enough.
    CHECK(run({}, 80).first == 0);
    int jitter = 0;
    for (int i = 0; i < 40; ++i) {
        jitter += run({0.0, 0.0, (i % 2 == 0) ? -5.0 : 5.0}, 2).first;
    }
    CHECK(jitter == 0);
    // Suppressed (a grenade in the hand, firing...): refused with that reason.
    CHECK(run({}, 80).first == 0);
    in.suppressed = true;
    auto const held = run({0.0, 0.0, -4.0}, 9);
    CHECK(held.first == 0 && held.second != nullptr);
    in.suppressed = false;
    // A tracking glitch (40 m/s) is no stroke.
    CHECK(run({}, 10).first == 0);
    CHECK(run({0.0, 0.0, -40.0}, 3).first == 0);
}

void TestArcPoints() {
    namespace thr = mevr::ik::throwing;
    // Unreal axes: +Z up. 1000 units/s level, gravity -981: after 1 s, 1000 ahead and 490.5 down.
    auto const arc = thr::ArcPoints({0.0, 0.0, 100.0}, {1000.0, 0.0, 0.0}, -981.0, 0.05, 1.0, 1e9);
    CHECK(arc.size() == 21);
    CHECK(std::abs(arc.back().x - 1000.0) < 1e-6 && std::abs(arc.back().z - (100.0 - 490.5)) < 1e-6);
    // It stops once it has fallen maxDrop.
    auto const dropped = thr::ArcPoints({}, {0.0, 0.0, 0.0}, -1000.0, 0.1, 10.0, 500.0);
    CHECK(dropped.size() < 15 && dropped.back().z < -500.0);
    CHECK(thr::ArcPoints({}, {}, -1000.0, 0.0, 1.0, 1.0).empty());
}

// B and X kept from the game when the physical melee and throw replace them; an RB press stays RB.
void TestFaceButtonsOff() {
    using namespace mevr::game::gamepad;
    mevr::vr::controllers::State state;
    Latches latches;
    Options options;
    options.meleeButton = false;
    options.grenadeButton = false;
    state.right.secondary = true;  // B
    state.left.primary = true;     // X
    state.left.secondary = true;   // Y
    auto pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_B) == 0 && (pad.wButtons & XINPUT_GAMEPAD_X) == 0);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_Y) != 0);
    // The flags round-trip, and 0 (an older mod) keeps both buttons.
    Options const back = FromFlags(-1.0f, 0.12f, 0.22f, ToFlags(options));
    CHECK(!back.meleeButton && !back.grenadeButton);
    Options const none = FromFlags(-1.0f, 0.12f, 0.22f, 0u);
    CHECK(none.meleeButton && none.grenadeButton);
    // B as the power wheel's RB source still sends RB.
    state = {};
    latches = {};
    options.rightGripHolds = true;
    options.rbSource = RbSource::B;
    state.right.secondary = true;
    pad = FromControllers(state, latches, options);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0 && (pad.wButtons & XINPUT_GAMEPAD_B) == 0);
}

// Y as the mod's reload (Options::modOwnsY, the sequels on foot): kept from the game for a press that began while the mod
// owned it, whatever the flag does until the release; a press that began without it is the game's to the end.
void TestReloadY() {
    using namespace mevr::game::gamepad;
    mevr::vr::controllers::State state;
    Latches latches;
    Options owned;
    owned.modOwnsY = true;
    Options const free{};
    state.left.secondary = true;  // Y down while owned
    CHECK((FromControllers(state, latches, owned).wButtons & XINPUT_GAMEPAD_Y) == 0);
    CHECK((FromControllers(state, latches, free).wButtons & XINPUT_GAMEPAD_Y) == 0);  // still the same press
    state.left.secondary = false;
    CHECK((FromControllers(state, latches, free).wButtons & XINPUT_GAMEPAD_Y) == 0);
    state.left.secondary = true;  // a new press without the mod's claim: the game's Y
    CHECK((FromControllers(state, latches, free).wButtons & XINPUT_GAMEPAD_Y) != 0);
    CHECK((FromControllers(state, latches, owned).wButtons & XINPUT_GAMEPAD_Y) != 0);  // claimed mid-press: stays the game's
    state.left.secondary = false;
    FromControllers(state, latches, owned);
    state.left.secondary = true;
    CHECK((FromControllers(state, latches, owned).wButtons & XINPUT_GAMEPAD_Y) == 0);
    // The flag round-trips; none sent (an older mod) leaves Y the game's.
    CHECK(FromFlags(-1.0f, 0.12f, 0.22f, ToFlags(owned)).modOwnsY);
    CHECK(!FromFlags(-1.0f, 0.12f, 0.22f, 0u).modOwnsY);
    CHECK((kFlagModOwnsY & (kRbSourceMask | kWheelStickMask | kFlagModCrouchClick | kFlagHandPowerWheel)) == 0);
    // ME1: B (kept from the game, meleeButton = 0) reaches the game as Y (its medi-gel) for a press begun with bAsGameY.
    Latches me1;
    Options medigel;
    medigel.meleeButton = false;
    medigel.modOwnsY = true;
    medigel.bAsGameY = true;
    mevr::vr::controllers::State b;
    b.right.secondary = true;
    XINPUT_GAMEPAD pad = FromControllers(b, me1, medigel);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_Y) != 0 && (pad.wButtons & XINPUT_GAMEPAD_B) == 0);
    b.right.secondary = false;
    FromControllers(b, me1, medigel);
    Options off = medigel;
    off.bAsGameY = false;
    b.right.secondary = true;
    CHECK((FromControllers(b, me1, off).wButtons & (XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_B)) == 0);
    CHECK(FromFlags(-1.0f, 0.12f, 0.22f, ToFlags(medigel)).bAsGameY);
    CHECK((kFlagBAsGameY & (kFlagModOwnsY | kRbSourceMask | kWheelStickMask | kFlagModCrouchClick)) == 0);
}

// The squad's power wheel at the right hand is open (Options::squadPowers, game/SquadPowerWheel, 2026-12-01): A is kept from the
// game for a press that began while it was open, to that press's release; the right stick reaches the game centred; the left
// trigger reaches it as nothing (no LT, no LB: the game's weapon wheel would pause the world under it).
void TestSquadPowersPad() {
    using namespace mevr::game::gamepad;
    mevr::vr::controllers::State state;
    state.active = true;
    Latches latches;
    Options open;
    open.squadPowers = true;
    open.leftTriggerShoulder = true;
    Options closed = open;
    closed.squadPowers = false;
    state.right.primary = true;  // A down while it's open: kept, even once it's closed, to the release
    CHECK((FromControllers(state, latches, open).wButtons & XINPUT_GAMEPAD_A) == 0);
    CHECK((FromControllers(state, latches, closed).wButtons & XINPUT_GAMEPAD_A) == 0);
    state.right.primary = false;
    FromControllers(state, latches, closed);
    state.right.primary = true;  // a new press with it closed: the game's A, to the end
    CHECK((FromControllers(state, latches, closed).wButtons & XINPUT_GAMEPAD_A) != 0);
    CHECK((FromControllers(state, latches, open).wButtons & XINPUT_GAMEPAD_A) != 0);
    state.right.primary = false;
    state.right.stickX = 0.9f;
    state.right.stickY = -0.6f;
    state.left.trigger = 1.0f;
    XINPUT_GAMEPAD pad = FromControllers(state, latches, open);
    CHECK(pad.sThumbRX == 0 && pad.sThumbRY == 0 && pad.bLeftTrigger == 0 && (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0);
    pad = FromControllers(state, latches, closed);
    CHECK(pad.sThumbRX != 0 && (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0);
    CHECK(FromFlags(-1.0f, 0.12f, 0.22f, ToFlags(open)).squadPowers);
    CHECK(!FromFlags(-1.0f, 0.12f, 0.22f, ToFlags(closed)).squadPowers);
    CHECK((kFlagSquadPowers & (kFlagBAsGameY | kFlagModOwnsY | kRbSourceMask | kWheelStickMask | kFlagModCrouchClick)) == 0);
}

// ---- The recenter that corrects a tilted base space (core/vr/Recenter) ----------------------------------
bool SameQuat(XrQuaternionf a, XrQuaternionf b) {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}
// The same rotation (q and -q alike).
bool NearQuat(XrQuaternionf a, XrQuaternionf b, double tolerance = 1e-4) {
    double const dot = std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
    return dot >= 1.0 - tolerance;
}

void TestRecenterTilt() {
    namespace rc = mevr::vr::recenter;
    rc::Settings const settings;  // 60 degrees, 1.5 s
    XrQuaternionf const identity{0.0f, 0.0f, 0.0f, 1.0f};

    // Level, and level turned: nothing to correct; upstream's yaw-only pose comes back bit for bit.
    rc::Tilt const level = rc::Measure(identity);
    CHECK(NearD(level.upAngleDeg, 0.0, 0.05) && NearD(level.rollDeg, 0.0, 0.05) && NearD(level.pitchDeg, 0.0, 0.05));
    XrQuaternionf const yaw = AxisAngle(0, 1, 0, 40);
    rc::Decision d = rc::Decide(yaw, yaw, settings, false, 10.0f);
    CHECK(d.kind == rc::Kind::YawOnly && SameQuat(d.orientation, yaw));

    // Rolled (positive = right ear down: about the forward, -Z) and pitched (about +X).
    rc::Tilt const rolled = rc::Measure(AxisAngle(0, 0, -1, 30));
    CHECK(NearD(rolled.rollDeg, 30.0, 0.05) && NearD(rolled.upAngleDeg, 30.0, 0.05) && NearD(rolled.pitchDeg, 0.0, 0.05));
    rc::Tilt const down = rc::Measure(AxisAngle(1, 0, 0, -70));
    CHECK(NearD(down.pitchDeg, -70.0, 0.05) && NearD(down.upAngleDeg, 70.0, 0.05) && NearD(down.rollDeg, 0.0, 0.05));
    rc::Tilt const straightDown = rc::Measure(AxisAngle(1, 0, 0, -90));
    CHECK(!straightDown.rollKnown && NearD(straightDown.upAngleDeg, 90.0, 0.05));
    // Yaw doesn't change any of them.
    rc::Tilt const turnedRolled = rc::Measure(rc::Compose(AxisAngle(0, 1, 0, 120), AxisAngle(0, 0, -1, 30)));
    CHECK(NearD(turnedRolled.rollDeg, 30.0, 0.05) && NearD(turnedRolled.upAngleDeg, 30.0, 0.05));

    // Upside down (SteamVR's bad start: the head rolled 180 degrees in the base space): corrected at once
    // on a recenter the player asks for, never on the automatic first one, never with the setting off.
    XrQuaternionf const upsideDown = rc::Compose(AxisAngle(0, 1, 0, 25), AxisAngle(0, 0, 1, 180));
    rc::Tilt const flipped = rc::Measure(upsideDown);
    CHECK(rc::UpsideDown(flipped) && NearD(flipped.upAngleDeg, 180.0, 0.05) && NearD(std::abs(flipped.rollDeg), 180.0, 0.05));
    d = rc::Decide(upsideDown, yaw, settings, false, 0.0f);
    CHECK(d.kind == rc::Kind::Corrected && NearQuat(d.orientation, upsideDown));
    // After it, the head sits level and straight ahead in the new app space (the app's orientation
    // undone: conj(app) * head).
    XrQuaternionf const app = d.orientation;
    XrQuaternionf const inApp = rc::Compose({-app.x, -app.y, -app.z, app.w}, upsideDown);
    CHECK(NearQuat(inApp, identity));
    // ...and a later head motion keeps its sense: nodding down in the room is nodding down in the app space.
    XrQuaternionf const nodInApp = rc::Compose({-app.x, -app.y, -app.z, app.w}, rc::Compose(upsideDown, AxisAngle(1, 0, 0, -20)));
    CHECK(NearD(rc::Measure(nodInApp).pitchDeg, -20.0, 0.05) && NearD(rc::Measure(nodInApp).rollDeg, 0.0, 0.05));
    CHECK(rc::Decide(upsideDown, yaw, settings, true, 10.0f).kind == rc::Kind::YawOnly);
    rc::Settings off = settings;
    off.tiltDeg = 0.0f;
    d = rc::Decide(upsideDown, yaw, off, false, 10.0f);
    CHECK(d.kind == rc::Kind::YawOnly && SameQuat(d.orientation, yaw));
    // Rolled past 90 on its side: the same.
    CHECK(rc::Decide(AxisAngle(0, 0, -1, 100), yaw, settings, false, 0.0f).kind == rc::Kind::Corrected);

    // Looking down 70 degrees: tilted past 60, but it's a glance at the hands until it has lasted.
    XrQuaternionf const lookDown = AxisAngle(1, 0, 0, -70);
    CHECK(rc::Tilted(rc::Measure(lookDown), settings) && !rc::UpsideDown(rc::Measure(lookDown)));
    CHECK(rc::Decide(lookDown, yaw, settings, false, 0.3f).kind == rc::Kind::YawOnly);
    CHECK(rc::Decide(lookDown, yaw, settings, false, 2.0f).kind == rc::Kind::Corrected);
    // 50 degrees down: never.
    CHECK(rc::Decide(AxisAngle(1, 0, 0, -50), yaw, settings, false, 30.0f).kind == rc::Kind::YawOnly);
    // Straight down (no roll to speak of): only when it has lasted.
    CHECK(rc::Decide(AxisAngle(1, 0, 0, -90), yaw, settings, false, 0.0f).kind == rc::Kind::YawOnly);

    // The watch: grows while tilted, shrinks three times as fast, a hitch counts as a quarter second.
    rc::TiltWatch watch;
    for (int i = 0; i < 20; ++i) {
        watch.Note(true, 0.1f);
    }
    CHECK(NearD(watch.Seconds(), 2.0, 1e-4));
    for (int i = 0; i < 5; ++i) {
        watch.Note(false, 0.1f);
    }
    CHECK(NearD(watch.Seconds(), 0.5, 1e-4));
    watch.Note(true, 5.0f);
    CHECK(NearD(watch.Seconds(), 0.75, 1e-4));
    watch.Note(false, 1.0f);
    CHECK(watch.Seconds() < 1e-6f);
}

// ---- Sights and scopes (core/vr/Sights) ------------------------------------------------------------------
void TestSightSettings() {
    namespace s = mevr::vr::sights;
    s::Gun const none;
    auto gun = s::ParseGun("scope 6", none);
    CHECK(gun && gun->kind == s::Kind::Scope && gun->zoom == 6.0f);
    gun = s::ParseGun(" Holo ", none);
    CHECK(gun && gun->kind == s::Kind::Holo && gun->zoom == 1.0f);
    gun = s::ParseGun("scope", s::Gun{s::Kind::Scope, 3.0f});
    CHECK(gun && gun->kind == s::Kind::Scope && gun->zoom == 3.0f);
    gun = s::ParseGun("scope", none);
    CHECK(gun && gun->zoom == 0.0f);  // the game's own magnification (research/21 section 16)
    gun = s::ParseGun("Scope Auto", s::Gun{s::Kind::Scope, 3.0f});
    CHECK(gun && gun->kind == s::Kind::Scope && gun->zoom == 0.0f);
    gun = s::ParseGun("scope", s::Gun{s::Kind::Scope, 0.0f});
    CHECK(gun && gun->zoom == 0.0f);
    CHECK(s::ParseGun("dot auto", none) == std::nullopt && s::ParseGun("scope x", none) == std::nullopt);
    gun = s::ParseGun("scope 40", none);
    CHECK(gun && gun->zoom == 12.0f);
    CHECK(s::ParseGun("dot 4", none) == std::nullopt);
    CHECK(s::ParseGun("laser", none) == std::nullopt);
    CHECK(s::ParseGun("", none) == std::nullopt);
    gun = s::ParseGun("none", s::Gun{s::Kind::Dot});
    CHECK(gun && gun->kind == s::Kind::None);
    // The assault rifle's low-power scope (research/21 section 14): decimals read. Its default is a red dot again (section
    // 15) that keeps the model's eyepiece radius for `scope 1.5`; the sniper's hides its glowing lens.
    gun = s::ParseGun("scope 1.5", s::Gun{s::Kind::Dot});
    CHECK(gun && gun->kind == s::Kind::Scope && gun->zoom == 1.5f);
    s::Settings const defaults;
    CHECK(defaults.guns[2].kind == s::Kind::Dot && defaults.guns[2].lens == 0.0f && defaults.guns[2].hide.empty());
    gun = s::ParseGun("scope 1.5", defaults.guns[2]);
    CHECK(gun && gun->kind == s::Kind::Scope && gun->zoom == 1.5f && gun->lens == 0.0f);
    CHECK(defaults.ads && defaults.adsReachM == 0.55f && defaults.scopeAdsPullMaxM == 0.35f && defaults.scopePullMaxM == 0.15f);
    // The one-time move back (section 15): exactly section 14's `scope 1.5` becomes dot; anything else is the player's.
    CHECK(s::MigrateAssaultRifle("scope 1.5") == std::optional<std::string>("dot"));
    CHECK(s::MigrateAssaultRifle(" Scope  1.50 ") == std::optional<std::string>("dot"));
    CHECK(!s::MigrateAssaultRifle("scope 2") && !s::MigrateAssaultRifle("scope") && !s::MigrateAssaultRifle("dot") &&
          !s::MigrateAssaultRifle("holo") && !s::MigrateAssaultRifle("none") && !s::MigrateAssaultRifle("scope 1.5 x") &&
          !s::MigrateAssaultRifle(""));
    // Since section 16 the sniper rifle's zoom, eyepieces and hidden part are the game's model's own ("auto"); a model we don't
    // know falls back to lensUnits and, on a sniper rifle, Scope_Lens. The reticle is the duplex (the owner, 2026-11-04: the
    // game's own scope view can't load yet, its textures freed).
    CHECK(defaults.guns[3].kind == s::Kind::Scope && defaults.guns[3].zoom == 0.0f && defaults.guns[3].hide == "auto");
    CHECK(defaults.scopeReticle == s::ScopeReticle::Duplex && defaults.zoomStick);
    CHECK(s::LensUnits(defaults, 2) == defaults.lensUnits && s::LensUnits(defaults, 3) == defaults.lensUnits &&
          s::LensUnits(defaults, 0) == defaults.lensUnits);
    gun = s::ParseGun("dot", defaults.guns[3]);  // a parsed kind keeps the gun's lens and hide list
    CHECK(gun && gun->kind == s::Kind::Dot && gun->hide == "auto" && gun->lens == 0.0f);
    CHECK(s::ParseScopeReticle("Game") == s::ScopeReticle::Game && s::ParseScopeReticle("duplex") == s::ScopeReticle::Duplex);
    CHECK(s::ParseBoneList(" Scope_Lens, Scope_Glow;scope_lens ") == std::vector<std::string>({"Scope_Lens", "Scope_Glow"}));
    CHECK(s::ParseBoneList("none").empty() && s::ParseBoneList("").empty());
    CHECK(s::IsEyepieceName("Scope_Eye") && s::IsEyepieceName("rear_sight") && !s::IsEyepieceName("Scope") &&
          !s::IsEyepieceName("Scope_Lens") && !s::IsEyepieceName("socket Scope_Eye") && !s::IsEyepieceName("Eye_L"));
    CHECK(s::HousingToEyepiece(2) > 0.0f && s::HousingToEyepiece(-1) == 0.0f);
    // The parts to hide: found by name (case aside), never the root, the sight's bone or what it hangs on.
    std::vector<std::string> const bones{"Root", "Body", "Scope_Lens", "Scope_Eye", "Scope", "socket Flash_1"};
    std::vector<int> const parents{-1, 0, 1, 1, 1, -1};
    std::vector<std::string> const wanted{"scope_lens", "Body", "Root", "Missing", "Scope_Eye", "socket Flash_1"};
    s::HideChoice const choice = s::PartsToHide(bones, parents, std::size_t{3}, wanted);
    CHECK(choice.bones == std::vector<std::size_t>({2}));
    CHECK(choice.skipped.size() == 5 && choice.skipped[0] == "Body (the sight hangs on it)" && choice.skipped[1] == "Root (the model's root)" &&
          choice.skipped[2] == "Missing (not on this model)" && choice.skipped[3] == "Scope_Eye (the sight's own bone)" &&
          choice.skipped[4] == "socket Flash_1 (not on this model)");
    CHECK(s::PartsToHide(bones, parents, std::nullopt, std::vector<std::string>{"Body", "Scope"}).bones == std::vector<std::size_t>({1, 4}));

    s::Gun place;
    CHECK(s::ParsePlace("30, 6", place) && !place.autoPlace && place.back == 30.0f && place.height == 6.0f);
    CHECK(s::ParsePlace("auto", place) && place.autoPlace);
    CHECK(!s::ParsePlace("30", place) && !s::ParsePlace("a, b", place));

    CHECK(s::ParseColor("#00ff00") == 0x00FF00u && s::ParseColor("FF3020") == 0xFF3020u && s::ParseColor("0x123456") == 0x123456u);
    CHECK(s::ParseColor("green") == 0x30FF40u && s::ParseColor("12345") == std::nullopt && s::ParseColor("zzzzzz") == std::nullopt);
    CHECK(s::ParseScopeReticle("mil-dot") == s::ScopeReticle::MilDot && s::ParseScopeReticle("x") == std::nullopt);

    // Auto placement: a share of the gun's muzzle-to-grip length, a typical one when it's unknown.
    s::Gun const placed = s::AutoPlace(0, s::Gun{s::Kind::Dot}, 27.2f);
    CHECK(NearD(placed.back, 0.75 * 27.2, 1e-4) && placed.height > 0.0f);
    CHECK(NearD(s::AutoPlace(3, s::Gun{s::Kind::Scope, 4.0f}, 0.0f).back, 1.05 * 55.0, 1e-4));
    s::Gun fixed{s::Kind::Holo};
    fixed.autoPlace = false;
    fixed.back = 12.0f;
    CHECK(s::AutoPlace(2, fixed, 39.0f).back == 12.0f);
}

// The game's own optics (research/21 section 16): the rifles' measured eyepieces, the hidden parts, the magnifications from
// the weapons' AimModes, the stick's flick between them.
void TestSightGameOptics() {
    namespace s = mevr::vr::sights;
    auto const snpa = s::OpticFor("wpn_snpa_mdl");  // the mesh's name, case aside
    CHECK(snpa && std::string(snpa->bone) == "Scope_Eye" && snpa->back > 13.0f && snpa->back < 14.0f && snpa->up < 0.0f &&
          snpa->lens > 2.0f && snpa->lens < 2.2f);
    auto const snpb = s::OpticFor("WPN_SNPb_MDL_1a");
    CHECK(snpb && std::string(snpb->bone) == "Scope_Rear" && snpb->lens == 1.7f && std::string(snpb->hide).empty());
    CHECK(s::OpticFor("WPN_ASLa_MDL") && s::OpticFor("WPN_ASLb_MDL") && !s::OpticFor("WPN_PSTa_MDL") && !s::OpticFor("") &&
          !s::OpticFor("WPN_SNPa_MDL_x"));
    // The section-14 eyepiece on SNPa: 59.2 units behind the muzzle at the bone; the glass 72.7, 6 behind the grip (66.6).
    CHECK(NearD(59.2 + snpa->back, 72.7, 0.1));
    // The parts to hide: the model's own for "auto", Scope_Lens on a sniper we don't know, the list as written otherwise.
    CHECK(s::HideList("auto", snpa, 3) == std::vector<std::string>({"Scope_Lens"}));
    CHECK(s::HideList("Auto", snpb, 3).empty());
    CHECK(s::HideList("auto", std::nullopt, 3) == std::vector<std::string>({"Scope_Lens"}) && s::HideList("auto", std::nullopt, 2).empty());
    CHECK(s::HideList("Scope_Mid, Scope_Forward", snpb, 3) == std::vector<std::string>({"Scope_Mid", "Scope_Forward"}));
    CHECK(s::HideList("none", snpa, 3).empty());

    // The magnifications: tan(35) / tan(ZoomFOV / 2) against the 70-degree combat camera.
    CHECK(NearD(s::ZoomFromFov(22.6f), 3.504, 0.005) && NearD(s::ZoomFromFov(11.4f), 7.015, 0.01));
    CHECK(NearD(s::ZoomFromFov(23.9f), 3.308, 0.005) && NearD(s::ZoomFromFov(12.1f), 6.606, 0.01));
    CHECK(NearD(s::ZoomFromFov(39.6f), 1.945, 0.005) && s::ZoomFromFov(70.0f) == 1.0f);
    CHECK(s::ZoomFromFov(0.0f) == 0.0f && s::ZoomFromFov(90.0f) == 0.0f && s::ZoomFromFov(std::nanf("")) == 0.0f &&
          s::ZoomFromFov(0.5f) == 0.0f);
    s::GameZoom sniper;
    s::AddAimMode(sniper, 22.6f, true);
    s::AddAimMode(sniper, 11.4f, true);
    CHECK(sniper.count == 2 && sniper.unscoped == 0 && NearD(s::ZoomAt(sniper, 0), 3.504, 0.005) && NearD(s::ZoomAt(sniper, 1), 7.015, 0.01));
    CHECK(s::ZoomAt(sniper, 5) == s::ZoomAt(sniper, 1) && s::ZoomAt(sniper, -1) == s::ZoomAt(sniper, 0));
    s::GameZoom rifle;
    s::AddAimMode(rifle, 39.6f, false);
    s::AddAimMode(rifle, 0.0f, true);  // implausible: skipped
    CHECK(rifle.count == 0 && rifle.unscoped == 1 && s::ZoomAt(rifle, 0) == 0.0f);
    s::GameZoom many;
    for (int i = 0; i < 6; ++i) {
        s::AddAimMode(many, 20.0f, true);
    }
    CHECK(many.count == 4);

    // The flick: one step per push past 0.7, nothing again until the stick is back inside 0.3.
    s::ZoomFlick flick;
    CHECK(flick.Update(0.5f) == 0 && flick.Update(0.8f) == 1 && flick.Update(0.95f) == 0 && flick.Update(0.5f) == 0);
    CHECK(flick.Update(0.2f) == 0 && flick.Update(-0.9f) == -1 && flick.Update(-1.0f) == 0 && flick.Update(0.0f) == 0);
    CHECK(flick.Update(0.75f) == 1 && flick.Update(std::nanf("")) == 0);
    flick.Reset();
    CHECK(flick.Update(-0.8f) == -1);
}

// The game's scope view (research/21 section 16, vr::scope_art): the layout's maps, the layers' framing.
void TestScopeArt() {
    namespace art = mevr::vr::scope_art;
    CHECK(art::Pieces().size() == 11);
    int reticle = 0;
    int tube = 0;
    for (art::Piece const& p : art::Pieces()) {
        (p.layer == art::Layer::Reticle ? reticle : tube) += 1;
        CHECK((p.layer == art::Layer::Reticle) == (p.texture == art::Texture::I4E));
        // Each piece's map round trip: a texel inside its clip -> the movie's pixels -> the layer's uv -> the texture's uv.
        art::Map m{};
        CHECK(art::LayerToTexture(p, m));
        art::TextureInfo const& info = art::Info(p.texture);
        float const tu = 0.5f * (p.clip[0] + p.clip[2]);
        float const tv = 0.5f * (p.clip[1] + p.clip[3]);
        float const x = p.map[0] * tu + p.map[2] * tv + p.map[4];
        float const y = p.map[1] * tu + p.map[3] * tv + p.map[5];
        art::Point const o = art::Origin(p.layer);
        float const U = 0.5f + (x - o.x) / art::kLayerSpan;
        float const V = 0.5f + (y - o.y) / art::kLayerSpan;
        CHECK(NearD(m.u[0] * U + m.u[1] * V + m.u[2], tu / static_cast<float>(info.width), 1e-4));
        CHECK(NearD(m.v[0] * U + m.v[1] * V + m.v[2], tv / static_cast<float>(info.height), 1e-4));
        CHECK(m.clip[0] >= 0.0f && m.clip[2] <= 1.0f && m.clip[0] < m.clip[2] && m.clip[1] < m.clip[3]);
    }
    CHECK(reticle == 9 && tube == 2 && reticle <= art::kMaxPiecesPerLayer && tube <= art::kMaxPiecesPerLayer);
    // The mirrored stems: one map is the other reflected about the reticle's axis (x = 0 in the movie).
    auto const pieces = art::Pieces();
    CHECK(pieces[3].map[0] == -pieces[4].map[0] && pieces[3].map[4] == -pieces[4].map[4]);
    // A picture point: the origin in the middle of the layer, its edge (r = 1) on the texture's edge, y up.
    art::Point const c = art::PictureToLayer(0.0f, 0.0f);
    art::Point const edge = art::PictureToLayer(1.0f, 1.0f);
    CHECK(NearD(c.x, 0.5, 1e-6) && NearD(c.y, 0.5, 1e-6) && NearD(edge.x, 1.0, 1e-5) && NearD(edge.y, 0.0, 1e-5));
    // The field fills 0.89 of the picture: the game's clear disc (223 movie pixels) inside the 251-pixel picture radius.
    CHECK(NearD(art::kFieldRadius / art::kPictureRadius, art::kFieldShare, 1e-5) && art::kPictureRadius > 240.0f);
    CHECK(std::string(art::Info(art::Texture::I41).name) == "Reticule_I41" && art::Info(9).width == art::Info(0).width);
}

void TestSightGeometry() {
    namespace s = mevr::vr::sights;
    using mevr::vr::overlay::Rotate;
    XrVector3f const muzzle{0.0f, 0.0f, -1.0f};
    XrVector3f const barrel{0.0f, 0.0f, -1.0f};
    XrVector3f const up{0.0f, 1.0f, 0.0f};
    // The sight 0.3 m behind the muzzle and 5 cm over the bore.
    XrVector3f const center = s::Place(muzzle, barrel, up, 0.3f, 0.05f);
    CHECK(NearXr(center, {0.0f, 0.05f, -0.7f}));
    // The gun's top: the controller's up made perpendicular to the barrel.
    auto const top = s::TopOf(barrel, {0.1f, 1.0f, 0.3f});
    CHECK(top && NearD(top->z, 0.0, 1e-5) && NearD(top->x * top->x + top->y * top->y, 1.0, 1e-5));
    CHECK(!s::TopOf(barrel, {0.0f, 0.0f, 2.0f}));
    // Zeroing: parallel without, down onto the shot's line at the zero.
    CHECK(NearXr(s::Zeroed(center, muzzle, barrel, 0.0f), barrel));
    XrVector3f const zeroed = s::Zeroed(center, muzzle, barrel, 10.0f);
    CHECK(zeroed.y < 0.0f && NearD(zeroed.y / -zeroed.z, -0.05 / 10.3, 1e-4));

    // An eye 10 cm behind the sight, 1 cm to the right of its line.
    s::Line const line = s::EyeLine({0.01f, 0.05f, -0.6f}, center, barrel, up);
    CHECK(NearD(line.along, 0.1, 1e-5) && NearD(line.lateral, 0.01, 1e-5) && NearD(line.x, 0.01, 1e-5) && NearD(line.y, 0.0, 1e-5));
    // In front of the sight: negative along.
    CHECK(s::EyeLine({0.0f, 0.05f, -0.9f}, center, barrel, up).along < 0.0f);

    // Looking through a 2 cm window: on inside it, kept to 2.5 cm, off beyond, back on only inside 2 cm.
    s::Looking looking;
    auto at = [](float lateral, float along) {
        s::Line l;
        l.lateral = lateral;
        l.along = along;
        return l;
    };
    CHECK(looking.Update(at(0.019f, 0.1f), 0.02f, 0.02f, 1.0f));
    CHECK(looking.Update(at(0.024f, 0.1f), 0.02f, 0.02f, 1.0f));
    CHECK(!looking.Update(at(0.026f, 0.1f), 0.02f, 0.02f, 1.0f));
    CHECK(!looking.Update(at(0.022f, 0.1f), 0.02f, 0.02f, 1.0f));
    CHECK(!looking.Update(at(0.01f, 0.01f), 0.02f, 0.02f, 1.0f));  // too close
    CHECK(!looking.Update(at(0.01f, 1.5f), 0.02f, 0.02f, 1.0f));   // too far
    CHECK(looking.Update(at(0.01f, 0.5f), 0.02f, 0.02f, 1.0f));

    // Which eye aims through a scope (box 4 cm): the nearer one; the current one kept unless clearly worse.
    s::Line lines[2] = {at(0.07f, 0.1f), at(0.01f, 0.1f)};
    CHECK(s::AimingEye(lines, 0.04f, 0.01f, 0.6f, -1) == 1);
    lines[1] = at(0.045f, 0.1f);
    CHECK(s::AimingEye(lines, 0.04f, 0.01f, 0.6f, 1) == 1);   // kept within 1.25 box
    CHECK(s::AimingEye(lines, 0.04f, 0.01f, 0.6f, -1) == -1); // but not taken there
    lines[0] = at(0.005f, 0.1f);
    CHECK(s::AimingEye(lines, 0.04f, 0.01f, 0.6f, 1) == 0);   // the other is clearly nearer
    lines[0] = at(0.035f, 0.1f);
    lines[1] = at(0.04f, 0.1f);
    CHECK(s::AimingEye(lines, 0.04f, 0.01f, 0.6f, 1) == 1);   // nearer, but not clearly

    // The collimated reticle: 100 m out along the line, facing back, 1 degree across.
    s::Quad const reticle = s::Reticle({0.0f, 0.0f, 0.0f}, barrel, up, 100.0f, static_cast<float>(std::numbers::pi / 180.0));
    CHECK(NearXr(reticle.pose.position, {0.0f, 0.0f, -100.0f}) && NearD(reticle.size, 200.0 * std::tan(std::numbers::pi / 360.0), 1e-3));
    CHECK(NearXr(Rotate(reticle.pose.orientation, {0.0f, 0.0f, 1.0f}), {0.0f, 0.0f, 1.0f}) &&
        NearXr(Rotate(reticle.pose.orientation, {0.0f, 1.0f, 0.0f}), up));
    s::Quad const disc = s::Disc(center, barrel, up, 0.02f);
    CHECK(NearXr(disc.pose.position, center) && NearD(disc.size, 0.04, 1e-6));
}

void TestScopeMapping() {
    namespace s = mevr::vr::sights;
    XrVector3f const axis{0.0f, 0.0f, -1.0f};
    XrVector3f const up{0.0f, 1.0f, 0.0f};
    auto const lens = s::MakeLens({0.0f, 0.0f, -0.1f}, axis, up, 0.02f);
    CHECK(lens && NearXr(lens->right, {1.0f, 0.0f, 0.0f}));
    if (!lens) {
        return;
    }
    // An eye 10 cm behind the eyepiece, on its line.
    auto view = s::View(*lens, {0.0f, 0.0f, 0.0f}, 0.1f);
    CHECK(view && NearD(view->along, 0.1, 1e-6) && NearD(view->qx, 0.0, 1e-6) && view->pupil == 1.0f);
    if (!view) {
        return;
    }
    // Zoom 1: a lens point shows what's behind it (the direction from the eye to it).
    CHECK(NearXr(s::LensDirection(*lens, *view, 1.0f, 0.0f, 1.0f), {0.02f, 0.0f, -0.1f}));
    CHECK(NearXr(s::LensDirection(*lens, *view, 0.0f, -1.0f, 1.0f), {0.0f, -0.02f, -0.1f}));
    // Zoom 4: the angle off the line (its tangent) is a quarter; the centre stays on the line.
    CHECK(NearXr(s::LensDirection(*lens, *view, 1.0f, 0.0f, 4.0f), {0.005f, 0.0f, -0.1f}));
    CHECK(NearXr(s::LensDirection(*lens, *view, 0.0f, 0.0f, 4.0f), {0.0f, 0.0f, -0.1f}));
    // An eye 1 cm off to the right: the line through it meets the lens half a radius right, and that
    // point shows straight along the sight line (collimated: the reticle there stays on target).
    auto const off = s::View(*lens, {0.01f, 0.0f, 0.0f}, 0.1f);
    CHECK(off && NearD(off->qx, 0.5, 1e-5) && NearD(off->qy, 0.0, 1e-5));
    if (off) {
        CHECK(NearXr(s::LensDirection(*lens, *off, 0.5f, 0.0f, 4.0f), {0.0f, 0.0f, -0.1f}));
    }
    // Eye relief: full up to 1.5 reliefs, then shrinking, none past 6.
    auto const back = s::View(*lens, {0.0f, 0.0f, 0.2f}, 0.1f);  // 0.3 m back
    CHECK(back && NearD(back->pupil, 0.5, 1e-5));
    CHECK(!s::View(*lens, {0.0f, 0.0f, 0.6f}, 0.1f));    // 0.7 m back
    CHECK(!s::View(*lens, {0.0f, 0.0f, -0.12f}, 0.1f));  // in front of the eyepiece

    // Where the magnified direction lands: 40 m out along the axis, then into an eye image.
    XrVector3f const point = s::FocusPoint({0.0f, 0.0f, 0.0f}, s::LensDirection(*lens, *view, 1.0f, 0.0f, 4.0f), axis, 40.0f);
    CHECK(NearXr(point, {2.0f, 0.0f, -40.0f}, 1e-3));
    XrPosef const eye{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    XrFovf const fov{-0.7853982f, 0.7853982f, 0.7853982f, -0.7853982f};
    float u = 0.0f;
    float v = 0.0f;
    CHECK(s::Project(eye, fov, {0.0f, 0.0f, -10.0f}, u, v) && NearD(u, 0.5, 1e-5) && NearD(v, 0.5, 1e-5));
    CHECK(s::Project(eye, fov, {10.0f, 0.0f, -10.0f}, u, v) && NearD(u, 1.0, 1e-4));
    CHECK(s::Project(eye, fov, {0.0f, 10.0f, -10.0f}, u, v) && NearD(v, 0.0, 1e-4));
    CHECK(!s::Project(eye, fov, {0.0f, 0.0f, 1.0f}, u, v));
    // Turned 90 degrees left, the image's centre looks along -X.
    XrPosef const turned{AxisAngle(0, 1, 0, 90), {0.0f, 0.0f, 0.0f}};
    CHECK(s::Project(turned, fov, {-10.0f, 0.0f, 0.0f}, u, v) && NearD(u, 0.5, 1e-4) && NearD(v, 0.5, 1e-4));
    // The other eye (6.4 cm left) as the source: something at the focus distance on the sight line lands
    // exactly where that eye sees it, so the lens centre shows it whichever eye's image is magnified.
    XrPosef const left{{0.0f, 0.0f, 0.0f, 1.0f}, {-0.064f, 0.0f, 0.0f}};
    XrVector3f const onLine = s::FocusPoint({0.0f, 0.0f, 0.0f}, s::LensDirection(*lens, *view, 0.0f, 0.0f, 4.0f), axis, 40.0f);
    CHECK(NearXr(onLine, {0.0f, 0.0f, -40.0f}, 1e-4));
    CHECK(s::Project(left, fov, onLine, u, v) && NearD(u, 0.5 + 0.5 * 0.064 / 40.0, 1e-5) && NearD(v, 0.5, 1e-5));
}

// Shots that converge on the sight line, the red-dot defaults, the sight on the model
// (core/vr/Sights, research/21 sections 10-11).
void TestSightShots() {
    namespace s = mevr::vr::sights;
    constexpr double kDeg = std::numbers::pi / 180.0;
    // The defaults: a red dot on the pistol, the shotgun and the assault rifle (again since section 15), a scope on the
    // sniper rifle, an eye box twice the window.
    s::Settings const defaults;
    CHECK(defaults.guns[0].kind == s::Kind::Dot && defaults.guns[1].kind == s::Kind::Dot && defaults.guns[2].kind == s::Kind::Dot &&
          defaults.guns[3].kind == s::Kind::Scope);
    CHECK(defaults.eyeBoxUnits > defaults.windowUnits && defaults.converge);

    // Shots converge on what the sight line hits: the sight 30 units behind the muzzle and 6 above, its line along
    // the barrel; a wall 1000 units past the sight: the shot climbs 6 units over 970.
    XrVector3f const sight{0.0f, 6.0f, 30.0f};
    XrVector3f const axis{0.0f, 0.0f, -1.0f};
    XrVector3f const shot = s::ConvergedShot(sight, axis, 1000.0f);
    CHECK(NearD(shot.y / -shot.z, 6.0 / 970.0, 1e-5) && NearD(shot.x, 0.0, 1e-6));
    CHECK(NearD(s::AngleDeg(shot, axis), std::atan(6.0 / 970.0) / kDeg, 1e-3));
    // It reaches the sight line's point there.
    double const t = 970.0 / -shot.z;
    CHECK(NearD(shot.y * t, 6.0, 1e-3));
    // Nothing hit (the trace's end, 300 m): nearly parallel. No distance: along the line.
    CHECK(s::AngleDeg(s::ConvergedShot(sight, axis, 30000.0f), axis) < 0.012f);
    CHECK(NearXr(s::ConvergedShot(sight, axis, 0.0f), axis) && NearXr(s::ConvergedShot(sight, {0.0f, 0.0f, -3.0f}, -1.0f), axis));
    // A wall right at the sight (20 units past it, 10 behind the muzzle), or closer than 20 units past the muzzle:
    // parallel, not bent backward or steeply.
    CHECK(NearXr(s::ConvergedShot(sight, axis, 20.0f, 20.0f), axis) && NearXr(s::ConvergedShot(sight, axis, 45.0f, 20.0f), axis));
    CHECK(!NearXr(s::ConvergedShot(sight, axis, 60.0f, 20.0f), axis));
    CHECK(NearD(s::AngleDeg({1.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f}), 90.0, 1e-4) && s::AngleDeg({}, axis) == 180.0f);

    // The sight on the model: a scope's eyepiece a lens radius under the model's top, a dot's window just above it.
    CHECK(s::HeightOnModel(s::Kind::Scope, 9.0f, 2.0f) == 7.0f);
    CHECK(s::HeightOnModel(s::Kind::Dot, 4.0f, 3.0f) == 5.0f);
    CHECK(s::HeightOnModel(s::Kind::Scope, 1.5f, 2.0f) == 1.0f);  // never below the bore
    CHECK(!s::HeightOnModel(s::Kind::Dot, 0.2f, 3.0f) && !s::HeightOnModel(s::Kind::Dot, 45.0f, 3.0f) &&
        !s::HeightOnModel(s::Kind::None, 5.0f, 3.0f));

    // research/21 section 13: the sniper rifle's bones (log 2026-10-25 18:27:56): the scope's picture goes on the eyepiece
    // bone, not the front lens; a dot takes the first sight-named bone; sockets never; nothing named: none.
    std::vector<std::string> const sniper{"Root", "Top_Gun", "handle", "Scope_Lens", "Scope_Eye", "Butt", "socket Flash_1"};
    CHECK(s::SightBone(s::Kind::Scope, sniper) == std::optional<std::size_t>(4));
    CHECK(s::SightBone(s::Kind::Dot, sniper) == std::optional<std::size_t>(3));
    std::vector<std::string> const rifle{"Root", "Butt", "handle", "Scope", "Upper_Rear"};
    CHECK(s::SightBone(s::Kind::Dot, rifle) == std::optional<std::size_t>(3) && s::SightBone(s::Kind::Scope, rifle) == std::optional<std::size_t>(3));
    std::vector<std::string> const pistol{"Root", "Guard", "Barrel_updown", "socket Sight_Flash"};
    CHECK(!s::SightBone(s::Kind::Dot, pistol));
    // The model's top from its bones (the pistol's, 2026-10-25: the bounds said 15.1): squash bones far to the side and
    // points behind the gun's back end don't count.
    std::vector<s::ModelPoint> const pistolBones{{27.2f, 0.9f, 0.5f}, {17.7f, -5.4f, -3.2f}, {18.3f, 2.7f, 1.6f}, {34.3f, 2.2f, 1.3f},
        {27.1f, 9.5f, -17.8f}, {200.0f, 12.0f, 0.0f}};
    CHECK(NearD(s::ModelTop(pistolBones, 27.2f).value_or(0.0f), 2.7, 1e-6));
    CHECK(!s::ModelTop(std::vector<s::ModelPoint>{{10.0f, 0.2f, 0.0f}, {5.0f, -3.0f, 0.0f}}, 30.0f));
    // A place with a side, and a set place with three numbers.
    XrVector3f const placed = s::Place({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, 0.4f, 0.05f, 0.02f);
    CHECK(NearXr(placed, {0.02f, 0.05f, 0.4f}));
    s::Gun place3;
    CHECK(s::ParsePlace("59, 7, 1.5", place3) && !place3.autoPlace && place3.side == 1.5f && place3.height == 7.0f);
    CHECK(s::ParsePlace("30, 6", place3) && place3.side == 0.0f);
}

// The scope's virtual eyepiece (research/21 section 13): the picture keeps its apparent size from 25 to 60 cm behind the
// eyepiece, the magnification stays true across it, the shadow comes in with the eye off the line, and it fades past
// its range.
// A red dot seen through the game's solid housing (research/21 section 17): the window at 1x, and the dot's eye kept
// through a dropout.
void TestSightWindow() {
    namespace s = mevr::vr::sights;
    // The assault rifle's housing: a 3 cm window 0.3 m ahead of the eye, the gun pointing along -Z.
    auto const lens = s::MakeLens({0.0f, 0.0f, -0.3f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, 0.03f);
    CHECK(lens.has_value());
    if (!lens) {
        return;
    }
    // Wherever the eye is behind it, each point of the window shows its own direction from the eye: 1x, no shadow.
    for (XrVector3f const eye : {XrVector3f{0.0f, 0.0f, 0.0f}, XrVector3f{0.02f, -0.01f, 0.05f}, XrVector3f{-0.05f, 0.03f, 0.4f}}) {
        auto const view = s::WindowView(*lens, eye, 0.02f, 1.0f);
        CHECK(view.has_value());
        if (!view) {
            continue;
        }
        CHECK(view->fade == 1.0f && view->px == 0.0f && view->py == 0.0f && view->pupil >= 2.0f);
        for (auto const& [x, y] : {std::pair{0.0f, 0.0f}, std::pair{0.9f, 0.0f}, std::pair{-0.5f, 0.7f}}) {
            XrVector3f const d = s::LensDirection(*lens, *view, x, y, 1.0f);
            XrVector3f const point{lens->center.x + (lens->right.x * x + lens->up.x * y) * lens->radius,
                lens->center.y + (lens->right.y * x + lens->up.y * y) * lens->radius,
                lens->center.z + (lens->right.z * x + lens->up.z * y) * lens->radius};
            CHECK(NearX(d, {point.x - eye.x, point.y - eye.y, point.z - eye.z}, 1e-5));
        }
    }
    CHECK(!s::WindowView(*lens, {0.0f, 0.0f, -0.31f}, 0.02f, 1.0f));  // in front of the window
    CHECK(!s::WindowView(*lens, {0.0f, 0.0f, 0.75f}, 0.02f, 1.0f));   // 1.05 m back
    // A raised gun's dot (research/21 section 22): the nearer eye however far off the line, kept unless the other is 2 cm
    // nearer; an eye too far back or past the floor doesn't count.
    {
        s::Line ls[2];
        ls[0].lateral = 0.30f;
        ls[0].along = 0.3f;
        ls[1].lateral = 0.25f;
        ls[1].along = 0.3f;
        CHECK(s::NearestEye(ls, -0.08f, 1.2f, -1, 0.02f) == 1);
        CHECK(s::NearestEye(ls, -0.08f, 1.2f, 0, 0.02f) == 1);   // 5 cm nearer: it switches
        ls[1].lateral = 0.29f;
        CHECK(s::NearestEye(ls, -0.08f, 1.2f, 0, 0.02f) == 0);   // 1 cm nearer: kept
        ls[0].along = 1.5f;
        CHECK(s::NearestEye(ls, -0.08f, 1.2f, 0, 0.02f) == 1);   // the current eye too far back
        ls[1].along = -0.2f;
        CHECK(s::NearestEye(ls, -0.08f, 1.2f, 0, 0.02f) == -1);
    }
    // The dot kept inside its window (research/21 section 21): on the line the true dot; 8 cm off, the dot where the eye's
    // ray crosses the window at 0.8 of its radius, toward the true dot's side; past the window the true dot.
    {
        XrVector3f const c{0.0f, 0.0f, -0.3f};
        XrVector3f const ax{0.0f, 0.0f, -1.0f};
        XrVector3f const upv{0.0f, 1.0f, 0.0f};
        float const size = 0.75f * 3.14159265f / 180.0f;
        bool clamped = true;
        s::Quad const onLine = s::ReticleInWindow(c, ax, upv, 0.03f, {0.0f, 0.0f, 0.0f}, 50.0f, size, 0.8f, &clamped);
        s::Quad const truth = s::Reticle(c, ax, upv, 50.0f, size);
        CHECK(!clamped && NearX(onLine.pose.position, truth.pose.position, 1e-4));
        XrVector3f const eye{0.08f, 0.0f, 0.0f};
        s::Quad const kept = s::ReticleInWindow(c, ax, upv, 0.03f, eye, 50.0f, size, 0.8f, &clamped);
        XrVector3f const d{kept.pose.position.x - eye.x, kept.pose.position.y - eye.y, kept.pose.position.z - eye.z};
        float const t = (c.z - eye.z) / d.z;  // where the ray to the dot crosses the window's plane
        CHECK(clamped && std::abs(eye.x + d.x * t - 0.024f) < 1e-4f && std::abs(eye.y + d.y * t) < 1e-4f);
        CHECK(std::abs(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z) - 50.0f) < 1e-2f && std::abs(kept.size - truth.size) < 1e-4f);
        s::Quad const past = s::ReticleInWindow(c, ax, upv, 0.03f, {0.08f, 0.0f, -0.35f}, 50.0f, size, 0.8f, &clamped);
        CHECK(!clamped && NearX(past.pose.position, truth.pose.position, 1e-4));
    }
    // The dot past its window (the gun pulled into the shoulder, research/21 section 19): an eye up to 8 cm past still aims,
    // kept a little further with the hysteresis, never 10 cm past.
    {
        s::Line past[2];
        past[0].lateral = 0.05f;
        past[0].along = 0.1f;
        past[1].lateral = 0.01f;
        past[1].along = -0.05f;
        CHECK(s::AimingEye(past, 0.06f, -0.08f, 1.0f, -1) == 1);
        CHECK(s::AimingEye(past, 0.06f, 0.02f, 1.0f, -1) == 0);  // the old floor: only the other eye
        past[1].along = -0.09f;
        CHECK(s::AimingEye(past, 0.06f, -0.08f, 1.0f, 1) == 1);   // kept (to -0.096)
        past[1].along = -0.10f;
        CHECK(s::AimingEye(past, 0.06f, -0.08f, 1.0f, 1) == 0);
        past[0].along = past[1].along = 0.017f;
        CHECK(s::AimingEye(past, 0.06f, 0.02f, 1.0f, 1) == 1);    // a positive floor's hysteresis as before (to 0.016)
        past[0].along = past[1].along = 0.015f;
        CHECK(s::AimingEye(past, 0.06f, 0.02f, 1.0f, 1) == -1);
    }
    // The dot's eye through a dropout: a one-tick jump of the drawn gun (the session's 0.58 m sample) keeps it, 120 ms not.
    s::EyeHold hold;
    CHECK(hold.Update(1, 1000) == 1);
    CHECK(hold.Update(-1, 1011) == 1);
    CHECK(hold.Update(-1, 1100) == 1);
    CHECK(hold.Update(1, 1105) == 1 && hold.Bridged() == 1);
    CHECK(hold.Update(-1, 1110) == 1);
    CHECK(hold.Update(-1, 1225) == -1);
    CHECK(hold.Update(-1, 1230) == -1);
    CHECK(hold.Update(0, 1240) == 0);  // the other eye takes it at once
    CHECK(hold.Update(-1, 1250) == 0 && hold.Bridged() == 1);
    hold.Reset();
    CHECK(hold.Update(-1, 1260) == -1);
    CHECK(hold.Update(1, 2000) == 1);
    CHECK(hold.Update(-1, 1990) == -1);  // a clock that went back holds nothing
    // A dot doesn't slide toward the eye by default; scopes still do.
    s::Assist const assist;
    CHECK(assist.dotMaxShiftM == 0.0f && assist.maxShiftM > 0.0f);
    CHECK(s::Settings{}.dotWindow);
}

void TestSightVirtualEyepiece() {
    namespace s = mevr::vr::sights;
    auto const lens = s::MakeLens({0.0f, 0.0f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, 0.02f);
    CHECK(lens.has_value());
    if (!lens) {
        return;
    }
    s::Eyepiece const ep{22.0f, 0.05f, 0.70f};
    for (float along : {0.25f, 0.45f, 0.60f}) {
        s::Lens picture{};
        auto const view = s::VirtualView(*lens, {0.0f, 0.0f, -0.5f + along}, ep, picture);
        CHECK(view.has_value());
        if (!view) {
            continue;
        }
        CHECK(NearD(view->along, along, 1e-5));
        // 22 degrees across from the eye.
        CHECK(NearD(2.0 * std::atan(picture.radius / view->along) * 180.0 / 3.14159265, 22.0, 1e-3));
        CHECK(view->fade == 1.0f && view->px == 0.0f && view->py == 0.0f && view->pupil == 1.0f);
        // The picture's edge shows the direction 11 / zoom degrees off the axis (true across the picture, x 4).
        XrVector3f const edge = s::LensDirection(picture, *view, 1.0f, 0.0f, 4.0f);
        double const shown = std::atan2(edge.x, -edge.z) * 180.0 / 3.14159265;
        CHECK(NearD(shown, std::atan(std::tan(11.0 * 3.14159265 / 180.0) / 4.0) * 180.0 / 3.14159265, 1e-3));
    }
    // The physical lens 45 cm back: the old 2 cm disc (5 degrees), shrunk to a quarter by the pupil.
    auto const physical = s::View(*lens, {0.0f, 0.0f, -0.05f}, 0.12f);
    CHECK(physical && NearD(physical->pupil, 0.25, 1e-5) && physical->px == physical->qx);
    // Never smaller than the lens itself (an eye right at it).
    CHECK(s::PictureRadius(0.02f, 0.03f, 22.0f) == 0.02f && s::PictureRadius(0.02f, 0.5f, 0.0f) == 0.02f);
    // The eye 2.5 cm right of the line: the pupil's centre half a picture radius right (a crescent of shadow); the
    // reticle (q) where the eye's line meets the lens.
    s::Lens picture{};
    auto const off = s::VirtualView(*lens, {0.025f, 0.0f, -0.05f}, ep, picture);
    CHECK(off && NearD(off->px, 0.5, 1e-4) && NearD(off->qx, 0.025 / picture.radius, 1e-4));
    // Two eye boxes off, or too far back: no picture. Past the range it fades.
    CHECK(!s::VirtualView(*lens, {0.11f, 0.0f, -0.05f}, ep, picture));
    CHECK(!s::VirtualView(*lens, {0.0f, 0.0f, -0.5f + 0.9f}, ep, picture));
    auto const distant = s::VirtualView(*lens, {0.0f, 0.0f, -0.5f + 0.7875f}, ep, picture);
    CHECK(distant && distant->fade > 0.4f && distant->fade < 0.6f);
    CHECK(!s::VirtualView(*lens, {0.0f, 0.0f, -0.48f}, ep, picture));  // closer than 3 cm

    // Pulled to the eye (research/21 section 14): the field is what the 2 cm eyepiece subtends from 0.12 m (18.9 degrees),
    // so with the eye at the relief the picture is the eyepiece itself; further back (the pull at its limit) it keeps that
    // angle, never smaller; nearer, the eyepiece.
    float const pulledDeg = s::PulledFieldDeg(0.02f, 0.12f);
    CHECK(NearD(pulledDeg, 2.0 * std::atan(0.02 / 0.12) * 180.0 / 3.14159265, 1e-3) && s::PulledFieldDeg(0.0f, 0.12f) == 0.0f);
    s::Eyepiece const pulled{pulledDeg, 0.05f, 0.70f};
    auto const atRelief = s::VirtualView(*lens, {0.0f, 0.0f, -0.5f + 0.12f}, pulled, picture);
    CHECK(atRelief && NearD(picture.radius, 0.02, 1e-5));
    auto const fartherBack = s::VirtualView(*lens, {0.0f, 0.0f, -0.5f + 0.24f}, pulled, picture);
    CHECK(fartherBack &&NearD(picture.radius, 0.04, 1e-5) && NearD(2.0 * std::atan(picture.radius / 0.24) * 180.0 / 3.14159265, pulledDeg, 1e-3));
    auto const nearer = s::VirtualView(*lens, {0.0f, 0.0f, -0.5f + 0.08f}, pulled, picture);
    CHECK(nearer && NearD(picture.radius, 0.02, 1e-6));
}

// The scope's real zoomed render (research/39): the capture's field, its camera, the pose history, and the picture
// sampling it through the same projection the eye copy uses.
// The spectator camera (core/vr/Spectator, research/49): its field, the head camera's damped follow, the publish history.
// The developer request files' switch and the diagnostics' disk budget (docs/release-checklist.md section 1).
void TestDevChannelsAndDiskBudget() {
    using mevr::dev_channels::Resolve;
    CHECK(Resolve(-1, true) && !Resolve(-1, false));   // no key: the build flavour decides
    CHECK(Resolve(1, false) && !Resolve(0, true));     // the key wins either way
    CHECK(Resolve(2, false));                          // any non-zero is on

    using mevr::disk_budget::Entry;
    using mevr::disk_budget::PlanPrune;
    std::vector<Entry> const files{{400, 5000}, {300, 9000}, {200, 100}, {100, 7000}};  // bytes, age in seconds
    CHECK(PlanPrune(files, 0, 600).empty());      // no limit
    CHECK(PlanPrune(files, 1000, 600).empty());   // fits exactly
    {
        auto const out = PlanPrune(files, 600, 600);  // 1000 bytes: the oldest go first (9000 s, then 7000 s)
        CHECK(out.size() == 2 && out[0] == 1 && out[1] == 3);
    }
    {
        auto const out = PlanPrune(files, 150, 600);  // the 100-s-old file is never removed, even over budget
        CHECK(out.size() == 3 && out[0] == 1 && out[1] == 3 && out[2] == 0);
    }
    CHECK(PlanPrune(files, 150, 100000).empty());  // nothing old enough
}

void TestTransitionFade() {
    namespace tf = mevr::vr::transition_fade;
    using V = tf::View;
    // Which changes dip from black: between the world, the 3D screen and a cinematic's flat movie; never to or from menus.
    CHECK(tf::Fades(V::World, V::Screen) && tf::Fades(V::Screen, V::World) && tf::Fades(V::Screen, V::CinemaFlat) &&
          tf::Fades(V::CinemaFlat, V::World) && tf::Fades(V::World, V::CinemaFlat));
    CHECK(!tf::Fades(V::World, V::World) && !tf::Fades(V::World, V::Other) && !tf::Fades(V::Other, V::Screen) &&
          !tf::Fades(V::Unknown, V::Screen) && !tf::Fades(V::Unknown, V::World));
    tf::Fade f;
    CHECK(f.Update(V::World, 0.0, 0.35f) == 0.0f && !f.Fading());   // the first view: no fade
    CHECK(f.Update(V::World, 1.0, 0.35f) == 0.0f);
    // A cutscene starts: black at once and for the hold, then easing out, gone after the hold plus 0.35 s.
    CHECK(f.Update(V::Screen, 2.0, 0.35f) == 1.0f && f.Fading() && f.Count() == 1);
    CHECK(f.Update(V::Screen, 2.0 + tf::kHoldS * 0.5, 0.35f) == 1.0f);
    float const mid = f.Update(V::Screen, 2.0 + tf::kHoldS + 0.175, 0.35f);
    CHECK(NearD(mid, 0.5, 1e-4));
    float const late = f.Update(V::Screen, 2.0 + tf::kHoldS + 0.30, 0.35f);
    CHECK(late > 0.0f && late < 0.1f);
    CHECK(f.Update(V::Screen, 2.0 + tf::kHoldS + 0.36, 0.35f) == 0.0f && !f.Fading());
    // A menu over the screen and back: no fade either way.
    CHECK(f.Update(V::Other, 5.0, 0.35f) == 0.0f && f.Update(V::Screen, 6.0, 0.35f) == 0.0f && f.Count() == 1);
    // Back to the world: another fade; a change during a fade starts it again.
    CHECK(f.Update(V::World, 8.0, 0.35f) == 1.0f && f.Count() == 2);
    CHECK(f.Update(V::Screen, 8.2, 0.35f) == 1.0f && f.Count() == 3);
    // Off (0): never fades.
    tf::Fade off;
    off.Update(V::World, 0.0, 0.0f);
    CHECK(off.Update(V::Screen, 1.0, 0.0f) == 0.0f && !off.Fading() && off.Count() == 0);
    // A cut inside the world (a conversation's opening re-places the player): black now, eased out as a view change is.
    tf::Fade cut;
    cut.Update(V::World, 0.0, 0.35f);
    cut.Cut(1.0, 0.35f);
    CHECK(cut.Fading() && cut.Count() == 1 && cut.Update(V::World, 1.0 + tf::kHoldS * 0.5, 0.35f) == 1.0f);
    CHECK(cut.Update(V::World, 1.0 + tf::kHoldS + 0.36, 0.35f) == 0.0f && !cut.Fading());
    off.Cut(2.0, 0.0f);
    CHECK(!off.Fading() && off.Count() == 0);
}

void TestPresentationHold() {
    {
        mevr::vr::presentation::VrEntry entry;
        CHECK(!entry.Hold(false, 100));
        CHECK(entry.Hold(true, 101));  // ordinarily retains the flat decision for 100 ms
        entry.AcceptWorldUi();
        CHECK(!entry.Hold(true, 102));  // pending or active authorized world UI is accepted on this very Present
        CHECK(!entry.Hold(true, 103) && entry.Covered() == 0);
        CHECK(!entry.Hold(false, 104));
        CHECK(entry.Hold(true, 105));   // later ordinary transitions still have their normal hold
    }
    namespace pr = mevr::vr::presentation;
    {   // The front end: start-up's unreadable byte, the title, its camera flight, the menu's load, gameplay, an in-game load.
        pr::FrontEnd f;
        CHECK(f.BeforeTitle());
        CHECK(f.Update(-1));    // start-up: no mode read yet
        CHECK(f.Update(8));     // the logos' movie mode (its video not always seen decoding)
        CHECK(f.Update(-1));
        CHECK(f.BeforeTitle());
        CHECK(f.Update(7));     // the title
        CHECK(!f.BeforeTitle());
        CHECK(f.Update(6));     // a key pressed: the camera flight to the main menu is the front end's menu, not a cutscene
        CHECK(!f.Update(0));    // a frame of mode 0 in the middle of it (seen 6, 0, 7)
        CHECK(!f.Update(0));
        CHECK(f.Starting());    // not gameplay yet
        CHECK(f.Update(6));
        CHECK(f.Update(7));     // the main menu
        CHECK(f.Starting());
        CHECK(f.Update(-1));    // a load from the main menu
        CHECK(!f.Starting());   // its cinematics are the game's
        CHECK(!f.BeforeTitle());
        CHECK(f.Update(8));     // the load's movie mode, still after the menus
        CHECK(f.Update(-1));
        CHECK(!f.Update(6));    // a new game's opening cutscene: the game's
        CHECK(!f.Update(8));    // a movie inside it: Halcyon's
        CHECK(!f.Update(0));    // gameplay
        CHECK(!f.Update(-1));   // an unreadable byte after gameplay is not the front end
        CHECK(!f.Update(6));
        CHECK(!f.Update(-1));   // nor after a cutscene
        CHECK(f.LastReadable() == 6);
        CHECK(!f.Update(9));
        CHECK(!f.Update(-1));   // nor after the galaxy map
    }
    {   // A conversation or cutscene after gameplay is the game's, even before any load (a map opened from the command line).
        pr::FrontEnd f;
        CHECK(f.Update(-1));
        for (int i = 0; i < pr::FrontEnd::kGameplayFrames; ++i) {
            CHECK(!f.Update(0));
        }
        CHECK(!f.Starting());
        CHECK(!f.Update(5));
    }
    {   // Plain VR from the start: shown at once.
        pr::VrEntry v;
        CHECK(!v.Hold(true, 1000));
        CHECK(!v.Hold(true, 1010));
        CHECK(!v.Hold(false, 1020));   // any other view: at once
        CHECK(v.Covered() == 0);
    }
    {   // The title's 6 -> 0 -> 7: the 40 ms of mode 0 shows the cinematic's view, then the menu's panel; never the world.
        pr::VrEntry v;
        CHECK(!v.Hold(false, 0));     // the cinematic on the 3D screen
        CHECK(v.Hold(true, 16));      // mode 0: held
        CHECK(v.Hold(true, 40));
        CHECK(!v.Hold(false, 56));    // the main menu's panel
        CHECK(v.Covered() == 1);
    }
    {   // A cutscene's end into gameplay: the world after the hold, and it stays.
        pr::VrEntry v;
        CHECK(!v.Hold(false, 0));
        CHECK(v.Hold(true, 10));
        CHECK(v.Hold(true, 109));
        CHECK(!v.Hold(true, 110));    // 100 ms after the first plain VR frame
        CHECK(!v.Hold(true, 120));
        CHECK(!v.Hold(false, 130));   // a menu: at once
        CHECK(v.Hold(true, 140));     // and back: held again
        CHECK(v.Covered() == 0);
        CHECK(!v.Hold(true, 240, 100));
    }
    {   // A clock that went back while holding ends the hold rather than holding forever.
        pr::VrEntry v;
        CHECK(!v.Hold(false, 500));
        CHECK(v.Hold(true, 510));
        CHECK(!v.Hold(true, 400));
    }
    {   // The sequels' load tail (research/56 "The sequels"): ME2's load ends in 0.3 s of mode 6 after its movie.
        pr::LoadTail t;
        CHECK(!t.Hold(false, false, 0));       // gameplay: nothing to hold
        CHECK(!t.Hold(false, true, 10));       // a cinematic without a movie before it: the game's, at once
        CHECK(!t.Hold(true, false, 20));       // the load's movie
        CHECK(!t.Hold(true, true, 30));        // still the movie (its mode already 6)
        CHECK(t.Hold(false, true, 40));        // the movie ended, mode 6 remains: kept as the movie
        CHECK(t.Hold(false, true, 339));
        CHECK(!t.Hold(false, false, 340));     // gameplay after 0.3 s: the tail was never shown
        CHECK(t.Covered() == 1);
        CHECK(!t.Hold(false, true, 400));      // a later cinematic, no movie before it: shown at once
        CHECK(!t.Hold(true, false, 1000));     // a movie, then a real cutscene that lasts
        CHECK(t.Hold(false, true, 1010));
        CHECK(t.Hold(false, true, 1509));
        CHECK(!t.Hold(false, true, 1510));     // 0.5 s: the game's own, shown as it is
        CHECK(!t.Hold(false, true, 1600));
        CHECK(!t.Hold(false, false, 1700) && t.Covered() == 1);
        CHECK(!t.Hold(true, false, 2000));     // a clock that went back ends the hold
        CHECK(t.Hold(false, true, 2010));
        CHECK(!t.Hold(false, true, 1900));
    }
}

void TestCineScreen() {
    namespace cs = mevr::vr::cine_screen;
    { // The footage at half rate (research/85): the held copies refreshed from the first present, then every second new frame.
        cs::FootageHold hold;
        CHECK(!hold.Step(false, true) && !hold.Active());
        CHECK(hold.Step(true, false) && hold.Active());   // turned on: this present's images, whatever they are
        CHECK(!hold.Step(true, true));                     // the next new frame is held over
        CHECK(!hold.Step(true, false));                    // no new frame: the copies stand
        CHECK(hold.Step(true, true));                      // the one after is shown
        CHECK(!hold.Step(true, true) && hold.Step(true, true) && !hold.Step(true, true));
        CHECK(hold.Refreshed() == 3 && hold.Skipped() == 3);
        CHECK(!hold.Step(false, true) && !hold.Active());  // off: the live images again
        CHECK(hold.Step(true, true));                      // on again: refreshed at once
        // A game at the headset's rate: one new frame a present, half of them shown.
        cs::FootageHold steady;
        int shown = 0;
        for (int i = 0; i < 90; ++i) shown += steady.Step(true, true) ? 1 : 0;
        CHECK(shown == 45);
    }
    // The crop: the two shown parts are c apart and (1 - c) wide, so infinity's disparity is depth of the shown width.
    float const c = cs::CropFraction(0.015f);
    CHECK(NearD(c / (1.0f - c), 0.015, 1e-6) && cs::CropFraction(0.0f) == 0.0f && cs::CropFraction(-1.0f) == 0.0f);
    // The rects: the left eye drops its left edge, the right eye its right edge, both the same size.
    auto const r = cs::Rects(2344, 2392, c);
    int const drop = static_cast<int>(std::lround(c * 2344.0f));
    CHECK(r.left.x == drop && r.left.width == 2344 - drop && r.right.x == 0 && r.right.width == r.left.width && r.left.height == 2392 &&
          r.right.height == 2392 && r.left.y == 0);
    { // An identical-image capture fallback must not acquire disparity from the convergence crop.
        auto const mono = cs::MonoSourceRects(r);
        CHECK(mono.left.x == mono.right.x && mono.left.x == drop / 2);
        CHECK(mono.left.width == r.left.width && mono.right.width == r.right.width);
        CHECK(mono.left.y == r.left.y && mono.right.height == r.right.height);
        CHECK(NearD(cs::HeightM(mono, 3.0f), cs::HeightM(r, 3.0f), 1e-6));
    }
    CHECK(cs::Rects(0, 100, c).left.width == 0 && cs::Rects(100, 100, 2.0f).left.x == 25);   // the crop is limited to a quarter
    CHECK(NearD(cs::HeightM(r, 3.0f), 3.0 * 2392.0 / (2344.0 - drop), 1e-5));
    {   // 16:9: the middle band of rows, the same in both eyes; the screen that shape; a wider image keeps all its rows.
        auto const band = cs::Rects(2344, 2392, c, 16.0f / 9.0f);
        int const rows = static_cast<int>(std::lround((2344.0f - drop) * 9.0f / 16.0f));
        CHECK(band.left.height == rows && band.right.height == rows && band.left.y == (2392 - rows) / 2 && band.right.y == band.left.y &&
              band.left.x == drop && band.left.width == 2344 - drop);
        CHECK(NearD(cs::HeightM(band, 2.9f), 2.9 * 9.0 / 16.0, 2e-3));
        auto const wide = cs::Rects(3840, 1600, c, 16.0f / 9.0f);
        CHECK(wide.left.y == 0 && wide.left.height == 1600);
        CHECK(cs::Rects(2344, 2392, c, 0.0f).left.height == 2392);   // 0: the whole image
        CHECK(cs::Rects(2344, 2392, c, 0.2f).left.height == 2344 - drop);   // below 1 it is taken as square
        cs::Settings odd;
        odd.aspect = -1.0f;
        CHECK(NearD(cs::Clamped(odd).aspect, 16.0 / 9.0, 1e-6));
        odd.aspect = 0.0f;
        CHECK(cs::Clamped(odd).aspect == 0.0f);
        odd.aspect = 9.0f;
        CHECK(NearD(cs::Clamped(odd).aspect, cs::kMaxAspect, 1e-6));
    }
    // The geometry, end to end: two parallel cameras b apart, a render half angle h; a point straight ahead at distance Z
    // projects at +-(b/2) f / Z of the image's width from the centre (f = 1 / (2 tan h)); after the crop each eye's shown part
    // maps onto the same screen. The convergence distance lands on the screen plane, infinity `depth` behind it.
    float const halfH = 0.6f;
    float const convergeUU = 250.0f;
    float const b = cs::BaselineUU(c, convergeUU, halfH);
    double const f = 1.0 / (2.0 * std::tan(static_cast<double>(halfH)));
    auto screenDisparity = [&](double z) {   // right eye's screen position minus the left eye's, a fraction of the screen
        double const xl = 0.5 + (b / 2.0) * f / z;   // the left camera sits left: the point is right of its centre
        double const xr = 0.5 - (b / 2.0) * f / z;
        double const ul = (xl - c) / (1.0 - c);       // the left eye shows [c, 1]
        double const ur = xr / (1.0 - c);             // the right eye shows [0, 1 - c]
        return ur - ul;
    };
    CHECK(NearD(screenDisparity(convergeUU), 0.0, 1e-6));
    CHECK(NearD(screenDisparity(1e12), 0.015, 1e-5));                                // infinity: depth, uncrossed (behind)
    CHECK(screenDisparity(convergeUU / 2.0) < 0.0 && screenDisparity(convergeUU * 2.0) > 0.0);   // nearer: in front
    // A close-up's narrower lens gets a narrower baseline for the same depth budget.
    // A lens wider than a director's (the gameplay window on a conversation's first frame) is planned as 80 degrees.
    CHECK(NearD(cs::BaselineUU(c, convergeUU, 1.0734f), cs::BaselineUU(c, convergeUU, cs::kMaxLensHalfH), 1e-6) &&
          cs::BaselineUU(c, convergeUU, 1.0734f) < 0.5f * c * convergeUU * 2.0f * std::tan(1.0734f));
    CHECK(cs::BaselineUU(c, convergeUU, 0.2f) < b && cs::BaselineUU(0.0f, convergeUU, halfH) == 0.0f &&
          cs::BaselineUU(c, convergeUU, 1.6f) == 0.0f && cs::BaselineUU(c, -1.0f, halfH) == 0.0f);
    // The divergence cap: infinity's disparity on a 3 m screen stays under 0.8 of a 64 mm eye distance.
    CHECK(NearD(cs::MaxDepth(3.0f, 0.064f), 0.8 * 0.064 / 3.0, 1e-6) && NearD(cs::MaxDepth(3.0f, 0.0f), 0.8 * 0.064 / 3.0, 1e-6) &&
          cs::MaxDepth(0.5f, 0.064f) == cs::kMaxDepth && cs::MaxDepth(0.0f, 0.064f) == 0.0f);
    cs::Settings wide;
    wide.widthM = 8.0f;
    wide.depth = 0.03f;
    auto const capped = cs::Plan(wide, 0.064f, 100.0f, halfH);
    CHECK(capped.depthCapped && NearD(capped.depth, 0.8 * 0.064 / 8.0, 1e-6) && NearD(capped.depth * 8.0, 0.8 * 0.064, 1e-6));
    auto const plain = cs::Plan(cs::Settings{}, 0.064f, 100.0f, halfH);
    // The default (1.0% since the owner's headset trial, 2026-11-06): under the cap for a 59 mm eye distance too.
    CHECK(!plain.depthCapped && NearD(plain.depth, cs::Settings{}.depth, 1e-6) && NearD(plain.depth, 0.010, 1e-6) &&
          !cs::Plan(cs::Settings{}, 0.059f, 100.0f, halfH).depthCapped &&
          NearD(plain.baselineUU, cs::BaselineUU(plain.crop, cs::Settings{}.convergeM * cs::kSceneUnitsPerMeter, halfH), 1e-4));
    CHECK(cs::Settings{}.conversations && cs::Settings{}.cutscenes);   // on by default since the in-game check (research/52)
    CHECK(cs::Plan(cs::Settings{}, 0.064f, 0.0f, halfH).baselineUU == 0.0f);   // no scale yet: no separation
    // Clamping.
    cs::Settings odd;
    odd.distanceM = 100.0f;
    odd.widthM = std::numeric_limits<float>::quiet_NaN();
    odd.depth = -1.0f;
    odd.convergeM = 0.0f;
    auto const k = cs::Clamped(odd);
    CHECK(k.distanceM == cs::kMaxDistanceM && k.widthM == cs::Settings{}.widthM && k.depth == 0.0f && k.convergeM == cs::kMinConvergeM);
    odd.uiForwardM = 9.0f;
    CHECK(cs::Clamped(odd).uiForwardM == cs::kMaxUiForwardM);
    // An existing zero-offset trial stays on until switched off, and a custom positive offset survives a toggle.
    CHECK(cs::ResolveUiForwardM(0.0f) == 0.0f);
    CHECK(cs::ResolveUiForwardM(0.0f, 0.0f) == cs::Settings{}.uiForwardM);
    CHECK(cs::ResolveUiForwardM(0.75f, 1.0f) == 0.0f);
    CHECK(cs::ResolveUiForwardM(0.75f, 0.0f) == 0.75f);
    // The game's UI on a layer of its own (research/52 "Cross-eyed"): 0.5 m in front of a screen 3.5 m ahead, toward the eyes,
    // as large to them as on the screen; at its plane with 0; nothing when the eyes are at the screen.
    CHECK(cs::Settings{}.uiLayer && NearD(cs::Settings{}.convergeM, 0.8f, 1e-6));
    float const screenAt[3] = {0.2f, -0.1f, -3.5f};
    float const eyesAt[3] = {0.2f, -0.1f, 0.0f};
    cs::UiPlace const ui = cs::PlaceUi(screenAt, eyesAt, 0.5f);
    CHECK(ui.valid && NearD(ui.position[2], -3.0f, 1e-5) && NearD(ui.position[0], 0.2f, 1e-6) && NearD(ui.scale, 3.0f / 3.5f, 1e-5));
    cs::UiPlace const flat = cs::PlaceUi(screenAt, eyesAt, 0.0f);
    CHECK(flat.valid && NearD(flat.position[2], -3.5f, 1e-6) && NearD(flat.scale, 1.0f, 1e-6));
    float const close[3] = {0.2f, -0.1f, -3.6f};
    CHECK(!cs::PlaceUi(screenAt, close, 0.5f).valid);
    // An eye 3.2 cm to the side sees the layer's centre and the screen's at different angles: the layer is nearer (crossed).
    float const leftEye[3] = {0.168f, -0.1f, 0.0f};
    float const towardLayer = (ui.position[0] - leftEye[0]) / (leftEye[2] - ui.position[2]);
    float const towardScreen = (screenAt[0] - leftEye[0]) / (leftEye[2] - screenAt[2]);
    CHECK(towardLayer > towardScreen);
    // The part of the window shown: the crops' average columns and the band's rows; a bad band keeps the whole height.
    cs::UiPart const part = cs::UiPartShown(0.02f, 0.21875f, 0.78125f);
    CHECK(NearD(part.u0, 0.01f, 1e-6) && NearD(part.u1, 0.99f, 1e-6) && NearD(part.v0, 0.21875f, 1e-6) && NearD(part.v1, 0.78125f, 1e-6));
    cs::UiPart const whole = cs::UiPartShown(std::numeric_limits<float>::quiet_NaN(), 0.5f, 0.4f);
    CHECK(whole.u0 == 0.0f && whole.u1 == 1.0f && whole.v0 == 0.0f && whole.v1 == 1.0f);
}

void TestOmniRail() {
    namespace wu = mevr::vr::world_ui;
    namespace rail = mevr::vr::omni_rail;
    namespace gm = mevr::vr::game_menu;
    // The entries by their document ids, and what each asks of the mod.
    CHECK(rail::FromId("squad") == rail::Entry::Squad && rail::FromId("close") == rail::Entry::Close && !rail::FromId("talents"));
    CHECK(rail::Info(rail::Entry::Equipment).action == gm::Action::Equipment && rail::Info(rail::Entry::Computer).action == gm::Action::PauseMenu);
    CHECK(rail::Info(rail::Entry::Close).action == gm::Action::CloseScreens);
    for (int i = 0; i < static_cast<int>(rail::Entry::Count); ++i) {
        CHECK(rail::FromId(rail::Info(static_cast<rail::Entry>(i)).id) == static_cast<rail::Entry>(i));  // the ids round-trip
    }
    // A screen up lights its entry; the shop and the minigame aren't the rail's.
    CHECK(rail::ForScreen(wu::Screen::Inventory) == rail::Entry::Equipment && rail::ForScreen(wu::Screen::CharacterRecord) == rail::Entry::Squad);
    CHECK(rail::ForScreen(wu::Screen::MenuBrowser) == rail::Entry::Computer && rail::ForScreen(wu::Screen::Save) == rail::Entry::Computer);
    CHECK(!rail::ForScreen(wu::Screen::Shop) && !rail::ForScreen(wu::Screen::SkillGame) && !rail::ForScreen(wu::Screen::None));
    // Beside a screen facing +Z at the origin, 0.55 x 0.31 m: to its right, as tall, kRailAspect wide, in its plane.
    wu::Panel screen;
    screen.pose.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    screen.pose.position = {0.0f, 0.0f, -0.5f};
    screen.widthM = 0.55f;
    screen.heightM = 0.31f;
    rail::Rail const beside = rail::Beside(screen);
    CHECK(NearD(beside.heightM, 0.31, 1e-6) && NearD(beside.widthM, 0.31 * rail::kRailAspect, 1e-6));
    CHECK(NearD(beside.pose.position.x, 0.275 + rail::kGapM + 0.5 * 0.31 * rail::kRailAspect, 1e-5));
    CHECK(NearD(beside.pose.position.y, 0.0, 1e-6) && NearD(beside.pose.position.z, -0.5, 1e-6));
    // Turned 90 degrees about Y (facing +X): "right" follows it, -Z in the room.
    screen.pose.orientation = {0.0f, 0.70710678f, 0.0f, 0.70710678f};
    rail::Rail const turned = rail::Beside(screen);
    CHECK(NearD(turned.pose.position.x, 0.0, 1e-5) && turned.pose.position.z < -0.5f - 0.27f);
    // Alone on the wrist: as a wrist screen would stand, kAloneHeightM tall; nothing for a height that can't be.
    auto const alone = rail::Alone({0.0f, 0.0f, 0.0f}, {-0.05f, -0.42f, -0.34f}, rail::kAloneHeightM, 0.10f, 0.0f);
    CHECK(alone && NearD(alone->heightM, rail::kAloneHeightM, 1e-4) && alone->pose.position.y > -0.42f);
    CHECK(!rail::Alone({0.0f, 0.0f, 0.0f}, {0.0f, -0.4f, -0.3f}, 0.0f, 0.1f, 0.0f));
    // The tap: from away, in close, once; a fingertip resting there doesn't tap again until it has been away; the cooldown;
    // not while not allowed; a hand found again inside the zone isn't a tap.
    rail::Tap tap;
    XrVector3f const wrist{0.0f, -0.4f, -0.3f};
    XrVector3f const away{0.0f, -0.2f, -0.3f};  // 0.20 m away
    XrVector3f const touching{0.0f, -0.38f, -0.3f};  // 0.02 m
    CHECK(!tap.Step(true, touching, wrist, true, 0.01f));  // started there: not armed
    CHECK(!tap.Step(true, away, wrist, true, 0.01f) && tap.Armed());
    CHECK(tap.Step(true, touching, wrist, true, 0.01f));   // the tap
    CHECK(!tap.Step(true, touching, wrist, true, 0.01f));  // resting: no second one
    CHECK(!tap.Step(true, away, wrist, true, 0.01f));
    CHECK(!tap.Step(true, touching, wrist, true, 0.1f));   // too soon (0.6 s cooldown)
    CHECK(!tap.Step(true, away, wrist, true, 1.0f));
    CHECK(!tap.Step(true, touching, wrist, false, 0.01f)); // not allowed (a gun drawn)
    CHECK(!tap.Step(true, away, wrist, true, 0.01f));
    CHECK(!tap.Step(false, away, wrist, true, 0.01f));  // tracking lost: disarmed
    CHECK(!tap.Step(true, touching, wrist, true, 0.01f));
    CHECK(!tap.Step(true, away, wrist, true, 0.01f) && tap.Step(true, touching, wrist, true, 0.01f));
    // Going for a wrist screen (research/57 section 6): a fingertip in front of its face, inside it, isn't tapping the wrist; one at
    // the wrist below its bottom edge is. The screen faces +Z at (0, -0.20, -0.30), 0.55 x 0.31 m; the wrist 10 cm under its edge.
    wu::Panel face;
    face.pose.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    face.pose.position = {0.0f, -0.20f, -0.30f};
    face.widthM = 0.55f;
    face.heightM = 0.31f;
    CHECK(rail::GoingForPanel({-0.10f, -0.30f, -0.21f}, face));   // 9 cm in front of its lower part
    CHECK(rail::GoingForPanel({0.0f, -0.20f, -0.31f}, face));     // pressing through it
    CHECK(!rail::GoingForPanel({0.0f, -0.20f, -0.10f}, face));    // 20 cm in front: not yet
    CHECK(!rail::GoingForPanel({0.0f, -0.455f, -0.28f}, face));   // at the wrist, 10 cm under the bottom edge
    CHECK(!rail::GoingForPanel({0.40f, -0.20f, -0.25f}, face));   // beside it
    // Entering the tap zone while taps are off (going for the screen) disarms: no tap when they come back on there.
    rail::Tap held;
    CHECK(!held.Step(true, away, wrist, true, 0.01f) && held.Armed());
    CHECK(!held.Step(true, touching, wrist, false, 0.01f) && !held.Armed());
    CHECK(!held.Step(true, touching, wrist, true, 0.01f));
    // The tap's target (2026-11-05): below the wrist readout; faint with the wrist raised before the face, brighter with the right
    // fingertip near, armed within releaseM once the fingertip has been away; never while the tap isn't allowed.
    XrVector3f const eyes{0.0f, 0.0f, 0.0f};
    XrVector3f const target = rail::TargetPoint({-0.05f, -0.35f, -0.35f});
    CHECK(NearD(target.y, -0.35 - rail::kTargetBelowM, 1e-6) && NearD(target.x, -0.05, 1e-6));
    float const release = rail::TapSettings{}.releaseM;
    XrVector3f const atSide{0.30f, -0.60f, -0.10f};  // the right hand at the side
    CHECK(rail::TargetLookFor(true, eyes, target, true, atSide, true, release) == rail::TargetLook::Faint);       // the wrist raised
    CHECK(rail::TargetLookFor(true, eyes, {-0.2f, -0.9f, -0.2f}, true, atSide, true, release) == rail::TargetLook::Hidden);  // arm down
    XrVector3f const nearTip{target.x + 0.15f, target.y, target.z};
    CHECK(rail::TargetLookFor(true, eyes, {-0.2f, -0.9f, -0.2f}, true, {-0.1f, -0.9f, -0.2f}, true, release) == rail::TargetLook::Near);
    CHECK(rail::TargetLookFor(true, eyes, target, true, nearTip, true, release) == rail::TargetLook::Near);
    XrVector3f const closeTip{target.x + 0.05f, target.y, target.z};
    CHECK(rail::TargetLookFor(true, eyes, target, true, closeTip, true, release) == rail::TargetLook::Armed);
    CHECK(rail::TargetLookFor(true, eyes, target, true, closeTip, false, release) == rail::TargetLook::Near);  // not armed: resting
    CHECK(rail::TargetLookFor(false, eyes, target, true, closeTip, true, release) == rail::TargetLook::Hidden);  // a gun drawn
    CHECK(rail::TargetLookFor(true, eyes, target, false, closeTip, true, release) == rail::TargetLook::Faint);   // no right hand
    // On Shepard's drawn arm: 30% from the wrist to the elbow, lifted 3.5 cm toward the eyes; the index tip one first-bone
    // length past its second joint; nothing for a degenerate arm.
    rail::Body body;
    body.leftWrist = {-0.10f, -0.40f, -0.40f};
    body.leftElbow = {-0.30f, -0.40f, -0.40f};  // 0.20 m along -X
    body.rightIndex1 = {0.05f, -0.40f, -0.30f};
    body.rightIndex2 = {0.05f, -0.40f, -0.33f};
    auto const onArm = rail::BodyTarget(body, eyes);
    CHECK(onArm.has_value());
    if (onArm) {
        XrVector3f const along{-0.10f - 0.20f * rail::kForearmAlong, -0.40f, -0.40f};
        float const toEyes = std::sqrt(along.x * along.x + along.y * along.y + along.z * along.z);
        CHECK(NearD(onArm->x, along.x * (1.0f - rail::kForearmLiftM / toEyes), 1e-5));
        CHECK(NearD(onArm->y, along.y * (1.0f - rail::kForearmLiftM / toEyes), 1e-5));
    }
    auto const tipOf = rail::BodyFingertip(body);
    CHECK(tipOf && NearD(tipOf->z, -0.33 - 0.03 * rail::kFingertipRatio, 1e-5) && NearD(tipOf->x, 0.05, 1e-6));
    rail::Body flat = body;
    flat.leftElbow = flat.leftWrist;
    flat.rightIndex2 = flat.rightIndex1;
    CHECK(!rail::BodyTarget(flat, eyes) && !rail::BodyFingertip(flat));
    // The world UI's wrist rule (research/57): a listed screen nothing owns; a locker's equipment stands by the locker; the
    // minigame always; the minigame's own width, the others' 16:9 width.
    wu::Settings const s;
    CHECK(wu::OnWrist(s, wu::Screen::Journal, false) && !wu::OnWrist(s, wu::Screen::Inventory, true) && wu::OnWrist(s, wu::Screen::SkillGame, true));
    CHECK(!wu::OnWrist(s, wu::Screen::Shop, false) && !wu::OnWrist(s, wu::Screen::Loot, false));
    CHECK(NearD(wu::WristWidth(s, wu::Screen::SkillGame), 0.30, 1e-6) && NearD(wu::WristWidth(s, wu::Screen::Map), 0.70, 1e-6));
    CHECK(wu::ScreenList(0) == "none" && wu::ScreenList(wu::Bit(wu::Screen::SkillGame) | wu::Bit(wu::Screen::Map)) == "Map, SkillGame");
}

void TestWorldUi() {
    {
        using namespace mevr::vr::world_ui;
        using Origin = mevr::vr::game_menu::Origin;
        Opening opening;
        CHECK(!opening.Pending() && !opening.Eligible(7));
        CHECK(!opening.Begin(0, Screen::Inventory, Origin::OmniRail, 100));
        CHECK(!opening.Begin(1, Screen::None, Origin::OmniRail, 100));
        CHECK(opening.Begin(1, Screen::Inventory, Origin::OmniRail, 100));
        CHECK(opening.Pending() && opening.Eligible(7));
        CHECK(!opening.Eligible(0) && !opening.Eligible(9) && !opening.Eligible(10) && !opening.Eligible(5));
        CHECK(!opening.Matches(1, 0));  // no panels yet: permission survives, no fake active screen
        CHECK(!opening.Matches(2, Bit(Screen::Inventory)));  // stale publication
        CHECK(!opening.Matches(1, Bit(Screen::Journal)));    // unrelated publication
        CHECK(!opening.Cancel(2) && opening.Pending());     // stale cancellation
        CHECK(!opening.Expire(599) && opening.Pending());
        CHECK(opening.Matches(1, Bit(Screen::Inventory) | Bit(Screen::XMods)));
        CHECK(opening.Cancel(1) && !opening.Pending());      // matching synchronous publication releases
        CHECK(opening.Begin(2, Screen::Journal, Origin::Menu, 1000));
        CHECK(opening.Begin(3, Screen::Map, Origin::OmniRail, 1100)); // replacement starts a fresh deadline
        CHECK(!opening.Cancel(2) && !opening.Expire(1599));
        CHECK(opening.Expire(1600) && !opening.Pending());
        CHECK(opening.Begin(4, Screen::MenuBrowser, Origin::Menu, 2000));
        CHECK(opening.Cancel(0) && !opening.Pending());  // failure/rejection/unload
        CHECK(opening.Begin(5, Screen::Codex, Origin::Menu, 2000));
        CHECK(opening.Expire(1999));  // a backwards clock also fails closed

        Settings settings;
        CHECK(UseAnchor(Origin::Menu) && !UseAnchor(Origin::OmniRail));
        CHECK(!OnWrist(settings, Screen::Inventory, true, Origin::Menu));  // genuine locker equipment retains its anchor
        CHECK(OnWrist(settings, Screen::Inventory, true, Origin::OmniRail));
        settings.wristScreens = 0;  // explicit rail placement wins over the remembered-use heuristic and wrist preference
        for (Screen screen : {Screen::Inventory, Screen::XMods, Screen::MenuBrowser, Screen::Options, Screen::Save, Screen::Load}) {
            CHECK(RailPanel(screen) && OnWrist(settings, screen, true, Origin::OmniRail));
        }
        CHECK(!RailPanel(Screen::Shop) && !RailPanel(Screen::Loot) && !RailPanel(Screen::SkillGame));
        CHECK(!OnWrist(settings, Screen::Shop, true, Origin::Menu));
        OpeningSource source;
        source.Begin(Screen::Inventory, Origin::OmniRail);
        CHECK(source.Observe(7, Screen::None, 0) == Origin::OmniRail);  // empty classification, even after reservation timeout
        CHECK(source.Observe(7, Screen::Inventory, Bit(Screen::Inventory)) == Origin::OmniRail);
        CHECK(source.Observe(7, Screen::XMods, Bit(Screen::XMods)) == Origin::OmniRail);
        CHECK(source.Observe(0, Screen::None, 0) == Origin::Menu);  // GUI stretch ended: a genuine use does not inherit it
        CHECK(source.Observe(7, Screen::Inventory, Bit(Screen::Inventory)) == Origin::Menu);
        source.Begin(Screen::MenuBrowser, Origin::OmniRail);
        CHECK(source.Observe(7, Screen::MenuBrowser, Bit(Screen::MenuBrowser)) == Origin::OmniRail);
        for (Screen screen : {Screen::Options, Screen::Save, Screen::Load}) {
            CHECK(source.Observe(7, screen, Bit(screen)) == Origin::OmniRail);
        }
        CHECK(source.Observe(7, Screen::None, 0) == Origin::Menu);  // no related panels remain
        source.Begin(Screen::Inventory, Origin::OmniRail);
        CHECK(source.Observe(7, Screen::Shop, Bit(Screen::Shop)) == Origin::Menu);  // mismatched screen, its real owner wins
        source.Begin(Screen::Map, Origin::OmniRail);
        CHECK(source.Observe(7, Screen::MenuBrowser, Bit(Screen::MenuBrowser)) == Origin::OmniRail);  // intermediate base
        source.Clear();  // rejection/unload
        CHECK(source.Observe(7, Screen::Map, Bit(Screen::Map)) == Origin::Menu);
    }
    namespace wu = mevr::vr::world_ui;
    // The tags (the game's GUI library), either case.
    CHECK(wu::FromTag("shop") == wu::Screen::Shop && wu::FromTag("SHOP") == wu::Screen::Shop);
    CHECK(wu::FromTag("Inventory") == wu::Screen::Inventory && wu::FromTag("MainMenu") == wu::Screen::None);
    CHECK(wu::FromTag("AreaMap") == wu::Screen::Map && std::string(wu::Name(wu::Screen::Map)) == "Map");  // ME2's map page
    CHECK(std::string(wu::Name(wu::Screen::Loot)) == "Loot" && std::string(wu::Name(wu::Screen::None)) == "None");
    // ME3's movie tags (research/le3-native-gui.md): ME1's screens under ME3's names, ME3's own only through FromMe3Tag.
    CHECK(wu::FromMe3Tag("SquadRecord") == wu::Screen::CharacterRecord && wu::FromMe3Tag("squadrecord") == wu::Screen::CharacterRecord);
    CHECK(wu::FromMe3Tag("MenuBrowser") == wu::Screen::MenuBrowser && wu::FromMe3Tag("AreaMap") == wu::Screen::Map);
    CHECK(wu::FromMe3Tag("Journal") == wu::Screen::Journal && wu::FromMe3Tag("MessageBox") == wu::FromTag("MessageBox"));
    CHECK(wu::FromMe3Tag("WarAssets") == wu::Screen::WarAssets && std::string(wu::Name(wu::Screen::WarAssets)) == "WarAssets");
    CHECK(wu::FromTag("WarAssets") == wu::Screen::None && wu::FromTag("SquadRecord") == wu::Screen::None);  // ME1 and ME2 unchanged
    CHECK(wu::FromMe3Tag("MainMenu") == wu::Screen::None && wu::FromMe3Tag("HUD") == wu::Screen::None);
    // The sequels' own screens (research/le2-menus.md "The sequels' own screens"): ME2's choice screen and minigames, ME3's store,
    // weapon bench, accomplishments, message boxes and terminals, ME1's screen where ME1 has one.
    CHECK(wu::FromTag("ChoiceGUI") == wu::Screen::ChoiceGUI && wu::FromTag("MissionCompletion") == wu::Screen::ChoiceGUI);
    CHECK(wu::FromTag("SkillGameBypass") == wu::Screen::SkillGame && wu::FromTag("skillgamedecryption") == wu::Screen::SkillGame);
    CHECK(std::string(wu::Name(wu::Screen::ChoiceGUI)) == "ChoiceGUI" && std::string(wu::Name(wu::Screen::Terminal)) == "Terminal");
    CHECK(wu::FromMe3Tag("Store") == wu::Screen::Shop && wu::FromMe3Tag("WeaponSelect") == wu::Screen::Inventory);
    CHECK(wu::FromMe3Tag("Accomplishments") == wu::Screen::Achievement && wu::FromMe3Tag("ChoiceGUI") == wu::Screen::ChoiceGUI);
    CHECK(wu::FromMe3Tag("HintBox") == wu::FromTag("MessageBox") && wu::FromMe3Tag("QueuedMessageBox") == wu::FromTag("MessageBox"));
    CHECK(wu::FromMe3Tag("Terminal") == wu::Screen::Terminal && wu::FromMe3Tag("Mail") == wu::Screen::Terminal &&
          wu::FromMe3Tag("Elevator") == wu::Screen::Terminal && wu::FromMe3Tag("MissionCompletion") == wu::Screen::ChoiceGUI);
    CHECK(wu::FromTag("Store") == wu::Screen::None && wu::FromTag("Terminal") == wu::Screen::None);  // ME3's only through FromMe3Tag
    // Both sequels' armour locker: ME1's equipment (its Shepard the game's own UI-world render behind it, research/57 section 12).
    CHECK(wu::FromMe3Tag("Personalization") == wu::Screen::Inventory && wu::FromTag("personalization") == wu::Screen::Inventory);
    CHECK(wu::ShowsFigure(wu::FromTag("Personalization")) && wu::kFigureGameRender != wu::kFigureCapture);
    CHECK(!wu::RailPanel(wu::Screen::WarAssets) && !wu::OnWrist(wu::Settings{}, wu::Screen::WarAssets, false));  // stands by its console
    // The modes (ME1's numbers here: this test builds without a game): the GUI mode 7 and the minigame 10 stand screens; an
    // opening is reserved from a play mode (0..4).
    CHECK(wu::ScreenMode(7) && wu::ScreenMode(10) && !wu::ScreenMode(9) && !wu::ScreenMode(0) && !wu::ScreenMode(-1));
    CHECK(wu::GuiMode(7) && !wu::GuiMode(10) && wu::PlayMode(0) && wu::PlayMode(4) && !wu::PlayMode(5) && !wu::PlayMode(-1));
    // The stage in the shop's window (2344 x 2392, measured: rows 537..1855): letterboxed 16:9.
    wu::Rect const stage = wu::Stage(2344.0f, 2392.0f);
    CHECK(NearD(stage.u0, 0.0, 1e-6) && NearD(stage.u1, 1.0, 1e-6));
    CHECK(NearD(stage.v0 * 2392.0, 537.0, 1.0) && NearD(stage.v1 * 2392.0, 1855.0, 1.0));
    // A wide window: pillarboxed.
    wu::Rect const wide = wu::Stage(2560.0f, 1080.0f);
    CHECK(NearD(wide.v0, 0.0, 1e-6) && NearD((wide.u1 - wide.u0) * 2560.0, 1920.0, 0.5));
    wu::Rect const part = wu::InWindow(stage, {0.25f, 0.5f, 0.75f, 1.0f});
    CHECK(NearD(part.u0, 0.25, 1e-6) && NearD(part.u1, 0.75, 1e-6) && NearD(part.v1, stage.v1, 1e-6) &&
          NearD(part.v0, stage.v0 + 0.5 * (stage.v1 - stage.v0), 1e-6));
    // Placed toward the anchor, short of it, below the eyes, facing them, level.
    XrVector3f const eyes{0.2f, 1.7f, 0.0f};
    auto const toward = wu::Place(eyes, {0.0f, 0.0f, -1.0f}, XrVector3f{2.2f, 1.2f, 0.0f}, 1.2f, 1.0f, 0.12f, 0.75f);
    CHECK(toward.has_value());
    if (toward) {
        CHECK(NearXr(toward->pose.position, {1.2f, 1.58f, 0.0f}, 1e-4));
        CHECK(NearD(toward->widthM, 1.2, 1e-6) && NearD(toward->heightM, 0.9, 1e-6));
        XrVector3f const front = mevr::vr::overlay::Rotate(toward->pose.orientation, {0.0f, 0.0f, 1.0f});
        XrVector3f const toEyes{eyes.x - toward->pose.position.x, eyes.y - toward->pose.position.y, eyes.z - toward->pose.position.z};
        float const len = std::sqrt(toEyes.x * toEyes.x + toEyes.y * toEyes.y + toEyes.z * toEyes.z);
        CHECK(NearXr(front, {toEyes.x / len, toEyes.y / len, toEyes.z / len}, 1e-4));
        XrVector3f const across = mevr::vr::overlay::Rotate(toward->pose.orientation, {1.0f, 0.0f, 0.0f});
        CHECK(NearD(across.y, 0.0, 1e-5));
    }
    // An anchor close by: never nearer than kNearestM; no anchor: straight ahead.
    auto const close = wu::Place(eyes, {0.0f, 0.0f, -1.0f}, XrVector3f{0.2f, 1.2f, -0.6f}, 1.2f, 1.0f, 0.12f, 0.75f);
    CHECK(close && NearD(close->pose.position.z, -wu::kNearestM, 1e-4));
    auto const ahead = wu::Place(eyes, {0.6f, -0.8f, 0.0f}, std::nullopt, 1.2f, 1.0f, 0.0f, 0.75f);
    CHECK(ahead && NearXr(ahead->pose.position, {1.2f, 1.7f, 0.0f}, 1e-4));
    CHECK(!wu::Place(eyes, {0.0f, 0.0f, -1.0f}, std::nullopt, 0.0f, 1.0f, 0.0f, 0.75f));
    // PlaceDistance is Place's own: the far anchor's full distance, the near one's nearest, none's distanceM.
    CHECK(NearD(wu::PlaceDistance(eyes, XrVector3f{2.2f, 1.2f, 0.0f}, 1.0f), 1.0, 1e-5));
    CHECK(NearD(wu::PlaceDistance(eyes, XrVector3f{0.2f, 1.2f, -0.6f}, 1.0f), wu::kNearestM, 1e-5));
    CHECK(NearD(wu::PlaceDistance(eyes, std::nullopt, 0.95f), 0.95, 1e-5));
    // In the Mako's cockpit: toward its HUD anchor (the game's: 0.3 m up, 1.6 m out), kCockpitUpDeg above the eyes' level (not
    // at the anchor's height: that covered the extraction pod), kCockpitScale as wide to the eye as on foot (1.2 m at 0.95 m),
    // whichever way the head looks. A near anchor: the nearest distance, the same angles.
    XrVector3f const seat{0.0f, 1.2f, 0.0f};
    XrVector3f const hudAnchor{0.0f, 1.5f, -1.6f};
    double const upTan = std::tan(wu::kCockpitUpDeg * 3.14159265 / 180.0);
    wu::CockpitPlacement const cockpit = wu::InCockpit(seat, hudAnchor, 1.2f, 0.95f);
    CHECK(NearD(cockpit.belowM, -0.95 * upTan, 1e-5) && NearD(cockpit.widthM, 1.2 * wu::kCockpitScale, 1e-5));
    auto const atWindshield = wu::Place(seat, {1.0f, 0.0f, 0.0f}, hudAnchor, cockpit.widthM, 0.95f, cockpit.belowM, 0.5625f);
    CHECK(atWindshield && NearXr(atWindshield->pose.position, {0.0f, 1.2f + static_cast<float>(0.95 * upTan), -0.95f}, 1e-4));
    wu::CockpitPlacement const closeBy = wu::InCockpit(seat, {0.0f, 1.25f, -0.6f}, 1.2f, 0.95f);
    CHECK(NearD(closeBy.belowM, -wu::kNearestM * upTan, 1e-5) &&
          NearD(closeBy.widthM, 1.2 * wu::kCockpitScale * wu::kNearestM / 0.95, 1e-5));
    // The whole window around a cropped panel: the crop's corners land on the panel's corners.
    if (toward) {
        wu::Rect const crop{0.14f, 0.2245f, 0.86f, 0.7755f};
        wu::Panel const whole = wu::WholeWindow(*toward, crop);
        auto const corner = [](wu::Panel const& p, float u, float v) {
            XrVector3f const local{(u - 0.5f) * p.widthM, (0.5f - v) * p.heightM, 0.0f};
            XrVector3f const r = mevr::vr::overlay::Rotate(p.pose.orientation, local);
            return XrVector3f{p.pose.position.x + r.x, p.pose.position.y + r.y, p.pose.position.z + r.z};
        };
        CHECK(NearXr(corner(whole, crop.u0, crop.v0), corner(*toward, 0.0f, 0.0f), 1e-4));
        CHECK(NearXr(corner(whole, crop.u1, crop.v1), corner(*toward, 1.0f, 1.0f), 1e-4));
    }
    // Projected from the wrist: facing the eyes, level; its bottom edge aboveM over the wrist across the line of sight, so the eyes
    // see the wrist below it (not through it).
    XrVector3f const wrist{0.2f, 1.25f, -0.40f};
    auto const held = wu::WristPlace(eyes, wrist, 0.30f, 0.06f, 0.0f, 0.75f);
    CHECK(held.has_value());
    auto const bottomOf = [](wu::Panel const& p) {
        XrVector3f const up = mevr::vr::overlay::Rotate(p.pose.orientation, {0.0f, 1.0f, 0.0f});
        return XrVector3f{p.pose.position.x - up.x * 0.5f * p.heightM, p.pose.position.y - up.y * 0.5f * p.heightM,
            p.pose.position.z - up.z * 0.5f * p.heightM};
    };
    auto const below = [&](XrVector3f const& p) {  // how far below the eyes' level it looks (radians)
        float const dx = p.x - eyes.x, dz = p.z - eyes.z;
        return std::atan2(eyes.y - p.y, std::sqrt(dx * dx + dz * dz));
    };
    if (held) {
        CHECK(NearD(held->heightM, 0.225, 1e-6));
        XrVector3f const edge = bottomOf(*held);
        float const gx = edge.x - wrist.x, gy = edge.y - wrist.y, gz = edge.z - wrist.z;
        CHECK(NearD(std::sqrt(gx * gx + gy * gy + gz * gz), 0.06, 0.01));  // the gap
        CHECK(below(edge) < below(wrist) - 0.05f);                          // seen above the wrist, the gap between
        CHECK(held->pose.position.y > wrist.y + 0.1f);
        XrVector3f const front = mevr::vr::overlay::Rotate(held->pose.orientation, {0.0f, 0.0f, 1.0f});
        XrVector3f const toEyes{eyes.x - held->pose.position.x, eyes.y - held->pose.position.y, eyes.z - held->pose.position.z};
        float const len = std::sqrt(toEyes.x * toEyes.x + toEyes.y * toEyes.y + toEyes.z * toEyes.z);
        CHECK(NearXr(front, {toEyes.x / len, toEyes.y / len, toEyes.z / len}, 1e-4));
        CHECK(NearD(mevr::vr::overlay::Rotate(held->pose.orientation, {1.0f, 0.0f, 0.0f}).y, 0.0, 1e-5));
        // Unfolding: nothing at first, its bottom edge where it stays; whole once kUnfoldS has passed.
        auto const bottom = [](wu::Panel const& p) {
            XrVector3f const up = mevr::vr::overlay::Rotate(p.pose.orientation, {0.0f, 1.0f, 0.0f});
            return XrVector3f{p.pose.position.x - up.x * 0.5f * p.heightM, p.pose.position.y - up.y * 0.5f * p.heightM,
                p.pose.position.z - up.z * 0.5f * p.heightM};
        };
        wu::Panel const first = wu::Unfold(*held, 0.0f);
        CHECK(first.heightM < 0.01f && NearD(first.widthM, 0.30 * wu::kUnfoldWidth, 1e-5));
        CHECK(NearXr(bottom(first), bottom(*held), 1e-4));
        wu::Panel const half = wu::Unfold(*held, 0.5f * wu::kUnfoldS);
        CHECK(half.heightM > 0.5f * held->heightM && half.heightM < held->heightM && NearXr(bottom(half), bottom(*held), 1e-4));
        wu::Panel const done = wu::Unfold(*held, wu::kUnfoldS);
        CHECK(NearD(done.heightM, held->heightM, 1e-6) && NearXr(done.pose.position, held->pose.position, 1e-6));
        // The beam: from the wrist to the panel's bottom edge, in their plane, as wide as the panel.
        auto const beam = wu::BeamTo(wrist, *held);
        CHECK(beam.has_value());
        if (beam) {
            XrVector3f const b = bottom(*held);
            CHECK(NearXr(beam->pose.position, {0.5f * (wrist.x + b.x), 0.5f * (wrist.y + b.y), 0.5f * (wrist.z + b.z)}, 1e-4));
            float const dx = b.x - wrist.x, dy = b.y - wrist.y, dz = b.z - wrist.z;
            CHECK(NearD(beam->heightM, std::sqrt(dx * dx + dy * dy + dz * dz), 1e-4) && NearD(beam->widthM, 0.30, 1e-6));
            XrVector3f const top = mevr::vr::overlay::Rotate(beam->pose.orientation, {0.0f, 0.5f * beam->heightM, 0.0f});
            CHECK(NearXr({beam->pose.position.x + top.x, beam->pose.position.y + top.y, beam->pose.position.z + top.z}, b, 1e-4));
            XrVector3f const bx = mevr::vr::overlay::Rotate(beam->pose.orientation, {1.0f, 0.0f, 0.0f});
            XrVector3f const px = mevr::vr::overlay::Rotate(held->pose.orientation, {1.0f, 0.0f, 0.0f});
            CHECK(bx.x * px.x + bx.y * px.y + bx.z * px.z > 0.99f);
        }
        CHECK(!wu::BeamTo(bottom(*held), *held));  // the emitter on the edge: no fan
    }
    // Never in the face: a wrist at the eyes puts it WristNearest away (the minigame's 0.30 m: just past kWristNearestM, as wide
    // as kWristMaxWidthDeg there).
    CHECK(NearD(wu::WristNearest(0.10f), wu::kWristNearestM, 1e-6));
    CHECK(NearD(wu::WristNearest(0.30f), 0.15 / std::tan(30.0 * 3.14159265 / 180.0), 1e-4));
    auto const close2 = wu::WristPlace(eyes, {0.2f, 1.55f, -0.05f}, 0.30f, 0.06f, 0.05f, 0.75f);
    CHECK(close2.has_value());
    if (close2) {
        float const dx = close2->pose.position.x - eyes.x, dy = close2->pose.position.y - eyes.y, dz = close2->pose.position.z - eyes.z;
        CHECK(NearD(std::sqrt(dx * dx + dy * dy + dz * dz), wu::WristNearest(0.30f), 1e-4));
    }
    // A whole screen (the equipment's 0.55 m) from a wrist raised close: pushed out until it looks 60 degrees wide, along the
    // line of sight (the snapshot of 2026-11-04 23:05:10 had it 0.34 m away, 77 degrees).
    auto const menu = wu::WristPlace(eyes, {-0.10f, 1.30f, -0.18f}, 0.55f, 0.10f, 0.0f, 0.5625f);
    CHECK(menu.has_value());
    if (menu) {
        float const dx = menu->pose.position.x - eyes.x, dy = menu->pose.position.y - eyes.y, dz = menu->pose.position.z - eyes.z;
        float const reach = std::sqrt(dx * dx + dy * dy + dz * dz);
        CHECK(reach >= wu::WristNearest(0.55f) - 1e-4f);
        CHECK(2.0 * std::atan(0.275 / reach) * 180.0 / 3.14159265 <= wu::kWristMaxWidthDeg + 0.01);
    }
    CHECK(!wu::WristPlace(eyes, wrist, 0.0f, 0.06f, 0.05f, 0.75f));
    // On the wrist the minigame shows its frame only; in the room its whole stage.
    wu::Rect const skill = wu::WristCrop(wu::Screen::SkillGame);
    CHECK(skill.u0 < 0.226f && skill.u1 > 0.775f && skill.v0 < 0.12f && skill.v1 > 0.848f && skill.u0 > 0.15f);
    wu::Rect const skillRoom = wu::DefaultCrop(wu::Screen::SkillGame);
    CHECK(skillRoom.u0 == 0.0f && skillRoom.u1 == 1.0f);
    wu::Rect const shopWrist = wu::WristCrop(wu::Screen::Shop);
    CHECK(shopWrist.u0 == wu::DefaultCrop(wu::Screen::Shop).u0);
    // Shop needs a clean window backdrop (no Flash background of its own) and crops with margin around Store..Back (0.177..0.858).
    CHECK(wu::NeedsWindowBackdrop(wu::Screen::Shop) && !wu::NeedsWindowBackdrop(wu::Screen::Inventory) &&
          !wu::NeedsWindowBackdrop(wu::Screen::CharacterRecord) && !wu::NeedsWindowBackdrop(wu::Screen::None));
    CHECK(shopWrist.u0 < 0.177f && shopWrist.u1 > 0.858f && shopWrist.v0 == 0.0f && shopWrist.v1 == 1.0f);
    // PanelScaleFactor keeps native 1:1 resolution up to 2880 px (crisp cropped shop/equipment/squad screens) and downscales 4K+.
    CHECK(wu::PanelScaleFactor(0, 0) == 1u);
    CHECK(wu::PanelScaleFactor(1792, 1920) == 1u);
    CHECK(wu::PanelScaleFactor(2496, 2688) == 1u);
    CHECK(wu::PanelScaleFactor(2688, 2880) == 1u);
    CHECK(wu::PanelScaleFactor(3840, 2160) == 2u);
    CHECK(wu::PanelScaleFactor(6000, 3000) == 3u);
    CHECK(wu::PanelScaleFactor(16000, 16000) == 4u);
    // The loot shows its frame (measured: stage x 0.317..0.683, y 0.064..0.922) at the whole stage's scale.
    wu::Rect const loot = wu::DefaultCrop(wu::Screen::Loot);
    CHECK(loot.u0 < 0.317f && loot.u1 > 0.683f && loot.v0 < 0.064f && loot.v1 > 0.922f && loot.u0 > 0.2f && loot.u1 < 0.8f);
    CHECK(std::fabs(wu::RoomWidth(wu::Screen::Loot, 1.2f) - 1.2f * (loot.u1 - loot.u0)) < 1e-5f);
    CHECK(wu::RoomWidth(wu::Screen::Shop, 1.2f) == 1.2f);
    CHECK(NearD(wu::RoomBelowM(wu::Screen::Shop, 0.50f), 0.22, 1e-6));
    CHECK(NearD(wu::RoomBelowM(wu::Screen::Shop, 0.15f), 0.15, 1e-6));
    CHECK(NearD(wu::RoomBelowM(wu::Screen::Loot, 0.50f), 0.50, 1e-6));
    // The fan's picture: wide at the panel's edge, a point at the emitter, brighter there, premultiplied.
    std::vector<std::uint32_t> const fan = wu::BeamPixels(64, 0.6f, 0.8f, 1.0f);
    CHECK(fan.size() == 64u * 64u);
    auto const alpha = [&](int row, int column) { return static_cast<int>(fan[static_cast<std::size_t>(row) * 64 + column] >> 24); };
    CHECK(alpha(0, 8) > 0 && alpha(63, 8) == 0 && alpha(63, 32) > alpha(0, 32));
    CHECK(alpha(0, 0) == 0 && alpha(0, 32) > 0);
    // Premultiplied in linear light: each colour, decoded from sRGB, is at most alpha; blue (1.0) decodes to alpha itself.
    std::uint32_t const middle = fan[static_cast<std::size_t>(63) * 64 + 32];
    auto const linear = [](std::uint32_t b) {
        double const c = static_cast<double>(b & 0xFFu) / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    double const a63 = static_cast<double>(middle >> 24) / 255.0;
    CHECK(linear(middle) <= a63 + 0.01 && linear(middle >> 8) <= a63 + 0.01 && NearD(linear(middle >> 16), a63, 0.01));
}

void TestGalaxyHologram() {
    namespace gh = mevr::vr::galaxy_holo;
    // The table: ahead of the head's heading and below the eyes, facing the player, whatever the head's pitch.
    float const pitch = -0.5f;
    XrPosef const head{{std::sin(pitch * 0.5f), 0.0f, 0.0f, std::cos(pitch * 0.5f)}, {0.1f, 1.6f, 0.2f}};
    gh::TableSettings settings;
    gh::Table const table = gh::PlaceTable(head, settings);
    CHECK(NearD(table.pose.position.x, 0.1, 1e-5) && NearD(table.pose.position.y, 1.6 - settings.belowM, 1e-5) &&
          NearD(table.pose.position.z, 0.2 - settings.distanceM, 1e-5));
    CHECK(NearD(table.pose.orientation.w, 1.0, 1e-5));

    // A galaxy: the centre on the table's centre, the farthest object inside the rim, 'forward' away from the player.
    gh::Scene s;
    s.level = static_cast<std::uint8_t>(gh::Level::Galaxy);
    s.centre[0] = 1000.0f;
    auto add = [&](float x, float y, float z, std::uint8_t flags) {
        gh::Object& o = s.objects[s.objectCount++];
        o.position[0] = x; o.position[1] = y; o.position[2] = z;
        o.kind = static_cast<std::uint8_t>(gh::Kind::Cluster);
        o.flags = flags;
        std::snprintf(o.label, gh::kLabelBytes, "c%d", s.objectCount);
    };
    add(1000.0f, 0.0f, 0.0f, gh::kSelectable);        // at the centre
    add(3000.0f, 0.0f, 0.0f, gh::kSelectable);        // 2000 ahead (game X = the scene's forward)
    add(1000.0f, 2000.0f, 0.0f, gh::kSelectable);     // 2000 to the right
    add(1000.0f, 0.0f, 500.0f, 0);                    // above the plane, not selectable
    float const scale = gh::FitScale(s, table.radiusM);
    CHECK(NearD(scale, table.radiusM / (2000.0f * 1.15f), 1e-7));
    auto const placed = gh::PlaceObjects(s, table, settings);
    CHECK(placed.size() == 4);
    CHECK(NearD(gh::Length(gh::Sub(placed[0].position, table.pose.position)), 0.0, 1e-5));
    XrVector3f const ahead = gh::Sub(placed[1].position, table.pose.position);
    CHECK(ahead.z < -0.3f && NearD(ahead.x, 0.0, 1e-5) && NearD(ahead.y, 0.0, 1e-5));   // away from the player
    XrVector3f const side = gh::Sub(placed[2].position, table.pose.position);
    CHECK(side.x > 0.3f && NearD(side.z, 0.0, 1e-5));                                      // game right = room right
    CHECK(gh::Sub(placed[3].position, table.pose.position).y > 0.05f);                    // game up = room up

    // Picking: a ray from the hand through an object picks it; a ray a little off still does; the unselectable one never;
    // behind the hand, nothing.
    XrVector3f const hand{0.3f, 1.2f, 0.0f};
    for (int i : {0, 1, 2}) {
        XrVector3f const dir = gh::Sub(placed[static_cast<size_t>(i)].position, hand);
        CHECK(gh::Pick(hand, dir, placed, s) == i);
        CHECK(gh::Pick(hand, gh::Add(gh::Normalize(dir), XrVector3f{0.01f, 0.0f, 0.0f}), placed, s) == i);
    }
    CHECK(gh::Pick(hand, gh::Sub(placed[3].position, hand), placed, s) != 3);
    CHECK(gh::Pick(hand, gh::Mul(gh::Sub(placed[1].position, hand), -1.0f), placed, s) == -1);
    CHECK(gh::Pick(hand, {0.0f, 1.0f, 0.0f}, placed, s) == -1);  // straight up: nothing near

    // The pointer selects once per trigger press, on what's hovered.
    gh::Pointer pointer;
    CHECK(!pointer.Step(2, 0.0f, true) && pointer.Hovered() == 2);
    auto const pressed = pointer.Step(2, 0.7f, true);
    CHECK(pressed && *pressed == 2);
    CHECK(!pointer.Step(2, 0.5f, true));   // held (above the 0.4 release)
    CHECK(!pointer.Step(2, 0.3f, true));   // released
    CHECK(!pointer.Step(-1, 0.9f, true));  // pressed on nothing: no select ...
    CHECK(!pointer.Step(1, 0.9f, true));   // ... and moving onto something while held doesn't select either
    CHECK(!pointer.Step(1, 0.0f, false) && pointer.Hovered() == -1);

    // The game's screen: straight ahead is the centre; right is right, up is up; behind is nothing.
    gh::GameCamera cam;
    cam.valid = 1;
    cam.fovXDeg = 90.0f;
    cam.aspect = 2.0f;
    float const front[3] = {100.0f, 0.0f, 0.0f};
    float const rightUp[3] = {100.0f, 50.0f, 25.0f};
    float const behind[3] = {-100.0f, 0.0f, 0.0f};
    auto const c = gh::ToGameScreen(cam, front);
    auto const ru = gh::ToGameScreen(cam, rightUp);
    CHECK(c && NearD((*c)[0], 0.5, 1e-5) && NearD((*c)[1], 0.5, 1e-5));
    CHECK(ru && NearD((*ru)[0], 0.75, 1e-5) && NearD((*ru)[1], 0.25, 1e-5));  // tan 45 = 1: x 50/100 -> 0.75; y 25/(100/2) -> 0.25
    CHECK(!gh::ToGameScreen(cam, behind));
    // Turned 90 degrees right (yaw), a point on the game's +Y is straight ahead.
    cam.yaw = 1.5707963f;
    float const onY[3] = {0.0f, 100.0f, 0.0f};
    auto const y = gh::ToGameScreen(cam, onY);
    CHECK(y && NearD((*y)[0], 0.5, 1e-4) && NearD((*y)[1], 0.5, 1e-4));
    // Pitched down 30 degrees: a point below and ahead on that line is the centre.
    cam.yaw = 0.0f;
    cam.pitch = -0.5235988f;
    float const down[3] = {100.0f * std::cos(0.5235988f), 0.0f, -100.0f * std::sin(0.5235988f)};
    auto const d = gh::ToGameScreen(cam, down);
    CHECK(d && NearD((*d)[0], 0.5, 1e-4) && NearD((*d)[1], 0.5, 1e-4));

    // The picture: a label per labelled object, a halo on the hovered one, the galaxy's disc at the galaxy level.
    auto const list = gh::Build(s, table, settings, placed, 1, 0.0f);
    CHECK(list.labels.size() == 4);
    int halos = 0;
    for (auto const& sp : list.sprites) {
        halos += sp.style == gh::SpriteStyle::Halo ? 1 : 0;
    }
    CHECK(halos == 1);
    bool galaxyDisc = false;
    for (auto const& disc : list.discs) {
        galaxyDisc = galaxyDisc || disc.style == gh::DiscStyle::Galaxy;
    }
    CHECK(galaxyDisc);
    CHECK(!gh::Describe(s).empty());

    // The window on the projector's hologram (measured 2026-11-04: its normal 29 degrees off vertical, toward the player): the
    // quad's front faces the head, its +X is level and the head's right, its +Y climbs the disc away from the head. A normal
    // given from below turns to the head's side; a flat disc takes the head's right.
    float const tilt = 29.3f * 0.01745329f;
    XrVector3f const discCentre{0.0f, 1.0f, -3.7f};
    XrVector3f const discNormal{0.0f, std::cos(tilt), std::sin(tilt)};
    XrVector3f const eye{0.0f, 1.7f, 0.0f};
    for (XrVector3f const n : {discNormal, gh::Mul(discNormal, -1.0f)}) {
        XrPosef const pose = gh::DiscPose(discCentre, n, eye);
        XrVector3f const qx = mevr::vr::overlay::Rotate(pose.orientation, {1.0f, 0.0f, 0.0f});
        XrVector3f const qy = mevr::vr::overlay::Rotate(pose.orientation, {0.0f, 1.0f, 0.0f});
        XrVector3f const qz = mevr::vr::overlay::Rotate(pose.orientation, {0.0f, 0.0f, 1.0f});
        CHECK(NearD(gh::Dot(qz, discNormal), 1.0, 1e-5));
        CHECK(NearD(qx.x, 1.0, 1e-5) && NearD(qx.y, 0.0, 1e-5));
        CHECK(qy.y > 0.4f && qy.z < -0.8f);
        CHECK(NearD(pose.position.z, -3.7, 1e-6));
    }
    XrPosef const flat = gh::DiscPose(discCentre, {0.0f, 1.0f, 0.0f}, eye);
    XrVector3f const flatX = mevr::vr::overlay::Rotate(flat.orientation, {1.0f, 0.0f, 0.0f});
    XrVector3f const flatY = mevr::vr::overlay::Rotate(flat.orientation, {0.0f, 1.0f, 0.0f});
    CHECK(NearD(flatX.x, 1.0, 1e-5) && flatY.z < -0.99f);
}

// The sequels' galaxy map picked by a ray (core/vr/GalaxyRay, lane GXR).
void TestGalaxyRay() {
    namespace gr = mevr::vr::galaxy_ray;
    namespace holo = mevr::vr::galaxy_holo;
    // The ray's point on the panel: the game's screen from its top left.
    gr::Panel panel;
    panel.pose.position = {0.0f, 1.0f, -1.0f};
    panel.widthM = 2.0f;
    panel.heightM = 1.0f;
    auto hit = gr::PanelHit({0.5f, 1.25f, 0.0f}, {0.0f, 0.0f, -1.0f}, panel);
    CHECK(hit && NearD(hit->u, 0.75) && NearD(hit->v, 0.25) && NearD(hit->distanceM, 1.0));
    CHECK(!gr::PanelHit({1.5f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, panel));   // beside it
    CHECK(!gr::PanelHit({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, panel));    // pointing away
    CHECK(!gr::PanelHit({0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, panel));    // along it
    // The panel on a disc: the window's crop widened back to the whole frame, the height by the game's aspect.
    gr::Panel const disc = gr::PanelOnDisc({0.0f, 1.0f, -1.0f}, {0.0f, 0.92f, 0.40f}, {0.0f, 1.7f, 0.0f}, 2.64f, 0.02f, 16.0f / 9.0f);
    CHECK(NearD(disc.widthM, 2.64 / 0.98) && NearD(disc.heightM, 2.64 / 0.98 * 9.0 / 16.0));
    // The screen ray is ToGameScreen's inverse.
    holo::GameCamera camera;
    camera.location[0] = 100.0f, camera.location[1] = 200.0f, camera.location[2] = 300.0f;
    camera.pitch = -0.3f, camera.yaw = 1.0f, camera.roll = 0.1f;
    camera.fovXDeg = 70.0f;
    camera.aspect = 16.0f / 9.0f;
    camera.valid = 1;
    auto const ray = gr::ScreenRay(camera, 0.3f, 0.6f);
    CHECK(ray.has_value());
    if (ray) {
        float const p[3] = {ray->origin[0] + 500.0f * ray->direction[0], ray->origin[1] + 500.0f * ray->direction[1],
            ray->origin[2] + 500.0f * ray->direction[2]};
        auto const uv = holo::ToGameScreen(camera, p);
        CHECK(uv && NearD((*uv)[0], 0.3, 1e-4) && NearD((*uv)[1], 0.6, 1e-4));
    }
    holo::GameCamera none;
    CHECK(!gr::ScreenRay(none, 0.5f, 0.5f));
    // The planet: the near side, and a ray grazing past the rim lands on it.
    gr::WorldRay along;
    along.direction = {1.0f, 0.0f, 0.0f};
    auto on = gr::SphereHit(along, {10.0f, 0.0f, 0.0f}, 2.0f);
    CHECK(on && NearD((*on)[0], 8.0) && NearD((*on)[1], 0.0));
    CHECK(!gr::SphereHit(along, {10.0f, 2.2f, 0.0f}, 2.0f));
    on = gr::SphereHit(along, {10.0f, 2.2f, 0.0f}, 2.0f, 1.2f);
    CHECK(on && NearD((*on)[0], 10.0) && NearD((*on)[1], 0.2));
    CHECK(!gr::SphereHit(along, {-10.0f, 0.0f, 0.0f}, 2.0f));  // behind
    // The nearest object on the screen, aspect-correct, within the tolerance.
    gr::Candidate const objects[] = {{0.5f, 0.5f, true}, {0.6f, 0.5f, true}, {0.58f, 0.5f, false}};
    CHECK(gr::Nearest(objects, 0.58f, 0.5f, 16.0f / 9.0f, 0.06f) == 1);
    CHECK(gr::Nearest(objects, 0.52f, 0.51f, 16.0f / 9.0f, 0.06f) == 0);
    CHECK(gr::Nearest(objects, 0.9f, 0.9f, 16.0f / 9.0f, 0.06f) == -1);
    // Rotators: Vector(rotator) and back; a world direction into a rotator's frame.
    auto const yp = gr::ToRotator({0.0f, 1.0f, 0.0f});
    CHECK(yp.yaw == 16384 && yp.pitch == 0);
    auto const up = gr::ToRotator({0.0f, 0.0f, 1.0f});
    CHECK(up.pitch == 16384);
    auto const local = gr::ToLocal({0.0f, 1.0f, 0.0f}, 0, 16384, 0);  // the frame turned 90 degrees: +Y is its forward
    CHECK(NearD(local[0], 1.0, 1e-4) && NearD(local[1], 0.0, 1e-4) && NearD(local[2], 0.0, 1e-4));
    auto const back = gr::ToRotator(gr::ToLocal({0.6f, 0.0f, 0.8f}, 0, 0, 0));
    CHECK(Near(back.pitch, static_cast<int>(std::lround(std::atan2(0.8, 0.6) * 32768.0 / 3.14159265358979)), 1) && back.yaw == 0);
}

void TestGalaxyMap() {
    // Projector geometry is measured in world space, not from the use prompt or
    // the map camera. A tilted/thick square must retain its in-plane radius.
    namespace holo = mevr::vr::galaxy_holo;
    auto radius = holo::ProjectorRadius({188.125, 188.125, 2}, {1, 0, 0}, {0, 1, 0});
    CHECK(radius && NearD(*radius, 188.125));
    double const q = std::sqrt(0.5);
    radius = holo::ProjectorRadius({200, 202 * q, 202 * q}, {1, 0, 0}, {0, q, q});
    CHECK(radius && NearD(*radius, 200));
    CHECK(!holo::ProjectorRadius({0, 0, 0}, {1, 0, 0}, {0, 1, 0}));
    CHECK(!holo::ProjectorRadius({200, -1, 200}, {1, 0, 0}, {0, 1, 0}));
    CHECK(!holo::ProjectorRadius({200, 200, 0}, {1, 0, 0}, {1, 0, 0}));
    {
        // The map's window on the projector (the owner, 2026-12-03: ME2's map a small disc, the relay cross-eyed).
        namespace gm = mevr::vr::galaxy_map;
        // A round window on a 16:9 capture is the disc's diameter tall, so that much wider; square, tall or a rectangle: the diameter.
        CHECK(NearD(gm::WindowWidthForDisc(2.64f, 16.0f / 9.0f, true), 2.64 * 16.0 / 9.0, 1e-4));
        CHECK(NearD(gm::WindowWidthForDisc(2.64f, 0.97f, true), 2.64, 1e-6) && NearD(gm::WindowWidthForDisc(2.64f, 16.0f / 9.0f, false), 2.64, 1e-6));
        CHECK(gm::WindowWidthForDisc(0.0f, 1.5f, true) == 0.0f && NearD(gm::WindowWidthForDisc(1.0f, 100.0f, true), 4.0, 1e-6));
        // The sequels' disc: ME1's size (3.01 x 0.7) from far enough away; its near edge kept 0.6 m ahead nearer; never below its own.
        float const tilt = 24.0f * 0.01745329f;
        CHECK(NearD(gm::SequelDiscRadiusM(1.88f, 0.7f, 4.0f, tilt), 3.01 * 0.7, 1e-4));
        float const closer = gm::SequelDiscRadiusM(1.88f, 0.7f, 2.2f, tilt);
        CHECK(closer > 1.88f * 0.7f && closer < 3.01f * 0.7f && NearD(2.2 - closer * std::cos(tilt), gm::kWindowNearEdgeM, 1e-4));
        CHECK(NearD(gm::SequelDiscRadiusM(1.88f, 0.7f, 1.6f, tilt), 1.88 * 0.7, 1e-6));
        CHECK(NearD(gm::SequelDiscRadiusM(1.88f, 0.7f, 0.0f, tilt), 1.88 * 0.7, 1e-6));
        CHECK(NearD(gm::SequelDiscRadiusM(4.0f, 0.7f, 9.0f, tilt), 4.0 * 0.7, 1e-6));
        // The sequels' window raised to ME1's look: ME2's projector 1.81 m below the head 1.7 m across (47 degrees) is lifted until
        // its centre is 14 degrees down; ME1's own (0.87 m below at 3.5 m) already is; 90 degrees, or numbers that aren't, leave it.
        float const lift = gm::SequelDiscLiftM(-1.81f, 0.0f, 1.7f, gm::kMe1WindowDropDeg);
        CHECK(NearD(-1.81 + lift, -1.7 * std::tan(14.0 * 0.01745329), 1e-4) && lift > 1.3f);
        CHECK(gm::SequelDiscLiftM(-0.87f, 0.0f, 3.5f, gm::kMe1WindowDropDeg) == 0.0f);
        CHECK(gm::SequelDiscLiftM(-1.81f, 0.0f, 1.7f, 90.0f) == 0.0f);
        CHECK(NearD(gm::SequelDiscLiftM(-1.0f, 0.5f, 0.0f, 14.0f), 1.5, 1e-6));  // straight below the head: up to its height
        CHECK(gm::SequelDiscLiftM(-9.0f, 0.0f, 0.5f, 0.0f) == gm::kMaxDiscLiftM);
        CHECK(gm::SequelDiscLiftM(std::nanf(""), 0.0f, 1.7f, 14.0f) == 0.0f);
        // The stereo converges on the centre, or on a nearer object in view (at 0.8 of its pivot's distance), never behind or off frame.
        gm::CameraPoint const relay{1000.0f, 100.0f, -50.0f};
        CHECK(NearD(gm::ConvergeAlong(4000.0f, nullptr, 0, 1.0f, 0.6f), 4000.0, 1e-3));
        CHECK(NearD(gm::ConvergeAlong(4000.0f, &relay, 1, 1.0f, 0.6f), 800.0, 1e-3));
        gm::CameraPoint const off[] = {{1000.0f, 2000.0f, 0.0f}, {-500.0f, 0.0f, 0.0f}, {9000.0f, 0.0f, 0.0f}};
        CHECK(NearD(gm::ConvergeAlong(4000.0f, off, 3, 1.0f, 0.6f), 4000.0, 1e-3));
        CHECK(NearD(gm::ConvergeAlong(0.0f, nullptr, 0, 1.0f, 0.6f), gm::kDefaultConvergeUU, 1e-3));
        gm::CameraPoint const touching{50.0f, 0.0f, 0.0f};
        CHECK(NearD(gm::ConvergeAlong(4000.0f, &touching, 1, 1.0f, 0.6f), gm::kMinConvergeUU, 1e-3));
    }
    CHECK(!holo::ProjectorRadius({200, 200, 0}, {0.5, 0, 0}, {0, 1, 0}));
    CHECK(!holo::ProjectorRadius({200, std::numeric_limits<double>::infinity(), 0}, {1, 0, 0}, {0, 1, 0}));
    namespace gm = mevr::vr::galaxy_map;
    gm::NativeTablePanel native;
    mevr::vr::galaxy_holo::TableSettings tableSettings;
    tableSettings.tiltDeg = 35;
    XrPosef head{{0, 0, 0, 1}, {0, 1.6f, 0}};
    auto first = native.Update(true, true, true, head, 0.5625f, tableSettings);
    CHECK(first.has_value());
    CHECK(NearD(first->width, 0.96, 1e-5) && NearD(first->height, 0.54, 1e-5));
    head.position.x = 1;
    auto orbit = native.Update(true, true, true, head, 0.5625f, tableSettings);
    CHECK(orbit && NearD(orbit->pose.position.x, first->pose.position.x));
    CHECK(!native.Update(true, true, false, head, 0.5625f, tableSettings));
    auto recovered = native.Update(true, true, true, head, 0.5625f, tableSettings);
    CHECK(recovered && NearD(recovered->pose.position.x, first->pose.position.x));
    CHECK(!native.Update(false, true, true, head, 0.5625f, tableSettings));
    auto reopened = native.Update(true, true, true, head, 0.5625f, tableSettings);
    CHECK(reopened && NearD(reopened->pose.position.x, 1));
    native.Reset();
    head.position.x = 2;
    CHECK(NearD(native.Update(true, true, true, head, 0.5625f, tableSettings)->pose.position.x, 2));
    CHECK(!native.Update(true, false, true, head, 0.5625f, tableSettings));
    CHECK(!native.Update(true, true, true, head, 0, tableSettings));
    // The observed exit sequence must never release/reacquire the CIC view in its middle.
    gm::ClosingHold close;
    CHECK(!close.Update(9, true, 1000));
    CHECK(close.Update(0, true, 1010));
    CHECK(close.Update(0, true, 1020));
    CHECK(close.Update(6, true, 1030));
    CHECK(close.Update(6, true, 1400));
    CHECK(!close.Update(0, true, 1410));
    CHECK(!close.Update(6, false, 1420));  // an unrelated cinematic cannot reacquire it
    CHECK(!close.Update(9, true, 2000));
    CHECK(close.Update(0, true, 2010));
    CHECK(!close.Update(0, true, 2160));  // no closing cinematic: bounded bridge
    CHECK(!close.Update(9, true, 3000));
    CHECK(close.Update(6, true, 3010));  // direct 9 -> 6 also works
    CHECK(!close.Update(6, true, 6010));  // stuck cinematic: bounded hold
    CHECK(!close.Update(9, true, 7000));
    CHECK(!close.Update(7, true, 7010));  // menus/load transitions never get the hold
    CHECK(!close.Update(0, false, 7020));
    CHECK(!close.Update(9, false, 8000));
    CHECK(!close.Update(0, false, 8010)); // a flat map owns no CIC view
    // The scale: a map centre 50,000 units ahead of its camera shown 0.9 m ahead.
    CHECK(gm::UnitsPerMeter(50000.0f, 0.9f).has_value() && NearD(*gm::UnitsPerMeter(50000.0f, 0.9f), 50000.0 / 0.9, 1e-1));
    CHECK(!gm::UnitsPerMeter(0.0f, 0.9f) && !gm::UnitsPerMeter(-5.0f, 0.9f) && !gm::UnitsPerMeter(100.0f, 0.0f));
    CHECK(*gm::UnitsPerMeter(1e12f, 0.5f) == gm::kMaxUnitsPerMeter && *gm::UnitsPerMeter(0.1f, 2.0f) == gm::kMinUnitsPerMeter);
    // The virtual screen: through the point 0.9 m ahead, 0.3 m below the eyes, as wide as the window is at that distance.
    float const tx = 0.8f;
    float const ty = 0.45f;
    auto const screen = gm::VirtualScreen(0.9f, 0.3f, tx, ty);
    CHECK(screen.has_value());
    CHECK(NearD(screen->pose.position.z, -0.9, 1e-6) && NearD(screen->pose.position.y, -0.3, 1e-6) && NearD(screen->width, 2.0 * 0.9 * tx, 1e-6) &&
          NearD(screen->height, 2.0 * 0.9 * ty, 1e-6));
    CHECK(!gm::VirtualScreen(0.0f, 0.3f, tx, ty) && !gm::VirtualScreen(0.9f, 0.3f, 0.0f, ty));
    // A point on the screen projects to the window where the quad's own UV puts it (the game pointer's pixel).
    for (float const qx : {-0.5f, -0.1f, 0.0f, 0.3f, 0.49f}) {
        for (float const qy : {-0.45f, 0.0f, 0.2f}) {
            XrVector3f const p{qx * screen->width, -0.3f + qy * screen->height, -0.9f};
            auto const uv = gm::ProjectToWindow(p, 0.3f, tx, ty);
            CHECK(uv.has_value() && NearD(uv->x, 0.5 + qx, 1e-5) && NearD(uv->y, 0.5 - qy, 1e-5));
        }
    }
    // Further along the same line from the camera: the same pixel (what the game's projection does at any depth).
    XrVector3f const closer{0.2f, -0.3f + 0.1f, -0.9f};
    XrVector3f const further{0.4f, -0.3f + 0.2f, -1.8f};
    auto const a = gm::ProjectToWindow(closer, 0.3f, tx, ty);
    auto const b = gm::ProjectToWindow(further, 0.3f, tx, ty);
    CHECK(a && b && NearD(a->x, b->x, 1e-5) && NearD(a->y, b->y, 1e-5));
    CHECK(!gm::ProjectToWindow({0.0f, 0.0f, 0.5f}, 0.3f, tx, ty));  // behind the camera
}

void TestSpectator() {
    namespace sp = mevr::vr::spectator;
    constexpr double kDeg = 180.0 / 3.14159265358979;
    // 85 degrees across a 16:9 picture: the vertical field from the aspect.
    CHECK(NearD(sp::TanHalfX(85.0f), std::tan(42.5 / kDeg), 1e-5));
    CHECK(NearD(sp::TanHalfY(85.0f, 1920, 1080), std::tan(42.5 / kDeg) * 9.0 / 16.0, 1e-5));
    CHECK(NearD(sp::TanHalfY(85.0f, 3840, 2160), sp::TanHalfY(85.0f, 1920, 1080), 1e-6));
    {
        XrFovf const f = sp::Fov(90.0f, 1600, 900);
        CHECK(NearD(f.angleLeft, -0.785398, 1e-4) && NearD(f.angleRight, 0.785398, 1e-4));
        CHECK(NearD(std::tan(f.angleUp), 900.0 / 1600.0, 1e-5) && NearD(f.angleDown, -f.angleUp, 1e-6));
    }
    // Rotation vectors round-trip; the angle between two orientations.
    {
        XrQuaternionf const q = AxisAngle(0.3 / 0.9695, 0.9 / 0.9695, -0.2 / 0.9695, 70);
        XrQuaternionf const back = sp::Exp(sp::Log(q));
        CHECK(NearD(back.x, q.x, 1e-4) && NearD(back.y, q.y, 1e-4) && NearD(back.z, q.z, 1e-4) && NearD(back.w, q.w, 1e-4));
        CHECK(NearD(sp::AngleBetween(AxisAngle(0, 1, 0, 10), AxisAngle(0, 1, 0, 50)) * kDeg, 40.0, 1e-3));
        XrQuaternionf const minus{-q.x, -q.y, -q.z, -q.w};  // the same orientation: the short way, 0 apart
        CHECK(NearD(sp::AngleBetween(q, minus), 0.0, 1e-3));
    }
    // The first step snaps; then a step toward a jump moves part of the way, never past it, and settles.
    {
        sp::Follow f;
        XrPosef const a{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.6f, 0.0f}};
        sp::Step(f, a, 0.011f, 0.25f);
        CHECK(f.valid && f.pose.position.y == 1.6f);
        XrPosef b = a;
        b.position.x = 1.0f;
        b.orientation = AxisAngle(0, 1, 0, 90);
        float lastX = 0.0f;
        double lastAngle = 90.0;
        bool monotonic = true;
        float atSmooth = 0.0f;
        for (int i = 1; i <= 200; ++i) {  // 2.2 s at 90 Hz
            sp::Step(f, b, 1.0f / 90.0f, 0.25f);
            double const angle = sp::AngleBetween(f.pose.orientation, b.orientation) * kDeg;
            monotonic = monotonic && f.pose.position.x >= lastX - 1e-6f && f.pose.position.x <= 1.0f + 1e-6f && angle <= lastAngle + 1e-3;
            lastX = f.pose.position.x;
            lastAngle = angle;
            if (i == 22) {
                atSmooth = f.pose.position.x;  // about smoothS in
            }
        }
        CHECK(monotonic);
        CHECK(atSmooth > 0.3f && atSmooth < 0.9f);
        CHECK(NearD(f.pose.position.x, 1.0, 1e-3) && lastAngle < 0.1);
        // A shaking target (5 mm at 15 Hz): the camera moves far less.
        sp::Snap(f, a);
        float most = 0.0f;
        for (int i = 0; i < 180; ++i) {
            XrPosef shake = a;
            shake.position.x = 0.005f * static_cast<float>(std::sin(2.0 * 3.14159265 * 15.0 * i / 90.0));
            sp::Step(f, shake, 1.0f / 90.0f, 0.25f);
            most = std::max(most, std::abs(f.pose.position.x));
        }
        CHECK(most < 0.001f);
        // smoothS 0: the head exactly.
        sp::Step(f, b, 1.0f / 90.0f, 0.0f);
        CHECK(f.pose.position.x == 1.0f);
        // A zero step changes nothing; a huge one is clamped and never blows up.
        sp::Snap(f, a);
        sp::Step(f, b, 0.0f, 0.25f);
        CHECK(f.pose.position.x == 0.0f);
        sp::Step(f, b, 100.0f, 0.25f);
        CHECK(f.pose.position.x > 0.0f && f.pose.position.x <= 1.0f && std::isfinite(f.pose.orientation.w));
    }
    // The publish history and the Draw's arm, as the scope capture's.
    {
        sp::Reset();
        CHECK(sp::Latest().state == sp::kOff);
        sp::Frame frame{};
        frame.state = sp::kCapturing;
        frame.pose.position = {1.0f, 0.0f, 0.0f};
        sp::Publish(frame);
        std::uint64_t const s1 = sp::LatestSequence();
        sp::NoteDrawArm(5);
        frame.pose.position = {2.0f, 0.0f, 0.0f};
        sp::Publish(frame);
        auto const forArm = sp::SequenceForArm(5);
        CHECK(forArm && *forArm == s1);
        auto const rendered = forArm ? sp::BySequence(*forArm) : std::nullopt;
        CHECK(rendered && rendered->pose.position.x == 1.0f);
        CHECK(sp::Latest().state == sp::kCapturing && sp::Latest().pose.position.x == 2.0f);
        std::uint64_t const resets = sp::Resets();
        sp::Reset();
        CHECK(sp::Resets() == resets + 1 && !sp::SequenceForArm(5) && sp::Latest().state == sp::kOff);
    }
    // fovDeg = auto (2026-11-23): the headset's whole horizontal field, the wider outer half doubled, capped.
    {
        XrFovf const left{-0.9599f, 0.7505f, 0.8378f, -0.8901f};   // a Quest 3's left eye, roughly (55 out, 43 in)
        XrFovf const right{-0.7505f, 0.9599f, 0.8378f, -0.8901f};
        auto const deg = sp::AutoFovDeg(left, right, 120.0f);
        CHECK(deg && NearD(*deg, 110.0, 0.1));
        XrFovf wide = right;
        wide.angleRight = 1.3f;  // 74.5 degrees out: 149 across, capped
        CHECK(sp::AutoFovDeg(left, wide, 120.0f) == std::optional<float>(120.0f));
        CHECK(!sp::AutoFovDeg(XrFovf{}, right, 120.0f));  // a zero FOV (nothing located yet)
        XrFovf nan = left;
        nan.angleLeft = std::numeric_limits<float>::quiet_NaN();
        CHECK(!sp::AutoFovDeg(nan, right, 120.0f));
        sp::Settings s;
        CHECK(s.fovAuto && sp::EffectiveFovDeg(s, deg) == *deg && sp::EffectiveFovDeg(s, std::nullopt) == s.fovDeg);
        s.fovAuto = false;
        CHECK(sp::EffectiveFovDeg(s, deg) == s.fovDeg);
        sp::NoteEyeFovs(left, right);
        auto const noted = sp::EyeFovs();
        CHECK(noted && noted->first.angleLeft == left.angleLeft && noted->second.angleRight == right.angleRight);
    }
    // The window's pace: 60 out of a 90 Hz Present stream, 60 out of 120, every one out of 45; 0 = always.
    {
        auto const shown = [](double presentHz, float hz, int presents) {
            sp::PresentPace pace;
            int count = 0;
            for (int i = 0; i < presents; ++i) {
                count += sp::PresentDue(pace, 1000000u + static_cast<std::uint64_t>(i * 1.0e6 / presentHz), hz) ? 1 : 0;
            }
            return count;
        };
        CHECK(std::abs(shown(90.0, 60.0f, 900) - 600) <= 2);
        CHECK(std::abs(shown(120.0, 60.0f, 1200) - 600) <= 2);
        CHECK(shown(45.0, 60.0f, 450) == 450);
        CHECK(shown(90.0, 0.0f, 90) == 90);
    }
    // Eye-view streamer mirror (2026-12-12): binocular vertical-preserving 16:9 plan, cubic vertical round-trip,
    // horizon roll-leveling and border-free stabilization.
    {
        // VerticalStretch / VerticalUnstretch exact round-trip across center and far off-screen values.
        for (float k : {0.0f, 0.2f, 0.35f, 0.40f}) {
            for (float y : {-2.5f, -1.0f, -0.5f, 0.0f, 0.5f, 1.0f, 2.5f}) {
                float const s = sp::VerticalStretch(y, k);
                float const back = sp::VerticalUnstretch(s, k);
                CHECK(NearD(back, y, 1e-5));
            }
        }
        // Quest 3 asymmetric binocular FOV (-54..40 left, -40..54 right, +44..-55 vertical).
        float const d = 3.14159265358979f / 180.0f;
        XrFovf const q3L{-54.0f * d, 40.0f * d, 44.0f * d, -55.0f * d};
        XrFovf const q3R{-40.0f * d, 54.0f * d, 44.0f * d, -55.0f * d};
        sp::EyePlan const full = sp::PlanEyeView(q3L, q3R, 1920, 1080, sp::kViewFull, sp::kStabGentle);
        sp::EyePlan const wide = sp::PlanEyeView(q3L, q3R, 1920, 1080, sp::kViewWide, sp::kStabGentle);
        sp::EyePlan const tight = sp::PlanEyeView(q3L, q3R, 1920, 1080, sp::kViewTight, sp::kStabGentle);
        CHECK(full.valid && wide.valid && tight.valid);
        // Binocular width beats a single eye's 80 deg symmetric limit, and Full captures substantially more vertical than Tight.
        CHECK(full.hFovDeg > 100.0f && full.vFovDeg > 84.0f);
        CHECK(full.verticalCurve > 0.25f && wide.verticalCurve == 0.0f && tight.verticalCurve == 0.0f);
        CHECK(wide.vFovDeg > tight.vFovDeg + 10.0f && full.vFovDeg > wide.vFovDeg + 12.0f);
        // Center stays exact 1:1 (tanHalfY == tanHalfX / (16/9)), and yCenter shifts downward to match Quest 3's -55/+44 bias.
        CHECK(NearD(full.tanHalfY, full.tanHalfX * 9.0 / 16.0, 1e-4));
        CHECK(full.yCenter < -0.10f);
        // Horizon roll leveling removes a 10-degree head tilt while keeping forward identical.
        XrQuaternionf const yawPitch = sp::Multiply(AxisAngle(0, 1, 0, 25), AxisAngle(1, 0, 0, -10));
        XrQuaternionf const tilted = sp::Multiply(yawPitch, AxisAngle(0, 0, 1, -10));
        XrQuaternionf const leveled = sp::LevelHorizon(tilted, 12.0f);
        XrVector3f const fwdBefore = sp::Rotate(tilted, {0.0f, 0.0f, -1.0f});
        XrVector3f const fwdAfter = sp::Rotate(leveled, {0.0f, 0.0f, -1.0f});
        CHECK(NearD(fwdBefore.x, fwdAfter.x, 1e-4) && NearD(fwdBefore.y, fwdAfter.y, 1e-4) && NearD(fwdBefore.z, fwdAfter.z, 1e-4));
        CHECK(sp::AngleBetween(leveled, yawPitch) * kDeg < 0.15);
        // Stabilization damps a sudden yaw jump and always stays strictly inside the binocular envelope (zero black borders).
        sp::EyeStabilizer stab;
        sp::StepEyeStabilizer(stab, tilted, 1.0f / 90.0f, sp::kStabGentle, full);
        XrQuaternionf const jumped = sp::Multiply(AxisAngle(0, 1, 0, 45), AxisAngle(1, 0, 0, -10));  // 20 deg sudden turn
        sp::StabilizedView const stepped = sp::StepEyeStabilizer(stab, jumped, 1.0f / 90.0f, sp::kStabGentle, full);
        CHECK(stepped.clampedFraction < 1.0f && stepped.clampedFraction > 0.0f);
        // Verify all 4 output corners of the stabilized camera land strictly inside the binocular envelope.
        for (float nx : {-1.0f, 1.0f}) {
            for (float ny : {-1.0f, 1.0f}) {
                float const tx = nx * full.tanHalfX;
                float const ty = full.yCenter + full.tanHalfY * sp::VerticalStretch(ny, full.verticalCurve);
                float const inv = 1.0f / std::sqrt(tx * tx + ty * ty + 1.0f);
                XrVector3f const dh = sp::Rotate(stepped.delta, {tx * inv, ty * inv, -inv});
                CHECK(dh.z < -0.05f);
                float const hx = dh.x / -dh.z, hy = dh.y / -dh.z;
                CHECK(hx >= full.envTanL && hx <= full.envTanR && hy >= full.envTanD && hy <= full.envTanU);
            }
        }
        // kStabOff returns the exact raw head orientation with identity delta.
        sp::StabilizedView const raw = sp::StepEyeStabilizer(stab, tilted, 1.0f / 90.0f, sp::kStabOff, full);
        CHECK(sp::AngleBetween(raw.orientation, tilted) * kDeg < 1e-3 && raw.clampedFraction == 1.0f);
        // Canted per-eye poses (e.g. Quest Pro +-10 deg yaw cant): midpoint is centered and projecting each eye's
        // canted FOV into the midpoint head frame produces a symmetric [-53, +53] binocular envelope (no right smear).
        XrQuaternionf const leftCant = sp::Exp({0.0f, 10.0f * d, 0.0f});
        XrQuaternionf const rightCant = sp::Exp({0.0f, -10.0f * d, 0.0f});
        XrQuaternionf const mid = sp::MidpointOrientation(leftCant, rightCant);
        CHECK(sp::AngleBetween(mid, {0.0f, 0.0f, 0.0f, 1.0f}) * kDeg < 1e-3);
        XrFovf const qpL{-43.0f * d, 53.0f * d, 48.0f * d, -48.0f * d};
        XrFovf const qpR{-53.0f * d, 43.0f * d, 48.0f * d, -48.0f * d};
        XrFovf const projL = sp::ProjectFovIntoFrame(qpL, sp::Multiply(sp::Conjugate(mid), leftCant));
        XrFovf const projR = sp::ProjectFovIntoFrame(qpR, sp::Multiply(sp::Conjugate(mid), rightCant));
        CHECK(NearD(projL.angleLeft / d, -53.0, 2.5) && NearD(projR.angleRight / d, 53.0, 2.5));
        sp::EyePlan const qpPlan = sp::PlanEyeView(projL, projR, 1920, 1080, sp::kViewFull, sp::kStabGentle);
        CHECK(qpPlan.valid && NearD(-qpPlan.envTanL, qpPlan.envTanR, 0.05));
        // Identity eyeToHead returns bit-identical FOV.
        XrFovf const ident = sp::ProjectFovIntoFrame(q3R, {0.0f, 0.0f, 0.0f, 1.0f});
        CHECK(ident.angleLeft == q3R.angleLeft && ident.angleRight == q3R.angleRight &&
              ident.angleUp == q3R.angleUp && ident.angleDown == q3R.angleDown);
    }
}

void TestSceneCaptureScope() {
    namespace sc = mevr::vr::scene_capture;
    // A capture's passes run with no eye: index -1, no skipped passes, and the eye's one-Draw finish isn't theirs.
    sc::EyeRenderState const eye{0, true, true, true};
    sc::EyeRenderState const during = sc::DuringCapture(eye);
    CHECK(during.renderIndex == -1);
    CHECK(!during.skipPasses);
    CHECK(!during.oneDrawFinish && !during.oneDrawCheck);
    // The final pass: an eye's goes to the backbuffer; a capture's to its own target, once that is known and has a size.
    CHECK(sc::ChooseFinalTarget(0, true, 512, 288) == sc::FinalTarget::Backbuffer);
    CHECK(sc::ChooseFinalTarget(1, true, 512, 288) == sc::FinalTarget::CaptureTarget);
    CHECK(sc::ChooseFinalTarget(1, false, 512, 288) == sc::FinalTarget::Backbuffer);
    CHECK(sc::ChooseFinalTarget(1, true, 0, 288) == sc::FinalTarget::Backbuffer);
    // The recorder's expected draws leave out the captures' (the counter wraps safely, and never goes below zero).
    CHECK(sc::EyeDrawsIssued(5100, 100, 1000) == 4000);
    CHECK(sc::EyeDrawsIssued(100, 0xFFFFFF00u, 0) == 356);
    CHECK(sc::EyeDrawsIssued(100, 50, 60) == 0);
    // Pooled scene depth clear matching: exact size always passes; oversized pooled target (e.g. 2118x1920 widened by a
    // 2118x1192 SceneCapture2D, or 1920x1920 from a 1080p capture, when the eye backbuffer is 1792x1920) passes only when
    // the active viewport matches the eye at origin (0,0) and rejects square power-of-two shadow maps (e.g. 2048x2048).
    CHECK(sc::SceneDepthMatchesEye(1792, 1920, 1, 1792, 1920, false, 0.0f, 0.0f, 0.0f, 0.0f));
    CHECK(sc::SceneDepthMatchesEye(2118, 1920, 1, 1792, 1920, true, 0.0f, 0.0f, 1792.0f, 1920.0f));
    CHECK(sc::SceneDepthMatchesEye(1920, 1920, 1, 1792, 1920, true, 0.0f, 0.0f, 1792.0f, 1920.0f));  // 1080p widened pool (non-PoT)
    CHECK(!sc::SceneDepthMatchesEye(2118, 1920, 1, 1792, 1920, true, 0.0f, 0.0f, 2118.0f, 1192.0f)); // SceneCapture2D viewport
    CHECK(!sc::SceneDepthMatchesEye(2048, 2048, 1, 1792, 1920, true, 0.0f, 0.0f, 1792.0f, 1920.0f)); // square PoT shadow map w/ stale eye vp
    CHECK(!sc::SceneDepthMatchesEye(4096, 4096, 1, 2048, 2048, true, 0.0f, 0.0f, 2048.0f, 2048.0f, false)); // square eye + depth-only PoT shadow
    CHECK(!sc::SceneDepthMatchesEye(2118, 1920, 1, 1792, 1920, true, 100.0f, 0.0f, 1792.0f, 1920.0f)); // non-zero viewport origin
    CHECK(!sc::SceneDepthMatchesEye(2118, 1920, 1, 1792, 1920, true, 0.0f, 0.0f, 1792.5f, 1920.0f));   // fractional viewport width
    CHECK(!sc::SceneDepthMatchesEye(2118, 1920, 1, 1792, 1920, false, 0.0f, 0.0f, 0.0f, 0.0f));        // no viewport
    CHECK(!sc::SceneDepthMatchesEye(2118, 1920, 4, 1792, 1920, true, 0.0f, 0.0f, 1792.0f, 1920.0f));   // MSAA rejected
    CHECK(!sc::SceneDepthMatchesEye(1792, 1920, 1, 0, 1920, true, 0.0f, 0.0f, 1792.0f, 1920.0f));
    // Drawn-camera arm resolution: when the game thread has already advanced to frame N+1 before frame N renders,
    // matching the render thread's ViewMatrix + PreViewTranslation resolves frame N's exact arm (never N+1).
    {
        auto makeRec = [](std::uint64_t seq, std::uint64_t arm, float yawRad, float x) {
            sc::DrawnCameraRecord r{};
            r.seq = seq;
            r.arm = arm;
            float const c = std::cos(yawRad), s = std::sin(yawRad);
            r.rot[0] = c; r.rot[1] = -s; r.rot[2] = 0.0f;
            r.rot[3] = s; r.rot[4] = c;  r.rot[5] = 0.0f;
            r.rot[6] = 0.0f; r.rot[7] = 0.0f; r.rot[8] = 1.0f;
            r.pos[0] = x; r.pos[1] = 100.0f; r.pos[2] = 350.0f;
            return r;
        };
        sc::DrawnCameraRecord const ring[4] = {
            makeRec(10, 500, 0.00f, 10.0f),
            makeRec(11, 501, 0.05f, 10.0f),  // game thread already built N+1 (~2.9 deg turned)
            makeRec(12, 502, 0.05f, 10.0f),  // still head duplicate of 501
            makeRec(13, 503, 0.05f, 10.0f),  // still head duplicate of 501
        };
        std::uint64_t matched = 0;
        // Render thread draws frame 10 while game thread already wrote 11..13 -> must pick arm 500, seq 10!
        CHECK(sc::MatchDrawnCameraArm(ring, 4, ring[0].rot, ring[0].pos, 9, &matched) == 500);
        CHECK(matched == 10);
        // Still head across frames 11..13 -> FIFO picks 11 (arm 501), then 12 (arm 502), then 13 (arm 503).
        CHECK(sc::MatchDrawnCameraArm(ring, 4, ring[1].rot, ring[1].pos, 10, &matched) == 501);
        CHECK(matched == 11);
        CHECK(sc::MatchDrawnCameraArm(ring, 4, ring[2].rot, ring[2].pos, 11, &matched) == 502);
        CHECK(matched == 12);
        CHECK(sc::MatchDrawnCameraArm(ring, 4, ring[3].rot, ring[3].pos, 12, &matched) == 503);
        CHECK(matched == 13);
        // Re-rendered already-consumed camera -> returns arm 503 with matched == 0 (never moves lastConsumedSeq).
        CHECK(sc::MatchDrawnCameraArm(ring, 4, ring[3].rot, ring[3].pos, 13, &matched) == 503);
        CHECK(matched == 0);
        // Slow head turn (~0.25 deg) whose own frame is missing must NOT match and consume future frame N+1.
        auto const slowTurn = makeRec(14, 504, 0.05f - 0.0043f, 10.0f);
        CHECK(sc::MatchDrawnCameraArm(ring, 4, slowTurn.rot, slowTurn.pos, 10, &matched) == 0);
        CHECK(matched == 0);
        // NaN record in ring cannot win Pass 1, and NaN query returns 0.
        sc::DrawnCameraRecord nanRing[2] = {makeRec(20, 600, 0.0f, 10.0f), makeRec(21, 601, 0.0f, 10.0f)};
        nanRing[0].rot[4] = std::numeric_limits<float>::quiet_NaN();
        CHECK(sc::MatchDrawnCameraArm(nanRing, 2, nanRing[1].rot, nanRing[1].pos, 19, &matched) == 601);
        CHECK(matched == 21);
        CHECK(sc::MatchDrawnCameraArm(nanRing, 2, nanRing[0].rot, nanRing[0].pos, 19, &matched) == 0);
        // Still-head FIFO lag cap: orphaned unrendered seqs (1..10) cannot pin matching 10 frames behind newestSeq (14).
        sc::DrawnCameraRecord const lagRing[6] = {
            makeRec(1, 701, 0.0f, 10.0f), makeRec(2, 702, 0.0f, 10.0f), makeRec(11, 711, 0.0f, 10.0f),
            makeRec(12, 712, 0.0f, 10.0f), makeRec(13, 713, 0.0f, 10.0f), makeRec(14, 714, 0.0f, 10.0f),
        };
        CHECK(sc::MatchDrawnCameraArm(lagRing, 6, lagRing[0].rot, lagRing[0].pos, 0, &matched) == 711);
        CHECK(matched == 11);
        // Unrelated camera (e.g. reflection or cut not in ring) -> 0.
        auto const other = makeRec(99, 999, 1.2f, -500.0f);
        CHECK(sc::MatchDrawnCameraArm(ring, 4, other.rot, other.pos, 13, &matched) == 0);
    }
}

void TestScopeCapture() {
    namespace c = mevr::vr::scope_capture;
    namespace s = mevr::vr::sights;
    constexpr double kDeg = 180.0 / 3.14159265358979;
    // 22 degrees at 4x hold 5.5 degrees of the world (true magnification: tan(11) / 4); the margin widens the tangent.
    double const world = 2.0 * std::atan(std::tan(11.0 / kDeg) / 4.0) * kDeg;
    CHECK(NearD(c::FovDeg(22.0f, 4.0f, 0.0f), world, 1e-3));
    CHECK(NearD(std::tan(c::FovDeg(22.0f, 4.0f, 0.25f) / 2.0 / kDeg), 1.25 * std::tan(world / 2.0 / kDeg), 1e-5));
    CHECK(NearD(c::FovDeg(22.0f, 1.5f, 0.0f), 2.0 * std::atan(std::tan(11.0 / kDeg) / 1.5) * kDeg, 1e-3));
    CHECK(c::FovDeg(22.0f, 0.5f, 0.0f) == c::FovDeg(22.0f, 1.0f, 0.0f));  // never wider than the unmagnified picture
    CHECK(c::FovDeg(std::numeric_limits<float>::quiet_NaN(), 4.0f, 0.0f) == 10.0f);
    CHECK(NearD(c::TanHalf(90.0f), 1.0, 1e-6));
    CHECK(c::PictureDeg(22.0f, 0.02f) == 22.0f);
    CHECK(NearD(c::PictureDeg(0.0f, 0.02f), 2.0 * std::atan(0.4) * kDeg, 1e-3));  // the physical lens seen from 5 cm
    CHECK(c::NearPlaneUnits(59.0f, 20.0f) == 79.0f && c::NearPlaneUnits(-5.0f, 0.0f) == 10.0f);
    // The camera looks along `forward` with its up toward `up`.
    {
        XrVector3f const forward{0.3f, -0.1f, -0.9f};
        auto const q = c::CameraOrientation(forward, {0.0f, 1.0f, 0.0f});
        CHECK(q.has_value());
        if (q) {
            XrVector3f const look = mevr::vr::overlay::Rotate(*q, {0.0f, 0.0f, -1.0f});
            XrVector3f const up = mevr::vr::overlay::Rotate(*q, {0.0f, 1.0f, 0.0f});
            float const n = std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
            CHECK(NearD(look.x, forward.x / n, 1e-5) && NearD(look.y, forward.y / n, 1e-5) && NearD(look.z, forward.z / n, 1e-5));
            CHECK(up.y > 0.9f && NearD(up.x * look.x + up.y * look.y + up.z * look.z, 0.0, 1e-5));
        }
        CHECK(!c::CameraOrientation({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}));
        CHECK(!c::CameraOrientation({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}));
    }
    // The publish history and which pose a Draw rendered.
    {
        c::Reset();
        c::Capture first{};
        first.state = c::kCapturing;
        first.pose.position = {1.0f, 0.0f, 0.0f};
        c::Publish(first);
        std::uint64_t const s1 = c::LatestSequence();
        c::NoteDrawArm(77);   // the Draw that latched arm 77 renders publish s1
        c::NoteDrawArm(77);   // another view of the same Draw
        c::Capture second = first;
        second.pose.position = {2.0f, 0.0f, 0.0f};
        c::Publish(second);
        c::NoteDrawArm(78);
        auto const forArm = c::SequenceForArm(77);
        CHECK(forArm && *forArm == s1);
        auto const rendered = forArm ? c::BySequence(*forArm) : std::nullopt;
        CHECK(rendered && rendered->pose.position.x == 1.0f);
        CHECK(c::SequenceForArm(78) && *c::SequenceForArm(78) == s1 + 1);
        CHECK(!c::SequenceForArm(0) && !c::SequenceForArm(99));
        CHECK(c::Latest().state == c::kCapturing && c::Latest().pose.position.x == 2.0f);
        for (int i = 0; i < c::kHistory; ++i) {
            c::Publish(second);
        }
        CHECK(!c::BySequence(s1));  // fell out of the history
        std::uint64_t const resets = c::Resets();
        c::Reset();
        CHECK(c::Latest().state == c::kOff && !c::SequenceForArm(77));
        CHECK(c::Resets() == resets + 1);  // the host drops its texture view: a reloaded mod's generations start again
    }
    // The D3D texture behind the resource: a fake object graph (resource -> RHI object -> texture).
    {
        std::uint64_t memory[64] = {};
        auto const addr = [&](int i) { return reinterpret_cast<std::uint64_t>(&memory[i]); };
        std::uint64_t const texture = addr(40);
        memory[0] = 0x140001000ull;  // the resource's vtable (an image address: not a texture)
        memory[3] = addr(20);        // resource +0x18: the RHI reference
        memory[20] = 0x140002000ull;  // its vtable
        memory[22] = texture;         // RHI object +0x10: the D3D texture
        auto const read = [&](std::uint64_t a) -> std::optional<std::uint64_t> {
            if (a < addr(0) || a >= addr(64)) {
                return std::nullopt;
            }
            return *reinterpret_cast<std::uint64_t const*>(a);
        };
        auto const isTexture = [&](std::uint64_t p) { return p == texture; };
        c::TexturePath const path = c::FindTexture(addr(0), read, isTexture);
        CHECK(path.Valid() && path.first == 0x18 && path.second == 0x10 && path.texture == texture);
        CHECK(c::FindTexture(addr(0), read, isTexture, path).texture == texture);  // through the hint
        CHECK(!c::FindTexture(addr(0), read, [](std::uint64_t) { return false; }).Valid());
        CHECK(!c::FindTexture(0, read, isTexture).Valid());
        memory[5] = texture;  // a direct reference at +0x28: the first in address order (+0x18's) still wins
        CHECK(c::FindTexture(addr(0), read, isTexture).first == 0x18);
    }
    // The picture samples the capture through the same projection as the eye copy: the sight line lands at the capture's
    // centre, and the picture's edge (11 degrees seen, 4x) inside its frustum with the margin's room.
    {
        auto const lens = s::MakeLens({0.0f, 0.0f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, 0.02f);
        CHECK(lens.has_value());
        if (!lens) {
            return;
        }
        s::Eyepiece const ep{22.0f, 0.05f, 0.70f};
        XrVector3f const eye{0.0f, 0.0f, -0.2f};
        s::Lens picture{};
        auto const view = s::VirtualView(*lens, eye, ep, picture);
        CHECK(view.has_value());
        auto const orientation = c::CameraOrientation({0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});
        CHECK(orientation.has_value());
        if (!view || !orientation) {
            return;
        }
        float const fov = c::FovDeg(22.0f, 4.0f, 0.25f);
        float const t = c::TanHalf(fov);
        float const half = std::atan(t);
        XrPosef const capture{*orientation, {0.0f, 0.0f, -0.5f}};
        XrFovf const frustum{-half, half, half, -half};
        float u = 0.0f;
        float v = 0.0f;
        XrVector3f const centre = s::FocusPoint(eye, s::LensDirection(picture, *view, 0.0f, 0.0f, 4.0f), lens->axis, 40.0f);
        CHECK(s::Project(capture, frustum, centre, u, v) && NearD(u, 0.5, 1e-4) && NearD(v, 0.5, 1e-4));
        XrVector3f const edge = s::FocusPoint(eye, s::LensDirection(picture, *view, 1.0f, 0.0f, 4.0f), lens->axis, 40.0f);
        // (0.3 m of parallax between the eye and the capture at 40 m: under 1%.)
        CHECK(s::Project(capture, frustum, edge, u, v) && NearD(u, 0.5 + 0.5 / 1.25, 5e-3) && NearD(v, 0.5, 1e-4));
        XrVector3f const top = s::FocusPoint(eye, s::LensDirection(picture, *view, 0.0f, 1.0f, 4.0f), lens->axis, 40.0f);
        CHECK(s::Project(capture, frustum, top, u, v) && v < 0.5f);  // the picture's top is the texture's top
    }
}

// The level camera (core/vr/ViewLevel, research/24): rotator angles, the gate, the camera modes, the
// last-minute window, the change log and the recoil pulse.
void TestViewLevel() {
    namespace vl = mevr::vr::view_level;
    // Rotator components wrap: a slightly-down pitch is stored as a large positive number.
    CHECK(vl::Signed(0) == 0 && vl::Signed(100) == 100 && vl::Signed(65436) == -100 && vl::Signed(-100) == -100);
    CHECK(vl::Signed(32767) == 32767 && vl::Signed(32768) == -32768 && vl::Signed(65536 + 5) == 5);
    CHECK(vl::Units(90.0) == 16384 && vl::Units(-0.5) == -91 && std::abs(vl::Degrees(16384) - 90.0) < 1e-9);
    CHECK(vl::Correction(5461) == -5461 && vl::Correction(65536 - 200) == 200 && vl::Correction(0) == 0);

    // The gate: holds only on foot, with a head-tracked view, the hand aiming, the host's head aim off,
    // out of cover and off ladders, in an allowed camera mode; the first reason that applies is given.
    vl::Inputs in;
    in.headTrackedView = in.handAim = in.onFoot = in.pawn = in.cameraModeAllowed = true;
    CHECK(vl::Decide(in) == vl::Why::Holding);
    vl::Inputs t = in;
    t.enabled = false;
    t.headTrackedView = false;
    CHECK(vl::Decide(t) == vl::Why::Off);
    t = in;
    t.headTrackedView = false;
    CHECK(vl::Decide(t) == vl::Why::NoView);
    t = in;
    t.headAim = true;
    CHECK(vl::Decide(t) == vl::Why::HeadAim);
    t = in;
    t.handAim = false;
    CHECK(vl::Decide(t) == vl::Why::NoHandAim);
    t = in;
    t.onFoot = false;
    CHECK(vl::Decide(t) == vl::Why::NotOnFoot);
    t = in;
    t.pawn = false;
    CHECK(vl::Decide(t) == vl::Why::NoPawn);
    t = in;
    t.cover = true;
    CHECK(vl::Decide(t) == vl::Why::Cover);
    t = in;
    t.ladder = true;
    CHECK(vl::Decide(t) == vl::Why::Ladder);
    t = in;
    t.cameraModeAllowed = false;
    CHECK(vl::Decide(t) == vl::Why::CameraMode);
    for (vl::Why why : {vl::Why::Holding, vl::Why::Off, vl::Why::CameraMode}) {
        CHECK(std::string(vl::Name(why)) != "?");
    }

    // Camera modes: on-foot explore, combat, aimed fire and sprint hold; the scope, cover, the Mako,
    // photo and cinematic modes keep the game's pitch (exact names: VehicleTightAim isn't TightAim).
    for (char const* mode : {"SFXCameraMode_Explore", "SFXCameraMode_ExploreStorm", "SFXCameraMode_Combat",
             "SFXCameraMode_CombatStorm", "SFXCameraMode_TightAim"}) {
        CHECK(vl::CameraModeAllows(mode));
    }
    for (char const* mode : {"SFXCameraMode_SniperAim", "SFXCameraMode_HipAimCover", "SFXCameraMode_EnterCover",
             "SFXCameraMode_Vehicle", "SFXCameraMode_VehicleTightAim", "SFXCameraMode_VehicleTightAimEx", "SFXCameraMode_Photo",
             "SFXCameraMode_PhotoFree", "SFXCameraMode_Cinematic", "SFXCameraMode_Interpolate", "none", ""}) {
        CHECK(!vl::CameraModeAllows(mode));
    }
    // ME3's roll hides Shepard's body (the owner, 2026-11-18): the roll's camera and the blends into and out of it only.
    CHECK(mevr::vr::HidesBodyForAction("SFXCameraMode_Roll", "", ""));
    CHECK(mevr::vr::HidesBodyForAction("SFXCameraMode_Interpolate", "SFXCameraMode_Combat", "SFXCameraMode_Roll"));
    CHECK(mevr::vr::HidesBodyForAction("SFXCameraMode_Interpolate", "SFXCameraMode_Roll", "SFXCameraMode_Explore"));
    CHECK(!mevr::vr::HidesBodyForAction("SFXCameraMode_Interpolate", "SFXCameraMode_Combat", "SFXCameraMode_Explore"));
    CHECK(!mevr::vr::HidesBodyForAction("SFXCameraMode_Melee", "", ""));
    CHECK(!mevr::vr::HidesBodyForAction("SFXCameraMode_Combat", "SFXCameraMode_Roll", "SFXCameraMode_Roll"));
    CHECK(!mevr::vr::HidesBodyForAction("SFXCameraMode_RollEx", "", ""));

    // The window: a minute of one-second buckets. 30 seconds of rifle fire, a 0.1-degree kick per shot
    // (18 units) put back each tick: the game moved the pitch +540 units, the hold put back -540.
    vl::Window window;
    double now = 1000.25;
    int left = 0;
    for (int i = 0; i < 30; ++i) {
        window.Shot(now, 18);
        int const pitch = left + 18;
        int const delta = vl::Signed(pitch - left);
        int const correction = vl::Correction(pitch);
        window.Frame(now, pitch, 0, delta, correction, true);
        left = pitch + correction;
        now += 1.0;
    }
    vl::Summary s = window.Last(now - 1.0);
    CHECK(s.any && s.shots == 30 && s.recoil == 540 && s.gameDrift == 540 && s.corrected == -540);
    CHECK(s.minPitch == 18 && s.maxPitch == 18 && s.frames == 30 && s.heldFrames == 30 && std::abs(s.seconds - 30.0) < 1e-9);
    // The last 10 seconds only.
    s = window.Last(now - 1.0, 10.0);
    CHECK(s.shots == 10 && s.recoil == 180);
    // Without the hold the pitch climbs (as in the 2026-10-22 session): min and max as the game left it.
    window.Clear();
    CHECK(!window.Last(now).any);
    left = 0;
    for (int i = 0; i < 5; ++i) {
        int const pitch = left + 100;
        window.Frame(now, pitch, 0, vl::Signed(pitch - left), 0, false);
        left = pitch;
    }
    s = window.Last(now);
    CHECK(s.gameDrift == 500 && s.corrected == 0 && s.minPitch == 100 && s.maxPitch == 500 && s.heldFrames == 0);
    // A down pitch (stored wrapped) reads as negative.
    window.Frame(now, 65536 - 300, 65536 - 10, 0, 0, false);
    s = window.Last(now);
    CHECK(s.minPitch == -300 && s.minRoll == -10);
    // Old seconds drop out of the minute; a bucket reused for a later second starts empty.
    window.Shot(now, 50);
    s = window.Last(now + 61.0);
    CHECK(!s.any && s.shots == 0);
    window.Shot(now + 64.0, 7);  // the same bucket index as `now`
    s = window.Last(now + 64.0);
    CHECK(s.shots == 1 && s.recoil == 7);
    window.ZoomSnap(now + 64.0);
    CHECK(window.Last(now + 64.0).zoomSnaps == 1);

    // The change log: a line once the game's pitch moved 0.5 degrees (91 units) since the last one, at
    // most every second; shots and their recoil counted in between.
    vl::ChangeLog changes(91, 1.0);
    CHECK(!changes.Feed(0.0, 0, 0));
    changes.Shot(18);
    CHECK(!changes.Feed(0.1, 18, 0));
    for (int i = 0; i < 4; ++i) {
        changes.Shot(18);
        CHECK(!changes.Feed(0.2 + 0.1 * i, 18, 0));  // 90 units: not yet
    }
    changes.Shot(18);
    CHECK(!changes.Feed(0.7, 18, 0));  // 108 units, but under a second since the start
    CHECK(changes.Feed(1.2, 0, 0));
    vl::ChangeLog::Line line = changes.Take(1.2);
    CHECK(line.pitch == 108 && line.shots == 6 && line.recoil == 108 && std::abs(line.seconds - 1.2) < 1e-9);
    CHECK(!changes.Feed(3.0, 0, 0));  // nothing moved since
    // Put back and kicked again: the sum counts what the game did, both ways.
    CHECK(!changes.Feed(3.1, -60, 0));
    CHECK(changes.Feed(3.2, -40, 0));
    line = changes.Take(3.2);
    CHECK(line.pitch == -100 && line.shots == 0);
    // A roll is reported from and to.
    CHECK(changes.Feed(5.0, 0, 65536 - 200));
    line = changes.Take(5.0);
    CHECK(line.rollFrom == 0 && line.rollTo == -200 && line.pitch == 0);

    // The recoil pulse: a rifle's kick is a short tap, a shotgun's a longer thump, scaled; 0 = none.
    vl::Pulse const rifle = vl::RecoilPulse(0.1, 0.5);
    vl::Pulse const shotgun = vl::RecoilPulse(3.0, 0.5);
    CHECK(rifle.amplitude > 0.25f && rifle.amplitude < 0.35f && rifle.seconds < 0.04f);
    CHECK(std::abs(shotgun.amplitude - 0.5f) < 1e-6f && std::abs(shotgun.seconds - 0.07f) < 1e-6f);
    CHECK(vl::RecoilPulse(1.0, 0.0).amplitude == 0.0f && vl::RecoilPulse(1.0, -1.0).amplitude == 0.0f);
    CHECK(vl::RecoilPulse(0.0, 1.0).amplitude > 0.0f);  // a shot whose kick wasn't seen still taps
    CHECK(vl::RecoilPulse(10.0, 2.0).amplitude <= 1.0f);
}

// Aim assist's friction and adhesion removed under hand aim (core/vr/ViewLevel, research/24 section 7):
// the gate, the camera modes, and the window's counts of what they would have done.
void TestAimAssist() {
    namespace vl = mevr::vr::view_level;
    vl::AssistInputs in;
    in.headTrackedView = in.handAim = in.onFoot = in.pawn = in.cameraModeRemoves = true;
    CHECK(vl::DecideAssist(in) == vl::AssistWhy::Removed);
    vl::AssistInputs t = in;
    t.keep = true;  // [Hands] aimAssist = 1 wins over everything
    t.headTrackedView = false;
    CHECK(vl::DecideAssist(t) == vl::AssistWhy::Kept);
    t = in;
    t.headTrackedView = false;  // the flat game, VR off
    CHECK(vl::DecideAssist(t) == vl::AssistWhy::NoView);
    t = in;
    t.headAim = true;
    CHECK(vl::DecideAssist(t) == vl::AssistWhy::HeadAim);
    t = in;
    t.handAim = false;
    CHECK(vl::DecideAssist(t) == vl::AssistWhy::NoHandAim);
    t = in;
    t.onFoot = false;  // the Mako
    CHECK(vl::DecideAssist(t) == vl::AssistWhy::NotOnFoot);
    t = in;
    t.pawn = false;
    CHECK(vl::DecideAssist(t) == vl::AssistWhy::NoPawn);
    t = in;
    t.cameraModeRemoves = false;  // the sniper scope
    CHECK(vl::DecideAssist(t) == vl::AssistWhy::CameraMode);
    for (vl::AssistWhy why : {vl::AssistWhy::Removed, vl::AssistWhy::Kept, vl::AssistWhy::CameraMode}) {
        CHECK(std::string(vl::Name(why)) != "?");
    }

    // Camera modes: wherever the hand aims on foot (cover too); the sniper scope, the Mako, photo and
    // cinematic modes keep the game's (exact names).
    for (char const* mode : {"SFXCameraMode_Explore", "SFXCameraMode_ExploreStorm", "SFXCameraMode_Combat",
             "SFXCameraMode_CombatStorm", "SFXCameraMode_TightAim", "SFXCameraMode_EnterCover", "SFXCameraMode_HipAimCover"}) {
        CHECK(vl::CameraModeRemovesAssist(mode));
    }
    for (char const* mode : {"SFXCameraMode_SniperAim", "SFXCameraMode_Vehicle", "SFXCameraMode_VehicleTightAim",
             "SFXCameraMode_VehicleTightAimEx", "SFXCameraMode_Photo", "SFXCameraMode_PhotoFree", "SFXCameraMode_PhotoOrbit",
             "SFXCameraMode_Cinematic", "SFXCameraMode_Interpolate", "none", ""}) {
        CHECK(!vl::CameraModeRemovesAssist(mode));
    }

    // The window: friction counts only with a target in the soft margin (factor > 0), adhesion only a
    // non-zero turn (wrapped components read signed).
    vl::Window window;
    double const now = 500.5;
    window.Friction(now, 0.0, true, true);  // no target: nothing would have happened
    window.Friction(now, std::nan(""), true, true);
    window.Adhesion(now, 0, 65536, true);  // a whole turn is no turn
    vl::Summary s = window.Last(now);
    CHECK(s.frictionTicks == 0 && s.adhesionTicks == 0);
    window.Friction(now, 0.2, true, true);
    window.Friction(now, 0.6, false, true);
    window.Friction(now + 1.0, 0.4, true, false);
    window.Adhesion(now, 65536 - 30, 100, true);  // 30 units down, 100 right
    window.Adhesion(now + 1.0, 10, -50, false);
    s = window.Last(now + 1.0);
    CHECK(s.frictionTicks == 3 && s.frictionTurning == 2 && s.frictionRemoved == 2);
    CHECK(std::abs(s.frictionSum - 1.2) < 1e-9 && std::abs(s.frictionMax - 0.6) < 1e-9);
    CHECK(s.adhesionTicks == 2 && s.adhesionRemoved == 1 && s.adhesionYaw == 150 && s.adhesionPitch == 40);
    // They age out of the minute like the rest.
    s = window.Last(now + 70.0);
    CHECK(s.frictionTicks == 0 && s.adhesionTicks == 0 && s.frictionMax == 0.0);
}

// The left trigger belongs to the squad wheel per pull: decided at the press, kept until let go.
void TestTriggerOwner() {
    using namespace mevr::vr::squad_menu;
    TriggerOwner owner;
    CHECK(OwnTrigger(owner, false, true));     // up, on foot: the next pull is the squad's
    CHECK(OwnTrigger(owner, true, true));      // the press
    CHECK(OwnTrigger(owner, true, false));     // into the Mako mid-pull: still the squad's (no LB edge)
    CHECK(!OwnTrigger(owner, false, false));   // let go there: the game's LB from now on
    CHECK(!OwnTrigger(owner, true, false));    // a pull in the Mako: LB (boost)
    CHECK(!OwnTrigger(owner, true, true));     // out of the Mako mid-pull: still LB until let go
    CHECK(OwnTrigger(owner, false, true));     // let go on foot: the squad's again

    // What the pad shows while the squad has it (squad_weapons::AdjustPad clears leftTriggerShoulder and
    // leftTrigger): a pulled trigger is neither LB nor LT, with the wheel open or not; the support grip's
    // LT (aimed fire) still comes through.
    using namespace mevr::game::gamepad;
    mevr::vr::controllers::State state;
    state.active = true;
    state.left.trigger = 1.0f;
    Options owned;
    owned.gripShoulder = false;
    owned.leftTriggerShoulder = false;
    owned.leftTrigger = false;
    Latches latches;
    auto pad = FromControllers(state, latches, owned);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0 && pad.bLeftTrigger == 0);
    owned.nativeWheel = true;
    pad = FromControllers(state, latches, owned);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0 && pad.bLeftTrigger == 0);
    Options const across = FromFlags(0.05f, 0.18f, 0.26f, ToFlags(owned));
    CHECK(!across.leftTriggerShoulder && !across.leftTrigger && across.nativeWheel);
    // The same trigger in the Mako (not owned: [Controls] leftTrigger = lb): LB.
    Options mako;
    mako.gripShoulder = false;
    mako.leftTriggerShoulder = true;
    mako.leftTrigger = false;
    Latches makoLatches;
    pad = FromControllers(state, makoLatches, mako);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0 && pad.bLeftTrigger == 0);
    // A left grip squeezed away from the gun: nothing at all (no LB), whoever has the trigger.
    mevr::vr::controllers::State grip;
    grip.active = true;
    grip.left.squeeze = 1.0f;
    Options away = owned;
    away.nativeWheel = false;
    away.support = {0.5f, 0.18f, 0.26f};
    Latches gripLatches;
    pad = FromControllers(grip, gripLatches, away);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0 && pad.bLeftTrigger == 0);
}

// Who the left trigger's pull is (core/vr/SquadMenu RouteTrigger; the owner, 2026-11-18: "just remove the custom menu and
// just always default to the classic menu"): on every game only the game's own weapon wheel, with the left hand open and with
// both hands on the gun. ME1 opens it itself (the squad's pull: EnterWeaponWheel at once, pointing preselects); otherwise the
// pull is the game's own LB, whose hold opens the same wheel.
void TestTriggerRoute() {
    namespace sm = mevr::vr::squad_menu;
    using sm::TriggerRoute;
    // ME1 on foot: a v12 host, the script functions and the game's Enter/ExitWeaponWheel found.
    sm::TriggerFacts me1;
    me1.opensWheel = true;
    me1.modeTakesIt = true;
    // The left hand open: the squad's (the game's wheel, opened at once).
    CHECK(sm::RouteTrigger(me1) == TriggerRoute::OpensWheel);
    // Both hands on the gun: the game's own LB (its hold opens the same wheel).
    sm::TriggerFacts me1Gun = me1;
    me1Gun.supportGrip = true;
    CHECK(sm::RouteTrigger(me1Gun) == TriggerRoute::GameButton);
    // ME2 and ME3: the game's own LB with the left hand open and with both hands on the gun; never our menu.
    sm::TriggerFacts sequel = me1;
    sequel.opensWheel = false;
    CHECK(sm::RouteTrigger(sequel) == TriggerRoute::GameButton);
    sm::TriggerFacts sequelGun = sequel;
    sequelGun.supportGrip = true;
    CHECK(sm::RouteTrigger(sequelGun) == TriggerRoute::GameButton);
    // ME1's other cases are the game's button too: the Mako (not on foot or in a wheel), our menus, the hand power wheel's
    // pinch, the feature off, the trigger not the wheel's button.
    sm::TriggerFacts f = me1;
    f.modeTakesIt = false;
    CHECK(sm::RouteTrigger(f) == TriggerRoute::GameButton);
    f = me1;
    f.menuOpen = true;
    CHECK(sm::RouteTrigger(f) == TriggerRoute::GameButton);
    f = me1;
    f.powerWheel = true;
    CHECK(sm::RouteTrigger(f) == TriggerRoute::GameButton);
    f = me1;
    f.enabled = false;
    CHECK(sm::RouteTrigger(f) == TriggerRoute::GameButton);
    f = me1;
    f.leftTriggerLB = false;
    CHECK(sm::RouteTrigger(f) == TriggerRoute::GameButton);
    CHECK(std::string(sm::RouteName(TriggerRoute::OpensWheel)).find("game's weapon wheel") != std::string::npos);

    // Decided per pull: a pull begun with both hands on the gun stays the game's LB until let go, even if the left hand
    // leaves the foregrip mid-pull (no squad wheel on top of the game's); one begun with the hand open stays the squad's
    // if the hand reaches the foregrip mid-pull (no LB press from nowhere, which ME1 would take as a tap: TrySwapWeapon).
    auto const squads = [](sm::TriggerFacts const& facts) { return sm::RouteTrigger(facts) == TriggerRoute::OpensWheel; };
    sm::TriggerOwner owner;
    CHECK(!sm::OwnTrigger(owner, false, squads(me1Gun)));  // up, the hand on the gun
    CHECK(!sm::OwnTrigger(owner, true, squads(me1Gun)));   // pulled: the game's LB
    CHECK(!sm::OwnTrigger(owner, true, squads(me1)));      // the hand leaves the gun mid-pull: still LB
    CHECK(sm::OwnTrigger(owner, false, squads(me1)));      // let go with the hand open: the next pull is the squad's
    CHECK(sm::OwnTrigger(owner, true, squads(me1)));       // pulled: the squad's
    CHECK(sm::OwnTrigger(owner, true, squads(me1Gun)));    // the hand reaches the foregrip mid-pull: still the squad's
    CHECK(!sm::OwnTrigger(owner, false, squads(me1Gun)));  // let go on the gun: the game's LB again
    // The sequels: never the squad's, either hand state, at the press or mid-pull.
    sm::TriggerOwner sequelOwner;
    for (bool pulled : {false, true, true, false, true, true, false}) {
        CHECK(!sm::OwnTrigger(sequelOwner, pulled, squads(pulled ? sequelGun : sequel)));
    }

    // What the game sees from a pulled trigger. The game's button (squad_weapons::AdjustPad leaves [Controls] leftTrigger =
    // lb alone): LB, with the left hand open and with both hands on the gun (there the support grip's aimed LT too).
    using namespace mevr::game::gamepad;
    mevr::vr::controllers::State open;
    open.active = true;
    open.left.trigger = 1.0f;
    Options button;
    button.gripShoulder = false;
    button.leftTriggerShoulder = true;
    button.leftTrigger = false;
    Latches openLatches;
    auto pad = FromControllers(open, openLatches, button);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0 && pad.bLeftTrigger == 0);
    mevr::vr::controllers::State onGun = open;
    onGun.left.squeeze = 1.0f;
    Options gunButton = button;
    gunButton.support = {0.05f, 0.12f, 0.22f};  // the left hand at the foregrip
    Latches gunLatches;
    pad = FromControllers(onGun, gunLatches, gunButton);
    CHECK(gunLatches.left == LeftGrip::Support);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0 && pad.bLeftTrigger == 255);
    // The squad's pull (ME1, the hand open; AdjustPad clears both): neither LB nor LT, and the wheel's flag goes across.
    Options squad = button;
    squad.leftTriggerShoulder = false;
    squad.nativeWheel = true;
    Latches squadLatches;
    pad = FromControllers(open, squadLatches, squad);
    CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0 && pad.bLeftTrigger == 0);
    CHECK(FromFlags(-1.0f, 0.12f, 0.22f, ToFlags(squad)).nativeWheel);
}

// The support grip's grab zone: a capsule along the gun, the captured span (2026-10-22).
void TestSupportZone() {
    using namespace mevr::ik;
    // The assault rifle as the 2026-10-22 log measured it, in the right hand's axes (units).
    Vec3 const barrel{0.190, -0.965, -0.178};
    Vec3 const muzzle{7.2, -48.6, 3.3};
    Vec3 const lhik{-3.8, -19.0, 3.4};
    Quat const rear{};
    Vec3 const at{0.0, 0.0, 0.0};
    auto const zone = MakeSupportZone(at, rear, barrel, muzzle, lhik, 1.0, 10.0, 10.0);
    CHECK(zone.has_value());
    if (zone) {
        Vec3 const b = Normalize(barrel);
        double const muzzleAlong = Dot(muzzle, b);
        CHECK(NearD(Dot(zone->start, b), 10.0, 1e-9));                        // 10 units ahead of the hand
        CHECK(Length(zone->end - (muzzle + b * 10.0)) < 1e-9);                // 10 units past the muzzle
        CHECK(Length(zone->foregrip - lhik) < 1e-9);
        // Both ends on the bore line (through the muzzle along the barrel).
        Vec3 const off = (zone->start - muzzle) - b * Dot(zone->start - muzzle, b);
        CHECK(Length(off) < 1e-9);
        // The foregrip itself, and a hand on the barrel near the muzzle: in reach of a 0.18 m radius at
        // 100 units per meter; under the old rule (0.12 m from the foregrip) the muzzle hand missed.
        CHECK(DistanceToZone(lhik, *zone) < 1e-9);
        Vec3 up = Vec3{0.0, 0.0, 1.0} - b * Dot(Vec3{0.0, 0.0, 1.0}, b);
        up = Normalize(up);
        Vec3 const underMuzzle = muzzle - b * 5.0 - up * 12.0;
        CHECK(DistanceToZone(underMuzzle, *zone) < 18.0);
        CHECK(Length(underMuzzle - lhik) > 22.0);
        // Halfway along, 15 units under the bore: in; 30 units to the side (away from the foregrip): out.
        Vec3 const side = Normalize(Cross(b, up));
        Vec3 const middle = muzzle - b * (0.5 * (muzzleAlong - 10.0));
        CHECK(DistanceToZone(middle - up * 15.0, *zone) < 15.5);
        CHECK(DistanceToZone(middle - side * 30.0, *zone) > 29.0);
        // Far past the muzzle (40 units): out; far behind the hand: out.
        CHECK(DistanceToZone(muzzle + b * 40.0, *zone) > 29.0);
        CHECK(DistanceToZone(b * -30.0, *zone) > 30.0);
    }
    // A scaled hand bone scales the gun; a rotated one turns it; the front never passes the muzzle.
    auto const scaled = MakeSupportZone(at, rear, barrel, muzzle, lhik, 2.0, 10.0, 10.0);
    CHECK(scaled && Length(scaled->foregrip - lhik * 2.0) < 1e-9);
    Quat const turned = FromTo({1.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
    auto const rotated = MakeSupportZone({5.0, 6.0, 7.0}, turned, barrel, muzzle, lhik, 1.0, 10.0, 10.0);
    CHECK(rotated && Length(rotated->foregrip - (Vec3{5.0, 6.0, 7.0} + Rotate(turned, lhik))) < 1e-9);
    auto const shortGun = MakeSupportZone(at, rear, {1.0, 0.0, 0.0}, {8.0, 0.0, 0.0}, {4.0, 0.0, -6.0}, 1.0, 30.0, 5.0);
    CHECK(shortGun && Length(shortGun->start - Vec3{8.0, 0.0, 0.0}) < 1e-9 && Length(shortGun->end - Vec3{13.0, 0.0, 0.0}) < 1e-9);
    CHECK(!MakeSupportZone(at, rear, {0.0, 0.0, 0.0}, muzzle, lhik, 1.0, 10.0, 10.0));
    CHECK(!MakeSupportZone(at, rear, barrel, {std::nan(""), 0.0, 0.0}, lhik, 1.0, 10.0, 10.0));
    // Segment distances: inside, beyond either end, a degenerate segment.
    CHECK(NearD(DistanceToSegment({5.0, 3.0, 0.0}, {0.0, 0.0, 0.0}, {10.0, 0.0, 0.0}), 3.0, 1e-12));
    CHECK(NearD(DistanceToSegment({-4.0, 3.0, 0.0}, {0.0, 0.0, 0.0}, {10.0, 0.0, 0.0}), 5.0, 1e-12));
    CHECK(NearD(DistanceToSegment({13.0, 4.0, 0.0}, {0.0, 0.0, 0.0}, {10.0, 0.0, 0.0}), 5.0, 1e-12));
    CHECK(NearD(DistanceToSegment({3.0, 4.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}), 5.0, 1e-12));

    // Without tracked controllers, the wrists' line (the rule of 2026-12-11 to 12-24): wherever the left hand takes hold, the gun's
    // foregrip goes onto the line from the rear hand to it, so the barrel keeps the same angle to the hands' line on every
    // grab (the grab's line captured gave each grab its own), and a hand moving along that line while held doesn't move the
    // gun (the hand slid along the barrel to its distance did, as the hands moved).
    Quat const hand = FromTo({1.0, 0.0, 0.0}, {0.6, 0.8, 0.0});
    Vec3 const rearAt{1.0, 2.0, 3.0};
    Vec3 const b = Normalize(barrel);
    double const foregripAngle = std::acos(std::clamp(Dot(Normalize(lhik), b), -1.0, 1.0));
    auto const held = [&](Vec3 grabbed) {
        auto const two = TwoHandRotation(hand, lhik, rearAt, grabbed, 8.0);
        CHECK(two.has_value());
        if (two) {
            Vec3 const line = Normalize(grabbed - rearAt);
            CHECK(Length(Normalize(Rotate(*two, lhik)) - line) < 1e-9);  // the foregrip on the hands' line
            double const barrelToLine = std::acos(std::clamp(Dot(Normalize(Rotate(*two, barrel)), line), -1.0, 1.0));
            CHECK(NearD(barrelToLine, foregripAngle, 1e-9));              // the same angle on every grab
        }
        return two;
    };
    auto const atForegrip = held(rearAt + Rotate(hand, lhik));
    CHECK(atForegrip && AngleBetween(*atForegrip, hand) < 1e-6);  // grabbed at the foregrip: no turn
    Vec3 const grabs[] = {rearAt + Vec3{30.0, 10.0, -12.0}, rearAt + Rotate(hand, lhik + Vec3{2.0, 3.0, -4.0}),
        rearAt + Rotate(hand, b * 40.0 + Vec3{-5.0, 1.0, 6.0})};
    for (Vec3 const& grabbed : grabs) {
        auto const first = held(grabbed);
        // Held, the hand moves nearer and farther along the same line: the gun stays put.
        auto const nearer = held(rearAt + (grabbed - rearAt) * 0.7);
        auto const farther = held(rearAt + (grabbed - rearAt) * 1.4);
        CHECK(first && nearer && farther && AngleBetween(*first, *nearer) < 1e-9 && AngleBetween(*first, *farther) < 1e-9);
    }

    // The controllers' line (the owner, 2026-12-24; research/133): the barrel, not the foregrip, goes onto it, in the hand's axes.
    {
        auto const lineTurn = [&](Vec3 axis, Vec3 line) { return TwoHandLineRotation(hand, axis, Rotate(Conjugate(hand), line), 0.25, 0.08); };
        Vec3 const lines[] = {{30.0, 10.0, -12.0}, {5.0, 25.0, 2.0}, {18.0, 18.0, 4.0}};
        for (Vec3 const& line : lines) {
            auto const two = lineTurn(barrel, line);
            CHECK(two && Length(Normalize(Rotate(*two, barrel)) - Normalize(line)) < 1e-9);  // the barrel where the hands point
            auto const farther = lineTurn(barrel, line * 1.6);
            CHECK(two && farther && AngleBetween(*two, *farther) < 1e-9);  // the hands nearer or farther along it: no move
        }
        // Already along the line: a grab and a release turn nothing.
        auto const along = lineTurn(barrel, Rotate(hand, b) * 25.0);
        CHECK(along && AngleBetween(*along, hand) < 1e-6);
        // Calibrated: the calibrated pose turns nothing, and another keeps the calibrated relation to the line.
        Vec3 const calibratedLine{-2.0, -36.0, 5.0};
        auto const same = lineTurn(calibratedLine, Rotate(hand, calibratedLine));
        CHECK(same && AngleBetween(*same, hand) < 1e-6);
        // A body turned between the request and the write turns the result alike (the line is in the hand's axes).
        Quat const step = FromTo({1.0, 0.0, 0.0}, {0.8, 0.0, 0.6});
        Vec3 const inHand = Rotate(Conjugate(hand), lines[0]);
        auto const before = TwoHandLineRotation(hand, barrel, inHand, 0.25, 0.08);
        auto const after = TwoHandLineRotation(step * hand, barrel, inHand, 0.25, 0.08);
        CHECK(before && after && AngleBetween(step * *before, *after) < 1e-6);
        CHECK(!TwoHandLineRotation(hand, barrel, inHand, 0.05, 0.08));  // the controllers together: no axis
        CHECK(!TwoHandLineRotation(hand, {0.0, 0.0, 0.0}, inHand, 0.25, 0.08));
        CHECK(!TwoHandLineRotation(hand, barrel, {std::nan(""), 0.0, 0.0}, 0.25, 0.08));
    }

    // Through the pad mapping (host side, unchanged): the zone's distance against its radii.
    using namespace mevr::game::gamepad;
    SupportGrip grip;
    CHECK(UpdateSupportGrip(grip, true, SupportInput{0.15f, 0.18f, 0.26f}) == LeftGrip::Support);  // the muzzle hand
    CHECK(UpdateSupportGrip(grip, true, SupportInput{0.24f, 0.18f, 0.26f}) == LeftGrip::Support);  // kept within release
    CHECK(UpdateSupportGrip(grip, true, SupportInput{0.30f, 0.18f, 0.26f}) == LeftGrip::Held);     // let go past it
    grip = {};
    CHECK(UpdateSupportGrip(grip, true, SupportInput{0.20f, 0.18f, 0.26f}) == LeftGrip::Shoulder); // a new squeeze outside
}

// Reach scaling fades out near the eyes (a gun at the cheek sits on its controller).
void TestReachWeight() {
    using namespace mevr::ik;
    CHECK(NearD(ReachWeight(0.20, 0.30), 0.0, 1e-12));
    CHECK(NearD(ReachWeight(0.30, 0.30), 0.0, 1e-12));
    CHECK(NearD(ReachWeight(0.375, 0.30), 0.5, 1e-12));
    CHECK(NearD(ReachWeight(0.45, 0.30), 1.0, 1e-12));
    CHECK(NearD(ReachWeight(0.90, 0.30), 1.0, 1e-12));
    CHECK(ReachWeight(0.34, 0.30) < ReachWeight(0.40, 0.30));
    CHECK(NearD(ReachWeight(0.10, 0.0), 1.0, 1e-12));          // off
    CHECK(NearD(ReachWeight(std::nan(""), 0.30), 1.0, 1e-12));
    CHECK(NearD(ScaledReach(0.76, 0.0), 1.0, 1e-12));
    CHECK(NearD(ScaledReach(0.76, 1.0), 0.76, 1e-12));
    CHECK(NearD(ScaledReach(0.76, 0.5), 0.88, 1e-12));
    CHECK(NearD(ScaledReach(1.3, 2.0), 1.3, 1e-12));            // weight clamped
}

// The sight alignment assist: where the gun goes, and how it gets there.
void TestSightAssist() {
    namespace s = mevr::vr::sights;
    CHECK(s::Smooth(-1.0f) == 0.0f && s::Smooth(0.0f) == 0.0f && s::Smooth(1.0f) == 1.0f && s::Smooth(2.0f) == 1.0f);
    CHECK(std::abs(s::Smooth(0.5f) - 0.5f) < 1e-6f && s::Smooth(0.2f) < s::Smooth(0.3f));
    s::Assist settings;  // full strength, 0.10 m at most (a scope); a dot doesn't move (research/21 section 17)
    CHECK(settings.maxShiftM == 0.10f && settings.dotMaxShiftM == 0.0f);
    XrVector3f const eyes[2] = {{-0.032f, 0.0f, 0.0f}, {0.032f, 0.0f, 0.0f}};
    XrVector3f const ahead{0.0f, 0.0f, -1.0f};
    XrVector3f const up{0.0f, 1.0f, 0.0f};
    // The sight 0.3 m ahead, its line 1 cm right of and 2 cm below the right eye, the gun fully raised (weight 1): the move
    // puts the line through that eye.
    XrVector3f const center{0.042f, -0.02f, -0.3f};
    s::AssistGoal goal = s::AssistTarget(settings, center, ahead, up, eyes, 1.0f, -1);
    CHECK(goal.eye == 1 && std::abs(goal.weight - 1.0f) < 1e-5f);
    CHECK(NearX(goal.shift, {-0.01f, 0.02f, 0.0f}, 1e-5));
    CHECK(std::abs(goal.along - 0.3f) < 1e-5f && std::abs(goal.x + 0.01f) < 1e-5f && std::abs(goal.y - 0.02f) < 1e-5f);
    XrVector3f const moved{center.x + goal.shift.x, center.y + goal.shift.y, center.z + goal.shift.z};
    s::Line const through = s::EyeLine(eyes[1], moved, ahead, up);
    CHECK(through.lateral < 1e-5f);
    // The weight is continuous (no cone to toggle around): half raised, half the way; strength scales it; the cap limits it.
    CHECK(NearX(s::AssistTarget(settings, center, ahead, up, eyes, 0.5f, -1).shift, {-0.005f, 0.01f, 0.0f}, 1e-5));
    float lastLength = 0.0f;
    bool increasing = true;
    for (int i = 0; i <= 20; ++i) {
        s::AssistGoal const g = s::AssistTarget(settings, center, ahead, up, eyes, static_cast<float>(i) / 20.0f, -1);
        float const length = std::sqrt(g.shift.x * g.shift.x + g.shift.y * g.shift.y);
        increasing = increasing && length >= lastLength - 1e-7f && length - lastLength < 0.0012f;  // no jumps
        lastLength = length;
    }
    CHECK(increasing);
    s::Assist half = settings;
    half.strength = 0.5f;
    CHECK(NearX(s::AssistTarget(half, center, ahead, up, eyes, 1.0f, -1).shift, {-0.005f, 0.01f, 0.0f}, 1e-5));
    s::Assist capped = settings;
    capped.maxShiftM = 0.01f;
    goal = s::AssistTarget(capped, center, ahead, up, eyes, 1.0f, -1);
    CHECK(std::abs(std::sqrt(goal.shift.x * goal.shift.x + goal.shift.y * goal.shift.y + goal.shift.z * goal.shift.z) - 0.01f) < 1e-5f);
    // Not raised: no move, the eye still reported; bad weights are none.
    goal = s::AssistTarget(settings, center, ahead, up, eyes, 0.0f, -1);
    CHECK(goal.eye == 1 && goal.weight == 0.0f && NearX(goal.shift, {0.0f, 0.0f, 0.0f}, 1e-9));
    CHECK(s::AssistTarget(settings, center, ahead, up, eyes, std::nanf(""), -1).weight == 0.0f);
    CHECK(std::abs(s::AssistTarget(settings, center, ahead, up, eyes, 3.0f, -1).weight - 1.0f) < 1e-6f);
    // The sight behind the eye, or far out at arm's length and beyond: no aiming eye.
    CHECK(s::AssistTarget(settings, {0.032f, 0.0f, 0.2f}, ahead, up, eyes, 1.0f, -1).eye == -1);
    CHECK(s::AssistTarget(settings, {0.032f, 0.0f, -1.8f}, ahead, up, eyes, 1.0f, -1).eye == -1);
    // Which eye: the nearer the line; the current one kept unless the other is clearly (1.5 degrees) nearer.
    XrVector3f const between{0.002f, 0.0f, -0.3f};
    CHECK(s::AssistTarget(settings, between, ahead, up, eyes, 1.0f, -1).eye == 1);
    CHECK(s::AssistTarget(settings, between, ahead, up, eyes, 1.0f, 0).eye == 0);
    CHECK(s::AssistTarget(settings, {0.032f, 0.0f, -0.3f}, ahead, up, eyes, 1.0f, 0).eye == 1);
    // Off: nothing.
    s::Assist off = settings;
    off.enabled = false;
    goal = s::AssistTarget(off, center, ahead, up, eyes, 1.0f, -1);
    CHECK(goal.eye == -1 && goal.weight == 0.0f);

    // The pull (research/21 sections 14-15): the eyepiece 0.235 m ahead of the right eye, on its line: the gun slides
    // 0.115 m back along the line, so the eyepiece ends 0.12 m in front of the eye; nothing sideways.
    s::Pull const pull{0.12f, 0.15f};
    goal = s::AssistTarget(settings, {0.032f, 0.0f, -0.235f}, ahead, up, eyes, 1.0f, -1, pull);
    CHECK(goal.eye == 1 && std::abs(goal.weight - 1.0f) < 1e-5f && std::abs(goal.pull - 0.115f) < 1e-5f);
    CHECK(NearX(goal.shift, {0.0f, 0.0f, 0.115f}, 1e-5));
    // With the sideways offset too: both, the pull along the line, the sideways move capped on its own.
    goal = s::AssistTarget(settings, {0.042f, -0.02f, -0.3f}, ahead, up, eyes, 1.0f, -1, pull);
    CHECK(NearX(goal.shift, {-0.01f, 0.02f, 0.15f}, 1e-5) && std::abs(goal.pull - 0.15f) < 1e-5f);  // 0.18 wanted: capped at 0.15
    // Never away from the eye: an eyepiece already nearer than the relief stays.
    goal = s::AssistTarget(settings, {0.032f, 0.0f, -0.08f}, ahead, up, eyes, 1.0f, -1, pull);
    CHECK(goal.pull == 0.0f && NearX(goal.shift, {0.0f, 0.0f, 0.0f}, 1e-6));
    // ...unless a push is allowed (a scope under ADS pulled into the shoulder, research/21 section 19): the eyepiece 0.08 m
    // ahead goes 0.04 m away, to the relief; an eye 3 cm past the eyepiece still counts and pushes the whole 0.15 m.
    s::Pull const push{0.12f, 0.15f, 0.15f};
    goal = s::AssistTarget(settings, {0.032f, 0.0f, -0.08f}, ahead, up, eyes, 1.0f, -1, push);
    CHECK(goal.eye == 1 && std::abs(goal.pull + 0.04f) < 1e-5f && NearX(goal.shift, {0.0f, 0.0f, -0.04f}, 1e-5));
    goal = s::AssistTarget(settings, {0.032f, 0.0f, 0.03f}, ahead, up, eyes, 1.0f, -1, push);
    CHECK(goal.eye == 1 && std::abs(goal.pull + 0.15f) < 1e-5f);
    CHECK(s::AssistTarget(settings, {0.032f, 0.0f, 0.03f}, ahead, up, eyes, 1.0f, -1, pull).eye == -1);  // no push: no eye
    CHECK(std::abs(s::AssistTarget(settings, {0.032f, 0.0f, -0.235f}, ahead, up, eyes, 1.0f, -1, push).pull - 0.115f) < 1e-5f);
    // The defaults: ADS on within 0.55 m, off past 0.80, a 15 cm push.
    CHECK(s::Settings{}.adsReachM == 0.55f && s::Settings{}.adsReachExitM == 0.80f && s::Settings{}.scopeAdsPushM == 0.15f);
    // Weighted like the sideways move: half raised, half the pull.
    goal = s::AssistTarget(settings, {0.032f, 0.0f, -0.3f}, ahead, up, eyes, 0.5f, -1, pull);
    CHECK(std::abs(goal.pull - 0.5f * 0.15f) < 1e-5f);
    // No pull asked (a red dot): none.
    CHECK(s::AssistTarget(settings, {0.032f, 0.0f, -0.235f}, ahead, up, eyes, 1.0f, -1).pull == 0.0f);
    // The relief: at least the near plane (10 units at 100 per meter: 0.10 m) plus 2 cm; at 50 units per meter 0.22 m.
    CHECK(std::abs(s::ReliefFor(0.12f, 10.0f, 100.0f) - 0.12f) < 1e-6f && std::abs(s::ReliefFor(0.08f, 10.0f, 100.0f) - 0.12f) < 1e-6f);
    CHECK(std::abs(s::ReliefFor(0.12f, 10.0f, 50.0f) - 0.22f) < 1e-6f && s::ReliefFor(0.12f, 0.0f, 100.0f) == 0.12f);

    // The spring: from rest, never faster than 0.25 m/s, no overshoot, settles; back to zero likewise.
    s::AssistSpring spring;
    XrVector3f const target{0.05f, 0.0f, 0.0f};
    XrVector3f value = spring.Update(target, 0.011f);
    CHECK(value.x > 0.0f && value.x <= 0.25f * 0.011f + 1e-6f);
    float last = value.x;
    bool monotonic = true;
    bool overshoot = false;
    for (int i = 0; i < 300; ++i) {
        value = spring.Update(target, 0.011f);
        monotonic = monotonic && value.x >= last - 1e-7f;
        overshoot = overshoot || value.x > target.x + 1e-6f;
        last = value.x;
    }
    CHECK(monotonic && !overshoot && std::abs(value.x - 0.05f) < 1e-4f);
    for (int i = 0; i < 300; ++i) {
        value = spring.Update({0.0f, 0.0f, 0.0f}, 0.011f);
    }
    CHECK(std::abs(value.x) < 1e-4f);
    // A long stall (dt clamped to 0.15 s) still moves at most 0.25 m/s; a bad goal resets.
    spring.Reset();
    value = spring.Update({1.0f, 0.0f, 0.0f}, 5.0f);
    CHECK(value.x <= 0.25f * 0.15f + 1e-6f);
    value = spring.Update({std::nanf(""), 0.0f, 0.0f}, 0.011f);
    CHECK(value.x == 0.0f && spring.Value().x == 0.0f);
    // The ADS profile (Overlord's thermal transition: 24/s, at most 0.9 m/s): 0.35 m in well under a second, never faster.
    spring.Reset();
    bool tooFast = false;
    float previous = 0.0f;
    int ticks = 0;
    for (; ticks < 200 && std::abs(spring.Value().x - 0.35f) > 0.002f; ++ticks) {
        value = spring.Update({0.35f, 0.0f, 0.0f}, 0.011f, mevr::vr::ads::kFastSpring.frequency, mevr::vr::ads::kFastSpring.maxSpeed);
        tooFast = tooFast || value.x - previous > 0.9f * 0.011f + 1e-6f || value.x > 0.35f + 1e-6f;
        previous = value.x;
    }
    CHECK(!tooFast && ticks * 0.011f < 0.75f);
}

// The pull reaching the relief (research/21 section 15): the session's hold, the eyepiece 0.47 m ahead of the aiming eye
// on its line, with the assist measured on the gun without its own move each tick (as game/sights does). With section 14's
// 15 cm the eye stayed 0.32 m behind the eyepiece; with ADS's 35 cm and the fast spring it reaches the 0.12 m relief.
void TestSightPullReachesRelief() {
    namespace s = mevr::vr::sights;
    namespace ads = mevr::vr::ads;
    XrVector3f const eyes[2] = {{-0.032f, 0.0f, 0.0f}, {0.032f, 0.0f, 0.0f}};
    XrVector3f const ahead{0.0f, 0.0f, -1.0f};
    XrVector3f const up{0.0f, 1.0f, 0.0f};
    XrVector3f const unassisted{0.032f, 0.0f, -0.47f};
    auto const run = [&](float maxM, ads::SpringProfile profile, float seconds) {
        s::AssistSpring spring;
        s::Pull const pull{0.12f, maxM};
        for (float t = 0.0f; t < seconds; t += 0.011f) {
            s::AssistGoal const goal = s::AssistTarget(s::Assist{}, unassisted, ahead, up, eyes, 1.0f, 1, pull);
            spring.Update(goal.shift, 0.011f, profile.frequency, profile.maxSpeed);
        }
        XrVector3f const shift = spring.Value();
        XrVector3f const drawn{unassisted.x + shift.x, unassisted.y + shift.y, unassisted.z + shift.z};
        return s::EyeLine(eyes[1], drawn, ahead, up).along;
    };
    CHECK(std::abs(run(0.15f, ads::kNormalSpring, 3.0f) - 0.32f) < 0.002f);
    CHECK(std::abs(run(0.35f, ads::kFastSpring, 0.6f) - 0.12f) < 0.003f);
    // Further back than the cap reaches: the cap holds (0.60 m: 0.25 m from the eye).
    s::AssistSpring spring;
    for (int i = 0; i < 200; ++i) {
        spring.Update(s::AssistTarget(s::Assist{}, {0.032f, 0.0f, -0.60f}, ahead, up, eyes, 1.0f, 1, s::Pull{0.12f, 0.35f}).shift, 0.011f,
            ads::kFastSpring.frequency, ads::kFastSpring.maxSpeed);
    }
    CHECK(std::abs(spring.Value().z - 0.35f) < 0.002f);
    // The picture at the relief is the model's eyepiece itself (section 14): 2 cm radius at 0.12 m, 18.9 degrees.
    CHECK(std::abs(s::PulledFieldDeg(0.02f, 0.12f) - 18.92f) < 0.05f);
    CHECK(std::abs(s::PictureRadius(0.02f, 0.12f, s::PulledFieldDeg(0.02f, 0.12f)) - 0.02f) < 1e-5f);
}

// Aiming down the sight (core/vr/Ads, Overlord's corridor, dwell and hysteresis; research/21 section 15).
// The interaction prompt at the object (core/vr/InteractLabel, research/40).
void TestInteractLabel() {
    namespace il = mevr::vr::interact;
    il::Label manual;
    CHECK(!il::ExplicitCrop(manual).Valid());
    manual.crop[0] = 0.2f; manual.crop[1] = 0.1f; manual.crop[2] = 0.4f; manual.crop[3] = 0.2f;
    CHECK(il::ExplicitCrop(manual).Valid());
    manual.crop[0] = 0.9f;
    CHECK(!il::ExplicitCrop(manual).Valid());
    manual.crop[0] = -0.1f;
    CHECK(!il::ExplicitCrop(manual).Valid());
    manual.crop[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!il::ExplicitCrop(manual).Valid());
    manual.crop[0] = 0.2f;
    manual.crop[3] = std::numeric_limits<float>::infinity();
    CHECK(!il::ExplicitCrop(manual).Valid());
    auto close = [](double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; };
    // The band in stage pixels (384..896, 30..100), the stage across the frame's width: the measured 2344x2392 HUD frame.
    il::Rect const crop = il::DefaultCrop(2344, 2392);
    CHECK(close(crop.x, 0.3, 1e-6) && close(crop.width, 0.4, 1e-6));
    CHECK(close(crop.y, 30.0 * 2344.0 / 1280.0 / 2392.0, 1e-6) && close(crop.height, 70.0 * 2344.0 / 1280.0 / 2392.0, 1e-6));
    // The text measured on that frame (y 0.034..0.063 of its height) lies inside the band.
    CHECK(crop.y < 0.034f && crop.y + crop.height > 0.063f);
    CHECK(!il::DefaultCrop(0, 100).Valid());
    il::Pixels const px = il::ToPixels(crop, 2344, 2392);
    CHECK(px.x == 703 && px.width >= 937 && px.width <= 939 && px.y == 54 && px.height >= 128 && px.height <= 130);
    // A band past the frame is clipped, never empty.
    il::Pixels const edge = il::ToPixels({0.98f, 0.98f, 0.1f, 0.1f}, 100, 100);
    CHECK(edge.x + edge.width <= 100 && edge.y + edge.height <= 100 && edge.width >= 8 && edge.height >= 8);
    CHECK(il::ToPixels(crop, 4, 4).width == 0);

    // The quad keeps its angular height at any distance and faces the head.
    for (float distance : {0.5f, 2.0f, 8.0f}) {
        il::Quad quad;
        CHECK(il::Place({0.0f, 1.6f, -distance}, {0.0f, 1.6f, 0.0f}, 6.0f, 4.0f, quad));
        double const angle = 2.0 * std::atan(quad.height / 2.0 / distance) * 180.0 / 3.14159265358979;
        CHECK(close(angle, 6.0, 1e-3) && close(quad.width, quad.height * 4.0f, 1e-5));
        XrVector3f const front = mevr::vr::overlay::Rotate(quad.pose.orientation, {0.0f, 0.0f, 1.0f});
        CHECK(close(front.z, 1.0, 1e-5));  // +Z toward the head
        XrVector3f const up = mevr::vr::overlay::Rotate(quad.pose.orientation, {0.0f, 1.0f, 0.0f});
        CHECK(close(up.y, 1.0, 1e-5));  // no roll
    }
    il::Quad degenerate;
    CHECK(!il::Place({0.0f, 1.6f, 0.0f}, {0.0f, 1.6f, 0.0f}, 6.0f, 4.0f, degenerate));
    CHECK(!il::Place({0.0f, 1.6f, -1.0f}, {0.0f, 1.6f, 0.0f}, 6.0f, 0.0f, degenerate));

    // Above the bounds' top, the top capped over the middle, never far over the eyes.
    il::Point const crate = il::LabelPoint({10.0, 20.0, 30.0}, 20.0, 150.0, 8.0, 50.0, 10.0);
    CHECK(crate.x == 10.0 && crate.y == 20.0 && close(crate.z, 58.0, 1e-9));
    il::Point const door = il::LabelPoint({0.0, 0.0, 100.0}, 200.0, 150.0, 8.0, 50.0, 10.0);
    CHECK(close(door.z, 158.0, 1e-9));  // 100 + 50 + 8, under the eyes' 150 + 10 cap
    il::Point const tall = il::LabelPoint({0.0, 0.0, 140.0}, 45.0, 150.0, 8.0, 50.0, 10.0);
    CHECK(close(tall.z, 160.0, 1e-9));  // capped at the eyes + 10
    il::Point const high = il::LabelPoint({0.0, 0.0, 400.0}, 45.0, 150.0, 8.0, 50.0, 10.0);
    CHECK(close(high.z, 400.0, 1e-9));  // above the eyes already: its middle, not pulled down below it

    // Bounds validation: rejects zero-extent, non-finite, huge, or detached/world-origin bounds.
    il::Point const actorAt{1200.0, -500.0, 100.0};
    CHECK(il::ValidBounds({1205.0, -495.0, 110.0}, {40.0, 40.0, 90.0}, &actorAt));
    CHECK(!il::ValidBounds({0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, &actorAt));        // uninitialized zero bounds
    CHECK(!il::ValidBounds({1200.0, -500.0, 100.0}, {0.0, 0.0, 0.0}, &actorAt));  // zero extent at actor
    CHECK(!il::ValidBounds({0.0, 0.0, 0.0}, {40.0, 40.0, 90.0}, &actorAt));     // detached bounds at world origin
    CHECK(!il::ValidBounds({1600.0, -500.0, 100.0}, {40.0, 40.0, 90.0}, &actorAt));  // past 250 u maxOffset
    CHECK(!il::ValidBounds({1200.0, -500.0, 100.0}, {40.0, 40.0, 2500.0}, &actorAt));  // huge vertical extent
    CHECK(!il::ValidBounds({std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0}, {40.0, 40.0, 90.0}, &actorAt));

    // Character head bone validation and placement above the head.
    il::Point const npcHead{1210.0, -490.0, 175.0};
    CHECK(il::ValidHead(npcHead, &actorAt));
    CHECK(!il::ValidHead({0.0, 0.0, 0.0}, &actorAt));
    CHECK(!il::ValidHead({2000.0, -500.0, 175.0}, &actorAt));
    CHECK(!il::ValidHead({std::numeric_limits<double>::infinity(), 0.0, 100.0}, &actorAt));
    il::Point const overHead = il::HeadLabelPoint(npcHead, 24.0);
    CHECK(close(overHead.x, 1210.0, 1e-9) && close(overHead.y, -490.0, 1e-9) && close(overHead.z, 199.0, 1e-9));

    // Published labels age out.
    il::Reset();
    CHECK(!il::Latest().visible && il::Latest().size == 0);
    il::Label label;
    label.visible = true;
    label.serial = 7;
    il::Publish(label);
    il::Label const latest = il::Latest();
    CHECK(latest.visible && latest.serial == 7 && latest.size == sizeof(il::Label) && latest.sequence != 0);
    il::Reset();
}

// HUD pieces on the body (core/vr/HudPieces, research/41).
void TestMakoControls() {
    namespace mc = mevr::vr::mako_controls;
    namespace gp = mevr::game::gamepad;
    auto const close = [](double a, double b, double tolerance = 1e-3) { return std::abs(a - b) <= tolerance; };
    auto const about = [](XrVector3f const& axis, float degrees) {
        float const half = degrees * 3.14159265f / 360.0f;
        return XrQuaternionf{axis.x * std::sin(half), axis.y * std::sin(half), axis.z * std::sin(half), std::cos(half)};
    };
    auto const times = [](XrQuaternionf const& a, XrQuaternionf const& b) {
        return XrQuaternionf{a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
    };
    XrQuaternionf const identity{0.0f, 0.0f, 0.0f, 1.0f};
    // A grip held like a joystick: its -Z (the tube the fingers close around) straight up.
    XrQuaternionf const upright = about({1.0f, 0.0f, 0.0f}, 90.0f);
    {
        XrVector3f const axis = mc::StickAxis(upright);
        CHECK(close(axis.y, 1.0) && close(axis.x, 0.0) && close(axis.z, 0.0));
        // Swing-twist: a turn about the axis counts; a swing about a perpendicular axis doesn't; both at once: the twist.
        XrVector3f const up{0.0f, 1.0f, 0.0f};
        CHECK(close(mc::TwistDegrees(upright, times(about(up, 30.0f), upright), up), 30.0, 0.01));
        CHECK(close(mc::TwistDegrees(upright, times(about({1.0f, 0.0f, 0.0f}, 50.0f), upright), up), 0.0, 0.01));
        CHECK(close(mc::TwistDegrees(upright, times(about({0.0f, 0.0f, 1.0f}, 170.0f), upright), up), 0.0, 0.01));
        CHECK(close(mc::TwistDegrees(identity, about(up, -20.0f), up), -20.0, 0.01));
        // Both signs of one rotation's quaternion are the same twist.
        XrQuaternionf q = about(up, 25.0f);
        q = {-q.x, -q.y, -q.z, -q.w};
        CHECK(close(mc::TwistDegrees(identity, q, up), 25.0, 0.01));
    }
    mc::Settings settings;
    // The cases below are worked out for these (the first defaults); the defaults are the cockpit's grips now.
    CHECK(close(settings.throttleTravelM, 0.055) && close(settings.leverOffset.x, -0.362) && close(settings.stickOffset.z, 0.314));
    settings.throttleTravelM = 0.15f;
    settings.throttleDetent = 0.08f;  // the first default (0.15 since 2026-11-03)
    settings.leverReturns = false;    // the lever stayed where it was left until 2026-11-03
    settings.stickHeightM = 0.10f;    // the tilt cases below are worked out for the first height
    settings.leverOffset = {-0.20f, -0.55f, 0.25f};
    settings.stickOffset = {0.20f, -0.55f, 0.25f};
    CHECK(!settings.stickTwist);  // tilting is the default since 2026-11-03; the session below is the twist's
    mc::Settings tilting = settings;
    settings.stickTwist = true;
    mc::Settings inverted = settings;
    inverted.stickInvert = true;
    CHECK(close(mc::SteerFromTwist(0.0f, settings), 0.0));
    CHECK(close(mc::SteerFromTwist(3.9f, settings), 0.0));   // inside the dead zone
    CHECK(close(mc::SteerFromTwist(-42.0f, settings), 1.0));  // clockwise from above: right
    CHECK(close(mc::SteerFromTwist(42.0f, settings), -1.0));
    CHECK(close(mc::SteerFromTwist(120.0f, settings), -1.0));  // clamped
    CHECK(close(mc::SteerFromTwist(-23.0f, settings), 0.5));   // halfway between the dead zone and the lock
    CHECK(close(mc::SteerFromTwist(-42.0f, inverted), -1.0));
    CHECK(close(mc::ThrottleFromLever(0.05f, 0.08f), 0.0));
    CHECK(close(mc::ThrottleFromLever(-0.05f, 0.08f), 0.0));
    CHECK(close(mc::ThrottleFromLever(1.0f, 0.08f), 1.0));
    CHECK(close(mc::ThrottleFromLever(-1.0f, 0.08f), -1.0));
    CHECK(close(mc::ThrottleFromLever(0.54f, 0.08f), 0.5));
    // The tilt: degrees to -1..1 past the dead zone, full at stickTiltDeg; the hand's travel over the grip's height as a tilt.
    CHECK(close(mc::FromTilt(3.0f, tilting), 0.0));
    CHECK(close(mc::FromTilt(20.0f, tilting), 1.0) && close(mc::FromTilt(-35.0f, tilting), -1.0));
    CHECK(close(mc::FromTilt(12.0f, tilting), 0.5));
    {
        float rightDeg = 0.0f;
        float forwardDeg = 0.0f;
        mc::TiltFromTravel({0.10f, 0.0f, -0.10f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 0.10f, rightDeg, forwardDeg);
        CHECK(close(rightDeg, 45.0, 0.01) && close(forwardDeg, 45.0, 0.01));
        mc::TiltFromTravel({-0.0364f, 0.3f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 0.10f, rightDeg, forwardDeg);
        CHECK(close(rightDeg, -20.0, 0.05) && close(forwardDeg, 0.0));  // up and down tilt nothing
    }

    // Placement: from the head's position and flat yaw.
    XrPosef head{identity, {0.3f, 1.2f, -0.5f}};
    {
        mc::Seat seat;
        CHECK(mc::PlaceSeat(head, settings, seat));
        CHECK(close(seat.forward.z, -1.0) && close(seat.right.x, 1.0));
        CHECK(close(seat.leverBase.x, 0.1) && close(seat.leverBase.y, 0.65) && close(seat.leverBase.z, -0.75));
        CHECK(close(seat.stickBase.x, 0.5) && close(seat.stickBase.y, 0.65) && close(seat.stickBase.z, -0.75));
        // Looking down at an angle and turned 90 degrees left: the yaw alone counts.
        XrPosef turned = head;
        turned.orientation = times(about({0.0f, 1.0f, 0.0f}, 90.0f), about({1.0f, 0.0f, 0.0f}, -40.0f));
        CHECK(mc::PlaceSeat(turned, settings, seat));
        CHECK(close(seat.forward.x, -1.0) && close(seat.forward.y, 0.0) && close(seat.right.z, -1.0));
        // Straight down: no yaw to go by.
        XrPosef down = head;
        down.orientation = about({1.0f, 0.0f, 0.0f}, -90.0f);
        mc::Seat const untouched = seat;
        CHECK(!mc::PlaceSeat(down, settings, seat));
        CHECK(seat.forward.x == untouched.forward.x);
        // The picture's quad: its top edge along forward, its front up.
        XrPosef const flat = mc::FlatPose({1.0f, 2.0f, 3.0f}, {-1.0f, 0.0f, 0.0f});
        XrQuaternionf const q = flat.orientation;
        auto const rotate = [&](XrVector3f v) {
            XrQuaternionf const r = times(times(q, {v.x, v.y, v.z, 0.0f}), {-q.x, -q.y, -q.z, q.w});
            return XrVector3f{r.x, r.y, r.z};
        };
        XrVector3f const top = rotate({0.0f, 1.0f, 0.0f});
        XrVector3f const front = rotate({0.0f, 0.0f, 1.0f});
        CHECK(close(top.x, -1.0) && close(top.y, 0.0) && close(top.z, 0.0));
        CHECK(close(front.y, 1.0));
        CHECK(flat.position.y == 2.0f);
    }

    // A session: hands at the controls.
    mc::Seat seat;
    CHECK(mc::PlaceSeat(head, settings, seat));
    auto const input = [&](float leftForward, float leftSqueeze, XrQuaternionf const& rightTurn, float rightSqueeze, XrVector3f rightMove = {0.0f, 0.0f, 0.0f}) {
        mc::Input in;
        in.deltaSeconds = 0.05;
        in.headValid = true;
        in.head = head;
        in.left.tracked = true;
        in.left.grip.orientation = identity;
        in.left.grip.position = {seat.leverBase.x + 0.03f, seat.leverBase.y + 0.02f, seat.leverBase.z - leftForward};  // off by a little
        in.left.squeeze = leftSqueeze;
        in.right.tracked = true;
        in.right.grip.orientation = times(rightTurn, upright);
        in.right.grip.position = {seat.stickBase.x + 0.05f + rightMove.x, seat.stickBase.y - 0.02f + rightMove.y, seat.stickBase.z + rightMove.z};
        in.right.squeeze = rightSqueeze;
        return in;
    };
    XrVector3f const up{0.0f, 1.0f, 0.0f};
    {
        // The cockpit's models are the seat (Input::modelSeat): grabbed where they are drawn, not where the head would place them.
        mc::Controls c;
        mc::Seat model = seat;
        model.stickBase = {seat.stickBase.x + 0.3f, seat.stickBase.y, seat.stickBase.z};  // 30 cm right of the head's placement
        mc::Input in = input(0.0f, 0.0f, identity, 1.0f);  // the hand at the head's placement: out of the model's reach
        in.haveModelSeat = true;
        in.modelSeat = model;
        mc::Output out = c.Step(in, tilting);
        CHECK(out.placed && out.replaced && !out.stickHeld);
        CHECK(close(c.CurrentSeat().stickBase.x, model.stickBase.x));
        in.right.squeeze = 0.0f;
        c.Step(in, tilting);
        in.right.grip.position.x += 0.3f;  // to the model's stick
        in.right.squeeze = 1.0f;
        out = c.Step(in, tilting);
        CHECK(out.stickHeld && !out.replaced);
        model.stickBase.z -= 0.01f;  // the cockpit moves a little (a frame's lag): followed, no new placement
        in.modelSeat = model;
        out = c.Step(in, tilting);
        CHECK(out.stickHeld && !out.replaced && close(c.CurrentSeat().stickBase.z, model.stickBase.z));
    }
    {
        // The tilting stick: the hand's travel from the grab (the seat faces -Z, its right is +X), not its twist.
        mc::Controls c;
        mc::Output out = c.Step(input(0.0f, 0.0f, identity, 1.0f), tilting);
        CHECK(out.stickGrabbed && out.stickHeld && close(out.steer, 0.0) && close(out.pitch, 0.0));
        // The squeeze settling: for kGrabSettleS the stick's zero follows the hand, so a hand that shifts as it closes tilts nothing.
        out = c.Step(input(0.0f, 0.0f, identity, 1.0f, {0.0f, 0.0f, -0.03f}), tilting);
        CHECK(close(out.pitch, 0.0) && close(out.tiltForwardDeg, 0.0));
        for (int i = 0; i < 3; ++i) {
            out = c.Step(input(0.0f, 0.0f, identity, 1.0f), tilting);  // back where it grabbed: the zero follows it here
        }
        // A twist steers too, on top of the tilt (2026-11-03): counter-clockwise from above, past full lock, is full left.
        for (int i = 0; i < 4; ++i) {
            out = c.Step(input(0.0f, 0.0f, about(up, 60.0f), 1.0f), tilting);
        }
        CHECK(close(out.steer, -1.0) && close(out.tiltRightDeg, 0.0));
        // The model turns with the hand, stopped at full lock (the user, 2026-11-05: the twist steered, the model never turned).
        CHECK(close(out.twistDeg, 60.0, 0.05) && close(out.twistShownDeg, 42.0));
        for (int i = 0; i < 4; ++i) {
            out = c.Step(input(0.0f, 0.0f, identity, 1.0f), tilting);  // turned back
        }
        CHECK(close(out.steer, 0.0) && close(out.twistShownDeg, 0.0, 0.05));
        for (int i = 0; i < 10; ++i) {
            out = c.Step(input(0.0f, 0.0f, identity, 1.0f, {0.05f, 0.0f, 0.0f}), tilting);  // 27 degrees right: past full lock
        }
        // Full tilt steers tiltSteerMax (half lock); the twist adds to it, and alone it is the spin.
        CHECK(close(out.tiltRightDeg, 20.0) && close(out.steer, 0.5) && close(out.pitch, 0.0) && close(out.spin, 0.0));
        // On the jets a full right tilt drops the right side (research/47 "Flying on the jets", 2026-11-04).
        CHECK(close(out.roll, 1.0) && close(mc::JetTarget(out, 20.0f, 15.0f).rollDeg, 15.0) && close(mc::JetTarget(out, 20.0f, 15.0f).pitchDeg, 0.0));
        // While the jets fire that tilt only rolls: no steering (it drove one track, and the spinning track turned the Mako 88 degrees
        // in a burst, its sideways push swung behind it: research/47 "Flying on the jets"); back on the ground it steers again.
        for (int i = 0; i < 3; ++i) {
            mc::Input jetting = input(0.0f, 0.0f, identity, 1.0f, {0.05f, 0.0f, 0.0f});
            jetting.jets = true;
            out = c.Step(jetting, tilting);
        }
        CHECK(close(out.steer, 0.0) && close(out.roll, 1.0));
        for (int i = 0; i < 3; ++i) {
            out = c.Step(input(0.0f, 0.0f, identity, 1.0f, {0.05f, 0.0f, 0.0f}), tilting);
        }
        CHECK(close(out.steer, 0.5) && close(out.roll, 1.0));
        for (int i = 0; i < 5; ++i) {
            out = c.Step(input(0.0f, 0.0f, about(up, -42.0f), 1.0f, {0.05f, 0.0f, 0.0f}), tilting);  // and twisted right to full
        }
        CHECK(close(out.steer, 1.0) && close(out.spin, 1.0));
        for (int i = 0; i < 5; ++i) {
            out = c.Step(input(0.0f, 0.0f, about(up, 23.0f), 1.0f, {0.05f, 0.0f, 0.0f}), tilting);  // twisted half left: against the tilt
        }
        CHECK(close(out.steer, 0.0) && close(out.spin, -0.5) && close(out.twistShownDeg, 23.0, 0.05));
        for (int i = 0; i < 5; ++i) {
            out = c.Step(input(0.0f, 0.0f, identity, 1.0f, {-0.0182f, 0.0f, 0.0f}), tilting);  // about 10 degrees left, no twist
        }
        CHECK(out.steer < -0.15f && out.steer > -0.25f && close(out.spin, 0.0));
        CHECK(out.roll < 0.0f && out.roll > -0.3f);  // just past the jets' dead zone (the pitch's, 8 degrees)
        // Pushed away from the player (the seat's forward, -Z): the pitch is + (the nose down), steering back to centre.
        for (int i = 0; i < 10; ++i) {
            out = c.Step(input(0.0f, 0.0f, identity, 1.0f, {0.0f, 0.0f, -0.05f}), tilting);
        }
        CHECK(close(out.pitch, 1.0) && close(out.tiltForwardDeg, 20.0) && close(out.steer, 0.0) && close(out.roll, 0.0));
        CHECK(close(mc::JetTarget(out, 20.0f, 15.0f).pitchDeg, -20.0) && close(mc::JetTarget(out, 20.0f, 15.0f).rollDeg, 0.0));  // the nose down
        out = c.Step(input(0.0f, 0.0f, identity, 1.0f, {0.0f, 0.0f, 0.05f}), tilting);
        CHECK(close(out.pitch, -1.0) && close(mc::JetTarget(out, 20.0f, 15.0f).pitchDeg, 20.0));
        // Let go: it springs back to centre.
        for (int i = 0; i < 20; ++i) {
            out = c.Step(input(0.0f, 0.0f, identity, 0.0f, {0.0f, 0.0f, 0.05f}), tilting);
        }
        CHECK(!out.stickHeld && close(out.pitch, 0.0) && close(out.tiltForwardDeg, 0.0) && close(out.steer, 0.0) && close(out.roll, 0.0));
        CHECK(close(mc::JetTarget(out, 20.0f, 15.0f).pitchDeg, 0.0) && close(mc::JetTarget(out, 20.0f, 15.0f).rollDeg, 0.0));  // let go: level
        // A small forward tilt (a hand drifting while it steers) pitches nothing: inside stickPitchDeadZoneDeg.
        for (int i = 0; i < 5; ++i) {
            out = c.Step(input(0.0f, 0.0f, identity, 1.0f), tilting);  // grabbed again, and settled
        }
        out = c.Step(input(0.0f, 0.0f, identity, 1.0f, {0.0f, 0.0f, -0.012f}), tilting);  // about 7 degrees
        CHECK(close(out.pitch, 0.0) && out.tiltForwardDeg > 6.0f);
        // Tilting with the lever just past its notch steers as the tank does (the throttle stays); twisting there turns on the spot:
        // the throttle sent is exactly 0.
        out = c.Step(input(0.0f, 1.0f, identity, 1.0f, {0.05f, 0.0f, 0.0f}), tilting);  // the lever grabbed at neutral
        for (int i = 0; i < 5; ++i) {
            out = c.Step(input(0.03f, 1.0f, identity, 1.0f, {0.05f, 0.0f, 0.0f}), tilting);  // then 0.2 of its travel
        }
        CHECK(out.leverHeld && out.lever > 0.15f && close(out.steer, 0.5) && out.throttle > 0.0f);
        for (int i = 0; i < 5; ++i) {
            out = c.Step(input(0.03f, 1.0f, about(up, -42.0f), 1.0f, {0.05f, 0.0f, 0.0f}), tilting);
        }
        CHECK(close(out.spin, 1.0) && out.throttle == 0.0f);
    }
    {
        // The tilting stick's model turns with the twist and springs back to straight when let go (the user, 2026-11-05).
        mc::Controls c;
        mc::Output out;
        for (int i = 0; i < 6; ++i) {
            out = c.Step(input(0.0f, 0.0f, identity, 1.0f), tilting);  // grabbed, and settled
        }
        for (int i = 0; i < 3; ++i) {
            out = c.Step(input(0.0f, 0.0f, about(up, -30.0f), 1.0f), tilting);  // clockwise from above: right
        }
        CHECK(out.stickHeld && close(out.twistShownDeg, -30.0, 0.05) && out.steer > 0.5f);
        out = c.Step(input(0.0f, 0.0f, about(up, -30.0f), 0.0f), tilting);  // let go
        CHECK(!out.stickHeld && out.twistShownDeg < -10.0f && out.twistShownDeg > -30.0f);  // 6 locks a second: 12.6 degrees a tick
        for (int i = 0; i < 3; ++i) {
            out = c.Step(input(0.0f, 0.0f, about(up, -30.0f), 0.0f), tilting);
        }
        CHECK(close(out.twistShownDeg, 0.0));
        for (int i = 0; i < 6; ++i) {
            out = c.Step(input(0.0f, 0.0f, about(up, -30.0f), 1.0f), tilting);  // grabbed again as it was: the model stays straight
        }
        CHECK(out.stickHeld && close(out.twistShownDeg, 0.0, 0.05));
    }
    {
        mc::Controls c;
        // Near, no grip: not driving, nothing goes to the game's physics.
        mc::Output out = c.Step(input(0.0f, 0.0f, identity, 0.0f), settings);
        CHECK(out.placed && out.replaced && out.leverNear && out.stickNear && !out.driving && !out.leverHeld && !out.stickHeld);
        CHECK(close(out.throttle, 0.0) && close(out.steer, 0.0));
        // A grab never jerks: off the spot and with the hand turned any way.
        XrQuaternionf const turned = about(up, 37.0f);
        out = c.Step(input(0.0f, 1.0f, turned, 1.0f), settings);
        CHECK(out.driving && out.leverGrabbed && out.stickGrabbed && out.leverHeld && out.stickHeld);
        CHECK(close(out.throttle, 0.0) && close(out.steer, 0.0) && close(out.twistDeg, 0.0));
        CHECK(out.hapticCount == 2);
        // The arm swings and moves with no twist: nothing steers. (The grab pose was `turned`.)
        out = c.Step(input(0.0f, 1.0f, times(about({1.0f, 0.0f, 0.0f}, 35.0f), turned), 1.0f, {0.2f, 0.1f, -0.2f}), settings);
        CHECK(close(out.steer, 0.0) && std::abs(out.twistDeg) < 4.0f);
        out = c.Step(input(0.0f, 1.0f, turned, 1.0f), settings);
        CHECK(close(out.twistDeg, 0.0, 0.1));
        // Twist clockwise from above to the limit: full right, a buzz at the lock; more clamps.
        for (int i = 0; i < 10; ++i) {
            out = c.Step(input(0.0f, 1.0f, times(about(up, -42.0f), turned), 1.0f), settings);
        }
        CHECK(close(out.steer, 1.0));
        out = c.Step(input(0.0f, 1.0f, times(about(up, -80.0f), turned), 1.0f), settings);
        CHECK(close(out.steer, 1.0));
        // A wrap past half a turn doesn't flip the sign.
        for (float twist : {-120.0f, -170.0f, -190.0f, -230.0f}) {
            out = c.Step(input(0.0f, 1.0f, times(about(up, twist), turned), 1.0f), settings);
            CHECK(out.steer > 0.99f);
            CHECK(out.twistDeg < -100.0f);
        }
        // Back through the wrap to the other lock.
        for (float twist : {-170.0f, -120.0f, -60.0f, 0.0f, 60.0f}) {
            out = c.Step(input(0.0f, 1.0f, times(about(up, twist), turned), 1.0f), settings);
        }
        for (int i = 0; i < 10; ++i) {
            out = c.Step(input(0.0f, 1.0f, times(about(up, 60.0f), turned), 1.0f), settings);
        }
        CHECK(close(out.steer, -1.0));

        // The lever: pushed forward half its travel past the notch, it follows the hand along the seat's forward only.
        out = c.Step(input(0.08f, 1.0f, turned, 1.0f, {0.0f, 0.0f, 0.0f}), settings);
        CHECK(close(out.lever, 0.08f / 0.15f));
        CHECK(close(out.throttle, (0.08 / 0.15 - 0.08) / 0.92));
        // Independence: the lever moved, the steering didn't, and vice versa.
        CHECK(out.steer < 0.0f);
        // Letting go: the stick springs back, the throttle stays.
        float const held = out.throttle;
        out = c.Step(input(0.08f, 0.0f, turned, 1.0f), settings);
        CHECK(!out.leverHeld && out.stickHeld && close(out.throttle, held));
        for (int i = 0; i < 10; ++i) {
            out = c.Step(input(0.0f, 0.0f, turned, 0.0f), settings);  // the hands wander off; it stays
        }
        CHECK(!out.stickHeld && close(out.steer, 0.0) && close(out.throttle, held) && out.driving);
        // A squeeze far from a control grabs nothing; moving in with it held doesn't either.
        mc::Input away = input(0.08f, 0.0f, identity, 0.0f);
        away.left.grip.position.x += 1.0f;
        away.left.squeeze = 1.0f;
        away.right.grip.position.x += 1.0f;
        away.right.squeeze = 1.0f;
        out = c.Step(away, settings);
        CHECK(!out.leverHeld && !out.stickHeld && !out.leverNear && !out.stickNear);
        out = c.Step(input(0.08f, 1.0f, identity, 1.0f), settings);
        CHECK(!out.leverHeld && !out.stickHeld && out.leverNear && out.stickNear);
        out = c.Step(input(0.08f, 0.0f, identity, 0.0f), settings);
        // The grab point moves with the lever: re-grabbing where it was left doesn't move it, pulling back through
        // the notch gives a tick.
        out = c.Step(input(0.08f, 1.0f, identity, 0.0f), settings);
        CHECK(out.leverHeld && close(out.throttle, held));
        out = c.Step(input(0.0f, 1.0f, identity, 0.0f), settings);
        CHECK(close(out.lever, 0.0) && close(out.throttle, 0.0));
        bool ticked = false;
        for (int i = 0; i < out.hapticCount; ++i) {
            ticked = ticked || (out.haptics[i].hand == 0 && out.haptics[i].seconds < 0.05f);
        }
        CHECK(ticked);
        // Full reverse, clamped: no wind-up past the end.
        out = c.Step(input(-0.5f, 1.0f, identity, 0.0f), settings);
        CHECK(close(out.throttle, -1.0));
        out = c.Step(input(-0.5f + 0.15f, 1.0f, identity, 0.0f), settings);
        CHECK(close(out.lever, 0.0));
    }
    // Every safety stop: throttle and steering to zero, the holds gone, the drive over until the next grab.
    for (mc::Stop const stop : {mc::Stop::LeftMako, mc::Stop::Menu, mc::Stop::Calibration, mc::Stop::Tracking, mc::Stop::Level, mc::Stop::Unload}) {
        mc::Controls c;
        c.Step(input(0.0f, 0.0f, identity, 0.0f), settings);
        c.Step(input(0.0f, 1.0f, identity, 1.0f), settings);
        mc::Output out{};
        for (int i = 0; i < 5; ++i) {
            out = c.Step(input(0.1f, 1.0f, about(up, -30.0f), 1.0f), settings);
        }
        CHECK(out.driving && out.throttle > 0.3f && out.steer > 0.3f);
        mc::Input in = input(0.1f, 1.0f, about(up, -30.0f), 1.0f);
        in.stop = stop;
        out = c.Step(in, settings);
        CHECK(out.stopped == stop);
        CHECK(!out.driving && out.throttle == 0.0f && out.steer == 0.0f && out.lever == 0.0f && !out.leverHeld && !out.stickHeld);
        // Once: the next stop step reports nothing new.
        out = c.Step(in, settings);
        CHECK(out.stopped == mc::Stop::None && !out.driving);
        // Afterwards the grip still held isn't a new squeeze: nothing moves until it's let go and squeezed again.
        out = c.Step(input(0.1f, 1.0f, about(up, -30.0f), 1.0f), settings);
        CHECK(!out.driving && !out.leverHeld && !out.stickHeld && out.throttle == 0.0f);
        out = c.Step(input(0.0f, 0.0f, identity, 0.0f), settings);
        out = c.Step(input(0.0f, 1.0f, identity, 1.0f), settings);
        CHECK(out.driving && out.leverHeld && out.stickHeld && close(out.throttle, 0.0) && close(out.steer, 0.0));
    }
    // Tracking: a moment of it lost keeps the drive; over the grace it stops.
    {
        mc::Controls c;
        c.Step(input(0.0f, 0.0f, identity, 0.0f), settings);
        c.Step(input(0.0f, 1.0f, identity, 1.0f), settings);
        mc::Output out = c.Step(input(0.1f, 1.0f, identity, 1.0f), settings);
        float const before = out.throttle;
        CHECK(before > 0.3f);
        mc::Input lost = input(0.5f, 1.0f, identity, 1.0f);
        lost.left.tracked = false;
        for (int i = 0; i < 8; ++i) {  // 0.4 s
            out = c.Step(lost, settings);
            CHECK(out.driving && close(out.throttle, before));  // an untracked hand moves nothing
        }
        for (int i = 0; i < 4; ++i) {  // past 0.5 s
            out = c.Step(lost, settings);
        }
        CHECK(!out.driving && out.throttle == 0.0f);
    }
    // A recenter: placed again, the holds let go, the lever where it was.
    {
        mc::Controls c;
        mc::Input in = input(0.0f, 0.0f, identity, 0.0f);
        in.haveRecenters = true;
        in.recenters = 3;
        c.Step(in, settings);
        in = input(0.0f, 1.0f, identity, 1.0f);
        in.haveRecenters = true;
        in.recenters = 3;
        c.Step(in, settings);
        in = input(0.1f, 1.0f, identity, 1.0f);
        in.haveRecenters = true;
        in.recenters = 3;
        mc::Output out = c.Step(in, settings);
        float const before = out.throttle;
        CHECK(!out.replaced && before > 0.3f);
        in.recenters = 4;
        in.head.position.x += 1.0f;
        out = c.Step(in, settings);
        CHECK(out.replaced && !out.leverHeld && !out.stickHeld && out.driving && close(out.throttle, before));
        CHECK(close(c.CurrentSeat().leverBase.x, seat.leverBase.x + 1.0f));
        in.recenters = 4;
        out = c.Step(in, settings);
        CHECK(!out.replaced);
    }
    // The thumbstick's turret aim, while the stick is held; seeded at the grab.
    {
        float yaw = 170.0f;
        float pitch = 0.0f;
        mc::StepAim(yaw, pitch, 1.0f, 0.0f, 90.0f, 0.25);  // 22.5 degrees: wraps
        CHECK(close(yaw, -167.5, 0.01) && close(pitch, 0.0));
        mc::StepAim(yaw, pitch, 0.1f, 0.1f, 90.0f, 0.25);  // inside the dead zone
        CHECK(close(yaw, -167.5, 0.01) && close(pitch, 0.0));
        for (int i = 0; i < 20; ++i) {
            mc::StepAim(yaw, pitch, 0.0f, 1.0f, 90.0f, 0.25);
        }
        CHECK(close(pitch, mc::kAimPitchMaxDeg));
        mc::Controls c;
        c.Step(input(0.0f, 0.0f, identity, 0.0f), settings);
        c.SeedAim(20.0f, -5.0f);
        mc::Input in = input(0.0f, 0.0f, identity, 1.0f);
        in.stickX = 1.0f;
        mc::Output out = c.Step(in, settings);
        CHECK(out.stickGrabbed && close(out.aimYawDeg, 24.5, 0.01) && close(out.aimPitchDeg, -5.0));
        in.right.squeeze = 0.0f;
        out = c.Step(in, settings);  // let go: it no longer moves
        CHECK(close(out.aimYawDeg, 24.5, 0.01));
    }
    // The rumble: only in a holding hand, rising with the engine's speed.
    {
        mc::Controls c;
        c.Step(input(0.0f, 0.0f, identity, 0.0f), settings);
        mc::Input in = input(0.0f, 1.0f, identity, 0.0f);
        in.engineSpeed = 0.5f;
        mc::Output out = c.Step(in, settings);
        CHECK(close(out.rumbleLeft, 0.06) && out.rumbleRight == 0.0f);
    }
    // The picture changes only when it should.
    CHECK(mc::LeverKey(0.5f, 0.08f, false, false) == mc::LeverKey(0.5001f, 0.08f, false, false));
    CHECK(mc::LeverKey(0.5f, 0.08f, false, false) != mc::LeverKey(0.6f, 0.08f, false, false));
    CHECK(mc::LeverKey(0.5f, 0.08f, false, false) != mc::LeverKey(0.5f, 0.08f, true, false));
    CHECK(mc::StickKey(-0.5f, false, false) != mc::StickKey(0.5f, false, false));
    CHECK(mc::LeverPixels(0.0f, 0.15f, 0.08f, false, false).size() == size_t{mc::kLeverPixelsWide} * mc::kLeverPixelsLong);
    CHECK(mc::StickPixels(0.0f, false, true).size() == size_t{mc::kStickPixels} * mc::kStickPixels);

    // The pad mapping's side.
    {
        CHECK(gp::FromFlags(-1.0f, 0.1f, 0.2f, gp::kFlagMakoDrive).makoDrive);
        gp::Options options;
        options.makoLever = true;
        options.makoStick = true;
        gp::Options const back = gp::FromFlags(-1.0f, 0.1f, 0.2f, gp::ToFlags(options));
        CHECK(back.makoLever && back.makoStick && !back.makoDrive && !back.cockpitLook);
        options.cockpitLook = true;
        CHECK(gp::FromFlags(-1.0f, 0.1f, 0.2f, gp::ToFlags(options)).cockpitLook);
        CHECK((gp::kFlagCockpitLook & (gp::kRbSourceMask | gp::kWheelStickMask | gp::kFlagMakoStick)) == 0);

        mevr::vr::controllers::State state;
        state.active = true;
        state.timeMs = 1000;
        gp::Latches latches;
        // Without the flags: as always.
        state.left.stickY = 0.8f;
        state.left.primary = true;
        state.left.secondary = true;
        state.right.primary = true;
        state.right.stickX = 0.6f;
        gp::Options plain;
        XINPUT_GAMEPAD pad = gp::FromControllers(state, latches, plain);
        CHECK(pad.sThumbLY > 0 && pad.sThumbRX > 0);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_X) != 0 && (pad.wButtons & XINPUT_GAMEPAD_Y) != 0 && (pad.wButtons & XINPUT_GAMEPAD_A) != 0);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) == 0);
        // Riding in the cockpit takes the left thumbstick before any grab (the owner, 2026-12-21); in the chase view only a grab does.
        CHECK(mc::PadDriveTaken(false, true) && mc::PadDriveTaken(true, false) && !mc::PadDriveTaken(false, false));
        {
            gp::Latches seated;
            gp::Options riding;
            riding.makoDrive = mc::PadDriveTaken(false, true);
            XINPUT_GAMEPAD const sat = gp::FromControllers(state, seated, riding);
            CHECK(sat.sThumbLX == 0 && sat.sThumbLY == 0 && sat.sThumbRX > 0);  // the right stick still looks round
            // Nothing fires off the controls (the owner, 2026-12-21): no machine gun, no cannon's RB, no boost's LB from a squeeze.
            mevr::vr::controllers::State hands = state;
            hands.left.primary = hands.left.secondary = hands.right.primary = false;
            hands.right.trigger = 1.0f;
            hands.right.squeeze = hands.left.squeeze = 1.0f;
            gp::Latches off;
            gp::Options seatedOnly;
            seatedOnly.makoDrive = true;
            seatedOnly.gripShoulder = true;
            XINPUT_GAMEPAD const idle = gp::FromControllers(hands, off, seatedOnly);
            CHECK(idle.bRightTrigger == 0);
            CHECK((idle.wButtons & (XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_LEFT_SHOULDER)) == 0);
            // On the stick the trigger is the machine gun again.
            gp::Latches on;
            gp::Options onStick = seatedOnly;
            onStick.makoStick = true;
            CHECK(gp::FromControllers(hands, on, onStick).bRightTrigger > 0);
            // On foot the same hands are RT, RB and LB as always.
            gp::Latches foot;
            gp::Options walking;
            walking.gripShoulder = true;
            XINPUT_GAMEPAD const walk = gp::FromControllers(hands, foot, walking);
            CHECK(walk.bRightTrigger > 0 && (walk.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0 &&
                  (walk.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0);
        }
        // A press keeps its meaning: those already down don't change when the controls are taken.
        gp::Options driving;
        driving.makoDrive = driving.makoLever = driving.makoStick = true;
        pad = gp::FromControllers(state, latches, driving);
        CHECK(pad.sThumbLX == 0 && pad.sThumbLY == 0 && pad.sThumbRX == 0 && pad.sThumbRY == 0);
        // ...except that while the mod drives, X and Y reach the game only as the lever's, and the right A only as the stick's
        // cannon: never the game's jump (both since 2026-11-03).
        CHECK((pad.wButtons & (XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_A)) == 0);
        {
            // The left trigger too: driving with the lever let go, it reaches the game as nothing; on the lever, as itself.
            gp::Latches other;
            mevr::vr::controllers::State held = state;
            held.left.trigger = 1.0f;
            gp::Options off;
            off.leftTrigger = true;
            off.makoDrive = true;
            CHECK(gp::FromControllers(held, other, off).bLeftTrigger == 0);
            off.makoLever = true;
            CHECK(gp::FromControllers(held, other, off).bLeftTrigger > 0);
            // With leftTrigger = lb (the default) the trigger is LB, the Mako's boost: the same rule (2026-11-04).
            mevr::vr::controllers::State trigger = state;
            trigger.left.primary = trigger.left.secondary = trigger.right.primary = false;
            trigger.left.trigger = 1.0f;
            gp::Latches lbLatches;
            gp::Options lb;
            lb.leftTrigger = lb.leftTriggerShoulder = true;
            lb.makoDrive = true;
            CHECK((gp::FromControllers(trigger, lbLatches, lb).wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) == 0);
            lb.makoLever = true;
            CHECK((gp::FromControllers(trigger, lbLatches, lb).wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0);
            // Not driving (on foot, or the Mako's own controls): the trigger is LB as always.
            gp::Latches footLatches;
            gp::Options foot;
            foot.leftTrigger = foot.leftTriggerShoulder = true;
            CHECK((gp::FromControllers(trigger, footLatches, foot).wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0);
        }
        // New presses while held: X jumps, Y boosts, A fires the cannon; the trigger stays the gun.
        state.left.primary = state.left.secondary = state.right.primary = false;
        pad = gp::FromControllers(state, latches, driving);
        CHECK((pad.wButtons & (XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_A)) == 0);
        state.left.primary = true;
        state.right.trigger = 1.0f;
        pad = gp::FromControllers(state, latches, driving);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_A) != 0 && (pad.wButtons & XINPUT_GAMEPAD_X) == 0 && pad.bRightTrigger == 255);
        state.left.primary = false;
        state.left.secondary = true;
        pad = gp::FromControllers(state, latches, driving);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0 && (pad.wButtons & XINPUT_GAMEPAD_Y) == 0);
        state.left.secondary = false;
        state.right.primary = true;
        pad = gp::FromControllers(state, latches, driving);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0 && (pad.wButtons & XINPUT_GAMEPAD_A) == 0);
        // Letting go of the control mid-press: still the cannon until released; then A again.
        pad = gp::FromControllers(state, latches, plain);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0 && (pad.wButtons & XINPUT_GAMEPAD_A) == 0);
        state.right.primary = false;
        pad = gp::FromControllers(state, latches, plain);
        state.right.primary = true;
        pad = gp::FromControllers(state, latches, plain);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_A) != 0 && (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) == 0);
        // The thumbstick pushed at the moment the hand lets go stays the turret's until centred.
        state.right.primary = false;
        state.right.stickX = 0.9f;
        pad = gp::FromControllers(state, latches, driving);
        CHECK(pad.sThumbRX == 0);
        pad = gp::FromControllers(state, latches, plain);
        CHECK(pad.sThumbRX == 0);
        state.right.stickX = 0.0f;
        pad = gp::FromControllers(state, latches, plain);
        state.right.stickX = 0.9f;
        pad = gp::FromControllers(state, latches, plain);
        CHECK(pad.sThumbRX > 0);
        // A squeeze at a control isn't RB, and stays off it while kept (the holsters' seam).
        gp::Latches grip;
        gp::Options atControl;
        atControl.rightGripFree = true;
        state.right.squeeze = 1.0f;
        pad = gp::FromControllers(state, grip, atControl);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) == 0);
        pad = gp::FromControllers(state, grip, plain);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) == 0);
        state.right.squeeze = 0.0f;
        gp::FromControllers(state, grip, plain);
        state.right.squeeze = 1.0f;
        pad = gp::FromControllers(state, grip, plain);
        CHECK((pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0);  // away from it: the cannon, as today
    }
}

void TestHudPieces() {
    namespace hp = mevr::vr::hud_pieces;
    auto close = [](double a, double b, double tolerance) { return std::abs(a - b) <= tolerance; };
    // The bands are anchored to the frame's bottom: the same stage offsets on the 2344x2392 frame (1306 stage px tall)
    // and the 1536x1594 one (1328 tall), where the pieces sit 22 stage px lower.
    for (auto const [w, h] : {std::pair{2344u, 2392u}, std::pair{1536u, 1594u}, std::pair{1059u, 1080u}}) {
        double const scale = w / 1280.0;  // frame px per stage px
        double const stageH = h / scale;
        hp::Rect const wrist = hp::DefaultWristCrop(w, h);
        CHECK(close(wrist.x, 440.0 / 1280.0, 1e-6) && close(wrist.width, 400.0 / 1280.0, 1e-6));
        CHECK(close(wrist.y * stageH, stageH - 165.0, 0.01) && close((wrist.y + wrist.height) * stageH, stageH - 25.0, 0.01));
        hp::Rect const gun = hp::DefaultGunCrop(w, h);
        CHECK(close(gun.x, 56.0 / 1280.0, 1e-6) && close(gun.width, 168.0 / 1280.0, 1e-6));
        CHECK(close(gun.y * stageH, stageH - 145.0, 0.01) && close((gun.y + gun.height) * stageH, stageH - 10.0, 0.01));
        // The measured content (alpha > 40: the arc x 459..817, the bottom 152..34; the weapon panel x 69..200, the bottom
        // 133..40) lies inside each band, and the bands stay clear of each other and of the radar (x 1100..1212).
        CHECK(wrist.x * 1280.0 < 459.0 && (wrist.x + wrist.width) * 1280.0 > 817.0);
        CHECK(gun.x * 1280.0 < 69.0 && (gun.x + gun.width) * 1280.0 > 200.0 && (gun.x + gun.width) * 1280.0 < wrist.x * 1280.0);
        CHECK((wrist.x + wrist.width) * 1280.0 < 1100.0);
        hp::Pixels const px = hp::ToPixels(wrist, w, h);
        CHECK(px.width >= 8 && px.height >= 8 && px.x + px.width <= w && px.y + px.height <= h);
    }
    CHECK(!hp::DefaultWristCrop(0, 100).Valid() && !hp::DefaultGunCrop(100, 0).Valid());
    // On the 2344x2392 frame the status band is pixels (806, 2090) 732 x 257 or so.
    hp::Pixels const status = hp::ToPixels(hp::DefaultWristCrop(2344, 2392), 2344, 2392);
    CHECK(status.x == 805 || status.x == 806);
    CHECK(status.y >= 2089 && status.y <= 2091 && status.y + status.height >= 2345 && status.y + status.height <= 2347);

    // The interaction prompt's band per game (research/40 section 6): ME1's is interact::DefaultCrop; ME2's holds its measured
    // box (stage x 602..679, y 31..78 on a 16:9 frame) and stays clear of its power bar (x up to 433); ME3's starts at the top
    // and holds its box (x 569..711, y 1..67, the name at y 5..33 that ME1's band cut off).
    for (auto const [w, h] : {std::pair{1365u, 768u}, std::pair{1536u, 864u}, std::pair{3072u, 1728u}}) {
        double const stage = w / 1280.0;  // frame px per stage px
        auto const holds = [&](hp::Rect const& r, double x0, double y0, double x1, double y1) {
            return r.x * w <= x0 * stage && (r.x + r.width) * w >= x1 * stage && r.y * h <= y0 * stage &&
                (r.y + r.height) * h >= y1 * stage;
        };
        hp::Rect const me1 = hp::DefaultLabelCrop(w, h, hp::Layout::Me1);
        hp::Rect const me2 = hp::DefaultLabelCrop(w, h, hp::Layout::Me2);
        hp::Rect const me3 = hp::DefaultLabelCrop(w, h, hp::Layout::Me3);
        hp::Rect const interact = mevr::vr::interact::DefaultCrop(w, h);
        CHECK(me1.x == interact.x && me1.y == interact.y && me1.width == interact.width && me1.height == interact.height);
        CHECK(holds(me2, 602.0, 31.0, 679.0, 78.0) && me2.x * 1280.0 > 433.0);
        CHECK(holds(me3, 569.0, 1.0, 711.0, 67.0) && !holds(me1, 569.0, 1.0, 711.0, 67.0) && me3.x * 1280.0 > 433.0);
        CHECK(close(me3.y, 0.0, 1e-6) && close(me3.height * h, 70.0 * stage, 0.01));
    }
    CHECK(!hp::DefaultLabelCrop(0, 100, hp::Layout::Me3).Valid());

    // ME3's status and weapon bands (research/41 "ME3's HUD pieces"), anchored to the frame's bottom as ME1's: on its 3072x2216
    // preview frame and on a near-square headset frame they hold the measured content (alpha > 40: the arc and its shadow x
    // 463..816, the bottom 132..1; the weapon panel x 11..258, the bottom 113..13), stay apart and clear of the prompt's band.
    for (auto const [w, h] : {std::pair{3072u, 2216u}, std::pair{1536u, 1108u}, std::pair{2064u, 2208u}, std::pair{3072u, 1728u}}) {
        double const scale = w / 1280.0;
        double const stageH = h / scale;
        hp::Rect const wrist = hp::DefaultWristCrop(w, h, hp::Layout::Me3);
        hp::Rect const gun = hp::DefaultGunCrop(w, h, hp::Layout::Me3);
        auto const holdsBottom = [&](hp::Rect const& r, double x0, double x1, double above, double below) {
            return r.x * 1280.0 <= x0 && (r.x + r.width) * 1280.0 >= x1 && r.y * stageH <= stageH - above + 0.01 &&
                (r.y + r.height) * stageH >= stageH - below - 0.01;
        };
        CHECK(holdsBottom(wrist, 463.0, 816.0, 132.0, 1.0));
        CHECK(holdsBottom(gun, 11.0, 258.0, 113.0, 13.0));
        CHECK((gun.x + gun.width) * 1280.0 < wrist.x * 1280.0);
        CHECK(wrist.y > hp::DefaultLabelCrop(w, h, hp::Layout::Me3).height);
        hp::Pixels const px = hp::ToPixels(gun, w, h);
        CHECK(px.width >= 8 && px.height >= 8 && px.x + px.width <= w && px.y + px.height <= h);
        // ME1's and ME2's bands are not ME3's.
        CHECK(!holdsBottom(hp::DefaultGunCrop(w, h, hp::Layout::Me1), 11.0, 258.0, 113.0, 13.0));
    }

    // A hand-set crop wins over the default.
    hp::Settings byHand;
    byHand.gunCrop = {0.1f, 0.8f, 0.2f, 0.1f};
    CHECK(hp::GunCrop(byHand, 2344, 2392).x == 0.1f && close(hp::WristCrop(byHand, 2344, 2392).x, 440.0 / 1280.0, 1e-6));

    // The quad keeps its metric width, takes its height from the band's aspect, faces the head and stands upright.
    hp::Quad quad;
    CHECK(hp::Place({0.3f, 1.2f, -0.4f}, {0.0f, 1.6f, 0.0f}, 0.08f, 2.5f, quad));
    CHECK(close(quad.width, 0.08, 1e-6) && close(quad.height, 0.032, 1e-6));
    XrVector3f const front = mevr::vr::overlay::Rotate(quad.pose.orientation, {0.0f, 0.0f, 1.0f});
    XrVector3f const toHead{-0.3f, 0.4f, 0.4f};
    float const len = std::sqrt(toHead.x * toHead.x + toHead.y * toHead.y + toHead.z * toHead.z);
    CHECK(close(front.x, toHead.x / len, 1e-5) && close(front.y, toHead.y / len, 1e-5) && close(front.z, toHead.z / len, 1e-5));
    XrVector3f const right = mevr::vr::overlay::Rotate(quad.pose.orientation, {1.0f, 0.0f, 0.0f});
    CHECK(close(right.y, 0.0, 1e-5));  // no roll: the quad's X stays level
    // Leaning with the gun's top: a gun rolled 90 degrees (its top to the right) rolls the quad with it.
    hp::Quad rolled;
    CHECK(hp::Place({0.0f, 1.2f, -0.5f}, {0.0f, 1.2f, 0.0f}, 0.06f, 1.2f, rolled, {1.0f, 0.0f, 0.0f}));
    XrVector3f const up = mevr::vr::overlay::Rotate(rolled.pose.orientation, {0.0f, 1.0f, 0.0f});
    CHECK(close(up.x, 1.0, 1e-5));
    // An up along the facing falls back to the world's.
    hp::Quad along;
    CHECK(hp::Place({0.0f, 1.2f, -0.5f}, {0.0f, 1.2f, 0.0f}, 0.06f, 1.2f, along, {0.0f, 0.0f, 1.0f}));
    CHECK(close(mevr::vr::overlay::Rotate(along.pose.orientation, {0.0f, 1.0f, 0.0f}).y, 1.0, 1e-5));
    hp::Quad degenerate;
    CHECK(!hp::Place({0.0f, 1.6f, 0.0f}, {0.0f, 1.6f, 0.0f}, 0.08f, 2.5f, degenerate));
    CHECK(!hp::Place({0.0f, 1.6f, -1.0f}, {0.0f, 1.6f, 0.0f}, 0.0f, 2.5f, degenerate));

    // The wrist point: the offset in the grip's axes. An identity grip adds it as it is; a grip turned 90 degrees about
    // Y (its -Z now pointing -X) carries the offset round with it.
    XrPosef grip{{0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, -0.5f}};
    XrVector3f const plain = hp::WristPoint(grip, {-0.03f, 0.06f, 0.05f});
    CHECK(close(plain.x, 0.97, 1e-6) && close(plain.y, 1.06, 1e-6) && close(plain.z, -0.45, 1e-6));
    float const s = std::sqrt(0.5f);
    grip.orientation = {0.0f, s, 0.0f, s};  // +90 degrees about +Y: +X -> -Z, +Z -> +X
    XrVector3f const turned = hp::WristPoint(grip, {-0.03f, 0.06f, 0.05f});
    CHECK(close(turned.x, 1.05, 1e-5) && close(turned.y, 1.06, 1e-6) && close(turned.z, -0.47, 1e-5));

    // The gun point: behind the muzzle along the barrel, up toward the gun's top.
    XrVector3f const anchor = hp::GunPoint({0.0f, 1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, 0.15f, 0.04f);
    CHECK(close(anchor.x, 0.0, 1e-6) && close(anchor.y, 1.04, 1e-6) && close(anchor.z, -0.85, 1e-6));
    // The pistol's: beside the gun, its left (gun along -Z, top +Y: right is +X).
    XrVector3f const beside = hp::GunPoint({0.0f, 1.0f, -1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, 0.15f, 0.0f, -0.05f);
    CHECK(close(beside.x, -0.05, 1e-6) && close(beside.y, 1.0, 1e-6) && close(beside.z, -0.85, 1e-6));
    CHECK(close(hp::Settings{}.pistolSideM, -0.05, 1e-6) && hp::Settings{}.pistolUpM == 0.0f);

    // Settings: defaults, values, and bad values kept out with a word each.
    hp::Settings const defaults = hp::ReadSettings(mevr::ini::File{});
    CHECK(defaults.wristStatus && defaults.gunStatus && close(defaults.wristWidthM, 0.08, 1e-6) && close(defaults.gunWidthM, 0.06, 1e-6));
    CHECK(close(defaults.wristOffset.x, -0.03, 1e-6) && close(defaults.wristOffset.y, 0.06, 1e-6) && close(defaults.wristOffset.z, 0.05, 1e-6));
    CHECK(close(defaults.gunBackM, 0.15, 1e-6) && close(defaults.gunUpM, 0.04, 1e-6) && !defaults.wristCrop.Valid() && !defaults.gunCrop.Valid());
    mevr::ini::File const file = mevr::ini::Parse("[Hud]\nwristStatus = 0\ngunWidthM = 0.1\nwristOffset = 0.01, -0.02, 0.03\n"
                                                  "gunCrop = 0.05 0.85 0.15 0.12\nwristCrop = 0.9 0.9 0.5 0.5\ngunBackM = abc\n");
    std::string problems;
    hp::Settings const read = hp::ReadSettings(file, &problems);
    CHECK(!read.wristStatus && read.gunStatus && close(read.gunWidthM, 0.1, 1e-6) && close(read.wristWidthM, 0.08, 1e-6));
    CHECK(close(read.wristOffset.x, 0.01, 1e-6) && close(read.wristOffset.y, -0.02, 1e-6) && close(read.wristOffset.z, 0.03, 1e-6));
    CHECK(read.gunCrop.Valid() && close(read.gunCrop.y, 0.85, 1e-6) && close(read.gunCrop.height, 0.12, 1e-6));
    CHECK(!read.wristCrop.Valid() && close(read.gunBackM, 0.15, 1e-6));  // past the frame's edge; not a number
    CHECK(problems.find("wristCrop") != std::string::npos && problems.find("gunBackM") != std::string::npos);
    float three[3] = {};
    CHECK(hp::ParseNumbers("1 2 3", 3, three) && three[2] == 3.0f);
    CHECK(!hp::ParseNumbers("1 2", 3, three) && !hp::ParseNumbers("1 2 3 4", 3, three) && !hp::ParseNumbers("1 x 3", 3, three));
    CHECK(hp::Describe(read).find("on the HUD only") != std::string::npos);

    // Published pieces age out.
    hp::Reset();
    CHECK(!hp::Latest().gunVisible && hp::Latest().size == 0);
    hp::Pieces pieces;
    pieces.gunVisible = true;
    pieces.serial = 3;
    hp::Publish(pieces);
    hp::Pieces const latest = hp::Latest();
    CHECK(latest.gunVisible && latest.serial == 3 && latest.size == sizeof(hp::Pieces) && latest.sequence != 0);
    hp::Reset();
}

void TestAds() {
    namespace ads = mevr::vr::ads;
    // At the calibrated shoulder (research/21 section 20): in the zone and looking along the barrel, 25 degrees on, 35 kept.
    CHECK(ads::AtShoulder(true, 10.0f, false) && ads::AtShoulder(true, 24.0f, false));
    CHECK(!ads::AtShoulder(true, 30.0f, false) && ads::AtShoulder(true, 30.0f, true) && !ads::AtShoulder(true, 36.0f, true));
    CHECK(!ads::AtShoulder(false, 5.0f, true) && !ads::AtShoulder(true, std::numeric_limits<float>::quiet_NaN(), true));
    CHECK(mevr::vr::sights::Settings{}.shoulderAds);
    // Only a two-handed gun the support grip holds too (the owner, 2026-11-18: a sniper rifle held one-handed locked in).
    CHECK(ads::MayShoulder(true, true) && !ads::MayShoulder(true, false) && !ads::MayShoulder(false, true) &&
          !ads::MayShoulder(false, false));
    XrVector3f const head{0.0f, 0.0f, 0.0f};
    XrVector3f const forward{0.0f, 0.0f, -1.0f};
    XrVector3f const barrel{0.0f, 0.0f, -1.0f};
    XrVector3f const top{0.0f, 1.0f, 0.0f};
    // A sniper rifle up to the eye: the muzzle 0.9 m ahead, 2 cm right of and 6 cm below the centre eye; the eyepiece 0.30 m
    // ahead (0.6 m behind the muzzle).
    XrVector3f const muzzle{0.02f, -0.06f, -0.9f};
    XrVector3f const sight{0.02f, -0.01f, -0.3f};
    ads::Sample sample = ads::Measure(head, forward, muzzle, sight, barrel, top);
    CHECK(sample.valid && std::abs(sample.depth - 0.9f) < 1e-5f && std::abs(sample.lateral - 0.02f) < 1e-5f &&
          std::abs(sample.height - 0.06f) < 1e-5f && sample.facingDeg < 0.05f && std::abs(sample.sightToMuzzle - 0.6f) < 1e-5f &&
          std::abs(sample.sightDepth - 0.3f) < 1e-5f && std::abs(sample.eyeToSight - std::sqrt(0.02f * 0.02f + 0.01f * 0.01f + 0.09f)) < 1e-5f);
    CHECK(ads::Inside(sample, false) && ads::Inside(sample, true) && std::abs(ads::Approach(sample) - 1.0f) < 1e-6f);
    // Either side of the bore counts; a bad pose isn't a sample.
    CHECK(std::abs(ads::Measure(head, forward, {-0.02f, -0.06f, -0.9f}, sight, barrel, top).lateral - 0.02f) < 1e-5f);
    CHECK(!ads::Measure(head, forward, muzzle, sight, barrel, barrel).valid);
    CHECK(!ads::Measure({std::nanf(""), 0.0f, 0.0f}, forward, muzzle, sight, barrel, top).valid);

    // Each limit: outside the entry corridor, inside the exit one (the hysteresis), and outside both.
    auto with = [&](auto change) {
        ads::Sample v = sample;
        change(v);
        return v;
    };
    ads::Reach const none{0.0f, 0.0f};
    auto const between = [&](ads::Sample const& v) { return !ads::Inside(v, false, none) && ads::Inside(v, true, none); };
    auto const outside = [&](ads::Sample const& v) { return !ads::Inside(v, false, none) && !ads::Inside(v, true, none); };
    CHECK(between(with([](ads::Sample& v) { v.facingDeg = 35.0f; })) && outside(with([](ads::Sample& v) { v.facingDeg = 41.0f; })));
    CHECK(between(with([](ads::Sample& v) { v.lateral = 0.11f; })) && outside(with([](ads::Sample& v) { v.lateral = 0.14f; })));
    CHECK(between(with([](ads::Sample& v) { v.height = -0.04f; })) && outside(with([](ads::Sample& v) { v.height = -0.07f; })));
    CHECK(between(with([](ads::Sample& v) { v.height = 0.19f; })) && outside(with([](ads::Sample& v) { v.height = 0.23f; })));
    CHECK(between(with([](ads::Sample& v) { v.depth = 0.12f; })) && outside(with([](ads::Sample& v) { v.depth = 0.09f; })));
    // The far depth: 1.5 m (1.7 to leave), extended by however much the sight sits behind the muzzle past 0.9 m.
    CHECK(ads::FarExtension(0.6f) == 0.0f && std::abs(ads::FarExtension(1.2f) - 0.3f) < 1e-6f);
    CHECK(between(with([](ads::Sample& v) { v.depth = 1.6f; })) && outside(with([](ads::Sample& v) { v.depth = 1.75f; })));
    CHECK(ads::Inside(with([](ads::Sample& v) { v.depth = 1.75f; v.sightToMuzzle = 1.2f; }), false, none));
    // Our reach: the eyes within 0.40 m of the sight to come on, 0.50 m to stay (the corridor alone allowed arm's length).
    auto const reachBetween = [&](float m) {
        ads::Sample const v = with([&](ads::Sample& x) { x.eyeToSight = m; });
        return !ads::Inside(v, false) && ads::Inside(v, true);
    };
    CHECK(ads::Inside(with([](ads::Sample& v) { v.eyeToSight = 0.39f; }), false) && reachBetween(0.45f) &&
          !ads::Inside(with([](ads::Sample& v) { v.eyeToSight = 0.55f; }), true));
    CHECK(!ads::Inside(ads::Sample{}, false) && !ads::Inside(ads::Sample{}, true));

    // The approach weight: continuous. The angle full within 5 degrees, half at 25, none at 45; each corridor edge half
    // way between the entry and the exit limit; the eye's distance (Overlord's 0.30 / 0.60 m, ADS's 0.50 / 0.70 m).
    CHECK(std::abs(ads::Approach(with([](ads::Sample& v) { v.facingDeg = 5.0f; })) - 1.0f) < 1e-6f);
    CHECK(std::abs(ads::Approach(with([](ads::Sample& v) { v.facingDeg = 25.0f; })) - 0.5f) < 1e-5f);
    CHECK(ads::Approach(with([](ads::Sample& v) { v.facingDeg = 45.0f; })) == 0.0f);
    CHECK(std::abs(ads::Approach(with([](ads::Sample& v) { v.lateral = 0.11f; })) - 0.5f) < 1e-4f);
    CHECK(std::abs(ads::Approach(with([](ads::Sample& v) { v.height = 0.19f; })) - 0.5f) < 1e-4f);
    CHECK(ads::Approach(with([](ads::Sample& v) { v.height = -0.07f; })) == 0.0f);  // a gun held at the hip, parallel
    float previous = 1.0f;
    bool smooth = true;
    for (int step = 0; step <= 100; ++step) {
        float const deg = 0.5f * static_cast<float>(step);
        float const w = ads::Approach(with([&](ads::Sample& v) { v.facingDeg = deg; }));
        smooth = smooth && w <= previous + 1e-7f && previous - w < 0.03f;  // the session's 8.5 <-> 9.1 degrees: no jump
        previous = w;
    }
    CHECK(smooth);
    CHECK(ads::DistanceWeight(0.30f, false) == 1.0f && std::abs(ads::DistanceWeight(0.45f, false) - 0.5f) < 1e-5f &&
          ads::DistanceWeight(0.60f, false) == 0.0f);
    CHECK(ads::DistanceWeight(0.50f, true) == 1.0f && std::abs(ads::DistanceWeight(0.60f, true) - 0.5f) < 1e-5f &&
          ads::DistanceWeight(0.70f, true) == 0.0f && ads::DistanceWeight(-1.0f, false) == 0.0f);
    // Overlord's per-optic pull and the clearance to the relief.
    CHECK(ads::PullDistance(ads::Optic::Unchanged) == 0.0f && ads::PullDistance(ads::Optic::Holographic) == 0.05f &&
          ads::PullDistance(ads::Optic::LowPower) == 0.10f && ads::PullDistance(ads::Optic::Scope) == 0.15f);
    CHECK(std::abs(ads::Clearance(0.47f, 0.12f, 0.35f) - 0.35f) < 1e-6f && std::abs(ads::Clearance(0.30f, 0.12f, 0.35f) - 0.18f) < 1e-6f &&
          ads::Clearance(0.10f, 0.12f, 0.35f) == 0.0f && ads::Clearance(0.3f, 0.12f, 0.0f) == 0.0f);

    // The latch: 100 ms inside turns it on, 100 ms outside off; a change of mind within the dwell restarts it.
    ads::Policy policy;
    for (int i = 0; i < 9; ++i) {
        CHECK(!policy.Update(true, 0.011f));
    }
    CHECK(policy.Entering() && !policy.Active());
    policy.Update(false, 0.011f);
    CHECK(!policy.Entering() && !policy.Active());
    int on = -1;
    for (int i = 0; i < 20 && on < 0; ++i) {
        if (policy.Update(true, 0.011f)) {
            on = i;
        }
    }
    CHECK(on == 10);  // the first inside tick starts the clock; ten more of 11 ms reach 100 ms
    // Out for a moment (under the dwell): it stays on.
    for (int i = 0; i < 5; ++i) {
        CHECK(policy.Update(false, 0.011f));
    }
    CHECK(policy.Leaving());
    CHECK(policy.Update(true, 0.011f) && !policy.Leaving());
    // Flicking every tick (the session's toggling around its threshold): never turns off once on, never on from off.
    for (int i = 0; i < 100; ++i) {
        CHECK(policy.Update(i % 2 == 0, 0.011f));
    }
    for (int i = 0; i < 11; ++i) {
        policy.Update(false, 0.011f);
    }
    CHECK(!policy.Active());
    for (int i = 0; i < 100; ++i) {
        CHECK(!policy.Update(i % 2 == 0, 0.011f));
    }
    policy.Reset();
    CHECK(!policy.Active() && !policy.Entering() && !policy.Leaving());

    // The whole gate on the session's numbers (LE1MEVR.log 14:52-14:57): the eye 0.45-0.57 m behind the eyepiece at a
    // casual hold never shows the picture; brought up to 0.33 m it comes on after 100 ms, and the pull's own move (0.33 m
    // -> 0.12 m on the ASSISTED gun) can't turn it off because the gate is measured on the unassisted gun; lowered past
    // 0.50 m it goes 100 ms later.
    policy.Reset();
    ads::Reach const reach{};
    auto const tick = [&](float eyeToSight) {
        ads::Sample const v = with([&](ads::Sample& x) { x.eyeToSight = eyeToSight; });
        return policy.Update(ads::Inside(v, policy.Active(), reach), 0.011f);
    };
    bool casual = false;
    for (int i = 0; i < 200; ++i) {
        casual = casual || tick(0.45f + 0.12f * static_cast<float>(i % 13) / 12.0f);
    }
    CHECK(!casual);
    for (int i = 0; i < 12; ++i) {
        tick(0.33f);
    }
    CHECK(policy.Active());
    for (int i = 0; i < 100; ++i) {
        CHECK(tick(0.33f + 0.1f * static_cast<float>(i % 2)));  // 0.33 / 0.43: inside the exit reach
    }
    for (int i = 0; i < 11; ++i) {
        tick(0.55f);
    }
    CHECK(!policy.Active());
}

// ---- The guided calibration (core/vr/Calibration, research/25) ---------------------------------------------

namespace cal = mevr::vr::calibration;

// A small deterministic noise source (no <random> state shared between tests).
struct Noise {
    std::uint32_t state = 12345u;
    double Next() {  // -1..1
        state = state * 1664525u + 1013904223u;
        return static_cast<double>(state >> 8) / static_cast<double>(1u << 24) * 2.0 - 1.0;
    }
};

XrVector3f V3(double x, double y, double z) {
    return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
}
XrVector3f Add3(XrVector3f a, XrVector3f b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
XrVector3f Sub3v(XrVector3f a, XrVector3f b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
XrVector3f Scale3(XrVector3f a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Len3(XrVector3f a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
XrVector3f Unit3(XrVector3f a) { return Scale3(a, 1.0f / Len3(a)); }

// Synthetic aims: the player stands at `head` facing `yawDeg`, aims with eye `eye` at the three targets, the gun
// held at `trim` in the grip with its sight line `lineGun` (gun frame) from the grip, `relief` ahead of the eye.
std::vector<cal::AimSample> SyntheticAims(XrVector3f head, double yawDeg, int eye, XrQuaternionf trim, XrVector3f lineGun, float relief,
    double angleNoiseDeg, double positionNoise, bool rifle, XrVector3f foregripGun, XrQuaternionf leftTrim, std::uint32_t seed) {
    Noise noise{seed};
    cal::Anchor anchor{head, static_cast<float>(yawDeg * std::numbers::pi / 180.0)};
    XrVector3f const right = cal::AnchorRight(anchor);
    std::vector<cal::AimSample> samples;
    for (int i = 0; i < cal::kTargets; ++i) {
        cal::AimSample s;
        s.target = cal::TargetPosition(anchor, i);
        s.head.position = head;
        s.head.orientation = *cal::LookRotation(Sub3v(s.target, head));
        s.eyes[0] = Sub3v(head, Scale3(right, 0.032f));
        s.eyes[1] = Add3(head, Scale3(right, 0.032f));
        XrVector3f const e = s.eyes[eye];
        XrVector3f const d = Unit3(Sub3v(s.target, e));
        XrQuaternionf const gun = *cal::LookRotation(d);
        XrQuaternionf const jitter = AxisAngle(noise.Next(), noise.Next(), noise.Next() + 0.01, angleNoiseDeg);
        s.right.orientation = cal::Normalize(cal::Multiply(jitter, cal::Multiply(gun, cal::Conjugate(trim))));
        s.right.position = Add3(Sub3v(Add3(e, Scale3(d, relief)), cal::Rotate(gun, lineGun)),
            V3(noise.Next() * positionNoise, noise.Next() * positionNoise, noise.Next() * positionNoise));
        if (rifle) {
            s.hasLeft = true;
            s.left.position = Add3(s.right.position, cal::Rotate(gun, foregripGun));
            s.left.orientation = cal::Normalize(cal::Multiply(gun, leftTrim));
        }
        samples.push_back(s);
    }
    return samples;
}

void TestCalibration() {
    // ---- The pistol: the trim, the line and the eye come back from noisy aims ----
    XrQuaternionf const trim = cal::Normalize(cal::Multiply(AxisAngle(1, 0, 0, -35.0),
        cal::Multiply(AxisAngle(0, 1, 0, 4.0), AxisAngle(0, 0, 1, 3.0))));
    XrVector3f const lineGun{-0.012f, 0.065f, 0.0f};  // the sight line 6.5 cm above the grip, 1.2 cm to its left
    XrVector3f const head{0.1f, 1.62f, -0.2f};
    auto const pistol = SyntheticAims(head, 10.0, 1, trim, lineGun, 0.55f, 0.3, 0.002, false, {}, {0, 0, 0, 1}, 7u);
    cal::EyeChoice const choice = cal::ChooseEye(pistol);
    CHECK(choice.eye == 1);
    CHECK(choice.lateral[1] < 0.02f && choice.lateral[0] > 0.04f);
    cal::Stance const s = cal::Solve(pistol);
    CHECK(s.valid && s.samples == 3 && s.eye == 1 && s.eyeMeasured);
    CHECK(cal::AngleDeg(s.trim, trim) < 0.6f);
    CHECK(s.spreadDeg < 1.5f);
    CHECK(Len3(Sub3v(s.line, cal::Rotate(trim, lineGun))) < 0.006f);
    CHECK(std::abs(s.eyeRelief - 0.55f) < 0.01f);
    CHECK(!s.hasLeft);
    // The calibrated line from a grip of the samples runs through the aiming eye toward its target.
    for (cal::AimSample const& a : pistol) {
        cal::Line const line = cal::SightLine(a.right, s);
        XrVector3f const d = Unit3(Sub3v(a.target, a.eyes[1]));
        CHECK(cal::DirectionAngleDeg(line.direction, d) < 0.8f);
        XrVector3f const toEye = Sub3v(a.eyes[1], line.point);
        float const along = toEye.x * line.direction.x + toEye.y * line.direction.y + toEye.z * line.direction.z;
        CHECK(Len3(Sub3v(toEye, Scale3(line.direction, along))) < 0.012f);
        XrQuaternionf const gun = cal::GunOrientation(a.right.orientation, s);
        CHECK(cal::DirectionAngleDeg(cal::Rotate(gun, {0, 0, -1}), d) < 0.8f);
    }
    // ---- A shotgun one-handed or with both hands (cal::BlendHold; the owner, 2026-12-02) ----
    {
        cal::Stance oneHand = s;
        cal::Stance twoHands = s;
        twoHands.trim = cal::Normalize(cal::Multiply(AxisAngle(1, 0, 0, 30.0), s.trim));  // the rifle's cocked wrist
        twoHands.trim = {-twoHands.trim.x, -twoHands.trim.y, -twoHands.trim.z, -twoHands.trim.w};  // the same, the long way
        twoHands.line = {0.0f, 0.10f, 0.0f};
        twoHands.eyeRelief = 0.25f;
        twoHands.hasLeft = true;
        twoHands.stock = {0.18f, -0.20f, 0.05f};
        oneHand.line = {0.0f, 0.06f, 0.0f};
        cal::Stance const atOne = cal::BlendHold(oneHand, twoHands, 0.0f);
        CHECK(cal::AngleDeg(atOne.trim, oneHand.trim) < 0.1f && std::abs(atOne.line.y - 0.06f) < 1e-6f);
        CHECK(std::abs(atOne.eyeRelief - oneHand.eyeRelief) < 1e-6f && atOne.hasLeft && atOne.stock.x == 0.18f);
        cal::Stance const atTwo = cal::BlendHold(oneHand, twoHands, 1.0f);
        CHECK(cal::AngleDeg(atTwo.trim, twoHands.trim) < 0.1f && std::abs(atTwo.line.y - 0.10f) < 1e-6f);
        cal::Stance const half = cal::BlendHold(oneHand, twoHands, 0.5f);  // halfway, the short way round
        CHECK(std::abs(cal::AngleDeg(half.trim, oneHand.trim) - 15.0f) < 0.5f && std::abs(half.line.y - 0.08f) < 1e-6f);
        CHECK(cal::AngleDeg(cal::BlendHold(oneHand, twoHands, 7.0f).trim, twoHands.trim) < 0.1f);  // clamped
    }
    // The eye forced: the other one, flagged.
    cal::Stance const forced = cal::Solve(pistol, 0);
    CHECK(forced.valid && forced.eye == 0 && !forced.eyeMeasured);
    // A left-eyed player.
    auto const leftEyed = SyntheticAims(head, -20.0, 0, trim, lineGun, 0.5f, 0.2, 0.002, false, {}, {0, 0, 0, 1}, 11u);
    CHECK(cal::ChooseEye(leftEyed).eye == 0);
    cal::Stance const sl = cal::Solve(leftEyed);
    CHECK(sl.valid && sl.eye == 0 && cal::AngleDeg(sl.trim, trim) < 0.6f);
    // One aim 6 degrees off: the spread says so.
    auto off = pistol;
    off[2].right.orientation = cal::Normalize(cal::Multiply(AxisAngle(0, 1, 0, 6.0), off[2].right.orientation));
    CHECK(cal::Solve(off).spreadDeg > cal::kMaxSpreadDeg);
    // Nothing to solve.
    CHECK(!cal::Solve(std::span<cal::AimSample const>()).valid);

    // ---- The rifle: the foregrip, the left hand's trim, the hands' line and the stock ----
    XrQuaternionf const rifleTrim = cal::Normalize(cal::Multiply(AxisAngle(1, 0, 0, -12.0), AxisAngle(0, 0, 1, -6.0)));
    XrVector3f const foregrip{0.015f, -0.07f, -0.38f};
    XrQuaternionf const leftTrim = cal::Normalize(cal::Multiply(AxisAngle(0, 0, 1, 75.0), AxisAngle(1, 0, 0, -20.0)));
    auto const rifle = SyntheticAims(head, 0.0, 1, rifleTrim, {0.0f, 0.045f, 0.0f}, 0.13f, 0.25, 0.0015, true, foregrip, leftTrim, 23u);
    cal::Stance const r = cal::Solve(rifle);
    CHECK(r.valid && r.hasLeft && r.eye == 1);
    CHECK(cal::AngleDeg(r.trim, rifleTrim) < 0.6f);
    CHECK(Len3(Sub3v(r.foregrip, foregrip)) < 0.008f);
    CHECK(cal::AngleDeg(r.leftTrim, leftTrim) < 0.8f);
    CHECK(cal::DirectionAngleDeg(r.handsLine, Unit3(foregrip)) < 1.2f);
    CHECK(r.handsSpreadDeg < 1.5f);
    CHECK(std::abs(r.eyeRelief - 0.13f) < 0.01f);
    // Personal hand spacing and wrist angles are measured, never fitted to a generic rifle mesh.
    for (float span : {0.18f, 0.46f}) {
        XrVector3f const personalForegrip{-0.025f, -0.025f, -span};
        XrQuaternionf const personalLeftTrim = AxisAngle(0, 0, 1, span < 0.3f ? 40.0 : 95.0);
        auto const personal = SyntheticAims(head, 0.0, 1, rifleTrim, {0.0f, 0.045f, 0.0f}, 0.08f,
            0.0, 0.0, true, personalForegrip, personalLeftTrim, 23u);
        cal::Stance const solved = cal::Solve(personal);
        CHECK(solved.valid && solved.hasLeft);
        CHECK(Len3(Sub3v(solved.foregrip, personalForegrip)) < 0.001f);
        CHECK(cal::AngleDeg(solved.leftTrim, personalLeftTrim) < 0.1f);
        for (auto const& a : personal) {
            CHECK(cal::CheckRifleAim(a.head, a.right.position, a.left.position, a.target).problem == cal::AimProblem::None);
            CHECK(cal::DirectionAngleDeg(cal::SightLine(a.right, solved).direction, Unit3(Sub3v(a.target, a.eyes[1]))) < 0.1f);
        }
    }
    // The stock: the right grip below the eyes, a little to the right, just ahead (the head's level frame).
    XrVector3f stock{};
    for (cal::AimSample const& a : rifle) {
        XrQuaternionf const level = cal::YawRotation(cal::HeadingOf(a.head.orientation));
        stock = Add3(stock, Scale3(cal::Rotate(cal::Conjugate(level), Sub3v(a.right.position, a.head.position)), 1.0f / 3.0f));
    }
    CHECK(Len3(Sub3v(r.stock, stock)) < 1e-4f);
    CHECK(r.stock.y < -0.02f && r.stock.z < 0.0f);

    // ---- The rifle as it is really held (research/25 section 2): the right hand at the cheek, just behind the eye, the
    // left hand on a foregrip 8 cm below the sight line and 4 cm inboard, 0.26 m out. Captured; and each reason for
    // not capturing ----
    XrVector3f const foregripLow{-0.04f, -0.08f + 0.045f, -0.26f};  // gun frame from the right grip (the line 4.5 cm above it)
    auto const shouldered = SyntheticAims(head, 0.0, 1, rifleTrim, {0.0f, 0.045f, 0.0f}, -0.03f, 0.6, 0.004, true, foregripLow, leftTrim, 31u);
    for (cal::AimSample const& a : shouldered) {
        cal::AimCheck const c = cal::CheckRifleAim(a.head, a.right.position, a.left.position, a.target);
        CHECK(c.problem == cal::AimProblem::None);
        CHECK(c.stock < 0.2f && c.span > 0.25f && c.pointDeg < 15.0f);
        // The old test (the LEFT grip within 25 cm of the line of sight and 25 cm ahead of the eyes) refused it: a left
        // hand 0.26 m from a right hand 3 cm behind the eye is 23 cm ahead along the line.
        CHECK(!cal::OnTarget(a.head, a.left.position, a.target, 20.0f, 0.25f, 0.25f));
    }
    {
        cal::AimSample const& a = shouldered[1];
        XrPosef away = a.head;
        away.orientation = *cal::LookRotation(Sub3v(shouldered[2].target, a.head.position));  // looking at another target
        CHECK(cal::CheckRifleAim(away, a.right.position, a.left.position, a.target).problem == cal::AimProblem::LookAtTarget);
        XrVector3f const lowReady = Add3(a.right.position, {0.0f, -0.25f, -0.35f});  // carried, not shouldered
        CHECK(cal::CheckRifleAim(a.head, lowReady, Add3(lowReady, Sub3v(a.left.position, a.right.position)), a.target).problem ==
              cal::AimProblem::NotShouldered);
        CHECK(cal::CheckRifleAim(a.head, a.right.position, Add3(a.right.position, {0.03f, 0.0f, -0.05f}), a.target).problem ==
              cal::AimProblem::HandsTooClose);
        XrVector3f const sideways = Add3(a.right.position, Scale3(cal::AnchorRight(cal::Anchor{head, 0.0f}), -0.3f));
        cal::AimCheck const c = cal::CheckRifleAim(a.head, a.right.position, sideways, a.target);
        CHECK(c.problem == cal::AimProblem::NotPointing && c.pointDeg > 45.0f);
        CHECK(std::string(cal::ProblemName(c.problem)) == "not-pointing-at-target");
    }
    // The pistol's reasons.
    {
        cal::AimSample const& a = pistol[0];
        CHECK(cal::CheckPistolAim(a.head, a.right.position, a.target).problem == cal::AimProblem::None);
        CHECK(cal::CheckPistolAim(a.head, Add3(a.right.position, {0.0f, -0.3f, 0.0f}), a.target).problem == cal::AimProblem::PistolOffLine);
        CHECK(cal::CheckPistolAim(a.head, Add3(a.head.position, {0.0f, -0.05f, 0.0f}), a.target).problem == cal::AimProblem::PistolTooClose);
    }
    // The rifle's sway: 3 cm and 5 degrees of drift hold (the pistol's 2.5 cm / 4 degrees wouldn't).
    {
        cal::Stillness hold;
        XrPosef p[cal::Stillness::kMaxPoses]{};
        for (XrPosef& q : p) {
            q.orientation = {0, 0, 0, 1};
        }
        bool const all[cal::Stillness::kMaxPoses] = {true, true, true};
        float h = 0.0f;
        for (int frame = 0; frame <= 120; ++frame) {
            float const t = std::min(static_cast<float>(frame) / 90.0f, 1.0f);
            p[2].position = {0.0f, -0.03f * t, 0.0f};
            p[2].orientation = AxisAngle(1, 0, 0, 5.0 * t);
            h = hold.Update(p, all, 1.0f / 90.0f, cal::kRifleStill);
        }
        CHECK(h >= cal::kRifleStill.seconds);
        cal::Stillness strict;
        for (int frame = 0; frame <= 90; ++frame) {
            float const t = static_cast<float>(frame) / 90.0f;
            p[2].position = {0.0f, -0.03f * t, 0.0f};
            p[2].orientation = AxisAngle(1, 0, 0, 5.0 * t);
            strict.Update(p, all, 1.0f / 90.0f, cal::StillSettings{});
        }
        CHECK(strict.Held() < 1.0f && strict.Moved() == 2);  // the left hand broke it
    }

    // ---- The three aims' judgement (cal::AimSet) ----
    auto const fill = [](cal::AimSet& set, std::vector<cal::AimSample> const& samples) {
        for (int i = 0; i < cal::kTargets; ++i) {
            if (!set.Has(i)) {
                set.Add(i, samples[static_cast<std::size_t>(i)]);
            }
        }
    };
    auto const twisted = [](cal::AimSample s, double deg) {
        s.right.orientation = cal::Normalize(cal::Multiply(AxisAngle(0, 1, 0, deg), s.right.orientation));
        return s;
    };
    {
        // Agreeing aims: accepted.
        cal::AimSet set;
        fill(set, shouldered);
        CHECK(set.Count() == 3 && set.Next() == -1);
        cal::Review const ok = set.Finish(-1, cal::kMaxRifleSpreadDeg);
        CHECK(ok.result == cal::Review::Result::Accepted && ok.stance.valid && ok.stance.samples == 3);
        CHECK(cal::AngleDeg(ok.stance.trim, rifleTrim) < 1.0f);
        CHECK(Len3(Sub3v(ok.stance.foregrip, foregripLow)) < 0.012f);
    }
    {
        // One aim 8 degrees off: only its target is aimed again; aimed well, accepted.
        cal::AimSet set;
        std::vector<cal::AimSample> bad = shouldered;
        bad[1] = twisted(bad[1], 8.0);
        fill(set, bad);
        cal::Review const r1 = set.Finish(-1, cal::kMaxRifleSpreadDeg);
        CHECK(r1.result == cal::Review::Result::RedoOne && r1.outlier == 1 && r1.failures == 1);
        CHECK(r1.spreadDeg > cal::kMaxRifleSpreadDeg && r1.outlierDeg > 6.5f && r1.outlierDeg < 9.5f && r1.pairSpreadDeg < 1.5f);
        CHECK(set.Count() == 2 && set.Has(0) && !set.Has(1) && set.Has(2) && set.Next() == 1);
        set.Add(1, shouldered[1]);
        cal::Review const r2 = set.Finish(-1, cal::kMaxRifleSpreadDeg);
        CHECK(r2.result == cal::Review::Result::Accepted && r2.stance.samples == 3);
    }
    {
        // The same aim off again: after two failed judgements the agreeing pair is kept, the outlier left out.
        cal::AimSet set;
        std::vector<cal::AimSample> bad = shouldered;
        bad[2] = twisted(bad[2], -9.0);
        fill(set, bad);
        CHECK(set.Finish(-1, cal::kMaxRifleSpreadDeg).result == cal::Review::Result::RedoOne);
        CHECK(set.Next() == 2);
        set.Add(2, twisted(shouldered[2], 9.0));
        cal::Review const rv = set.Finish(-1, cal::kMaxRifleSpreadDeg);
        CHECK(rv.result == cal::Review::Result::AcceptedPair && rv.outlier == 2 && rv.failures == 2);
        CHECK(rv.stance.valid && rv.stance.samples == 2 && rv.stance.spreadDeg <= cal::kMaxRifleSpreadDeg);
        CHECK(cal::AngleDeg(rv.stance.trim, rifleTrim) < 1.0f);
        CHECK(std::string(cal::ResultName(rv.result)) == "accepted-pair");
    }
    {
        // All three far apart: no pair agrees, so all three again (the failures still count toward the fallback).
        cal::AimSet set;
        std::vector<cal::AimSample> bad = shouldered;
        bad[0] = twisted(bad[0], -12.0);
        bad[2] = twisted(bad[2], 12.0);
        fill(set, bad);
        cal::Review const rv = set.Finish(-1, cal::kMaxRifleSpreadDeg);
        CHECK(rv.result == cal::Review::Result::RedoAll && set.Count() == 0 && set.Next() == 0 && set.Failures() == 1);
        // The pistol keeps 3 degrees: the same 8-degree outlier is one target again.
        cal::AimSet pistolSet;
        std::vector<cal::AimSample> p = pistol;
        p[0] = twisted(p[0], 8.0);
        fill(pistolSet, p);
        cal::Review const rp = pistolSet.Finish(-1, cal::kMaxSpreadDeg);
        CHECK(rp.result == cal::Review::Result::RedoOne && rp.outlier == 0);
    }
    {
        // B takes back the aim taken last, whatever its target.
        cal::AimSet set;
        set.Add(0, shouldered[0]);
        set.Add(2, shouldered[2]);
        CHECK(set.Back() == 2 && set.Count() == 1 && set.Next() == 1);
        CHECK(set.Back() == 0 && set.Back() == -1);
    }

    // ---- The rifle's orbs: a foregrip's distance apart, within the left arm's reach ----
    {
        cal::Anchor const at{head, 0.0f};
        float const unmeasured = cal::ForegripDistance({});
        CHECK(std::abs(unmeasured - 0.29f) < 1e-6f);
        XrVector3f const rear = cal::OrbRest(at, cal::Orb::RifleRear);
        XrVector3f const front = cal::OrbRest(at, cal::Orb::RifleFront);
        XrVector3f const apart = Sub3v(front, rear);
        CHECK(std::abs(-apart.z - 0.29f) < 1e-4f && apart.y < -0.02f && apart.x < -0.02f);  // ahead, lower, inboard
        CHECK(Len3(apart) < 0.31f);  // was 0.40 m
        // The user's measures (arms 0.73 m, shoulders 0.29 m): 0.28 m, and the left shoulder reaches it bent.
        float const user = cal::ForegripDistance({0.73f, 0.29f});
        CHECK(user > 0.26f && user < 0.30f);
        XrVector3f const userFront = cal::OrbRest(at, cal::Orb::RifleFront, {0.73f, 0.29f});
        XrVector3f const leftShoulder = cal::AnchorPoint(at, -0.145f, -0.22f, -0.02f);
        CHECK(Len3(Sub3v(userFront, leftShoulder)) <= 0.85f * 0.73f + 1e-3f);
        // Short arms and broad shoulders: shorter, never below 0.2 m.
        float const tight = cal::ForegripDistance({0.55f, 0.45f});
        CHECK(tight >= 0.2f && tight < 0.24f);
        CHECK(cal::ForegripDistance({std::numeric_limits<float>::quiet_NaN(), std::nullopt}) == unmeasured);
    }
    // The grab point: the grip's origin moved in its frame, mirrored for the left hand.
    {
        XrPosef grip;
        grip.position = {0.1f, 1.2f, -0.4f};
        grip.orientation = AxisAngle(0, 1, 0, 90.0);  // -Z (ahead) turned to -X
        XrVector3f const gr = cal::GrabPoint(grip, {0.01f, 0.0f, -0.03f}, false);
        CHECK(std::abs(gr.x - (0.1f - 0.03f)) < 1e-5f && std::abs(gr.z - (-0.4f - 0.01f)) < 1e-5f);
        XrVector3f const l = cal::GrabPoint(grip, {0.01f, 0.0f, -0.03f}, true);
        CHECK(std::abs(l.z - (-0.4f + 0.01f)) < 1e-5f);
        CHECK(Len3(Sub3v(cal::GrabPoint(grip, {}, true), grip.position)) < 1e-6f);
    }

    // ---- Rotation helpers ----
    XrQuaternionf const look = *cal::LookRotation({1.0f, 0.0f, -1.0f});
    CHECK(cal::DirectionAngleDeg(cal::Rotate(look, {0, 0, -1}), {1, 0, -1}) < 0.01f);
    CHECK(cal::Rotate(look, {0, 1, 0}).y > 0.999f);  // level: no cant
    CHECK(!cal::LookRotation({0.0f, 1.0f, 0.0f}).has_value());
    // The neutral hand trim (2026-11-06): the default hand frame is the [Hands] angle's 90/0/0 (fingers down the grip's -Y, the
    // thumb side its -Z); the measured fingers (the arm in the grip's axes) turn it the least way, keeping its roll as near the
    // default's as the turn allows; the arm's direction in the grip's axes from any grip.
    {
        XrQuaternionf const base = cal::DefaultHandFrame();
        CHECK(cal::DirectionAngleDeg(cal::Rotate(base, {0, 0, -1}), {0, -1, 0}) < 0.01f);
        CHECK(cal::DirectionAngleDeg(cal::Rotate(base, {0, 1, 0}), {0, 0, -1}) < 0.01f);
        XrQuaternionf const grip = cal::Normalize(cal::Multiply(AxisAngle(1, 0, 0, -40), AxisAngle(0, 0, 1, 25)));
        XrVector3f const arm{0.15f, -0.10f, -0.60f};
        auto const fingers = cal::FingersInGrip(grip, arm);
        CHECK(fingers.has_value());
        if (fingers) {
            CHECK(cal::DirectionAngleDeg(cal::Rotate(grip, *fingers), arm) < 0.01f);
            XrQuaternionf const neutral = cal::NeutralHandTrim(*fingers, base);
            XrQuaternionf const hand = cal::Normalize(cal::Multiply(grip, neutral));
            CHECK(cal::DirectionAngleDeg(cal::Rotate(hand, {0, 0, -1}), arm) < 0.01f);  // the fingers along the arm
        }
        // Fingers measured 30 degrees from the default's, tilted forward: the trim turns 30 degrees, the thumb side tilts with
        // the fingers in their common plane and gains no roll.
        XrVector3f const tilted{0.0f, -std::cos(0.5235988f), -std::sin(0.5235988f)};
        XrQuaternionf const t = cal::NeutralHandTrim(tilted, base);
        CHECK(std::abs(cal::AngleDeg(t, base) - 30.0f) < 0.05f);
        CHECK(std::abs(cal::Rotate(t, {0, 1, 0}).x) < 1e-5f);  // no roll: the thumb side stays in the y-z plane
        CHECK(cal::AngleDeg(cal::NeutralHandTrim({0.0f, -1.0f, 0.0f}, base), base) < 0.1f);  // as the default: unchanged
        CHECK(!cal::FingersInGrip(grip, {0.0f, 0.0f, 0.0f}).has_value());
        XrVector3f const shoulder = cal::ShoulderPoint({0.1f, 1.7f, 0.2f}, {1.0f, 0.0f, 0.0f}, 0.40f, 1.45f, 0);
        CHECK(std::abs(shoulder.x - (0.1f - 0.20f)) < 1e-6f && shoulder.y == 1.45f && std::abs(shoulder.z - 0.2f) < 1e-6f);
    }
    CHECK(std::abs(cal::HeadingOf(cal::YawRotation(0.5f)) - 0.5f) < 1e-4f);
    XrQuaternionf const qs[] = {AxisAngle(0, 1, 0, 10), AxisAngle(0, 1, 0, 12)};
    XrQuaternionf const flipped[] = {qs[0], {-qs[1].x, -qs[1].y, -qs[1].z, -qs[1].w}};
    CHECK(cal::AngleDeg(*cal::Mean(flipped), AxisAngle(0, 1, 0, 11)) < 0.05f);  // sign-aligned

    // ---- Applying: onto the line, and where it meets the board ----
    cal::Line line;
    line.point = {0.0f, 0.0f, 0.0f};
    line.direction = {0.0f, 0.0f, -1.0f};
    XrVector3f const shift = cal::ShiftOntoLine({0.03f, -0.04f, -2.0f}, line, 1.0f);
    CHECK(std::abs(shift.x + 0.03f) < 1e-5f && std::abs(shift.y - 0.04f) < 1e-5f && std::abs(shift.z) < 1e-5f);
    CHECK(std::abs(Len3(cal::ShiftOntoLine({0.03f, -0.04f, -2.0f}, line, 0.025f)) - 0.025f) < 1e-5f);
    line.point = {0.0f, 1.6f, 0.0f};
    XrVector3f const hit = cal::OnPlane(line, {0.0f, 1.6f, -5.0f}, {0.0f, 0.0f, 1.0f}, 0.5f, 3.0f);
    CHECK(std::abs(hit.z + 5.0f) < 1e-4f && std::abs(hit.y - 1.6f) < 1e-4f);
    XrVector3f const away = cal::OnPlane(line, {0.0f, 1.6f, 5.0f}, {0.0f, 0.0f, 1.0f}, 0.5f, 3.0f);  // behind: the fallback
    CHECK(std::abs(away.z + 3.0f) < 1e-4f);

    // ---- Body ----
    CHECK(std::abs(cal::ShoulderWidth({-0.2f, 1.4f, -0.6f}, {0.19f, 1.42f, -0.62f}, {0.0f, 0.0f, -1.0f}) - 0.39f) < 1e-4f);
    CHECK(std::abs(cal::ArmLength(1.71f, 0.39f).value_or(0.0f) - 0.66f) < 1e-4f);
    CHECK(!cal::ArmLength(0.5f, 0.39f).has_value());
    auto const crouch = cal::CrouchFromHeights(1.65, 1.05);
    CHECK(crouch && std::abs(crouch->crouchBelow - (1.0 - 0.5 * 0.6 / 1.65)) < 1e-9 &&
          std::abs(crouch->standAbove - (1.0 - 0.35 * 0.6 / 1.65)) < 1e-9);
    CHECK(!cal::CrouchFromHeights(1.65, 1.55).has_value());  // too shallow to tell apart
    auto const deep = cal::CrouchFromHeights(1.65, 0.5);
    CHECK(deep && deep->crouchBelow >= 0.3 && deep->standAbove >= deep->crouchBelow + 0.02);

    // ---- Holding still ----
    cal::Stillness still;
    cal::StillSettings const settings;
    Noise jitter{99u};
    XrPosef poses[cal::Stillness::kMaxPoses]{};
    bool const used[cal::Stillness::kMaxPoses] = {true, true, false};
    for (XrPosef& p : poses) {
        p.orientation = {0, 0, 0, 1};
    }
    float held = 0.0f;
    for (int frame = 0; frame < 100; ++frame) {
        XrPosef now[cal::Stillness::kMaxPoses];
        for (int i = 0; i < cal::Stillness::kMaxPoses; ++i) {
            now[i] = poses[i];
            now[i].position = Add3(poses[i].position, V3(jitter.Next() * 0.002, jitter.Next() * 0.002, 0.0));
        }
        held = still.Update(now, used, 1.0f / 90.0f, settings);
    }
    CHECK(held >= settings.seconds);
    CHECK(Len3(still.Average(0).position) < 0.001f);
    XrPosef moved[cal::Stillness::kMaxPoses];
    for (int i = 0; i < cal::Stillness::kMaxPoses; ++i) {
        moved[i] = poses[i];
    }
    moved[1].position = {0.05f, 0.0f, 0.0f};  // the right hand moved 5 cm: the hold starts over
    CHECK(still.Update(moved, used, 1.0f / 90.0f, settings) == 0.0f);
    moved[0].orientation = AxisAngle(0, 1, 0, 8.0);  // the head turned 8 degrees
    still.Update(moved, used, 1.0f / 90.0f, settings);
    CHECK(still.Held() == 0.0f);

    // ---- Step criteria ----
    CHECK(cal::LookingAhead(AxisAngle(1, 0, 0, 10.0)) && !cal::LookingAhead(AxisAngle(1, 0, 0, 30.0)));
    XrVector3f const h{0.0f, 1.6f, 0.0f};
    CHECK(cal::TPose(h, {-0.85f, 1.45f, 0.0f}, {0.85f, 1.45f, 0.0f}));
    CHECK(!cal::TPose(h, {-0.3f, 1.45f, 0.0f}, {0.3f, 1.45f, 0.0f}));     // arms down or in
    CHECK(!cal::TPose(h, {-0.85f, 0.9f, 0.0f}, {0.85f, 0.9f, 0.0f}));     // hands at the hips
    CHECK(cal::ArmsForward(h, {-0.2f, 1.4f, -0.65f}, {0.2f, 1.4f, -0.65f}, {0, 0, -1}));
    CHECK(!cal::ArmsForward(h, {-0.2f, 1.4f, -0.2f}, {0.2f, 1.4f, -0.65f}, {0, 0, -1}));
    CHECK(cal::Crouched(1.65f, 1.3f) && !cal::Crouched(1.65f, 1.5f));
    cal::AimSample const& a0 = pistol[0];
    CHECK(cal::OnTarget(a0.head, a0.right.position, a0.target));
    CHECK(!cal::OnTarget(a0.head, Add3(a0.right.position, {0.3f, 0.0f, 0.0f}), a0.target));  // the hand off the line of sight
    CHECK(!cal::OnTarget(a0.head, a0.right.position, pistol[1].target));                      // looking at another target

    // ---- Layout: the targets about 17 degrees across and 15 up/down; the panel clear of them ----
    cal::Anchor const anchor{h, 0.0f};
    XrVector3f const upperLeft = Sub3v(cal::TargetPosition(anchor, 1), h);
    CHECK(upperLeft.x < 0.0f && upperLeft.y > 0.0f);
    double const yawUL = std::atan2(-upperLeft.x, -upperLeft.z) * 180.0 / std::numbers::pi;
    CHECK(yawUL > 15.0 && yawUL < 19.0);
    XrPosef const panel = cal::PanelPose(anchor, true);
    for (int i = 0; i < cal::kTargets; ++i) {
        CHECK(cal::DirectionAngleDeg(Sub3v(panel.position, h), Sub3v(cal::TargetPosition(anchor, i), h)) > 22.0f);
    }
    // Quads face the eyes: their +Z points back at them.
    CHECK(cal::DirectionAngleDeg(cal::Rotate(panel.orientation, {0, 0, 1}), Sub3v(h, panel.position)) < 0.1f);
    XrPosef const board = cal::BoardPose(anchor);
    CHECK(cal::Rotate(board.orientation, {0, 0, 1}).z > 0.999f && std::abs(board.position.z + cal::kBoardDistance) < 1e-4f);
    cal::Anchor const turned{h, static_cast<float>(std::numbers::pi / 2.0)};  // facing -X (turned left)
    CHECK(cal::AnchorForward(turned).x < -0.999f && cal::AnchorRight(turned).z < -0.999f);

    // ---- Text ----
    XrVector3f const v{0.0123f, -0.0456f, 1.5f};
    auto const parsed = cal::ParseVector(cal::FormatVector(v));
    CHECK(parsed && Len3(Sub3v(*parsed, v)) < 1e-4f);
    auto const rotation = cal::ParseRotation(cal::FormatRotation(trim));
    CHECK(rotation && cal::AngleDeg(*rotation, trim) < 0.01f);
    CHECK(!cal::ParseVector("1, 2").has_value() && !cal::ParseVector("1, 2, x").has_value() && !cal::ParseRotation("0, 0, 0, 0"));
    CHECK(cal::ProfileKey("/interaction_profiles/oculus/touch_controller", "Meta Quest 3") == "oculus_touch_controller__meta_quest_3");
    CHECK(cal::ProfileKey("/interaction_profiles/valve/index_controller", "SteamVR/OpenXR : lighthouse") ==
          "valve_index_controller__steamvr_openxr_lighthouse");
    CHECK(cal::ProfileKey("", "") == "unknown");
    CHECK(cal::ProfileLabel("/interaction_profiles/oculus/touch_controller", "Meta Quest 3") == "Touch Controller (Meta Quest 3)");
    CHECK(cal::ListHas("a, b,c", "b") && cal::ListHas("a, b,c", "c") && !cal::ListHas("a,bb", "b") && !cal::ListHas("", "a"));

    // ---- "At the shoulder" around a measured stock point (core/ik/TwoHand) ----
    using mevr::ik::Vec3;
    Vec3 const stockPoint{0.06, -0.12, 0.05};  // 6 cm right, 12 cm below the eyes, 5 cm behind them
    mevr::ik::ShoulderZone const zone = mevr::ik::ShoulderZoneAround(stockPoint);
    CHECK(std::abs(zone.maxDrop - 0.24) < 1e-9 && zone.minDrop == 0.0 && std::abs(zone.maxSide - 0.20) < 1e-9);
    CHECK(std::abs(zone.minForward + 0.17) < 1e-9 && std::abs(zone.maxForward - 0.12) < 1e-9);
    Vec3 const eyes{0.0, 1.6, 0.0};
    Vec3 const ahead{0.0, 0.0, -1.0};
    Vec3 const up{0.0, 1.0, 0.0};
    CHECK(mevr::ik::Shouldered(eyes, ahead, up, eyes + stockPoint, false, zone));
    CHECK(!mevr::ik::Shouldered(eyes, ahead, up, eyes + Vec3{0.35, -0.12, 0.05}, false, zone));  // off to the side
    CHECK(!mevr::ik::Shouldered(eyes, ahead, up, eyes + Vec3{0.06, -0.12, -0.45}, false, zone));  // held out ahead
    CHECK(mevr::ik::Shouldered(eyes, ahead, up, eyes + Vec3{0.06, -0.12, -0.15}, true, zone));    // inside with the margin

    // ---- The shoulder in the torso's frame (the owner, 2026-12-02: the sniper's stock went to the chest aiming left) ----
    // The torso faces ahead; the head turns 45 degrees left about a neck 8 cm behind the eyes; the grip stays on the shoulder.
    Vec3 const shoulderStock{0.18, -0.20, 0.05};
    mevr::ik::ShoulderZone const shoulderZone = mevr::ik::ShoulderZoneAround(shoulderStock);
    double const halfTurn = std::sqrt(0.5);
    Vec3 const headTurned{-halfTurn, 0.0, -halfTurn};
    Vec3 const neckPivot = eyes + Vec3{0.0, 0.0, 0.08};
    Vec3 const headTurnedEyes = neckPivot + headTurned * 0.08;
    Vec3 const onShoulder = eyes + shoulderStock;
    CHECK(!mevr::ik::Shouldered(headTurnedEyes, headTurned, up, onShoulder, false, shoulderZone));  // the head's frame: off the shoulder
    mevr::ik::ShoulderFrame const torsoFrame = mevr::ik::ShoulderFrameOf(headTurnedEyes, headTurned, up, ahead);
    CHECK(torsoFrame.valid && mevr::ik::Length(torsoFrame.origin - eyes) < 1e-9);  // the eyes put back over the neck
    CHECK(mevr::ik::Length(torsoFrame.right - Vec3{1.0, 0.0, 0.0}) < 1e-9);
    CHECK(mevr::ik::Shouldered(torsoFrame.origin, torsoFrame.forward, up, onShoulder, false, shoulderZone));
    CHECK(mevr::ik::Length(mevr::ik::ShoulderGrip(torsoFrame, up, shoulderStock) - onShoulder) < 1e-9);
    CHECK(mevr::ik::Length(mevr::ik::ShoulderGrip(torsoFrame, up, shoulderStock, true) - (eyes + Vec3{-0.18, -0.20, 0.05})) < 1e-9);
    // The stock's pull is gradual (research/133: the grip jumped 11-38 cm onto the stock point at the zone's edge): onto
    // it within 3 cm, none from 12 cm, continuous, never decreasing, never past the stock point, the slope bounded.
    CHECK(mevr::ik::StockKept(0.0) == 0.0 && mevr::ik::StockKept(0.03) == 0.0);
    CHECK(mevr::ik::StockKept(0.12) == 0.12 && mevr::ik::StockKept(0.30) == 0.30);
    {
        double last = 0.0;
        double steepest = 0.0;
        bool ordered = true;
        for (int i = 1; i <= 2000; ++i) {
            double const d = 0.15 * i / 2000.0;
            double const kept = mevr::ik::StockKept(d);
            ordered = ordered && kept >= last - 1e-12 && kept <= d + 1e-12;
            steepest = std::max(steepest, (kept - last) / (0.15 / 2000.0));
            last = kept;
        }
        CHECK(ordered);
        CHECK(steepest < 1.85);  // no step anywhere: the pulled grip moves at most 1.85 times as fast as the hand
    }
    CHECK(std::abs(mevr::ik::StockKept(0.12 - 1e-6) - (0.12 - 1e-6)) < 1e-8);  // slope 1 into the band's end
    CHECK(mevr::ik::StockKept(0.05, 0.05, 0.05) == 0.0 && mevr::ik::StockKept(0.06, 0.05, 0.05) == 0.06);  // an empty band
    Vec3 const stockAt = onShoulder;
    CHECK(mevr::ik::Length(mevr::ik::StockPulled(stockAt + Vec3{0.02, 0.0, 0.0}, stockAt) - stockAt) < 1e-12);
    CHECK(mevr::ik::Length(mevr::ik::StockPulled(stockAt + Vec3{0.0, 0.15, 0.0}, stockAt) - (stockAt + Vec3{0.0, 0.15, 0.0})) < 1e-12);
    Vec3 const halfway = mevr::ik::StockPulled(stockAt + Vec3{0.0, 0.0, -0.075}, stockAt);  // ahead of the shoulder, in the band
    CHECK(std::abs(halfway.x - stockAt.x) < 1e-12 && halfway.z < stockAt.z && halfway.z > stockAt.z - 0.075);
    // Turned with the torso too: the frame and the shoulder point turn with it.
    mevr::ik::ShoulderFrame const allTurned = mevr::ik::ShoulderFrameOf(eyes, headTurned, up, headTurned);
    CHECK(allTurned.valid && mevr::ik::Length(allTurned.origin - eyes) < 1e-9 && mevr::ik::Length(allTurned.forward - headTurned) < 1e-9);
    // No torso facing: the head's, as before; looking straight down without one: no frame.
    mevr::ik::ShoulderFrame const headOnly = mevr::ik::ShoulderFrameOf(headTurnedEyes, headTurned, up, std::nullopt);
    CHECK(headOnly.valid && mevr::ik::Length(headOnly.origin - headTurnedEyes) < 1e-9 && mevr::ik::Length(headOnly.forward - headTurned) < 1e-9);
    CHECK(!mevr::ik::ShoulderFrameOf(eyes, Vec3{0.0, -1.0, 0.0}, up, std::nullopt).valid);
    CHECK(mevr::ik::ShoulderFrameOf(eyes, Vec3{0.0, -1.0, 0.0}, up, ahead).valid);  // the torso's facing is enough
}

// The main menu's settings (core/vr/MenuSettings, research/28): the schema, what a slider reads, the conversions
// between rows and settings, and its edits of an ini file (key by key, the rest of the file untouched).
void TestMenuSettings() {
    namespace nr = mevr::vr::cheeky_nr;
    CHECK(!nr::ReadSnapshot("{}").ready && !nr::ReadSnapshot("partial").ready);
    auto const neuralOff = nr::ReadSnapshot(R"({"settings":{"NrEnabled":false,"NrProcessingOrder":0},"nr_details":{"universal":{}}})");
    CHECK(neuralOff.ready && !neuralOff.enabled);
    auto const waiting = nr::ReadSnapshot(R"({"settings":{"NrEnabled":true,"NrProcessingOrder":2},
        "nr_details":{"universal":{"reason":"Waiting for the OpenXR layer","evaluated_left":true}}})");
    CHECK(waiting.ready && waiting.enabled && waiting.universal && waiting.status == "Waiting for the OpenXR layer");
    auto const active = nr::ReadSnapshot(R"({"settings":{"NrEnabled":1,"NrProcessingOrder":2},"nr_details":
        {"universal":{"layer_reporting":true,"evaluated_left":true,"evaluated_right":true}}})");
    CHECK(active.enabled && active.universal && active.status == "Last OpenXR result: both eyes evaluated.");
    CHECK(active.ready && !active.tuningAvailable);
    auto const tuned = nr::ReadSnapshot(R"({"settings":{
        "NrEnabled":true,"NrProcessingOrder":2,"NrPasses":3,"NrPreset":2,"NrFoveated":false,
        "NrAutomaticMask":1,"NrSkinStructureStrength":1.5,"NrStyle":1,"NrIntensity":0.8,
        "NrLocalStructureStrength":1.2,"NrLocalToneStrength":1.4,"NrPass2SameAsPass1":true,
        "NrPass2Style":0,"NrPass2Intensity":1,"NrPass2LocalStructureStrength":1,"NrPass2LocalToneStrength":1,
        "NrPass3SameAsPass1":0,"NrPass3Style":2,"NrPass3Intensity":0.75,
        "NrPass3LocalStructureStrength":1.5,"NrPass3LocalToneStrength":1.25
    },"nr_details":{"universal":{}}})");
    CHECK(tuned.tuningAvailable);
    auto const tuningValue = [&](std::string_view menuKey) {
        for (std::size_t i = 0; i < std::size(nr::kControls); ++i) {
            if (nr::kControls[i].field.key == menuKey) return tuned.tuning[i];
        }
        return -1.0f;
    };
    CHECK(tuningValue("neural_passes") == 3 && tuningValue("neural_foveated") == 0 && tuningValue("neural_pass2_link") == 1);
    CHECK(tuningValue("neural_pass3_style") == 2 && tuningValue("neural_pass3_tone") == 1.25f);
    CHECK(nr::SettingValue(nr::kControls[0], 0.0f, "3") == "3");
    CHECK(!nr::SettingValue(nr::kControls[0], 0.0f, "4"));
    CHECK(!nr::SettingValue(nr::kControls[0], 0.0f, "2\nFgEnabled=1"));
    CHECK(nr::SetCommand(9, {{"DLSS-NR", "NrPasses", "3", 0}, {"DLSS-NR", "NrPass3Intensity", "0.750", 0}}) ==
        "1\n9\nset\nNrPasses=3\nNrPass3Intensity=0.750\n");
    CHECK(nr::SetCommand(7, true) == "1\n7\nset\nNrProcessingOrder=2\nNrEnabled=1\n");
    CHECK(nr::SetCommand(8, false) == "1\n8\nset\nNrEnabled=0\n");
    namespace ms = mevr::vr::menu_settings;
    namespace rt = mevr::vr::render_target;
    // The schema: unique, well-formed keys; numbers' defaults inside their ranges.
    auto const* const labelSize = ms::Find("interact_label_size");
    CHECK(labelSize != nullptr && labelSize->type == ms::Type::Number && labelSize->number == 100.0f &&
          labelSize->min == 30.0f && labelSize->max == 150.0f && labelSize->format == ms::Format::Percent);
    std::vector<std::string> keys;
    for (ms::Field const& f : ms::Schema()) {
        std::string const key = f.key;
        CHECK(!key.empty());
        CHECK(std::all_of(key.begin(), key.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }));
        CHECK(std::find(keys.begin(), keys.end(), key) == keys.end());
        keys.push_back(key);
        if (f.type == ms::Type::Number) {
            CHECK(f.min < f.max);
            CHECK(f.number >= f.min && f.number <= f.max);
            CHECK(ms::Find(key + "_text") == nullptr);  // the companion's name is free
        }
    }
    CHECK(ms::Find("crouch") != nullptr && ms::Find("crouch")->type == ms::Type::Flag);
    CHECK(ms::Find("streamer_view") != nullptr && ms::Find("streamer_view")->type == ms::Type::Choice &&
        std::string_view(ms::Find("streamer_view")->text) == "full");
    CHECK(ms::Find("streamer_stab") != nullptr && ms::Find("streamer_stab")->type == ms::Type::Choice &&
        std::string_view(ms::Find("streamer_stab")->text) == "gentle");
    CHECK(ms::Find("section") != nullptr && ms::Find("section")->local);
    CHECK(ms::Find("nonsense") == nullptr);
    ms::Field const* trim = ms::Find("trim_pitch");
    CHECK(trim != nullptr && ms::Clamp(*trim, 45.0f) == 30.0f && ms::Clamp(*trim, -45.0f) == -30.0f);
    CHECK(trim != nullptr && ms::Clamp(*trim, std::numeric_limits<float>::quiet_NaN()) == 0.0f);
    CHECK(ms::Clamp(*ms::Find("crouch"), 0.4f) == 1.0f);
    // About's build line (the version from CMake, the commit from tools/cmake/BuildInfo.cmake).
    CHECK(ms::Find("about_build") != nullptr && ms::Find("about_build")->type == ms::Type::Text);
    CHECK(ms::AboutBuild("0.1.0", "1a0622c1f2", false) == "MEVR 0.1.0 \xC2\xB7 commit 1a0622c1f2");
    CHECK(ms::AboutBuild("0.2.0", "1a0622c1f2-dirty", true) == "MEVR 0.2.0 \xC2\xB7 commit 1a0622c1f2-dirty \xC2\xB7 development build");
    CHECK(ms::AboutBuild("0.1.0", "unknown", false) == "MEVR 0.1.0");  // built without git

    // What a slider reads.
    CHECK(ms::FormatValue(ms::Format::SignedPercent, 8.0f) == "+8%");
    CHECK(ms::FormatValue(ms::Format::SignedPercent, -2.0f) == "-2%");
    CHECK(ms::FormatValue(ms::Format::SignedPercent, 0.2f) == "0%");  // no "+0" or "-0"
    CHECK(ms::FormatValue(ms::Format::SignedPercent, -0.2f) == "0%");
    CHECK(ms::FormatValue(ms::Format::Percent, 60.0f) == "60%");
    CHECK(ms::FormatValue(ms::Format::SignedDegrees, 4.0f) == "+4\xC2\xB0");
    CHECK(ms::FormatValue(ms::Format::DegreesOrNever, 0.0f) == "Never");
    CHECK(ms::FormatValue(ms::Format::DegreesOrNever, 35.0f) == "35\xC2\xB0");
    CHECK(ms::FormatValue(ms::Format::DegreesPerSec, 120.0f) == "120\xC2\xB0/s");
    CHECK(ms::FormatValue(ms::Format::Fixed2, 0.92f) == "0.92");
    CHECK(ms::FormatValue(ms::Format::SignedFixed3, -0.01f) == "-0.010");
    CHECK(ms::FormatValue(ms::Format::Fixed3, 0.012f) == "0.012");
    CHECK(ms::FormatValue(ms::Format::Times2, 1.0f) == "1.00\xC3\x97");
    CHECK(ms::FormatValue(ms::Format::Meters1, 1.6f) == "1.6 m");
    CHECK(ms::FormatValue(ms::Format::SignedMeters2, 0.125f) == "+0.13 m");
    CHECK(ms::FormatValue(ms::Format::SignedDecibels, 3.0f) == "+3 dB");
    CHECK(ms::FormatValue(ms::Format::SignedDecibels, 0.0f) == "0 dB");
    CHECK(ms::FormatValue(ms::Format::SignedDecibels, -2.0f) == "-2 dB");
    // The Sound page (research/69 A3): [Audio] spatial's words as plugin/OpenAlSoft reads them, and the row's note.
    CHECK(ms::AudioSpatialChoice("hrtf") == "hrtf");
    CHECK(ms::AudioSpatialChoice("") == "hrtf");             // missing: the host's default
    CHECK(ms::AudioSpatialChoice(" Speakers ") == "soft");
    CHECK(ms::AudioSpatialChoice("pan") == "soft");
    CHECK(ms::AudioSpatialChoice("off") == "game");
    CHECK(ms::AudioSpatialChoice("creative") == "game");
    CHECK(ms::AudioSpatialChoice("sideways") == "hrtf");     // unknown: what the host plays then
    CHECK(ms::AudioNote("hrtf", 3.0f, "hrtf", 3.0f, true) == "In use now");
    CHECK(ms::AudioNote("soft", 3.0f, "hrtf", 3.0f, true) == "Applies when the game next starts");
    CHECK(ms::AudioNote("hrtf", 6.0f, "hrtf", 3.0f, true) == "Applies when the game next starts");  // a new level
    CHECK(ms::AudioNote("game", 6.0f, "game", 0.0f, true) == "In use now");  // the game's own has no level of ours
    CHECK(ms::AudioNote("game", 3.0f, "hrtf", 3.0f, true) == "Applies when the game next starts");
    CHECK(ms::AudioNote("hrtf", 3.0f, "game", 0.0f, false).find("isn't installed") != std::string::npos);
    CHECK(ms::AudioNote("game", 3.0f, "game", 0.0f, false) == "In use now");  // nothing to install for the game's own
    CHECK(ms::Find("audio_gain") != nullptr && ms::Find("audio_gain")->number == ms::kAudioGainDefaultDb);
    CHECK(ms::Find("audio_spatial") != nullptr && std::string_view(ms::Find("audio_spatial")->text) == "hrtf");
    CHECK(ms::FormatValue(ms::Format::Fixed1, std::numeric_limits<float>::infinity()) == "?");

    // The render resolution ladder (MELE-VR.bat's tiers, Halcyon's near-square height).
    CHECK(ms::QualityWidth("performance") == 3072);
    CHECK(ms::QualityWidth("max") == 6144);
    CHECK(ms::QualityWidth("huge") == 0);
    CHECK(std::string(ms::QualityFor(3072)) == "performance");
    CHECK(std::string(ms::QualityFor(4000)) == "balanced");
    CHECK(std::string(ms::QualityFor(100)) == "low");
    CHECK(ms::EyeHeight(3072) == 3188);  // the deploy's Performance target, 3072 x 3188
    CHECK(ms::EyeHeight(4096) == 4250);  // vr_config.h's sfr2ResX/Y defaults
    CHECK(ms::QualityText(3072) == "3072 \xC3\x97 3188");

    // The headset-sized targets (research/32): the PS VR2's recommended 2824 x 2880 exactly, 0.85 and 0.75 of it even.
    CHECK(ms::RoundEven(2400.4f) == 2400 && ms::RoundEven(2401.2f) == 2402 && ms::RoundEven(2118.0f) == 2118);
    CHECK(ms::RoundEven(2119.0f) == 2120 && ms::RoundEven(0.5f) == 2);
    CHECK((ms::HeadsetSize("headset", 2824, 2880) == ms::Size{2824, 2880}));
    CHECK((ms::HeadsetSize("headset85", 2824, 2880) == ms::Size{2400, 2448}));  // 2400.4 x 2448
    CHECK((ms::HeadsetSize("headset75", 2824, 2880) == ms::Size{2118, 2160}));
    CHECK((ms::HeadsetSize("headset", 2017, 2161) == ms::Size{2017, 2161}));    // the runtime's own size kept as it is
    CHECK((ms::HeadsetSize("headset85", 2017, 2161) == ms::Size{1714, 1836}));  // 1714.45 x 1836.85, each even
    CHECK((ms::HeadsetSize("headset85", 0, 0) == ms::Size{}));                  // before VR has started
    CHECK((ms::HeadsetSize("balanced", 2824, 2880) == ms::Size{}));
    // The resolution slider (2026-12-06): 50% to 120% of the eye in steps of 5, each a key; 100% is "headset".
    CHECK(ms::HeadsetChoices().size() == 15 && ms::HeadsetChoices().front().key == "headset");
    CHECK(ms::HeadsetScale("headset") == 1.0f && ms::HeadsetScale("headset85") == 0.85f && ms::HeadsetScale("headset120") == 1.2f);
    CHECK(ms::HeadsetScale("headset50") == 0.5f && ms::HeadsetScale("headset90") == 0.9f);
    CHECK(ms::HeadsetScale("headset45") == 0.0f && ms::HeadsetScale("headset125") == 0.0f && ms::HeadsetScale("headset100") == 0.0f);
    CHECK(ms::HeadsetScale("headsetx5") == 0.0f && ms::HeadsetScale("headset8") == 0.0f && ms::HeadsetScale("balanced") == 0.0f);
    CHECK(ms::HeadsetKey(100.0f) == "headset" && ms::HeadsetKey(85.0f) == "headset85" && ms::HeadsetKey(87.0f) == "headset85");
    CHECK(ms::HeadsetKey(88.0f) == "headset90" && ms::HeadsetKey(10.0f) == "headset50" && ms::HeadsetKey(500.0f) == "headset120");
    CHECK((ms::HeadsetSize("headset120", 2824, 2880) == ms::Size{3388, 3456}));  // supersampled, no 3200 ceiling
    CHECK((ms::HeadsetSize("headset50", 2824, 2880) == ms::Size{1412, 1440}));
    CHECK(ms::HeadsetPercent("headset", 0, 0) == 100.0f && ms::HeadsetPercent("headset65", 0, 0) == 65.0f);
    CHECK(ms::HeadsetPercent("", 2346, 2824) == 85.0f);    // a size no step makes (0.83 of the eye): the nearest step
    CHECK(ms::HeadsetPercent("", 3072, 2824) == 110.0f);   // the ladder's Performance width on a PS VR2
    CHECK(ms::HeadsetPercent("", 3072, 0) == 100.0f);      // before VR has started
    // A new install's first VR start: the setup's Performance stand-in becomes 0.85 of the headset's eye size (FSR scales it
    // up; the owner's own setting, 2026-11-05), once.
    CHECK((ms::FirstStartSize(true, false, {3072, 3188}, 2824, 2880) == ms::Size{2400, 2448}));  // 0.85 of the eye (FSR)
    CHECK((ms::FirstStartSize(true, false, {3072, 3188}, 2064, 2208) == ms::Size{1754, 1876}));  // a Quest 3 over Link
    CHECK((ms::FirstStartSize(true, false, {2400, 2448}, 2824, 2880) == ms::Size{}));            // that size already
    CHECK((ms::FirstStartSize(false, false, {3072, 3188}, 2824, 2880) == ms::Size{}));  // a developer deploy, or a choice
    CHECK((ms::FirstStartSize(true, true, {3072, 3188}, 2824, 2880) == ms::Size{}));    // done once already
    CHECK((ms::FirstStartSize(true, false, {3072, 3188}, 0, 0) == ms::Size{}));         // no recommendation yet
    CHECK((ms::FirstStartSize(true, false, {2824, 2880}, 2824, 2880) == ms::Size{2400, 2448}));  // the full size: 0.85 of it too
    // Selected: a headset chip when the target is exactly its size; a ladder tier by its width; else none.
    CHECK(ms::ResolutionChoice(2824, 2880, 2824, 2880) == "headset");
    CHECK(ms::ResolutionChoice(2400, 2448, 2824, 2880) == "headset85");
    CHECK(ms::ResolutionChoice(2118, 2160, 2824, 2880) == "headset75");
    CHECK(ms::ResolutionChoice(3106, 3168, 2824, 2880) == "headset110");  // any slider step
    CHECK(ms::ResolutionChoice(2824, 2930, 2824, 2880).empty());      // the headset's width, Halcyon's height: neither
    CHECK(ms::ResolutionChoice(2824, 2880, 0, 0).empty());            // not known before VR starts
    CHECK(ms::ResolutionChoice(3072, 3188, 2824, 2880) == "performance");
    CHECK(ms::ResolutionChoice(3072, 3188, 0, 0) == "performance");
    CHECK(ms::ResolutionChoice(4096, 4250, 2824, 2880) == "balanced");
    CHECK(ms::ResolutionChoice(3072, 3072, 3072, 3072) == "headset");  // a headset chip wins a tie with the ladder
    CHECK(ms::ResolutionChoice(3000, 3112, 2824, 2880).empty());
    // The sequels' target at their own shape (the owner, 2026-11-18: "Follows headset like me1"): sides in multiples of 8
    // (ME3's scene targets), 0.85 of the eye at the first VR start.
    rt::Shape const eights{8, 0.0f};
    rt::Shape const wideHud{8, 16.f / 9.f};
    CHECK((rt::DlssOutputSize(wideHud, 2688, 2880) == ms::Size{2688, 1512}));
    // The eyes under DLSS are what DLSS makes (research/78, 2026-12-08: DLAA's 5232 x 2944 had been squeezed into 2688 x 1512).
    CHECK((rt::DlssEyeSize(wideHud, true, {5232, 2944}, {5232, 2944}, 2688, 2880) == ms::Size{5232, 2944}));   // DLAA: the picture
    CHECK((rt::DlssEyeSize(wideHud, true, {}, {3488, 1960}, 2688, 2880) == ms::Size{3488, 1960}));
    CHECK((rt::DlssEyeSize(wideHud, false, {5232, 2944}, {3488, 1960}, 2688, 2880) == ms::Size{5232, 2944}));  // the baseline
    CHECK((rt::DlssEyeSize(wideHud, false, {}, {1792, 1008}, 2688, 2880) == ms::Size{2688, 1512}));            // the headset's
    CHECK((rt::DlssEyeSize(wideHud, true, {}, {}, 2688, 2880) == ms::Size{2688, 1512}));   // no picture yet: the headset's
    // No baseline and a picture wider than the headset's output (ME3's 3072 x 2216, an eye of 2304 x 2352): DLSS takes no
    // input larger than its output, so it makes the picture's own size rather than fall back (research/78-afw 10.2).
    CHECK((rt::DlssEyeSize(eights, false, {}, {3072, 2216}, 2325, 2352) == ms::Size{3072, 2216}));
    CHECK(rt::DlssEyeAtPictureSize(eights, false, {}, {3072, 2216}, 2325, 2352));
    CHECK((rt::DlssEyeSize(eights, false, {}, {1536, 1568}, 2325, 2352) == ms::Size{2320, 2352}));   // smaller: the headset's
    CHECK(!rt::DlssEyeAtPictureSize(eights, false, {}, {1536, 1568}, 2325, 2352));
    CHECK(!rt::DlssEyeAtPictureSize(eights, false, {2304, 2352}, {3072, 2216}, 2325, 2352));          // a baseline decides
    CHECK(!rt::DlssEyeAtPictureSize(eights, true, {}, {3072, 2216}, 2325, 2352));                     // DLAA: always the picture
    CHECK((rt::HeadsetSize(wideHud, "dlss-quality", 2688, 2880) == ms::Size{1792, 1008}));
    CHECK((rt::HeadsetSize(wideHud, "dlss-quality", 1820, 1952) == ms::Size{1208, 672}));
    CHECK((rt::HeadsetSize(eights, "dlss-quality", 1820, 1952) == ms::Size{1208, 1304}));
    CHECK((rt::HeadsetSize(wideHud, "dlss-ultra", 2688, 2880) == ms::Size{1024, 576}));
    CHECK((rt::HeadsetSize(wideHud, "dlss-performance", 2688, 2880) == ms::Size{1344, 752}));
    CHECK((rt::HeadsetSize(eights, "dlss-quality", 2688, 2880) == ms::Size{1792, 1920}));
    CHECK((rt::HeadsetSize(eights, "dlss-dlaa", 2689, 2883) == ms::Size{2688, 2880}));
    ms::Size const me2Base{3840, 2160}, me3Base{3200, 3200};
    CHECK((rt::LimitEyeSize(me2Base, 3200) == ms::Size{3200, 1800}));
    CHECK(rt::LimitEyeSize(me3Base, 3200) == me3Base);
    CHECK((rt::LimitEyeSize({2160, 3840}, 2800) == ms::Size{1568, 2800}));
    CHECK((rt::LimitEyeSize({4096, 4096}, 9999) == ms::Size{4096, 4096}));
    CHECK((rt::LimitEyeSize({20000, 10000}, 0) == ms::Size{16384, 8192}));  // no limit asked: D3D11's largest texture
    CHECK((rt::HeadsetSize(eights, "headset120", 2824, 2880) == ms::Size{3392, 3456}));  // no 3200 ceiling (2026-12-06)
    CHECK((rt::LimitEyeSize({1792, 1008}, 2400) == ms::Size{1792, 1008}));
    CHECK((rt::DlssInputSize(wideHud, "dlss-quality", rt::LimitEyeSize(me2Base, 3200)) == ms::Size{2136, 1200}));
    CHECK(rt::DlssInputSize(wideHud, "dlss-dlaa", me2Base) == me2Base);
    CHECK((rt::DlssInputSize(wideHud, "dlss-quality", me2Base) == ms::Size{2560, 1440}));
    CHECK((rt::DlssInputSize(wideHud, "dlss-performance", me2Base) == ms::Size{1920, 1080}));
    CHECK((rt::DlssInputSize(wideHud, "dlss-balanced", me2Base) == ms::Size{2232, 1248}));   // 58% per axis (research/78)
    CHECK((rt::DlssInputSize(wideHud, "dlss-ultra", me2Base) == ms::Size{1280, 720}));
    CHECK((rt::DlssInputSize(wideHud, "dlss-ultraquality", me2Base) == ms::Size{2952, 1656}));   // 77% per axis (research/78)
    CHECK((rt::DlssInputSize(wideHud, "dlss-ultraquality", {5232, 2944}) == ms::Size{4024, 2264}));   // the owner's target
    CHECK((rt::DlssInputSize(wideHud, "dlss-quality", {2400, 1800}) == ms::Size{1600, 1200}));
    CHECK(rt::DlssInputSize(eights, "dlss-dlaa", me3Base) == me3Base);
    CHECK((rt::DlssInputSize(eights, "dlss-quality", me3Base) == ms::Size{2136, 2136}));
    CHECK((rt::DlssInputSize(eights, "dlss-performance", me3Base) == ms::Size{1600, 1600}));
    CHECK(rt::RoundToMultiple(2400.4f, 8) == 2400 && rt::RoundToMultiple(1754.4f, 8) == 1752 && rt::RoundToMultiple(3.0f, 8) == 8);
    CHECK(rt::RoundToMultiple(2401.2f, 2) == ms::RoundEven(2401.2f));
    CHECK((rt::HeadsetSize(eights, "headset85", 2824, 2880) == ms::Size{2400, 2448}));  // the PS VR2: ME1's size
    CHECK((rt::HeadsetSize(eights, "headset", 2017, 2161) == ms::Size{2016, 2160}));   // "headset" rounded too
    CHECK((rt::HeadsetSize(eights, "headset75", 2824, 2880) == ms::Size{2120, 2160}));
    CHECK((rt::FirstStartSize(eights, false, {3072, 2216}, 2824, 2880) == ms::Size{2400, 2448}));  // ME3's fixed size replaced
    CHECK((rt::FirstStartSize(eights, false, {4096, 2304}, 2064, 2208) == ms::Size{1752, 1880}));  // a Quest 3 over Link
    CHECK((rt::FirstStartSize(eights, true, {3072, 2216}, 2824, 2880) == ms::Size{}));             // done once already
    CHECK((rt::FirstStartSize(eights, false, {2400, 2448}, 2824, 2880) == ms::Size{}));            // that size already
    CHECK((rt::FirstStartSize(eights, false, {3072, 2216}, 0, 0) == ms::Size{}));                  // no recommendation yet
    // ME2 draws no HUD on a near-square frame: at least 16:9, widened at 0.85 of the eye's height (lane AU4, 2026-11-18).
    rt::Shape const wide{8, 16.0f / 9.0f};
    CHECK((rt::HeadsetSize(wide, "headset85", 2824, 2880) == ms::Size{4352, 2448}));  // the PS VR2
    CHECK((rt::HeadsetSize(wide, "headset85", 1912, 1952) == ms::Size{2944, 1656}));  // the fake headset's SteamVR size
    CHECK((rt::HeadsetSize(wide, "headset85", 2064, 2208) == ms::Size{3344, 1880}));  // a Quest 3 over Link
    CHECK((rt::HeadsetSize(wide, "headset85", 4000, 1000) == ms::Size{3400, 848}));   // a wider eye than 16:9: as it is
    CHECK(rt::ResolutionChoice(eights, 2400, 2448, 2824, 2880) == "headset85");
    CHECK(rt::ResolutionChoice(eights, 3072, 2216, 2824, 2880).empty());              // the shipped fixed size: no chip
    CHECK(rt::ResolutionChoice(eights, 1976, 2016, 2824, 2880) == "headset70");
    CHECK(rt::HeadsetSizesText(eights, 2017, 2161) == "100% is your headset's own eye size, 2016 \xC3\x97 2160");
    CHECK(ms::SizeText(2824, 2880) == "2824 \xC3\x97 2880");
    CHECK(ms::HeadsetSizesText(2824, 2880) == "100% is your headset's own eye size, 2824 \xC3\x97 2880");
    CHECK(ms::HeadsetSizesText(0, 2880).find("once VR starts") != std::string::npos);
    // The upscale chip ([Upscale] method, read as core/vr/Upscale reads it).
    CHECK(ms::UpscaleChoice("fsr") == "fsr" && ms::UpscaleChoice(" FSR1 ") == "fsr" && ms::UpscaleChoice("on") == "fsr");
    CHECK(ms::UpscaleChoice("off") == "off" && ms::UpscaleChoice("bilinear") == "off" && ms::UpscaleChoice("") == "off");

    // Gun sights.
    CHECK(ms::SightKind("scope 4", "dot") == "scope");
    CHECK(ms::SightKind(" Holo ", "dot") == "holo");
    CHECK(ms::SightKind("laser", "dot") == "dot");
    CHECK(ms::SightValue("dot", "scope 6") == "dot");
    CHECK(ms::SightValue("scope", "scope 6") == "scope 6");
    CHECK(ms::SightValue("scope", "scope 2.5") == "scope 2.5");
    CHECK(ms::SightValue("scope", "holo") == "scope 4");
    CHECK(ms::SightValue("scope", "scope 99") == "scope 4");
    CHECK(ms::SightValue("scope", "dot", 1.5f) == "scope 1.5" && ms::SightValue("scope", "scope 3", 1.5f) == "scope 3");
    // The sniper rifle's chip (research/21 section 16): the game's own magnification unless the player set one.
    CHECK(ms::SightValue("scope", "dot", 0.0f) == "scope auto" && ms::SightValue("scope", "scope auto", 0.0f) == "scope auto");
    CHECK(ms::SightValue("scope", "Scope Auto", 1.5f) == "scope auto" && ms::SightValue("scope", "scope 5", 0.0f) == "scope 5");
    CHECK(ms::SightKind("scope 1.5", "dot") == "scope");

    // The desktop mirror, the colour sliders, the chips.
    CHECK(ms::MirrorChoice(1) == "every" && ms::MirrorChoice(2) == "smooth" && ms::MirrorChoice(8) == "normal");
    CHECK(ms::MirrorPresentEvery("every") == 1 && ms::MirrorPresentEvery("smooth") == 2 && ms::MirrorPresentEvery("normal") == 8);
    CHECK(ms::ColourPercent(1.08f) == 8.0f && ms::ColourPercent(0.98f) == -2.0f);
    CHECK(std::fabs(ms::ColourFromPercent(12.0f) - 1.12f) < 1e-6f);
    CHECK(ms::HeadsetLabel("SteamVR/OpenXR", "SteamVR/OpenXR : playstation_vr2") == "PlayStation VR2 \xC2\xB7 SteamVR");
    CHECK(ms::HeadsetLabel("Oculus", "Meta Quest 3") == "Meta Quest 3 \xC2\xB7 Link");
    CHECK(ms::HeadsetLabel("SteamVR/OpenXR", "SteamVR/OpenXR : some_new_thing") == "Some New Thing \xC2\xB7 SteamVR");
    CHECK(ms::HeadsetLabel("", "") .empty());
    CHECK(ms::ControllersLabel("Sense Controller (SteamVR/OpenXR : playstation_vr2)") == "Sense Controller");
    CHECK(ms::ControllersLabel("Touch Plus Controller") == "Touch Plus Controller");

    // The Game UI nudges and the original stereo's eye distance (2026-11-04).
    CHECK(ms::FormatValue(ms::Format::Signed0, 40.0f) == "+40" && ms::FormatValue(ms::Format::Signed0, -120.0f) == "-120");
    CHECK(ms::FormatValue(ms::Format::Signed0, -0.4f) == "0");
    CHECK(ms::FormatValue(ms::Format::Centimeters1, 6.8f) == "6.8 cm");

    // The controller guide: what each control does with the shipped settings, and with the settings that change it.
    {
        auto text = [](ms::GuideInput const& in, std::string const& key) {
            for (auto const& [k, t] : ms::GuideTexts(in)) {
                if (k == key) {
                    return t;
                }
            }
            return std::string("(missing)");
        };
        ms::GuideInput const shipped;
        for (char const* id : {"lt", "lgrip", "lstick", "x", "y", "menu", "rt", "rgrip", "rstick", "a", "b"}) {
            std::string const label = text(shipped, std::string("guide_") + id);
            CHECK(!label.empty() && label != "(missing)" && label.size() <= 22);  // fits the drawing's label in two lines
            CHECK(text(shipped, std::string("guide_") + id + "_how").size() > 10);
        }
        for (auto const& [k, t] : ms::GuideTexts(shipped)) {
            CHECK(ms::Find(k) != nullptr && ms::Find(k)->type == ms::Type::Text);  // the page binds every one
        }
        CHECK(text(shipped, "guide_lt") == "Weapon wheel" && text(shipped, "guide_rt") == "Fire");
        CHECK(text(shipped, "guide_rstick") == "Turn, squad powers");  // the squad's power wheel at the right hand (2026-12-01)
        CHECK(text(shipped, "guide_rstick_how").find("recenter") != std::string::npos);
        CHECK(text(shipped, "guide_rgrip") == "Draw and holster");
        CHECK(text(shipped, "guide_x") == "Power wheel" && text(shipped, "guide_y") == "Medi-gel" && text(shipped, "guide_b") == "Back (menus)");
        // The powers (research/55, 2026-11-06): the wheel at the left hand, the lock and the push, the self-cast gestures.
        CHECK(text(shipped, "guide_pick").find("Hold X") != std::string::npos);
        CHECK(text(shipped, "guide_cast").find("Push your open hand") != std::string::npos);
        CHECK(text(shipped, "guide_self").find("chest") != std::string::npos && text(shipped, "guide_self").find("Unity") != std::string::npos);
        ms::GuideInput noHandWheel = shipped;
        noHandWheel.handWheel = false;
        CHECK(text(noHandWheel, "guide_x") == "Nothing");
        noHandWheel.grenadeButton = true;  // a player's explicit fallback with the hand wheel off
        CHECK(text(noHandWheel, "guide_x") == "Grenade");
        CHECK(text(noHandWheel, "guide_cast").find("right stick click") != std::string::npos);
        noHandWheel.handWheel = true;
        CHECK(text(noHandWheel, "guide_x") == "Power wheel");  // even with the old grenade default
        ms::GuideInput noGestures = shipped;
        noGestures.selfGestures = false;
        CHECK(text(noGestures, "guide_self").rfind("Pushed", 0) == 0);
        CHECK(text(shipped, "guide_melee").find("right fist") != std::string::npos);  // [Throwables] meleeFist (2026-11-05)
        ms::GuideInput withB = shipped;
        withB.meleeButton = true;
        CHECK(text(withB, "guide_b") == "Melee");
        CHECK(text(shipped, "guide_lgrip_how").find("vent") != std::string::npos);
        CHECK(text(shipped, "guide_grenade").rfind("Either hand", 0) == 0);  // [Throwables] hands = both
        CHECK(text(shipped, "guide_lstick_how").find("where you look") != std::string::npos);
        ms::GuideInput seated = shipped;
        seated.seated = true;
        CHECK(text(seated, "guide_lstick_how").find("Click to crouch or stand") != std::string::npos);
        CHECK(text(seated, "guide_lstick_how").find("lowering your head never crouches") != std::string::npos);
        CHECK(text(seated, "guide_lstick_how").find("or just crouch for real") == std::string::npos);
        // The power wheel moved to Y ([Holsters] powerWheel): Y is the powers, the stick click only recenters...
        ms::GuideInput y = shipped;
        y.powerWheel = " Y ";
        CHECK(text(y, "guide_y") == "Powers" && text(y, "guide_rstick") == "Turn");
        CHECK(text(y, "guide_rstick_how").find("recenter") != std::string::npos);
        // ...but only while the right grip holds the gun: without the holsters the grip is the game's RB again.
        ms::GuideInput noHolsters = y;
        noHolsters.holsters = false;
        CHECK(text(noHolsters, "guide_rgrip") == "Powers" && text(noHolsters, "guide_y") == "Medi-gel");
        ms::GuideInput noHold = shipped;
        noHold.gripHolds = false;
        CHECK(text(noHold, "guide_rgrip") == "Draw, powers" && text(noHold, "guide_rstick") == "Turn");
        ms::GuideInput x = shipped;
        x.powerWheel = "x";
        x.handWheel = false;  // with the hand's power wheel on, X is that wheel
        CHECK(text(x, "guide_x") == "Powers");
        ms::GuideInput b = shipped;
        b.powerWheel = "b";
        CHECK(text(b, "guide_b") == "Powers");
        // The left trigger's choices; the wheel without the squad is the game's own (hold, tap); on the sequels it is the
        // game's own button always (2026-11-18: our drawn squad menu is gone).
        ms::GuideInput lt = shipped;
        lt.leftTrigger = "lt";
        CHECK(text(lt, "guide_lt") == "Aim");
        ms::GuideInput none = shipped;
        none.leftTrigger = "none";
        CHECK(text(none, "guide_lt") == "Nothing");
        ms::GuideInput noSquad = shipped;
        noSquad.squad = false;
        CHECK(text(noSquad, "guide_lt") == "Weapon wheel" && text(noSquad, "guide_lt_how").find("tap") != std::string::npos);
        CHECK(text(shipped, "guide_lt") == "Weapon wheel" && text(shipped, "guide_lt_how").find("Point at a squadmate") != std::string::npos);
        ms::GuideInput sequelLt = shipped;
        sequelLt.le2 = true;
        CHECK(text(sequelLt, "guide_lt") == "Weapon wheel" && text(sequelLt, "guide_lt_how").rfind("Hold", 0) == 0);
        CHECK(text(sequelLt, "guide_lt_how").find("Point") == std::string::npos);  // no pointing on the sequels
        // The sequels' double A (research/81 section 9.5, the owner's yes 2026-11-27): named on ME2 and ME3 while it acts, never on ME1.
        CHECK(text(shipped, "guide_a") == "Use, hold: sprint" && text(shipped, "guide_a_how").find("Double-tap") == std::string::npos);
        ms::GuideInput doubleTap = sequelLt;
        doubleTap.doubleTapA = true;
        CHECK(text(doubleTap, "guide_a") == "Use, hold: sprint");
        CHECK(text(doubleTap, "guide_a_how").find("Double-tap A at a low wall or ledge: vault or climb up.") != std::string::npos);
        CHECK(text(sequelLt, "guide_a_how").find("Double-tap") == std::string::npos);  // [Traversal] commit = 0 or enabled = 0
        ms::GuideInput me1DoubleTap = shipped;
        me1DoubleTap.doubleTapA = true;  // ME1 has no double A
        CHECK(text(me1DoubleTap, "guide_a_how") == text(shipped, "guide_a_how"));
        // X and B kept from the game, no vent, grenades in the left hand, walking toward the hand, snap turns.
        ms::GuideInput kept = shipped;
        kept.grenadeButton = false;
        kept.meleeButton = false;
        kept.vent = false;
        kept.grenadeHands = "left";
        kept.walk = "hand";
        kept.turn = "snap";
        kept.handWheel = false;  // X free of the hand's power wheel
        CHECK(text(kept, "guide_x") == "Nothing" && text(kept, "guide_b") == "Back (menus)");
        // The sequels' B tap left a level where its script allowed it: the guide points at the top bar's Leave (research/28).
        CHECK(text(kept, "guide_b_how").find("Leave") == std::string::npos);
        ms::GuideInput sequel = kept;
        sequel.le2 = true;
        CHECK(text(sequel, "guide_b") == "Back (menus)" && text(sequel, "guide_b_how").find("Leave at the top") != std::string::npos);
        CHECK(text(kept, "guide_lgrip") == "Two-handed grip" && text(kept, "guide_lgrip_how").find("vent") == std::string::npos);
        CHECK(text(kept, "guide_lgrip_how").find("grenade") != std::string::npos);
        CHECK(text(kept, "guide_grenade").rfind("Left hand", 0) == 0);
        CHECK(text(kept, "guide_lstick_how").find("left hand points") != std::string::npos);
        CHECK(text(kept, "guide_rstick_how").find("steps") != std::string::npos);
        ms::GuideInput both = shipped;
        both.grenadeHands = "both";
        CHECK(text(both, "guide_grenade").rfind("Either hand", 0) == 0);
        ms::GuideInput off = shipped;
        off.grenades = false;
        off.melee = false;
        CHECK(text(off, "guide_grenade").rfind("Off", 0) == 0 && text(off, "guide_melee").rfind("Off", 0) == 0);
        CHECK(text(off, "guide_lgrip_how").find("grenade") == std::string::npos);
    }

    // A section as GetPrivateProfileSection gives it: lower-cased keys, trimmed values, comments skipped.
    auto const section = ms::ParseSection("; a comment\nphysicalCrouch = 1\n  HandPitch=-4.5 \nbroken line\n");
    CHECK(section.size() == 2 && section.at("physicalcrouch") == "1" && section.at("handpitch") == "-4.5");

    // The queue of edits: the latest value wins, a slider's waits until it rests, a re-read sees it meanwhile.
    ms::PendingWrites pending;
    pending.Put("Hands", "handPitch", "1.0", 1300);
    pending.Put("Hands", "handPitch", "2.0", 1600);  // the slider moved again: one edit, later
    pending.Put("Hands", "physicalCrouch", "0", 1000);
    CHECK(pending.Size() == 2);
    CHECK(pending.Overlay("Hands", "handPitch") == std::optional<std::string>("2.0"));
    CHECK(!pending.Overlay("Hands", "handYaw"));
    std::vector<ms::PendingWrites::Edit> due = pending.TakeDue(1100);
    CHECK(due.size() == 1 && due[0].key == "physicalCrouch");
    CHECK(pending.TakeDue(1500).empty());
    due = pending.TakeDue(0, true);  // the menu closed: everything
    CHECK(due.size() == 1 && due[0].value == "2.0" && pending.Empty());

    // Written key by key into a real file: the rest of it (other keys, comments, other sections) stays as it was.
    std::filesystem::path const temp = mevr::tests::TempRoot();
    std::filesystem::path const file = std::filesystem::path(temp) / L"mevr-menu-settings-test.ini";
    std::ofstream(file) << "; ME VR Attempt settings\n[Hands]\n; how the hands sit\nhandPitch = 0\nphysicalCrouch = 1\n\n[Sights]\npistol = dot\n";
    pending.Put("Hands", "physicalCrouch", "0", 0);
    pending.Put("Sights", "sniperRifle", ms::SightValue("scope", "scope 6"), 0);
    for (ms::PendingWrites::Edit const& e : pending.TakeDue(0)) {
        std::wstring const section16(e.section.begin(), e.section.end());
        std::wstring const key16(e.key.begin(), e.key.end());
        std::wstring const value16(e.value.begin(), e.value.end());
        CHECK(WritePrivateProfileStringW(section16.c_str(), key16.c_str(), value16.c_str(), file.c_str()) != 0);
    }
    std::string text;
    {
        std::ifstream in(file);
        for (std::string line; std::getline(in, line);) {
            text += line + "\n";
        }
    }
    CHECK(text.find("; ME VR Attempt settings") != std::string::npos);
    CHECK(text.find("; how the hands sit") != std::string::npos);
    CHECK(text.find("handPitch = 0") != std::string::npos);
    CHECK(text.find("pistol = dot") != std::string::npos);
    CHECK(text.find("physicalCrouch") == text.rfind("physicalCrouch"));  // replaced in place, not added again
    wchar_t value[64]{};
    GetPrivateProfileStringW(L"Hands", L"physicalCrouch", L"", value, 64, file.c_str());
    CHECK(std::wstring(value) == L"0");
    GetPrivateProfileStringW(L"Sights", L"sniperRifle", L"", value, 64, file.c_str());
    CHECK(std::wstring(value) == L"scope 6");
    std::filesystem::remove(file);
}

// Life-size stereo (core/vr/MetricStereo, research/30): off-centre projections from the runtime's FOVs, the eyes'
// offsets in game units, and how a pair reads in the headset: the metric pair exactly, Halcyon's Stereo 2 as measured.
void TestMetricStereo() {
    namespace mst = mevr::vr::metric_stereo;
    auto approx = [](double a, double b, double tol) { return std::fabs(a - b) <= tol; };
    // The PS VR2's left eye as SteamVR reports it (log 2026-10-23); the right eye mirrors it.
    mst::Fov const left{-1.0734f, 0.7583f, 0.9257f, -0.9257f};
    mst::Fov const right{-0.7583f, 1.0734f, 0.9257f, -0.9257f};

    // Off-centre terms: the frustum's edges land on NDC +-1, straight ahead on p8 (0 for a symmetric frustum).
    mst::Tangents const t = mst::TangentsOf(left);
    mst::OffCentre const p = mst::Projection(t);
    float x = 0.0f, y = 0.0f;
    mst::Project(p, {t.left * 2.0f, t.up * 2.0f, 2.0f}, &x, &y);
    CHECK(approx(x, -1.0, 1e-5) && approx(y, 1.0, 1e-5));
    mst::Project(p, {t.right * 7.0f, t.down * 7.0f, 7.0f}, &x, &y);
    CHECK(approx(x, 1.0, 1e-5) && approx(y, -1.0, 1e-5));
    mst::Project(p, {0.0f, 0.0f, 3.0f}, &x, &y);
    CHECK(approx(x, p.p8, 1e-6) && approx(p.p8, 0.3208, 1e-3) && approx(y, 0.0, 1e-6));   // the left eye looks right of centre
    mst::OffCentre const sym = mst::Projection(mst::TangentsOf(mst::Fov{-0.9f, 0.9f, 0.8f, -0.8f}));
    CHECK(approx(sym.p8, 0.0, 1e-6) && approx(sym.p9, 0.0, 1e-6) && approx(sym.p0, 1.0 / std::tan(0.9), 1e-5));
    // The same NDC is a different direction in each eye's own frustum: 24 degrees apart either way at the centre,
    // which is why screen-space UI in the eye images keeps the symmetric window.
    mst::OffCentre const pr = mst::Projection(mst::TangentsOf(right));
    double const centreL = std::atan(-p.p8 / p.p0) * 57.29578, centreR = std::atan(-pr.p8 / pr.p0) * 57.29578;
    CHECK(approx(centreL, -24.1, 0.2) && approx(centreR, 24.1, 0.2));

    // Halcyon's symmetric window holds both eyes' frusta, and the per-eye frusta are never wider than it.
    mst::Fov const window = mst::UnionWindow(left, right, 1.0f, 1.0f);
    CHECK(approx(window.right, 1.0734, 1e-6) && approx(window.left, -1.0734, 1e-6) && approx(window.up, 0.9257, 1e-6));
    for (float fill : {0.8f, 1.0f, 1.2f}) {
        mst::Fov const w = mst::UnionWindow(left, right, fill, fill);
        for (mst::Fov const& eye : {left, right}) {
            mst::Fov const f = mst::Filled(eye, fill, fill);
            CHECK(f.left >= w.left - 1e-6f && f.right <= w.right + 1e-6f && f.up <= w.up + 1e-6f && f.down >= w.down - 1e-6f);
        }
    }
    CHECK(mst::Filled(left, 2.0f, 2.0f).left == -mst::kMaxAngle);

    // The eyes' offsets: the runtime's eye distance in game units, along the camera's axes.
    mst::EyeInputs in;
    in.orientation[0] = in.orientation[1] = {0.0579f, -0.2229f, -0.0184f, 0.9730f};
    in.position[0] = {-0.1689f, -0.3938f, -0.8865f};
    in.position[1] = {-0.1122f, -0.3977f, -0.8593f};
    in.unitsPerMeter = 100.0f;
    in.viewOrientation = in.orientation[0];
    in.viewFollowsHead = false;   // head-relative: +-half the eye distance along the head's right
    mst::EyeOffsets o = mst::BodyOffsets(in);
    CHECK(approx(o.ipdM, 0.0630, 0.0005) && approx(o.ipdUU, 6.30, 0.05) && approx(o.cantDeg, 0.0, 0.01));
    CHECK(approx(o.body[0].x, -3.15, 0.03) && approx(o.body[1].x, 3.15, 0.03) && approx(o.body[1].y, 0.0, 0.03) &&
          approx(o.body[1].z, 0.0, 0.03));
    in.viewFollowsHead = true;    // app-space deltas: the head turned ~26 degrees, so the eyes sit fore and aft too
    o = mst::BodyOffsets(in);
    CHECK(approx(std::sqrt(o.body[1].x * o.body[1].x + o.body[1].y * o.body[1].y + o.body[1].z * o.body[1].z), 3.15, 0.03));
    CHECK(approx(o.body[1].x, 2.835, 0.02) && approx(o.body[1].z, -1.36, 0.02) && approx(o.body[0].x, -o.body[1].x, 1e-4));
    in.depth = 1.5f;
    CHECK(approx(mst::BodyOffsets(in).ipdUU, 9.45, 0.08));

    // How a point straight ahead reads. The metric pair: exactly where it is.
    double const ipd = 0.0621;   // the user's PS VR2 in the sights job's snapshot (research/21 section 12)
    mst::RenderedPair const metric = mst::MetricPair(static_cast<float>(ipd));
    for (double d : {0.2, 0.3, 1.0, 10.0}) {
        CHECK(approx(mst::PerceivedDepth(metric, d, ipd), d, d * 1e-4));
        CHECK(approx(mst::DisparityErrorArcmin(metric, d, ipd), 0.0, 0.01));
    }
    // Halcyon's, with the user's profile (sfr2HalfEyeUU 3.4 at 100 units per metre, convergence 0.012 over a
    // 61.5-degree half window, swap on): the shift is divergent. 0.2 / 0.3 / 0.5 m read as 0.21 / 0.34 / 0.68 m, 1 m
    // as 2.6 m, and anything past 1.5 m needs the eyes to diverge (2.5 degrees for the far scenery).
    mst::RenderedPair const user = mst::HalcyonPair(3.4f, 100.0f, 0.012f, 1.0734f, true, 0.0f);
    CHECK(approx(mst::PerceivedDepth(user, 0.2, ipd), 0.210, 0.005));
    CHECK(approx(mst::PerceivedDepth(user, 0.3, ipd), 0.340, 0.005));
    CHECK(approx(mst::PerceivedDepth(user, 0.5, ipd), 0.677, 0.005));
    CHECK(approx(mst::PerceivedDepth(user, 1.0, ipd), 2.61, 0.03));
    CHECK(mst::PerceivedDepth(user, 10.0, ipd) < 0.0);   // beyond infinity
    CHECK(approx(mst::DisparityErrorArcmin(user, 1e6, ipd), -151.9, 0.5));
    // Swap off: the same shift converges instead; the far scenery reads 1.4 m away.
    mst::RenderedPair const unswapped = mst::HalcyonPair(3.4f, 100.0f, 0.012f, 1.0734f, false, 0.0f);
    CHECK(approx(mst::PerceivedDepth(unswapped, 1e6, ipd), 1.405, 0.01));
    CHECK(approx(mst::PerceivedDepth(unswapped, 0.3, ipd), 0.229, 0.005));
    // Without the shift, the separation alone (6.8 uu against 6.2 cm): 9% near; with the head turned 45 degrees from
    // the body, upstream's eyes stay on the body's right axis and the world reads 29% further.
    mst::RenderedPair const noShift = mst::HalcyonPair(3.4f, 100.0f, 0.0f, 1.0734f, true, 0.0f);
    CHECK(approx(mst::PerceivedDepth(noShift, 1.0, ipd), 0.913, 0.005));
    mst::RenderedPair const turned = mst::HalcyonPair(3.4f, 100.0f, 0.0f, 1.0734f, true, 0.7854f);
    CHECK(approx(mst::PerceivedDepth(turned, 1.0, ipd), 1.291, 0.01));

    std::printf("metric stereo: a point straight ahead (m) reads at - metric / Halcyon (user: swap on) / Halcyon (swap off)"
                " / Halcyon, head 45 deg, no shift\n");
    for (double d : {0.2, 0.3, 0.5, 1.0, 2.0, 10.0}) {
        std::printf("  %5.1f  %7.3f  %8.3f  %7.3f  %7.3f   (disparity error %+.1f arcmin)\n", d,
            mst::PerceivedDepth(metric, d, ipd), mst::PerceivedDepth(user, d, ipd), mst::PerceivedDepth(unswapped, d, ipd),
            mst::PerceivedDepth(turned, d, ipd), mst::DisparityErrorArcmin(user, d, ipd));
    }
}

// Comfort (research/31): the snap's state machine, the smooth turn, yaw units, the camera guessed through a turn (and
// body follow across a snap), the vignette's fade and picture, walking toward the left hand, the pad flag, the menu.
// The Mako cockpit's hazard lights (core/vr/CockpitHazard, research/47 "Hazard lights").
// The Mako's gunner (core/vr/MakoGunner, research/47 "The gunner").
void TestMakoGunner() {
    namespace mg = mevr::vr::mako_gunner;
    mg::Settings s;  // handback 3 s, dead zone 0.25
    // Who aims: the gunner until a manual input, the manual one at once, the gunner again handbackS after the last.
    mg::ControlState state;
    mg::Hands idle;
    CHECK(mg::Step(state, idle, 0.0, s) == mg::Control::Hand);
    idle.hasTarget = true;
    CHECK(mg::Step(state, idle, 0.0, s) == mg::Control::Gunner);
    mg::Hands thumb;
    thumb.stickHeld = true;
    thumb.thumbX = 0.6f;
    thumb.hasTarget = true;
    CHECK(mg::Step(state, thumb, 1.0, s) == mg::Control::Stick);
    mg::Hands holding;
    holding.stickHeld = true;  // the stick held, the thumb at rest
    holding.hasTarget = true;
    CHECK(mg::Step(state, holding, 3.5, s) == mg::Control::Stick);   // 2.5 s after: still the player's
    CHECK(mg::Step(state, holding, 4.01, s) == mg::Control::Gunner);  // 3 s after: the gunner's
    mg::Hands tiny = thumb;
    tiny.thumbX = 0.1f;  // inside the dead zone: no takeover
    CHECK(mg::Step(state, tiny, 5.0, s) == mg::Control::Gunner);
    mg::ControlState scoped;
    holding.scopeAiming = true;
    CHECK(mg::Step(scoped, holding, 5.0, s) == mg::Control::Stick);
    CHECK(mg::Step(scoped, holding, 12.0, s) == mg::Control::Stick);
    holding.scopeAiming = false;
    CHECK(mg::Step(scoped, holding, 12.1, s) == mg::Control::Stick);
    CHECK(mg::Step(scoped, holding, 15.1, s) == mg::Control::Gunner);
    mg::Hands noTarget = holding;
    noTarget.hasTarget = false;
    CHECK(mg::Step(scoped, noTarget, 15.2, s) == mg::Control::Stick);
    CHECK(mg::Step(scoped, noTarget, 60.0, s) == mg::Control::Stick);
    // The free hand aims only with intent and pointing out the front.
    mg::Hands hand;
    hand.handFree = true;
    hand.handIntent = true;
    hand.handPointsOut = true;
    hand.hasTarget = true;
    CHECK(mg::HandAims(hand) && mg::Step(state, hand, 6.0, s) == mg::Control::Hand);
    mg::Hands lap = hand;
    lap.handPointsOut = false;  // resting in the lap, the finger on the trigger: not aiming
    CHECK(!mg::HandAims(lap));
    mg::Hands relaxed = hand;
    relaxed.handIntent = false;  // pointing out, the finger off the trigger: not aiming
    CHECK(!mg::HandAims(relaxed));
    relaxed.scopeAiming = true;
    CHECK(mg::Step(scoped, relaxed, 16.0, s) == mg::Control::Hand);
    CHECK(mg::Step(scoped, relaxed, 20.0, s) == mg::Control::Hand);
    relaxed.busy = true;
    CHECK(mg::Step(scoped, relaxed, 20.1, s) == mg::Control::Hand);
    CHECK(mg::Step(state, lap, 8.0, s) == mg::Control::Hand);      // within the handback
    CHECK(mg::Step(state, lap, 9.01, s) == mg::Control::Gunner);
    // The thumbstick wins over the hand when both aim; the setting off keeps the old rules (stick while held, else the hand).
    mg::Hands both = hand;
    both.stickHeld = true;
    both.thumbY = -0.9f;
    CHECK(mg::Step(state, both, 10.0, s) == mg::Control::Stick);
    mg::Settings off = s;
    off.on = false;
    mg::ControlState old;
    CHECK(mg::Step(old, idle, 0.0, off) == mg::Control::Hand && mg::Step(old, holding, 0.1, off) == mg::Control::Stick);

    // The target: the nearest valid one; the current one kept unless another is under 0.7 of its distance; -1 without one.
    std::vector<mg::Candidate> candidates(4);
    candidates[0] = {0, 50.0, true, true, 0.4};
    candidates[1] = {1, 40.0, true, true, 0.4};
    candidates[2] = {2, 10.0, false, true, 0.4};   // hidden
    candidates[3] = {3, 20.0, true, false, 0.4};   // out of the turret's reach
    CHECK(mg::Choose(candidates, -1, s) == 1);
    CHECK(mg::Choose(candidates, 0, s) == 0);      // 40 isn't under 0.7 x 50
    candidates[1].distanceM = 30.0;
    CHECK(mg::Choose(candidates, 0, s) == 1);      // 30 is
    std::vector<mg::Candidate> distant{{0, 150.0, true, true, 0.4}};
    CHECK(mg::Choose(distant, -1, s) == -1);           // beyond the range
    CHECK(mg::Choose(std::span<mg::Candidate const>{}, 3, s) == -1);
    CHECK(mg::IsBig({0, 10.0, true, true, 2.0}, s) && !mg::IsBig({0, 10.0, true, true, 0.4}, s));
    // The cannon (the "rocket launcher", the user): heavy targets, and crowds (3 or more hostiles within 6 m).
    std::vector<mg::Candidate> group(4);
    for (int i = 0; i < 4; ++i) {
        group[static_cast<std::size_t>(i)] = {i, 30.0, true, true, 0.4};
    }
    std::vector<double> const where{0.0, 0.0, 0.0, 3.0, 0.0, 0.0, 0.0, 4.0, 0.0, 40.0, 0.0, 0.0};  // three together, one 40 m off
    mg::CountNeighbours(group, where, s.crowdRadiusM);
    CHECK(group[0].neighbours == 2 && group[1].neighbours == 2 && group[2].neighbours == 2 && group[3].neighbours == 0);
    CHECK(mg::IsCrowd(group[0], s) && mg::UseCannon(group[0], s));
    CHECK(!mg::IsCrowd(group[3], s) && !mg::UseCannon(group[3], s));
    CHECK(mg::UseCannon({0, 30.0, true, true, 2.0}, s));      // heavy, alone
    std::vector<mg::Candidate> pair(2);
    pair[0] = {0, 30.0, true, true, 0.4};
    pair[1] = {1, 31.0, true, true, 0.4};
    std::vector<double> const two{0.0, 0.0, 0.0, 2.0, 0.0, 0.0};
    mg::CountNeighbours(pair, two, s.crowdRadiusM);
    CHECK(pair[0].neighbours == 1 && !mg::UseCannon(pair[0], s));  // two together isn't a crowd
    mg::Settings noCannon2 = s;
    noCannon2.cannon = false;
    CHECK(!mg::UseCannon(group[0], noCannon2) && !mg::UseCannon({0, 30.0, true, true, 2.0}, noCannon2));

    // Firing: nothing while settling, bursts and pauses, the cannon at a big target every cannonEveryS, nothing without a target.
    mg::FireState fire;
    CHECK(!mg::Fire(fire, 0.0, 7, true, s).mg);              // just taken
    mg::Orders o = mg::Fire(fire, 0.4, 7, true, s);           // settled
    CHECK(o.mg && o.cannon);
    CHECK(mg::Fire(fire, 1.0, 7, true, s).mg);
    CHECK(!mg::Fire(fire, 1.0, 7, true, s).cannon);           // the cannon's cadence
    CHECK(!mg::Fire(fire, 1.65, 7, true, s).mg);              // the burst ended (0.4 + 1.2)
    CHECK(!mg::Fire(fire, 2.0, 7, true, s).mg);               // the pause
    CHECK(mg::Fire(fire, 2.2, 7, true, s).mg);                // the next burst
    CHECK(mg::Fire(fire, 3.45, 7, true, s).cannon);           // 3 s after the first cannon shot
    CHECK(!mg::Fire(fire, 3.5, -1, true, s).mg);              // no target: the trigger let go
    mg::FireState small2;
    mg::Fire(small2, 0.0, 1, false, s);
    CHECK(!mg::Fire(small2, 0.5, 1, false, s).cannon);        // a tiny target: no cannon
    mg::Settings noCannon = s;
    noCannon.cannon = false;
    mg::FireState big2;
    mg::Fire(big2, 0.0, 1, true, noCannon);
    CHECK(!mg::Fire(big2, 0.5, 1, true, noCannon).cannon);
    // A new target restarts the settle.
    CHECK(!mg::Fire(fire, 4.0, 8, false, s).mg && mg::Fire(fire, 4.4, 8, false, s).mg);
    CHECK(mg::Describe(s).find("120 m") != std::string::npos && mg::Describe(off).find("no gunner") != std::string::npos);
}

void TestCockpitHazard() {
    namespace hz = mevr::vr::cockpit_hazard;
    hz::Settings s;  // under 30%, clear over 40%
    // The alarm starts under `below`, holds until over `clearAbove` (no flicker at the edge), needs a vehicle and the setting.
    CHECK(!hz::Alarm(false, 0.50f, true, s));
    CHECK(!hz::Alarm(false, 0.30f, true, s));
    CHECK(hz::Alarm(false, 0.29f, true, s));
    CHECK(hz::Alarm(true, 0.35f, true, s));   // between: stays on
    CHECK(!hz::Alarm(false, 0.35f, true, s));  // between: stays off
    CHECK(!hz::Alarm(true, 0.40f, true, s));   // repaired past it
    CHECK(!hz::Alarm(true, 0.10f, false, s));  // no vehicle
    CHECK(hz::Alarm(true, std::nullopt, true, s) && !hz::Alarm(false, std::nullopt, true, s));  // a missed read keeps what was
    hz::Settings off = s;
    off.on = false;
    CHECK(!hz::Alarm(true, 0.05f, true, off));
    // The beacon: a full flash at once and at every period, dark half way, always within 0..1.
    CHECK(NearD(hz::Flash(0.0, 1.0f), 1.0, 1e-6) && NearD(hz::Flash(2.0, 1.0f), 1.0, 1e-5));
    CHECK(NearD(hz::Flash(0.5, 1.0f), 0.0, 1e-6));
    CHECK(hz::Flash(0.25, 1.0f) > 0.0f && hz::Flash(0.25, 1.0f) < 0.5f);  // a sharp peak: a quarter period in it's below half
    bool inRange = true;
    for (int i = 0; i < 200; ++i) {
        float const f = hz::Flash(i * 0.037, 1.1f);
        inRange = inRange && f >= 0.0f && f <= 1.0f;
    }
    CHECK(inRange);
    CHECK(hz::Flash(-3.0, 1.0f) == hz::Flash(0.0, 1.0f));  // no negative time
    // The levels: the lamps from dim to bright, the wash from dark to a little over the cabin's own brightness.
    hz::Levels const dark = hz::LevelsAt(0.0f);
    hz::Levels const bright = hz::LevelsAt(1.0f);
    CHECK(NearD(dark.lamp, hz::kLampLow, 1e-6) && NearD(bright.lamp, hz::kLampHigh, 1e-6));
    CHECK(NearD(dark.wash, hz::kWashLow, 1e-6) && NearD(bright.wash, hz::kWashHigh, 1e-6));
    CHECK(NearD(hz::LevelsAt(5.0f).lamp, hz::kLampHigh, 1e-6));  // clamped
    // Sanitized: clearAbove at least 2% over below, the period 0.2..5 s.
    hz::Settings odd;
    odd.below = 0.5f;
    odd.clearAbove = 0.3f;
    odd.periodS = 0.01f;
    hz::Settings const fixed = hz::Sanitized(odd);
    CHECK(NearD(fixed.clearAbove, 0.52, 1e-6) && NearD(fixed.periodS, 0.2, 1e-6));
    CHECK(hz::Describe(s).find("30%") != std::string::npos && hz::Describe(off).find("off") != std::string::npos);
}

void TestComfort() {
    namespace cf = mevr::vr::comfort;
    namespace ms = mevr::vr::menu_settings;
    cf::Settings settings;  // the defaults: smooth 120 deg/s, snap 45 deg past 0.7, re-arm inside 0.3, 0.25 s apart

    // ---- Snap: one turn per flick, re-armed near the centre, a cooldown between ----
    {
        cf::SnapTurn snap;
        double t = 0.0;
        // Taking over with the stick already pushed: nothing until it has been let go.
        CHECK(cf::StepSnap(snap, 1.0f, t, settings) == 0.0f);
        CHECK(cf::StepSnap(snap, 0.9f, t += 0.011, settings) == 0.0f);
        CHECK(cf::StepSnap(snap, 0.1f, t += 0.011, settings) == 0.0f);  // centred: armed
        CHECK(cf::StepSnap(snap, 0.5f, t += 0.011, settings) == 0.0f);  // not far enough
        CHECK(cf::StepSnap(snap, 0.75f, t += 0.011, settings) == 45.0f);  // a flick right
        for (int i = 0; i < 60; ++i) {
            CHECK(cf::StepSnap(snap, 1.0f, t += 0.011, settings) == 0.0f);  // held: once only
        }
        CHECK(cf::StepSnap(snap, 0.4f, t += 0.011, settings) == 0.0f);  // not back near the centre yet
        CHECK(cf::StepSnap(snap, 0.2f, t += 0.011, settings) == 0.0f);  // re-armed
        CHECK(cf::StepSnap(snap, -0.9f, t += 0.011, settings) == -45.0f);  // a flick left
        // Flicked again at once: re-armed but cooling down, then it goes.
        double const after = t;
        CHECK(cf::StepSnap(snap, 0.0f, t += 0.011, settings) == 0.0f);
        CHECK(cf::StepSnap(snap, -1.0f, t += 0.011, settings) == 0.0f);  // 22 ms after: too soon
        float turned = 0.0f;
        while (t - after < 0.3 && turned == 0.0f) {
            turned = cf::StepSnap(snap, -1.0f, t += 0.011, settings);
        }
        CHECK(turned == -45.0f && t - after >= settings.snapCooldown - 1e-9);
        // The angle follows the setting; Reset disarms.
        cf::Settings sixty = settings;
        sixty.snapDegrees = 60.0f;
        snap.Reset();
        CHECK(cf::StepSnap(snap, 0.0f, t += 1.0, sixty) == 0.0f);
        CHECK(cf::StepSnap(snap, 1.0f, t += 0.011, sixty) == 60.0f);
        // Not a number from the controllers: no turn.
        snap.Reset();
        CHECK(cf::StepSnap(snap, std::numeric_limits<float>::quiet_NaN(), t += 1.0, settings) == 0.0f);
    }

    // ---- Smooth: linear past the dead zone, the full speed at full deflection ----
    {
        CHECK(cf::SmoothTurnDegrees(0.1f, 1.0 / 90.0, settings) == 0.0);
        CHECK(!cf::StickTurns(0.1f, settings) && cf::StickTurns(-0.3f, settings));
        CHECK(NearD(cf::SmoothTurnDegrees(1.0f, 1.0 / 90.0, settings), 120.0 / 90.0, 1e-9));
        CHECK(NearD(cf::SmoothTurnDegrees(-1.0f, 1.0 / 90.0, settings), -120.0 / 90.0, 1e-9));
        double const half = cf::SmoothTurnDegrees(0.575f, 0.01, settings);  // halfway past the 0.15 dead zone
        CHECK(NearD(half, 0.5 * 120.0 * 0.01, 1e-6));
        CHECK(NearD(cf::SmoothTurnDegrees(1.0f, 2.0, settings), 12.0, 1e-9));  // a hitch: 0.1 s at most
        // A second at full deflection at 90 ticks a second, in whole units with the remainder kept: 120 degrees.
        cf::YawUnits units;
        int total = 0;
        for (int i = 0; i < 90; ++i) {
            total += units.Take(cf::SmoothTurnDegrees(1.0f, 1.0 / 90.0, settings));
        }
        CHECK(Near(total, Units(120.0), 1));
        cf::Settings slow = settings;
        slow.turnSpeed = 10.0f;
        units.Reset();
        total = 0;
        for (int i = 0; i < 900; ++i) {  // 0.011 degrees a tick: 2 units, with a remainder each time
            total += units.Take(cf::SmoothTurnDegrees(1.0f, 1.0 / 90.0, slow));
        }
        CHECK(Near(total, Units(100.0), 1));
        units.Reset();
        CHECK(units.Take(-45.0) == -Units(45.0) && units.Take(0.0) == 0);
    }

    // ---- The camera through a turn: what arm IK maps the view with before the camera updates ----
    {
        // Explore: the pawn keeps its facing; only the camera's yaw turns.
        cf::CameraGuess const still = cf::TurnCamera(1000.0, 500.0, Units(30), Units(45), false, 0.0, 0.0);
        CHECK(still.x == 1000.0 && still.y == 500.0 && still.yaw == Units(75));
        // Combat: the pawn turned too, so the first-person camera (on Shepard's mesh) went round his location.
        cf::CameraGuess const round = cf::TurnCamera(110.0, 0.0, 0, Units(90), true, 100.0, 0.0);
        CHECK(NearD(round.x, 100.0, 1e-6) && NearD(round.y, 10.0, 1e-6) && round.yaw == Units(90));  // +yaw turns X toward Y

        // The view mapped from the guessed camera is the view the turned camera gives: a controller lands in the same
        // place in the world either way, and 45 degrees round the head from where it was before the snap.
        using namespace mevr::engine;
        XrPosef head{};
        head.orientation = AxisAngle(0, 1, 0, 20);  // the player looks 20 degrees left
        head.position = {0.0f, 1.6f, 0.0f};
        UnrealRotation const look{0, -Units(20), 0};  // Halcyon's head look (+ right)
        UnrealVector const offset{0, 0, 0};
        UnrealVector const camera{2000.0, -300.0, 160.0};
        UnrealRotation const before{0, Units(10), 0};
        cf::CameraGuess const guess = cf::TurnCamera(camera.x, camera.y, before.yaw, Units(45), false, 0.0, 0.0);
        TrackingFrame const guessed = FromCameraView({guess.x, guess.y, camera.z}, {0, guess.yaw, 0}, look, offset, head, 100.0);
        TrackingFrame const turned = FromCameraView(camera, {0, before.yaw + Units(45), 0}, look, offset, head, 100.0);
        TrackingFrame const old = FromCameraView(camera, before, look, offset, head, 100.0);
        XrVector3f const hand{0.25f, 1.2f, -0.45f};
        UnrealVector const a = ToWorld(guessed, hand);
        UnrealVector const b = ToWorld(turned, hand);
        UnrealVector const c = ToWorld(old, hand);
        CHECK(NearD(a.x, b.x, 1e-6) && NearD(a.y, b.y, 1e-6) && NearD(a.z, b.z, 1e-6));
        double const aroundHead = std::atan2(b.y - turned.headWorld.y, b.x - turned.headWorld.x) -
            std::atan2(c.y - old.headWorld.y, c.x - old.headWorld.x);
        CHECK(NearD(std::remainder(aroundHead * 180.0 / std::numbers::pi, 360.0), 45.0, 1e-6));

        // Body follow through a snap: its state is in tracking space, which a turn doesn't move, so it neither
        // re-anchors nor eases (no lag, no shoulder swing); the body's facing in the world turns with the view at once.
        using namespace mevr::ik;
        BodyFollow follow;
        FollowInput in;
        in.pivot = {0.05, 1.5, -0.02};
        in.headYaw = 0.35;  // the head turned left of the body
        in.facingYaw = 0.35;
        in.haveRecenters = true;
        in.deltaSeconds = 1.0 / 90.0;
        CHECK(follow.Update(in).anchored == FollowAnchor::Start);
        FollowState settled{};
        for (int i = 0; i < 90; ++i) {
            settled = follow.Update(in);
        }
        FollowState const snapped = follow.Update(in);  // the tick after a snap: the same tracking-space inputs
        CHECK(snapped.anchored == FollowAnchor::None && NearD(snapped.yaw, settled.yaw, 1e-9) &&
              NearD(snapped.feet.x, settled.feet.x, 1e-9) && NearD(snapped.feet.z, settled.feet.z, 1e-9));
        auto const worldYaw = [&](TrackingFrame const& frame) {
            XrVector3f const at{0.0f, 1.5f, 0.0f};
            XrVector3f const ahead{static_cast<float>(-std::sin(snapped.yaw)), 1.5f, static_cast<float>(-std::cos(snapped.yaw))};
            UnrealVector const p = ToWorld(frame, at);
            UnrealVector const q = ToWorld(frame, ahead);
            return std::atan2(q.y - p.y, q.x - p.x) * 180.0 / std::numbers::pi;
        };
        CHECK(NearD(std::remainder(worldYaw(guessed) - worldYaw(old), 360.0), 45.0, 1e-4));
    }

    // ---- The vignette: the fade, what the mod asks for, the picture ----
    {
        cf::VignetteFade fade;
        float const dt = 1.0f / 90.0f;
        int frames = 0;
        while (fade.value < 1.0f && frames < 100) {
            fade.Step(1.0f, dt);
            ++frames;
        }
        CHECK(frames >= 13 && frames <= 14);  // 0.15 s at 90 Hz
        frames = 0;
        while (fade.value > 0.0f && frames < 100) {
            fade.Step(0.0f, dt);
            ++frames;
        }
        CHECK(frames >= 13 && frames <= 14 && fade.value == 0.0f);
        CHECK(fade.Step(0.6f, 0.05f) > 0.33f && fade.value < 0.34f);  // 0.05 s of 0.15: a third of the way
        CHECK(fade.Step(0.6f, 1.0f) == 0.6f);                         // a long frame counts 0.1 s at most: there
        CHECK(fade.Step(0.3f, 0.01f) < 0.6f && fade.value > 0.3f);    // down toward a lower target
        CHECK(fade.Step(std::numeric_limits<float>::quiet_NaN(), 0.2f) < 0.3f);

        cf::Settings on = settings;
        on.vignette = true;
        on.vignetteStrength = 0.7f;
        cf::VignetteDrive drive;
        CHECK(drive.Target(false, false, false, 0.0, on) == 0.0f);
        CHECK(drive.Target(true, false, false, 0.1, on) == 0.7f);
        CHECK(drive.Target(false, true, false, 0.2, on) == 0.0f);  // moving: only with "turning and moving"
        on.vignetteWhen = cf::VignetteWhen::TurningAndMoving;
        CHECK(drive.Target(false, true, false, 0.3, on) == 0.7f);
        CHECK(drive.Target(false, false, true, 1.0, on) == 0.7f);  // a snap: a pulse...
        CHECK(drive.Target(false, false, false, 1.15, on) == 0.7f);
        CHECK(drive.Target(false, false, false, 1.25, on) == 0.0f);  // ...for 0.2 s
        cf::Settings off = on;
        off.vignette = false;
        CHECK(drive.Target(true, true, true, 2.0, off) == 0.0f);

        float const fov[2][4] = {{-0.9f, 0.75f, 0.8f, -0.85f}, {-0.75f, 0.9f, 0.8f, -0.85f}};
        cf::HalfExtents const extents = cf::CoverFov(fov);
        CHECK(extents.width > std::tan(0.9f) && extents.height > std::tan(0.85f));
        float const wide[2][4] = {{-1.5f, 1.5f, 1.5f, -1.5f}, {-1.5f, 1.5f, 1.5f, -1.5f}};
        CHECK(cf::CoverFov(wide).width < 4.0f);  // 75 degrees at most
        int const size = 64;
        std::vector<std::uint8_t> const mask = cf::VignetteMask(size, size, extents.width, extents.height);
        CHECK(mask.size() == static_cast<std::size_t>(size * size));
        CHECK(mask[(size / 2) * size + size / 2] == 0);  // a clear centre
        CHECK(mask[0] == 255 && mask[size - 1] == 255);  // black corners
        bool rising = true;
        for (int x = size / 2 + 1; x < size; ++x) {
            rising = rising && mask[(size / 2) * size + x] >= mask[(size / 2) * size + x - 1];
        }
        CHECK(rising);
        // 30 degrees from the centre is still clear; 58 and past fully dark.
        int const clear = size / 2 + static_cast<int>(std::tan(25.0 * std::numbers::pi / 180.0) / extents.width * size / 2);
        CHECK(mask[(size / 2) * size + clear] == 0);
        std::vector<std::uint32_t> pixels;
        cf::VignettePixels(mask, 0.5f, pixels);
        CHECK(pixels.size() == mask.size() && pixels[0] == (127u << 24) && pixels[(size / 2) * size + size / 2] == 0u);
        cf::VignettePixels(mask, 1.0f, pixels);
        CHECK(pixels[0] == (255u << 24) && (pixels[0] & 0x00FFFFFFu) == 0u);  // premultiplied black

        // The host's CPU cost (plugin/Vignette): the 128 x 128 mask once a session, a refill per level while fading.
        auto const t0 = std::chrono::steady_clock::now();
        std::vector<std::uint8_t> const host = cf::VignetteMask(128, 128, extents.width, extents.height);
        auto const t1 = std::chrono::steady_clock::now();
        for (int level = 1; level <= 64; ++level) {
            cf::VignettePixels(host, level / 64.0f, pixels);
        }
        auto const t2 = std::chrono::steady_clock::now();
        std::printf("comfort vignette (CPU): the 128x128 mask %.3f ms once; a refill %.4f ms (64 levels, a full fade is ~14)\n",
            std::chrono::duration<double, std::milli>(t1 - t0).count(), std::chrono::duration<double, std::milli>(t2 - t1).count() / 64.0);
    }

    // ---- Walking toward the left hand ----
    {
        // The left controller pointing 90 degrees left, laid flat; straight down has no flat direction.
        float x = 0.0f, y = 0.0f, z = 0.0f;
        XrQuaternionf const left = AxisAngle(0, 1, 0, 90);
        cf::Forward(left.x, left.y, left.z, left.w, x, y, z);
        CHECK(NearD(x, -1.0, 1e-5) && NearD(z, 0.0, 1e-5));
        auto const yaw = cf::FlatYawLeft(x, y, z);
        CHECK(yaw && NearD(*yaw, std::numbers::pi / 2.0, 1e-5));
        XrQuaternionf const down = AxisAngle(1, 0, 0, -88);
        cf::Forward(down.x, down.y, down.z, down.w, x, y, z);
        CHECK(!cf::FlatYawLeft(x, y, z));
        XrQuaternionf const tilted = AxisAngle(1, 0, 0, -60);  // 60 degrees down: still forward
        cf::Forward(tilted.x, tilted.y, tilted.z, tilted.w, x, y, z);
        CHECK(cf::FlatYawLeft(x, y, z) && NearD(*cf::FlatYawLeft(x, y, z), 0.0, 1e-5));

        // Our turn, then Halcyon's (RotateMoveStickByHeadLook: left by its head look yaw): forward is the hand's yaw.
        auto const halcyon = [](SHORT& sx, SHORT& sy, int yawUnits) {
            float const a = static_cast<float>(yawUnits) * (6.2831853f / 65536.0f);
            float const c = std::cos(a), s = std::sin(a);
            float const lx = sx, ly = sy;
            sx = static_cast<SHORT>(std::clamp(lx * c - ly * s, -32768.0f, 32767.0f));
            sy = static_cast<SHORT>(std::clamp(lx * s + ly * c, -32768.0f, 32767.0f));
        };
        for (double const hand : {0.0, 40.0, 90.0, -70.0, 170.0}) {
            for (double const look : {0.0, 25.0, -60.0, 120.0}) {
                SHORT sx = 0, sy = 30000;  // forward
                int const head = Units(look);
                mevr::game::gamepad::RotateStick(sx, sy, cf::HandWalkUnits(hand * std::numbers::pi / 180.0, head));
                halcyon(sx, sy, head);
                double const went = std::atan2(-static_cast<double>(sx), static_cast<double>(sy)) * 180.0 / std::numbers::pi;  // + left
                CHECK(NearD(std::remainder(went - hand, 360.0), 0.0, 0.2));
                CHECK(std::hypot(static_cast<double>(sx), static_cast<double>(sy)) > 29900.0);  // the magnitude kept
            }
        }
        // moveFollowsHead off (Halcyon doesn't turn it): our turn alone is the hand's.
        SHORT sx = 0, sy = 30000;
        mevr::game::gamepad::RotateStick(sx, sy, cf::HandWalkUnits(std::numbers::pi / 2.0, 0));
        CHECK(sx < -29900 && std::abs(sy) < 100);  // forward became left
    }

    // ---- The pad: the game sees no right-stick X while the mod turns (not while the squad menu has the sticks) ----
    {
        using namespace mevr::game::gamepad;
        mevr::vr::controllers::State state;
        state.active = true;
        state.right.stickX = 0.9f;
        state.right.stickY = 0.4f;
        state.left.stickY = 1.0f;
        Latches latches;
        Options options;
        CHECK(FromControllers(state, latches, options).sThumbRX > 25000);
        options.modTurns = true;
        XINPUT_GAMEPAD const pad = FromControllers(state, latches, options);
        CHECK(pad.sThumbRX == 0 && pad.sThumbRY > 10000 && pad.sThumbLY > 30000);
        Options const back = FromFlags(-1.0f, 0.1f, 0.2f, ToFlags(options));
        CHECK(back.modTurns && !back.handWalk);
        options.handWalk = true;
        options.modTurns = false;
        CHECK(FromFlags(-1.0f, 0.1f, 0.2f, ToFlags(options)).handWalk);
        CHECK(!FromFlags(-1.0f, 0.1f, 0.2f, kFlagLeftTrigger).modTurns);  // an older mod's flags: the game turns
        CHECK((kFlagModTurns & (kRbSourceMask | kWheelStickMask | kFlagNoMeleeButton | kFlagNoGrenadeButton)) == 0);
        CHECK((kFlagHandWalk & (kRbSourceMask | kWheelStickMask | kFlagModTurns)) == 0);
    }

    // ---- The Mako's motion (research/44): moving and turning with hysteresis, the yaw wrap, the smoothing ----
    {
        cf::VehicleThresholds const t;  // 150 units/s, 20 deg/s, off at 60%
        cf::VehicleMotion motion;
        double const dt = 1.0 / 90.0;
        // Standing still, then a straight drive: moving, not turning.
        cf::VehicleMotionResult r = motion.Step(0.0f, 0.0f, 0.0f, 1000, dt, t);
        CHECK(!r.moving && !r.turning && r.speed == 0.0 && r.yawRate == 0.0);
        r = motion.Step(300.0f, 0.0f, 0.0f, 1000, dt, t);
        CHECK(r.moving && !r.turning && NearD(r.speed, 300.0, 1e-9));
        // Slowing: still moving at 100 (above 90, the 60% stop), off at 80.
        r = motion.Step(100.0f, 0.0f, 0.0f, 1000, dt, t);
        CHECK(r.moving);
        r = motion.Step(80.0f, 0.0f, 0.0f, 1000, dt, t);
        CHECK(!r.moving);
        // ...and not on again at 100 (below 150).
        r = motion.Step(100.0f, 0.0f, 0.0f, 1000, dt, t);
        CHECK(!r.moving);
        // Speed is the vector's length, whichever way it points (a jump counts).
        r = motion.Step(0.0f, 0.0f, -200.0f, 1000, dt, t);
        CHECK(r.moving);

        // Turning: 30 degrees a second of yaw for a while. The rate is smoothed (0.1 s), so one frame isn't enough.
        motion.Reset();
        int yaw = 0;
        int const step = static_cast<int>(std::lround(30.0 * dt * 65536.0 / 360.0));  // 30 deg/s
        r = motion.Step(0.0f, 0.0f, 0.0f, yaw, dt, t);
        CHECK(!r.turning);  // the first step has no rate
        yaw += step;
        r = motion.Step(0.0f, 0.0f, 0.0f, yaw, dt, t);
        CHECK(!r.turning && r.yawRate > 0.0 && r.yawRate < 30.0);  // one frame: part of the way
        for (int i = 0; i < 60; ++i) {
            yaw += step;
            r = motion.Step(0.0f, 0.0f, 0.0f, yaw, dt, t);
        }
        CHECK(r.turning && NearD(r.yawRate, 30.0, 0.5));
        // The yaw's wrap at 65536 is no jump: keep turning across it.
        motion.Reset();
        yaw = 65536 - 3 * step;
        motion.Step(0.0f, 0.0f, 0.0f, yaw, dt, t);
        for (int i = 0; i < 60; ++i) {
            yaw = (yaw + step) & 0xFFFF;
            r = motion.Step(0.0f, 0.0f, 0.0f, yaw, dt, t);
        }
        CHECK(r.turning && NearD(r.yawRate, 30.0, 0.5));
        // A signed yaw (the engine's rotators go negative too) wraps the same way, turning left.
        motion.Reset();
        yaw = 100;
        motion.Step(0.0f, 0.0f, 0.0f, yaw, dt, t);
        for (int i = 0; i < 60; ++i) {
            yaw -= step;
            r = motion.Step(0.0f, 0.0f, 0.0f, yaw, dt, t);
        }
        CHECK(r.turning && NearD(r.yawRate, -30.0, 0.5));
        // Stopping the turn: off once the smoothed rate falls under 12 (60% of 20), after a few frames.
        int frames = 0;
        while (r.turning && frames < 100) {
            r = motion.Step(0.0f, 0.0f, 0.0f, yaw, dt, t);
            ++frames;
        }
        CHECK(!r.turning && frames > 1 && frames < 30);
        // A single frame's jump (a landing) at a huge rate counts only as far as the smoothing lets it.
        motion.Reset();
        motion.Step(0.0f, 0.0f, 0.0f, 0, dt, t);
        r = motion.Step(0.0f, 0.0f, 0.0f, 1820, dt, t);  // 10 degrees in one frame: 900 deg/s raw
        CHECK(r.yawRate < 150.0);
        // A long or broken frame time is clamped (no division by zero, no infinite rate).
        motion.Reset();
        motion.Step(0.0f, 0.0f, 0.0f, 0, 0.0, t);
        r = motion.Step(0.0f, 0.0f, 0.0f, 182, 0.0, t);
        CHECK(std::isfinite(r.yawRate));
        r = motion.Step(std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 182, std::numeric_limits<double>::infinity(), t);
        CHECK(std::isfinite(r.speed) && std::isfinite(r.yawRate) && !r.moving);
        // Sanitizing wild thresholds.
        cf::VehicleThresholds wild;
        wild.moveSpeed = -5.0f;
        wild.turnRate = std::numeric_limits<float>::quiet_NaN();
        wild.stop = 4.0f;
        cf::VehicleThresholds const sane = cf::SanitizeVehicle(wild);
        CHECK(sane.moveSpeed == 1.0f && sane.turnRate == 20.0f && sane.stop == 1.0f);
    }

    // ---- Settings and the menu's rows ----
    {
        CHECK(cf::ParseTurn(" Snap ") == cf::TurnStyle::Snap && cf::ParseTurn("game") == cf::TurnStyle::Game && !cf::ParseTurn("fast"));
        CHECK(cf::ParseVignetteWhen("move") == cf::VignetteWhen::TurningAndMoving && cf::ParseWalk("hand") == cf::WalkToward::LeftHand);
        cf::Settings wild;
        wild.snapDegrees = 500.0f;
        wild.turnSpeed = std::numeric_limits<float>::infinity();
        wild.vignetteStrength = 3.0f;
        wild.snapRearm = 0.9f;
        cf::Settings const sane = cf::Sanitize(wild);
        CHECK(sane.snapDegrees == 180.0f && sane.turnSpeed == 120.0f && sane.vignetteStrength == 1.0f &&
              sane.snapRearm < sane.snapThreshold);
        CHECK(ms::SnapChoice(30.0f) == "30" && ms::SnapChoice(45.0f) == "45" && ms::SnapChoice(50.0f) == "45" &&
              ms::SnapChoice(90.0f) == "60" && ms::SnapChoice(std::numeric_limits<float>::quiet_NaN()) == "45");
        CHECK(ms::TurnChoice("snap") == "snap" && ms::TurnChoice("game") == "smooth" && ms::TurnChoice("smooth") == "smooth");
        for (char const* key : {"turn", "snap", "vignette", "vignette_strength", "vignette_when", "walk"}) {
            CHECK(ms::Find(key) != nullptr);
        }
        CHECK(ms::Find("turn_speed") == nullptr);  // the game's turn rate can't be set: no slider
        CHECK(cf::Settings{}.turn == cf::TurnStyle::Game);
        CHECK(ms::FormatValue(ms::Find("vignette_strength")->format, 60.0f) == "60%");
    }
}

// The eye upscale's settings and constants (core/vr/Upscale, research/32): FSR 1's EASU constants for the
// headset's sizes, the affine map for Halcyon's fill rectangles, RCAS's sharpness.
void TestUpscale() {
    namespace vu = mevr::vr::upscale;
    CHECK(vu::Parse("fsr", 0.9).method == vu::Method::Fsr);
    CHECK(vu::Parse(" FSR1 ", 0.5).method == vu::Method::Fsr);
    CHECK(vu::Parse("off", 0.9).method == vu::Method::Off);
    CHECK(vu::Parse("", 0.9).method == vu::Method::Off);
    CHECK(vu::Parse("bilinear", 0.9).method == vu::Method::Off);
    CHECK(vu::Parse("fsr", 7.0).sharpness == 1.0f);
    CHECK(vu::Parse("fsr", -1.0).sharpness == 0.0f);
    CHECK(vu::Parse("fsr", std::nan("")).sharpness == 0.5f);
    CHECK(std::fabs(vu::RcasStops(1.0f)) < 1e-6f);
    CHECK(std::fabs(vu::RcasStops(0.0f) - 2.0f) < 1e-6f);
    CHECK(std::fabs(vu::RcasStops(0.9f) - 0.2f) < 1e-5f);
    auto const f = [](std::uint32_t u) {
        float v;
        std::memcpy(&v, &u, sizeof v);
        return v;
    };
    // The whole image: FsrEasuCon's own con0 (scale, and half a scaled pixel less half a texel).
    float const whole[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    vu::Constants const k = vu::MakeConstants(2118, 2160, 2824, 2880, whole, whole, 0.9f);
    CHECK(std::fabs(f(k.con0[0]) - 2118.0f / 2824.0f) < 1e-6f);
    CHECK(std::fabs(f(k.con0[1]) - 0.75f) < 1e-6f);
    CHECK(std::fabs(f(k.con0[2]) - (0.5f * 2118.0f / 2824.0f - 0.5f)) < 1e-6f);
    CHECK(std::fabs(f(k.con0[3]) - (0.5f * 0.75f - 0.5f)) < 1e-6f);
    CHECK(std::fabs(f(k.con1[0]) - 1.0f / 2118.0f) < 1e-9f);
    CHECK(std::fabs(f(k.con1[3]) + 1.0f / 2160.0f) < 1e-9f);
    CHECK(std::fabs(f(k.con2[1]) - 2.0f / 2160.0f) < 1e-9f);
    CHECK(std::fabs(f(k.con3[1]) - 4.0f / 2160.0f) < 1e-9f);
    CHECK(k.con3[2] == 0 && k.con3[3] == 0);
    CHECK(std::fabs(f(k.rcas[0]) - std::exp2(-0.2f)) < 1e-6f);
    CHECK((k.rcas[1] & 0xFFFFu) == (k.rcas[1] >> 16));
    CHECK((k.rcas[1] & 0xFFFFu) == 0x3AF7u);  // half(0.87055)
    CHECK(k.sizes[0] == 2118.0f && k.sizes[1] == 2160.0f && k.sizes[2] == 2824.0f && k.sizes[3] == 2880.0f);
    // A rectangle: the source's right half shown in the middle half of the target. Target pixel 200 (the image's
    // first column) reads the source at 199.75 (its column 200 less half a texel, plus half a target pixel's worth).
    float const fill[4] = {0.5f, 0.0f, 0.5f, 1.0f};
    float const rect[4] = {0.25f, 0.0f, 0.5f, 1.0f};
    vu::Constants const r = vu::MakeConstants(400, 400, 800, 800, fill, rect, 0.9f);
    CHECK(std::fabs(f(r.con0[0]) - 0.5f) < 1e-6f);
    CHECK(std::fabs(200.0f * f(r.con0[0]) + f(r.con0[2]) - 199.75f) < 1e-4f);
    CHECK(std::fabs(f(r.con0[1]) - 0.5f) < 1e-6f);
    CHECK(std::fabs(f(r.con0[3]) - (0.5f * 0.5f - 0.5f)) < 1e-6f);
    std::string const src = vu::ShaderSource("//A\n", "//F\n");
    CHECK(src.find("#define A_GPU 1") != std::string::npos && src.find("//A") != std::string::npos);
    CHECK(src.find("#define FSR_EASU_F 1") != std::string::npos && src.find("//F") < src.find("PSEasu"));
    CHECK(src.find("PSRcas") != std::string::npos && src.find("MEVR_EYE_OUT") != std::string::npos);
    // The sequels' convergence shift (their eye copy): target pixel ip shows what ip - shift showed.
    vu::Constants const moved = vu::Shifted(k, 12);
    CHECK(std::fabs((100.0f * f(moved.con0[0]) + f(moved.con0[2])) - (88.0f * f(k.con0[0]) + f(k.con0[2]))) < 1e-3f);
    CHECK(moved.con0[0] == k.con0[0] && moved.con0[1] == k.con0[1] && moved.con0[3] == k.con0[3]);
    vu::Constants const still = vu::Shifted(k, 0);
    CHECK(std::memcmp(&still, &k, sizeof k) == 0);
    // The sequels' eye image (their swapchains are the backbuffer's size unless FSR has something to scale to): ME2's
    // 2048x2304 on a headset recommending 2824x2880 becomes 2560x2880 (one factor, the height reaches it first).
    vu::Settings fsr;
    fsr.method = vu::Method::Fsr;
    vu::Size const eye = vu::EyeImageSize(fsr, 2048, 2304, 2824, 2880);
    CHECK(eye.width == 2560 && eye.height == 2880);
    vu::Size const off = vu::EyeImageSize(vu::Settings{}, 2048, 2304, 2824, 2880);
    CHECK(off.width == 2048 && off.height == 2304);                       // method off: the raw copy
    vu::Size const same = vu::EyeImageSize(fsr, 2824, 2880, 2824, 2880);
    CHECK(same.width == 2824 && same.height == 2880);                     // already the headset's size
    vu::Size const wider = vu::EyeImageSize(fsr, 3840, 2160, 2824, 2880);
    CHECK(wider.width == 3840 && wider.height == 2160);                   // wider than the eye: never scaled down
    vu::Size const close = vu::EyeImageSize(fsr, 2760, 2800, 2824, 2880);
    CHECK(close.width == 2760 && close.height == 2800);                   // under 5%: the runtime's scale
    vu::Size const unknown = vu::EyeImageSize(fsr, 2048, 2304, 0, 0);
    CHECK(unknown.width == 2048 && unknown.height == 2304);               // no recommendation known
}

// The weapon drawn, like exploring (core/vr/CombatStance, research/38).
void TestSprint() {
    namespace sp = mevr::vr::sprint;
    sp::Settings const s;  // 6 s of stamina, refilled in 8 s after 1 s, a restart past 30%
    sp::State st;
    CHECK(!sp::Step(st, s, false, true, 0.1f));          // not held: the run
    CHECK(!sp::Step(st, s, true, false, 0.1f));          // held standing still: nothing spent
    CHECK(st.stamina == 1.0f);
    int ticks = 0;
    while (sp::Step(st, s, true, true, 0.1f) && ticks < 1000) {
        ++ticks;
    }
    CHECK(ticks >= 59 && ticks <= 61 && st.exhausted && st.stamina == 0.0f && st.emptied == 1);  // 6 s
    CHECK(!sp::Step(st, s, true, true, 0.1f));           // still held: no stutter back on
    for (int i = 0; i < 40; ++i) {                       // 4 s let go: 1 s delay, then 3 s of the 8 s refill
        sp::Step(st, s, false, true, 0.1f);
    }
    CHECK(st.stamina > 0.3f && st.stamina < 0.45f && st.exhausted);
    CHECK(sp::Step(st, s, true, true, 0.1f) && !st.exhausted);  // a new press past 30% runs again
    sp::State low;
    low.stamina = 0.1f;
    low.exhausted = true;
    CHECK(!sp::Step(low, s, true, true, 0.1f));          // a new press under 30%: not yet
    sp::Settings off = s;
    off.enabled = false;
    sp::State game;
    CHECK(!sp::Step(game, off, true, true, 0.1f));       // style = game: never ours
    CHECK(std::abs(sp::SpeedFactor(400.0f, 525.0f) - 1.3125f) < 1e-5f);
    CHECK(sp::SpeedFactor(400.0f, 300.0f) == 1.0f && sp::SpeedFactor(0.0f, 525.0f) == 1.0f && sp::SpeedFactor(100.0f, 900.0f) == 2.0f);
}

void TestCombatStance() {
    namespace cs = mevr::vr::combat_stance;
    // A: the decision, in priority order.
    cs::Inputs in;
    in.headTrackedView = in.onFoot = in.pawn = in.firstPerson = in.drawn = in.node = in.hook = in.orderKnown = true;
    in.handBones = in.handPose = true;
    CHECK(cs::Decide(in) == cs::Why::Active);
    // The arms keep the combat pose: without their bones, or before it's learned for this weapon, the game's pose.
    cs::Inputs learning = in;
    learning.handPose = false;
    CHECK(cs::Decide(learning) == cs::Why::LearningHands);
    learning.handBones = false;
    CHECK(cs::Decide(learning) == cs::Why::NoHandBones);
    learning.orderKnown = false;
    CHECK(cs::Decide(learning) == cs::Why::OrderUnknown);  // the order is checked first
    learning = in;
    learning.handPose = false;
    learning.crouched = true;
    CHECK(cs::Decide(learning) == cs::Why::Crouched);  // nothing is learned crouched: only the standing combat pose
    cs::Inputs off = in;
    off.enabled = false;
    CHECK(cs::Decide(off) == cs::Why::Off);
    cs::Inputs crouched = in;
    crouched.crouched = true;
    CHECK(cs::Decide(crouched) == cs::Why::Crouched);
    crouched.drawn = false;
    CHECK(cs::Decide(crouched) == cs::Why::Holstered);  // holstered says so first
    cs::Inputs cover = in;
    cover.cover = true;
    CHECK(cs::Decide(cover) == cs::Why::Cover);
    cs::Inputs scoped = in;
    scoped.scoped = true;
    CHECK(cs::Decide(scoped) == cs::Why::Scoped);
    cs::Inputs mako = in;
    mako.pawn = false;
    CHECK(cs::Decide(mako) == cs::Why::NoPawn);
    mako.onFoot = false;
    CHECK(cs::Decide(mako) == cs::Why::NotOnFoot);
    cs::Inputs third = in;
    third.firstPerson = false;
    CHECK(cs::Decide(third) == cs::Why::NotFirstPerson);
    cs::Inputs vrOff = in;
    vrOff.headTrackedView = false;
    CHECK(cs::Decide(vrOff) == cs::Why::NoView);
    cs::Inputs storm = in;
    storm.storming = true;
    CHECK(cs::Decide(storm) == cs::Why::Active);
    storm.stanceWhileStorming = false;
    CHECK(cs::Decide(storm) == cs::Why::Storming);
    cs::Inputs order = in;
    order.orderKnown = false;
    CHECK(cs::Decide(order) == cs::Why::OrderUnknown);
    order.orderKnown = true;
    order.orderInside = true;
    CHECK(cs::Decide(order) == cs::Why::OrderInside);
    cs::Inputs noNode = in;
    noNode.node = false;
    CHECK(cs::Decide(noNode) == cs::Why::NoNode);
    cs::Inputs noHook = in;
    noHook.hook = false;
    CHECK(cs::Decide(noHook) == cs::Why::NoHook);

    // A: the tick order. Before: the tag moves between calls, never during one.
    cs::OrderCheck before;
    for (int i = 0; i < cs::OrderCheck::kNeeded + 1; ++i) {
        before.Feed(0.011f, i, i);
        CHECK(i < cs::OrderCheck::kNeeded ? before.Result() == cs::OrderCheck::Order::Unknown
                                          : before.Result() == cs::OrderCheck::Order::Before);
    }
    // Calls with DeltaTime 0 and repeated calls without a tick in between decide nothing.
    cs::OrderCheck idle;
    for (int i = 0; i < 100; ++i) {
        idle.Feed(0.0f, i, i + 1);
        idle.Feed(0.011f, 7, 7);
    }
    CHECK(idle.Result() == cs::OrderCheck::Order::Unknown && idle.InsideCalls() == 0);
    // Inside: the tag moves during the call (twice to decide), and it sticks.
    cs::OrderCheck inside;
    inside.Feed(0.011f, 1, 2);
    CHECK(inside.Result() == cs::OrderCheck::Order::Unknown);
    inside.Feed(0.011f, 2, 3);
    CHECK(inside.Result() == cs::OrderCheck::Order::Inside);
    for (int i = 10; i < 100; ++i) {
        inside.Feed(0.011f, i, i);
    }
    CHECK(inside.Result() == cs::OrderCheck::Order::Inside);
    // One stray tick during a call keeps Before from being concluded.
    cs::OrderCheck stray;
    stray.Feed(0.011f, 0, 1);
    for (int i = 2; i < 100; ++i) {
        stray.Feed(0.011f, i, i);
    }
    CHECK(stray.Result() == cs::OrderCheck::Order::Unknown);

    // B: research/38's table. The explore eye from (0,0,120) and fpExplore (-50.1, 0, 25.1).
    cs::Vec const eye = cs::ExploreEye({0, 0, 120}, {-50.1, 0, 25.1});
    CHECK(std::fabs(eye.x - 50.1) < 1e-9 && eye.y == 0.0 && std::fabs(eye.z - 94.9) < 1e-9);
    cs::Vec const combat = cs::ConstantEyeOffset({-30, 20, 90}, eye);
    CHECK(std::fabs(combat.x + 80.1) < 1e-9 && std::fabs(combat.y - 20.0) < 1e-9 && std::fabs(combat.z + 4.9) < 1e-9);
    cs::Vec const sprint = cs::ConstantEyeOffset({-10, 40, 90}, eye);
    CHECK(std::fabs(sprint.x + 60.1) < 1e-9 && std::fabs(sprint.y - 40.0) < 1e-9 && std::fabs(sprint.z + 4.9) < 1e-9);
    cs::Vec const aim = cs::ConstantEyeOffset({-30, 20, 80}, eye);
    CHECK(std::fabs(aim.x + 80.1) < 1e-9 && std::fabs(aim.z + 14.9) < 1e-9);
    cs::Vec const explore = cs::ConstantEyeOffset({0, 0, 120}, eye);  // explore itself: fpExplore again
    CHECK(std::fabs(explore.x + 50.1) < 1e-9 && std::fabs(explore.z - 25.1) < 1e-9);
    // The sequels (MevrSeams::ConstantFpEye, lane AU5): ME3's renderer gives every standing state the Offset (35, 0, 65), and
    // its Combat mode hooks (-30, 20, 90) as ME1's (read in the game, 2026-11-18): the eye 65 units behind and 20 right of
    // the Camera bone, 0.7 m behind the explore eye. The rule gives Combat (5, 20, 35): the explore eye again.
    cs::Vec const me3Eye = cs::ExploreEye({0, 0, 120}, {35, 0, 65});
    cs::Vec const me3Combat = cs::ConstantEyeOffset({-30, 20, 90}, me3Eye);
    CHECK(std::fabs(me3Combat.x - 5.0) < 1e-9 && std::fabs(me3Combat.y - 20.0) < 1e-9 && std::fabs(me3Combat.z - 35.0) < 1e-9);
    CHECK(cs::ConstantEyeApplies("SFXCameraMode_Combat", "CombatCam0"));
    CHECK(cs::ConstantEyeApplies("SFXCameraMode_CombatStorm", "Default__SFXCameraMode_CombatStorm"));
    CHECK(cs::ConstantEyeApplies("SFXCameraMode_TightAim", "CombatTightAim0"));
    CHECK(cs::ConstantEyeApplies("SFXCameraMode_Explore", "ExploreCam0"));
    CHECK(!cs::ConstantEyeApplies("SFXCameraMode_Combat", "CombatCrouchCam0"));  // crouch keeps today's
    CHECK(!cs::ConstantEyeApplies("SFXCameraMode_TightAim", "CombatCrouchTightAim0"));
    CHECK(!cs::ConstantEyeApplies("SFXCameraMode_SniperAim", "SniperCam0"));
    CHECK(!cs::ConstantEyeApplies("SFXCameraMode_Vehicle", "MakoCam"));
    CHECK(!cs::ConstantEyeApplies("SFXCameraMode_HipAimCover", "x"));
    // A physical crouch: the crouch modes take the constant eye too (only the real head lowers the view); never cover,
    // the scope or the Mako.
    CHECK(cs::ConstantEyeApplies("SFXCameraMode_Combat", "CombatCrouchCam0", true));
    CHECK(cs::ConstantEyeApplies("SFXCameraMode_TightAim", "CombatCrouchTightAim0", true));
    CHECK(cs::ConstantEyeApplies("SFXCameraMode_Combat", "CombatCam0", true));
    CHECK(!cs::ConstantEyeApplies("SFXCameraMode_SniperAim", "SniperCrouchCam0", true));
    CHECK(!cs::ConstantEyeApplies("SFXCameraMode_HipAimCover", "CoverCrouch", true));
    {
        mevr::game::gamepad::Options o;
        o.physicalCrouch = true;
        CHECK(mevr::game::gamepad::FromFlags(0, 0, 0, mevr::game::gamepad::ToFlags(o)).physicalCrouch);
        CHECK(!mevr::game::gamepad::FromFlags(0, 0, 0, mevr::game::gamepad::ToFlags({})).physicalCrouch);
    }
    CHECK(cs::IsExploreMode("SFXCameraMode_Explore", "ExploreCam0"));
    CHECK(!cs::IsExploreMode("SFXCameraMode_ExploreStorm", "x"));
    CHECK(!cs::IsExploreMode("SFXCameraMode_Combat", "CombatCam0"));
    CHECK(cs::PlausibleHook({-30, 20, 90}));
    CHECK(!cs::PlausibleHook({std::numeric_limits<double>::quiet_NaN(), 0, 0}));
    CHECK(!cs::PlausibleHook({0, 0, 5000}));

    // B, the blend's stored offset: the rotator's axes (65536 a turn).
    auto closeTo = [](cs::Vec a, cs::Vec b) { return std::fabs(a.x - b.x) < 1e-6 && std::fabs(a.y - b.y) < 1e-6 && std::fabs(a.z - b.z) < 1e-6; };
    CHECK(closeTo(cs::RotateToWorld(0, 0, {1, 2, 3}), {1, 2, 3}));
    CHECK(closeTo(cs::RotateToWorld(0, 16384, {1, 0, 0}), {0, 1, 0}));    // yaw 90: forward is +Y
    CHECK(closeTo(cs::RotateToWorld(0, 16384, {0, 1, 0}), {-1, 0, 0}));   // and right is -X
    CHECK(closeTo(cs::RotateToWorld(16384, 0, {1, 0, 0}), {0, 0, 1}));    // pitch 90: forward is up
    CHECK(closeTo(cs::RotateToWorld(16384, 0, {0, 0, 1}), {-1, 0, 0}));   // and up is back
    CHECK(closeTo(cs::RotateToWorld(0, -16384, {1, 0, 0}), cs::RotateToWorld(0, 49152, {1, 0, 0})));
    {
        // The sniper's first draw (2026-10-25 18:27:55): the destination's vanilla Offset (90, -22, 25), written to the
        // constant eye's (-80.1, 20, -4.9) after the blend began. Model GetCameraLocation = hook - R * Offset.
        auto camera = [](cs::Vec hook, std::int32_t pitch, std::int32_t yaw, cs::Vec offset) {
            cs::Vec const r = cs::RotateToWorld(pitch, yaw, offset);
            return cs::Vec{hook.x - r.x, hook.y - r.y, hook.z - r.z};
        };
        std::int32_t const pitch = -1200;
        std::int32_t const yaw = -28136;
        cs::Vec const fromHook{-39316.0, 154792.0, -690.0};
        cs::Vec const toHook{-39346.0, 154780.0, -720.0};
        cs::Vec const from = camera(fromHook, pitch, yaw, {-50.1, 0, 25.1});
        cs::Vec const vanilla{90, -22, 25};
        cs::Vec const written{-80.1, 20, -4.9};
        cs::Vec const toThen = camera(toHook, pitch, yaw, vanilla);
        cs::Vec const stored{toThen.x - from.x, toThen.y - from.y, toThen.z - from.z};
        cs::Vec const toNow = camera(toHook, pitch, yaw, written);
        cs::Vec const fixed = cs::BlendLocationOffset(stored, pitch, yaw, vanilla, written);
        // At T = 0 the view (To - LocationOffset) is From's camera again, and with the game's stored offset it isn't.
        CHECK(closeTo({toNow.x - fixed.x, toNow.y - fixed.y, toNow.z - fixed.z}, from));
        double const jump = std::hypot(toNow.x - stored.x - from.x, toNow.y - stored.y - from.y, toNow.z - stored.z - from.z);
        CHECK(jump > 170.0 && jump < 185.0);  // the 1.8 m the log measured
        // What InitializeTransition would have stored with the written Offset.
        CHECK(closeTo(fixed, {toNow.x - from.x, toNow.y - from.y, toNow.z - from.z}));
        // An unchanged Offset leaves it alone.
        CHECK(closeTo(cs::BlendLocationOffset(stored, pitch, yaw, written, written), stored));
    }
    CHECK(cs::OffsetMoved({90, -22, 25}, {-80.1, 20, -4.9}));
    CHECK(!cs::OffsetMoved({-80.1, 20, -4.9}, {-80.1, 20.005, -4.9}));
    CHECK(!cs::OffsetMoved({0, 0, 0}, {std::numeric_limits<double>::quiet_NaN(), 0, 0}));

    // C: the ramp.
    CHECK(cs::RampNeedsWrite(3.0f, 2.0f, 1.5f, 1.5f));
    CHECK(!cs::RampNeedsWrite(1.5f, 1.5f, 1.5f, 1.5f));
    CHECK(!cs::RampNeedsWrite(3.0f, 2.0f, 0.0f, 1.5f));  // explore values not set yet: nothing written
    CHECK(!cs::RampNeedsWrite(3.0f, 2.0f, std::numeric_limits<float>::infinity(), 1.5f));
    CHECK(cs::UsableRate(1.5f) && !cs::UsableRate(-1.0f) && !cs::UsableRate(1000.0f));
    // The walk linear to the stick (research/38 "Linear walking"): every ramp within 0.1 s, never slower than the game's, the
    // acceleration the fastest run's within the same time; without it the explore ramp for combat; nothing before the game's
    // values are set.
    {
        cs::WalkRamp const game{1.5f, 1.5f, 3.0f, 2.0f, 1500.0f};
        cs::WalkRamp const linear = cs::WantedRamp(game, true, true, 0.1);
        CHECK(std::fabs(linear.accel - 10.0f) < 1e-4f && std::fabs(linear.decel - 10.0f) < 1e-4f);
        CHECK(std::fabs(linear.tacAccel - 10.0f) < 1e-4f && std::fabs(linear.tacDecel - 10.0f) < 1e-4f);
        CHECK(std::fabs(linear.accelRate - 6000.0f) < 1e-2f && cs::Differs(linear, game));
        cs::WalkRamp const fast{40.0f, 40.0f, 40.0f, 40.0f, 9000.0f};
        CHECK(!cs::Differs(cs::WantedRamp(fast, true, true, 0.1), fast));  // never slower than the game's
        cs::WalkRamp const asExplore = cs::WantedRamp(game, true, false, 0.1);
        CHECK(asExplore.tacAccel == 1.5f && asExplore.tacDecel == 1.5f && asExplore.accelRate == 1500.0f && asExplore.accel == 1.5f);
        CHECK(!cs::Differs(cs::WantedRamp(game, false, false, 0.1), game));
        cs::WalkRamp const unset{0.0f, 1.5f, 3.0f, 2.0f, 1500.0f};
        CHECK(!cs::Differs(cs::WantedRamp(unset, true, true, 0.1), unset));
        // The sequels' walk (the pawn's acceleration only): the same 6000 for a 0.1 s run, never slower, the game's when off.
        CHECK(std::fabs(cs::WantedAccelRate(1500.0f, true, 0.1) - 6000.0f) < 1e-2f);
        CHECK(cs::WantedAccelRate(9000.0f, true, 0.1) == 9000.0f && cs::WantedAccelRate(1500.0f, false, 0.1) == 1500.0f);
        CHECK(cs::WantedAccelRate(0.0f, true, 0.1) == 0.0f);
        CHECK(cs::ClampLinearWalkS(0.0) == 0.03 && cs::ClampLinearWalkS(5.0) == 1.0 &&
              cs::ClampLinearWalkS(std::numeric_limits<double>::quiet_NaN()) == cs::kDefaultLinearWalkS);
    }
    // The speed in proportion to the push (2026-11-13): half a push (MoveMag 0.375 past the game's 0.2 dead zone) is a walk,
    // the run at 0.9, a diagonal past 1 capped; the game's idle threshold and its stop stand.
    {
        auto const about = [](std::optional<double> v, double want) { return v && std::fabs(*v - want) < 1e-9; };
        CHECK(about(cs::LinearSpeed(0.375, 0.1, 0.9), 0.375 / 0.9));
        CHECK(about(cs::LinearSpeed(0.9, 0.1, 0.9), 1.0) && about(cs::LinearSpeed(1.4, 0.1, 0.9), 1.0));
        CHECK(about(cs::LinearSpeed(0.5, 0.1, 1.0), 0.5));
        CHECK(!cs::LinearSpeed(0.1, 0.1, 0.9) && !cs::LinearSpeed(0.05, 0.1, 0.9) && !cs::LinearSpeed(0.0, 0.0, 0.9));
        CHECK(!cs::LinearSpeed(std::numeric_limits<double>::quiet_NaN(), 0.1, 0.9) && !cs::LinearSpeed(-0.5, 0.1, 0.9));
        CHECK(about(cs::LinearSpeed(0.3, std::numeric_limits<double>::quiet_NaN(), 0.6), 0.5));
        CHECK(cs::ClampLinearFullAt(0.2) == 0.5 && cs::ClampLinearFullAt(2.0) == 1.0 &&
              cs::ClampLinearFullAt(std::numeric_limits<double>::quiet_NaN()) == cs::kDefaultLinearFullAt);
    }

    // D: the draw rate.
    CHECK(cs::ClampDrawRate(2.0) == 2.0);
    CHECK(cs::ClampDrawRate(0.5) == 1.0);
    CHECK(cs::ClampDrawRate(9.0) == 9.0);
    CHECK(cs::ClampDrawRate(25.0) == cs::kMaxDrawRate);
    CHECK(cs::ClampHolsterRate(15.0) == 15.0 && cs::ClampHolsterRate(25.0) == cs::kMaxHolsterRate && cs::kDefaultHolsterRate > cs::kDefaultDrawRate);
    CHECK(cs::ClampDrawRate(std::numeric_limits<double>::quiet_NaN()) == 1.0);
    CHECK(cs::RateNeedsWrite(1.0f, 2.0));
    CHECK(!cs::RateNeedsWrite(2.0f, 2.0));
    CHECK(cs::RateNeedsWrite(std::numeric_limits<float>::quiet_NaN(), 2.0));
    CHECK(std::string(cs::Name(cs::Why::Active)).find("explore") != std::string::npos);
}

// The arms keep the combat pose under the explore stance (core/ik/PoseGraft, research/38 A).
void TestPoseGraft() {
    using namespace mevr::ik;
    // root(0) > spine(1) > clavicle(2) > upper(3) > fore(4) > hand(5) > prop(6) > lhik(7); finger(8) under the hand;
    // camera(9) under the hand (a bone the graft must leave alone, with its child 10); leg(11) under the root.
    std::vector<int> const parents{-1, 0, 1, 2, 3, 4, 5, 6, 5, 5, 9, 0};
    std::vector<int> const camera{9};
    std::vector<int> const arm = Subtree(parents, 3, camera);
    CHECK((arm == std::vector<int>{3, 4, 5, 6, 7, 8}));
    CHECK((Subtree(parents, 5) == std::vector<int>{5, 6, 7, 8, 9, 10}));
    CHECK(Subtree(parents, 9, camera).empty());
    CHECK(Subtree(parents, 42).empty());
    std::vector<int> const bad{-1, 2, 0};  // bone 1's parent comes after it: never included
    CHECK((Subtree(bad, 0) == std::vector<int>{0, 2}));

    // A "combat" pose: every bone its own place and turn.
    auto const turn = [](double degrees, Vec3 axis) {
        double const h = degrees * std::numbers::pi / 360.0;
        Vec3 const a = Normalize(axis);
        return Quat{a.x * std::sin(h), a.y * std::sin(h), a.z * std::sin(h), std::cos(h)};
    };
    std::vector<Transform> combat(parents.size());
    for (std::size_t i = 0; i < combat.size(); ++i) {
        double const k = static_cast<double>(i);
        combat[i].translation = {10.0 * k, 3.0 * k - 5.0, 2.0 * k * k};
        combat[i].rotation = turn(17.0 * k, {1.0, 0.5 * k, -0.25});
    }
    std::vector<int> const armParents = ParentsOf(parents, arm);
    CHECK((armParents == std::vector<int>{2, 3, 4, 5, 6, 5}));
    std::vector<Transform> const relative = CaptureRelative(combat, arm, armParents);
    CHECK(relative.size() == arm.size());
    // An "explore" pose: the spine and clavicle elsewhere, the arm hanging differently, the prop and LHIK moved.
    std::vector<Transform> explore = combat;
    for (int bone : {1, 2, 3, 4, 5, 6, 7, 8, 11}) {
        explore[static_cast<std::size_t>(bone)].translation =
            explore[static_cast<std::size_t>(bone)].translation + Vec3{4.0, -7.0, 1.5 * bone};
        explore[static_cast<std::size_t>(bone)].rotation =
            Normalize(turn(9.0 + bone, {0.2, 1.0, 0.3}) * explore[static_cast<std::size_t>(bone)].rotation);
    }
    std::vector<Transform> const before = explore;
    CHECK(ApplyRelative(explore, arm, armParents, relative));
    // Every grafted bone sits in its parent's frame as in combat; the rest is the explore pose, bit for bit.
    for (std::size_t i = 0; i < arm.size(); ++i) {
        int const bone = arm[i];
        int const parent = parents[static_cast<std::size_t>(bone)];
        CHECK(NearT(Relative(explore[static_cast<std::size_t>(bone)], explore[static_cast<std::size_t>(parent)]),
            Relative(combat[static_cast<std::size_t>(bone)], combat[static_cast<std::size_t>(parent)]), 1e-6));
    }
    for (int bone : {0, 1, 2, 9, 10, 11}) {
        CHECK(NearT(explore[static_cast<std::size_t>(bone)], before[static_cast<std::size_t>(bone)], 0.0));
    }
    // The upper arm hangs from the explore clavicle: the hand isn't where combat had it in component space...
    CHECK(Length(explore[5].translation - combat[5].translation) > 1.0);
    // ...but the prop and LHIK are where combat had them relative to the hand (the gun in the hand, the foregrip on it).
    CHECK(NearT(Relative(explore[7], explore[5]), Relative(combat[7], combat[5]), 1e-6));
    CHECK(NearT(Relative(explore[6], explore[5]), Relative(combat[6], combat[5]), 1e-6));
    // Bad input writes nothing.
    std::vector<Transform> untouched = before;
    CHECK(!ApplyRelative(untouched, arm, armParents, std::span<Transform const>(relative).first(2)));
    std::vector<int> const rootBone{0};
    std::vector<int> const rootParent = ParentsOf(parents, rootBone);
    CHECK(CaptureRelative(combat, rootBone, rootParent).empty());  // the root has no parent
    CHECK(!ApplyRelative(untouched, rootBone, rootParent, std::span<Transform const>(relative).first(1)));
    CHECK(CaptureRelative(combat, arm, std::span<int const>(armParents).first(3)).empty());
    for (std::size_t i = 0; i < untouched.size(); ++i) {
        CHECK(NearT(untouched[i], before[i], 0.0));
    }

    // Difference: the largest move and turn of any element.
    std::vector<Transform> moved = relative;
    moved[2].translation = moved[2].translation + Vec3{0.0, 0.0, 0.5};
    moved[4].rotation = Normalize(turn(2.0, {0.0, 0.0, 1.0}) * moved[4].rotation);
    PoseDifference const d = Difference(relative, moved);
    CHECK(NearD(d.units, 0.5, 1e-9) && NearD(d.degrees, 2.0, 1e-6));
    CHECK(std::isinf(Difference(relative, std::span<Transform const>(relative).first(3)).units));

    // StillPose: ten samples in a row within the limits of the one before.
    StillPose still;
    CHECK(still.Feed(relative, 0.011) == StillPose::State::Learning);
    for (int i = 0; i < 9; ++i) {
        CHECK(still.Feed(relative, 0.011) == StillPose::State::Learning);
    }
    CHECK(still.Feed(relative, 0.011) == StillPose::State::Still);
    CHECK(still.StillFrames() == 10 && NearT(still.Latest()[3], relative[3], 0.0));
    CHECK(still.Feed(moved, 0.011) == StillPose::State::Still);  // settled: further samples change nothing
    CHECK(NearT(still.Latest()[2], relative[2], 0.0));
    // A pose that keeps moving restarts the count; after maxSeconds the latest sample is taken anyway.
    StillPose moving({0.3, 1.5, 10, 0.1});
    for (int i = 0; i < 8; ++i) {
        CHECK(moving.Feed(i % 2 == 0 ? relative : moved, 0.011) == StillPose::State::Learning);
    }
    CHECK(moving.StillFrames() == 0 && NearD(moving.LastDifference().units, 0.5, 1e-9));
    StillPose::State state = StillPose::State::Learning;
    for (int i = 0; i < 4 && state == StillPose::State::Learning; ++i) {
        state = moving.Feed(i % 2 == 0 ? relative : moved, 0.011);
    }
    CHECK(state == StillPose::State::TimedOut && moving.Seconds() >= 0.1);
    moving.Reset();
    CHECK(moving.Current() == StillPose::State::Learning && moving.Latest().empty() && moving.StillFrames() == 0);
}

// Fingers that follow the controllers (core/ik/Fingers, research/43): a synthetic right hand, turned in component
// space, with the LE1 rig's bone names.
void TestFingers() {
    using namespace mevr::ik;
    namespace fg = mevr::ik::fingers;
    auto const turn = [](double degrees, Vec3 axis) {
        double const h = degrees * std::numbers::pi / 360.0;
        Vec3 const a = Normalize(axis);
        return Quat{a.x * std::sin(h), a.y * std::sin(h), a.z * std::sin(h), std::cos(h)};
    };
    // root(0) > wrist(1); thumb 2-4, index 5-7, middle 8-10, ring 11-13, pinky 14-16 (knuckle, joint, tip); Prop01(17) under the
    // wrist; an end bone (18) under the index tip (carried, never a joint); Camera(19) off the root.
    std::vector<std::string> const names{"Root", "RightWrist", "RightThumbFinger", "RightThumbFinger1", "RightThumbFinger2",
        "RightIndexFinger", "RightIndexFinger1", "RightIndexFinger2", "RightMiddleFinger", "RightMiddleFinger1", "RightMiddleFinger2",
        "RightRingFinger", "RightRingFinger1", "RightRingFinger2", "RightPinkFinger", "RightPinkFinger1", "RightPinkFinger2", "Prop01",
        "RightIndexFingerEnd", "Camera"};
    std::vector<int> const parents{-1, 0, 1, 2, 3, 1, 5, 6, 1, 8, 9, 1, 11, 12, 1, 14, 15, 1, 7, 0};
    fg::HandBones const bones = fg::FindHand(names, parents, 1);
    CHECK(bones.hand == 1 && bones.Found() == 5);
    CHECK((bones.fingers[fg::kThumb].joints == std::array<int, 3>{2, 3, 4}) && bones.fingers[fg::kThumb].count == 3);
    CHECK((bones.fingers[fg::kIndex].joints == std::array<int, 3>{5, 6, 7}) && bones.fingers[fg::kIndex].count == 3);
    CHECK((bones.fingers[fg::kMiddle].joints == std::array<int, 3>{8, 9, 10}));
    CHECK((bones.fingers[fg::kRing].joints == std::array<int, 3>{11, 12, 13}));
    CHECK((bones.fingers[fg::kPinky].joints == std::array<int, 3>{14, 15, 16}));
    std::array<int, fg::kMaxBones> all{};
    CHECK(bones.All(all) == 16 && all[0] == 1 && all[1] == 2 && all[4] == 5 && all[15] == 16);
    CHECK(fg::FindHand(names, parents, 17).Found() == 0);  // nothing under Prop01
    CHECK(fg::FindHand(names, parents, 42).hand == -1);
    // A joint whose parent isn't the one before ends its chain.
    std::vector<int> gap = parents;
    gap[13] = 1;  // RightRingFinger2 hangs off the wrist
    CHECK(fg::FindHand(names, gap, 1).fingers[fg::kRing].count == 2 && fg::FindHand(names, gap, 1).fingers[fg::kRing].joints[2] == -1);

    // The hand's own layout: fingers along -Z, the knuckles from the pinky (x 0) to the index (x 6), the thumb's base ahead of them
    // and toward +Y, each finger's rest pose curling slightly toward +Y: the palm faces +Y. Prop01 sits on the back of the hand.
    std::vector<Vec3> local(names.size());
    auto const finger = [&](int knuckle, double x, double restCurl) {
        local[static_cast<std::size_t>(knuckle)] = {x, 0.0, -8.0};
        local[static_cast<std::size_t>(knuckle) + 1] = {x, restCurl, -12.0};
        local[static_cast<std::size_t>(knuckle) + 2] = {x, 3.0 * restCurl, -14.5};
    };
    finger(5, 6.0, 0.3);
    finger(8, 4.0, 0.3);
    finger(11, 2.0, 0.3);
    finger(14, 0.0, 0.3);
    local[2] = {7.0, 2.5, -2.0};
    local[3] = {8.5, 3.5, -4.5};
    local[4] = {9.0, 4.0, -6.5};
    local[17] = {2.0, -1.0, -3.0};
    local[18] = {6.0, 1.2, -16.0};
    Transform const hand{turn(37.0, {0.3, 1.0, -0.2}), {120.0, -30.0, 90.0}, 1.0};
    auto const build = [&](std::vector<Vec3> const& layout, Transform const& wrist) {
        std::vector<Transform> pose(names.size());
        pose[1] = wrist;
        for (std::size_t i = 2; i < pose.size(); ++i) {
            if (i == 19) {
                pose[i] = {Quat{}, {0.0, 0.0, 50.0}, 1.0};  // the Camera bone: off the root, rigid to it
                continue;
            }
            // Bone rotations are whatever the rig had; only the positions carry the measurement.
            pose[i].rotation = Normalize(turn(5.0 * static_cast<double>(i), {1.0, 0.2, 0.1}) * wrist.rotation);
            pose[i].translation = Apply(wrist, layout[i]);
        }
        return pose;
    };
    std::vector<Transform> const pose = build(local, hand);
    auto const axes = fg::MeasureAxes(pose, bones);
    CHECK(axes.has_value());
    if (!axes) {
        return;
    }
    // The palm from the thumb's base, agreed by every finger's rest curl; the index curls about the knuckle line (+X).
    CHECK(axes->palmFromThumb && axes->palm.y > 0.99 && axes->restCurlAgree == 4 && axes->restCurlDisagree == 0);
    for (int f = 0; f < fg::kFingerCount; ++f) {
        CHECK(axes->valid[static_cast<std::size_t>(f)] && NearD(Length(axes->axis[static_cast<std::size_t>(f)]), 1.0, 1e-9));
    }
    CHECK(axes->axis[fg::kIndex].x > 0.99 && std::abs(Dot(axes->axis[fg::kIndex], axes->palm)) < 1e-6);
    CHECK(std::abs(Dot(axes->axis[fg::kThumb], Normalize(local[3] - local[2]))) < 1e-6);

    // Curl 0: nothing written, the pose untouched.
    std::vector<Transform> zero = pose;
    CHECK(fg::Apply(zero, parents, bones, *axes, fg::Curl{}, 70.0) == 0);
    for (std::size_t i = 0; i < zero.size(); ++i) {
        CHECK(NearT(zero[i], pose[i], 0.0));
    }
    // Curl 1: every joint turned 70 degrees about the finger's axis through its own origin, the thumb's 70 x kThumbScale, the
    // end bone carried with the index tip, the wrist, Prop01, Camera and the root untouched.
    fg::Curl full;
    full.finger = {1.0, 1.0, 1.0, 1.0, 1.0};
    std::vector<Transform> fist = pose;
    CHECK(fg::Apply(fist, parents, bones, *axes, full, 70.0) == 16);
    for (int bone : {0, 1, 17, 19}) {
        CHECK(NearT(fist[static_cast<std::size_t>(bone)], pose[static_cast<std::size_t>(bone)], 0.0));
    }
    for (int f = 0; f < fg::kFingerCount; ++f) {
        fg::Chain const& chain = bones.fingers[static_cast<std::size_t>(f)];
        Vec3 const axis = Rotate(hand.rotation, axes->axis[static_cast<std::size_t>(f)]);
        double const degrees = 70.0 * (f == fg::kThumb ? fg::kThumbScale : 1.0);
        int const knuckle = chain.joints[0];
        CHECK(NearV(fist[static_cast<std::size_t>(knuckle)].translation, pose[static_cast<std::size_t>(knuckle)].translation, 1e-9));
        for (int k = 0; k < chain.count; ++k) {
            int const joint = chain.joints[static_cast<std::size_t>(k)];
            Quat const expected = Normalize(fg::AboutAxis(axis, degrees * (k + 1)) * pose[static_cast<std::size_t>(joint)].rotation);
            CHECK(AngleBetween(fist[static_cast<std::size_t>(joint)].rotation, expected) < 1e-9);
        }
        // The first joint swings about the knuckle by the knuckle's turn alone.
        int const joint1 = chain.joints[1];
        Vec3 const arm = pose[static_cast<std::size_t>(joint1)].translation - pose[static_cast<std::size_t>(knuckle)].translation;
        CHECK(NearV(fist[static_cast<std::size_t>(joint1)].translation,
            pose[static_cast<std::size_t>(knuckle)].translation + Rotate(fg::AboutAxis(axis, degrees), arm), 1e-9));
    }
    CHECK(NearT(Relative(fist[18], fist[7]), Relative(pose[18], pose[7]), 1e-9));
    // Toward the palm, monotonically: the index's first joint rises over the palm plane with the curl (the tip arcs back toward
    // the knuckle plane past 3 x 70 degrees, as a real fist's does), and the tip's direction from the knuckle turns further from
    // the rest direction; a negative curl (the index lifted off a trigger) goes the other way.
    auto const tipOverPalm = [&](std::vector<Transform> const& p) {
        Vec3 const inHand = Rotate(Conjugate(hand.rotation), p[6].translation - p[5].translation);
        return Dot(inHand, axes->palm);
    };
    auto const tipAngle = [&](std::vector<Transform> const& p) {
        Vec3 const rest = pose[7].translation - pose[5].translation;
        Vec3 const now = p[7].translation - p[5].translation;
        return std::acos(std::clamp(Dot(Normalize(rest), Normalize(now)), -1.0, 1.0));
    };
    double lastOver = tipOverPalm(pose);
    double lastAngle = tipAngle(pose);
    for (double c : {0.25, 0.5, 0.75, 1.0}) {
        fg::Curl curl;
        curl.finger[fg::kIndex] = c;
        std::vector<Transform> p = pose;
        CHECK(fg::Apply(p, parents, bones, *axes, curl, 70.0) == 4);  // the index chain and its end bone
        CHECK(tipOverPalm(p) > lastOver && tipAngle(p) > lastAngle);
        lastOver = tipOverPalm(p);
        lastAngle = tipAngle(p);
        // Only the index moved.
        for (int bone : {2, 3, 4, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17}) {
            CHECK(NearT(p[static_cast<std::size_t>(bone)], pose[static_cast<std::size_t>(bone)], 0.0));
        }
    }
    fg::Curl lifted;
    lifted.finger[fg::kIndex] = -0.5;
    std::vector<Transform> off = pose;
    CHECK(fg::Apply(off, parents, bones, *axes, lifted, 70.0) == 4);
    CHECK(tipOverPalm(off) < tipOverPalm(pose));
    CHECK(AngleBetween(off[5].rotation, Normalize(fg::AboutAxis(Rotate(hand.rotation, axes->axis[fg::kIndex]), -35.0) * pose[5].rotation)) < 1e-9);
    // Straightened (the index lifted off the gun's trigger): the animated bend taken out of each joint down to the relaxed
    // bend, never past straight (a fixed negative curl bent a gun grip's finger backward, 2026-11-24).
    {
        auto const fingerLine = [](std::vector<Transform> const& p) {
            double segments = 0.0;
            for (auto const [a, b] : {std::pair{5, 6}, std::pair{6, 7}, std::pair{7, 18}}) {
                segments += Length(p[static_cast<std::size_t>(b)].translation - p[static_cast<std::size_t>(a)].translation);
            }
            return Length(p[18].translation - p[5].translation) / segments;  // 1: a straight finger
        };
        fg::Curl along;
        along.straighten[fg::kIndex] = 1.0;
        std::vector<Transform> straightened = pose;
        CHECK(fg::Apply(straightened, parents, bones, *axes, along, 70.0) == 4);
        CHECK(fingerLine(straightened) > fingerLine(pose) && fingerLine(straightened) > 0.99);
        // Already straight: a second pass leaves it be (nothing over the relaxed bend to take out).
        std::vector<Transform> again = straightened;
        fg::Apply(again, parents, bones, *axes, along, 70.0);
        for (std::size_t i = 0; i < again.size(); ++i) {
            CHECK(NearT(again[i], straightened[i], 1e-9));
        }
        // From a fist it opens to the same straight finger, not back past it.
        std::vector<Transform> fromFist = fist;
        fg::Apply(fromFist, parents, bones, *axes, along, 70.0);
        CHECK(fingerLine(fromFist) > 0.99);
        CHECK(Dot(Rotate(Conjugate(hand.rotation), fromFist[18].translation - fromFist[5].translation), axes->palm) >
              Dot(Rotate(Conjugate(hand.rotation), off[18].translation - off[5].translation), axes->palm));
        // Half of it: in between.
        fg::Curl half;
        half.straighten[fg::kIndex] = 0.5;
        std::vector<Transform> halfway = pose;
        fg::Apply(halfway, parents, bones, *axes, half, 70.0);
        CHECK(fingerLine(halfway) > fingerLine(pose) && fingerLine(halfway) < fingerLine(straightened));
        // Only the index moved.
        for (int bone : {2, 3, 4, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17}) {
            CHECK(NearT(straightened[static_cast<std::size_t>(bone)], pose[static_cast<std::size_t>(bone)], 0.0));
        }
    }
    // The thumb closes toward the middle finger's first joint; a curl past 1 is clamped.
    CHECK(Length(fist[4].translation - fist[9].translation) < Length(pose[4].translation - pose[9].translation));
    fg::Curl over;
    over.finger = {2.0, 2.0, 2.0, 2.0, 2.0};
    std::vector<Transform> clamped = pose;
    CHECK(fg::Apply(clamped, parents, bones, *axes, over, 70.0) == 16);
    for (std::size_t i = 0; i < clamped.size(); ++i) {
        CHECK(NearT(clamped[i], fist[i], 1e-9));
    }
    // Bad input writes nothing.
    std::vector<Transform> untouched = pose;
    CHECK(fg::Apply(untouched, std::span<int const>(parents).first(5), bones, *axes, full, 70.0) == 0);
    fg::HandBones noHand = bones;
    noHand.hand = -1;
    CHECK(fg::Apply(untouched, parents, noHand, *axes, full, 70.0) == 0);
    CHECK(fg::Apply(untouched, parents, bones, *axes, full, std::numeric_limits<double>::quiet_NaN()) == 0);
    for (std::size_t i = 0; i < untouched.size(); ++i) {
        CHECK(NearT(untouched[i], pose[i], 0.0));
    }

    // Without a thumb the rest pose's own curl picks the palm side; with straight fingers too, nothing does.
    fg::HandBones thumbless = bones;
    thumbless.fingers[fg::kThumb] = {};
    auto const fromCurl = fg::MeasureAxes(pose, thumbless);
    CHECK(fromCurl && !fromCurl->palmFromThumb && fromCurl->palm.y > 0.99 && !fromCurl->valid[fg::kThumb] && fromCurl->valid[fg::kIndex]);
    std::vector<Vec3> straight = local;
    for (int knuckle : {5, 8, 11, 14}) {
        straight[static_cast<std::size_t>(knuckle) + 1].y = 0.0;
        straight[static_cast<std::size_t>(knuckle) + 2].y = 0.0;
    }
    CHECK(!fg::MeasureAxes(build(straight, hand), thumbless));
    CHECK(fg::MeasureAxes(build(straight, hand), bones).has_value());  // the thumb still tells
    // A left hand, mirrored in Y: the thumb sits toward -Y and the rest curl bends that way, so the palm faces -Y and a positive
    // curl still closes the fingers toward it.
    std::vector<std::string> leftNames = names;
    for (std::string& name : leftNames) {
        if (name.rfind("Right", 0) == 0) {
            name = "Left" + name.substr(5);
        }
    }
    std::vector<Vec3> leftLocal = local;
    for (Vec3& p : leftLocal) {
        p.y = -p.y;
    }
    fg::HandBones const leftBones = fg::FindHand(leftNames, parents, 1);
    CHECK(leftBones.Found() == 5);
    std::vector<Transform> const leftPose = build(leftLocal, hand);
    auto const leftAxes = fg::MeasureAxes(leftPose, leftBones);
    CHECK(leftAxes && leftAxes->palmFromThumb && leftAxes->palm.y < -0.99 && leftAxes->axis[fg::kIndex].x < -0.99);
    if (leftAxes) {
        std::vector<Transform> leftFist = leftPose;
        CHECK(fg::Apply(leftFist, parents, leftBones, *leftAxes, full, 70.0) == 16);
        Vec3 const before = Rotate(Conjugate(hand.rotation), leftPose[6].translation - leftPose[5].translation);
        Vec3 const after = Rotate(Conjugate(hand.rotation), leftFist[6].translation - leftFist[5].translation);
        CHECK(Dot(after, leftAxes->palm) > Dot(before, leftAxes->palm) + 3.0);  // 4 units x sin 70 from a 0.3 rest curl
    }
    // AboutAxis is Rotate's right-handed turn: +90 about Z takes X to Y.
    CHECK(NearV(Rotate(fg::AboutAxis({0.0, 0.0, 1.0}, 90.0), {1.0, 0.0, 0.0}), {0.0, 1.0, 0.0}, 1e-9));

    // The curls from a controller (research/43 "Touch sensors").
    auto const curlOf = [](fg::Rule rule, double trigger, double squeeze, double triggerTouch, double thumbTouch) {
        fg::Controller c;
        c.trigger = trigger;
        c.squeeze = squeeze;
        c.triggerTouch = triggerTouch;
        c.thumbTouch = thumbTouch;
        return fg::FromController(rule, c);
    };
    auto const sameCurl = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    // No sensors: the first rules exactly (index = trigger, the rest and the thumb = grip; on the gun -0.5 x (1 - trigger)).
    {
        fg::Curl const c = curlOf(fg::Rule::Free, 0.3, 0.8, -1.0, -1.0);
        CHECK(sameCurl(c.finger[fg::kIndex], 0.3) && sameCurl(c.finger[fg::kMiddle], 0.8) && sameCurl(c.finger[fg::kRing], 0.8) &&
              sameCurl(c.finger[fg::kPinky], 0.8) && sameCurl(c.finger[fg::kThumb], 0.8));
        CHECK(sameCurl(curlOf(fg::Rule::Gun, 0.0, 1.0, -1.0, -1.0).straighten[fg::kIndex], 1.0));
        CHECK(sameCurl(curlOf(fg::Rule::Gun, 0.5, 1.0, -1.0, -1.0).straighten[fg::kIndex], 0.5));
        CHECK(sameCurl(curlOf(fg::Rule::Gun, 1.0, 1.0, -1.0, -1.0).straighten[fg::kIndex], 0.0));
        CHECK(curlOf(fg::Rule::Gun, 0.0, 1.0, -1.0, -1.0).finger[fg::kIndex] == 0.0);  // never bent past straight
        fg::Curl const gun = curlOf(fg::Rule::Gun, 0.2, 1.0, -1.0, -1.0);
        CHECK(gun.finger[fg::kThumb] == 0.0 && gun.finger[fg::kMiddle] == 0.0 && gun.finger[fg::kRing] == 0.0 && gun.finger[fg::kPinky] == 0.0);
    }
    // The trigger's sensor: lifted points, resting curls a little, the pull closes it from there; a pull counts as a touch.
    CHECK(sameCurl(curlOf(fg::Rule::Free, 0.0, 0.0, 0.0, -1.0).finger[fg::kIndex], fg::kIndexPoint));
    CHECK(sameCurl(curlOf(fg::Rule::Free, 0.0, 0.0, 1.0, -1.0).finger[fg::kIndex], fg::kIndexOnTrigger));
    CHECK(sameCurl(curlOf(fg::Rule::Free, 1.0, 0.0, 1.0, -1.0).finger[fg::kIndex], 1.0));
    CHECK(sameCurl(curlOf(fg::Rule::Free, 0.5, 0.0, 1.0, -1.0).finger[fg::kIndex], fg::kIndexOnTrigger + (1.0 - fg::kIndexOnTrigger) * 0.5));
    CHECK(sameCurl(curlOf(fg::Rule::Free, 0.5, 0.0, 0.0, -1.0).finger[fg::kIndex], fg::kIndexOnTrigger + (1.0 - fg::kIndexOnTrigger) * 0.5));
    CHECK(sameCurl(curlOf(fg::Rule::Free, 0.0, 0.0, 0.5, -1.0).finger[fg::kIndex], (fg::kIndexPoint + fg::kIndexOnTrigger) / 2.0));
    // Pointing: the grip closed, the finger off the trigger (the index straight, the other three closed).
    {
        fg::Curl const point = curlOf(fg::Rule::Free, 0.0, 1.0, 0.0, 1.0);
        CHECK(point.finger[fg::kIndex] < 0.0 && sameCurl(point.finger[fg::kMiddle], 1.0) && sameCurl(point.finger[fg::kThumb], 1.0));
    }
    // The thumb's sensor: lifted is up (a thumbs-up in a fist, open in an open hand), resting at least kThumbOnRest.
    CHECK(sameCurl(curlOf(fg::Rule::Free, 1.0, 1.0, 1.0, 0.0).finger[fg::kThumb], fg::kThumbUp));
    CHECK(sameCurl(curlOf(fg::Rule::Free, 0.0, 0.0, 0.0, 0.0).finger[fg::kThumb], fg::kThumbUp));
    CHECK(sameCurl(curlOf(fg::Rule::Free, 0.0, 0.0, 0.0, 1.0).finger[fg::kThumb], fg::kThumbOnRest));
    CHECK(sameCurl(curlOf(fg::Rule::Free, 0.0, 1.0, 0.0, 1.0).finger[fg::kThumb], 1.0));
    {
        fg::Curl const thumbsUp = curlOf(fg::Rule::Free, 1.0, 1.0, 1.0, 0.0);
        CHECK(sameCurl(thumbsUp.finger[fg::kIndex], 1.0) && sameCurl(thumbsUp.finger[fg::kPinky], 1.0) && thumbsUp.finger[fg::kThumb] < 0.0);
    }
    // On the gun with a sensor: along the frame until touched, then on the trigger as animated, whatever the pull.
    CHECK(sameCurl(curlOf(fg::Rule::Gun, 0.0, 1.0, 0.0, 0.0).straighten[fg::kIndex], 1.0));
    CHECK(sameCurl(curlOf(fg::Rule::Gun, 0.0, 1.0, 1.0, 0.0).straighten[fg::kIndex], 0.0));
    CHECK(sameCurl(curlOf(fg::Rule::Gun, 0.0, 1.0, 0.5, 0.0).straighten[fg::kIndex], 0.5));
    CHECK(sameCurl(curlOf(fg::Rule::Gun, 0.6, 1.0, 0.0, 0.0).straighten[fg::kIndex], 0.0));  // pulled, the sensor late: on it
    CHECK(curlOf(fg::Rule::Gun, 0.0, 1.0, 0.0, 0.0).finger[fg::kThumb] == 0.0);    // the thumb keeps the animated grip
    // Out-of-range inputs are clamped.
    CHECK(sameCurl(curlOf(fg::Rule::Free, 2.0, -1.0, 3.0, 5.0).finger[fg::kIndex], 1.0));
    CHECK(sameCurl(curlOf(fg::Rule::Free, 2.0, -1.0, 3.0, 5.0).finger[fg::kMiddle], 0.0));
    // The touch eases in and out over kTouchBlendS; a hand that had no sensor starts where the touch is.
    CHECK(fg::EaseTouch(-1.0, true, 0.0) == 1.0 && fg::EaseTouch(-1.0, false, 0.0) == 0.0);
    CHECK(sameCurl(fg::EaseTouch(0.0, true, fg::kTouchBlendS / 2.0), 0.5));
    CHECK(sameCurl(fg::EaseTouch(0.5, false, fg::kTouchBlendS / 4.0), 0.25));
    CHECK(fg::EaseTouch(0.9, true, 1.0) == 1.0 && fg::EaseTouch(0.1, false, 1.0) == 0.0);
    CHECK(fg::EaseTouch(0.4, true, -1.0) == 0.4);  // no time, no change
}

// tests/InstallTests.cpp: the installer's logic (research/33).
void RunInstallTests(int& failures);
// tests/ReportTests.cpp: "Report a problem" (install/Report, research/33 section 8).
void RunReportTests(int& failures);
// tests/ReflectTests.cpp: our UE3 reflection layer (src/ue3, research/34).
int RunReflectTests();
int RunBreadcrumbTests();
int RunExeTests();
// tests/GfxTests.cpp: the game's own UI art: the GFx reader, rasterizer and TrueType fonts (core/gfx, research/57 section 5).
int RunGfxTests();
int RunPowerWheelTests();
// tests/BioticGestureTests.cpp: biotics by gesture (core/vr/BioticGestures, research/88).
int RunBioticGestureTests();
// tests/BioticHapticsTests.cpp: the biotic hand's haptics (core/vr/BioticHaptics, research/88 section 13).
int RunBioticHapticsTests();
int RunVfxDashTests();
// tests/VfxBoltTests.cpp: the bolt kit (core/vr/VfxBolt, research/86 section 10).
int RunVfxBoltTests();
// tests/PowerArcTests.cpp: the bolt's way round cover (core/vr/PowerArc, research/86 section 10.10).
int RunPowerArcTests();
// tests/GunSeatTests.cpp: a gun the player mans (core/vr/GunSeat, research/le3-mounted-guns.md).
int RunGunSeatTests();
// tests/MechArmsTests.cpp: a machine's arms on the player's hands (core/ik/MechArms, research/135 section 4).
int RunMechArmsTests();
// tests/TargetLaserTests.cpp: the Reaper fight's two easing numbers (core/vr/TargetLaser, research/136).
int RunTargetLaserTests();
// tests/GunGripsTests.cpp: a mounted gun swung by the hands on its grips (core/vr/GunGrips, research/le3-mounted-guns.md section 8).
int RunGunGripsTests();
// tests/GunHoldTests.cpp: the weapon sight picture's fixed grip (core/vr/GunHold, research/126).
int RunGunHoldTests();
// tests/BodyHeadingTests.cpp: which way the body faces, for the 3D screen and the dialogue wheel (core/vr/BodyHeading).
int RunBodyHeadingTests();
// tests/MetricStereoSequelTests.cpp: life-size stereo on the sequels (research/30 section 9).
int RunMetricStereoSequelTests();
// tests/VoiceMenuTests.cpp: the main menu's Voice page (research/54 "The menu's Voice page").
int RunVoiceMenuTests();
// tests/HeadsetTourTests.cpp: the headset tour's stop and answer files and the menu's Tour rows (research/113).
int RunHeadsetTourTests();
int RunSquadPlaceTests();
// tests/SquadPowerWheelTests.cpp: the squad's power wheel at the right hand (core/vr/SquadPowerWheel).
int RunSquadPowerWheelTests();
int RunArmOverlayTests();
int RunArmShellTests();
int RunBodyScaleTests();
// tests/EyesInBodyTests.cpp: the eyes inside the body (core/ik/TorsoPose's crouch, research/29).
int RunEyesInBodyTests();
// tests/HeadDriveTests.cpp: the player's head drives Shepard in a held scene (cw::StepHeadDrive, ik::kHeadDriveBendDegrees).
int RunHeadDriveTests();
// tests/KnockdownTests.cpp: a knockdown on foot hides the body under a dip (core/vr/Knockdown, research/76 section 9.2).
int RunKnockdownTests();
// tests/HitReactionTests.cpp: the game's hit flinch refused in VR first person (core/vr/HitReaction, research/92).
int RunHitReactionTests();
// tests/SceneHandsTests.cpp: the scene's hands retargeted onto the driven head (core/ik/SceneHands).
int RunSceneHandsTests();
// tests/BasePoseTests.cpp: the player's base pose (core/ik/BasePose, research/76).
int RunBasePoseTests();
// tests/SeatedBodyTests.cpp: one seated body for the Mako and every seat (core/ik/SeatedBody, research/76 section 12).
int RunSeatedBodyTests();
// tests/SteppingTests.cpp: procedural stepping legs (core/ik/Stepping, research/79).
int RunSteppingTests();
// tests/SceneActionTests.cpp: scene actions, the table and one drink's phases (core/vr/SceneAction, research/75).
int RunSceneActionTests();
// tests/CrouchAnchorTests.cpp: the crouch that went third person (core/ik/BodyFollow's FirstPersonAnchor, research/29).
int RunCrouchAnchorTests();
// tests/ReplayFloorTests.cpp: a replay drives the floor sample (vr::recording::ReplayedFloor, the format's version 2).
int RunReplayFloorTests();
int RunBodySlotsSeatedTests();
int RunBodySlotsSmgTests();
// tests/HolsterGrabBufferTests.cpp: the holsters' grab buffer (core/ik/BodySlots, research/19 section 14).
int RunHolsterGrabBufferTests();
// tests/HeavyBackGrabTests.cpp: the heavy weapon off the back with both hands (core/ik/BodySlots BackGrab).
int RunHeavyBackGrabTests();
// tests/HeavyLootTests.cpp: ME3's heavy weapon as loot (core/ik/HeavyLoot).
int RunHeavyLootTests();
int RunFloorLockTests();
int RunReloadGestureTests();
int RunManualCalibrationTests();
int RunCalibrationFileTests();
int RunSettingsFileTests();
int RunCalibrationWeaponTests();
int RunCameraDiagnosticTests();
int RunLandmarkTests();
// tests/ScriptMatchTests.cpp: Thespian mode's matcher (core/voice/ScriptMatch, research/70).
int RunScriptMatchTests();
// tests/ThespianTests.cpp: Thespian mode's turn rules (core/vr/Thespian, research/70).
int RunThespianTests();
// tests/TraversalTests.cpp: the vault's double A, its record, view and cue (core/vr/Traversal, research/le2-traversal.md).
int RunTraversalTests();
int RunGoalStepTests();
// tests/HammerheadScopeTests.cpp: the Hammerhead's gun-camera zoom (core/vr/HammerheadScope).
int RunHammerheadScopeTests();
// tests/HandContactTests.cpp: the hand stopped at other characters' bodies (core/ik/HandContact, research/73).
int RunHandContactTests();
// tests/ContactShapesTests.cpp: the hands' shapes fitted to each model (core/ik/ContactShapes, research/104).
int RunContactShapesTests();
int RunGunHandTests();
int RunForearmTwistTests();
// tests/HairChainTests.cpp: hair on simulated bone chains (core/ik/HairChain, docs/trilogy-hair-plan.md).
int RunClipTests();
int RunLocomotionTests();
int RunStanceTests();
int RunSquadGazeTests();
int RunBodySpheresTests();
int RunBodyStandInTests();
int RunClubBoostTests();
int RunHairChainTests();
int RunJiggleTests();
// tests/GameMenuBackOutTests.cpp: backing out of ME3's screens one B each (vr::game_menu::StepBackOut, lane OMX).
int RunGameMenuBackOutTests();
// tests/GameMenuLeaveTests.cpp: our menu's Leave entry on ME2 and ME3 (vr::game_menu Leave, offers; research/28 "Leave").
int RunGameMenuLeaveTests();
int RunTraversalPresentationTests();
int RunRendererRequestTests();
int RunHostServicesTests();
int RunMenuBodyHoldTests();
int RunPostureOwnershipTests();
int RunGfxTransformProbeTests();
int RunMeleeTests();
int RunScreenMatrixTests();
// tests/DepthLayerTests.cpp: per-eye depth for the projection layer (core/vr/DepthLayer, research/78).
int RunDepthLayerTests();
// tests/FlareWindowTests.cpp: lens flares in life-size stereo's mode 2 (research/30 section 9.6).
int RunFlareWindowTests();
// tests/VideoMemoryTests.cpp: the `video memory:` lines, a reading and a 10 s window (core/d3d11/VideoMemory, research/78).
int RunVideoMemoryTests();
// tests/OtherEyeWedgeTests.cpp: one Draw's blind wedge, an occlusion box only the replayed eye sees (research/37).
int RunOtherEyeWedgeTests();
// tests/HeldVisibilityTests.cpp: an eye render's flood of new Umbra instances cut to what it held (research/125 7d).
int RunHeldVisibilityTests();
// tests/ConversationWorldTests.cpp: conversations in the world (research/59).
int RunConversationWorldTests();
// tests/ConversationExitTests.cpp: people leaving a first-person conversation (research/conversation-exits.md).
int RunConversationExitTests();
// tests/InertialTests.cpp, tests/SceneContinuityTests.cpp: a scene's people never pop (lane POSE1; core/ik/Inertial,
// core/vr/SceneContinuity).
int RunInertialTests();
int RunSceneContinuityTests();
// tests/ContinuityLe1Tests.cpp: what ME1's continuity adapter takes from the core (lane ME1CONT; cw::StepPlaceGlide, cw::InViewCone).
int RunContinuityLe1Tests();
// tests/SceneTrailRingTests.cpp: the scene-trail ring, kept on development machines only (lane CENSUS1; core/vr/SceneTrailRing).
int RunSceneTrailRingTests();
// tests/StageOnceTests.cpp: one place per person for a first-person conversation (lane STAGE1; core/vr/StageOnce).
int RunStageOnceTests();
// tests/SceneIntentTests.cpp: who can turn, whom a look is owed to, where a face ends up (core/vr/SceneIntent, research/117).
int RunSceneIntentTests();
// tests/WalkInTests.cpp: a line's walk-in carried to the scene's mark, stood, or played as made out of sight (research/110).
int RunWalkInTests();
// tests/WalkGuardTests.cpp: the walk's guard and audit, one for the three games, and the ledge fix (lane WALK2; core/vr/WalkGuard).
int RunWalkGuardTests();
// tests/SoundPlaceTests.cpp: where sounds come from on foot (research/69 A1).
int RunSoundPlaceTests();
int RunGuiEventsTests();
int RunI18nTests();
int RunOmniPadTests();
int RunTableReturnTests();
int RunWorldUiReturnTests();
int RunOmniRailMotionTests();
// tests/PerformanceModesTests.cpp: Display's Performance row (research/60).
int RunPerformanceModesTests();
int RunQuestPacingTests();
int RunVrCoverTests();
int RunScriptedCoverTests();
// tests/CooldownSharingTests.cpp: ME3's narrowed SetSharedCooldown, individual cooldowns (core/vr/CooldownSharing, research/107).
int RunCooldownSharingTests();
int RunBioticGodTests();
int RunSquadPhrasingTests();
int RunVoiceTests();
int RunCockpitPanelTests();
// tests/SwapchainBudgetTests.cpp: which swapchains are freed when the runtime refuses one (core/vr/SwapchainBudget).
int RunSwapchainBudgetTests();
// tests/ReplayStateShadowTests.cpp: which recorded sets repeat the recording's state (core/vr/ReplayStateShadow, research/118).
int RunReplayStateShadowTests();

// core/vr/PowerWheel: the hand's power wheel (research/55, the concept of 2026-11-04).
void TestPowerWheel() {
    namespace pw = mevr::vr::power_wheel;
    auto approx = [](float a, float b, float tolerance = 0.05f) { return std::abs(a - b) <= tolerance; };

    // Six entries: the concept's arc of 253 degrees, from the left (184) clockwise to the bottom (-69), the gap toward
    // the forearm at the bottom left.
    std::vector<float> const six = pw::Angles(6);
    CHECK(six.size() == 6);
    CHECK(approx(six[0], -176.0f) && approx(six[1], 133.4f) && approx(six[2], 82.8f) && approx(six[3], 32.2f) &&
          approx(six[4], -18.4f) && approx(six[5], -69.0f));
    CHECK(approx(pw::StepDeg(6), 50.6f));
    // Fewer entries keep 52 degrees, centred opposite the gap; one sits there.
    std::vector<float> const three = pw::Angles(3);
    CHECK(approx(three[0], 109.5f) && approx(three[1], 57.5f) && approx(three[2], 5.5f));
    CHECK(pw::Angles(1).size() == 1 && approx(pw::Angles(1)[0], 57.5f));
    CHECK(pw::Angles(0).empty());
    // More entries close the gap down to 34 degrees apart; past a full ring they share it.
    CHECK(approx(pw::StepDeg(10), 34.0f));
    CHECK(approx(pw::StepDeg(12), 30.0f));
    // Tiles narrow so neighbours keep their spacing.
    pw::TileSettings tile;
    CHECK(approx(pw::HalfWidthDeg(6, tile), tile.halfWidthDeg));
    CHECK(approx(pw::HalfWidthDeg(12, tile), 12.5f));

    // A tile's outline: inside its ring and its sides, the corners cut, symmetric about its middle.
    tile.halfWidthDeg = 20.0f;
    pw::Strip const strip = pw::TileStrip(90.0f, tile);
    CHECK(strip.outer.size() == strip.inner.size() && strip.outer.size() > static_cast<std::size_t>(tile.arcSegments));
    bool inRing = true;
    bool inSides = true;
    for (std::size_t i = 0; i < strip.outer.size(); ++i) {
        for (pw::Vec2 p : {strip.outer[i], strip.inner[i]}) {
            float const r = std::hypot(p.x, p.y);
            float const a = std::atan2(p.y, p.x) * 180.0f / std::numbers::pi_v<float>;
            inRing = inRing && r >= tile.innerRadius - 0.01f && r <= tile.outerRadius + 0.01f;
            inSides = inSides && std::abs(a - 90.0f) <= tile.halfWidthDeg + 0.01f;
        }
    }
    CHECK(inRing && inSides);
    pw::Vec2 const firstOuter = strip.outer.front();
    pw::Vec2 const lastOuter = strip.outer.back();
    CHECK(approx(firstOuter.x, -lastOuter.x, 0.01f) && approx(firstOuter.y, lastOuter.y, 0.01f));
    CHECK(approx(std::hypot(lastOuter.x, lastOuter.y), tile.outerRadius - tile.outerChamfer, 0.05f));
    pw::Vec2 const top = strip.outer[strip.outer.size() / 2];
    CHECK(approx(top.x, 0.0f, 0.01f) && approx(top.y, tile.outerRadius, 0.01f));
    CHECK(pw::Outline(strip).size() == 2 * strip.outer.size());
    // The concept's straight inner edge: a chord at innerRadius from the centre, the cut ending on the side.
    {
        bool straight = true;
        for (pw::Vec2 p : strip.inner) {
            straight = straight && (std::abs(p.y - tile.innerRadius) < 0.01f || std::abs(p.x) > tile.innerRadius * std::tan(tile.halfWidthDeg * std::numbers::pi_v<float> / 180.0f) - tile.innerChamfer - 0.01f);
        }
        CHECK(straight);
        float const corner = tile.innerRadius / std::cos(tile.halfWidthDeg * std::numbers::pi_v<float> / 180.0f);
        CHECK(approx(std::hypot(strip.inner.back().x, strip.inner.back().y), corner + tile.innerChamfer, 0.05f));
    }
    // An arc for the inner edge instead.
    {
        pw::TileSettings arc = tile;
        arc.straightInner = false;
        pw::Strip const arcStrip = pw::TileStrip(90.0f, arc);
        CHECK(approx(std::hypot(arcStrip.inner[arcStrip.inner.size() / 2].x, arcStrip.inner[arcStrip.inner.size() / 2].y), arc.innerRadius, 0.01f));
        CHECK(approx(std::hypot(arcStrip.inner.back().x, arcStrip.inner.back().y), arc.innerRadius + arc.innerChamfer, 0.05f));
    }
    // Grown about its middle and pushed out: the middle moves out by the push.
    pw::Strip const grown = pw::Transformed(strip, 90.0f, 300.0f, 1.1f, 10.0f);
    CHECK(approx(grown.outer[strip.outer.size() / 2].y, 300.0f + (tile.outerRadius - 300.0f) * 1.1f + 10.0f, 0.05f));

    // The pick: the nearest direction past the dead zone; inside it the current stays; a border needs keepDeg more.
    CHECK(pw::Pick({0.0f, 0.01f}, six, -1) == -1);
    CHECK(pw::Pick({0.0f, 0.01f}, six, 3) == 3);
    CHECK(pw::Pick({0.0f, 0.05f}, six, -1) == 2);   // straight up: 82.8
    CHECK(pw::Pick({-0.05f, 0.0f}, six, -1) == 0);  // left: -176
    float const border = (six[2] + six[3]) * 0.5f;  // halfway between 82.8 and 32.2
    auto at = [](float deg) {
        return pw::Vec2{0.05f * std::cos(deg * std::numbers::pi_v<float> / 180.0f), 0.05f * std::sin(deg * std::numbers::pi_v<float> / 180.0f)};
    };
    CHECK(pw::Pick(at(border - 2.0f), six, 2) == 2);   // a little past the border: kept
    CHECK(pw::Pick(at(border - 8.0f), six, 2) == 3);   // well past it: taken
    CHECK(pw::Pick(at(-120.0f), six, -1) == 5);        // into the gap, nearer the bottom end
    CHECK(pw::Pick(at(-140.0f), six, -1) == 0);        // nearer the left end
    CHECK(pw::Pick(at(90.0f), {}, -1) == -1);
    CHECK(approx(pw::AngleDiff(-170.0f, 170.0f), 20.0f) && approx(pw::AngleDiff(170.0f, -170.0f), -20.0f));
}

// core/Ini: the one reader of our settings file, as Win32's profile API reads it.
void TestIni() {
    namespace ini = mevr::ini;
    // Case-insensitive names, the first occurrence wins (a repeated section is ignored as a whole), comments skipped.
    std::string const text = "\xEF\xBB\xBF[Hands]\r\n; note\r\ndrawRate = 3\r\nDRAWRATE = 6\r\n  handPitch=-4.5 \r\n"
                             "[hands]\r\nleanM = 0.4\r\n[Sights]\r\n#c\r\neyeBox = 6\r\nbroken\r\n";
    ini::File const file = ini::Parse(text);
    CHECK(file.size() == 2);
    CHECK(ini::Get(file, "HANDS", "drawrate") == std::optional<std::string>("3"));
    CHECK(ini::GetNumber(file, "Hands", "HandPitch") == std::optional<double>(-4.5));
    CHECK(!ini::Get(file, "Hands", "leanM"));  // in the repeated [hands]: Win32 doesn't see it
    CHECK(ini::Get(file, "sights", "EYEBOX") == std::optional<std::string>("6"));
    CHECK(file.find("Hands") != file.end() && file.find("Hands")->second.count("drawRate") == 1);
    // The BOM doesn't hide the first section.
    CHECK(ini::Parse("\xEF\xBB\xBF[Comfort]\nturn=snap\n").count("comfort") == 1);
    // Encodings.
    CHECK(ini::Detect("\xEF\xBB\xBF[a]") == ini::Encoding::Utf8Bom);
    CHECK(ini::Detect("[a]\nb=1") == ini::Encoding::Narrow);
    std::string const utf16le("\xFF\xFE[\0H\0]\0\n\0k\0=\0" "\x34\0", 16);
    CHECK(ini::Detect(utf16le) == ini::Encoding::Utf16Le);
    CHECK(ini::IsUtf16(ini::Detect(std::string("[\0H\0]\0", 6))));
    CHECK(ini::Decode(utf16le, ini::Encoding::Utf16Le) == "[H]\nk=4");
    CHECK(ini::GetNumber(ini::Parse(ini::Decode(utf16le, ini::Encoding::Utf16Le)), "h", "K") == std::optional<double>(4.0));
    std::string const utf16be("\xFE\xFF\0[\0x\0]\x04\x1F", 10);  // "[x]" and U+041F (Cyrillic)
    CHECK(ini::Decode(utf16be, ini::Encoding::Utf16Be) == "[x]\xD0\x9F");
    // Numbers: no locale, a leading '+', trailing text, nothing.
    CHECK(ini::Number("0.5") == std::optional<double>(0.5));
    CHECK(ini::Number(" +2 ") == std::optional<double>(2.0));
    CHECK(ini::Number("1.25 ; note") == std::optional<double>(1.25));
    CHECK(!ini::Number("") && !ini::Number("abc") && !ini::Number("inf"));
    CHECK(ini::Fixed(0.5, 2) == "0.50" && ini::Fixed(-0.001, 2) == "0.00" && ini::Fixed(-1.26, 1) == "-1.3");
    // Paths outside the ANSI code page as UTF-8.
    CHECK(ini::Utf8(std::filesystem::path(L"C:\\\x0418\x0433\x0440\x044B\\\x6E38\x620F")) ==
          "C:\\\xD0\x98\xD0\xB3\xD1\x80\xD1\x8B\\\xE6\xB8\xB8\xE6\x88\x8F");
    // ParseSection (the host's GetPrivateProfileSection output) shares it: the first key wins.
    CHECK(mevr::vr::menu_settings::ParseSection("a=1\nA=2\n").at("a") == "1");
}

void TestScreenReticle() {
    namespace sr = mevr::vr::screen_reticle;
    // No weapon/aim-ray input: holstered, tracking lost, gunner and cockpit controls share the rule.
    for (int mode = 0; mode <= 4; ++mode) {
        for (int reticule = 0; reticule < 10; ++reticule) {
            CHECK(sr::Hide(true, mode, reticule) == (reticule != 2));
            CHECK(!sr::Hide(false, mode, reticule));  // VR off, hand reticle off, or expired host frame
        }
        CHECK(!sr::Hide(true, mode, -1));  // unresolved: preserve a possible native scope
        CHECK(!sr::Hide(true, mode, 255));
    }
    for (int mode : {-1, 5, 6, 7, 8, 9, 10, 255}) {
        CHECK(!sr::Hide(true, mode, 6));  // conversation, cinematic, GUI, galaxy and unknown
    }
    CHECK(sr::AimCaptureActive(false));  // manual probe, or enter/re-enter
    CHECK(!sr::AimCaptureActive(true));  // leave/disable: never follow the head on foot
}

// Saved pause state must never leak into the next world, including a failed restore followed by retry.
// Shepard posed by us while a pause stops the game posing him (ME3), never while the game does it itself (ME1, ME2).
void TestPausedBody() {
    namespace pb = mevr::vr::paused_body;
    pb::State s;
    std::uint64_t writes = 100;
    // Not paused: the game poses him each tick, or not at all (out of view): never ours.
    for (int i = 0; i < 5; ++i) CHECK(!pb::Step(s, false, true, ++writes));
    for (int i = 0; i < 5; ++i) CHECK(!pb::Step(s, false, true, writes));
    // ME1 and ME2 paused: the game goes on posing him.
    for (int i = 0; i < 5; ++i) CHECK(!pb::Step(s, true, true, ++writes));
    // ME3 paused: nothing written for two ticks, then ours each tick; our own writes don't count as the game's.
    CHECK(!pb::Step(s, true, true, writes));
    for (int i = 0; i < 5; ++i) {
        CHECK(pb::Step(s, true, true, writes));
        pb::Posed(s, ++writes);
    }
    // The game poses him again, still paused, then stops again.
    CHECK(!pb::Step(s, true, true, ++writes));
    CHECK(!pb::Step(s, true, true, writes));
    CHECK(pb::Step(s, true, true, writes));
    // The pause ends, or the hands aren't driven: at once.
    CHECK(!pb::Step(s, false, true, writes));
    CHECK(!pb::Step(s, true, false, writes));
    CHECK(!s.posing && s.still == 0);
}

void TestPauseOwner() {
    mevr::vr::PauseOwner owner;
    unsigned calls = 0;
    CHECK(!owner.Acquire(0, false, [&](std::uintptr_t) { ++calls; return true; }));
    CHECK(calls == 0 && owner.Owner() == 0);
    CHECK(!owner.Acquire(1, false, [&](std::uintptr_t) { ++calls; return false; }));
    CHECK(calls == 1 && owner.Owner() == 0); // native pause refused: nothing to restore
    CHECK(owner.Acquire(1, false, [&](std::uintptr_t world) { CHECK(world == 1); ++calls; return true; }));
    CHECK(!owner.Acquire(2, true, [&](std::uintptr_t) { ++calls; return true; }));
    CHECK(calls == 2 && owner.Owner() == 1); // never overwrite a pending original owner
    CHECK(!owner.Release([](std::uintptr_t, bool) { return false; }));
    CHECK(!owner.Acquire(2, true, [&](std::uintptr_t) { ++calls; return true; }));
    CHECK(calls == 2 && owner.Owner() == 1); // failed native restore retains original value
    CHECK(owner.Release([](std::uintptr_t world, bool previous) { CHECK(world == 1 && !previous); return true; }));
    CHECK(owner.Owner() == 0);
    bool oldWorld = true, newWorld = true;
    owner.Capture(1, false);
    CHECK(owner.Release([&](std::uintptr_t world, bool previous) {
        CHECK(world == 1); oldWorld = previous; return true;
    }));
    CHECK(!oldWorld && newWorld && owner.Owner() == 0);
    owner.Capture(2, true); // an existing pause must survive our menu closing
    CHECK(!owner.Release([](std::uintptr_t world, bool previous) { CHECK(world == 2 && previous); return false; }));
    CHECK(owner.Owner() == 2);
    CHECK(owner.Release([&](std::uintptr_t world, bool previous) {
        CHECK(world == 2); newWorld = previous; return true;
    }));
    CHECK(newWorld && owner.Owner() == 0);
    owner.Capture(1, false);
    CHECK(owner.Release([](std::uintptr_t, bool) { return true; })); // destroyed owner: no write to its successor
    CHECK(newWorld && owner.Owner() == 0);
}

int main() {
    TestScreenReticle();
    TestIni();
    TestPowerWheel();
    RunInstallTests(gFailures);
    RunReportTests(gFailures);
    gFailures += RunReflectTests();
    gFailures += RunBreadcrumbTests();
    gFailures += RunExeTests();
    gFailures += RunGfxTests();
    gFailures += RunPowerWheelTests();
    gFailures += RunBioticGestureTests();
    gFailures += RunBioticHapticsTests();
    gFailures += RunVfxDashTests();
    gFailures += RunVfxBoltTests();
    gFailures += RunPowerArcTests();
    gFailures += RunGunSeatTests();
    gFailures += RunMechArmsTests();
    gFailures += RunTargetLaserTests();
    gFailures += RunGunGripsTests();
    gFailures += RunGunHoldTests();
    gFailures += RunBodyHeadingTests();
    gFailures += RunMetricStereoSequelTests();
    gFailures += RunVoiceMenuTests();
    gFailures += RunHeadsetTourTests();
    gFailures += RunSquadPlaceTests();
    gFailures += RunSquadPowerWheelTests();
    gFailures += RunArmOverlayTests();
    gFailures += RunArmShellTests();
    gFailures += RunBodyScaleTests();
    gFailures += RunEyesInBodyTests();
    gFailures += RunHeadDriveTests();
    gFailures += RunKnockdownTests();
    gFailures += RunHitReactionTests();
    gFailures += RunSceneHandsTests();
    gFailures += RunBasePoseTests();
    gFailures += RunSeatedBodyTests();
    gFailures += RunSteppingTests();
    gFailures += RunSceneActionTests();
    gFailures += RunCrouchAnchorTests();
    gFailures += RunReplayFloorTests();
    gFailures += RunBodySlotsSeatedTests();
    gFailures += RunBodySlotsSmgTests();
    gFailures += RunHolsterGrabBufferTests();
    gFailures += RunHeavyBackGrabTests();
    gFailures += RunHeavyLootTests();
    gFailures += RunFloorLockTests();
    gFailures += RunReloadGestureTests();
    gFailures += RunManualCalibrationTests();
    gFailures += RunCalibrationFileTests();
    gFailures += RunSettingsFileTests();
    gFailures += RunCalibrationWeaponTests();
    gFailures += RunCameraDiagnosticTests();
    gFailures += RunLandmarkTests();
    gFailures += RunScriptMatchTests();
    gFailures += RunThespianTests();
    gFailures += RunTraversalTests();
    gFailures += RunGoalStepTests();
    gFailures += RunHandContactTests();
    gFailures += RunContactShapesTests();
    gFailures += RunGunHandTests();
    gFailures += RunForearmTwistTests();
    gFailures += RunClipTests();
    gFailures += RunLocomotionTests();
    gFailures += RunStanceTests();
    gFailures += RunSquadGazeTests();
    gFailures += RunBodySpheresTests();
    gFailures += RunBodyStandInTests();
    gFailures += RunHammerheadScopeTests();
    gFailures += RunClubBoostTests();
    gFailures += RunHairChainTests();
    gFailures += RunJiggleTests();
    gFailures += RunGameMenuBackOutTests();
    gFailures += RunGameMenuLeaveTests();
    gFailures += RunTraversalPresentationTests();
    gFailures += RunRendererRequestTests();
    gFailures += RunHostServicesTests();
    gFailures += RunMenuBodyHoldTests();
    gFailures += RunPostureOwnershipTests();
    gFailures += RunGfxTransformProbeTests();
    gFailures += RunMeleeTests();
    gFailures += RunScreenMatrixTests();
    gFailures += RunDepthLayerTests();
    gFailures += RunFlareWindowTests();
    gFailures += RunVideoMemoryTests();
    gFailures += RunOtherEyeWedgeTests();
    gFailures += RunHeldVisibilityTests();
    gFailures += RunConversationWorldTests();
    gFailures += RunConversationExitTests();
    gFailures += RunInertialTests();
    gFailures += RunSceneContinuityTests();
    gFailures += RunContinuityLe1Tests();
    gFailures += RunSceneTrailRingTests();
    gFailures += RunStageOnceTests();
    gFailures += RunSceneIntentTests();
    gFailures += RunWalkInTests();
    gFailures += RunWalkGuardTests();
    gFailures += RunSoundPlaceTests();
    gFailures += RunGuiEventsTests();
    gFailures += RunI18nTests();
    gFailures += RunOmniPadTests();
    gFailures += RunTableReturnTests();
    gFailures += RunWorldUiReturnTests();
    gFailures += RunOmniRailMotionTests();
    gFailures += RunPerformanceModesTests();
    gFailures += RunQuestPacingTests();
    gFailures += RunVrCoverTests();
    gFailures += RunScriptedCoverTests();
    gFailures += RunCooldownSharingTests();
    gFailures += RunBioticGodTests();
    gFailures += RunSquadPhrasingTests();
    gFailures += RunVoiceTests();
    gFailures += RunCockpitPanelTests();
    gFailures += RunSwapchainBudgetTests();
    gFailures += RunReplayStateShadowTests();
    TestUpscale();
    TestMakoGunner();
    TestCockpitHazard();
    TestComfort();
    TestCombatStance();
    TestSprint();
    TestPoseGraft();
    TestFingers();
    TestMetricStereo();
    TestMenuSettings();
    TestCalibration();
    TestViewLevel();
    TestAimAssist();
    TestRecenterTilt();
    TestTriggerOwner();
    TestTriggerRoute();
    TestSupportZone();
    TestReachWeight();
    TestSightAssist();
    TestSightPullReachesRelief();
    TestAds();
    TestInteractLabel();
    TestMakoControls();
    TestHudPieces();
    TestSightSettings();
    TestSightGameOptics();
    TestScopeArt();
    TestSightGeometry();
    TestScopeMapping();
    TestSightShots();
    TestSightVirtualEyepiece();
    TestSightWindow();
    TestScopeCapture();
    TestSceneCaptureScope();
    TestSpectator();
    TestGalaxyMap();
    TestGalaxyRay();
    TestGalaxyHologram();
    TestOmniRail();
    TestWorldUi();
    TestCineScreen();
    TestPresentationHold();
    TestTransitionFade();
    TestDevChannelsAndDiskBudget();
    TestBoneNames();
    TestIk();
    TestRigid();
    TestOrientation();
    TestArmChains();
    TestArmPose();
    TestArmStretch();
    TestTorsoPose();
    TestCameraHook();
    TestBodyFollow();
    TestIdleSway();
    TestArmLength();
    TestReachScale();
    TestHandTargetsOrigin();
    TestViewSync();
    TestXrToUnreal();
    TestHeadSim();
    TestOffsets();
    TestTrackingFrame();
    TestToTracking();
    TestHandFrame();
    TestHandForBarrel();
    TestGunHold();
    TestGamepad();
    TestSupportGrip();
    TestRightGripFree();
    TestRightGripHolds();
    TestRbFromStickClick();
    TestRecenterFromStickClick();
    TestStickChord();
    TestStickChordFirst();
    TestGameMenuRequest();
    TestPauseOwner();
    TestPausedBody();
    TestSquadContext();
    TestSquadGesture();
    TestSquadParser();
    TestSquadStanding();
    TestSquadRetreat();
    TestCloseLatch();
    TestClickGate();
    TestLeftGripReport();
    TestSquadPointing();
    TestWheelPanelPlacement();
    TestNativeWheelGeometry();
    TestNativeWheelMachine();
    TestNativeWheelPad();
    TestWheelCrop();
    TestThrowVelocity();
    TestThrowGrip();
    TestGrenadeMachine();
    TestVent();
    TestVentRack();
    TestGunKick();
    TestSwing();
    TestArcPoints();
    TestFaceButtonsOff();
    TestReloadY();
    TestSquadPowersPad();
    TestBodySlotGeometry();
    TestBodySlotMachine();
    TestBodySlotHolding();
    TestContactHaptics();
    TestStandingHeight();
    TestCrouchFraction();
    TestCrouchDetector();
    TestCrouchArbiter();
    TestHapticChannel();
    TestTwoHand();
    TestOverlayPlacement();
    TestMenuPointer();
    TestGamePointer();
    TestWorldPanel();
    TestPoseRecording();
    TestImageConvert();
    TestColour();
    TestTonemap();
    TestColourStrip();
    TestLayerComposite();
    TestTestRequest();
    TestFrameProbe();
    TestRecentFrames();
    TestFakeHeadset();
    TestPng();
    mevr::tests::RemoveTempRoot();
    if (gFailures == 0) {
        std::printf("all tests passed\n");
    }
    return gFailures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
