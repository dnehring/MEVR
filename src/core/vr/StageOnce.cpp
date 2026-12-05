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
    if (facts.blocked) {
        v.why = RestageWhy::Blocked;  // another room, however near
        return v;
    }
    // A similar location stays one wherever it lies (a step near the space's edge is no way out of it: Miranda's 1.2 m at her first
    // meeting, the owner standing at the edge, 2026-11-30's run).
    if (v.homeUnits > limits.similarUnits) {
        if (facts.space.have && v.fromCentreUnits > SpaceEdge(facts.space, limits)) {
            v.why = RestageWhy::OutOfSpace;
            return v;
        }
        if (limits.farMoves) {
            v.why = RestageWhy::Far;
            return v;
        }
    }
    v.kind = Restage::Shuffle;
    v.why = RestageWhy::Similar;
    return v;
}

bool FacingForAnotherPlace(Vec3 const& standsAt, Vec3 const& stageAt, StageOnceLimits const& limits) {
    return limits.on && Flat(standsAt, stageAt) > limits.keepUnits;
}

int PointedAt(Vec3 const& from, double yawDeg, std::span<Vec3 const> candidates, double maxDeg, double reachUnits) {
    constexpr double kDegPerRad = 180.0 / 3.14159265358979323846;
    int best = -1;
    double bestOff = maxDeg;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        double const d = Flat(candidates[i], from);
        if (d < 30.0 || d > reachUnits) continue;
        double const bearing = std::atan2(candidates[i].y - from.y, candidates[i].x - from.x) * kDegPerRad;
        double const off = std::abs(std::remainder(bearing - yawDeg, 360.0));
        if (off < bestOff) {
            bestOff = off;
            best = static_cast<int>(i);
        }
    }
    return best;
}

bool AddressesAnother(Vec3 const& from, double sceneYawDeg, std::span<Vec3 const> playerAt, std::span<Vec3 const> others,
    double maxDeg, double awayDeg, double reachUnits) {
    if (PointedAt(from, sceneYawDeg, others, maxDeg, reachUnits) < 0) return false;
    constexpr double kDegPerRad = 180.0 / 3.14159265358979323846;
    for (Vec3 const& p : playerAt) {
        if (Flat(p, from) < 30.0) continue;  // (standing on the person: no bearing)
        double const bearing = std::atan2(p.y - from.y, p.x - from.x) * kDegPerRad;
        if (std::abs(std::remainder(bearing - sceneYawDeg, 360.0)) <= awayDeg) return false;
    }
    return true;
}

bool LookOwedToPlayer(bool bystander, double playerOffBodyDeg, bool addressesAnother, double distanceUnits, double glanceDeg,
    double reachUnits) {
    if (addressesAnother || distanceUnits > reachUnits) return false;
    return !bystander || std::abs(playerOffBodyDeg) <= glanceDeg;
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
