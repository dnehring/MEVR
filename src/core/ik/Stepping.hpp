// SPDX-License-Identifier: MIT
// Copyright 2020 MMMaellon (RenIK)
// Copyright (c) 2023 Lyuma (RenIK in GDScript)
// Copyright (c) 2026 ME VR Attempt contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
// persons to whom the Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
// Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
// OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#pragma once

#include "core/ik/ArmPose.hpp"
#include "core/ik/Ik.hpp"
#include "core/ik/Rigid.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>

// Procedural stepping legs (research/79; the owner, 2026-11-21: an option to compare with the game's walking cycle, `[Body]
// baseMovingLegs = steps`). The feet stay planted where they landed and step when the body has moved far enough from them, each
// foot lifting and landing at its new spot, the timing from how the body moves (the player's stick or real steps), never from an
// animation.
//
// Ported from RenIK's foot placement (MMMaellon's `renik_placement.cpp`, Lyuma's GDScript port `renik_placement.gd` and
// `renik_placement_gait.gd`, MIT; research/79 section 2 says what was taken and what was changed):
//   - the two states, standing and stepping, and RenIK's reasons a standing foot steps (the body moving, a foot too far from
//     where it would stand, a foot turned too far from the body, the feet crossed);
//   - the gait loop while stepping: one phase for both feet, the right half a cycle behind the left, each foot's cycle a
//     stance (stuck where it landed) and a swing (lift, apex, drop), the swing's share of the cycle growing with speed (RenIK's
//     ground time shrinking to 0 as `loop_scaling` reaches 1), the loop's progress advancing with speed, the speed eased (RenIK's
//     `scaling_ease`);
//   - the swing's shape: vertical tangents at lift-off and touch-down, the lift's height growing with the step, the toe-off
//     (RenIK's tip-toe angle from the step's distance) and the heel strike (its drop angle).
// Changed: the timing is in seconds and metres (RenIK's are per physics tick), the cadence comes from a stride length model, the
// landing spot is predicted so that a foot is under its hip at mid-stance (RenIK lands it under the hip), the stepping foot never
// crosses the other (Dead and Buried's rule; RenIK only tests the standing feet), and the feet are placed by our leg IK
// (engine/BonePose, Leg::steps), not RenIK's.
//
// World space, UE3's axes (x forward at yaw 0, y right, z up), lengths in world units (the settings below in metres, scaled by
// `unitsPerMeter`). Pure, engine-agnostic; tested offline (tests/SteppingTests.cpp).
namespace mevr::ik::stepping {

struct Settings {
    double unitsPerMeter = 100.0;
    // Moving: the body's eased ground speed over `startMps` starts the gait loop; under `stopMps` it ends (feet settle).
    double startMps = 0.30;
    double stopMps = 0.15;
    double speedEase = 10.0;  // per second: how fast the eased speed follows the body's (RenIK's scaling_ease, in seconds)
    // The stride: one step's length grows with speed, `stepBaseM + stepPerMps * speed`, at most `stepMaxM`, for a leg of
    // `referenceLegM` (longer legs, longer steps); the cadence (steps a second) is speed over that, at least `cadenceMin`.
    double stepBaseM = 0.30;
    double stepPerMps = 0.28;
    double stepMaxM = 1.50;
    double cadenceMin = 1.0;
    double cadenceMax = 4.5;
    double referenceLegM = 0.90;
    // The swing's share of a foot's cycle: `swingWalk` up to `walkMps`, `swingRun` from `runMps` (a run's feet are more in the air).
    double swingWalk = 0.38;
    double swingRun = 0.65;
    double walkMps = 1.5;
    double runMps = 4.0;
    // Standing: a foot steps when it is farther than `balanceM` from where it would stand (RenIK's balance threshold), or turned
    // more than `turnDeg` from the body (its rotation threshold); for `settleS` after a step the other foot follows past
    // `settleM` and `settleTurnDeg` (it squares up).
    double balanceM = 0.16;
    double turnDeg = 40.0;
    double settleS = 0.8;
    double settleM = 0.06;
    double settleTurnDeg = 12.0;
    double standSwingS = 0.30;  // a standing step's swing
    // The foot in the air: `liftM + liftPerStep * step length` at the apex, at most `liftMaxM`.
    double liftM = 0.05;
    double liftPerStep = 0.06;
    double liftMaxM = 0.20;
    double toeOffDeg = 20.0;     // the toe-off's pitch at lift-off (heel up), from the step's length (RenIK's tip-toe)
    double heelStrikeDeg = 8.0;  // the heel strike's pitch before touch-down (toe up)
    double footLengthM = 0.20;   // heel to toe: the toe-off pivots about the toe
    // Never crossing: a foot lands at least `minWidthM` across from the other (in the body's frame), never on its side.
    double minWidthM = 0.10;
    // A planted foot farther than `maxLagM` from the body (a turn too fast, a push the steps can't follow) is put back at once.
    double maxLagM = 1.10;
    // A body that moves more than `teleportM` in one tick (a teleport, a recenter): both feet where they would stand.
    double teleportM = 1.50;
    // A floor found under a landing more than `stepUpM` above or `stepDownM` below the body's floor is not one the foot can
    // stand on (research/79 section 6.4: a trace that began inside something beside the hips answered 60 units up): the body's.
    double stepUpM = 0.35;
    double stepDownM = 0.45;
};

// The floor under a point (world units): the height of the surface below `at` (traced from above it); nullopt: none found.
using FloorAt = std::function<std::optional<double>(Vec3 at)>;

struct Inputs {
    double deltaSeconds = 0.0;
    Vec3 body;        // the point on the floor under the body's hips (world units; its z the floor there)
    double yaw = 0.0; // the body's facing (radians, UE3: x toward y)
    // Where each foot stands at rest, relative to `body` in the body's frame (x forward, y right, units): 0 left, 1 right.
    std::array<Vec3, 2> rest{Vec3{0.0, -12.0, 0.0}, Vec3{0.0, 12.0, 0.0}};
    double legLength = 90.0;  // hip to ankle (units): longer legs take longer steps
    FloorAt floor;            // the floor under a landing spot; without one the body's floor
    // How far across the floor a planted foot may be from under its hip with the leg still reaching it (units; 0: unknown,
    // no limit). The base pose's legs are straight and the body comes down only so far (engine/bone_pose StepDrop's cap),
    // so a foot farther out leaves the drawn ankle in the air (research/79 section 6.4): the stride is shortened to keep a
    // stance within it, and a planted foot past it lifts at once.
    double reach = 0.0;
    bool reset = false;      // both feet where they would stand (a new level, a recenter, the legs taken over again)
};

enum class Phase : std::uint8_t { Planted, Swing };
char const* PhaseName(Phase phase);

struct Foot {
    Vec3 at;              // the sole's point on the floor (world units), lifted while swinging
    double yaw = 0.0;     // the foot's facing (radians)
    double pitch = 0.0;   // + toe down (heel up), - toe up (radians)
    double raise = 0.0;   // how far the pitch lifts the ankle (units): the toe-off pivots about the toe, the heel strike the heel
    Phase phase = Phase::Planted;
    double swing = 0.0;   // 0..1 through the swing (0 while planted)
    Vec3 from;            // a swing: where it lifted off
    Vec3 to;              // a swing: where it will land (on the floor)
    double fromYaw = 0.0;
    double toYaw = 0.0;
    double swingSeconds = 0.0;
    double stepLength = 0.0;  // the swing's horizontal length (units)
};

enum class Mode : std::uint8_t { Standing, Stepping };
char const* ModeName(Mode mode);

struct Output {
    std::array<Foot, 2> feet;
    Mode mode = Mode::Standing;
    double speed = 0.0;    // the eased ground speed (units a second)
    double cadence = 0.0;  // steps a second while stepping
    double swingShare = 0.0;
    std::uint64_t steps = 0;  // swings started since the reset
    std::array<std::uint64_t, 2> stepsBy{};  // per foot
    std::uint64_t resets = 0;  // teleports, lags and resets
    std::uint64_t floorsRefused = 0;  // floors under a landing past stepUpM / stepDownM from the body's (the body's taken)
    std::uint64_t reachLifts = 0;     // planted feet lifted at once past Inputs::reach
    bool reachShortened = false;      // this tick's stride shortened to keep the stance within Inputs::reach
    bool valid = false;
};

// One stepper per body.
class Stepper {
public:
    explicit Stepper(Settings settings = {}) : settings_(settings) {}
    Settings const& GetSettings() const { return settings_; }
    void SetSettings(Settings const& settings) { settings_ = settings; }
    // One tick: the feet for this body.
    Output const& Step(Inputs const& in);
    Output const& Last() const { return out_; }
    void Reset() { started_ = false; }

private:
    struct Body {
        Vec3 at;
        double yaw = 0.0;
        Vec3 velocity;  // eased, units a second (horizontal)
    };
    Vec3 RestOf(int side, Body const& body, Inputs const& in) const;
    Vec3 Target(int side, Inputs const& in, double secondsAhead);
    double FloorUnder(Inputs const& in, Vec3 at, double fallback);
    void Lift(int side, Inputs const& in, Vec3 to, double toYaw, double seconds);
    void Advance(int side, Inputs const& in, double dt);
    void PlaceAtRest(Inputs const& in);
    double Units(double metres) const { return metres * settings_.unitsPerMeter; }

    Settings settings_;
    Output out_;
    Body body_;
    bool started_ = false;
    double phase_ = 0.0;        // the gait loop's progress (cycles; the left foot lifts at whole cycles, the right at halves)
    double settleLeft_ = 0.0;   // seconds the settle thresholds still apply
    double stepLeg_ = 90.0;
};

// Helpers (tested).
double WrapAngle(double radians);                 // to -pi..pi
Vec3 ToBody(Vec3 v, double yaw);                  // world direction into the body's frame (x forward, y right)
Vec3 FromBody(Vec3 v, double yaw);                // the body's frame into world
// One step's length (units) and the cadence (steps a second) at `speed` (units a second) for a leg of `legLength` units.
struct Stride {
    double length = 0.0;
    double cadence = 0.0;
    double swingShare = 0.0;
};
Stride StrideAt(double speed, double legLength, Settings const& settings);
// The stride kept within a leg's reach (Inputs::reach, units; 0: as it is): a planted foot lands (1 - swingShare) of a step
// ahead of its hip and lifts as far behind (half a stance at the speed each way), so the step is at most `reachShare` x
// reach over (1 - swingShare), the cadence rising to keep the speed (at most cadenceMax).
Stride WithinReach(Stride stride, double speed, double reach, Settings const& settings, double reachShare = 0.9);
// The swing's height above the line from lift-off to landing, 0..1 through the swing: a sine arch (vertical tangents at both
// ends, RenIK's lift and drop), and its horizontal progress (an ease in and out).
double SwingHeight(double t);
double SwingAlong(double t);

// The leg's two-bone goal (ik::PoseArm on the leg chain: hip, knee, ankle) for a stepped foot, in the pose's space (the writer's
// component space, engine/bone_pose Leg::steps): the ankle above `sole` by its height over the lowest bone below it in this pose
// (the foot's sole as the base pose stands it) plus `raise`, the foot turned from the body's facing to `footForward` (both flat
// across `body.up`) and pitched by `pitch` about its right (+ toe down), the knee bending toward the foot's forward. Nullopt: no
// such leg in the pose, or a value not finite.
std::optional<ArmGoal> StepLegGoal(std::span<Transform const> pose, std::span<int const> parents, ArmChain const& leg, Vec3 sole,
    Vec3 footForward, double pitch, double raise, BodyFrame const& body);

// A world point (or, `direction`, a world direction) in the mesh's frame one tick on, the mesh repeating the move it made
// over the last tick (`previousToWorld` to `nowToWorld`; `nowToComponent` the inverse of the latter). The mod computes the
// feet in its tick and the next pose update writes them before the game moves the mesh in that frame, so a planted foot
// sent through this tick's frame is drawn one tick's move along (research/79 section 6.4: ME3's run, the planted ankles
// 4.6 units ahead along the motion, exactly the mesh's move a tick). Nullopt: a move past `maxMove` units or a turn past
// `maxTurnRadians` in the last tick (a teleport, a cut: no prediction), or a frame not finite.
std::optional<Vec3> InNextFrame(Affine const& previousToWorld, Affine const& nowToWorld, Affine const& nowToComponent, Vec3 world,
    bool direction, double maxMove, double maxTurnRadians);

// How far the body must go down along `up` (units, 0..maxDrop) so that each leg's ankle goal is within `reachFraction` of the
// leg's length from its hip: a standing body's legs are straight (the base pose's frame), so a foot planted ahead of or behind
// the hip is out of reach until the hips come down (a walk's knees bend; the hips are lowest when both feet are on the ground
// apart, highest over one foot, as a person's). `ankles` are the legs' goals (StepLegGoal's wrists), parallel to `legs`.
double StepDrop(std::span<Transform const> pose, std::span<ArmChain const> legs, std::span<Vec3 const> ankles, Vec3 up, double maxDrop,
    double reachFraction = 0.99);

} // namespace mevr::ik::stepping
