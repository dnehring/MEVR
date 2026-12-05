// SPDX-License-Identifier: MIT
#include "core/ik/Stance.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::ik::stance {

Quat AxisAngle(Vec3 axis, double radians) {
    double const s = std::sin(radians * 0.5);
    return Normalize(Quat{axis.x * s, axis.y * s, axis.z * s, std::cos(radians * 0.5)});
}

double YawBetween(std::span<Transform const> a, int fromLeft, int fromRight, std::span<Transform const> b, int toLeft, int toRight) {
    auto const valid = [](std::span<Transform const> p, int i) { return i >= 0 && static_cast<std::size_t>(i) < p.size(); };
    if (!valid(a, fromLeft) || !valid(a, fromRight) || !valid(b, toLeft) || !valid(b, toRight)) {
        return 0.0;
    }
    Vec3 const from = a[static_cast<std::size_t>(fromRight)].translation - a[static_cast<std::size_t>(fromLeft)].translation;
    Vec3 const to = b[static_cast<std::size_t>(toRight)].translation - b[static_cast<std::size_t>(toLeft)].translation;
    if (std::hypot(from.x, from.y) < 1e-6 || std::hypot(to.x, to.y) < 1e-6) {
        return 0.0;
    }
    constexpr double kTwoPi = 6.28318530717958647692;
    return std::remainder(std::atan2(to.y, to.x) - std::atan2(from.y, from.x), kTwoPi);
}

void Compose(std::span<Transform const> game, std::span<int const> parents, std::span<Transform const> local,
             std::span<int const> keep, std::span<Turn const> turns, std::vector<Transform>& out) {
    std::size_t const n = std::min({game.size(), parents.size(), local.size()});
    out.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        int const p = parents[i];
        out[i] = p >= 0 && static_cast<std::size_t>(p) < i ? Compose(local[i], out[static_cast<std::size_t>(p)]) : local[i];
        for (Turn const& t : turns) {
            if (t.bone == static_cast<int>(i) && t.radians != 0.0) {
                // A world-frame turn applies on the left: W' = Rz * W (the bone turns about its own place).
                out[i].rotation = Normalize(AxisAngle({0.0, 0.0, 1.0}, t.radians) * out[i].rotation);
            }
        }
        if (std::find(keep.begin(), keep.end(), static_cast<int>(i)) != keep.end()) {
            out[i].rotation = game[i].rotation;
        }
    }
}

} // namespace mevr::ik::stance
