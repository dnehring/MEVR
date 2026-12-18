// SPDX-License-Identifier: MIT
#pragma once

#include "game/SquadWeapons.hpp"

#include <string>
#include <vector>

// Unified squad roster query & weapon-order facade across ME1, ME2, and ME3.
// Consumers (SquadContext, SquadOrders, SquadPowerWheel, SquadPlace) read living squadmates and
// issue weapon switches here without coupling directly to SquadWeapons' wheel UI.
namespace mevr::game::squad_roster {

using MemberView = squad_weapons::MemberView;

std::vector<MemberView> Members(bool refresh = false);
std::vector<MemberView> Living(bool refresh = false);
int WeaponTypeOf(ue3::Object* weapon);
std::string GiveWeapon(ue3::Object* pawn, int weapon, bool* ok = nullptr);

} // namespace mevr::game::squad_roster
