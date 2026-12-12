// SPDX-License-Identifier: MIT
// The scene-intent model: who can turn, whom a look is owed to, where a face ends up (core/vr/SceneIntent.hpp).
#include "core/vr/SceneIntent.hpp"

#include "core/vr/StageOnce.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::vr::conversation_world {

namespace {

constexpr double kDegPerRad = 180.0 / 3.14159265358979323846;

double BearingOffDeg(Vec3 const& from, double yawDeg, Vec3 const& to) {
    double const bearing = std::atan2(to.y - from.y, to.x - from.x) * kDegPerRad;
    return std::abs(std::remainder(bearing - yawDeg, 360.0));
}

} // namespace

char const* Name(Mobility mobility) {
    switch (mobility) {
        case Mobility::Standing: return "standing";
        case Mobility::Seated: return "seated";
        case Mobility::Lying: return "lying";
        case Mobility::Fixed: return "fixed";
    }
    return "?";
}

Mobility MobilityOf(std::optional<double> headAboveUnits, bool fixedFacing, bool walks, MobilityLimits const& limits) {
    if (headAboveUnits && *headAboveUnits < limits.lyingHeadUnits) return Mobility::Lying;
    if (headAboveUnits ? *headAboveUnits < limits.seatedHeadUnits : !walks) return Mobility::Seated;
    return fixedFacing || !walks ? Mobility::Fixed : Mobility::Standing;
}

AttentionPlan PlanAttention(Mobility mobility, bool bystander, bool addressesAnother, double offDeg,
    double distanceUnits, bool allowReface, double glanceDeg) {
    using R = AttentionReason;
    if (mobility == Mobility::Lying) return {R::Lying, false, false};
    if (addressesAnother) return {R::OtherAddressee, false, false};
    if (!LookOwedToPlayer(false, offDeg, false, distanceUnits)) return {R::Remote, false, false};
    if (bystander || !TurnsBody(mobility)) {
        return {bystander ? R::Bystander : R::Held, LookOwedToPlayer(true, offDeg, false, distanceUnits, glanceDeg), false};
    }
    return allowReface ? AttentionPlan{R::Free, true, true} : AttentionPlan{R::Composed, true, false};
}

RoleAttention AttendToPlayer(RoleState& state, Role role, std::uint64_t who, std::optional<double> off,
    AttentionPlan plan, RoleLimits const& limits) {
    // Preserve the bystander's existing wider release angle and the pair's own response time.
    if (!plan.owed && plan.reason != AttentionReason::Bystander) {
        state = {};
        return {};
    }
    return AttendAs(state, role, who, off, plan.canTurn, limits);
}

double SettledBodyOffDeg(double offDeg, bool turnsForPlayer, FaceLimits const& limits) {
    double const off = std::abs(offDeg);
    return turnsForPlayer && off > limits.comfortDeg ? limits.settleDeg : off;
}

double ExpectedFaceOffDeg(double offDeg, bool turnsForPlayer, FaceLimits const& limits) {
    return std::max(limits.restDeg, SettledBodyOffDeg(offDeg, turnsForPlayer, limits) - limits.neckReachDeg);
}

LookForecast ForecastLook(IntentPerson const& person, Vec3 const& eyes, std::span<Vec3 const> playerAt, std::span<Vec3 const> others,
    bool playerOnMark, FaceLimits const& limits) {
    LookForecast f;
    double const off = BearingOffDeg(person.at, person.sceneYawDeg, eyes);
    f.addressesAnother = !person.bystander && person.mobility != Mobility::Lying &&
                         AddressesAnother(person.at, person.sceneYawDeg, playerAt, others);
    double const distance = std::hypot(person.at.x - eyes.x, person.at.y - eyes.y);
    auto const plan = PlanAttention(person.mobility, person.bystander, f.addressesAnother, off, distance,
        !playerOnMark && InRefaceRange(distance));
    f.owed = plan.owed;
    f.turns = plan.canTurn;
    f.bodyOffDeg = SettledBodyOffDeg(off, f.turns, limits);
    f.faceOffDeg = ExpectedFaceOffDeg(off, f.turns, limits);
    f.faceOff = f.owed && f.faceOffDeg > limits.faceOffDeg;
    return f;
}

bool SpeakerBehind(Vec3 const& eyes, double playerYawDeg, Vec3 const& speakerAt, FaceLimits const& limits) {
    if (std::hypot(speakerAt.x - eyes.x, speakerAt.y - eyes.y) < limits.behindNearUnits) return false;
    return BearingOffDeg(eyes, playerYawDeg, speakerAt) > limits.behindDeg;
}

} // namespace mevr::vr::conversation_world
