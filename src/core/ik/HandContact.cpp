// SPDX-License-Identifier: MIT
#include "core/ik/HandContact.hpp"

#include "core/ik/BoneNames.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mevr::ik::hand_contact {
namespace {

bool Has(std::vector<std::string> const& tokens, std::string_view token) {
    return std::find(tokens.begin(), tokens.end(), token) != tokens.end();
}

bool HasAny(std::vector<std::string> const& tokens, std::initializer_list<std::string_view> words) {
    return std::any_of(words.begin(), words.end(), [&](std::string_view word) { return Has(tokens, word); });
}

bool Finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// A bone the colliders never use: fingers, the face, props and attachment helpers, IK and camera helpers, twist and roll
// bones, ends and nubs, the skeleton's root.
bool Unused(std::vector<std::string> const& t) {
    return HasAny(t, {"finger", "thumb", "index", "middle", "ring", "pink", "pinky", "toe", "eye", "jaw", "lip", "brow", "cheek",
                      "tongue", "teeth", "nose", "ear", "mouth", "lid", "prop", "ik", "lhik", "rhik", "lfik", "rfik", "swivel",
                      "camera", "god", "root", "hair", "cloth", "cape", "gun", "weapon", "attach", "socket", "twist", "roll",
                      "end", "nub", "helper", "dummy", "pole", "target", "lookat"});
}

// A unit direction across an axis (out of a capsule whose axis the hand sits on): horizontal where the axis allows.
Vec3 Across(Vec3 axis) {
    Vec3 const dir = Normalize(axis, {0.0, 0.0, 1.0});
    Vec3 across = Cross(dir, Vec3{0.0, 0.0, 1.0});
    if (Length(across) < 1e-6) {
        across = Cross(dir, Vec3{1.0, 0.0, 0.0});
    }
    return Normalize(across, {1.0, 0.0, 0.0});
}

} // namespace

char const* PartName(Part part) {
    switch (part) {
    case Part::None: return "none";
    case Part::Spine: return "spine";
    case Part::Collar: return "collar";
    case Part::Neck: return "neck";
    case Part::Head: return "head";
    case Part::UpperArm: return "upper arm";
    case Part::Forearm: return "forearm";
    case Part::Hand: return "hand";
    case Part::Thigh: return "thigh";
    case Part::Shin: return "shin";
    case Part::Foot: return "foot";
    case Part::Gun: return "gun";
    case Part::Wall: return "wall";
    case Part::Rung: return "rung";
    case Part::Rail: return "rail";
    case Part::Ledge: return "ledge";
    case Part::Body: return "body";
    }
    return "?";
}

bool IsWorld(Part part) {
    return part == Part::Rung || part == Part::Rail || part == Part::Ledge || part == Part::Wall;
}

std::optional<Capsule> WorldCapsule(Part part, Vec3 a, Vec3 b, double unitsPerMeter, double radiusMeters) {
    if ((part != Part::Rung && part != Part::Rail && part != Part::Ledge) || !Finite(a) || !Finite(b) || Length(b - a) < 0.01 * unitsPerMeter) {
        return std::nullopt;
    }
    double const r = radiusMeters > 0.0 ? radiusMeters : part == Part::Rung ? 0.02 : part == Part::Rail ? 0.025 : 0.04;
    Capsule c;
    c.a = a;
    c.b = b;
    c.radius = r * unitsPerMeter;
    c.part = part;
    return c;
}

Vec3 PinnedWrist(Vec3 wrist, Vec3 palmOffset, Pin const& pin) {
    if (!pin.active || !Finite(pin.point)) {
        return wrist;
    }
    double const w = std::clamp(pin.weight, 0.0, 1.0);
    Vec3 const onPin = pin.point - palmOffset;
    return wrist + (onPin - wrist) * w;
}

Part Classify(std::string_view boneName) {
    std::vector<std::string> const t = NameTokens(boneName);
    if (t.empty() || Unused(t)) {
        return Part::None;
    }
    if (IsHeadBone(boneName)) {
        return Part::Head;
    }
    if (Has(t, "neck")) {
        return Part::Neck;
    }
    if (HasAny(t, {"collar", "clavicle"})) {
        return Part::Collar;
    }
    if (HasAny(t, {"elbow", "forearm", "lowerarm"}) || (Has(t, "arm") && HasAny(t, {"fore", "lower"}))) {
        return Part::Forearm;
    }
    if (HasAny(t, {"wrist", "hand"})) {
        return Part::Hand;
    }
    if (HasAny(t, {"shoulder", "upperarm"}) || Has(t, "arm")) {
        return Part::UpperArm;
    }
    if (HasAny(t, {"knee", "calf", "shin", "lowerleg"}) || (Has(t, "leg") && HasAny(t, {"lower", "low"}))) {
        return Part::Shin;
    }
    if (HasAny(t, {"ankle", "foot", "heel"})) {
        return Part::Foot;
    }
    if (HasAny(t, {"hip", "thigh", "upleg", "upperleg"}) || Has(t, "leg")) {
        return Part::Thigh;
    }
    if (HasAny(t, {"spine", "back", "chest", "pelvis", "torso", "abdomen", "belly", "waist", "hips", "stomach", "spine1",
                   "spine2"})) {
        return Part::Spine;
    }
    return Part::None;
}

double RadiusMeters(Part part) {
    switch (part) {
    case Part::Spine: return 0.13;
    case Part::Collar: return 0.07;
    case Part::Neck: return 0.06;
    case Part::Head: return 0.10;
    case Part::UpperArm: return 0.06;
    case Part::Forearm: return 0.05;
    case Part::Hand: return 0.045;
    case Part::Thigh: return 0.085;
    case Part::Shin: return 0.06;
    case Part::None:
    case Part::Foot:
    case Part::Gun:
    case Part::Wall:
    case Part::Rung:
    case Part::Rail:
    case Part::Ledge:
    case Part::Body: break;
    }
    return 0.0;
}

std::vector<BonePart> PartsFor(std::vector<std::string> const& names, std::vector<int> const& parents) {
    std::size_t const count = (std::min)(names.size(), parents.size());
    std::vector<Part> kinds(count, Part::None);
    for (std::size_t i = 0; i < count; ++i) {
        kinds[i] = Classify(names[i]);
    }
    // The nearest ancestor the colliders use (twist bones and helpers passed over).
    auto usedParent = [&](std::size_t i) {
        int p = parents[i];
        for (int guard = 0; p >= 0 && static_cast<std::size_t>(p) < count && kinds[static_cast<std::size_t>(p)] == Part::None &&
                            guard < 8;
             ++guard) {
            p = parents[static_cast<std::size_t>(p)];
        }
        return p >= 0 && static_cast<std::size_t>(p) < count ? p : -1;
    };
    std::vector<BonePart> out;
    bool head = false;
    for (std::size_t i = 0; i < count; ++i) {
        Part const child = kinds[i];
        if (child == Part::None) {
            continue;
        }
        int const p = usedParent(i);
        if (p < 0) {
            continue;
        }
        Part const parent = kinds[static_cast<std::size_t>(p)];
        int const c = static_cast<int>(i);
        if (parent == Part::Spine && (child == Part::Spine || child == Part::Neck)) {
            out.push_back({Part::Spine, p, c});
        } else if ((parent == Part::Neck || parent == Part::Spine) && child == Part::Head && !head) {
            // The neck to the head bone, then the skull above it (the head bone sits at the skull's base).
            out.push_back({Part::Neck, p, c});
            out.push_back({Part::Head, p, c, 0.12});
            head = true;
        } else if (parent == Part::Collar && child == Part::UpperArm) {
            out.push_back({Part::Collar, p, c});
        } else if (parent == Part::UpperArm && child == Part::Forearm) {
            out.push_back({Part::UpperArm, p, c});
        } else if (parent == Part::Forearm && child == Part::Hand) {
            out.push_back({Part::Forearm, p, c});
            out.push_back({Part::Hand, p, c, 0.09});
        } else if (parent == Part::Thigh && child == Part::Shin) {
            out.push_back({Part::Thigh, p, c});
        } else if (parent == Part::Shin && child == Part::Foot) {
            out.push_back({Part::Shin, p, c});
        }
    }
    return out;
}

std::optional<Capsule> CapsuleOf(BonePart const& part, std::span<Vec3 const> positions, double unitsPerMeter) {
    if (part.from < 0 || part.to < 0 || static_cast<std::size_t>(part.from) >= positions.size() ||
        static_cast<std::size_t>(part.to) >= positions.size() || !(unitsPerMeter > 0.0)) {
        return std::nullopt;
    }
    Vec3 const from = positions[static_cast<std::size_t>(part.from)];
    Vec3 const to = positions[static_cast<std::size_t>(part.to)];
    if (!Finite(from) || !Finite(to)) {
        return std::nullopt;
    }
    double const length = Length(to - from);
    if (length < 0.01 * unitsPerMeter || length > 1.0 * unitsPerMeter) {
        return std::nullopt;
    }
    Capsule capsule;
    capsule.part = part.part;
    capsule.radius = RadiusMeters(part.part) * unitsPerMeter;
    if (part.extendMeters > 0.0) {
        capsule.a = to;
        capsule.b = to + (to - from) * (part.extendMeters * unitsPerMeter / length);
    } else {
        capsule.a = from;
        capsule.b = to;
    }
    return capsule;
}

WallsResult PushOutOfWalls(Vec3 point, double radius, std::span<Wall const> walls) {
    WallsResult out;
    out.point = point;
    if (!Finite(point) || !(radius > 0.0)) {
        return out;
    }
    for (int pass = 0; pass < 2; ++pass) {
        for (std::size_t i = 0; i < walls.size(); ++i) {
            Wall const& w = walls[i];
            if (!w.palm || !Finite(w.point) || !Finite(w.normal) || Length(w.normal) < 0.5) {
                continue;
            }
            Vec3 const n = Normalize(w.normal);
            double const above = Dot(out.point - w.point, n);
            if (above >= radius) {
                continue;
            }
            double const wanted = Dot(point - w.point, n);
            if (pass == 0 && radius - wanted > out.depth) {
                out.depth = radius - wanted;
                out.wall = static_cast<int>(i);
                out.normal = n;
            }
            out.point = out.point + n * (radius - above);
            out.touching = true;
        }
    }
    return out;
}

Vec3 ClosestOnSegment(Vec3 p, Vec3 a, Vec3 b) {
    Vec3 const ab = b - a;
    double const lengthSquared = Dot(ab, ab);
    if (lengthSquared <= 1e-12) {
        return a;
    }
    double const t = std::clamp(Dot(p - a, ab) / lengthSquared, 0.0, 1.0);
    return a + ab * t;
}

Result PushOut(Vec3 point, double handRadius, std::span<Capsule const> capsules, std::optional<Vec3> previous) {
    Result result;
    result.point = point;
    if (!Finite(point) || capsules.empty()) {
        return result;
    }
    handRadius = std::isfinite(handRadius) && handRadius > 0.0 ? handRadius : 0.0;
    // How deep the controller's own point is in each capsule (the haptics' measure).
    for (std::size_t k = 0; k < capsules.size(); ++k) {
        Capsule const& c = capsules[k];
        double const need = c.radius + handRadius;
        double const overlap = need - Length(point - ClosestOnSegment(point, c.a, c.b));
        if (overlap > result.depth) {
            result.depth = overlap;
            result.capsule = static_cast<int>(k);
        }
    }
    if (result.capsule < 0) {
        return result;
    }
    result.touching = true;
    bool const usePrevious = previous.has_value() && Finite(*previous);
    for (int pass = 0; pass < 4; ++pass) {
        bool moved = false;
        for (std::size_t k = 0; k < capsules.size(); ++k) {
            Capsule const& c = capsules[k];
            double const need = c.radius + handRadius;
            Vec3 const onAxis = ClosestOnSegment(result.point, c.a, c.b);
            Vec3 const away = result.point - onAxis;
            double const distance = Length(away);
            if (distance >= need - 1e-9) {
                continue;
            }
            Vec3 normal = distance > 1e-9 ? away * (1.0 / distance) : Across(c.b - c.a);
            if (usePrevious) {
                // The side the hand was on last time: past the axis it would otherwise pop through to the far side.
                Vec3 const before = *previous - ClosestOnSegment(*previous, c.a, c.b);
                double const beforeLength = Length(before);
                if (beforeLength > 1e-9) {
                    Vec3 const side = before * (1.0 / beforeLength);
                    if (Dot(normal, side) < 0.0 || distance <= 1e-9) {
                        normal = side;
                    }
                }
            }
            result.point = onAxis + normal * need;
            if (static_cast<int>(k) == result.capsule) {
                result.normal = normal;
            }
            moved = true;
        }
        if (!moved) {
            break;
        }
    }
    if (Length(result.normal) < 0.5) {
        Vec3 const away = result.point - point;
        result.normal = Normalize(away, {0.0, 0.0, 1.0});
    }
    return result;
}

SegmentPair ClosestBetweenSegments(Vec3 p0, Vec3 p1, Vec3 q0, Vec3 q1) {
    // The two lines' closest points, each clamped to its segment and the other recomputed for it.
    constexpr double kEps = 1e-12;
    Vec3 const d1 = p1 - p0;
    Vec3 const d2 = q1 - q0;
    Vec3 const r = p0 - q0;
    double const a = Dot(d1, d1);
    double const e = Dot(d2, d2);
    double const f = Dot(d2, r);
    SegmentPair out;
    if (a <= kEps && e <= kEps) {
        out.s = out.t = 0.0;
    } else if (a <= kEps) {
        out.s = 0.0;
        out.t = std::clamp(f / e, 0.0, 1.0);
    } else {
        double const c = Dot(d1, r);
        if (e <= kEps) {
            out.t = 0.0;
            out.s = std::clamp(-c / a, 0.0, 1.0);
        } else {
            double const b = Dot(d1, d2);
            double const denominator = a * e - b * b;
            out.s = denominator > kEps ? std::clamp((b * f - c * e) / denominator, 0.0, 1.0) : 0.0;
            out.t = (b * out.s + f) / e;
            if (out.t < 0.0) {
                out.t = 0.0;
                out.s = std::clamp(-c / a, 0.0, 1.0);
            } else if (out.t > 1.0) {
                out.t = 1.0;
                out.s = std::clamp((b - c) / a, 0.0, 1.0);
            }
        }
    }
    out.onP = p0 + d1 * out.s;
    out.onQ = q0 + d2 * out.t;
    return out;
}

namespace {

Gun Moved(Gun const& gun, Vec3 delta) {
    return {gun.a + delta, gun.b + delta, gun.radius};
}

// How far the held thing is into `wall` with the move `delta` (positive: in by that much).
double WallDepth(Wall const& wall, Vec3 normal, Vec3 palm, double palmRadius, std::optional<Gun> const& gun, Vec3 delta) {
    double depth = -std::numeric_limits<double>::infinity();
    if (wall.palm) {
        depth = (std::max)(depth, palmRadius - Dot(palm + delta - wall.point, normal));
    }
    if (gun && gun->radius > 0.0 && wall.gunFrom <= 1.0) {
        // Linear along the gun: the deepest point of its part beyond the surface is one of that part's ends.
        double const from = std::clamp(wall.gunFrom, 0.0, 1.0);
        Vec3 const start = gun->a + (gun->b - gun->a) * from + delta;
        Vec3 const end = gun->b + delta;
        depth = (std::max)({depth, gun->radius - Dot(start - wall.point, normal), gun->radius - Dot(end - wall.point, normal)});
    }
    return depth;
}

// The way out of a capsule for the gun whose closest points to its axis are `onGun` and `onAxis`: away from the axis, or (the
// axes crossing) across both.
Vec3 OutOfCapsule(Vec3 onGun, Vec3 onAxis, Gun const& gun, Capsule const& c) {
    Vec3 const away = onGun - onAxis;
    double const distance = Length(away);
    if (distance > 1e-9) {
        return away * (1.0 / distance);
    }
    Vec3 const across = Cross(gun.b - gun.a, c.b - c.a);
    return Length(across) > 1e-9 ? Normalize(across, {0.0, 0.0, 1.0}) : Across(c.b - c.a);
}

} // namespace

HeldResult PushOutHeld(Vec3 palm, double palmRadius, std::optional<Gun> const& gun, std::span<Capsule const> capsules,
    std::span<Wall const> walls, std::optional<Held> const& previous) {
    HeldResult result;
    result.placed = {palm, gun};
    bool const gunUsable = gun && Finite(gun->a) && Finite(gun->b) && std::isfinite(gun->radius) && gun->radius > 0.0;
    std::optional<Gun> const held = gunUsable ? gun : std::nullopt;
    if (!Finite(palm) || (capsules.empty() && walls.empty())) {
        return result;
    }
    palmRadius = std::isfinite(palmRadius) && palmRadius > 0.0 ? palmRadius : 0.0;
    // How deep the wanted place is into each thing (the haptics' measure), and which was deepest.
    for (std::size_t k = 0; k < capsules.size(); ++k) {
        Capsule const& c = capsules[k];
        double const palmOverlap = palmRadius > 0.0 ? c.radius + palmRadius - Length(palm - ClosestOnSegment(palm, c.a, c.b)) : 0.0;
        if (palmOverlap > result.depth) {
            result.depth = palmOverlap;
            result.capsule = static_cast<int>(k);
            result.wall = -1;
            result.byGun = false;
        }
        if (held) {
            SegmentPair const pair = ClosestBetweenSegments(held->a, held->b, c.a, c.b);
            double const gunOverlap = c.radius + held->radius - Length(pair.onP - pair.onQ);
            if (gunOverlap > result.depth) {
                result.depth = gunOverlap;
                result.capsule = static_cast<int>(k);
                result.wall = -1;
                result.byGun = true;
            }
        }
    }
    for (std::size_t k = 0; k < walls.size(); ++k) {
        Wall const& w = walls[k];
        if (!Finite(w.point) || !Finite(w.normal) || Length(w.normal) < 1e-9) {
            continue;
        }
        Vec3 const n = Normalize(w.normal, {0.0, 0.0, 1.0});
        double const palmDepth = w.palm ? palmRadius - Dot(palm - w.point, n) : -1.0;
        double const depth = WallDepth(w, n, palm, palmRadius, held, {});
        if (depth > result.depth) {
            result.depth = depth;
            result.capsule = -1;
            result.wall = static_cast<int>(k);
            result.byGun = depth > palmDepth + 1e-9;
        }
    }
    if (result.capsule < 0 && result.wall < 0) {
        return result;
    }
    result.touching = true;
    Vec3 delta;
    bool const usePrevious = previous.has_value() && Finite(previous->palm);
    for (int pass = 0; pass < 6; ++pass) {
        bool moved = false;
        for (std::size_t k = 0; k < capsules.size(); ++k) {
            Capsule const& c = capsules[k];
            bool const deepest = result.wall < 0 && static_cast<int>(k) == result.capsule;
            // The palm.
            if (palmRadius > 0.0) {
                Vec3 const at = palm + delta;
                double const need = c.radius + palmRadius;
                Vec3 const onAxis = ClosestOnSegment(at, c.a, c.b);
                Vec3 const away = at - onAxis;
                double const distance = Length(away);
                if (distance < need - 1e-9) {
                    Vec3 normal = distance > 1e-9 ? away * (1.0 / distance) : Across(c.b - c.a);
                    if (usePrevious) {
                        Vec3 const before = previous->palm - ClosestOnSegment(previous->palm, c.a, c.b);
                        double const beforeLength = Length(before);
                        if (beforeLength > 1e-9 && (Dot(normal, before) < 0.0 || distance <= 1e-9)) {
                            normal = before * (1.0 / beforeLength);
                        }
                    }
                    delta = delta + normal * (need - Dot(at - onAxis, normal));
                    if (deepest && !result.byGun) {
                        result.normal = normal;
                    }
                    moved = true;
                }
            }
            // The gun.
            if (held) {
                Gun const g = Moved(*held, delta);
                double const need = c.radius + g.radius;
                SegmentPair const pair = ClosestBetweenSegments(g.a, g.b, c.a, c.b);
                double const distance = Length(pair.onP - pair.onQ);
                if (distance < need - 1e-9) {
                    Vec3 normal = OutOfCapsule(pair.onP, pair.onQ, g, c);
                    if (usePrevious && previous->gun && Finite(previous->gun->a) && Finite(previous->gun->b)) {
                        SegmentPair const before = ClosestBetweenSegments(previous->gun->a, previous->gun->b, c.a, c.b);
                        Vec3 const side = before.onP - before.onQ;
                        double const sideLength = Length(side);
                        if (sideLength > 1e-9 && (Dot(normal, side) < 0.0 || distance <= 1e-9)) {
                            normal = side * (1.0 / sideLength);
                        }
                    }
                    // Out along `normal` until the gun's axis is `need` from the capsule's (one step; the passes settle the rest).
                    delta = delta + normal * (need - Dot(pair.onP - pair.onQ, normal));
                    if (deepest && result.byGun) {
                        result.normal = normal;
                    }
                    moved = true;
                }
            }
        }
        for (std::size_t k = 0; k < walls.size(); ++k) {
            Wall const& w = walls[k];
            if (!Finite(w.point) || !Finite(w.normal) || Length(w.normal) < 1e-9) {
                continue;
            }
            Vec3 const n = Normalize(w.normal, {0.0, 0.0, 1.0});
            double const depth = WallDepth(w, n, palm, palmRadius, held, delta);
            if (depth > 1e-9) {
                delta = delta + n * depth;
                if (static_cast<int>(k) == result.wall) {
                    result.normal = n;
                }
                moved = true;
            }
        }
        if (!moved) {
            break;
        }
    }
    if (Length(result.normal) < 0.5) {
        result.normal = Normalize(delta, {0.0, 0.0, 1.0});
    }
    result.delta = delta;
    result.placed.palm = palm + delta;
    result.placed.gun = held ? std::optional<Gun>(Moved(*held, delta)) : std::nullopt;
    return result;
}

std::optional<Gun> GunOnHand(Vec3 wrist, Quat rotation, Vec3 barrelInHand, Vec3 muzzleInHand, double handScale, double radius,
    double minLength) {
    if (!Finite(wrist) || !Finite(barrelInHand) || !Finite(muzzleInHand) || !std::isfinite(handScale) || !(handScale > 0.0) ||
        !std::isfinite(radius) || !(radius > 0.0) || !(Length(barrelInHand) > 1e-9)) {
        return std::nullopt;
    }
    Vec3 const barrel = Normalize(Rotate(rotation, barrelInHand), {1.0, 0.0, 0.0});
    Vec3 const muzzle = wrist + Rotate(rotation, muzzleInHand * handScale);
    double const ahead = Dot(muzzle - wrist, barrel);
    if (!Finite(muzzle) || !(ahead >= minLength)) {
        return std::nullopt;
    }
    return Gun{muzzle - barrel * ahead, muzzle, radius};
}

double PressAmplitude(double depth, double handRadius, double minAmplitude, double maxAmplitude) {
    if (!(depth > 0.0) || !(handRadius > 0.0)) {
        return 0.0;
    }
    double const share = std::clamp(depth / (2.0 * handRadius), 0.0, 1.0);
    return minAmplitude + (maxAmplitude - minAmplitude) * share;
}

} // namespace mevr::ik::hand_contact
