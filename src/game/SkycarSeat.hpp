// SPDX-License-Identifier: MIT
#pragma once

#include "engine/SkycarSeatFrame.hpp"
#include "game/CockpitProbe.hpp"

namespace mevr::game::skycar_seat {

void Tick(float deltaSeconds, vr::skycar_seat::ReadFrame read, bool poseEnabled);
std::optional<cockpit_probe::Seat> Current();
void NotePose(ue3::Object* mesh, ik::Vec3 hips, std::optional<ik::Vec3> head);
void Animate();
void Stop(bool exiting = false);

} // namespace mevr::game::skycar_seat
