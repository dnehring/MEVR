// SPDX-License-Identifier: MIT
#pragma once

#include "game/PowerWheel.hpp"

#include <string>
#include <vector>

// Unified power roster query facade decoupled from PowerWheel's UI/input machine.
// Consumers (SquadPowerWheel, SquadContext, SquadOrders) query squadmate powers and dumps here.
namespace mevr::game::power_roster {

using SquadPower = power_wheel::SquadPower;

std::vector<SquadPower> ForPawn(ue3::Object* pawn);
std::string DumpForPawn(ue3::Object* pawn);

} // namespace mevr::game::power_roster
