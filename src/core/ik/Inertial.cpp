// SPDX-License-Identifier: MIT
#include "core/ik/Inertial.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::ik::inertial {
namespace {

constexpr double kDeg = 57.29577951308232;
// (1 + w t) e^(-w t) = 0.05 at w t = 4.744: the offset is at 5 % of where it began (at rest) after blendS.
constexpr double kSettle = 4.744;

Vec3 Clamped(Vec3 v, double most) {
    double const l = Length(v);
    return l > most && l > 0.0 ? v * (most / l) : v;
}

void DecayVec(Vec3& x, Vec3& v, double omega, double dtS) {
    Decay(x.x, v.x, omega, dtS);
    Decay(x.y, v.y, omega, dtS);
    Decay(x.z, v.z, omega, dtS);
}

} // namespace

char const* Name(Method method) {
    return method == Method::Dead ? "dead" : "inertial";
}

Vec3 StepRootLock(RootLock& state, Vec3 pelvis, double dtS, RootLockLimits const& limits) {
    Vec3 const flat{pelvis.x, pelvis.y, 0.0};
    if (!limits.on || !state.have || dtS > limits.maxDtS) {
        // Off, the first call, or a long gap: the animation's place as it is.
        state.have = true;
        state.locked = false;
        state.anchor = flat;
        state.last = flat;
        return {};
    }
    double const jump = Length(flat - state.last);
    if (!state.locked && dtS > 0.0 && jump > limits.jumpUnits) {
        state.locked = true;  // the anchor is where the pelvis stood before the jump (it followed the animation until now)
        ++state.locks;
    }
    if (state.locked && Length(flat - state.anchor) <= limits.releaseUnits) state.locked = false;  // back where it stood
    state.last = flat;
    if (!state.locked) {
        state.anchor = flat;
        return {};
    }
    Vec3 const shift = state.anchor - flat;
    state.maxShiftUnits = std::max(state.maxShiftUnits, Length(shift));
    return shift;
}

Vec3 KeepAnchorOnTurn(Vec3 anchor, Affine const& before, Affine const& now) {
    std::optional<Affine> const inverse = InverseAffine(now);
    if (!inverse) return anchor;
    Vec3 const moved = Vec3{now.m[3][0], now.m[3][1], now.m[3][2]} - Vec3{before.m[3][0], before.m[3][1], before.m[3][2]};
    Vec3 const at = TransformPoint(*inverse, TransformPoint(before, anchor) + moved);
    return Vec3{at.x, at.y, 0.0};
}

bool StepSpotGuard(SpotGuard& g, double rawWalkUnitsPerS, double rawFootUnitsPerS, Vec3 world, double dtS, bool locked, bool allowed,
    SpotGuardLimits const& l) {
    double speed = 0.0;
    bool const known = g.haveWorld;  // (the first call has no travel to compare: never on the spot)
    if (g.haveWorld && dtS > 0.0) {
        double const moved = std::hypot(world.x - g.lastWorld.x, world.y - g.lastWorld.y);
        speed = moved > l.teleportUnits ? 0.0 : moved / dtS;
    }
    g.lastWorld = world;
    g.haveWorld = true;
    // The line's start pose (the lock's own jump) or a pop: not a step.
    bool const jumped = dtS > 0.0 && std::max(rawWalkUnitsPerS, rawFootUnitsPerS) * dtS > l.jumpUnits;
    if (dtS > 0.0) {
        double const a = 1.0 - std::exp(-dtS / std::max(l.travelTauS, 1e-3));
        g.worldSpeed += (speed - g.worldSpeed) * a;
        if (!jumped) g.walkSpeed += (rawWalkUnitsPerS - g.walkSpeed) * a;
    }
    if (!jumped) {
        g.walks = rawWalkUnitsPerS >= l.walkUnitsPerS;
        g.sinceStepS = rawFootUnitsPerS >= l.stepUnitsPerS ? 0.0 : g.sinceStepS + std::max(dtS, 0.0);
    }
    g.steps = g.sinceStepS < l.stepGapS;
    bool const stepping = g.walks && g.steps;  // a walk (the feet stepping), not a sway (the feet planted)
    bool const travels = g.worldSpeed >= l.travelShare * std::max(g.walkSpeed, l.walkUnitsPerS);
    g.inPlace = known && locked && stepping && !travels;
    g.inPlaceS = g.inPlace ? g.inPlaceS + dtS : 0.0;
    g.stillS = stepping ? 0.0 : g.stillS + dtS;
    bool const may = allowed && locked;
    g.holding = may && (g.holding ? !travels && g.stillS < l.settleS : g.inPlace && g.inPlaceS >= l.engageS);
    return g.holding;
}

double OmegaFor(double blendS) {
    return kSettle / std::max(blendS, 0.02);
}

void Decay(double& x, double& v, double omega, double dtS) {
    if (!(dtS > 0.0)) return;
    double const e = std::exp(-omega * dtS);
    double const j = v + omega * x;
    double const nx = (x + j * dtS) * e;
    double const nv = (v - omega * j * dtS) * e;
    x = nx;
    v = nv;
}

Vec3 LogOf(Quat q) {
    q = Normalize(q);
    if (q.w < 0.0) q = {-q.x, -q.y, -q.z, -q.w};  // the shortest way round
    double const s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (s < 1e-9) return {2.0 * q.x, 2.0 * q.y, 2.0 * q.z};
    double const angle = 2.0 * std::atan2(s, q.w);
    return {q.x / s * angle, q.y / s * angle, q.z / s * angle};
}

Quat ExpOf(Vec3 v) {
    double const angle = Length(v);
    if (angle < 1e-9) return Normalize(Quat{v.x * 0.5, v.y * 0.5, v.z * 0.5, 1.0});
    double const s = std::sin(angle * 0.5) / angle;
    return {v.x * s, v.y * s, v.z * s, std::cos(angle * 0.5)};
}

void Reset(State& state) {
    state.bones = 0;
    state.primed = false;
    state.animatedAt.clear();
    state.animatedTurn.clear();
    state.drawn.clear();
    state.drawnBefore.clear();
    state.drawnDtS = 0.0;
    state.offsets.clear();
    state.deadBase.clear();
    state.deadMove.clear();
    state.deadTurn.clear();
    state.deadS = 0.0;
    state.blending = false;
    state.blendingS = 0.0;
}

Step Advance(State& state, std::span<Transform> pose, std::span<int const> parents, std::span<std::uint8_t const> blended,
    double dtS, Settings const& settings, std::span<std::uint8_t const> judged) {
    Step out;
    std::size_t const n = pose.size();
    if (n == 0 || parents.size() != n || blended.size() != n || (!judged.empty() && judged.size() != n)) return out;
    if (judged.empty()) judged = blended;
    // The animated pose in parent space (parents come before their children).
    state.local.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        int const p = parents[i];
        state.local[i] = p >= 0 && static_cast<std::size_t>(p) < i ? Relative(pose[i], pose[static_cast<std::size_t>(p)]) : pose[i];
    }
    auto const remember = [&](bool drawnIsAnimated) {
        state.animatedAt.resize(n);
        state.animatedTurn.resize(n);
        state.drawnAt.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            state.animatedAt[i] = pose[i].translation;  // (pose is still the game's here)
            state.animatedTurn[i] = state.local[i].rotation;
            state.drawnAt[i] = drawnIsAnimated ? pose[i].translation : state.drawnComponent[i].translation;
        }
        state.drawnBefore = state.drawn;
        state.drawn = drawnIsAnimated ? state.local : state.drawnLocal;
        state.drawnDtS = dtS;
    };
    if (!state.primed || state.bones != static_cast<int>(n)) {
        Reset(state);
        state.bones = static_cast<int>(n);
        state.primed = true;
        state.offsets.assign(n, BoneOffset{});
        state.drawn = state.local;
        remember(true);
        state.drawnDtS = 0.0;
        return out;
    }
    if (dtS > settings.maxDtS) {
        // A long gap (nobody saw the pose meanwhile): the game's pose as it is now, no blend carried over.
        if (state.blending) out.ended = true;
        state.blending = false;
        state.offsets.assign(n, BoneOffset{});
        remember(true);
        state.drawnDtS = 0.0;
        return out;
    }
    if (dtS > 0.0) {
        // The pop test: the animated pose against the last animated pose.
        out.judged = true;
        double const jumpLimit = std::max(settings.minJumpUnits, settings.speedUnitsPerS * dtS);
        double const turnLimit = std::max(settings.minTurnDeg, settings.turnDegPerS * dtS);
        double worst = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            if (judged[i] == 0 || blended[i] == 0) continue;
            double const moved = Length(pose[i].translation - state.animatedAt[i]);
            double const turned = AngleBetween(state.local[i].rotation, state.animatedTurn[i]) * kDeg;
            double const ratio = std::max(moved / jumpLimit, turned / turnLimit);
            if (ratio > worst) {
                worst = ratio;
                out.popBone = static_cast<int>(i);
                out.popUnits = moved;
                out.popDeg = turned;
            }
        }
        if (worst > 1.0) {
            // The blend's time: blendS, stretched so the largest gap between the pose drawn and the game's new one (component space,
            // the judged bones: an IK pole may stand anywhere) is never crossed faster than glideUnitsPerS, at most maxBlendS.
            double gap = 0.0;
            for (std::size_t i = 0; i < n && state.drawnAt.size() == n; ++i) {
                if (blended[i] != 0 && judged[i] != 0) gap = std::max(gap, Length(state.drawnAt[i] - pose[i].translation));
            }
            out.gapUnits = gap;
            if (gap > settings.maxGapUnits) {
                // No body moves so: the game's pose as it is, the state started over from it.
                out.refused = true;
                ++state.pops;
                state.blending = false;
                state.offsets.assign(n, BoneOffset{});
                remember(true);
                state.drawnDtS = 0.0;
                return out;
            }
            double const k = settings.method == Method::Dead ? 1.5 : 1.74;
            state.blendS = std::clamp(k * gap / std::max(settings.glideUnitsPerS, 1.0), settings.blendS,
                std::max(settings.blendS, settings.maxBlendS));
            out.blendS = state.blendS;
        }
        if (worst > 1.0 && settings.method == Method::Dead) {
            out.popped = true;
            ++state.pops;
            // Dead blending: the pose drawn last and its motion carried on from here, blended toward the game's.
            bool const rates = state.drawnDtS > 0.0 && state.drawnBefore.size() == n;
            state.deadBase = state.drawn;
            state.deadMove.assign(n, Vec3{});
            state.deadTurn.assign(n, Vec3{});
            for (std::size_t i = 0; i < n && rates; ++i) {
                Transform const& d = state.drawn[i];
                Transform const& b = state.drawnBefore[i];
                state.deadMove[i] = Clamped((d.translation - b.translation) * (1.0 / state.drawnDtS), settings.maxVelocityUnitsPerS);
                state.deadTurn[i] = Clamped(LogOf(d.rotation * Conjugate(b.rotation)) * (1.0 / state.drawnDtS), settings.maxTurnVelocityDegPerS / kDeg);
            }
            state.deadS = 0.0;
            state.method = Method::Dead;
            state.blending = true;
            state.blendingS = 0.0;
        } else if (worst > 1.0) {
            out.popped = true;
            ++state.pops;
            state.method = Method::Inertial;
            // Each blended bone's offset: from the game's new local transform to the one drawn last, with the drawn motion's rate
            // (the game's new motion taken as at rest: unknown for one frame), so the drawn body goes on from where it was.
            bool const rates = state.drawnDtS > 0.0 && state.drawnBefore.size() == n;
            for (std::size_t i = 0; i < n; ++i) {
                BoneOffset& o = state.offsets[i];
                if (blended[i] == 0) {
                    o = {};
                    continue;
                }
                Transform const& d = state.drawn[i];
                o.move = d.translation - state.local[i].translation;
                o.turn = LogOf(d.rotation * Conjugate(state.local[i].rotation));
                if (rates) {
                    Transform const& b = state.drawnBefore[i];
                    o.moveRate = Clamped((d.translation - b.translation) * (1.0 / state.drawnDtS), settings.maxVelocityUnitsPerS);
                    o.turnRate = Clamped(LogOf(d.rotation * Conjugate(b.rotation)) * (1.0 / state.drawnDtS),
                        settings.maxTurnVelocityDegPerS / kDeg);
                } else {
                    o.moveRate = {};
                    o.turnRate = {};
                }
            }
            state.blending = true;
            state.blendingS = 0.0;
        }
    }
    if (!state.blending) {
        remember(true);
        return out;
    }
    if (state.method == Method::Dead) {
        // The pose carried on along its decaying velocity (its integral: v (1 - e^(-k t)) / k), blended toward the game's by a
        // smoothstep of the time over blendS.
        state.deadS += std::max(dtS, 0.0);
        state.blendingS = state.deadS;
        double const k = 0.6931471805599453 / std::max(settings.deadDecayS, 0.01);
        double const carried = (1.0 - std::exp(-k * state.deadS)) / k;
        double const x = std::clamp(state.deadS / std::max(state.blendS, 0.02), 0.0, 1.0);
        double const alpha = x * x * (3.0 - 2.0 * x);
        state.drawnLocal.resize(n);
        state.drawnComponent.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            Transform t = state.local[i];
            if (blended[i] != 0 && state.deadBase.size() == n) {
                Transform const& base = state.deadBase[i];
                Vec3 const at = base.translation + state.deadMove[i] * carried;
                Quat const turned = Normalize(ExpOf(state.deadTurn[i] * carried) * base.rotation);
                Quat q = t.rotation;
                // (The short way round: slerp by the log of the difference.)
                Vec3 const toGame = LogOf(q * Conjugate(turned));
                t.rotation = Normalize(ExpOf(toGame * alpha) * turned);
                t.translation = at + (t.translation - at) * alpha;
                if (double const deg = Length(toGame) * (1.0 - alpha) * kDeg; deg > out.offsetDeg) {
                    out.offsetDeg = deg;
                    out.offsetBone = static_cast<int>(i);
                }
            }
            state.drawnLocal[i] = t;
            int const p = parents[i];
            state.drawnComponent[i] = p >= 0 && static_cast<std::size_t>(p) < i ? Compose(t, state.drawnComponent[static_cast<std::size_t>(p)]) : t;
        }
        remember(false);
        for (std::size_t i = 0; i < n; ++i) {
            out.offsetUnits = std::max(out.offsetUnits, Length(state.drawnComponent[i].translation - pose[i].translation));
            pose[i] = state.drawnComponent[i];
        }
        out.wrote = true;
        if (alpha >= 1.0) {
            state.blending = false;
            out.ended = true;
        }
        return out;
    }
    // The offsets decay (this call's share of the time: at a pop too, so the drawn body moves on from the last frame at once).
    double const omega = OmegaFor(state.blendS);
    double most = 0.0, mostRate = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        if (blended[i] == 0) continue;
        BoneOffset& o = state.offsets[i];
        DecayVec(o.move, o.moveRate, omega, dtS);
        DecayVec(o.turn, o.turnRate, omega, dtS);
        most = std::max({most, Length(o.move), Length(o.turn) * kDeg});
        mostRate = std::max({mostRate, Length(o.moveRate), Length(o.turnRate) * kDeg});
    }
    state.blendingS += std::max(dtS, 0.0);
    // The drawn pose: each blended bone's local transform with its offset, composed down the skeleton.
    state.drawnLocal.resize(n);
    state.drawnComponent.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        Transform t = state.local[i];
        if (blended[i] != 0) {
            BoneOffset const& o = state.offsets[i];
            t.rotation = Normalize(ExpOf(o.turn) * t.rotation);
            t.translation = t.translation + o.move;
            if (double const deg = Length(o.turn) * kDeg; deg > out.offsetDeg) {
                out.offsetDeg = deg;
                out.offsetBone = static_cast<int>(i);
            }
        }
        state.drawnLocal[i] = t;
        int const p = parents[i];
        state.drawnComponent[i] = p >= 0 && static_cast<std::size_t>(p) < i ? Compose(t, state.drawnComponent[static_cast<std::size_t>(p)]) : t;
    }
    remember(false);
    for (std::size_t i = 0; i < n; ++i) {
        out.offsetUnits = std::max(out.offsetUnits, Length(state.drawnComponent[i].translation - pose[i].translation));
        pose[i] = state.drawnComponent[i];
    }
    out.wrote = true;
    // Over: everything within a twentieth of a unit and a twentieth of a degree, at rest, or three blend times on.
    if ((most < 0.05 && mostRate < 0.5) || state.blendingS >= 3.0 * state.blendS) {
        state.blending = false;
        state.offsets.assign(n, BoneOffset{});
        out.ended = true;
    }
    return out;
}

} // namespace mevr::ik::inertial
