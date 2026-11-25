// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Ik.hpp"
#include "core/ik/Rigid.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>

// The gun as a prop (research/89 section 8, the owner 2026-11-24: "flip a gun in the air and catch it", Half-Life: Alyx's
// way): the rules and the flight of a gun let go of fast, game-independent and tested offline (tests/GunTossTests.cpp);
// game/GunToss ties them to the game. Everything here is in the world's units and axes (Z up), the size of a metre given.
//   - The toss: the gun hand lets go of the grip away from a holster while the hand moves at least `tossSpeedMS` or the
//     wrist turns at least `tossSpinDegS` (a flip), with no other hand on the gun. A slower let-go is the holsters' as ever.
//   - The flight: the gun is a rigid body from the moment it left the hand (the hand's velocity and turn at the release),
//     under gravity, its centre of mass part way up the bore; a surface it meets (the game's own trace) turns it back by
//     `restitution` and slows it along the surface by `friction`; slow enough on a floor it comes to rest lying on its side.
//   - The catch (assisted): a grip squeezed within `catchBufferS` before the gun's handle comes within `catchRadiusM` of
//     that hand (or `pickupRadiusM` of a gun lying still) takes it. Either hand: the catching hand is the gun hand then.
//   - Back to its holster: lying still `returnS`, the player `returnDistanceM` away, or `maxFlightS` in the air (fallen out
//     of the world): the game puts it away; until it has, it stays where it lies.
namespace mevr::ik::gun_toss {

struct Settings {
    bool on = false;               // [GunToss] on: off by default until the headset check
    double tossSpeedMS = 1.6;      // a let-go with the hand at least this fast is a toss
    double tossSpinDegS = 540.0;   // ...or the wrist turning at least this fast (a flip)
    double gravityMS2 = 9.81;
    double catchRadiusM = 0.10;    // the gun's handle within this of a squeezing hand: caught
    double catchBufferS = 0.15;    // a squeeze this long before the gun came in reach still catches it
    double pickupRadiusM = 0.14;   // ...of a gun lying still
    double blendS = 0.12;          // the caught gun eases into the hand's hold
    double restitution = 0.25;     // of the speed into a surface, what comes back
    double friction = 0.45;        // of the speed along a surface, what a bounce takes
    double restSpeedMS = 0.35;     // slower than this on a floor: it lies still
    double settleS = 0.15;         // ...turning onto its side in this time
    double returnS = 4.0;          // lying still this long: back to its holster
    double returnDistanceM = 2.0;  // ...or the player this far from it
    double maxFlightS = 5.0;       // in the air this long (fallen out of the world): back to its holster
    double gunRadiusM = 0.03;      // the gun's half thickness, for its bounces and how it lies
    double minCatchS = 0.12;       // the hand that threw it can't catch it in its first moments (the grip's own bounce)
};

// The gun in the frame of the bone it hangs on (the "carrier": Shepard's right hand bone), unscaled carrier units, as
// game/weapon's grip measures it.
struct Gun {
    Vec3 barrel{1.0, 0.0, 0.0};  // unit, the bore's direction
    Vec3 up{0.0, 0.0, 1.0};      // unit, the gun's top
    Vec3 muzzle{20.0, 0.0, 0.0}; // the muzzle point
};

// The centre of mass (carrier units, the carrier's frame): part way up the bore from the hand.
Vec3 CentreOfMass(Gun const& gun);
// The handle a hand catches: the segment from the carrier's origin (the wrist) part way to the muzzle, in the world.
struct Segment {
    Vec3 a;
    Vec3 b;
};
Segment Handle(Gun const& gun, Transform const& carrier);
double DistanceToSegment(Vec3 p, Segment const& s);

// A release is a toss: the hand's speed (m/s) or its turn (degrees a second) past the settings'.
bool IsToss(double speedMS, double spinDegS, Settings const& settings);

// What the world's trace answers for a line from `from` to `to`: the first surface, nullopt if clear.
struct Hit {
    Vec3 at;      // where the line met it
    Vec3 normal;  // unit, out of the surface toward where the line came from
};
using Trace = std::function<std::optional<Hit>(Vec3 from, Vec3 to)>;

enum class Phase : std::uint8_t {
    Held,       // in the hand: nothing of ours
    Flying,
    Resting,    // lying still on a floor
    Caught,     // easing into the catching hand's hold
    Returning,  // the game is asked to put it away; it lies (or falls) where it is until it has
};
char const* PhaseName(Phase phase);

enum class Event : std::uint8_t {
    None,
    Tossed,
    Bounced,
    Rested,
    Caught,     // by `hand`, in the air
    PickedUp,   // by `hand`, from where it lay
    Return,     // lying too long, too far, or too long in the air: the game is to put it away
    Done,       // the hold over (the catch's blend done, or the game put the gun away)
};
char const* EventName(Event event);

struct Hand {
    bool valid = false;
    Vec3 grip;              // the controller's handle in the world
    bool gripDown = false;  // latched
};

struct Release {
    Transform carrier;  // the bone the gun hangs on, in the world, as drawn at the release
    Vec3 handGrip;      // the releasing controller's handle in the world
    Vec3 velocity;      // the controller's, world units a second
    Vec3 spin;          // its angular velocity: axis times radians a second, world axes
    int hand = 1;       // which hand let go (0 left, 1 right: physical)
};

struct Input {
    double deltaSeconds = 0.0;
    double unitsPerMeter = 100.0;
    std::array<Hand, 2> hands{};  // physical: 0 left, 1 right
    Vec3 player;                  // where the player stands (the world, for the return distance)
    bool weaponOut = true;        // the game still has the gun drawn
};

struct Step {
    Phase phase = Phase::Held;
    Event event = Event::None;
    int hand = -1;            // the catching hand (Caught, PickedUp)
    Transform carrier;        // where the gun's bone is (the world), while it's ours
    double weight = 0.0;      // 1: the gun at `carrier`; less while the catch eases it into the hand; 0 in the hand
    double speedMS = 0.0;     // its speed (diagnostics)
    double bounceSpeedMS = 0.0;  // into the surface, for Bounced (the haptic, the sound)
};

class Machine {
public:
    // Starts a flight from a release. False (nothing changes) if a flight is already on or the gun is degenerate.
    bool Toss(Gun const& gun, Release const& release, double unitsPerMeter, Settings const& settings);
    Step Update(Input const& in, Trace const& trace, Settings const& settings);
    void Reset();
    Phase CurrentPhase() const { return phase_; }
    // The gun is ours (flying, lying, being caught or put away): the holsters, the hold and the shots stand back.
    bool OutOfHand() const { return phase_ != Phase::Held && phase_ != Phase::Caught; }
    bool Active() const { return phase_ != Phase::Held; }
    double FlightSeconds() const { return flight_; }
    bool Lying() const { return lying_; }  // it came to rest (Resting, or Returning from where it lies)
    int Bounces() const { return bounces_; }
    int ThrownBy() const { return thrownBy_; }

private:
    Transform Carrier() const;
    void Integrate(double dt, Trace const& trace, Settings const& settings, Step& step);
    void Rest(Vec3 at, Vec3 normal, Settings const& settings, Step& step);
    std::optional<int> Catcher(Input const& in, Settings const& settings, double radiusM) const;

    Phase phase_ = Phase::Held;
    bool lying_ = false;    // it came to rest (it stays where it lies, Resting or Returning)
    bool primed_ = false;   // the hands' grips seen once since the toss (one held through it is no catch)
    Transform caughtCarrier_;
    Gun gun_;
    double upm_ = 100.0;
    double scale_ = 1.0;    // the carrier's scale (world units a carrier unit)
    Vec3 com_;              // the centre of mass, the world
    Vec3 velocity_;         // of the centre of mass
    Vec3 spin_;             // radians a second, world axes
    Quat rotation_;         // the carrier's
    Quat restFrom_;         // settling onto its side: from, to, how far
    Quat restTo_;
    double settle_ = 1.0;
    double flight_ = 0.0;   // seconds since the toss
    double still_ = 0.0;    // seconds lying still
    double blend_ = 0.0;    // seconds into the catch's blend
    int bounces_ = 0;
    int thrownBy_ = 1;
    int caughtBy_ = -1;
    Vec3 caughtAt_;         // the catching hand's grip at the catch (the gun moves with it while it eases in)
    Vec3 caughtHandNow_;
    std::array<double, 2> squeezeAge_{1e9, 1e9};  // seconds each hand's grip has been down (1e9: up)
};

} // namespace mevr::ik::gun_toss
