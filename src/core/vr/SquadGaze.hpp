// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <span>
#include <vector>

// The squad's idle looks (the owner, 2026-12-05: "like the elevator animations in me1, where they are looking around"): while
// nothing else directs them, each squadmate glances about on its own clock: at the player, at another squadmate, at someone
// near, at a point round the room, or rests its eyes ahead. Each glance lasts its own while; a person who moves is more
// interesting; the player's held gaze is returned. The rules only, unit-tested in tests/SquadGazeTests.cpp; game/SquadGaze
// reads the scene, gives each pick to the game's own look-at chain (below its authored looks) and stands down when a
// conversation, a scene or a fight has them.
namespace mevr::vr::squad_gaze {

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

enum class Kind : std::uint8_t {
    Rest,    // no target: the head goes back to the body's own
    Player,  // the player's eyes
    Person,  // a squadmate or someone near (a candidate)
    Around,  // a point round the room (at)
};
char const* Name(Kind kind);

// A squadmate this tick: who (any stable id), its head, its body's facing (radians, the world's yaw: 0 along +X, + toward +Y).
struct Member {
    std::uint64_t id = 0;
    Vec3 head;
    double facing = 0.0;
};
// Someone who may be looked at (squadmates are candidates too); `moving` draws the eye.
struct Candidate {
    std::uint64_t id = 0;
    Vec3 head;
    bool moving = false;
};

struct Input {
    double nowS = 0.0;
    bool havePlayer = false;
    Vec3 playerEyes;
    Vec3 playerGaze;  // a unit vector, where the player looks (ignored when zero)
    std::span<Member const> members;
    std::span<Candidate const> people;
};

struct Settings {
    double dwellMinS = 1.8;      // a glance lasts this long ...
    double dwellMaxS = 5.0;      // ... to this
    double playerDwellMinS = 1.2;
    double playerDwellMaxS = 3.0;
    double reachDeg = 100.0;     // the head and eyes turn this far from the body's facing, no further
    double rangeM = 12.0;        // people and the player beyond this are not looked at
    double weightPlayer = 3.0;   // the odds of each kind of glance (a person's share is divided among the people)
    double weightPerson = 3.0;
    double weightAround = 2.5;
    double weightRest = 1.5;
    double movingBoost = 2.5;    // a moving person's odds this many times a still one's
    double lookBackDeg = 12.0;   // the player's gaze this near a squadmate's head ...
    double lookBackS = 0.8;      // ... this long, within lookBackM, is returned
    double lookBackM = 6.0;
    double lookBackHoldS = 2.5;  // the returned look lasts this long ...
    double lookBackAgainS = 8.0; // ... and not again sooner than this after it ended
    double aroundMinM = 3.0;     // a point round the room: this far ahead ...
    double aroundMaxM = 8.0;
    double aroundSpreadDeg = 70.0;  // ... within this of the facing
    double aroundDropM = 0.4;    // ... at most this far below the eyes and a quarter of it above
};

struct Choice {
    Kind kind = Kind::Rest;
    std::uint64_t target = 0;  // Person: the candidate's id
    Vec3 at;                   // where it looks (Player: the eyes; Person: the head; Around: the point); Rest: nothing
    bool lookBack = false;     // a returned gaze
};

class Scheduler {
public:
    explicit Scheduler(std::uint32_t seed = 0x5eed1234u) : rng_(seed != 0 ? seed : 1u) {}
    // One tick: every member's choice brought up to date (a new glance when the last one is over or out of reach). Members
    // not in the input are forgotten.
    void Update(Input const& in, Settings const& settings = {});
    // The member's choice now (Rest for an unknown member).
    Choice Of(std::uint64_t member) const;
    // How many glances have started (for the log and the tests).
    unsigned Picks() const { return picks_; }
    void Forget();

private:
    struct State {
        std::uint64_t id = 0;
        Choice choice;
        double untilS = -1.0;      // the glance ends (a first pick waits a random stagger)
        double heldS = 0.0;        // the player's gaze on this member, so far
        double lastS = -1.0;       // the last tick
        double lookBackEndS = -1e9;
        bool started = false;
    };
    double Uniform(double lo, double hi);
    void Pick(State& s, Member const& m, Input const& in, Settings const& settings);
    bool Reachable(Member const& m, Vec3 const& at, Settings const& settings) const;

    std::vector<State> states_;
    std::uint32_t rng_;
    unsigned picks_ = 0;
};

}  // namespace mevr::vr::squad_gaze
