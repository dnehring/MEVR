// SPDX-License-Identifier: MIT
#include "core/vr/Knockdown.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace mevr::vr::knockdown {

namespace {

std::string Lower(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

bool Has(std::string const& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

} // namespace

bool ActsOnPlayer(std::string_view actionClass) {
    std::string name = Lower(actionClass);
    // The class's own name: after the last dot or space (a path or "Class SFXGame.X").
    std::size_t const cut = name.find_last_of(". ");
    if (cut != std::string::npos) name.erase(0, cut + 1);
    if (name.empty()) return false;
    // His own melee and heavy melee (ME3's runs a sync partner: he is its instigator) and his own moves are his.
    if (Has(name, "playermelee") && !Has(name, "playermeleed")) return false;
    if (Has(name, "heavymelee") || Has(name, "classmelee") || Has(name, "evade") || Has(name, "roll") || Has(name, "mantle") ||
        Has(name, "ladder") || Has(name, "climb") || Has(name, "coverslip") || Has(name, "cover90") || Has(name, "swat")) {
        return false;
    }
    static constexpr std::string_view kDone[] = {
        "knockback", "knockdown", "stagger", "stumble", "meleed", "ragdoll", "grab", "takedown", "getup", "sync", "possessed",
    };
    return std::any_of(std::begin(kDone), std::end(kDone), [&](std::string_view w) { return Has(name, w); });
}

Step Advance(State& state, Facts const& facts, double dt, Settings const& settings) {
    Step out;
    dt = std::clamp(dt, 0.0, 0.25);
    if (!facts.firstPerson) {
        // Not the player's first-person view: no dip (it would be drawn on whatever the view is), the body shown at once.
        if (state.hidden) out.show = true;
        bool const wasDown = state.down;
        state = State{.downs = state.downs};
        out.up = wasDown;
        return out;
    }
    bool const knocked = facts.ragdoll || facts.gettingUp || facts.actedOn;
    auto startDip = [&](bool target) {
        state.target = target;
        if (!state.dipping) {
            state.dipping = true;
            state.dipS = 0.0;
        } else if (state.dipS > settings.inS) {
            // Coming out of a dip's black for the other change: back to black from where the fade is.
            double const outT = state.dipS - settings.inS - settings.holdS;
            double const level = outT <= 0.0 ? 1.0 : std::clamp(1.0 - outT / std::max(settings.outS, 1e-6), 0.0, 1.0);
            state.dipS = level * settings.inS;
        }
    };
    if (knocked) {
        state.upForS = 0.0;
        if (!state.down) {
            state.down = true;
            ++state.downs;
            out.down = true;
            startDip(true);
        }
    } else if (state.down) {
        state.upForS += dt;
        if (state.upForS >= settings.upS) {
            state.down = false;
            out.up = true;
            startDip(false);
        }
    }
    if (state.dipping) {
        state.dipS += dt;
        double const t = state.dipS;
        // The change happens at the black (the first tick at or past it).
        if (t >= settings.inS && state.hidden != state.target) {
            if (state.target) {
                out.hide = true;
            } else {
                out.show = true;
            }
            state.hidden = state.target;
        }
        double blink = 0.0;
        if (t < settings.inS) {
            blink = settings.inS > 0.0 ? t / settings.inS : 1.0;
        } else if (t < settings.inS + settings.holdS) {
            blink = 1.0;
        } else if (t < settings.inS + settings.holdS + settings.outS) {
            blink = 1.0 - (t - settings.inS - settings.holdS) / settings.outS;
        } else {
            state.dipping = false;
            // A change the dip never reached (a dip shorter than a tick): applied now.
            if (state.hidden != state.target) {
                if (state.target) {
                    out.hide = true;
                } else {
                    out.show = true;
                }
                state.hidden = state.target;
            }
        }
        out.blink = static_cast<float>(std::clamp(blink, 0.0, 1.0));
    }
    return out;
}

} // namespace mevr::vr::knockdown
