// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <string>

namespace mevr::engine::bone_pose {
struct Request;
}
namespace mevr::ik {
struct Affine;
}
namespace mevr::ue3 {
struct Object;
}

// Hand contact with other characters, every game (research/73; the owner 2026-11-18: the hand shouldn't go through people,
// the design "the drawn hand stops at their body and slides along it, with a buzz; nobody is pushed"). Each tick arm IK drives
// the hands first person, the people near the player (every other visible BioPawn within [HandContact] rangeM of Shepard,
// nearest first, at most maxPeople) become capsules from their own bones (core/ik/HandContact's PartsFor, cached per mesh
// asset), put into arm IK's request in its component space; engine/BonePose pushes each hand's final goal out of them before
// the arm is solved. The controller is untouched: the aim ray, the shots and the holsters follow it as before. The hand that
// touches buzzes (a click on contact, a hum while pressed, stronger the deeper the controller goes). Settings `[HandContact]`
// in `ASI\<GAME>MEVR.ini` (appended once): on, handRadiusM, rangeM, maxPeople, haptic. Logs `hand contact:`; snapshot
// `"mod"."handContact"`; console `mevr contact [on|off|auto|people]`. Game thread.
//   The gun (research/73 section 5, the owner's "Alyx-like" collision, 2026-11-24): with a gun in the right hand, the gun is a
// capsule along its bore moved with the hand, so it stops at people too; two traces a tick (`Engine.Actor.Trace` from the right
// shoulder to the hand, and from the hand along the gun past its muzzle; pawns passed over, the people are the capsules) find the
// walls in its way, and the hand and gun stop there; the free left hand stops at the gun. The shots follow the drawn gun (only
// the kick is taken back out of it, game/weapon), so what the player sees is what they shoot. `[HandContact] gun`, `walls`,
// `otherHand`, `gunRadiusM`; `mevr contact gun|walls|otherhand on|off|auto`.
namespace mevr::game::hand_contact {

// Arm IK (game/arm_ik's Drive), once the hands' goals are set and before the request is published: fills request.contact
// (or leaves it off). `firstPerson`: the hands follow the controllers in the view (not the desktop test, not third person).
void Fill(engine::bone_pose::Request& request, ue3::Object* playerPawn, ik::Affine const& worldToComponent, bool firstPerson);

// The gun the right hand holds, as arm IK aims it (after Fill, before the request is published).
struct HeldGun {
    double barrel[3] = {1.0, 0.0, 0.0};  // the bore's direction in the right hand bone's axes (game/weapon's grip)
    double muzzle[3] = {0.0, 0.0, 0.0};  // the muzzle from the hand bone, in its axes, unscaled
    double handScale = 1.0;              // the drawn hand bone's scale (the body's scale in it)
    double shoulder[3] = {0.0, 0.0, 0.0};  // the right upper arm's bone as drawn (component space)
    bool shoulderValid = false;
};
// Adds the gun to request.contact and the walls in its way (the right arm's goal and request.gunShift say where it will be). Off
// unless [HandContact] on and gun, first person, the right arm's goal in component space with a rotation.
void FillGun(engine::bone_pose::Request& request, ue3::Object* playerPawn, HeldGun const& gun, ik::Affine const& componentToWorld,
    ik::Affine const& worldToComponent, bool firstPerson);
// The world against the free hand, and against the gun hand when it holds no gun (research/104 section 4, the owner 2026-11-30: "my
// hand can go through any object"): each hand's reach line, from its shoulder (the upper arm bone as drawn, component space, by
// body arm: 0 left, 1 right) through the wanted wrist and a palm's length beyond, is traced like the gun's; a surface met holds
// the drawn palm off it (Request::contact.freeWalls for the other hand, .walls for the gun hand). The gun hand with a gun in the
// request is FillGun's (its arm line is traced there). Off with `walls` off. After Fill and FillGun.
struct Shoulders {
    double at[2][3] = {{0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}};
    bool valid[2] = {false, false};
};
void FillWorld(engine::bone_pose::Request& request, ue3::Object* playerPawn, Shoulders const& shoulders, ik::Affine const& componentToWorld,
    ik::Affine const& worldToComponent, bool firstPerson);
// Leaves the gun out this tick (no gun aimed): for the status.
void NoGun(char const* why);

// Each mod tick after arm IK: the pulses for the writer's last contact. The host's haptic functions (null: none).
struct Haptics {
    void (*pulse)(int hand, float seconds, float amplitude) = nullptr;
    void (*pulseHz)(int hand, float seconds, float amplitude, float frequencyHz) = nullptr;
    void (*continuous)(int hand, float amplitude, float frequencyHz, float seconds) = nullptr;
};
void Tick(double deltaSeconds, Haptics const& haptics);

// `mevr contact [on|off|auto|people]`.
std::string Command(std::string const& args);
std::string StatusJson();
// How far the writer's last contact held each drawn hand (0 left, 1 right) off its goal, metres (0 when it touches nothing): the
// stance record's `heldOffM`, so the scene audit tells a hand stopped at a wall from a body away from the player (2026-12-06).
std::array<double, 2> HeldOffM();
void LogStats();
void Shutdown();

} // namespace mevr::game::hand_contact
