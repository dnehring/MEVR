// SPDX-License-Identifier: MIT
#include "core/ik/GunToss.hpp"

#include "core/ik/TwoHand.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace mevr::ik::gun_toss {
namespace {

constexpr double kComAlongBore = 0.4;     // the centre of mass, this far from the wrist toward the muzzle
constexpr double kHandleAlongBore = 0.6;  // the handle a hand catches: the wrist to this far toward the muzzle
constexpr double kMaxStep = 0.1;          // one update at most (s): a hitch never throws the gun through a wall
constexpr double kHeldThrough = 1e6;      // a grip already down when the flight began: never a new squeeze
constexpr double kUp = 1e9;               // a grip that's up
constexpr int kStuckBounces = 12;         // this many bounces and still slow: it lies where it is (a corner)

Quat AxisAngle(Vec3 axis, double radians) {
    double const length = Length(axis);
    if (!(length > 1e-12) || !std::isfinite(radians)) {
        return {};
    }
    double const s = std::sin(radians * 0.5) / length;
    return Normalize(Quat{axis.x * s, axis.y * s, axis.z * s, std::cos(radians * 0.5)});
}

double Smooth(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

bool Finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// The carrier's rotation for a gun lying on its side on a surface of normal `n`: its side along the normal (the side
// nearer it now), its bore along the surface where it points now.
Quat RestRotation(Quat now, Gun const& gun, Vec3 n) {
    Vec3 const barrel = Normalize(gun.barrel, {1.0, 0.0, 0.0});
    Vec3 const side = Normalize(Cross(barrel, gun.up), {0.0, 1.0, 0.0});
    Vec3 const up = Cross(side, barrel);
    Vec3 const sideWorld = Rotate(now, side);
    Vec3 const sideTo = Dot(sideWorld, n) >= 0.0 ? n : n * -1.0;
    Vec3 const barrelWorld = Rotate(now, barrel);
    Vec3 fallback = Cross(n, {1.0, 0.0, 0.0});
    if (Length(fallback) < 0.1) {
        fallback = Cross(n, {0.0, 1.0, 0.0});
    }
    Vec3 const barrelTo = Normalize(barrelWorld - n * Dot(barrelWorld, n), Normalize(fallback, {1.0, 0.0, 0.0}));
    Vec3 const upTo = Cross(sideTo, barrelTo);
    Quat const from = FromAxes(barrel, up, side);
    Quat const to = FromAxes(barrelTo, upTo, sideTo);
    return Normalize(to * Conjugate(from));
}

} // namespace

char const* PhaseName(Phase phase) {
    switch (phase) {
    case Phase::Held: return "held";
    case Phase::Flying: return "flying";
    case Phase::Resting: return "lying";
    case Phase::Caught: return "caught";
    case Phase::Returning: return "going back";
    }
    return "?";
}

char const* EventName(Event event) {
    switch (event) {
    case Event::None: return "none";
    case Event::Tossed: return "tossed";
    case Event::Bounced: return "bounced";
    case Event::Rested: return "rested";
    case Event::Caught: return "caught";
    case Event::PickedUp: return "picked up";
    case Event::Return: return "return";
    case Event::Done: return "done";
    }
    return "?";
}

Vec3 CentreOfMass(Gun const& gun) {
    return gun.muzzle * kComAlongBore;
}

Segment Handle(Gun const& gun, Transform const& carrier) {
    return {carrier.translation, Apply(carrier, gun.muzzle * kHandleAlongBore)};
}

double DistanceToSegment(Vec3 p, Segment const& s) {
    Vec3 const ab = s.b - s.a;
    double const ll = Dot(ab, ab);
    double const t = ll > 1e-12 ? std::clamp(Dot(p - s.a, ab) / ll, 0.0, 1.0) : 0.0;
    return Length(p - (s.a + ab * t));
}

bool IsToss(double speedMS, double spinDegS, Settings const& settings) {
    return (std::isfinite(speedMS) && speedMS >= settings.tossSpeedMS) ||
           (std::isfinite(spinDegS) && spinDegS >= settings.tossSpinDegS);
}

void Machine::Reset() {
    *this = Machine{};
}

Transform Machine::Carrier() const {
    Transform t;
    t.rotation = rotation_;
    t.scale = scale_;
    t.translation = com_ - Rotate(rotation_, CentreOfMass(gun_) * scale_);
    return t;
}

bool Machine::Toss(Gun const& gun, Release const& release, double unitsPerMeter, Settings const& settings) {
    (void)settings;
    if (phase_ != Phase::Held || !(Length(gun.muzzle) > 1.0) || !Finite(gun.muzzle) || !(unitsPerMeter > 0.0) ||
        !Finite(release.carrier.translation) || !Finite(release.velocity) || !Finite(release.spin) ||
        !(release.carrier.scale > 1e-6) || !std::isfinite(release.carrier.scale)) {
        return false;
    }
    Machine fresh;
    fresh.gun_ = gun;
    fresh.gun_.barrel = Normalize(gun.barrel, {1.0, 0.0, 0.0});
    fresh.gun_.up = Normalize(gun.up, {0.0, 0.0, 1.0});
    fresh.upm_ = unitsPerMeter;
    fresh.scale_ = release.carrier.scale;
    fresh.rotation_ = Normalize(release.carrier.rotation);
    fresh.com_ = Apply(release.carrier, CentreOfMass(gun));
    // The centre of mass moves with the hand and round it with the wrist's turn.
    fresh.velocity_ = release.velocity + Cross(release.spin, fresh.com_ - release.handGrip);
    fresh.spin_ = release.spin;
    fresh.thrownBy_ = release.hand;
    fresh.phase_ = Phase::Flying;
    *this = fresh;
    return true;
}

void Machine::Rest(Vec3 at, Vec3 normal, Settings const& settings, Step& step) {
    lying_ = true;
    if (phase_ == Phase::Flying) {
        phase_ = Phase::Resting;
        step.event = Event::Rested;
    }
    velocity_ = {};
    spin_ = {};
    com_ = at + normal * (settings.gunRadiusM * upm_);
    restFrom_ = rotation_;
    restTo_ = RestRotation(rotation_, gun_, normal);
    settle_ = settings.settleS > 0.0 ? 0.0 : 1.0;
    still_ = 0.0;
}

void Machine::Integrate(double dt, Trace const& trace, Settings const& settings, Step& step) {
    if (lying_) {
        if (settle_ < 1.0) {
            settle_ = std::min(1.0, settle_ + dt / std::max(settings.settleS, 1e-3));
            // About the centre of mass, which stays where it lies.
            rotation_ = Normalize(Slerp(restFrom_, restTo_, Smooth(settle_)));
        }
        return;
    }
    velocity_ = velocity_ + Vec3{0.0, 0.0, -settings.gravityMS2 * upm_ * dt};
    double const turn = Length(spin_) * dt;
    if (turn > 0.0) {
        rotation_ = Normalize(AxisAngle(spin_, turn) * rotation_);
    }
    Vec3 const next = com_ + velocity_ * dt;
    Vec3 const move = next - com_;
    double const moved = Length(move);
    if (!(moved > 1e-6)) {
        return;
    }
    // The line ahead, its end one gun's half thickness further: the gun's side meets the surface, not its centre.
    double const radius = settings.gunRadiusM * upm_;
    std::optional<Hit> const hit = trace ? trace(com_, next + move * (radius / moved)) : std::nullopt;
    if (!hit || !Finite(hit->at) || !Finite(hit->normal)) {
        com_ = next;
        return;
    }
    Vec3 const n = Normalize(hit->normal, {0.0, 0.0, 1.0});
    double const into = Dot(velocity_, n);
    com_ = hit->at + n * radius;
    if (into < 0.0) {
        Vec3 const along = velocity_ - n * into;
        velocity_ = along * (1.0 - std::clamp(settings.friction, 0.0, 1.0)) - n * (into * std::clamp(settings.restitution, 0.0, 1.0));
        spin_ = spin_ * 0.6;
        ++bounces_;
        if (step.event == Event::None) {
            step.event = Event::Bounced;
        }
        step.bounceSpeedMS = std::max(step.bounceSpeedMS, -into / upm_);
    }
    double const speed = Length(velocity_) / upm_;
    if (n.z > 0.6 && (speed < settings.restSpeedMS || (bounces_ >= kStuckBounces && speed < 1.0))) {
        Rest(hit->at, n, settings, step);
    } else if (bounces_ >= kStuckBounces * 3) {
        Rest(hit->at, n, settings, step);  // wedged against walls: where it is
    }
}

std::optional<int> Machine::Catcher(Input const& in, Settings const& settings, double radiusM) const {
    std::optional<int> best;
    double bestDistance = radiusM * upm_;
    Segment const handle = Handle(gun_, Carrier());
    for (int h : {0, 1}) {
        Hand const& hand = in.hands[static_cast<std::size_t>(h)];
        if (!hand.valid || !hand.gripDown || squeezeAge_[static_cast<std::size_t>(h)] > settings.catchBufferS) {
            continue;
        }
        if (phase_ == Phase::Flying && h == thrownBy_ && flight_ < settings.minCatchS) {
            continue;
        }
        double const d = DistanceToSegment(hand.grip, handle);
        if (d <= bestDistance) {
            bestDistance = d;
            best = h;
        }
    }
    return best;
}

Step Machine::Update(Input const& in, Trace const& trace, Settings const& settings) {
    Step step;
    double const dt = std::isfinite(in.deltaSeconds) ? std::clamp(in.deltaSeconds, 0.0, kMaxStep) : 0.0;
    if (in.unitsPerMeter > 0.0 && std::isfinite(in.unitsPerMeter)) {
        upm_ = in.unitsPerMeter;
    }
    for (int h : {0, 1}) {
        Hand const& hand = in.hands[static_cast<std::size_t>(h)];
        double& age = squeezeAge_[static_cast<std::size_t>(h)];
        bool const down = hand.valid && hand.gripDown;
        age = !down ? kUp : !primed_ ? kHeldThrough : age >= kUp ? 0.0 : age + dt;
    }
    primed_ = true;
    if (phase_ == Phase::Held) {
        return step;
    }
    // Put away, or another weapon: whatever happened, the gun is the game's again.
    if (!in.weaponOut) {
        Reset();
        primed_ = true;
        step.event = Event::Done;
        return step;
    }
    switch (phase_) {
    case Phase::Flying:
        flight_ += dt;
        if (std::optional<int> const h = Catcher(in, settings, settings.catchRadiusM)) {
            caughtBy_ = *h;
            caughtAt_ = in.hands[static_cast<std::size_t>(*h)].grip;
            caughtCarrier_ = Carrier();
            caughtHandNow_ = caughtAt_;
            phase_ = Phase::Caught;
            blend_ = 0.0;
            step.event = Event::Caught;
            step.hand = *h;
            break;
        }
        Integrate(dt, trace, settings, step);
        if (phase_ == Phase::Flying && flight_ > settings.maxFlightS) {
            phase_ = Phase::Returning;
            step.event = Event::Return;
        }
        break;
    case Phase::Resting: {
        flight_ += dt;
        still_ += dt;
        Integrate(dt, trace, settings, step);
        if (std::optional<int> const h = Catcher(in, settings, settings.pickupRadiusM)) {
            caughtBy_ = *h;
            caughtAt_ = in.hands[static_cast<std::size_t>(*h)].grip;
            caughtCarrier_ = Carrier();
            caughtHandNow_ = caughtAt_;
            phase_ = Phase::Caught;
            blend_ = 0.0;
            step.event = Event::PickedUp;
            step.hand = *h;
            break;
        }
        double const away = std::hypot(in.player.x - com_.x, in.player.y - com_.y);
        if (still_ >= settings.returnS || away > settings.returnDistanceM * upm_) {
            phase_ = Phase::Returning;
            step.event = Event::Return;
        }
        break;
    }
    case Phase::Returning:
        flight_ += dt;
        Integrate(dt, trace, settings, step);
        if (step.event == Event::Rested) {
            step.event = Event::None;  // it lies down on its way back: nothing new
        }
        break;
    case Phase::Caught: {
        blend_ += dt;
        if (caughtBy_ >= 0) {
            Hand const& hand = in.hands[static_cast<std::size_t>(caughtBy_)];
            if (hand.valid) {
                caughtHandNow_ = hand.grip;
            }
        }
        if (blend_ >= settings.blendS) {
            int const by = caughtBy_;
            Reset();
            primed_ = true;
            step.event = Event::Done;
            step.hand = by;
            return step;
        }
        break;
    }
    case Phase::Held:
        break;
    }
    step.phase = phase_;
    if (phase_ == Phase::Caught) {
        Transform carrier = caughtCarrier_;
        if (blend_ > 0.0 && Finite(caughtHandNow_)) {
            carrier.translation = carrier.translation + (caughtHandNow_ - caughtAt_);
        }
        step.carrier = carrier;
        step.weight = settings.blendS > 0.0 ? 1.0 - Smooth(blend_ / settings.blendS) : 0.0;
        step.hand = step.hand >= 0 ? step.hand : caughtBy_;
    } else {
        step.carrier = Carrier();
        step.weight = 1.0;
    }
    step.speedMS = Length(velocity_) / upm_;
    return step;
}

} // namespace mevr::ik::gun_toss
