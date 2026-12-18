// SPDX-License-Identifier: MIT
#include "core/ik/Locomotion.hpp"
#include "core/ik/Ik.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::ik::locomotion {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kHeadingMinMS = 0.3;  // slower than this the velocity's heading is noise

double Blend(double dtS, double tauS) {
    return tauS > 0.0 ? 1.0 - std::exp(-dtS / tauS) : 1.0;
}

} // namespace

Motion Sampler::Update(double x, double y, double dtS, double facingYaw) {
    if (!(dtS > 0.0)) {
        return current_;  // no time passed (a paused game): nothing to measure
    }
    double const dx = x - x_, dy = y - y_;
    if (!started_ || std::hypot(dx, dy) > settings_.teleportUnits) {
        started_ = true;
        x_ = x;
        y_ = y;
        vx_ = vy_ = speed_ = 0.0;
        turnRate_ = 0.0;
        haveHeading_ = false;
        current_ = {};
        return current_;
    }
    x_ = x;
    y_ = y;
    double const a = Blend(dtS, settings_.velocityTauS);
    vx_ += a * (dx / dtS - vx_);
    vy_ += a * (dy / dtS - vy_);
    // The speed smoothed on its own: the smoothed velocity's length shrinks in a turn (by 2% at 1.6 rad/s).
    speed_ += a * (std::hypot(dx, dy) / dtS - speed_);
    double const speedMS = speed_ / settings_.unitsPerMeter;
    double const b = Blend(dtS, settings_.turnTauS);
    if (speedMS > kHeadingMinMS) {
        double const heading = std::atan2(vy_, vx_);
        if (haveHeading_) {
            double const rate = std::remainder(heading - heading_, 2.0 * kPi) / dtS;
            turnRate_ += b * (rate - turnRate_);
        }
        heading_ = heading;
        haveHeading_ = true;
    } else {
        haveHeading_ = false;
        turnRate_ += b * (0.0 - turnRate_);
    }
    current_.speedMS = speedMS;
    // UE's yaw turns toward her right: a left turn lowers it.
    current_.curvature = speedMS > kHeadingMinMS
        ? std::clamp(-turnRate_ / speedMS, -settings_.maxCurvature, settings_.maxCurvature) : 0.0;
    current_.direction = haveHeading_ && std::isfinite(facingYaw) ? std::remainder(heading_ - facingYaw, 2.0 * kPi) : 0.0;
    return current_;
}

double Chooser::Cost(int gait, Motion m) const {
    if (gait < 0 || gait >= static_cast<int>(gaits_.size())) {
        return 1e9;
    }
    Gait const& g = gaits_[static_cast<std::size_t>(gait)];
    double const speed = std::max(m.speedMS, 0.1);
    double const pace = std::max(g.paceMS, 0.1);
    return std::abs(std::log(speed / pace)) / settings_.speedScale + std::abs(m.curvature - g.curvature) / settings_.curvatureScale +
           std::abs(std::remainder(m.direction - g.direction, 2.0 * kPi)) / settings_.directionScale;
}

int Chooser::Best(Motion m) const {
    int best = -1;
    double bestCost = 1e18;
    for (int i = 0; i < static_cast<int>(gaits_.size()); ++i) {
        if (std::abs(std::remainder(m.direction - gaits_[static_cast<std::size_t>(i)].direction, 2.0 * kPi)) >
            settings_.maxDirectionMiss) {
            continue;  // no clip of the set runs that way
        }
        double const c = Cost(i, m);
        if (c < bestCost) {
            bestCost = c;
            best = i;
        }
    }
    return best;
}

int Chooser::Update(Motion m, double dtS) {
    dtS = SafeMax(dtS, 0.0);
    if (current_ < 0) {
        candidate_ = -1;
        fastS_ = m.speedMS >= settings_.startMS ? fastS_ + dtS : 0.0;
        if (fastS_ >= settings_.startDwellS && Best(m) >= 0) {
            current_ = Best(m);
            noFitS_ = 0.0;
            slowS_ = 0.0;
            fastS_ = 0.0;
        }
        return current_;
    }
    if (m.speedMS < settings_.stopMS) {
        slowS_ += dtS;
        if (slowS_ >= settings_.stopDwellS) {
            current_ = -1;
            candidate_ = -1;
            slowS_ = 0.0;
        }
        return current_;
    }
    slowS_ = 0.0;
    int const best = Best(m);
    if (best < 0) {
        // Moving a way the set has no clip for: the game's own animation once that has lasted the dwell.
        candidate_ = -1;
        noFitS_ += dtS;
        if (noFitS_ >= settings_.dwellS) {
            current_ = -1;
            noFitS_ = 0.0;
        }
        return current_;
    }
    noFitS_ = 0.0;
    if (best == current_ || Cost(current_, m) - Cost(best, m) <= settings_.switchMargin) {
        candidate_ = -1;
        return current_;
    }
    if (candidate_ == best) {
        candidateS_ += dtS;
    } else {
        candidate_ = best;
        candidateS_ = dtS;
    }
    if (candidateS_ >= settings_.dwellS) {
        current_ = best;
        candidate_ = -1;
    }
    return current_;
}

double Chooser::Rate(Motion m) const {
    if (current_ < 0) {
        return 1.0;
    }
    double const pace = gaits_[static_cast<std::size_t>(current_)].paceMS;
    return pace > 0.0 ? std::clamp(m.speedMS / pace, settings_.minRate, settings_.maxRate) : 1.0;
}

} // namespace mevr::ik::locomotion
