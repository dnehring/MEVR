// SPDX-License-Identifier: MIT
#include "game/VehicleSeat.hpp"

#include "game/CockpitRuntime.hpp"
#if defined(MEVR_GAME_LE2)
#include "game/SkycarSeat.hpp"
#endif

namespace mevr::game::vehicle_seat {

std::optional<Seat> Current(bool onFoot) {
#if defined(MEVR_GAME_LE2)
    if (auto seat = skycar_seat::Current()) {
        return seat;
    }
#endif
    if (!onFoot) {
        return cockpit_runtime::CurrentSeat();
    }
    return std::nullopt;
}

bool FixedPoseActive() {
    return cockpit_runtime::FixedSeatPoseActive();
}

void NotePose(Seat const& seat, ue3::Object* mesh, ik::Vec3 const& hips, std::optional<ik::Vec3> const& head,
    bool beforePublish) {
    if (!seat.skycar) {
        if (beforePublish) {
            cockpit_runtime::NoteSeatHips(mesh, hips, head);
        }
        return;
    }
#if defined(MEVR_GAME_LE2)
    if (!beforePublish) {
        skycar_seat::NotePose(mesh, hips, head);
    }
#else
    (void)mesh;
    (void)hips;
    (void)head;
    (void)beforePublish;
#endif
}

bool Tick(float deltaSeconds, vr::skycar_seat::ReadFrame readSkycarSeat, bool poseEnabled) {
    bool wantHook = false;
#if defined(MEVR_GAME_LE2)
    skycar_seat::Tick(deltaSeconds, readSkycarSeat, poseEnabled);
    wantHook = skycar_seat::Current().has_value();
#else
    (void)deltaSeconds;
    (void)readSkycarSeat;
    (void)poseEnabled;
#endif
    if (cockpit_runtime::FixedSeatPoseActive()) {
        wantHook = true;
    }
    return wantHook;
}

void Animate() {
#if defined(MEVR_GAME_LE2)
    skycar_seat::Animate();
#endif
}

void Stop(bool exiting) {
#if defined(MEVR_GAME_LE2)
    skycar_seat::Stop(exiting);
    skycar_seat::ResetPassenger(exiting);
#else
    (void)exiting;
#endif
}

} // namespace mevr::game::vehicle_seat
