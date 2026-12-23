// SPDX-License-Identifier: MIT
// The Reaper fight's two easing numbers (core/vr/TargetLaser, research/136): each turn rate the script gives is eased once.
#include "core/vr/TargetLaser.hpp"

#include <cmath>
#include <cstdio>
#include <limits>

namespace {
int gFailed = 0;
void Check(bool ok, char const* what) {
    if (!ok) {
        std::printf("FAILED: target laser: %s\n", what);
        ++gFailed;
    }
}
bool Near(double a, double b) { return std::abs(a - b) < 1e-4; }
}  // namespace

int RunTargetLaserTests() {
    using namespace mevr::vr::target_laser;
    Check(Near(ClampCore(1.5), 1.5) && Near(ClampCore(0.2), 1.0) && Near(ClampCore(50.0), 3.0), "the core's radius is never smaller than the game's");
    Check(Near(ClampTurn(0.7), 0.7) && Near(ClampTurn(4.0), 1.0) && Near(ClampTurn(0.0), 0.2), "the beam never turns faster than the game's");
    Check(Near(ClampCore(std::numeric_limits<double>::quiet_NaN()), 1.0) && Near(ClampTurn(std::numeric_limits<double>::infinity()), 1.0),
        "a broken number is the game's own");

    int one = 0, two = 0;  // two beam actions
    TurnLimits turns;
    float limit = turns.Next(&one, 7.0f, 0.7);
    Check(Near(limit, 4.9), "Normal's 7 degrees a second eased");
    for (int i = 0; i < 100; ++i) limit = turns.Next(&one, limit, 0.7);
    Check(Near(limit, 4.9), "and not eased again while the beam moves");
    Check(Near(turns.Next(&one, 7.0f, 0.7), 4.9), "the script's rate at the next round eased the same");
    limit = turns.Next(&one, 5.0f, 0.7);
    Check(Near(limit, 3.5), "the last round's own rate");
    Check(Near(turns.Next(&two, 5.0f, 0.7), 3.5) && Near(turns.Next(&one, limit, 0.7), 3.5), "each action on its own");
    Check(Near(turns.Next(&one, limit, 1.0), 5.0), "switched off mid-round: the game's rate back");
    Check(Near(turns.Next(&two, 0.0f, 0.7), 0.0), "no rate yet: left alone");
    return gFailed;
}
