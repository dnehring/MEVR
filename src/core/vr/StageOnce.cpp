// SPDX-License-Identifier: MIT
#include "core/vr/StageOnce.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::vr::conversation_world {
namespace {

double Flat(Vec3 const& a, Vec3 const& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

// The flat distance from `p` to the segment a-b.
double ToSegment(Vec3 const& p, Vec3 const& a, Vec3 const& b) {
    double const dx = b.x - a.x, dy = b.y - a.y;
    double const l2 = dx * dx + dy * dy;
    if (l2 < 1.0) return Flat(p, a);
    double const t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0, 1.0);
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

} // namespace

StageSpace SpaceOf(std::span<Vec3 const> places) {
    StageSpace s;
    if (places.size() < 2) return s;
    for (Vec3 const& p : places) {
        s.centre.x += p.x;
        s.centre.y += p.y;
        s.centre.z += p.z;
    }
    double const n = static_cast<double>(places.size());
    s.centre = {s.centre.x / n, s.centre.y / n, s.centre.z / n};
    for (Vec3 const& p : places) s.radiusUnits = std::max(s.radiusUnits, Flat(p, s.centre));
    s.have = true;
    s.people = static_cast<int>(places.size());
    return s;
}

StageSpace Moved(StageSpace space, Vec3 const& shift) {
    space.centre = {space.centre.x + shift.x, space.centre.y + shift.y, space.centre.z + shift.z};
    return space;
}

double SpaceEdge(StageSpace const& space, StageOnceLimits const& limits) {
    return std::max(space.radiusUnits, limits.minRadiusUnits) + limits.marginUnits;
}

char const* Name(Restage kind) {
    switch (kind) {
        case Restage::Same: return "the same node";
        case Restage::Shuffle: return "dropped";
        case Restage::Real: return "a real move";
    }
    return "?";
}

char const* Name(RestageWhy why) {
    switch (why) {
        case RestageWhy::SameNode: return "a re-aim on the same node";
        case RestageWhy::Home: return "back home";
        case RestageWhy::Similar: return "a similar location";
        case RestageWhy::Far: return "far from its home";
        case RestageWhy::OutOfSpace: return "out of the conversation's space";
        case RestageWhy::Blocked: return "past a wall or a closed door";
    }
    return "?";
}

RestageVerdict JudgeRestage(RestageFacts const& facts, StageOnceLimits const& limits) {
    RestageVerdict v;
    v.stageMoveUnits = Flat(facts.stageAt, facts.to);
    v.homeUnits = Flat(facts.home, facts.to);
    if (facts.space.have) v.fromCentreUnits = Flat(facts.space.centre, facts.to);
    if (v.stageMoveUnits <= limits.keepUnits) return v;  // the same node again: a re-aim
    v.kind = Restage::Shuffle;
    if (v.homeUnits <= limits.keepUnits) {
        v.why = RestageWhy::Home;  // back onto where it stands
        return v;
    }
    v.kind = Restage::Real;
    if (facts.space.have && v.fromCentreUnits > SpaceEdge(facts.space, limits)) {
        v.why = RestageWhy::OutOfSpace;
        return v;
    }
    if (facts.blocked) {
        v.why = RestageWhy::Blocked;
        return v;
    }
    if (limits.farMoves && v.homeUnits > limits.similarUnits) {
        v.why = RestageWhy::Far;
        return v;
    }
    v.kind = Restage::Shuffle;
    v.why = RestageWhy::Similar;
    return v;
}

bool FacingForAnotherPlace(Vec3 const& standsAt, Vec3 const& stageAt, StageOnceLimits const& limits) {
    return limits.on && Flat(standsAt, stageAt) > limits.keepUnits;
}

bool WalkPassesPlayer(Vec3 const& from, Vec3 const& to, Vec3 const& eyes, Vec3 const& walkVelocity, double clearUnits, double aheadS) {
    if (ToSegment(eyes, from, to) < clearUnits) return true;
    Vec3 const ahead{eyes.x + walkVelocity.x * aheadS, eyes.y + walkVelocity.y * aheadS, eyes.z};
    return std::hypot(walkVelocity.x, walkVelocity.y) > 1.0 && ToSegment(ahead, from, to) < clearUnits;
}

void StageOnceTally::Count(RestageVerdict const& v) {
    ++asks;
    switch (v.kind) {
        case Restage::Same: ++same; return;
        case Restage::Shuffle: ++shuffles; if (v.why == RestageWhy::Home) ++home; return;
        case Restage::Real:
            ++real;
            if (v.why == RestageWhy::Far) ++distant;
            if (v.why == RestageWhy::OutOfSpace) ++outOfSpace;
            if (v.why == RestageWhy::Blocked) ++blocked;
            return;
    }
}

} // namespace mevr::vr::conversation_world
