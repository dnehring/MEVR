// SPDX-License-Identifier: MIT
#include "core/vr/HitReaction.hpp"

#include "core/vr/Knockdown.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>

namespace mevr::vr::hit_reaction {

bool IsFlinch(std::string_view actionClass, bool damageReaction) {
    std::string name;
    name.reserve(actionClass.size());
    for (char c : actionClass) name.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    std::size_t const cut = name.find_last_of(". ");
    if (cut != std::string::npos) name.erase(0, cut + 1);
    if (name.empty()) return false;
    // A knockdown keeps its own path (the body hidden under a dip, research/76 section 10.2).
    if (knockdown::ActsOnPlayer(name)) return false;
    // His own moves are never reactions, whatever their family.
    static constexpr std::string_view kOwn[] = {"melee", "evade", "roll", "mantle", "ladder", "climb", "cover", "swat", "reload",
                                                "power", "use", "revive", "holster", "draw"};
    bool const own = std::any_of(std::begin(kOwn), std::end(kOwn), [&](std::string_view w) { return name.find(w) != std::string::npos; });
    if (own && !damageReaction) return false;
    if (damageReaction) return true;
    static constexpr std::string_view kReaction[] = {"impact", "flinch", "onfire", "greatpain", "shieldbreach", "damagereaction"};
    return std::any_of(std::begin(kReaction), std::end(kReaction), [&](std::string_view w) { return name.find(w) != std::string::npos; });
}

} // namespace mevr::vr::hit_reaction
