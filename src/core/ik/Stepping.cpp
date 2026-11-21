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
#include "core/ik/Stepping.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace mevr::ik::stepping {
namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kDegrees = kPi / 180.0;

double Flat(Vec3 v) {
    return std::hypot(v.x, v.y);
}

Vec3 Horizontal(Vec3 v) {
    return {v.x, v.y, 0.0};
}

bool Finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

double Clamp01(double t) {
    return std::clamp(std::isfinite(t) ? t : 0.0, 0.0, 1.0);
}

} // namespace

char const* PhaseName(Phase phase) {
    return phase == Phase::Swing ? "swing" : "planted";
}

char const* ModeName(Mode mode) {
    return mode == Mode::Stepping ? "stepping" : "standing";
}

double WrapAngle(double radians) {
    if (!std::isfinite(radians)) return 0.0;
    double r = std::fmod(radians + kPi, 2.0 * kPi);
    if (r < 0.0) r += 2.0 * kPi;
    return r - kPi;
}

Vec3 ToBody(Vec3 v, double yaw) {
    double const c = std::cos(yaw);
    double const s = std::sin(yaw);
    // forward (c, s), right (-s, c) in UE3's left-handed axes
    return {v.x * c + v.y * s, -v.x * s + v.y * c, v.z};
}

Vec3 FromBody(Vec3 v, double yaw) {
    double const c = std::cos(yaw);
    double const s = std::sin(yaw);
    return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
}

Stride StrideAt(double speed, double legLength, Settings const& s) {
    Stride out;
    double const upm = s.unitsPerMeter > 0.0 ? s.unitsPerMeter : 100.0;
    double const mps = std::isfinite(speed) ? std::max(0.0, speed) / upm : 0.0;
    double const legScale = s.referenceLegM > 0.0 && legLength > 0.0 ? legLength / (s.referenceLegM * upm) : 1.0;
    double const lengthM = std::min(s.stepMaxM, s.stepBaseM + s.stepPerMps * mps) * std::clamp(legScale, 0.5, 2.0);
    double cadence = lengthM > 1e-6 ? mps / lengthM : s.cadenceMin;
    cadence = std::clamp(cadence, s.cadenceMin, s.cadenceMax);
    out.cadence = cadence;
    out.length = cadence > 0.0 ? mps / cadence * upm : 0.0;
    // RenIK's loop scaling: the stance shrinks as the walk becomes a run.
    double const run = s.runMps > s.walkMps ? Clamp01((mps - s.walkMps) / (s.runMps - s.walkMps)) : (mps >= s.runMps ? 1.0 : 0.0);
    out.swingShare = s.swingWalk + (s.swingRun - s.swingWalk) * run;
    return out;
}

Stride WithinReach(Stride stride, double speed, double reach, Settings const& s, double reachShare) {
    if (!(reach > 0.0) || !std::isfinite(reach) || !std::isfinite(speed) || speed <= 0.0 || stride.swingShare >= 1.0) {
        return stride;
    }
    double const longest = reachShare * reach / (1.0 - stride.swingShare);
    if (stride.length <= longest || longest <= 1e-6) {
        return stride;
    }
    stride.cadence = std::clamp(speed / longest, s.cadenceMin, s.cadenceMax);
    stride.length = speed / stride.cadence;
    return stride;
}

double SwingHeight(double t) {
    return std::sin(kPi * Clamp01(t));
}

double SwingAlong(double t) {
    double const x = Clamp01(t);
    return x * x * (3.0 - 2.0 * x);
}

Vec3 Stepper::RestOf(int side, Body const& body, Inputs const& in) const {
    Vec3 const r = in.rest[static_cast<std::size_t>(side)];
    Vec3 const offset = FromBody({r.x, r.y, 0.0}, body.yaw);
    return {body.at.x + offset.x, body.at.y + offset.y, body.at.z};
}

double Stepper::FloorUnder(Inputs const& in, Vec3 at, double fallback) {
    if (in.floor) {
        if (auto const z = in.floor(at); z && std::isfinite(*z)) {
            // `fallback` is the body's floor: a step up or down past what a foot takes is not this foot's floor.
            if (*z - fallback <= Units(settings_.stepUpM) && fallback - *z <= Units(settings_.stepDownM)) {
                return *z;
            }
            ++out_.floorsRefused;
        }
    }
    return fallback;
}

// Where a foot lands to be under its hip `secondsAhead` from now (the body's eased motion carried on), never across the other.
Vec3 Stepper::Target(int side, Inputs const& in, double secondsAhead) {
    Body ahead = body_;
    double const t = std::isfinite(secondsAhead) ? std::clamp(secondsAhead, 0.0, 2.0) : 0.0;
    ahead.at = body_.at + Horizontal(body_.velocity) * t;
    Vec3 target = RestOf(side, ahead, in);
    // Never across the other foot (in the body's frame, from the predicted body): the left at least minWidth to the right's left.
    // Against both where the other foot is and, in the air, where it lands: neither the landing nor the swing passes it.
    Foot const& other = out_.feet[static_cast<std::size_t>(1 - side)];
    double const atLat = ToBody(other.at - ahead.at, body_.yaw).y;
    double const toLat = other.phase == Phase::Swing ? ToBody(other.to - ahead.at, body_.yaw).y : atLat;
    Vec3 local = ToBody(target - ahead.at, body_.yaw);
    double const width = Units(settings_.minWidthM);
    if (side == 0) {
        local.y = std::min(local.y, std::min(atLat, toLat) - width);
    } else {
        local.y = std::max(local.y, std::max(atLat, toLat) + width);
    }
    Vec3 const back = FromBody({local.x, local.y, 0.0}, body_.yaw);
    target = {ahead.at.x + back.x, ahead.at.y + back.y, body_.at.z};
    target.z = FloorUnder(in, target, body_.at.z);
    return target;
}

void Stepper::Lift(int side, Inputs const& in, Vec3 to, double toYaw, double seconds) {
    (void)in;
    Foot& f = out_.feet[static_cast<std::size_t>(side)];
    f.phase = Phase::Swing;
    f.swing = 0.0;
    f.from = f.at;
    f.from.z = f.at.z;
    f.fromYaw = f.yaw;
    f.to = to;
    f.toYaw = toYaw;
    f.swingSeconds = std::max(0.08, seconds);
    f.stepLength = Flat(to - f.at);
    ++out_.steps;
    ++out_.stepsBy[static_cast<std::size_t>(side)];
}

void Stepper::PlaceAtRest(Inputs const& in) {
    for (int side : {0, 1}) {
        Foot& f = out_.feet[static_cast<std::size_t>(side)];
        f = Foot{};
        f.at = RestOf(side, body_, in);
        f.at.z = FloorUnder(in, f.at, body_.at.z);
        f.yaw = body_.yaw;
        f.from = f.to = f.at;
        f.fromYaw = f.toYaw = f.yaw;
    }
    out_.mode = Mode::Standing;
    settleLeft_ = 0.0;
    phase_ = 0.0;
}

void Stepper::Advance(int side, Inputs const& in, double dt) {
    Foot& f = out_.feet[static_cast<std::size_t>(side)];
    if (f.phase != Phase::Swing) return;
    // A swing in the gait loop takes the loop's time as the speed changes (a foot lifted at a slow start keeps up).
    if (out_.mode == Mode::Stepping && out_.cadence > 0.0) {
        f.swingSeconds = std::max(0.08, out_.swingShare * 2.0 / out_.cadence);
    }
    f.swing = std::min(1.0, f.swing + (f.swingSeconds > 0.0 ? dt / f.swingSeconds : 1.0));
    double const remaining = (1.0 - f.swing) * f.swingSeconds;
    // The landing spot follows the body while the foot is in the air (RenIK's grounded foot, under the hip as it is now).
    double lead = 0.0;
    if (out_.mode == Mode::Stepping && out_.cadence > 0.0) {
        lead = 0.5 * (1.0 - out_.swingShare) * 2.0 / out_.cadence;  // half the stance: under the hip at mid-stance
    }
    f.to = Target(side, in, remaining + lead);
    f.toYaw = body_.yaw;
    double const t = f.swing;
    double const along = SwingAlong(t);
    Vec3 at = f.from + (f.to - f.from) * along;
    f.stepLength = Flat(f.to - f.from);
    double const lift = std::min(Units(settings_.liftMaxM), Units(settings_.liftM) + settings_.liftPerStep * f.stepLength);
    // The toe-off (heel up, early in the swing, from the step's length) and the heel strike (toe up, before touch-down).
    double const toe = settings_.toeOffDeg * kDegrees * Clamp01(f.stepLength / Units(0.6));
    double pitch = 0.0;
    if (t < 0.35) {
        double const k = 1.0 - t / 0.35;
        pitch = toe * k * k;
    } else if (t > 0.6) {
        pitch = -settings_.heelStrikeDeg * kDegrees * std::sin(kPi * (t - 0.6) / 0.4) * Clamp01(f.stepLength / Units(0.3));
    }
    at.z += lift * SwingHeight(t);
    f.pitch = pitch;
    f.yaw = f.fromYaw + WrapAngle(f.toYaw - f.fromYaw) * along;
    f.at = at;
    if (f.swing >= 1.0) {
        f.phase = Phase::Planted;
        f.swing = 0.0;
        f.at = f.to;
        f.yaw = f.toYaw;
        f.pitch = 0.0;
        if (out_.mode == Mode::Standing) {
            settleLeft_ = settings_.settleS;
        }
    }
}

Output const& Stepper::Step(Inputs const& in) {
    double const dt = std::isfinite(in.deltaSeconds) ? std::clamp(in.deltaSeconds, 0.0, 0.1) : 0.0;
    if (!Finite(in.body) || !std::isfinite(in.yaw)) {
        out_.valid = false;
        return out_;
    }
    if (in.legLength > 0.0 && std::isfinite(in.legLength)) stepLeg_ = in.legLength;
    if (!started_ || in.reset) {
        body_ = {in.body, in.yaw, {}};
        PlaceAtRest(in);
        if (started_) ++out_.resets;
        started_ = true;
        out_.speed = 0.0;
        out_.cadence = 0.0;
        out_.valid = true;
        return out_;
    }
    if (Flat(in.body - body_.at) > Units(settings_.teleportM)) {
        body_ = {in.body, in.yaw, {}};
        PlaceAtRest(in);
        ++out_.resets;
        out_.valid = true;
        return out_;
    }
    // The body's eased ground velocity (RenIK's head velocity, eased like its loop scaling).
    if (dt > 0.0) {
        Vec3 const raw = Horizontal(in.body - body_.at) * (1.0 / dt);
        double const k = 1.0 - std::exp(-settings_.speedEase * dt);
        body_.velocity = body_.velocity + (raw - body_.velocity) * k;
    }
    body_.at = in.body;
    body_.yaw = in.yaw;
    double const speed = Flat(body_.velocity);
    out_.speed = speed;
    double const mps = speed / (settings_.unitsPerMeter > 0.0 ? settings_.unitsPerMeter : 100.0);
    Stride const natural = StrideAt(speed, stepLeg_, settings_);
    Stride const stride = WithinReach(natural, speed, in.reach, settings_);
    out_.reachShortened = stride.length < natural.length - 1e-9;

    // Standing <-> stepping (RenIK's walk states; hysteresis between start and stop).
    if (out_.mode == Mode::Standing && mps > settings_.startMps) {
        out_.mode = Mode::Stepping;
        out_.cadence = stride.cadence;
        out_.swingShare = stride.swingShare;
        // The first foot (RenIK's initialize_loop): the one farther from where it should land; a tie, the side the body moves to.
        double const lead = 0.5 * (1.0 - stride.swingShare) * 2.0 / stride.cadence;
        double const swing = stride.swingShare * 2.0 / stride.cadence;
        double err[2] = {};
        for (int side : {0, 1}) {
            Foot const& f = out_.feet[static_cast<std::size_t>(side)];
            err[side] = f.phase == Phase::Swing ? -1.0 : Flat(Target(side, in, swing + lead) - f.at);
        }
        int first = err[1] >= err[0] ? 1 : 0;
        if (std::abs(err[1] - err[0]) < Units(0.02)) {
            first = ToBody(body_.velocity, body_.yaw).y < 0.0 ? 0 : 1;
        }
        // The left lifts at whole cycles, the right at halves: this tick's advance crosses the first foot's.
        phase_ = first == 0 ? -1e-9 : 0.5 - 1e-9;
    } else if (out_.mode == Mode::Stepping && mps < settings_.stopMps) {
        out_.mode = Mode::Standing;
        settleLeft_ = settings_.settleS;
    }

    if (out_.mode == Mode::Stepping) {
        out_.cadence = stride.cadence;
        out_.swingShare = stride.swingShare;
        double const before = phase_;
        phase_ += 0.5 * stride.cadence * dt;  // a foot's cycle is two steps
        double const swingSeconds = stride.swingShare * 2.0 / stride.cadence;
        double const lead = 0.5 * (1.0 - stride.swingShare) * 2.0 / stride.cadence;
        for (int side : {0, 1}) {
            double const offset = side == 0 ? 0.0 : 0.5;
            bool const lifts = std::floor(phase_ - offset) > std::floor(before - offset);
            Foot const& f = out_.feet[static_cast<std::size_t>(side)];
            if (lifts && f.phase == Phase::Planted) {
                Lift(side, in, Target(side, in, swingSeconds + lead), body_.yaw, swingSeconds);
            }
        }
        // Keeping up (a start, a speed-up, a change of direction): a planted foot left half again as far behind as the loop
        // leaves one lifts at once if the other is on the ground or past half its swing, and the loop takes its time from it.
        double const behindLimit = std::max(Units(settings_.balanceM), 1.5 * (speed * lead + Units(0.05)));
        for (int side : {0, 1}) {
            Foot const& f = out_.feet[static_cast<std::size_t>(side)];
            Foot const& other = out_.feet[static_cast<std::size_t>(1 - side)];
            double const behind = Flat(RestOf(side, body_, in) - f.at);
            // Both feet in the air only when this one is nearly out of the leg's reach (a run's start).
            bool const otherReady = other.phase == Phase::Planted || other.swing >= 0.5 || behind > 0.7 * Units(settings_.maxLagM);
            // Past the leg's reach (Inputs::reach) the drawn ankle can't stay on it anyway: it lifts whatever the other does.
            bool const outOfReach = in.reach > 0.0 && behind > in.reach;
            if (f.phase == Phase::Planted && ((otherReady && behind > behindLimit) || outOfReach)) {
                if (outOfReach) ++out_.reachLifts;
                Lift(side, in, Target(side, in, swingSeconds + lead), body_.yaw, swingSeconds);
                double const offset = side == 0 ? 0.0 : 0.5;
                // Forward to this foot's next lift in the loop (already taken): the other's comes half a cycle after it.
                phase_ = std::floor(phase_ - offset) + 1.0 + offset + 1e-9;
                break;
            }
        }
        if (phase_ > 1e6) phase_ = std::fmod(phase_, 1.0);
        // The toe-off before a lift: the heel rises in the last part of the stance (RenIK's ground-out tip-toe).
        for (int side : {0, 1}) {
            Foot& f = out_.feet[static_cast<std::size_t>(side)];
            if (f.phase != Phase::Planted) continue;
            double const offset = side == 0 ? 0.0 : 0.5;
            double const toNext = (std::floor(phase_ - offset) + 1.0 - (phase_ - offset)) * 2.0 / stride.cadence;  // seconds
            double const window = std::min(0.12, 0.25 * (1.0 - stride.swingShare) * 2.0 / stride.cadence);
            double const toe = settings_.toeOffDeg * kDegrees * Clamp01(stride.length / Units(0.6));
            f.pitch = window > 0.0 && toNext < window ? toe * (1.0 - toNext / window) : 0.0;
        }
    } else {
        out_.cadence = 0.0;
        out_.swingShare = 0.0;
        for (Foot& f : out_.feet) {
            if (f.phase == Phase::Planted) f.pitch = 0.0;
        }
        // Standing: one foot at a time steps back under its hip when it is too far from it, turned too far, or across the other.
        bool const anySwing = out_.feet[0].phase == Phase::Swing || out_.feet[1].phase == Phase::Swing;
        if (!anySwing) {
            bool const settling = settleLeft_ > 0.0;
            double const distLimit = Units(settling ? settings_.settleM : settings_.balanceM);
            double const turnLimit = (settling ? settings_.settleTurnDeg : settings_.turnDeg) * kDegrees;
            double const lateralL = ToBody(out_.feet[0].at - body_.at, body_.yaw).y;
            double const lateralR = ToBody(out_.feet[1].at - body_.at, body_.yaw).y;
            bool const crossed = lateralL > lateralR - 0.5 * Units(settings_.minWidthM);
            int pick = -1;
            double worst = 1.0;
            for (int side : {0, 1}) {
                Foot const& f = out_.feet[static_cast<std::size_t>(side)];
                double const dist = Flat(RestOf(side, body_, in) - f.at);
                double const turn = std::abs(WrapAngle(body_.yaw - f.yaw));
                double score = std::max(distLimit > 0.0 ? dist / distLimit : 0.0, turnLimit > 0.0 ? turn / turnLimit : 0.0);
                if (crossed) score = std::max(score, 1.5 + dist / std::max(1.0, distLimit));
                if (score > worst) {
                    worst = score;
                    pick = side;
                }
            }
            if (pick >= 0) {
                double const swingSeconds = settings_.standSwingS;
                Lift(pick, in, Target(pick, in, swingSeconds), body_.yaw, swingSeconds);
            }
        }
    }
    for (int side : {0, 1}) {
        Advance(side, in, dt);
    }
    // A planted foot the steps can't follow: both feet back under the hips at once (one alone could land across the other).
    for (int side : {0, 1}) {
        Foot const& f = out_.feet[static_cast<std::size_t>(side)];
        if (f.phase == Phase::Planted && Flat(f.at - body_.at) > Units(settings_.maxLagM)) {
            Mode const mode = out_.mode;
            double const phase = phase_;
            PlaceAtRest(in);
            out_.mode = mode;
            phase_ = phase;
            ++out_.resets;
            break;
        }
    }
    double const footLength = Units(settings_.footLengthM);
    for (Foot& f : out_.feet) {
        f.raise = f.pitch > 0.0 ? 0.7 * footLength * std::sin(f.pitch) : 0.25 * footLength * std::sin(-f.pitch);
    }
    settleLeft_ = std::max(0.0, settleLeft_ - dt);
    out_.valid = true;
    return out_;
}

std::optional<ArmGoal> StepLegGoal(std::span<Transform const> pose, std::span<int const> parents, ArmChain const& leg, Vec3 sole,
    Vec3 footForward, double pitch, double raise, BodyFrame const& body) {
    int const count = static_cast<int>(pose.size());
    if (leg.upper < 0 || leg.fore < 0 || leg.hand < 0 || leg.upper >= count || leg.fore >= count || leg.hand >= count ||
        static_cast<int>(parents.size()) != count || !Finite(sole) || !Finite(footForward) || !std::isfinite(pitch) ||
        !std::isfinite(raise)) {
        return std::nullopt;
    }
    Vec3 const up = Normalize(body.up, {0.0, 0.0, 1.0});
    // The ankle's height over its foot's lowest bone (the toe), as this pose stands the foot.
    double lowest = Dot(pose[static_cast<std::size_t>(leg.hand)].translation, up);
    for (int i = leg.hand + 1; i < count; ++i) {
        int p = parents[static_cast<std::size_t>(i)];
        int guard = 0;
        while (p > leg.hand && guard++ < 64) p = parents[static_cast<std::size_t>(p)];
        if (p == leg.hand) {
            lowest = std::min(lowest, Dot(pose[static_cast<std::size_t>(i)].translation, up));
        }
    }
    double const ankleUp = Dot(pose[static_cast<std::size_t>(leg.hand)].translation, up) - lowest;
    auto flat = [&](Vec3 v, Vec3 fallback) {
        Vec3 const h = v - up * Dot(v, up);
        return Length(h) > 1e-9 ? h * (1.0 / Length(h)) : fallback;
    };
    Vec3 const facing = flat(body.forward, {1.0, 0.0, 0.0});
    Vec3 const want = flat(footForward, facing);
    // The turn about up from the body's facing to the foot's (the shorter way; straight back: half a turn about up).
    double const angle = std::atan2(Dot(Cross(facing, want), up), Dot(facing, want));
    double const half = 0.5 * angle;
    Quat const turn{up.x * std::sin(half), up.y * std::sin(half), up.z * std::sin(half), std::cos(half)};
    Vec3 const right = Normalize(Cross(up, want), Normalize(body.right, {0.0, 1.0, 0.0}));
    double const halfPitch = 0.5 * pitch;
    Quat const tilt{right.x * std::sin(halfPitch), right.y * std::sin(halfPitch), right.z * std::sin(halfPitch), std::cos(halfPitch)};
    ArmGoal goal;
    goal.wrist = sole + up * (ankleUp + raise);
    goal.hasRotation = true;
    goal.rotation = Normalize(tilt * (turn * pose[static_cast<std::size_t>(leg.hand)].rotation));
    goal.hasPole = true;
    goal.pole = want;
    goal.maxStretch = 1.0;
    return goal;
}

std::optional<Vec3> InNextFrame(Affine const& previousToWorld, Affine const& nowToWorld, Affine const& nowToComponent, Vec3 world,
    bool direction, double maxMove, double maxTurnRadians) {
    // The next frame: the origin moved on by the tick's displacement d (as a pawn moves: its velocity, whatever it turns),
    // the axes turned on by the tick's turn T = now x previous^-1: next(c) = T(now's axes c) + origin + d. So
    // next^-1(p) = now^-1(origin + T^-1(p - origin - d)), T^-1 v = previous(now^-1 v) as directions.
    Vec3 const originNow = TransformPoint(nowToWorld, {});
    Vec3 const originBefore = TransformPoint(previousToWorld, {});
    if (!Finite(originNow) || !Finite(originBefore) || !Finite(world) || Length(originNow - originBefore) > maxMove) {
        return std::nullopt;
    }
    for (Vec3 axis : {Vec3{1.0, 0.0, 0.0}, Vec3{0.0, 1.0, 0.0}}) {
        Vec3 const a = Normalize(TransformDirection(nowToWorld, axis), {});
        Vec3 const b = Normalize(TransformDirection(previousToWorld, axis), {});
        double const cosine = std::clamp(Dot(a, b), -1.0, 1.0);
        if (!std::isfinite(cosine) || std::acos(cosine) > maxTurnRadians) {
            return std::nullopt;
        }
    }
    Vec3 const out = direction
        ? TransformDirection(nowToComponent, TransformDirection(previousToWorld, TransformDirection(nowToComponent, world)))
        : TransformPoint(nowToComponent, originNow + TransformDirection(previousToWorld, TransformDirection(nowToComponent,
              world - originNow - (originNow - originBefore))));
    if (!Finite(out)) return std::nullopt;
    return out;
}

double StepDrop(std::span<Transform const> pose, std::span<ArmChain const> legs, std::span<Vec3 const> ankles, Vec3 up, double maxDrop,
    double reachFraction) {
    if (!(maxDrop > 0.0) || !std::isfinite(maxDrop) || legs.size() != ankles.size()) return 0.0;
    Vec3 const u = Normalize(up, {0.0, 0.0, 1.0});
    int const count = static_cast<int>(pose.size());
    double drop = 0.0;
    for (std::size_t k = 0; k < legs.size(); ++k) {
        ArmChain const& leg = legs[k];
        if (leg.upper < 0 || leg.fore < 0 || leg.hand < 0 || leg.upper >= count || leg.fore >= count || leg.hand >= count ||
            !Finite(ankles[k])) {
            continue;
        }
        Vec3 const hip = pose[static_cast<std::size_t>(leg.upper)].translation;
        Vec3 const knee = pose[static_cast<std::size_t>(leg.fore)].translation;
        Vec3 const ankle = pose[static_cast<std::size_t>(leg.hand)].translation;
        double const reach = reachFraction * (Length(knee - hip) + Length(ankle - knee));
        Vec3 const d = ankles[k] - hip;
        double const down = -Dot(d, u);  // how far below the hip the goal is
        Vec3 const across = d + u * down;
        double const flat2 = Dot(across, across);
        double const room2 = reach * reach - flat2;
        // The hip lowered by `drop` reaches the goal when down - drop <= sqrt(reach^2 - across^2); out of reach across: all of it.
        double const need = room2 > 0.0 ? down - std::sqrt(room2) : maxDrop;
        drop = std::max(drop, need);
    }
    return std::clamp(drop, 0.0, maxDrop);
}

} // namespace mevr::ik::stepping
