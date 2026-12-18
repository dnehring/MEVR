// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"
#include "engine/SkycarSeatFrame.hpp"
#include "engine/XrToUnreal.hpp"

#include <optional>

namespace mevr::ue3 {
struct Object;
}

// Unified seated-vehicle driver pose description and dispatch across ME1 (Mako cockpit),
// ME2 (Hammerhead & Lair Skycar), and ME3. ArmIk consumes this single interface instead of
// branching across per-vehicle modules.
namespace mevr::game::vehicle_seat {

struct Seat {
    ue3::Object* driver = nullptr;
    ue3::Object* mesh = nullptr;
    engine::UnrealVector knee[2]{};  // 0 left, 1 right
    engine::UnrealVector heel[2]{};
    std::optional<engine::UnrealVector> fixedAnkle[2]{};  // locked layout follows vehicle pitch and roll
    bool held[2]{};                  // left hand holds lever, right hand holds stick (or extraction handle)
    engine::UnrealVector grip[2]{};  // world grip positions
    bool haveAxes = false;
    engine::UnrealVector axis[2]{};  // handle grip axes (world, unit)
    bool pointing[2]{};              // index straight out for cockpit button press
    engine::UnrealVector eye{};      // cockpit eye (seated head origin before leaning)
    bool skycar = false;
    char const* vehicleName = "Mako";
    double holdWeight[2]{1.0, 1.0};
    std::optional<engine::TrackingFrame> tracking;
    std::optional<engine::UnrealVector> wheelForward;
};

inline constexpr double kAnkleAboveHeelM = 0.08;

// Current seated vehicle layout across the active game (LE1 Mako cockpit, LE2 Hammerhead/Skycar).
// When onFoot is true on LE1, only non-foot Mako seating is returned; LE2 Skycar/Hammerhead seats
// are returned whenever active.
std::optional<Seat> Current(bool onFoot = false);

// True when a fixed seated leg pose can run even without full controller tracking.
bool FixedPoseActive();

// Publishes animated hips/head in driver mesh component space back to the active seat backend.
// `beforePublish` distinguishes pre-IK hip placement (Mako) from post-publish pose feedback (Skycar).
void NotePose(Seat const& seat, ue3::Object* mesh, ik::Vec3 const& hips, std::optional<ik::Vec3> const& head,
    bool beforePublish);

// Advances vehicle seat state for this tick; returns true if the bone pose hook should be ensured.
bool Tick(float deltaSeconds, vr::skycar_seat::ReadFrame readSkycarSeat, bool poseEnabled);

// Advances seated vehicle animations (after arm_ik::Tick).
void Animate();

// Tears down seated vehicle state on mod shutdown.
void Stop(bool exiting);

} // namespace mevr::game::vehicle_seat
