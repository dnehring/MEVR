// SPDX-License-Identifier: MIT
#include "core/vr/Spectator.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <mutex>

namespace mevr::vr::spectator {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kDegToRad = kPi / 180.0f;

std::mutex gMutex;
Frame gHistory[kHistory];
std::uint64_t gSequence = 0;
std::uint64_t gResets = 0;

constexpr int kArms = 32;
struct ArmEntry {
    std::uint64_t arm = 0;
    std::uint64_t sequence = 0;
};
ArmEntry gArms[kArms];
int gArmNext = 0;

float Length(XrVector3f const& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

// One axis of the critically damped spring (Game Programming Gems 4, "Critically Damped Ease-In/Ease-Out Smoothing"):
// `change` is current minus target; returns the new change and updates the velocity. Never passes the target.
float Damp(float change, float& velocity, float omega, float dt) {
    float const x = omega * dt;
    float const decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
    float const temp = (velocity + omega * change) * dt;
    velocity = (velocity - omega * temp) * decay;
    float next = (change + temp) * decay;
    if ((change > 0.0f && next < 0.0f) || (change < 0.0f && next > 0.0f)) {  // an overshoot: stop at the target
        next = 0.0f;
        velocity = 0.0f;
    }
    return next;
}

} // namespace

float TanHalfX(float fovDeg) {
    return std::tan(std::clamp(fovDeg, 1.0f, 170.0f) * 0.5f * kDegToRad);
}

float TanHalfY(float fovDeg, int width, int height) {
    float const aspect = width > 0 && height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 16.0f / 9.0f;
    return TanHalfX(fovDeg) / aspect;
}

XrFovf Fov(float fovDeg, int width, int height) {
    float const x = std::atan(TanHalfX(fovDeg));
    float const y = std::atan(TanHalfY(fovDeg, width, height));
    return {-x, x, y, -y};
}

std::optional<float> AutoFovDeg(XrFovf const& left, XrFovf const& right, float maxDeg) {
    float const outerLeft = -left.angleLeft;
    float const outerRight = right.angleRight;
    float const limit = 85.0f * kDegToRad;
    auto const real = [limit](float a) { return std::isfinite(a) && a > 0.0f && a <= limit; };
    if (!real(outerLeft) || !real(outerRight)) {
        return std::nullopt;
    }
    float const deg = 2.0f * std::max(outerLeft, outerRight) / kDegToRad;
    float const cap = std::isfinite(maxDeg) ? std::clamp(maxDeg, 40.0f, 170.0f) : 120.0f;
    return std::clamp(deg, 40.0f, cap);
}

float EffectiveFovDeg(Settings const& settings, std::optional<float> autoDeg) {
    return settings.fovAuto && autoDeg ? *autoDeg : settings.fovDeg;
}

namespace {
std::mutex gFovMutex;
XrFovf gEyeFov[2]{};
std::uint64_t gEyeFovMs = 0;
} // namespace

void NoteEyeFovs(XrFovf const& left, XrFovf const& right) {
    std::lock_guard lock(gFovMutex);
    gEyeFov[0] = left;
    gEyeFov[1] = right;
    gEyeFovMs = GetTickCount64();
}

std::optional<std::pair<XrFovf, XrFovf>> EyeFovs(std::uint64_t maxAgeMs) {
    std::lock_guard lock(gFovMutex);
    if (gEyeFovMs == 0 || GetTickCount64() - gEyeFovMs > maxAgeMs) {
        return std::nullopt;
    }
    return std::pair{gEyeFov[0], gEyeFov[1]};
}

bool PresentDue(PresentPace& pace, std::uint64_t nowUs, float hz) {
    if (!(hz > 0.0f) || !std::isfinite(hz)) {
        pace = PresentPace{};
        return true;
    }
    if (pace.lastUs == 0 || nowUs < pace.lastUs) {
        pace.lastUs = nowUs;
        pace.credit = 0.0;
        return true;
    }
    double const elapsedS = static_cast<double>(nowUs - pace.lastUs) * 1.0e-6;
    pace.lastUs = nowUs;
    pace.credit = std::min(pace.credit + elapsedS * static_cast<double>(hz), 2.0);
    if (pace.credit >= 1.0) {
        pace.credit -= 1.0;
        return true;
    }
    return false;
}

XrQuaternionf Multiply(XrQuaternionf const& a, XrQuaternionf const& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

XrQuaternionf Conjugate(XrQuaternionf const& q) {
    return {-q.x, -q.y, -q.z, q.w};
}

XrQuaternionf Normalize(XrQuaternionf const& q) {
    float const n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(n > 1e-12f) || !std::isfinite(n)) {
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
    return {q.x / n, q.y / n, q.z / n, q.w / n};
}

XrVector3f Rotate(XrQuaternionf const& q, XrVector3f const& v) {
    XrVector3f const u{q.x, q.y, q.z};
    XrVector3f const t{2.0f * (u.y * v.z - u.z * v.y), 2.0f * (u.z * v.x - u.x * v.z), 2.0f * (u.x * v.y - u.y * v.x)};
    return {v.x + q.w * t.x + (u.y * t.z - u.z * t.y), v.y + q.w * t.y + (u.z * t.x - u.x * t.z),
        v.z + q.w * t.z + (u.x * t.y - u.y * t.x)};
}

XrVector3f Log(XrQuaternionf const& q0) {
    XrQuaternionf q = Normalize(q0);
    if (q.w < 0.0f) {  // the short way round
        q = {-q.x, -q.y, -q.z, -q.w};
    }
    float const s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
    if (!(s > 1e-7f)) {
        return {0.0f, 0.0f, 0.0f};
    }
    float const angle = 2.0f * std::atan2(s, q.w);
    return {q.x / s * angle, q.y / s * angle, q.z / s * angle};
}

XrQuaternionf Exp(XrVector3f const& v) {
    float const angle = Length(v);
    if (!(angle > 1e-7f) || !std::isfinite(angle)) {
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
    float const s = std::sin(0.5f * angle) / angle;
    return {v.x * s, v.y * s, v.z * s, std::cos(0.5f * angle)};
}

float AngleBetween(XrQuaternionf const& a, XrQuaternionf const& b) {
    return Length(Log(Multiply(b, Conjugate(a))));
}

void Snap(Follow& follow, XrPosef const& target) {
    follow.valid = true;
    follow.pose = target;
    follow.pose.orientation = Normalize(target.orientation);
    follow.velocity = {0.0f, 0.0f, 0.0f};
    follow.angularVelocity = {0.0f, 0.0f, 0.0f};
}

void Step(Follow& follow, XrPosef const& target, float dtS, float smoothS) {
    if (!follow.valid || !(smoothS > 0.0f) || !std::isfinite(smoothS)) {
        Snap(follow, target);
        return;
    }
    float const dt = std::isfinite(dtS) ? std::clamp(dtS, 0.0f, 0.25f) : 0.0f;
    if (!(dt > 0.0f)) {
        return;
    }
    float const omega = 2.0f / smoothS;
    // Position: each axis on its own.
    float change[3] = {follow.pose.position.x - target.position.x, follow.pose.position.y - target.position.y,
        follow.pose.position.z - target.position.z};
    float* velocity[3] = {&follow.velocity.x, &follow.velocity.y, &follow.velocity.z};
    for (int i = 0; i < 3; ++i) {
        change[i] = Damp(change[i], *velocity[i], omega, dt);
    }
    follow.pose.position = {target.position.x + change[0], target.position.y + change[1], target.position.z + change[2]};
    // Orientation: the rotation from the target to the current pose as a vector (current = Exp(e) * target), damped
    // the same way, then back.
    XrQuaternionf const targetQ = Normalize(target.orientation);
    XrVector3f e = Log(Multiply(follow.pose.orientation, Conjugate(targetQ)));
    float* angular[3] = {&follow.angularVelocity.x, &follow.angularVelocity.y, &follow.angularVelocity.z};
    float* components[3] = {&e.x, &e.y, &e.z};
    for (int i = 0; i < 3; ++i) {
        *components[i] = Damp(*components[i], *angular[i], omega, dt);
    }
    follow.pose.orientation = Normalize(Multiply(Exp(e), targetQ));
}

namespace {

bool ValidFov(XrFovf const& f) {
    float const limit = 85.0f * kDegToRad;
    auto const ok = [limit](float a) { return std::isfinite(a) && std::abs(a) <= limit; };
    return ok(f.angleLeft) && ok(f.angleRight) && ok(f.angleUp) && ok(f.angleDown) &&
        f.angleLeft < f.angleRight - 0.05f && f.angleDown < f.angleUp - 0.05f;
}

float Dot3(XrVector3f const& a, XrVector3f const& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

bool FitsEnvelope(XrQuaternionf const& delta, EyePlan const& plan) {
    static constexpr float kPerimeter[16][2] = {
        {-1.0f, -1.0f}, {-0.5f, -1.0f}, {0.0f, -1.0f}, {0.5f, -1.0f}, {1.0f, -1.0f},
        {-1.0f, -0.5f}, {1.0f, -0.5f}, {-1.0f, 0.0f}, {1.0f, 0.0f}, {-1.0f, 0.5f}, {1.0f, 0.5f},
        {-1.0f, 1.0f}, {-0.5f, 1.0f}, {0.0f, 1.0f}, {0.5f, 1.0f}, {1.0f, 1.0f},
    };
    constexpr float kEps = 0.002f;
    float const loX = plan.envTanL + kEps;
    float const hiX = plan.envTanR - kEps;
    float const loY = plan.envTanD + kEps;
    float const hiY = plan.envTanU - kEps;
    for (auto const& pt : kPerimeter) {
        float const tx = pt[0] * plan.tanHalfX;
        float const ty = plan.yCenter + plan.tanHalfY * VerticalStretch(pt[1], plan.verticalCurve);
        float const invLen = 1.0f / std::sqrt(tx * tx + ty * ty + 1.0f);
        XrVector3f const dHead = Rotate(delta, {tx * invLen, ty * invLen, -invLen});
        if (!(dHead.z < -0.05f)) {
            return false;
        }
        float const hx = dHead.x / -dHead.z;
        float const hy = dHead.y / -dHead.z;
        if (hx < loX || hx > hiX || hy < loY || hy > hiY) {
            return false;
        }
    }
    return true;
}

} // namespace

XrQuaternionf MidpointOrientation(XrQuaternionf const& a, XrQuaternionf const& b) {
    XrQuaternionf const qa = Normalize(a);
    XrQuaternionf qb = Normalize(b);
    float const dot = qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w;
    if (dot < 0.0f) {
        qb = {-qb.x, -qb.y, -qb.z, -qb.w};
    }
    return Normalize({qa.x + qb.x, qa.y + qb.y, qa.z + qb.z, qa.w + qb.w});
}

XrFovf ProjectFovIntoFrame(XrFovf const& eyeFov, XrQuaternionf const& eyeToHead) {
    if (!ValidFov(eyeFov)) {
        return eyeFov;
    }
    XrQuaternionf const q = Normalize(eyeToHead);
    if (std::abs(q.x) < 1e-6f && std::abs(q.y) < 1e-6f && std::abs(q.z) < 1e-6f) {
        return eyeFov;
    }
    float const tL = std::tan(eyeFov.angleLeft);
    float const tR = std::tan(eyeFov.angleRight);
    float const tD = std::tan(eyeFov.angleDown);
    float const tU = std::tan(eyeFov.angleUp);
    float const tMX = 0.5f * (tL + tR);
    float const tMY = 0.5f * (tD + tU);
    auto project = [&](float tx, float ty, float& ax, float& ay) -> bool {
        XrVector3f const r = Rotate(q, {tx, ty, -1.0f});
        if (!(r.z < -1e-4f)) return false;
        ax = std::atan(r.x / (-r.z));
        ay = std::atan(r.y / (-r.z));
        return std::isfinite(ax) && std::isfinite(ay);
    };
    // Inscribed bounds across each edge (corners + midpoint) so every projected pixel stays inside the eye's texture.
    float const leftPts[3][2] = {{tL, tD}, {tL, tMY}, {tL, tU}};
    float const rightPts[3][2] = {{tR, tD}, {tR, tMY}, {tR, tU}};
    float const downPts[3][2] = {{tL, tD}, {tMX, tD}, {tR, tD}};
    float const upPts[3][2] = {{tL, tU}, {tMX, tU}, {tR, tU}};
    float outL = -1.5f, outR = 1.5f, outD = -1.5f, outU = 1.5f;
    bool okL = false, okR = false, okD = false, okU = false;
    for (int i = 0; i < 3; ++i) {
        float ax = 0.0f, ay = 0.0f;
        if (project(leftPts[i][0], leftPts[i][1], ax, ay)) {
            outL = okL ? std::max(outL, ax) : ax;
            okL = true;
        }
        if (project(rightPts[i][0], rightPts[i][1], ax, ay)) {
            outR = okR ? std::min(outR, ax) : ax;
            okR = true;
        }
        if (project(downPts[i][0], downPts[i][1], ax, ay)) {
            outD = okD ? std::max(outD, ay) : ay;
            okD = true;
        }
        if (project(upPts[i][0], upPts[i][1], ax, ay)) {
            outU = okU ? std::min(outU, ay) : ay;
            okU = true;
        }
    }
    if (!okL || !okR || !okD || !okU || !(outL < outR - 0.05f) || !(outD < outU - 0.05f)) {
        return eyeFov;
    }
    return {outL, outR, outU, outD};
}

float VerticalStretch(float ndcY, float verticalCurve) {
    float const k = verticalCurve > 0.0f && std::isfinite(verticalCurve) ? verticalCurve : 0.0f;
    return ndcY * (1.0f + k * ndcY * ndcY);
}

float VerticalUnstretch(float stretched, float verticalCurve) {
    float const k = verticalCurve > 0.0f && std::isfinite(verticalCurve) ? verticalCurve : 0.0f;
    if (!(k > 1e-5f) || !std::isfinite(stretched)) {
        return stretched;
    }
    float const absV = std::abs(stretched);
    float y = (absV * k > 1.0f) ? std::copysign(std::cbrt(absV / k), stretched)
                                : stretched / (1.0f + k * stretched * stretched);
    for (int i = 0; i < 4; ++i) {
        float const f = y * (1.0f + k * y * y) - stretched;
        float const df = 1.0f + 3.0f * k * y * y;
        y -= f / df;
    }
    return y;
}

EyePlan PlanEyeView(XrFovf const& left, XrFovf const& right, int width, int height, ViewFraming framing, Stabilize stab) {
    EyePlan plan{};
    bool const leftOk = ValidFov(left);
    bool const rightOk = ValidFov(right);
    if (!leftOk && !rightOk) {
        return plan;
    }
    XrFovf const l = leftOk ? left : right;
    XrFovf const r = rightOk ? right : left;
    float const envL = std::min(l.angleLeft, r.angleLeft);
    float const envR = std::max(l.angleRight, r.angleRight);
    float envD = std::max(l.angleDown, r.angleDown);
    float envU = std::min(l.angleUp, r.angleUp);
    if (envD >= envU - 0.1f) {
        envD = r.angleDown;
        envU = r.angleUp;
    }
    plan.envTanL = std::tan(envL);
    plan.envTanR = std::tan(envR);
    plan.envTanD = std::tan(envD);
    plan.envTanU = std::tan(envU);

    float const aspect = (width > 0 && height > 0) ? static_cast<float>(width) / static_cast<float>(height) : (16.0f / 9.0f);
    float marginH = (stab == kStabStrong ? 5.5f : stab == kStabGentle ? 2.5f : 0.0f) * kDegToRad;
    float marginV = (stab == kStabStrong ? 6.5f : stab == kStabGentle ? 3.5f : 0.0f) * kDegToRad;
    float const symHalfH = std::min(-envL, envR);
    float const halfV = 0.5f * (envU - envD);
    if (!(symHalfH > 0.1f) || !(halfV > 0.1f)) {
        return plan;
    }
    marginH = std::min(marginH, 0.25f * symHalfH);
    marginV = std::min(marginV, 0.25f * halfV);

    float const availHalfH = std::max(symHalfH - marginH, 10.0f * kDegToRad);
    float halfH = availHalfH;
    if (framing == kViewFull) {
        halfH = std::min(availHalfH, 58.0f * kDegToRad);
    } else if (framing == kViewWide) {
        halfH = std::min(availHalfH, 56.0f * kDegToRad);
    } else {
        halfH = std::min(availHalfH, 45.0f * kDegToRad);
    }
    float tanHalfX = std::tan(halfH);

    float const usableUpAngle = std::max(5.0f * kDegToRad, envU - marginV);
    float const usableDownAngle = -std::max(5.0f * kDegToRad, -envD - marginV);
    float const usableU = std::tan(usableUpAngle);
    float const usableD = std::tan(usableDownAngle);
    float const availHalfY = 0.5f * (usableU - usableD);
    if (!(availHalfY > 0.05f)) {
        return plan;
    }

    float const rectTanHalfY = tanHalfX / aspect;
    float tanHalfY = rectTanHalfY;
    if (tanHalfY > availHalfY) {
        tanHalfY = availHalfY;
        tanHalfX = tanHalfY * aspect;
    }

    constexpr float kMaxCurve = 0.40f;
    float curve = 0.0f;
    if (framing == kViewFull) {
        float const need = availHalfY / tanHalfY - 1.0f;
        curve = std::clamp(need, 0.0f, kMaxCurve);
    }
    float const edgeHalfY = tanHalfY * (1.0f + curve);
    float const idealCenter = 0.5f * (usableU + usableD);
    float const loCenter = usableD + edgeHalfY;
    float const hiCenter = usableU - edgeHalfY;
    float const yCenter = loCenter <= hiCenter ? std::clamp(idealCenter, loCenter, hiCenter) : 0.5f * (loCenter + hiCenter);

    plan.valid = true;
    plan.tanHalfX = tanHalfX;
    plan.tanHalfY = tanHalfY;
    plan.yCenter = yCenter;
    plan.verticalCurve = curve;
    plan.hFovDeg = 2.0f * std::atan(tanHalfX) / kDegToRad;
    plan.vFovDeg = (std::atan(yCenter + edgeHalfY) - std::atan(yCenter - edgeHalfY)) / kDegToRad;
    return plan;
}

void Reset(EyeStabilizer& stabilizer) {
    stabilizer.follow = Follow{};
}

XrQuaternionf LevelHorizon(XrQuaternionf const& orientation, float maxRollDeg) {
    XrQuaternionf const q = Normalize(orientation);
    if (!(maxRollDeg > 0.0f) || !std::isfinite(maxRollDeg)) {
        return q;
    }
    XrVector3f const fwd = Rotate(q, {0.0f, 0.0f, -1.0f});
    XrVector3f const right = Rotate(q, {1.0f, 0.0f, 0.0f});
    XrVector3f const up = Rotate(q, {0.0f, 1.0f, 0.0f});
    // Project world up (0, 1, 0) perpendicular to the view forward direction.
    XrVector3f const projUp{-fwd.y * fwd.x, 1.0f - fwd.y * fwd.y, -fwd.y * fwd.z};
    float const len = Length(projUp);
    if (!(len > 0.15f)) {
        return q;  // looking nearly straight up or down: keep raw orientation to avoid zenith spin
    }
    XrVector3f const idealUp{projUp.x / len, projUp.y / len, projUp.z / len};
    float const alpha = std::atan2(-Dot3(idealUp, right), Dot3(idealUp, up));
    float const fade = std::clamp((len - 0.15f) / 0.30f, 0.0f, 1.0f);
    float const maxRollRad = maxRollDeg * kDegToRad;
    float const clamped = std::clamp(alpha * fade, -maxRollRad, maxRollRad);
    return Normalize(Multiply(q, Exp({0.0f, 0.0f, clamped})));
}

StabilizedView StepEyeStabilizer(EyeStabilizer& stabilizer, XrQuaternionf const& headOrientation,
    float dtS, Stabilize stab, EyePlan const& plan) {
    XrQuaternionf const headQ = Normalize(headOrientation);
    StabilizedView out{};
    out.orientation = headQ;
    out.delta = {0.0f, 0.0f, 0.0f, 1.0f};
    out.clampedFraction = 1.0f;
    if (stab == kStabOff || !plan.valid) {
        Snap(stabilizer.follow, {headQ, {0.0f, 0.0f, 0.0f}});
        return out;
    }
    float const maxRollDeg = stab == kStabStrong ? 15.0f : 12.0f;
    float const smoothS = stab == kStabStrong ? 0.16f : 0.08f;
    XrQuaternionf const target = LevelHorizon(headQ, maxRollDeg);
    if (!stabilizer.follow.valid || AngleBetween(stabilizer.follow.pose.orientation, target) > 1.0f) {
        Snap(stabilizer.follow, {target, {0.0f, 0.0f, 0.0f}});
    } else {
        Step(stabilizer.follow, {target, {0.0f, 0.0f, 0.0f}}, dtS, smoothS);
    }
    XrQuaternionf const rawDelta = Normalize(Multiply(Conjugate(headQ), stabilizer.follow.pose.orientation));
    if (FitsEnvelope(rawDelta, plan)) {
        out.orientation = stabilizer.follow.pose.orientation;
        out.delta = rawDelta;
        return out;
    }
    XrQuaternionf const identity{0.0f, 0.0f, 0.0f, 1.0f};
    if (!FitsEnvelope(identity, plan)) {
        Snap(stabilizer.follow, {headQ, {0.0f, 0.0f, 0.0f}});
        out.clampedFraction = 0.0f;
        return out;
    }
    XrVector3f const rotVec = Log(rawDelta);
    float lo = 0.0f;
    float hi = 1.0f;
    for (int i = 0; i < 10; ++i) {
        float const mid = 0.5f * (lo + hi);
        XrQuaternionf const cand = Exp({rotVec.x * mid, rotVec.y * mid, rotVec.z * mid});
        if (FitsEnvelope(cand, plan)) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    XrQuaternionf const clampedDelta = Exp({rotVec.x * lo, rotVec.y * lo, rotVec.z * lo});
    XrQuaternionf const clampedOri = Normalize(Multiply(headQ, clampedDelta));
    stabilizer.follow.pose.orientation = clampedOri;
    out.orientation = clampedOri;
    out.delta = clampedDelta;
    out.clampedFraction = lo;
    return out;
}

void Publish(Frame const& frame) {
    std::lock_guard lock(gMutex);
    Frame f = frame;
    f.size = sizeof(Frame);
    f.sequence = ++gSequence;
    f.timeMs = GetTickCount64();
    gHistory[f.sequence % kHistory] = f;
}

Frame Latest(std::uint64_t maxAgeMs) {
    Frame copy;
    {
        std::lock_guard lock(gMutex);
        if (gSequence == 0) {
            return Frame{};
        }
        copy = gHistory[gSequence % kHistory];
    }
    if (copy.size != sizeof(Frame) || GetTickCount64() - copy.timeMs > maxAgeMs) {
        copy.state = kOff;
    }
    return copy;
}

bool NoQueryWaitNow() {
    Frame const latest = Latest(250);
    return latest.state == kCapturing && (latest.flags & kFlagNoQueryWait) != 0;
}

std::optional<Frame> BySequence(std::uint64_t sequence) {
    std::lock_guard lock(gMutex);
    if (sequence == 0 || sequence > gSequence || gSequence - sequence >= kHistory) {
        return std::nullopt;
    }
    Frame const& f = gHistory[sequence % kHistory];
    if (f.sequence != sequence) {
        return std::nullopt;
    }
    return f;
}

std::uint64_t LatestSequence() {
    std::lock_guard lock(gMutex);
    return gSequence;
}

void Reset() {
    std::lock_guard lock(gMutex);
    for (Frame& f : gHistory) {
        f = Frame{};
    }
    for (ArmEntry& a : gArms) {  // the sequence keeps counting: an old arm can't match a later publish by accident
        a = ArmEntry{};
    }
    ++gResets;
}

std::uint64_t Resets() {
    std::lock_guard lock(gMutex);
    return gResets;
}

void NoteDrawArm(std::uint64_t arm) {
    if (arm == 0) {
        return;
    }
    std::lock_guard lock(gMutex);
    int const last = (gArmNext + kArms - 1) % kArms;
    if (gArms[last].arm == arm) {  // several views of one Draw latch the same arm: the newest note replaces the last
        gArmNext = last;
    }
    gArms[gArmNext] = {arm, gSequence};
    gArmNext = (gArmNext + 1) % kArms;
}

std::optional<std::uint64_t> SequenceForArm(std::uint64_t arm) {
    if (arm == 0) {
        return std::nullopt;
    }
    std::lock_guard lock(gMutex);
    for (ArmEntry const& a : gArms) {
        if (a.arm == arm && a.sequence != 0) {
            return a.sequence;
        }
    }
    return std::nullopt;
}

} // namespace mevr::vr::spectator
