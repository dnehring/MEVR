// SPDX-License-Identifier: MIT
#pragma once

#include <limits>
#include <utility>
#include <vector>

// Picking a generated run for a character the game moves (tools/motion/README.md "The movement driver"): the game's AI walks
// the pawn; we measure how fast it goes, how sharply it turns and which way it moves against its facing, and show the clip
// of a set (straight runs and arcs at a few radii, diagonal runs, sidesteps and backpedals, each at a gait's pace) that is
// nearest, played at the rate that makes its stride match the speed. Game-independent;
// game/AnimDriver feeds it the pawn's place each tick and plays what it picks through engine/ClipPose.
namespace mevr::ik::locomotion {

// What the body is doing: speed in metres a second, curvature in 1/m (+ turning to her left, - to her right), and the
// direction it moves against its facing (radians, UE's sense: + to her right; 0 ahead, pi backwards).
struct Motion {
    double speedMS = 0.0;
    double curvature = 0.0;
    double direction = 0.0;
};

// Measures Motion from the place the game puts the body each tick, in UE's axes (X forward, Y to the right, game units):
// the velocity smoothed over `velocityTauS`, its heading's turn rate over `turnTauS` (the AI's path is a polyline: its
// corners would read as spikes). A jump of more than `teleportUnits` starts again; a step of zero time measures nothing.
// `facingYaw` (UE yaw, radians): where the body faces, for Motion::direction (the follow AI moves a squadmate diagonally
// or sideways while she faces Shepard); without it the direction is 0.
class Sampler {
public:
    struct Settings {
        double unitsPerMeter = 100.0;
        double velocityTauS = 0.12;
        double turnTauS = 0.25;
        double teleportUnits = 150.0;
        double maxCurvature = 1.0;
    };
    Sampler() = default;
    explicit Sampler(Settings s) : settings_(s) {}
    static constexpr double kNoFacing = std::numeric_limits<double>::quiet_NaN();
    Motion Update(double x, double y, double dtS, double facingYaw = kNoFacing);
    Motion Current() const { return current_; }
    void Reset() { started_ = false; current_ = {}; }

private:
    Settings settings_{};
    bool started_ = false;
    bool haveHeading_ = false;
    double x_ = 0.0, y_ = 0.0;
    double vx_ = 0.0, vy_ = 0.0;        // units a second, smoothed (its heading)
    double speed_ = 0.0;                // units a second, smoothed
    double heading_ = 0.0;              // radians, UE yaw of the smoothed velocity
    double turnRate_ = 0.0;             // radians a second, UE yaw (+ to the right), smoothed
    Motion current_{};
};

// One clip of the set: its pace (m/s at rate 1), the curvature it was run on (1/m, + left; 0 straight) and the direction it
// travels against its facing (radians, + to her right: 0 a forward run, +-pi/2 a sidestep, pi a backpedal).
struct Gait {
    double paceMS = 0.0;
    double curvature = 0.0;
    double direction = 0.0;
};

// Picks the gait nearest the motion, with hysteresis so the body doesn't flicker between neighbours: a new best must beat
// the current one by `switchMargin` and stay best for `dwellS`; the body starts running once above `startMS` for
// `startDwellS` and goes back to the game's own animation below `stopMS` (held `stopDwellS`). Nearness: the speed's ratio
// to the pace (log, one `speedScale` per unit) plus the curvature's difference over `curvatureScale` plus the direction's over
// `directionScale`. No gait within `maxDirectionMiss` of the direction (the set has no clip that way): the game's own
// animation (it has strafes of its own), after `dwellS` when one plays; a forward run slid sideways looked wrong (the owner,
// 2026-12-05: "like it was a forward run applied at an angle").
// The thresholds from ME2's Miranda following Shepard (2026-12-05): the follow AI moves in bursts, many at 1.1-1.3 m/s, a
// walk the game animates itself (the jog at its slowest rate is 1.45 m/s); started at 1.1 m/s on the first tick, the heading
// of a body just setting off read as a 1 m turn and the first pick was the tightest arc.
class Chooser {
public:
    struct Settings {
        double startMS = 1.6;
        double startDwellS = 0.15;
        double stopMS = 1.2;
        double stopDwellS = 0.25;
        double speedScale = 0.25;       // ln(pace / speed) per unit of cost: 1.28x off costs one
        double curvatureScale = 0.12;   // 1/m per unit of cost: between the 6 m and 3 m arcs costs about 1.4
        double directionScale = 0.35;   // radians per unit of cost: 20 degrees off costs one
        double maxDirectionMiss = 0.61; // radians: 35 degrees
        double switchMargin = 0.35;
        double dwellS = 0.45;
        double minRate = 0.6;
        double maxRate = 1.6;
    };
    explicit Chooser(std::vector<Gait> gaits) : gaits_(std::move(gaits)) {}
    Chooser(std::vector<Gait> gaits, Settings s) : settings_(s), gaits_(std::move(gaits)) {}
    // The gait to show after `dtS` seconds of this motion: an index into the gaits, or -1 for the game's own animation.
    int Update(Motion m, double dtS);
    int Current() const { return current_; }
    // The playback rate that makes the current gait's stride match the speed (1 when nothing plays), within the limits.
    double Rate(Motion m) const;
    double Cost(int gait, Motion m) const;
    std::vector<Gait> const& Gaits() const { return gaits_; }

private:
    int Best(Motion m) const;
    Settings settings_{};
    std::vector<Gait> gaits_;
    int current_ = -1;
    int candidate_ = -1;
    double candidateS_ = 0.0;
    double slowS_ = 0.0;
    double fastS_ = 0.0;
    double noFitS_ = 0.0;
};

} // namespace mevr::ik::locomotion
