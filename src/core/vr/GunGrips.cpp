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

// A hand about the gun: its azimuth about the yaw axis (the yaw centre where one is given, else the pivot) and its flat distance
// from it, its elevation about the pivot (the pitch axis).
struct HandAngles {
    double azimuth = 0.0;
    double elevation = 0.0;
    double flatYaw = 0.0;
};
HandAngles AnglesOf(Input const& in, Vec const& grip) {
    Vec const v = Sub(grip, in.pivot);
    Vec const c = in.hasYawCentre ? Sub(grip, in.yawCentre) : v;
    return {std::atan2(c.y, c.x) / kDeg, std::atan2(v.z, std::hypot(v.x, v.y)) / kDeg, std::hypot(c.x, c.y)};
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

int Grips::Adopt(Input const& in, std::array<int, 2> const& handleOf) {
    double const upm = in.unitsPerMeter > 0.0 ? in.unitsPerMeter : 100.0;
    int const handleCount = std::clamp(in.handleCount, 0, 2);
    int count = 0;
    for (int i = 0; i < 2; ++i) {
        auto const ui = static_cast<std::size_t>(i);
        Hand const& hand = in.hands[ui];
        int const h = handleOf[ui];
        Hold& hold = holds_[ui];
        hold = Hold{};
        if (!hand.tracked || h < 0 || h >= handleCount || hand.squeeze < kGripOff || holds_[ui ^ 1u].handle == h) {
            squeezed_[ui] = hand.tracked && hand.squeeze >= kGripOff;
            continue;
        }
        HandAngles const a = AnglesOf(in, hand.grip);
        double const flat = a.flatYaw;
        hold.handle = h;
        hold.yaw0 = hold.lastYaw = yaw_;
        hold.pitch0 = hold.lastPitch = pitch_;
        hold.azimuth0 = a.azimuth;
        hold.elevation0 = a.elevation;
        hold.sign = in.handles[static_cast<std::size_t>(h)].x < 0.0 ? -1.0 : 1.0;
        hold.yawValid = flat >= kMinFlatM * upm;
        squeezed_[ui] = true;
        near_[ui] = false;
        trigger_[ui] = hand.trigger >= kTriggerOn;
        ++count;
    }
    return count;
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
                HandAngles const a = AnglesOf(in, hand.grip);
                double const flat = a.flatYaw;
                hold.handle = nearest;
                hold.yaw0 = hold.lastYaw = yaw_;
                hold.pitch0 = hold.lastPitch = pitch_;
                hold.azimuth0 = a.azimuth;
                hold.elevation0 = a.elevation;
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
                HandAngles const a = AnglesOf(in, hand.grip);
                double const flat = a.flatYaw;
                double const azimuth = a.azimuth;
                double const elevation = a.elevation;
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
    camera.pitchDeg = seat.cameraPitchDeg;
    return camera;
}

Vec CameraForEye(Vec const& eye, double yawDeg, double pitchDeg, Vec const& offset) {
    Axes const a = AxesOf(yawDeg, pitchDeg);
    return {eye.x - (a.forward.x * offset.x + a.right.x * offset.y + a.up.x * offset.z),
        eye.y - (a.forward.y * offset.x + a.right.y * offset.y + a.up.y * offset.z),
        eye.z - (a.forward.z * offset.x + a.right.z * offset.y + a.up.z * offset.z)};
}

Seat HoldSeat(Vec const& cameraWorld, double cameraYawDeg, double cameraPitchDeg, Vec const& gunLocation, double gunYawDeg) {
    double const gc = std::cos(gunYawDeg * kDeg), gs = std::sin(gunYawDeg * kDeg);
    Vec const d = Sub(cameraWorld, gunLocation);
    Seat seat;
    seat.cameraLocal = {d.x * gc + d.y * gs, -d.x * gs + d.y * gc, d.z};
    seat.cameraYawLocalDeg = Wrap(cameraYawDeg - gunYawDeg);
    seat.cameraPitchDeg = std::isfinite(cameraPitchDeg) ? cameraPitchDeg : 0.0;
    return seat;
}

// ---- Walk up and grip ------------------------------------------------------------------------------------------------------

void WalkUp::Reset() {
    *this = WalkUp{};
}

WalkUpOutput WalkUp::Step(WalkUpInput const& in, WalkUpSettings const& s) {
    WalkUpOutput out;
    int const handleCount = std::clamp(in.handleCount, 0, 2);
    if (!in.active || handleCount < 2) {
        for (int i = 0; i < 2; ++i) {
            if (closed_[static_cast<std::size_t>(i)] >= 0) out.events[static_cast<std::size_t>(i)] = Event::Released;
        }
        Reset();
        return out;
    }
    double const upm = in.unitsPerMeter > 0.0 ? in.unitsPerMeter : 100.0;
    double const grab = std::max(0.0, s.grabRadiusM) * upm;
    double const keep = std::max(s.grabRadiusM, s.keepRadiusM) * upm;
    for (int i = 0; i < 2; ++i) {
        auto const ui = static_cast<std::size_t>(i);
        Hand const& hand = in.hands[ui];
        bool const wasSqueezed = squeezed_[ui];
        if (!hand.tracked) {
            if (closed_[ui] >= 0) out.events[ui] = Event::Released;
            closed_[ui] = -1;
            squeezed_[ui] = false;
            near_[ui] = false;
            continue;
        }
        squeezed_[ui] = squeezed_[ui] ? hand.squeeze >= kGripOff : hand.squeeze >= kGripOn;
        if (closed_[ui] >= 0) {
            double const d = Length(Sub(hand.grip, in.handles[static_cast<std::size_t>(closed_[ui])]));
            if (!squeezed_[ui] || d > keep) {
                closed_[ui] = -1;
                out.events[ui] = Event::Released;
            }
            continue;
        }
        int nearest = -1;
        double best = grab;
        for (int h = 0; h < handleCount; ++h) {
            if (closed_[ui ^ 1u] == h) continue;
            double const d = Length(Sub(hand.grip, in.handles[static_cast<std::size_t>(h)]));
            if (d <= best) {
                best = d;
                nearest = h;
            }
        }
        bool const isNear = nearest >= 0;
        if (isNear && !near_[ui]) out.events[ui] = Event::Near;
        near_[ui] = isNear;
        if (isNear && squeezed_[ui] && !wasSqueezed) {
            closed_[ui] = nearest;
            near_[ui] = false;
            out.events[ui] = Event::Grabbed;
        }
    }
    for (int i = 0; i < 2; ++i) {
        out.closed[static_cast<std::size_t>(i)] = closed_[static_cast<std::size_t>(i)];
        out.atHandle[static_cast<std::size_t>(i)] = near_[static_cast<std::size_t>(i)];
    }
    if (!manned_ && closed_[0] >= 0 && closed_[1] >= 0 && closed_[0] != closed_[1]) {
        manned_ = true;
        out.man = true;
    }
    return out;
}

void LeaveTimer::Reset() {
    *this = LeaveTimer{};
}

LeaveStep LeaveTimer::Step(double deltaSeconds, bool held, bool allowed, LeaveSettings const& s) {
    double const dt = std::clamp(std::isfinite(deltaSeconds) ? deltaSeconds : 0.0, 0.0, 0.25);
    if (held) {
        everHeld_ = true;
        answered_ = false;  // held again after a locked-in let-go: a new let-go is a new question
        releasedS_ = 0.0;
        return LeaveStep::Holding;
    }
    if (!everHeld_ || answered_) return LeaveStep::Idle;
    releasedS_ += dt;
    if (releasedS_ < std::max(0.0, s.afterS)) return LeaveStep::Counting;
    answered_ = true;
    return s.releaseLeaves && allowed ? LeaveStep::Leave : LeaveStep::LockedIn;
}

void HandBack::Start() {
    Reset();
    active_ = true;
}

HandBackOutput HandBack::Step(HandBackInput const& in, HandBackSettings const& s) {
    HandBackOutput out;
    if (!active_) return out;
    double const dt = std::clamp(std::isfinite(in.deltaSeconds) ? in.deltaSeconds : 0.0, 0.0, 0.25);
    double const upm = in.unitsPerMeter > 0.0 ? in.unitsPerMeter : 100.0;
    t_ += dt;
    sinceTryS_ += dt;
    out.write = true;
    out.camera = {in.held, in.heldYawDeg, in.heldPitchDeg};
    auto finish = [&](bool eased, bool timedOut) {
        out.write = false;
        out.done = true;
        out.eased = eased;
        out.timedOut = timedOut;
        active_ = false;
    };
    // A ride that ends in a scene (Rannoch's chase: Legion's, 1.9 km away): the held view would hide its first seconds.
    if (in.scene) {
        finish(false, false);
        out.toScene = true;
        return out;
    }
    if (t_ >= s.maxS) {
        finish(false, true);
        return out;
    }
    if (!in.onFoot) {
        stillS_ = onFootS_ = 0.0;
        return out;  // the exit still runs (the gun's mode, its exit action): hold
    }
    onFootS_ += dt;
    stillS_ = in.pawnStill ? stillS_ + dt : 0.0;
    if (!in.gameValid) return out;
    double const dx = in.held.x - in.game.x, dy = in.held.y - in.game.y;
    double const flatM = std::hypot(dx, dy) / upm;
    double const yawOff = Wrap(in.heldYawDeg - in.gameYawDeg);
    if (easeT_ >= 0.0) {
        easeT_ += dt;
        double const k = s.easeS > 1e-4 ? std::clamp(easeT_ / s.easeS, 0.0, 1.0) : 1.0;
        double const e = k * k * (3.0 - 2.0 * k);
        // From the held camera toward the game's, which keeps moving with the pawn: the last frames are the game's.
        out.camera.location = {in.held.x + (in.game.x - in.held.x) * e, in.held.y + (in.game.y - in.held.y) * e,
            in.held.z + (in.game.z - in.held.z) * e};
        out.camera.yawDeg = Wrap(in.heldYawDeg + Wrap(in.gameYawDeg - in.heldYawDeg) * e);
        out.camera.pitchDeg = in.heldPitchDeg + (in.gamePitchDeg - in.heldPitchDeg) * e;
        if (k >= 1.0) finish(true, false);
        return out;
    }
    if (flatM <= s.matchM && std::abs(yawOff) <= s.matchDeg) {
        matchedS_ += dt;
        if (tries_ > 0 || matchedS_ >= 0.1) finish(false, false);  // the same view: let go at once
        return out;
    }
    matchedS_ = 0.0;
    if (onFootS_ < s.matchWaitS) return out;  // the game's camera may still be on its way under the held view: hold
    bool const settled = stillS_ >= s.settleS || onFootS_ >= s.settleMaxS;
    if (!settled) return out;
    if (tries_ < s.tries) {
        if (sinceTryS_ >= s.tryGapS) {
            out.place = true;
            out.moveX = dx;
            out.moveY = dy;
            out.turnDeg = yawOff;
            ++tries_;
            sinceTryS_ = 0.0;
        }
        return out;
    }
    if (sinceTryS_ >= s.tryGapS) easeT_ = 0.0;  // the last try had its chance: ease the rest
    return out;
}

BodyDecision DecideBody(BodyInput const& in, BodySettings const& s) {
    BodyDecision out;
    auto stand = [&](BodyWhy why) {
        out.posed = false;
        out.why = why;
        // In first person at the gun a driver the pipeline doesn't pose shows the game's authored gunner: hidden (the old rule).
        // A frame missing for a moment (a hitch) is not a reason to hide him: the next tick poses him again.
        out.hidden = in.seated && in.firstPerson && s.hideFallback && why != BodyWhy::NoFrame && why != BodyWhy::NoDriver;
        return out;
    };
    if (!in.seated) return stand(BodyWhy::NotSeated);
    if (!in.setting) return stand(BodyWhy::Off);
    if (!in.firstPerson) return stand(BodyWhy::NotFirstPerson);
    if (!in.driver) return stand(BodyWhy::NoDriver);
    if (!std::isfinite(in.driverFromEyesM) || in.driverFromEyesM > std::max(0.0, s.maxApartM)) return stand(BodyWhy::TooFar);
    if (!in.frame) return stand(BodyWhy::NoFrame);
    out.posed = true;
    out.hidden = false;
    out.why = BodyWhy::Posed;
    return out;
}

char const* Describe(BodyWhy why) {
    switch (why) {
    case BodyWhy::Posed: return "the body is the player's at the gun (posed as on foot)";
    case BodyWhy::Off: return "[MountedGun] body 0";
    case BodyWhy::NotSeated: return "no gun manned";
    case BodyWhy::NotFirstPerson: return "the view isn't at the gun yet";
    case BodyWhy::NoDriver: return "the gun has no driver with a skeleton";
    case BodyWhy::NoFrame: return "no fresh view frame at the gun";
    case BodyWhy::TooFar: return "the driver stands too far from the eyes (a script's possession)";
    }
    return "?";
}

HandBackSettings ShutDownHandBack() {
    HandBackSettings s;
    s.settleS = 0.0;     // no exit animation to wait out: the pawn was put back where it stood
    s.settleMaxS = 0.0;
    s.matchWaitS = 1.5;  // ...but the game's camera blends from the gun's to the on-foot one: wait for it, don't chase it
    return s;
}

UseStep DecideUse(UseInput const& in, UseSettings const& settings) {
    if (in.ours || !in.vrOnFoot || settings.fromAfar || !in.walkUpOn || in.manned || !(in.gripsFromEyesM >= 0.0)) return UseStep::Game;
    return in.gripsFromEyesM <= std::max(0.0, settings.reachM) ? UseStep::ManHere : UseStep::Refuse;
}

char const* Describe(UseStep step) {
    switch (step) {
    case UseStep::Game: return "the game's own route";
    case UseStep::ManHere: return "manned where the player stands (the walk-up's way)";
    case UseStep::Refuse: return "refused: walk up to it";
    }
    return "?";
}

Keep KeepsPlayer(KeepInput const& in) {
    if (!in.allowedToLeave) return Keep::NotAllowed;
    if (in.movableBase || in.measuredMoving) return Keep::MovingBase;
    return Keep::Free;
}

char const* Describe(Keep keep) {
    switch (keep) {
    case Keep::Free: return "the player may leave it";
    case Keep::NotAllowed: return "keeps the player: bAllowedToLeave 0";
    case Keep::MovingBase: return "keeps the player: a moving base";
    }
    return "?";
}

} // namespace mevr::vr::gun_grips
