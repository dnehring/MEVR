// SPDX-License-Identifier: MIT
#include "game/PowerRoster.hpp"

namespace mevr::game::power_roster {

std::vector<SquadPower> ForPawn(ue3::Object* pawn) {
    return power_wheel::SquadRoster(pawn);
}

std::string DumpForPawn(ue3::Object* pawn) {
    return power_wheel::SquadRosterDump(pawn);
}

} // namespace mevr::game::power_roster
