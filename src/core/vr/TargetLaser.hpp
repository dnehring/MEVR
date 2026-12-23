// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <cmath>
#include <map>

// The rules of game/TargetLaser (ME3's Reaper on Rannoch, research/136) that need no game: the limits of its two easing numbers
// and when the Reaper's beam gets its turn rate eased. Unit-tested (tests/TargetLaserTests.cpp).
namespace mevr::vr::target_laser {

inline constexpr double kReachUnits = 30000.0;  // the game's own trace

// Never harder than the flat game, never so easy that there is no fight left.
inline double ClampCore(double scale) { return std::isfinite(scale) ? std::clamp(scale, 1.0, 3.0) : 1.0; }
inline double ClampTurn(double scale) { return std::isfinite(scale) ? std::clamp(scale, 0.2, 1.0) : 1.0; }

// The script keeps the turn rate of its beam in a variable, set by difficulty and round; the beam reads it every frame.
// Each rate the script gave is scaled once: a rate that is still our own is left, another one is the script's again.
class TurnLimits {
public:
    // `limit` as the action has it now; what it should be.
    float Next(void const* action, float limit, double scale) {
        if (!std::isfinite(limit) || limit <= 0.0f) return limit;
        auto const it = given_.find(action);
        float const game = it != given_.end() && it->second.ours == limit ? it->second.game : limit;
        float const ours = static_cast<float>(game * ClampTurn(scale));
        if (it == given_.end() && given_.size() >= 32) given_.clear();  // a fight has seven
        given_[action] = Given{game, ours};
        return ours;
    }

private:
    struct Given {
        float game = 0.0f, ours = 0.0f;
    };
    std::map<void const*, Given> given_;
};

} // namespace mevr::vr::target_laser
