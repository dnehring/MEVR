// SPDX-License-Identifier: MIT
#include "core/vr/GunGrips.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::vr::gun_grips {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;

Vec Sub(Vec const& a, Vec const& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
double Length(Vec const& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

struct Axes {
    Vec forward, right, up;
};
Axes AxesOf(double yawDeg, double pitchDeg) {
    double const cy = std::cos(yawDeg * kDeg), sy = std::sin(yawDeg * kDeg);
    double const cp = std::cos(pitchDeg * kDeg), sp = std::sin(pitchDeg * kDeg);
    return {{cp * cy, cp * sy, sp}, {-sy, cy, 0.0}, {-sp * cy, -sp * sy, cp}};
}

// A step of `value` toward `target`: the smoothing, then the slew limit.
double Approach(double value, double target, double dt, Settings const& s, bool wrap) {
    double const diff = wrap ? Wrap(target - value) : target - value;
    double step = s.followS > 1e-4 ? diff * (1.0 - std::exp(-dt / s.followS)) : diff;
    double const limit = std::max(0.0, s.slewDegS) * dt;
    step = std::clamp(step, -limit, limit);
    return wrap ? Wrap(value + step) : value + step;
}

} // namespace

double Wrap(double deg) {
    if (!std::isfinite(deg)) return 0.0;
    deg = std::fmod(deg, 360.0);
    if (deg > 180.0) deg -= 360.0;
    if (deg <= -180.0) deg += 360.0;
    return deg;
}

Vec ToWorld(Vec const& pivot, double yawDeg, double pitchDeg, Vec const& local) {
    Axes const a = AxesOf(yawDeg, pitchDeg);
    return {pivot.x + a.forward.x * local.x + a.right.x * local.y + a.up.x * local.z,
        pivot.y + a.forward.y * local.x + a.right.y * local.y + a.up.y * local.z,
        pivot.z + a.forward.z * local.x + a.right.z * local.y + a.up.z * local.z};
}

Vec ToLocal(Vec const& pivot, double yawDeg, double pitchDeg, Vec const& world) {
    Axes const a = AxesOf(yawDeg, pitchDeg);
    Vec const d = Sub(world, pivot);
    auto dot = [](Vec const& u, Vec const& v) { return u.x * v.x + u.y * v.y + u.z * v.z; };
    return {dot(d, a.forward), dot(d, a.right), dot(d, a.up)};
}

Vec Forward(double yawDeg, double pitchDeg) {
    return AxesOf(yawDeg, pitchDeg).forward;
}

void Grips::Seed(double yawDeg, double pitchDeg) {
    yaw_ = Wrap(yawDeg);
    pitch_ = std::isfinite(pitchDeg) ? pitchDeg : 0.0;
}

void Grips::Reset() {
    holds_ = {};
    squeezed_ = {};
    near_ = {};
    trigger_ = {};
}

Output Grips::Step(Input const& in, Settings const& s) {
    Output out;
    double const dt = std::clamp(std::isfinite(in.deltaSeconds) ? in.deltaSeconds : 0.0, 0.0, 0.25);
    double const upm = in.unitsPerMeter > 0.0 ? in.unitsPerMeter : 100.0;
    int const handleCount = std::clamp(in.handleCount, 0, 2);
    auto handleWorld = [&](int h) { return ToWorld(in.pivot, in.baseYawDeg + yaw_, pitch_, in.handles[static_cast<std::size_t>(h)]); };

    if (!in.active || handleCount == 0) {
        for (int i = 0; i < 2; ++i) {
            if (holds_[static_cast<std::size_t>(i)].handle >= 0) out.events[static_cast<std::size_t>(i)] = Event::Released;
        }
        Reset();
    } else {
        double const radius = std::max(0.0, s.grabRadiusM) * upm;
        for (int i = 0; i < 2; ++i) {
            auto const ui = static_cast<std::size_t>(i);
            Hand const& hand = in.hands[ui];
            Hold& hold = holds_[ui];
            bool const wasSqueezed = squeezed_[ui];
            if (hand.tracked) {
                squeezed_[ui] = squeezed_[ui] ? hand.squeeze >= kGripOff : hand.squeeze >= kGripOn;
                trigger_[ui] = trigger_[ui] ? hand.trigger >= kTriggerOff : hand.trigger >= kTriggerOn;
            }
            if (!hand.tracked) {
                if (hold.handle >= 0) {
                    hold.lostS += dt;
                    if (hold.lostS > kTrackingGraceS) {
                        hold = Hold{};
                        out.events[ui] = Event::Released;
                    }
                }
                near_[ui] = false;
                squeezed_[ui] = false;
                trigger_[ui] = false;
                continue;
            }
            hold.lostS = 0.0;
            // The nearest handle the other hand doesn't hold.
            int nearest = -1;
            double best = radius;
            for (int h = 0; h < handleCount; ++h) {
                if (holds_[ui ^ 1u].handle == h) continue;
                double const d = Length(Sub(hand.grip, handleWorld(h)));
                if (d <= best) {
                    best = d;
                    nearest = h;
                }
            }
            bool const isNear = nearest >= 0 && hold.handle < 0;
            if (isNear && !near_[ui]) out.events[ui] = Event::Near;
            near_[ui] = isNear;
            if (hold.handle < 0 && isNear && squeezed_[ui] && !wasSqueezed) {
                Vec const v = Sub(hand.grip, in.pivot);
                double const flat = std::hypot(v.x, v.y);
                hold.handle = nearest;
                hold.yaw0 = hold.lastYaw = yaw_;
                hold.pitch0 = hold.lastPitch = pitch_;
                hold.azimuth0 = std::atan2(v.y, v.x) / kDeg;
                hold.elevation0 = std::atan2(v.z, flat) / kDeg;
                hold.sign = in.handles[static_cast<std::size_t>(nearest)].x < 0.0 ? -1.0 : 1.0;
                hold.yawValid = flat >= kMinFlatM * upm;
                out.events[ui] = Event::Grabbed;
                near_[ui] = false;
            } else if (hold.handle >= 0 && !squeezed_[ui]) {
                hold = Hold{};
                out.events[ui] = Event::Released;
            }
        }
        // What each holding hand wants: the rigid turn that keeps its handle with it.
        double sumYaw = 0.0, sumPitch = 0.0;
        int count = 0;
        for (int i = 0; i < 2; ++i) {
            auto const ui = static_cast<std::size_t>(i);
            Hold& hold = holds_[ui];
            if (hold.handle < 0) continue;
            Hand const& hand = in.hands[ui];
            if (hand.tracked) {
                Vec const v = Sub(hand.grip, in.pivot);
                double const flat = std::hypot(v.x, v.y);
                double const azimuth = std::atan2(v.y, v.x) / kDeg;
                double const elevation = std::atan2(v.z, flat) / kDeg;
                if (flat >= kMinFlatM * upm) {
                    if (!hold.yawValid) {  // taken on the axis: its yaw counts from here
                        hold.yawValid = true;
                        hold.azimuth0 = azimuth;
                        hold.yaw0 = hold.lastYaw;
                    }
                    // Unwrapped: a hand carried more than half round keeps turning the gun the same way.
                    double const step = Wrap(azimuth - hold.azimuth0 - Wrap(hold.lastYaw - hold.yaw0));
                    hold.lastYaw = hold.lastYaw + step;
                }
                hold.lastPitch = hold.pitch0 + hold.sign * (elevation - hold.elevation0);
            }
            sumYaw += Wrap(hold.lastYaw - yaw_);
            sumPitch += hold.lastPitch;
            ++count;
        }
        if (count > 0) {
            double targetYaw = yaw_ + sumYaw / count;
            double targetPitch = sumPitch / count;
            if (s.yawClampDeg > 0.0) targetYaw = std::clamp(Wrap(targetYaw), -s.yawClampDeg, s.yawClampDeg);
            targetPitch = std::clamp(targetPitch, -std::max(0.0, s.pitchDownDeg), std::max(0.0, s.pitchUpDeg));
            out.targetYawDeg = Wrap(targetYaw);
            out.targetPitchDeg = targetPitch;
            yaw_ = Approach(yaw_, targetYaw, dt, s, true);
            pitch_ = Approach(pitch_, targetPitch, dt, s, false);
            out.held = true;
        } else {
            out.targetYawDeg = yaw_;
            out.targetPitchDeg = pitch_;
        }
        for (int i = 0; i < 2; ++i) {
            auto const ui = static_cast<std::size_t>(i);
            out.holds[ui] = holds_[ui].handle;
            out.atHandle[ui] = near_[ui];
            if (holds_[ui].handle >= 0 && trigger_[ui] && (s.eitherHandFires || i == kRight)) out.fire = true;
        }
    }
    out.yawDeg = yaw_;
    out.pitchDeg = pitch_;
    for (int h = 0; h < 2; ++h) {
        out.handleWorld[static_cast<std::size_t>(h)] = h < handleCount ? handleWorld(h) : in.pivot;
    }
    return out;
}

Seat PlaceSeat(SeatInput const& in) {
    double const upm = in.unitsPerMeter > 0.0 ? in.unitsPerMeter : 100.0;
    double const cameraYaw = in.faceYawDeg - in.headYawDeg;
    double const c = std::cos(cameraYaw * kDeg), sn = std::sin(cameraYaw * kDeg);
    // The head's offset from the camera in the world (a level camera: its axes are the yaw's).
    double const ox = in.headOffset.x * c - in.headOffset.y * sn;
    double const oy = in.headOffset.x * sn + in.headOffset.y * c;
    Vec const camera{in.eye.x - ox, in.eye.y - oy, in.floorZ + in.eyeHeightM * upm - in.headOffset.z};
    double const gc = std::cos(in.gunYawDeg * kDeg), gs = std::sin(in.gunYawDeg * kDeg);
    Vec const d = Sub(camera, in.gunLocation);
    Seat seat;
    seat.cameraLocal = {d.x * gc + d.y * gs, -d.x * gs + d.y * gc, d.z};
    seat.cameraYawLocalDeg = Wrap(cameraYaw - in.gunYawDeg);
    return seat;
}

Camera SeatCamera(Seat const& seat, Vec const& gunLocation, double gunYawDeg) {
    double const c = std::cos(gunYawDeg * kDeg), s = std::sin(gunYawDeg * kDeg);
    Camera camera;
    camera.location = {gunLocation.x + seat.cameraLocal.x * c - seat.cameraLocal.y * s,
        gunLocation.y + seat.cameraLocal.x * s + seat.cameraLocal.y * c, gunLocation.z + seat.cameraLocal.z};
    camera.yawDeg = Wrap(gunYawDeg + seat.cameraYawLocalDeg);
    return camera;
}

} // namespace mevr::vr::gun_grips
