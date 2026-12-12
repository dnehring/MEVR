// SPDX-License-Identifier: MIT
#include "core/vr/SceneContinuity.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace mevr::vr::conversation_world {
namespace {

double Wrap(double deg) {
    double d = std::remainder(deg, 360.0);
    if (d <= -180.0) d += 360.0;
    return d;
}

double Between(Vec3 const& a, Vec3 const& b) {
    double const dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

} // namespace

MotionJump JudgeMotion(MotionSample const& before, MotionSample const& now, double dtS, bool walking, MotionLimits const& limits) {
    MotionJump j;
    j.yawDeg = std::abs(Wrap(now.yawDeg - before.yawDeg));
    j.placeUnits = std::hypot(now.place.x - before.place.x, now.place.y - before.place.y);
    j.pelvisUnits = before.hasPelvis && now.hasPelvis ? Between(now.pelvis, before.pelvis) : 0.0;
    j.headUnits = before.hasHead && now.hasHead ? Between(now.head, before.head) : 0.0;
    if (!(dtS > 0.0) || dtS > limits.maxDtS) return j;
    j.judged = true;
    double const turn = std::max(limits.minTurnDeg, limits.turnDegPerS * dtS);
    double const place = std::max(limits.minPlaceUnits, limits.placeUnitsPerS * dtS);
    double const bone = std::max(limits.minBoneUnits, limits.boneUnitsPerS * dtS);
    if (!walking && j.yawDeg > turn) j.parts |= kMotionYaw;
    if (!walking && j.placeUnits > place) j.parts |= kMotionPlace;
    if (j.pelvisUnits > bone) j.parts |= kMotionPelvis;
    if (j.headUnits > bone) j.parts |= kMotionHead;
    return j;
}

std::string Describe(MotionJump const& jump) {
    std::string out;
    auto add = [&](std::string const& s) { out += (out.empty() ? "" : ", ") + s; };
    if (jump.parts & kMotionYaw) add(std::format("yaw {:.0f} deg", jump.yawDeg));
    if (jump.parts & kMotionPlace) add(std::format("place {:.0f} cm", jump.placeUnits));
    if (jump.parts & kMotionPelvis) add(std::format("pelvis {:.0f} cm", jump.pelvisUnits));
    if (jump.parts & kMotionHead) add(std::format("head {:.0f} cm", jump.headUnits));
    return out.empty() ? std::string("nothing") : out;
}

char const* Name(FacingEvent event) {
    switch (event) {
        case FacingEvent::None: return "none";
        case FacingEvent::Followed: return "followed";
        case FacingEvent::Kept: return "kept";
        case FacingEvent::Held: return "held";
        case FacingEvent::Eased: return "eased";
        case FacingEvent::Reface: return "re-face";
        case FacingEvent::Home: return "home";
        case FacingEvent::Cheat: return "camera cheat";
        case FacingEvent::Deferred: return "deferred";
        case FacingEvent::Unseen: return "out of sight";
    }
    return "?";
}

CheatVerdict JudgeCameraCheat(CheatFacts const& facts, CheatLimits const& limits) {
    CheatVerdict v;
    v.oldOffDeg = std::abs(Wrap(facts.cameraBearingDeg - facts.oldYawDeg));
    v.newOffDeg = std::abs(Wrap(facts.cameraBearingDeg - facts.newYawDeg));
    if (facts.partnerBearingDeg) {
        v.partnerGainDeg = std::abs(Wrap(*facts.partnerBearingDeg - facts.oldYawDeg)) - std::abs(Wrap(*facts.partnerBearingDeg - facts.newYawDeg));
    }
    v.cheat = limits.on && facts.placeUnits <= limits.placeUnits && v.oldOffDeg - v.newOffDeg >= limits.gainDeg &&
              v.partnerGainDeg < limits.partnerGainDeg;
    return v;
}

FacingStep StepSceneFacing(FacingState& state, FacingFacts const& facts, FacingLimits const& limits) {
    FacingStep step;
    double const dt = std::max(0.0, facts.dtS);
    if (!state.have || facts.own) {
        // The first look, or a walk's own turning: the body is the game's (or the walk's) as it is.
        bool const was = state.have;
        state = {};
        state.have = true;
        state.shownYaw = facts.actualYawDeg;
        step.yawDeg = facts.actualYawDeg;
        step.event = was && facts.own ? FacingEvent::Followed : FacingEvent::None;
        return step;
    }
    double const moved = std::abs(Wrap(facts.actualYawDeg - state.shownYaw));
    // The scene repeating the word already waited on, or already being turned to: nothing new to decide, and never "the game's own
    // turn" (else an eased turn's last few degrees would be taken in one tick).
    bool const sameWait = state.pending && std::abs(Wrap(facts.actualYawDeg - *state.pending)) < 1.0;
    bool const sameGoal = !state.pending && state.goal && std::abs(Wrap(facts.actualYawDeg - *state.goal)) < 1.0;
    bool const smallMove = !sameWait && !sameGoal && moved <= std::max(2.0, 360.0 * dt);  // the game turning it (ME1's test)
    if (smallMove) {
        if (!facts.ignoreGradual) {
            state.shownYaw = facts.actualYawDeg;
            step.event = moved > 0.05 ? FacingEvent::Followed : FacingEvent::None;
        }
    } else {
        step.sceneTurnDeg = moved;
        if (facts.cameraBearingDeg) {
            step.cheat = JudgeCameraCheat({state.shownYaw, facts.actualYawDeg, *facts.cameraBearingDeg, facts.placeAskUnits,
                                              facts.partnerBearingDeg},
                limits.cheat);
        }
        if (!sameWait && !sameGoal) {
            // The scene's newer word replaces the one waited on; the wait itself goes on from when it began (a scene re-staging every
            // shot would otherwise never see its turn: Jacob's catwalk words came every 2.5-3 s).
            bool const waiting = state.pending.has_value();
            state.pending.reset();
            if (moved <= limits.keepDeg) {
                step.event = FacingEvent::Kept;  // the same facing, near enough: what they were doing goes on
            } else if (step.cheat.cheat) {
                step.event = FacingEvent::Cheat;  // a turn toward the director's lens only: they keep what they were doing
            } else if (limits.hold && facts.playerBearingDeg &&
                       std::abs(Wrap(*facts.playerBearingDeg - facts.actualYawDeg)) > limits.attention.comfortDeg) {
                step.event = FacingEvent::Held;  // it would turn them away from the player they attend to (ME1's facingsHeld)
            } else if (facts.outOfSight.value_or(false)) {
                state.shownYaw = facts.actualYawDeg;  // a real re-stage nobody sees: at once
                state.goal.reset();
                state.away = false;
                step.event = FacingEvent::Unseen;
            } else if (limits.outOfSightWaitS > 0.0 && facts.outOfSight.has_value()) {
                state.pending = facts.actualYawDeg;  // seen: it waits for the person to be out of the player's sight
                if (!waiting) state.pendingSinceS = facts.nowS;
                step.event = FacingEvent::Deferred;
            } else {
                state.goal = facts.actualYawDeg;  // the scene's new facing, turned to at a natural rate (ME1's facingsEased)
                state.away = false;
                step.event = FacingEvent::Eased;
            }
        }
    }
    // A real re-stage waited on: at once once out of the player's sight, else turned to in view after the wait.
    if (state.pending && step.event != FacingEvent::Deferred) {
        double const waited = facts.nowS - state.pendingSinceS;
        if (facts.outOfSight.value_or(false)) {
            state.shownYaw = *state.pending;
            state.goal.reset();
            state.away = false;
            state.pending.reset();
            step.event = FacingEvent::Unseen;
            step.waitedS = waited;
        } else if (waited >= limits.outOfSightWaitS) {
            state.goal = *state.pending;
            state.away = false;
            state.pending.reset();
            step.event = FacingEvent::Eased;
            step.waitedS = waited;
            step.timedOut = true;
        }
    }
    if (facts.playerBearingDeg && state.attention.turning) state.goal.reset();
    AttentionStep const a = StepAttention(state.attention, state.shownYaw, facts.playerBearingDeg, dt, limits.attention);
    if (facts.playerBearingDeg) {
        state.engagedS = facts.nowS;
    } else if (state.away && state.homeYaw && limits.homeS >= 0.0 && facts.nowS - state.engagedS >= limits.homeS) {
        state.away = false;  // its lines with the player are over: back to the facing the scene composed (ME1's)
        state.goal = *state.homeYaw;
        if (step.event == FacingEvent::None || step.event == FacingEvent::Followed) step.event = FacingEvent::Home;
    }
    if (a.began) {
        if (!state.away) {
            state.homeYaw = state.shownYaw;
            state.away = true;
        }
        step.event = FacingEvent::Reface;
    }
    double const target = a.turning ? a.goalYawDeg : state.goal ? *state.goal : state.shownYaw;
    if (a.turning) {
        step.goalYawDeg = a.goalYawDeg;
    } else if (state.goal) {
        step.goalYawDeg = *state.goal;
    }
    state.shownYaw = Wrap(state.shownYaw + TurnStepDeg(Wrap(target - state.shownYaw), dt, limits.turnDegPerS));
    // (Arrived: the eased step lands on the goal itself, so nothing is left for a snap.)
    if (state.goal && std::abs(Wrap(*state.goal - state.shownYaw)) < 0.05) state.goal.reset();
    step.yawDeg = state.shownYaw;
    step.write = std::abs(Wrap(state.shownYaw - facts.actualYawDeg)) > 0.05;
    return step;
}

PlaceGlideStep StepPlaceGlide(PlaceGlide& state, Vec3 const& shown, std::optional<Vec3> const& goal, bool outOfSight, double dtS,
    PlaceGlideLimits const& limits) {
    PlaceGlideStep step;
    step.place = shown;
    if (goal) {
        state.on = true;
        state.goal = *goal;
    }
    if (!state.on) return step;
    if (outOfSight) {
        step.place = state.goal;  // nobody sees it: at once
        step.atOnce = true;
        step.arrived = true;
        state.on = false;
        return step;
    }
    double const dx = state.goal.x - shown.x, dy = state.goal.y - shown.y, dz = state.goal.z - shown.z;
    double const flat = std::hypot(dx, dy);
    double const pace = std::max(0.0, limits.unitsPerS) * std::max(0.0, dtS);
    if (flat <= std::max(limits.arriveUnits, pace)) {
        step.place = state.goal;
        step.arrived = true;
        state.on = false;
        return step;
    }
    double const f = pace / flat;
    step.place = {shown.x + dx * f, shown.y + dy * f, shown.z + dz * f};
    return step;
}

bool InViewCone(Vec3 const& inHead, double coneDeg) {
    double const l = std::sqrt(inHead.x * inHead.x + inHead.y * inHead.y + inHead.z * inHead.z);
    double const cone = std::cos(std::clamp(coneDeg, 0.0, 180.0) * (3.14159265358979323846 / 180.0));
    return l > 1e-6 && -inHead.z / l >= cone;
}

} // namespace mevr::vr::conversation_world
