// SPDX-License-Identifier: MIT
#include "core/vr/ArmOverlay.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

namespace mevr::vr::arm_overlay {
namespace {

constexpr float kPi = 3.14159265358979f;

XrVector3f Add(XrVector3f a, XrVector3f b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
XrVector3f Sub(XrVector3f a, XrVector3f b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
XrVector3f Mul(XrVector3f a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(XrVector3f a, XrVector3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
XrVector3f Cross(XrVector3f a, XrVector3f b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(XrVector3f a) { return std::sqrt(Dot(a, a)); }
XrVector3f Normalize(XrVector3f a, XrVector3f fallback = {0.0f, 0.0f, -1.0f}) {
    float const l = Length(a);
    return l > 1e-6f ? Mul(a, 1.0f / l) : fallback;
}
// q v q*.
XrVector3f Rotate(XrQuaternionf q, XrVector3f v) {
    XrVector3f const u{q.x, q.y, q.z};
    XrVector3f const t = Mul(Cross(u, v), 2.0f);
    return Add(Add(v, Mul(t, q.w)), Cross(u, t));
}

// The arm's point `s` of the way from the elbow (0) to handM past the wrist (1).
XrVector3f ArmPoint(LookInput const& in, Settings const& settings, float s) {
    XrVector3f const end = Add(in.wrist, Mul(Normalize(in.fingers), settings.handM));
    return Add(in.elbow, Mul(Sub(end, in.elbow), s));
}

}  // namespace

float GazeDeg(LookInput const& in, Settings const& settings) {
    XrVector3f const gaze = Normalize(in.gaze);
    float best = 180.0f;
    constexpr int kSamples = 48;  // about a degree apart at half a metre
    for (int i = 0; i <= kSamples; ++i) {
        XrVector3f const to = Sub(ArmPoint(in, settings, static_cast<float>(i) / kSamples), in.eye);
        float const l = Length(to);
        if (l < 1e-4f) continue;
        float const c = std::clamp(Dot(gaze, Mul(to, 1.0f / l)), -1.0f, 1.0f);
        best = std::min(best, std::acos(c) * 180.0f / kPi);
    }
    return best;
}

float AxisDeg(LookInput const& in) {
    XrVector3f const forearm = Normalize(Sub(in.wrist, in.elbow));
    float const c = std::clamp(Dot(forearm, Normalize(in.gaze)), -1.0f, 1.0f);
    return std::acos(c) * 180.0f / kPi;
}

float StepLook(LookState& state, LookInput const& in, Settings const& settings) {
    float const dt = state.lastTime < 0.0 ? 0.0f : static_cast<float>(std::max(0.0, in.time - state.lastTime));
    state.lastTime = in.time;
    float const distance = Length(Sub(ArmPoint(in, settings, 0.5f), in.eye));
    if (!in.allowed || in.handSpeedMS > settings.fastMS || distance > settings.maxDistM || AxisDeg(in) < settings.minAxisDeg) {
        state.on = false;
    } else {
        float const deg = GazeDeg(in, settings);
        state.on = deg <= (state.on ? settings.hideDeg : settings.showDeg);
    }
    float const target = state.on ? 1.0f : 0.0f;
    float const rate = 1.0f / std::max(0.01f, state.on ? settings.fadeInS : settings.fadeOutS);
    state.alpha = state.alpha < target ? std::min(target, state.alpha + rate * dt) : std::max(target, state.alpha - rate * dt);
    return state.alpha;
}

std::array<Slot, kBadges> Slots(std::array<bool, kBadges> const& present) {
    std::array<Slot, kBadges> out{};
    // vr::biotics::Index: lift 0, push 1, pull 2, shield 3, slam 4, fist lift 5, fist push 6, fist pull 7, fist slam 8.
    float lastSide = 1.0f;  // the side the last placed badge took
    auto place = [&](std::initializer_list<int> order, float from, float to, float firstSide) {
        int n = 0;
        for (int const g : order) n += present[static_cast<std::size_t>(g)] ? 1 : 0;
        int k = 0;
        for (int const g : order) {
            if (!present[static_cast<std::size_t>(g)]) continue;
            Slot& s = out[static_cast<std::size_t>(g)];
            s.used = true;
            s.along = n == 1 ? 0.5f * (from + to) : from + (to - from) * static_cast<float>(k) / static_cast<float>(n - 1);
            s.side = (k % 2 == 0) ? firstSide : -firstSide;
            lastSide = s.side;
            ++k;
        }
    };
    place({1, 2, 0, 4, 3}, 0.22f, 0.86f, 1.0f);   // the open hand's: the forearm
    place({6, 7, 5, 8}, 1.16f, 1.70f, -lastSide);  // the fist's: the hand and just past it, starting across from the last
    return out;
}

XrVector3f Anchor(View const& arm, Slot const& slot, XrVector3f eye, float sideM, float liftM) {
    XrVector3f const forearm = Sub(arm.wrist, arm.elbow);
    float const length = std::max(0.05f, Length(forearm));
    XrVector3f const along = Normalize(forearm);
    XrVector3f const fingers = Normalize(arm.fingers, along);
    XrVector3f const axis = slot.along <= 1.0f ? Add(arm.elbow, Mul(forearm, slot.along))
                                               : Add(arm.wrist, Mul(fingers, (slot.along - 1.0f) * length));
    XrVector3f const dir = slot.along <= 1.0f ? along : fingers;
    XrVector3f const toEye = Normalize(Sub(eye, axis), {0.0f, 0.0f, 1.0f});
    XrVector3f across = Cross(dir, toEye);
    if (Length(across) < 1e-3f) across = Cross(dir, XrVector3f{0.0f, 1.0f, 0.0f});  // the arm pointing at the eye
    across = Normalize(across, {1.0f, 0.0f, 0.0f});
    return Add(Add(axis, Mul(across, slot.side * sideM)), Mul(toEye, liftM));
}

void Separate(std::vector<Point2>& centres, float w, float h, int passes) {
    for (int pass = 0; pass < passes; ++pass) {
        bool moved = false;
        for (std::size_t i = 0; i < centres.size(); ++i) {
            for (std::size_t j = i + 1; j < centres.size(); ++j) {
                Point2& p = centres[i];
                Point2& q = centres[j];
                float const ox = w - std::fabs(p.x - q.x);
                float const oy = h - std::fabs(p.y - q.y);
                if (ox <= 0.0f || oy <= 0.0f) continue;
                float const push = 0.5f * oy + 1e-4f;
                if (p.y >= q.y) {
                    p.y += push;
                    q.y -= push;
                } else {
                    p.y -= push;
                    q.y += push;
                }
                moved = true;
            }
        }
        if (!moved) break;
    }
}

std::optional<Point2> Project(XrVector3f point, XrVector3f eye, XrPosef const& plane) {
    XrVector3f const normal = Rotate(plane.orientation, {0.0f, 0.0f, 1.0f});
    XrVector3f const ray = Sub(point, eye);
    float const denominator = Dot(ray, normal);
    if (std::fabs(denominator) < 1e-6f) return std::nullopt;
    float const t = Dot(Sub(plane.position, eye), normal) / denominator;
    if (t <= 0.0f || Dot(ray, Sub(plane.position, eye)) <= 0.0f) return std::nullopt;
    XrVector3f const hit = Sub(Add(eye, Mul(ray, t)), plane.position);
    return Point2{Dot(hit, Rotate(plane.orientation, {1.0f, 0.0f, 0.0f})), Dot(hit, Rotate(plane.orientation, {0.0f, 1.0f, 0.0f}))};
}

std::string SecondsText(float seconds, float cooldown) {
    if (cooldown <= 0.001f) return "READY";
    if (seconds <= 0.05f) return "";  // the game gave no count: the arc alone
    return seconds < 59.95f ? std::format("{:.1f}s", seconds) : std::format("{:.0f}s", seconds);
}

Choice Choose(Emblems emblems, Energy energy, bool shellReady) {
    Choice c;
    if (!shellReady) {
        c.floatingBadges = emblems != Emblems::Off;
        c.gazeEnergy = energy != Energy::Off;
        return c;
    }
    c.shellEmblems = emblems == Emblems::New;
    c.floatingBadges = emblems == Emblems::Old;
    c.shellEnergy = energy == Energy::New || energy == Energy::Both;
    c.gazeEnergy = energy == Energy::Old || energy == Energy::Both;
    return c;
}

bool ParseEmblems(std::string_view text, Emblems& out) {
    if (text == "new") out = Emblems::New;
    else if (text == "old") out = Emblems::Old;
    else if (text == "off") out = Emblems::Off;
    else return false;
    return true;
}

bool ParseEnergy(std::string_view text, Energy& out) {
    if (text == "new") out = Energy::New;
    else if (text == "old") out = Energy::Old;
    else if (text == "both") out = Energy::Both;
    else if (text == "off") out = Energy::Off;
    else return false;
    return true;
}

char const* Name(Emblems emblems) {
    return emblems == Emblems::New ? "new" : emblems == Emblems::Old ? "old" : "off";
}

char const* Name(Energy energy) {
    return energy == Energy::New ? "new" : energy == Energy::Old ? "old" : energy == Energy::Both ? "both" : "off";
}

}  // namespace mevr::vr::arm_overlay
