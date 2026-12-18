// SPDX-License-Identifier: MIT
#include "game/SquadRoster.hpp"

#include "ue3/Runtime.hpp"

namespace mevr::game::squad_roster {

std::vector<MemberView> Members(bool refresh) {
    return squad_weapons::Members(refresh);
}

std::vector<MemberView> Living(bool refresh) {
    std::vector<MemberView> out;
    for (MemberView& m : squad_weapons::Members(refresh)) {
        if (m.pawn != nullptr && ue3::runtime::IsAlive(m.pawn) && m.health != 0.0f) {
            out.push_back(std::move(m));
        }
    }
    return out;
}

int WeaponTypeOf(ue3::Object* weapon) {
    return squad_weapons::WeaponTypeOf(weapon);
}

std::string GiveWeapon(ue3::Object* pawn, int weapon, bool* ok) {
    return squad_weapons::GiveWeapon(pawn, weapon, ok);
}

} // namespace mevr::game::squad_roster
