// SPDX-License-Identifier: MIT
#include "core/vr/WalkIn.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mevr::vr::conversation_world {
namespace {

constexpr double kDegPerRad = 180.0 / 3.14159265358979323846;

double Flat(Vec3 const& a, Vec3 const& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

double Bearing(Vec3 const& from, Vec3 const& to) {
    return std::atan2(to.y - from.y, to.x - from.x) * kDegPerRad;
}

double Smooth(double edge0, double edge1, double x) {
    double const t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

char const* Name(LineWalkInWay way) {
    switch (way) {
        case LineWalkInWay::Carry: return "carried to its mark";
        case LineWalkInWay::Authored: return "played as the game made it";
        case LineWalkInWay::Stand: return "stood";
    }
    return "?";
}

char const* Name(LineWalkInWhy why) {
    switch (why) {
        case LineWalkInWhy::Mark: return "a mark the walk reaches";
        case LineWalkInWhy::NoMark: return "no mark: the walk ends where it stands";
        case LineWalkInWhy::Unseen: return "out of the player's sight";
        case LineWalkInWhy::NotPawn: return "no pawn to move";
        case LineWalkInWhy::Blocked: return "a wall or a closed door on the way to its mark";
        case LineWalkInWhy::PastPlayer: return "the way to its mark passes the player";
        case LineWalkInWhy::WayShort: return "its mark much nearer than the walk is long";
        case LineWalkInWhy::WayLong: return "its mark much farther than the walk is long";
        case LineWalkInWhy::NoCarry: return "not carried here (its own walk takes the mark after the walk-in)";
        case LineWalkInWhy::Off: return "off";
    }
    return "?";
}

LineWalkInVerdict JudgeLineWalkIn(LineWalkInFacts const& facts, LineWalkInLimits const& limits) {
    LineWalkInVerdict v;
    v.walkUnits = Flat(facts.walkFrom, facts.walkTo);
    if (!limits.on) {
        v.why = LineWalkInWhy::Off;
        return v;
    }
    std::optional<Vec3> mark = facts.mark;
    if (mark) {
        v.wayUnits = Flat(facts.standsAt, *mark);
        if (v.wayUnits <= limits.markUnits) {
            mark.reset();  // where it stands already
            v.wayUnits = 0.0;
        }
    }
    if (mark) {
        v.ratio = v.walkUnits >= limits.minWalkUnits ? v.wayUnits / v.walkUnits : std::numeric_limits<double>::infinity();
        if (!facts.pawn) {
            v.why = LineWalkInWhy::NotPawn;
        } else if (facts.blocked) {
            v.why = LineWalkInWhy::Blocked;
        } else if (facts.passesPlayer) {
            v.why = LineWalkInWhy::PastPlayer;
        } else if (v.ratio < limits.minRatio) {
            v.why = LineWalkInWhy::WayShort;
        } else if (v.ratio > limits.maxRatio) {
            v.why = LineWalkInWhy::WayLong;
        } else if (!limits.carry) {
            v.why = LineWalkInWhy::NoCarry;
        } else {
            // The walk laid along the way: the pawn turned by the angle from the walk's direction to the way's.
            v.way = LineWalkInWay::Carry;
            v.why = LineWalkInWhy::Mark;
            v.turnDeg = std::remainder(Bearing(facts.standsAt, *mark) - Bearing(facts.walkFrom, facts.walkTo), 360.0);
            return v;
        }
    } else {
        v.why = LineWalkInWhy::NoMark;
    }
    v.way = StandBecomesAuthored(facts.personSeen, facts.startSeen, limits) ? LineWalkInWay::Authored : LineWalkInWay::Stand;
    return v;
}

bool StandBecomesAuthored(bool personSeen, bool walkSeen, LineWalkInLimits const& limits) {
    return limits.on && limits.authored && !personSeen && !walkSeen;
}

double WalkProgress(double startUnits, double nowUnits, double before) {
    double const p = startUnits > 1.0 ? std::clamp(1.0 - nowUnits / startUnits, 0.0, 1.0) : 1.0;
    return std::max(before, p);
}

Vec3 CarryPlace(Vec3 const& from, Vec3 const& to, double p) {
    double const t = std::clamp(p, 0.0, 1.0);
    return {from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, from.z + (to.z - from.z) * t};
}

double CarryYaw(double startYaw, double turnDeg, std::optional<double> endYaw, double p) {
    double const walkYaw = startYaw + turnDeg;
    double yaw = startYaw + turnDeg * Smooth(0.0, 0.15, p);
    if (endYaw) yaw = walkYaw + std::remainder(*endYaw - walkYaw, 360.0) * Smooth(0.75, 1.0, p) + (yaw - walkYaw);
    return yaw;
}

void LineWalkInTally::Count(LineWalkInVerdict const& v) {
    ++walks;
    switch (v.way) {
        case LineWalkInWay::Carry:
            ++carried;
            carriedUnits += v.wayUnits;
            minRatio = carried == 1 ? v.ratio : std::min(minRatio, v.ratio);
            maxRatio = carried == 1 ? v.ratio : std::max(maxRatio, v.ratio);
            return;
        case LineWalkInWay::Authored: ++authored; break;
        case LineWalkInWay::Stand: ++stood; break;
    }
    switch (v.why) {
        case LineWalkInWhy::NoMark: ++noMark; break;
        case LineWalkInWhy::NotPawn: ++notPawn; break;
        case LineWalkInWhy::Blocked: ++blocked; break;
        case LineWalkInWhy::PastPlayer: ++pastPlayer; break;
        case LineWalkInWhy::WayShort: ++wayShort; break;
        case LineWalkInWhy::WayLong: ++wayLong; break;
        case LineWalkInWhy::NoCarry: ++noCarry; break;
        default: break;
    }
}

void LineWalkInTally::Ended(bool arrivedOnMark, double arrivalUnits) {
    ++(arrivedOnMark ? arrived : cutShort);
    maxArrivalUnits = std::max(maxArrivalUnits, arrivalUnits);
}

} // namespace mevr::vr::conversation_world
