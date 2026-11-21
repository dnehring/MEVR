// SPDX-License-Identifier: MIT
// The scene's hands retargeted onto a body the player's head drives (core/ik/SceneHands; research/le2-conversations-in-world.md
// section 14). The drink's shape, in component units (x forward, y right, z up): the scene's animation leans Shepard's head
// 1 m forward and down onto a bar while the head drive keeps it at the player's eyes; his hand picks a glass off the bar and
// brings it to his (animated) mouth. Retargeted, the glass stands where the bar has it while the hand is away from the face,
// lands at the DRIVEN mouth for the sip, the blend between is continuous, and no goal is ever past the arm's length.

#include "core/ik/Ik.hpp"
#include "core/ik/Rigid.hpp"
#include "core/ik/SceneHands.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/SceneHandsTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

using namespace mevr::ik;
namespace sh = mevr::ik::scene_hands;

Quat AxisAngle(Vec3 axis, double degrees) {
    axis = Normalize(axis);
    double const half = degrees * std::numbers::pi / 360.0;
    double const s = std::sin(half);
    return Normalize(Quat{axis.x * s, axis.y * s, axis.z * s, std::cos(half)});
}

// The drink's scene: the animated head leaned 1 m forward and pitched 35 degrees down, the driven head at the player's eyes.
struct Scene {
    Transform animatedHead{AxisAngle({0, 1, 0}, 35.0), {100.0, 0.0, 150.0}, 1.0};
    Transform drivenHead{Quat{}, {0.0, 0.0, 165.0}, 1.0};
    Vec3 eyesInHead{9.0, 0.0, 7.0};   // the eyes' midpoint in the head bone's frame
    Vec3 glassInHand{9.0, 0.0, -3.0};  // the glass held in the hand bone's frame
    Vec3 shoulder{0.0, 18.0, 140.0};   // the right shoulder where the head drive put it
    double reach = 62.0;               // upper arm plus forearm
    Quat handRotation = AxisAngle({1, 0.3, 0.2}, 40.0);

    Vec3 MouthInHead() const {
        Vec3 const eyes = Apply(animatedHead, eyesInHead);
        return sh::MouthInHead(animatedHead, eyes, true, {0.0, 0.0, -1.0}, 8.0);
    }
    sh::Inputs With(Transform const& hand) const {
        sh::Inputs in;
        in.animatedHead = animatedHead;
        in.drivenHead = drivenHead;
        in.mouthInHead = MouthInHead();
        in.animatedHand = hand;
        in.shoulder = shoulder;
        in.reach = reach;
        return in;
    }
    // The animated hand that holds the glass at `glassAt`.
    Transform HandWithGlassAt(Vec3 glassAt) const {
        return {handRotation, glassAt - Rotate(handRotation, glassInHand), 1.0};
    }
};

void MouthIsBelowTheEyes() {
    Scene const s;
    Vec3 const eyes = Apply(s.animatedHead, s.eyesInHead);
    Vec3 const mouth = Apply(s.animatedHead, s.MouthInHead());
    CHECK(std::abs(mouth.x - eyes.x) < 1e-9 && std::abs(mouth.y - eyes.y) < 1e-9 && std::abs(mouth.z - (eyes.z - 8.0)) < 1e-9);
    // Without eyes: the head bone itself.
    Vec3 const none = sh::MouthInHead(s.animatedHead, {}, false, {0, 0, -1}, 8.0);
    CHECK(Length(none) < 1e-12);
}

void WeightEndsAndShape() {
    sh::Settings const settings;
    CHECK(sh::FaceWeight(0.0, settings) == 1.0);
    CHECK(sh::FaceWeight(settings.nearUnits, settings) == 1.0);
    CHECK(sh::FaceWeight(settings.farUnits, settings) == 0.0);
    CHECK(sh::FaceWeight(500.0, settings) == 0.0);
    CHECK(sh::FaceWeight(std::numeric_limits<double>::quiet_NaN(), settings) == 0.0);
    double last = 1.0;
    for (double d = settings.nearUnits; d <= settings.farUnits; d += 0.25) {
        double const w = sh::FaceWeight(d, settings);
        CHECK(w <= last + 1e-12);
        CHECK(w >= 0.0 && w <= 1.0);
        last = w;
    }
    CHECK(std::abs(sh::FaceWeight(0.5 * (settings.nearUnits + settings.farUnits), settings) - 0.5) < 1e-9);
}

void GlassAtTheBarIsReached() {
    Scene const s;
    sh::Settings const settings;
    // The glass on the bar, ahead and to the right, low: far from the animated mouth, within the arm's reach.
    Transform const hand = s.HandWithGlassAt({40.0, 22.0, 100.0});
    sh::Result const r = sh::Retarget(s.With(hand), settings);
    CHECK(r.ok);
    CHECK(r.faceWeight == 0.0);
    CHECK(r.fromMouth > settings.farUnits);
    CHECK(!r.clamped);
    CHECK(Length(r.hand.translation - hand.translation) < 1e-9);
    CHECK(AngleBetween(r.hand.rotation, hand.rotation) < 1e-6);
    Vec3 const glass = Apply(r.hand, s.glassInHand);
    CHECK(Length(glass - Vec3{40.0, 22.0, 100.0}) < 1e-6);
}

void GlassPastTheReachStopsOnTheLine() {
    Scene const s;
    sh::Settings const settings;
    Transform const hand = s.HandWithGlassAt({120.0, 30.0, 95.0});
    sh::Result const r = sh::Retarget(s.With(hand), settings);
    CHECK(r.ok);
    CHECK(r.clamped);
    CHECK(std::abs(Length(r.hand.translation - s.shoulder) - s.reach) < 1e-6);
    // On the line from the shoulder toward the animation's hand.
    Vec3 const want = Normalize(hand.translation - s.shoulder);
    Vec3 const got = Normalize(r.hand.translation - s.shoulder);
    CHECK(Dot(want, got) > 1.0 - 1e-9);
}

void GlassAtTheMouthLandsAtTheDrivenMouth() {
    Scene const s;
    sh::Settings const settings;
    Vec3 const animatedMouth = Apply(s.animatedHead, s.MouthInHead());
    Vec3 const drivenMouth = Apply(s.drivenHead, s.MouthInHead());
    // Before: the animated face is 1 m from the player's.
    CHECK(Length(animatedMouth - drivenMouth) > 90.0);
    // The sip: the glass at the animated mouth (its rim 1 cm in front of it), the hand within the near zone.
    Vec3 const rim = animatedMouth + Rotate(s.animatedHead.rotation, Vec3{1.0, 0.0, 0.0});
    Transform const hand = s.HandWithGlassAt(rim);
    sh::Result const r = sh::Retarget(s.With(hand), settings);
    CHECK(r.ok);
    CHECK(r.fromMouth < settings.nearUnits);
    CHECK(r.faceWeight == 1.0);
    CHECK(!r.clamped);
    Vec3 const glass = Apply(r.hand, s.glassInHand);
    CHECK(Length(glass - drivenMouth) < 5.0);
    CHECK(Length(r.drivenMouth - drivenMouth) < 1e-9);
    // Tilted as authored: the hand's rotation relative to the head is the animation's.
    Quat const authored = Conjugate(s.animatedHead.rotation) * hand.rotation;
    Quat const retargeted = Conjugate(s.drivenHead.rotation) * r.hand.rotation;
    CHECK(AngleBetween(authored, retargeted) < 1e-6);
}

void NeverPastTheArm() {
    Scene const s;
    sh::Settings const settings;
    int samples = 0;
    for (double x = -40.0; x <= 160.0; x += 10.0) {
        for (double y = -40.0; y <= 60.0; y += 10.0) {
            for (double z = 60.0; z <= 200.0; z += 10.0) {
                sh::Result const r = sh::Retarget(s.With(s.HandWithGlassAt({x, y, z})), settings);
                CHECK(r.ok);
                CHECK(Length(r.hand.translation - s.shoulder) <= s.reach + 1e-6);
                ++samples;
            }
        }
    }
    CHECK(samples > 1000);
}

// The hand from the bar to the animated mouth along a straight line: the goal and its rotation move without a jump; halving
// the step about halves the largest move (continuous, no snap at the zone's edges).
void TheBlendIsContinuous() {
    Scene const s;
    sh::Settings const settings;
    Vec3 const from{40.0, 22.0, 100.0};
    Vec3 const to = Apply(s.animatedHead, s.MouthInHead());
    auto largest = [&](int steps, double* angle) {
        double move = 0.0;
        *angle = 0.0;
        sh::Result last = sh::Retarget(s.With(s.HandWithGlassAt(from)), settings);
        for (int i = 1; i <= steps; ++i) {
            double const t = static_cast<double>(i) / steps;
            sh::Result const r = sh::Retarget(s.With(s.HandWithGlassAt(from + (to - from) * t)), settings);
            move = std::max(move, Length(r.hand.translation - last.hand.translation));
            *angle = std::max(*angle, AngleBetween(r.hand.rotation, last.hand.rotation));
            last = r;
        }
        return move;
    };
    double angleCoarse = 0.0;
    double angleFine = 0.0;
    double const coarse = largest(400, &angleCoarse);
    double const fine = largest(4000, &angleFine);
    CHECK(coarse < 4.0);
    CHECK(fine < 0.15 * coarse + 1e-9);
    CHECK(angleFine < 0.15 * angleCoarse + 1e-9);
    // The path's ends are the two goals.
    sh::Result const atBar = sh::Retarget(s.With(s.HandWithGlassAt(from)), settings);
    sh::Result const atMouth = sh::Retarget(s.With(s.HandWithGlassAt(to)), settings);
    CHECK(atBar.faceWeight == 0.0 && atMouth.faceWeight == 1.0);
}

// The drink's lift as measured (Purgatory, 2026-11-20): the animated hand goes from the bar into the face's zone in a quarter
// second. By distance alone the glass crosses the metre between the two goals that fast; stepped over the frames
// (StepProgress, Settings::swingSeconds) the swing takes its half second and every frame's move is smaller.
void TheSwingTakesItsTime() {
    Scene const s;
    sh::Settings const settings;
    CHECK(sh::StepProgress(std::numeric_limits<double>::quiet_NaN(), 0.7, 0.011, 0.5) == 0.7);
    CHECK(std::abs(sh::StepProgress(0.0, 1.0, 0.1, 0.5) - 0.2) < 1e-12);
    CHECK(std::abs(sh::StepProgress(1.0, 0.0, 0.1, 0.5) - 0.8) < 1e-12);
    CHECK(sh::StepProgress(0.3, 0.35, 0.1, 0.5) == 0.35);
    CHECK(sh::StepProgress(0.0, 1.0, 0.1, 0.0) == 1.0);
    Vec3 const from{40.0, 22.0, 100.0};
    Vec3 const to = Apply(s.animatedHead, s.MouthInHead());
    double const dt = 1.0 / 90.0;
    auto run = [&](bool stepped, double* reachedAt) {
        double progress = std::numeric_limits<double>::quiet_NaN();
        double largest = 0.0;
        *reachedAt = -1.0;
        Vec3 last{};
        for (int i = 0; i <= 90; ++i) {  // a second: the lift in its first quarter, then held at the mouth
            double const t = std::min(1.0, i * dt / 0.25);
            sh::Inputs in = s.With(s.HandWithGlassAt(from + (to - from) * t));
            if (stepped) {
                Vec3 const mouth = Apply(in.animatedHead, in.mouthInHead);
                progress = sh::StepProgress(progress, sh::FaceProgress(Length(in.animatedHand.translation - mouth), settings), dt,
                    settings.swingSeconds);
                in.progress = progress;
            }
            sh::Result const r = sh::Retarget(in, settings);
            if (i > 0) largest = std::max(largest, Length(r.hand.translation - last));
            if (*reachedAt < 0.0 && r.faceWeight >= 1.0) *reachedAt = i * dt;
            last = r.hand.translation;
        }
        return largest;
    };
    double atOnce = 0.0;
    double reachedStepped = 0.0;
    double const jumpAtOnce = run(false, &atOnce);
    double const jumpStepped = run(true, &reachedStepped);
    CHECK(jumpStepped < 0.6 * jumpAtOnce);
    CHECK(reachedStepped >= settings.swingSeconds - 0.02);
    CHECK(reachedStepped < settings.swingSeconds + 0.3);  // and it gets there
    CHECK(atOnce < 0.25);
}

void NotFiniteKeepsTheAnimation() {
    Scene const s;
    sh::Inputs in = s.With(s.HandWithGlassAt({40.0, 22.0, 100.0}));
    in.drivenHead.translation.x = std::numeric_limits<double>::quiet_NaN();
    CHECK(!sh::Retarget(in, {}).ok);
}

} // namespace

int RunSceneHandsTests() {
    MouthIsBelowTheEyes();
    WeightEndsAndShape();
    GlassAtTheBarIsReached();
    GlassPastTheReachStopsOnTheLine();
    GlassAtTheMouthLandsAtTheDrivenMouth();
    NeverPastTheArm();
    TheBlendIsContinuous();
    TheSwingTakesItsTime();
    NotFiniteKeepsTheAnimation();
    return gFailures;
}
