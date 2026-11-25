// SPDX-License-Identifier: MIT
#include "core/vr/GunSeat.hpp"

#include <cmath>

namespace mevr::vr::gun_seat {

char const* Describe(Aimer aimer) {
    switch (aimer) {
    case Aimer::NotSeated: return "the player mans no gun";
    case Aimer::Grips: return "the hands on the gun's grips swing it (first person at the gun)";
    case Aimer::Off: return "the game aims the gun (the view; [MountedGun] handAim = 0)";
    case Aimer::NoView: return "the game aims the gun (no head-tracked world view)";
    case Aimer::MainMenu: return "the game aims the gun (our menu is open)";
    case Aimer::NoController: return "the game aims the gun (the right controller isn't tracked)";
    case Aimer::NoAnchor: return "the game aims the gun (no view anchor yet)";
    case Aimer::Hand: return "the right controller aims the gun";
    }
    return "?";
}

Aimer Decide(AimInputs const& in) {
    if (!in.seated) return Aimer::NotSeated;
    if (in.grips) return Aimer::Grips;
    if (!in.handAim) return Aimer::Off;
    if (!in.headTrackedView) return Aimer::NoView;
    if (in.mainMenuOpen) return Aimer::MainMenu;
    if (!in.controllerTracked) return Aimer::NoController;
    if (!in.anchor) return Aimer::NoAnchor;
    return Aimer::Hand;
}

Vec ProjectedStart(Vec start, Vec forward, Vec pawn) {
    double const lengthSq = forward.x * forward.x + forward.y * forward.y + forward.z * forward.z;
    if (!(lengthSq > 1e-12)) {
        return start;
    }
    double const along = ((pawn.x - start.x) * forward.x + (pawn.y - start.y) * forward.y + (pawn.z - start.z) * forward.z) / lengthSq;
    return {start.x + forward.x * along, start.y + forward.y * along, start.z + forward.z * along};
}

namespace {
constexpr double kUnitsPerRadian = 65536.0 / (2.0 * 3.14159265358979323846);

std::int32_t Unwound(double units, std::int32_t reference) {
    double const turns = std::round((reference - units) / 65536.0);
    return static_cast<std::int32_t>(std::lround(units + turns * 65536.0));
}
} // namespace

std::optional<Rotation> Toward(Vec from, Vec to, std::int32_t gamePitch, std::int32_t gameYaw) {
    double const dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
    double const flat = std::sqrt(dx * dx + dy * dy);
    if (!(std::sqrt(flat * flat + dz * dz) > 1.0)) {
        return std::nullopt;
    }
    Rotation out;
    out.yaw = Unwound(std::atan2(dy, dx) * kUnitsPerRadian, gameYaw);
    out.pitch = Unwound(std::atan2(dz, flat) * kUnitsPerRadian, gamePitch);
    return out;
}

std::optional<Vec> VelocityFrom(Vec previous, Vec now, double seconds) {
    if (!(seconds > 1e-4) || seconds > 0.25) {
        return std::nullopt;
    }
    return Vec{(now.x - previous.x) / seconds, (now.y - previous.y) / seconds, (now.z - previous.z) / seconds};
}

} // namespace mevr::vr::gun_seat
