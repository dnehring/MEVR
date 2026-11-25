// SPDX-License-Identifier: MIT
#include "core/ik/HandMirror.hpp"

#include <cmath>

namespace mevr::ik::hand_mirror {

Vec3 ReflectPoint(Plane const& plane, Vec3 p) {
    return p - plane.normal * (2.0 * Dot(plane.normal, p - plane.point));
}

Vec3 ReflectDirection(Plane const& plane, Vec3 d) {
    return d - plane.normal * (2.0 * Dot(plane.normal, d));
}

std::optional<Plane> GunPlane(Transform const& hand, Vec3 barrelInHand, Vec3 upInHand, Vec3 muzzleInHand) {
    Vec3 const n = Cross(barrelInHand, upInHand);
    double const length = Length(n);
    double const scale = Length(barrelInHand) * Length(upInHand);
    if (!std::isfinite(length) || scale <= 0.0 || length < 0.05 * scale) {  // under ~3 degrees apart
        return std::nullopt;
    }
    Plane plane;
    plane.normal = Rotate(hand.rotation, n * (1.0 / length));
    plane.point = Apply(hand, muzzleInHand);
    return plane;
}

Quat MirrorHandRotation(Plane const& plane, Quat rotation, Quat anatomyFrom, Quat anatomyTo) {
    // The mirrored hand's fingers (anatomical X) and thumb side (Y) in this space, reflected: the other hand's.
    Quat const anatomical = rotation * anatomyFrom;
    Vec3 const x = ReflectDirection(plane, Rotate(anatomical, {1.0, 0.0, 0.0}));
    Vec3 const y = ReflectDirection(plane, Rotate(anatomical, {0.0, 1.0, 0.0}));
    // A reflection turns a right-handed frame into a left-handed one; the other hand's anatomical frame is X, Y, X x Y again.
    Quat const other = FromAxes(x, y, Cross(x, y));
    return Normalize(other * Conjugate(anatomyTo));
}

Transform MirrorHand(Plane const& plane, Transform const& hand, Quat anatomyFrom, Quat anatomyTo) {
    Transform out;
    out.translation = ReflectPoint(plane, hand.translation);
    out.rotation = MirrorHandRotation(plane, hand.rotation, anatomyFrom, anatomyTo);
    out.scale = hand.scale;
    return out;
}

Transform MirrorOntoOtherHand(Transform const& on, Transform const& fromHand, Quat anatomyFrom, Transform const& toHand, Quat anatomyTo) {
    Transform const from{Normalize(fromHand.rotation * anatomyFrom), fromHand.translation, 1.0};
    Transform const to{Normalize(toHand.rotation * anatomyTo), toHand.translation, 1.0};
    Transform local = Relative(on, from);
    // The reflection across the anatomical X-Y plane: z negated; a rotation conjugated by it keeps its z part and negates x, y.
    local.translation.z = -local.translation.z;
    local.rotation = {-local.rotation.x, -local.rotation.y, local.rotation.z, local.rotation.w};
    Transform out = Compose(local, to);
    out.scale = on.scale;
    return out;
}

} // namespace mevr::ik::hand_mirror
