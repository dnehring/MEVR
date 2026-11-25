// SPDX-License-Identifier: MIT
// A gun the player mans (core/vr/GunSeat, research/le3-mounted-guns.md): who aims it (the game unless every condition for the
// hand holds, the setting first), where a sequel instant-hit shot starts (the camera's start moved onto the pawn's plane), the
// rotation toward an aim point unwound next to the game's, and a base's velocity from its positions (a hitch is no speed).

#include "core/vr/GunSeat.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/GunSeatTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace gs = mevr::vr::gun_seat;

bool Near(double a, double b, double tolerance) {
    return std::fabs(a - b) <= tolerance;
}

void Decide() {
    gs::AimInputs all;
    all.seated = all.handAim = all.headTrackedView = all.controllerTracked = all.anchor = true;
    CHECK(gs::Decide(all) == gs::Aimer::Hand);
    gs::AimInputs gripped = all;
    gripped.grips = true;
    gripped.controllerTracked = false;
    CHECK(gs::Decide(gripped) == gs::Aimer::Grips);  // first person at the gun: the grips, held where left without hands
    gripped.seated = false;
    CHECK(gs::Decide(gripped) == gs::Aimer::NotSeated);
    gs::AimInputs in = all;
    in.seated = false;
    CHECK(gs::Decide(in) == gs::Aimer::NotSeated);  // on foot nothing of the gun's ever aims
    in = all;
    in.handAim = false;
    CHECK(gs::Decide(in) == gs::Aimer::Off);  // the shipped default: the game aims
    in = all;
    in.headTrackedView = false;
    CHECK(gs::Decide(in) == gs::Aimer::NoView);
    in = all;
    in.mainMenuOpen = true;
    CHECK(gs::Decide(in) == gs::Aimer::MainMenu);
    in = all;
    in.controllerTracked = false;
    CHECK(gs::Decide(in) == gs::Aimer::NoController);
    in = all;
    in.anchor = false;
    CHECK(gs::Decide(in) == gs::Aimer::NoAnchor);
    // The order: not seated wins over every other reason, the setting next.
    gs::AimInputs none;
    CHECK(gs::Decide(none) == gs::Aimer::NotSeated);
    none.seated = true;
    CHECK(gs::Decide(none) == gs::Aimer::Off);
    for (int a = 0; a <= static_cast<int>(gs::Aimer::Hand); ++a) {
        CHECK(gs::Describe(static_cast<gs::Aimer>(a))[0] != '?');
    }
}

void ProjectedStart() {
    // The camera 300 units behind and 80 above the gun, looking along +X: the start moves forward onto the plane x = gun.x.
    gs::Vec const camera{-300.0, 0.0, 80.0};
    gs::Vec const gun{0.0, 0.0, 0.0};
    gs::Vec const start = gs::ProjectedStart(camera, {1.0, 0.0, 0.0}, gun);
    CHECK(Near(start.x, 0.0, 1e-9) && Near(start.y, 0.0, 1e-9) && Near(start.z, 80.0, 1e-9));
    // A forward that isn't unit length gives the same plane.
    gs::Vec const scaled = gs::ProjectedStart(camera, {5.0, 0.0, 0.0}, gun);
    CHECK(Near(scaled.x, 0.0, 1e-9) && Near(scaled.z, 80.0, 1e-9));
    // Looking down 45 degrees: the start slides along the view line until it is level with the plane through the gun.
    double const s = std::sqrt(0.5);
    gs::Vec const down = gs::ProjectedStart(camera, {s, 0.0, -s}, gun);
    double const along = ((gun.x - camera.x) * s + (gun.z - camera.z) * -s);
    CHECK(Near(down.x, camera.x + s * along, 1e-9) && Near(down.z, camera.z - s * along, 1e-9));
    // No forward: the start stays.
    gs::Vec const same = gs::ProjectedStart(camera, {0.0, 0.0, 0.0}, gun);
    CHECK(same.x == camera.x && same.y == camera.y && same.z == camera.z);
}

void Toward() {
    // Straight ahead along +X: yaw 0, pitch 0.
    auto const ahead = gs::Toward({0, 0, 0}, {1000, 0, 0}, 0, 0);
    CHECK(ahead && ahead->yaw == 0 && ahead->pitch == 0);
    // Along +Y is a quarter turn right (Unreal's yaw grows toward +Y).
    auto const right = gs::Toward({0, 0, 0}, {0, 1000, 0}, 0, 0);
    CHECK(right && right->yaw == 16384 && right->pitch == 0);
    // 45 degrees up.
    auto const up = gs::Toward({0, 0, 0}, {1000, 0, 1000}, 0, 0);
    CHECK(up && up->pitch == 8192);
    // Unwound next to the game's own yaw: a game at 3 turns + a bit gets the same turn count.
    auto const wound = gs::Toward({0, 0, 0}, {0, 1000, 0}, 0, 3 * 65536 + 16000);
    CHECK(wound && wound->yaw == 3 * 65536 + 16384);
    auto const negative = gs::Toward({0, 0, 0}, {0, -1000, 0}, 0, -65536);
    CHECK(negative && negative->yaw == -65536 - 16384);
    // A point on the start has no direction.
    CHECK(!gs::Toward({5, 5, 5}, {5.5, 5, 5}, 0, 0));
}

void Velocity() {
    auto const v = gs::VelocityFrom({0, 0, 0}, {50, 0, 0}, 0.1);
    CHECK(v && Near(v->x, 500.0, 1e-9) && v->y == 0.0 && v->z == 0.0);
    CHECK(!gs::VelocityFrom({0, 0, 0}, {50, 0, 0}, 0.0));     // no time
    CHECK(!gs::VelocityFrom({0, 0, 0}, {5000, 0, 0}, 0.5));   // a hitch or a teleport is never speed
}

} // namespace

int RunGunSeatTests() {
    Decide();
    ProjectedStart();
    Toward();
    Velocity();
    if (gFailures == 0) {
        std::printf("gun seat tests passed\n");
    }
    return gFailures;
}
