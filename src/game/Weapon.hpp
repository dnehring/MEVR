// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"
#include "engine/XrToUnreal.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mevr::ue3 {
struct Object;
}

// The ranged weapon the player holds, as the game draws it: where its muzzle is and which way its
// barrel points (LE1; research/14, "Weapon and muzzle").
//   - Which weapon: Pawn.Weapon, an SFXGame.BioWeaponRanged. Its mesh is BioWeapon.SkelMeshComp
//     (+0x3E8) and its muzzle the socket named BioWeaponRanged.m_MuzzleSocketName (+0x490): what the
//     game's own GetMuzzleLoc (0xC59870) reads.
//   - The muzzle: that socket's world transform, computed the engine's way (socket offset on its
//     bone in the weapon's pose, then the weapon mesh's LocalToWorld). Verified once per weapon
//     against the native GetMuzzleLoc through ProcessEvent; a mismatch means no weapon (fail
//     closed, logged).
//   - The barrel: the muzzle socket's X axis (the engine points muzzle effects along it), checked
//     against the direction from the weapon's origin (its grip) to the muzzle; failing that, the
//     weapon mesh's own X axis. Its up: the same frame's Z, for diagnostics only: model axes don't
//     agree between weapons (the pistol's and the rifle's ups were 90 degrees apart in the hand), so
//     arm IK takes the gun's roll from the hand, not from this (ik::GunUpInHand).
//   - Held in the right hand: the weapon mesh hangs (SkeletalMeshComponent.Attachments) on a bone
//     of the body's right-hand subtree (e.g. Prop01 under RightWrist), which is how
//     BioWeapon.AttachToMesh (0xC3EC70) attaches it, through a socket of the body.
//   - The grip: muzzle, barrel (and the model's up) in the right hand bone's own axes. Measured from the world
//     while the hand holds still, so it doesn't matter whether the weapon updates before or after
//     the hand is written; kept per weapon and re-measured when it settles somewhere else.
//   - Following: each tick it compares the weapon's muzzle with where the written hand and the
//     attachment put it, and logs once per weapon whether the weapon follows the written hand in
//     the same frame (research/14 open risk).
// Game thread only. LE2 uses SFXWeapon.Mesh/MuzzleSocketName; LE3 reuses that reflected
// route after its skeletal layout and pose hook are independently verified (research/le3-body-pose.md).
namespace mevr::game::weapon {

struct Muzzle {
    engine::UnrealVector location;  // world
    engine::UnrealVector barrel;    // world, unit
    engine::UnrealVector up;        // world, unit, perpendicular to the barrel (model axes: diagnostics only)
    engine::UnrealVector origin;    // world: the weapon mesh's origin (its root, where the hand holds it)
};

// How the muzzle sits on the right hand bone, in the bone's own axes.
struct Grip {
    ik::Vec3 barrel;  // unit
    ik::Vec3 up;      // unit, perpendicular to the barrel: the model's up (diagnostics; not the roll)
    ik::Vec3 muzzle;  // from the hand bone (component-space units)
};

// Finds the natives used for the cross-checks. False until the script packages have loaded.
bool TryStartup();
// Each mod tick, after the engine tick. `wanted`: hand aim or arm IK is on; otherwise it forgets
// the weapon and does nothing.
void Tick(bool wanted);
// The verified weapon's muzzle now, read live (also from inside a shot's aim queries). Nullopt
// unless a verified ranged weapon hangs in the player's right hand. Where the controller holds it: a
// shot's visual kick in the drawn pose (game/gun_kick, engine::bone_pose::WrittenGunKicks, research/24
// section 8) is taken back out, here and in ModelInGunFrame and BoneWorld, so the aim ray, the shots
// and the sights never follow the kick.
std::optional<Muzzle> Current();
// The same muzzle as drawn, the kick in it (diagnostics).
std::optional<Muzzle> CurrentAsDrawn();
// A world point given where the controller holds the gun (as Current, ModelInGunFrame and BoneWorld
// give them) where the drawn, kicked model shows it now; nullopt when the drawn gun has no kick (the
// point is where it is). For what sits on the model (game/sights' window and eyepiece).
std::optional<engine::UnrealVector> ToDrawn(engine::UnrealVector const& world);
// The grip, once measured for the weapon held in the right hand.
std::optional<Grip> RightHandGrip();
// The verified weapon in the right hand, as an identity to compare (0: none).
std::uintptr_t Key();
// The same weapon as an object (the SFXGame.BioWeaponRanged), checked alive this tick, for a feature that reads or
// calls it (game/vent: its heat). Nullptr unless a verified ranged weapon hangs in the player's right hand.
ue3::Object* HeldObject();
// ME2's native ammo-power icon socket in the posed weapon, including visual kick.
std::optional<engine::UnrealVector> AmmoSocketAsDrawn();
// Its ranged family (LE1 GetRangedWeaponType; sequels' native classes), read once per
// weapon.
enum class RangedType { Pistol = 0, Shotgun = 1, AssaultRifle = 2, Sniper = 3, Smg = 4, Heavy = 5, Unknown = -1 };
// Held with both hands: the shoulder lock's and the shouldered stock's rule (vr::ads::MayShoulder). An SMG or a pistol never.
constexpr bool TwoHanded(RangedType family) {
    return family == RangedType::AssaultRifle || family == RangedType::Shotgun || family == RangedType::Sniper ||
           family == RangedType::Heavy;
}
RangedType Type();
// Native family and presentation profile are separate: SMGs and the sequels' heavy weapons borrow the rifle's existing calibration
// and default sight geometry. Model identity still selects per-weapon optic overrides; this is never
// a native eligibility or holster-slot mapping. Unknown remains unsupported.
constexpr int PresentationProfile(RangedType family) {
    switch (family) {
    case RangedType::Pistol: return 0;
    case RangedType::Shotgun: return 1;
    case RangedType::AssaultRifle: return 2;
    case RangedType::Sniper: return 3;
    case RangedType::Smg: return 2;
    case RangedType::Heavy: return 2;
    default: return -1;
    }
}
inline int PresentationProfile() { return PresentationProfile(Type()); }
// The player's ranged weapon's bIsZoomed (BioWeaponRanged +0x548 bit 0x4), live: the game's aimed
// fire (research/18: it picks the smaller aim error and recoil, and the TightAim camera follows
// it; set from BioPlayerInput.bWantsToZoom, i.e. LT). Nullopt without a ranged weapon.
std::optional<bool> Zoomed();
// The held ranged weapon's aim error for `accuracy` as if it were zoomed (aimed fire): the native
// GetPlayerAimError called through ProcessEvent with bIsZoomed set for that call only, so nothing else
// (the camera, which picks the game's TightAim and sniper scope modes from it) ever sees the flag.
// `weapon` must be the player's held ranged weapon; nullopt if not, if it's already zoomed, or LE2/LE3.
// Game thread.
std::optional<float> ZoomedAimError(ue3::Object* weapon, float accuracy);
// The same native's answer as the weapon is now (not zoomed): for undoing the lerp it applies.
std::optional<float> AimError(ue3::Object* weapon, float accuracy);
// A socket of the weapon's mesh named for the off hand (logged once per weapon with all its
// sockets), live, in the right hand bone's axes (component units). Nullopt if it has none.
std::optional<ik::Vec3> OffHandSocketInHand();
// The held gun's model against its bore (research/21 section 11): the corners of its mesh's bounds
// (USkeletalMesh.Bounds, the reference pose in the mesh's space) and its bones and sockets, live, in the gun's
// own frame: `back` behind the muzzle along the barrel, `up` above the bore toward `top` (world, the gun's
// top as the sight uses it), `side` to the right. Nullopt without a held, verified weapon.
struct ModelPoint {
    std::string name;
    double back = 0.0;
    double up = 0.0;
    double side = 0.0;
};
struct Model {
    double backMin = 0.0;  // the bounds' extent along each axis
    double backMax = 0.0;
    double upMin = 0.0;
    double upMax = 0.0;   // the model's top above the bore
    double sideMin = 0.0;
    double sideMax = 0.0;
    std::vector<ModelPoint> points;  // bones, then sockets ("socket " before the name)
};
std::optional<Model> ModelInGunFrame(engine::UnrealVector const& top);
// The held gun's bone `index` (as ModelInGunFrame numbers its bones: the first points) in the world, live: the sight
// rides on it while the gun unfolds and however the model is rolled (research/21 section 13). Nullopt without a held,
// verified weapon or when its skeleton changed.
std::optional<engine::UnrealVector> BoneWorld(std::size_t index);
// The held, verified gun's mesh component (its SkelMeshComp), or nullptr: for game/scope_parts, which hides a part of
// the model while the scope's picture is up (research/21 section 14). Game thread.
ue3::Object* HeldMesh();
// One line for status logs: which weapon and how far along it is.
std::string const& Status();
// Heartbeat.
void LogStats();
void Shutdown();

} // namespace mevr::game::weapon
