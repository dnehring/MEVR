// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Ik.hpp"

#include <optional>
#include <string_view>

// ME3's heavy weapon as loot (the owner, 2026-12-03; docs/systems/weapons.md "ME3's heavy weapon as loot"): the player carries
// the heavy weapon found on a mission on the back, draws it with both hands (body_slots::BackGrab), and lets go of it either at
// the back (it goes on the back) or anywhere else (it falls from the hand into the world, where it can be picked up again).
// The pure rules, testable offline; game/HeavyLoot ties them to ME3.
namespace mevr::ik::heavy_loot {

// ---- letting go ----------------------------------------------------------------------------------------------------
enum class LetGoAction {
    None,
    Stow,  // the grip opened with the hand in its back zone: on the back
    Drop,  // the grip opened anywhere else: it falls from the hand
};

struct LetGoInput {
    bool heavyHeld = false;  // a heavy weapon is out in the hand
    bool gripDown = false;   // the right grip (latched)
    bool trigger = false;    // the right trigger is down
    bool inBack = false;     // the right hand is in its back zone
};

struct LetGoStep {
    LetGoAction action = LetGoAction::None;
    bool waitsForTrigger = false;  // let go while firing: it waits for the trigger
    bool inBack = false;           // where the grip opened (with waitsForTrigger, the action to come)
};

// Acts only on a weapon the grip held (a heavy weapon put in the hand otherwise, by the game's pick up, stays until the grip has
// closed on it once). Where the grip opens decides; never under the trigger (the decision waits for it); a squeeze before
// that calls it off.
class LetGo {
public:
    LetGoStep Update(LetGoInput const& input);
    void Reset();

private:
    bool gripWas_ = false;
    bool pending_ = false;
    bool pendingInBack_ = false;
};

// ---- the hand's velocity at the release ------------------------------------------------------------------------------
// Positions (meters, any one frame) over the last `windowS`; the velocity is the newest minus the oldest over their time.
class HandVelocity {
public:
    static constexpr int kSamples = 16;
    static constexpr double kWindowS = 0.1;

    void Add(double deltaSeconds, Vec3 const& position);
    void Reset();
    // Nullopt: fewer than two samples, or under 10 ms between them.
    std::optional<Vec3> Velocity() const;

private:
    struct Sample {
        double t = 0.0;
        Vec3 at{};
    };
    Sample samples_[kSamples]{};
    int count_ = 0;
    int next_ = 0;
    double now_ = 0.0;
};

// `velocity` no faster than `maxSpeed` (same units), its direction kept.
Vec3 CapSpeed(Vec3 const& velocity, double maxSpeed);

// ---- the dropped weapon stays reachable ------------------------------------------------------------------------------
inline constexpr double kFellThroughM = 1.0;      // this far under the floor it fell from: through it
inline constexpr double kOutOfReachAboveM = 1.9;  // settled this far over that floor: out of reach (on top of a prop)
inline constexpr double kFallingMaxS = 4.0;       // still falling after this long: lost

enum class Verdict {
    Watching,  // in the air, not long yet
    Settled,   // at rest where the hand (or the game's pick up) reaches it
    Rescue,    // put down again near the player
};

struct SettleInput {
    double ageS = 0.0;     // since it left the hand
    bool falling = true;   // its physics is still the falling kind
    double z = 0.0;        // world units
    double floorZ = 0.0;   // the floor under where it was let go (world units)
    double unitsPerMeter = 100.0;
};

struct SettleStep {
    Verdict verdict = Verdict::Watching;
    std::string_view reason;  // Rescue: why
};

SettleStep Settle(SettleInput const& input);

} // namespace mevr::ik::heavy_loot
