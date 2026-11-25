// SPDX-License-Identifier: MIT
#pragma once

// A gun the player sits at or mans (research/90, research/le3-mounted-guns.md): ME3's mounted guns (game mode 1,
// SFXVehicle_MountedGun), the sequels' first such seat; ME1's Mako turret (game/Mako) has the same shape. The rules here are
// game-independent and unit-tested (tests/GunSeatTests.cpp): who aims the gun this tick, where a sequel instant-hit shot
// really starts, the rotation toward an aim point, and the base's motion from its positions for the comfort vignette.
// Unreal units (100 a metre, Z up), rotations in Unreal units (65536 a turn).

#include <cstdint>
#include <optional>

namespace mevr::vr::gun_seat {

struct Vec {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

// Who aims the gun this tick, in the order the reasons are checked. Grips and Hand turn the gun and redirect its shots; every
// other answer leaves the game's own aim (the view's: the right stick and the head-tracked camera).
enum class Aimer : std::uint8_t {
    NotSeated,      // the player mans no gun (on foot, another vehicle, a menu mode)
    Grips,          // first person at the gun: the hands on its grips swing it (core/vr/GunGrips; held where left otherwise)
    Off,            // [MountedGun] handAim = 0 (the default until the owner chooses the interaction)
    NoView,         // no head-tracked world view
    MainMenu,       // our VR menu is open
    NoController,   // the right controller isn't tracked
    NoAnchor,       // tracking space isn't mapped onto the world yet
    Hand,           // the right controller's ray aims the gun
};
char const* Describe(Aimer aimer);

struct AimInputs {
    bool seated = false;          // game mode 1 with an SFXVehicle_MountedGun pawn (the adapter's answer)
    bool grips = false;           // first person at the gun with grip operation ([MountedGun] firstPerson and grips, the seat placed)
    bool handAim = false;         // the setting, or a console test aim
    bool headTrackedView = false;
    bool mainMenuOpen = false;
    bool controllerTracked = false;
    bool anchor = false;
};
Aimer Decide(AimInputs const& in);

// Where SFXWeapon.CalcWeaponFire really starts an instant-hit trace (research/le2-vrik.md "Hand aim"): the pawn's start trace
// moved along the camera's forward onto the plane through the pawn's location, start + forward * ((pawn - start) . forward).
// `forward` need not be unit length; a zero forward leaves the start.
Vec ProjectedStart(Vec start, Vec forward, Vec pawn);

// The pitch and yaw (Unreal units) from `from` toward `to`, each unwound to the nearest turn of the game's own answer
// (`gamePitch`, `gameYaw`), roll 0; nullopt when the two points are within a unit of each other.
struct Rotation {
    std::int32_t pitch = 0;
    std::int32_t yaw = 0;
};
std::optional<Rotation> Toward(Vec from, Vec to, std::int32_t gamePitch, std::int32_t gameYaw);

// A base's velocity (units a second) from its last two positions over `seconds`; nullopt for no time (or above 0.25 s: a
// hitch, a teleport, a load) so the vignette never sees a jump as speed.
std::optional<Vec> VelocityFrom(Vec previous, Vec now, double seconds);

} // namespace mevr::vr::gun_seat
