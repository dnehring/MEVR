// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"

#include <optional>

// Left-hand mode's gun hold (research/61): the game's animations hold every gun in the right hand, so arm IK still
// computes the hold as if for a right hand (the gun's aim, the support grip on its foregrip, the sight assist, the kick),
// and the bone writer then mirrors the two HANDS in the gun's own plane of symmetry (along the barrel and its top, through
// the bore): the gun stays where it is, the left hand takes the grip the right hand had, the right hand the foregrip the
// left hand had. A gun is (near enough) mirror-symmetric about that plane; a hand is not, so a mirrored hand is the other
// hand: its rotation comes from the two hands' anatomical frames (core/ik/HandFrame's AnatomyInHand), never from a reflected
// matrix. Engine-agnostic; tested offline.
namespace mevr::ik::hand_mirror {

// A plane: a point on it and its unit normal.
struct Plane {
    Vec3 point;
    Vec3 normal{0.0, 1.0, 0.0};
};

Vec3 ReflectPoint(Plane const& plane, Vec3 p);
Vec3 ReflectDirection(Plane const& plane, Vec3 d);

// The gun's plane of symmetry in the space `hand` is in (component space): through the muzzle, containing the barrel and
// the gun's top. `barrelInHand`, `upInHand` and `muzzleInHand` are in the hand bone's own axes (game/weapon's grip; the
// muzzle without the bone's scale, which `hand.scale` puts back). Nullopt if the barrel and up are (nearly) parallel or zero.
std::optional<Plane> GunPlane(Transform const& hand, Vec3 barrelInHand, Vec3 upInHand, Vec3 muzzleInHand);

// The other hand's bone rotation for the mirror image of a hand at `rotation`: its fingers and thumb side point where the
// mirror image's do. `anatomyFrom` is the mirrored hand's anatomical frame in its bone axes, `anatomyTo` the other hand's.
Quat MirrorHandRotation(Plane const& plane, Quat rotation, Quat anatomyFrom, Quat anatomyTo);

// One hand mirrored onto the other: the wrist reflected, the rotation as MirrorHandRotation (the scale kept).
Transform MirrorHand(Plane const& plane, Transform const& hand, Quat anatomyFrom, Quat anatomyTo);

// Something worn on one hand or forearm (`on`, a transform in the same space as the hands) carried to the mirror place on the
// other: where it sits in the first hand's anatomical frame (the hand bone `fromHand` with its AnatomyInHand), mirrored across
// that frame's fingers-thumb plane, in the other hand's frame. For two hands that are mirror images, the result is the mirror
// image of `on` (its position exactly; its X and Y axes reflected, Z completing a right-handed frame). The scale kept.
Transform MirrorOntoOtherHand(Transform const& on, Transform const& fromHand, Quat anatomyFrom, Transform const& toHand, Quat anatomyTo);

} // namespace mevr::ik::hand_mirror
