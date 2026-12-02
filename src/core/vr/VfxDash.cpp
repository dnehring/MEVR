// SPDX-License-Identifier: MIT
#include "core/vr/VfxDash.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace mevr::vr::vfx {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr XrVector3f kUp{0.0f, 1.0f, 0.0f};

XrVector3f Add(XrVector3f a, XrVector3f b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
XrVector3f Sub(XrVector3f a, XrVector3f b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
XrVector3f Mul(XrVector3f a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(XrVector3f a, XrVector3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(XrVector3f a) { return std::sqrt(Dot(a, a)); }
XrVector3f Lerp(XrVector3f a, XrVector3f b, float t) { return Add(a, Mul(Sub(b, a), t)); }

float Clamp01(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }
// Resonance's ss(a, b, x): a smoothstep from a to b.
float Ss(float a, float b, float x) {
    float const u = b > a ? Clamp01((x - a) / (b - a)) : (x >= b ? 1.0f : 0.0f);
    return u * u * (3.0f - 2.0f * u);
}

// A particle's random draws: the same every frame (stateless), different per particle and per draw.
float Hash(std::uint32_t particle, std::uint32_t draw) {
    std::uint32_t x = particle * 747796405u + draw * 2891336453u + 0x9E3779B9u;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return static_cast<float>(x >> 8) * (1.0f / 16777216.0f);
}

// A point on the player's body: one of the four arm segments or the chest, or (no body) a column under the eyes. `particle`
// picks the same place every frame; it moves with the arms.
XrVector3f BodyPoint(Input const& in, std::uint32_t particle, std::uint32_t salt, bool hands = false) {
    float const h0 = Hash(particle, salt), h1 = Hash(particle, salt + 1);
    XrVector3f const jitter{Hash(particle, salt + 2) - 0.5f, Hash(particle, salt + 3) - 0.5f, Hash(particle, salt + 4) - 0.5f};
    if (!in.body.valid) {
        XrVector3f const top = Sub(in.eyes, Mul(kUp, 0.25f));
        XrVector3f const bottom = Sub(in.eyes, Mul(kUp, 1.25f));
        return Add(Lerp(top, bottom, h1), Mul(jitter, 0.30f));
    }
    Body const& b = in.body;
    XrVector3f const chestTop = Sub(b.head, Mul(kUp, 0.22f));
    XrVector3f const chestBottom = Sub(b.head, Mul(kUp, 0.70f));
    struct Segment {
        XrVector3f from, to;
        float radius;
    };
    Segment const segments[] = {
        {b.leftShoulder, b.leftElbow, 0.05f}, {b.leftElbow, b.leftWrist, 0.04f},
        {b.rightShoulder, b.rightElbow, 0.05f}, {b.rightElbow, b.rightWrist, 0.04f},
        {chestTop, chestBottom, 0.14f},
    };
    // The arms carry most of it (they are what the player sees), the chest the rest; `hands`: the forearms, toward the wrists.
    int const index = hands ? (h0 < 0.5f ? 1 : 3) : h0 < 0.8f ? static_cast<int>(h0 / 0.2f) : 4;
    Segment const& s = segments[index];
    float const along = hands ? std::sqrt(h1) : h1;
    return Add(Lerp(s.from, s.to, along), Mul(jitter, 2.0f * s.radius));
}

// The arms' crackle: how lit the body is (Resonance's Energy, with the departing body dissolving 0.30-0.48 and the arriving one
// lit from the teleport until it fades 1.00-1.75).
float BodyEnergy(float r) {
    if (r < kTeleport) {
        return Ss(-0.05f, 0.28f, r) * (1.0f - Ss(0.30f, 0.48f, r));
    }
    return Ss(kTeleport, kTeleport + 0.06f, r) * (1.0f - Ss(1.00f, 1.75f, r));
}

Colour Scaled(Colour c, float k, float alpha) { return {c.r * k, c.g * k, c.b * k, alpha}; }

// A particle that leaves the body along the dash: where it starts, when it peels, holds and arrives, and its spiral about the
// dash's line. Its place is a function of time whether it is visible or not (a trail samples it back in time).
struct Path {
    XrVector3f p0{}, target{};
    float peel = 0.0f, start = 0.0f, arrive = 0.0f;
    float theta0 = 0.0f, spin = 0.0f, amp = 0.0f, wobble = 0.0f;
    std::uint32_t id = 0;
};

XrVector3f Side(DashFrame const& dash, float theta) { return Add(Mul(dash.side, std::cos(theta)), Mul(kUp, std::sin(theta))); }

// `reach`: the fraction of the dash it travels (the smoke is dragged only part of the way); `slow`: its travel time's scale.
Path DepartPath(Input const& in, DashFrame const& dash, std::uint32_t i, float r, float reach = 1.0f, float slow = 1.0f) {
    Path p;
    p.id = i;
    // The body's point relative to where the player stands now (A until the teleport, B after it), put at A where the stream
    // leaves and at B where it lands: a particle still flying after the teleport keeps its path in the world.
    XrVector3f const point = BodyPoint(in, i, 11);
    XrVector3f const rel = Sub(point, r < kTeleport ? in.a : in.b);
    p.p0 = Add(in.a, rel);
    p.target = Lerp(p.p0, Add(in.b, rel), reach);
    // Trailing side first: the part of the body furthest back along the dash (the shoulders and chest, in first person the arms
    // reach ahead) peels earliest.
    float const along = Dot(Sub(point, in.eyes), dash.forward);
    float const k = Clamp01((along + 0.15f) / 0.70f);
    p.peel = 0.30f + 0.13f * k + 0.05f * Hash(i, 21);
    p.start = p.peel + 0.05f;
    p.arrive = p.start + (0.16f + 0.10f * Hash(i, 22)) * slow;
    // A spiral about the dash's line (1 to 2.5 turns, either way), wider for a longer dash.
    p.theta0 = 2.0f * kPi * Hash(i, 23);
    p.spin = (Hash(i, 26) < 0.5f ? -1.0f : 1.0f) * 2.0f * kPi * (1.0f + 1.5f * Hash(i, 27));
    p.amp = (0.15f + 0.35f * Hash(i, 24)) * std::min(1.0f, dash.length / 5.0f);
    p.wobble = 0.02f + 0.04f * Hash(i, 28);
    return p;
}

float PathU(Path const& p, float r) { return Clamp01((r - p.start) / std::max(1e-4f, p.arrive - p.start)); }

XrVector3f PathAt(Path const& p, DashFrame const& dash, float r) {
    float const u = PathU(p, r);
    float const e = u * u * (3.0f - 2.0f * u);
    float const envelope = std::sin(kPi * u);
    XrVector3f pos = Add(Lerp(p.p0, p.target, e), Mul(Side(dash, p.theta0 + p.spin * u), p.amp * envelope));
    // Turbulence: small, fast, its own per particle.
    float const h = Hash(p.id, 29) * 2.0f * kPi;
    XrVector3f const turb{std::sin(r * 41.0f + h), std::sin(r * 37.0f + 2.1f * h), std::sin(r * 29.0f + 3.3f * h)};
    return Add(pos, Mul(turb, p.wobble * envelope));
}

float PathOpacity(Path const& p, float r) {
    if (r < p.peel || r > p.arrive) {
        return 0.0f;
    }
    return Ss(p.peel, p.peel + 0.03f, r) * (1.0f - Ss(0.7f, 1.0f, PathU(p, r)));
}

// An arriving particle: from behind (along the dash, back toward A) onto the body as it re-forms, 0.70-0.98 s.
struct ReformPath {
    XrVector3f from{}, to{};
    float t0 = 0.0f, t1 = 0.0f;
};

ReformPath MakeReform(Input const& in, DashFrame const& dash, std::uint32_t j) {
    ReformPath p;
    p.t0 = kTeleport + 0.10f * Hash(j, 31);
    p.t1 = p.t0 + 0.14f + 0.08f * Hash(j, 32);
    p.to = BodyPoint(in, j + 100003u, 41);
    XrVector3f const behind = Mul(dash.forward, -(0.7f + 0.9f * Hash(j, 33)));
    // They come past the head on its sides, never through the face: 0.35-0.75 m to the side of the eyes.
    float const lateral = Dot(Sub(p.to, in.eyes), dash.side);
    float const sideSign = std::fabs(lateral) > 0.05f ? (lateral > 0.0f ? 1.0f : -1.0f) : (Hash(j, 36) < 0.5f ? -1.0f : 1.0f);
    XrVector3f const spread = Add(Mul(dash.side, sideSign * (0.35f + 0.40f * Hash(j, 34)) - lateral),
                                  Mul(kUp, (Hash(j, 35) - 0.5f) * 0.5f));
    p.from = Add(Add(p.to, behind), spread);
    return p;
}

XrVector3f ReformAt(ReformPath const& p, float r) {
    float const u = Clamp01((r - p.t0) / (p.t1 - p.t0));
    float const e = u * u * (3.0f - 2.0f * u);
    return Lerp(p.from, p.to, e);
}

float ReformOpacity(ReformPath const& p, float r) {
    if (r < p.t0 || r > p.t1) {
        return 0.0f;
    }
    float const u = Clamp01((r - p.t0) / (p.t1 - p.t0));
    return Ss(0.0f, 0.15f, u) * (1.0f - Ss(0.85f, 1.0f, u));
}

// A streak's velocity by a short difference (Resonance-time seconds) and its length from the speed.
void Streak(Sprite& sprite, XrVector3f now, XrVector3f next, float dt) {
    sprite.velocity = Mul(Sub(next, now), 1.0f / dt);
    sprite.stretch = 1.0f + std::min(10.0f, Length(sprite.velocity) * 0.12f);
}

constexpr float kTrailStep = 0.010f;  // Resonance seconds between a trail's points

// ---- The body's projection (research/86 section 9.9) -------------------------------------------------------------------------
struct Capsule {
    XrVector3f a{}, b{};
    float radius = 0.0f;
};
constexpr int kParts = 15;
struct BodyShape {
    std::array<Capsule, kParts> parts{};
    std::array<float, kParts> area{};
    float total = 0.0f;
    XrVector3f centre{};
    float extent = 1.0f;   // half its length along the dash
};

XrVector3f Normalize(XrVector3f v) {
    float const l = Length(v);
    return l > 1e-6f ? Mul(v, 1.0f / l) : XrVector3f{0.0f, 1.0f, 0.0f};
}

// A charge pose standing on `feet` (the floor), facing the dash, `height` tall (the top of the head), leaning `lean` radians: the
// lead (right) fist out ahead, the left arm swept back, the legs in a stride. Proportions of a body of that height.
BodyShape ChargePose(XrVector3f feet, DashFrame const& d, float height, float lean) {
    float const H = height;
    XrVector3f const fwd = d.forward, side = d.side, up = kUp;
    auto dir = [&](float f, float u, float sd) { return Normalize(Add(Add(Mul(fwd, f), Mul(up, u)), Mul(side, sd))); };
    XrVector3f const spine = dir(std::sin(lean), std::cos(lean), 0.0f);
    XrVector3f const pelvis = Add(feet, Mul(up, 0.53f * H));
    XrVector3f const chest = Add(pelvis, Mul(spine, 0.19f * H));
    XrVector3f const neck = Add(pelvis, Mul(spine, 0.31f * H));
    XrVector3f const head = Add(Add(pelvis, Mul(spine, 0.39f * H)), Mul(fwd, 0.02f * H));
    XrVector3f const shoulderBase = Add(chest, Mul(spine, 0.06f * H));
    XrVector3f const sl = Sub(shoulderBase, Mul(side, 0.13f * H)), sr = Add(shoulderBase, Mul(side, 0.13f * H));
    XrVector3f const er = Add(sr, Mul(dir(0.75f, -0.25f, 0.05f), 0.17f * H));
    XrVector3f const wr = Add(er, Mul(dir(1.0f, 0.05f, -0.05f), 0.15f * H));
    XrVector3f const el = Add(sl, Mul(dir(-0.55f, -0.80f, -0.10f), 0.17f * H));
    XrVector3f const wl = Add(el, Mul(dir(-0.45f, -0.85f, 0.0f), 0.15f * H));
    XrVector3f const hl = Sub(pelvis, Mul(side, 0.055f * H)), hr = Add(pelvis, Mul(side, 0.055f * H));
    XrVector3f const kr = Add(hr, Mul(dir(0.55f, -0.83f, 0.0f), 0.245f * H));
    XrVector3f const ar = Add(kr, Mul(dir(-0.25f, -0.97f, 0.0f), 0.245f * H));
    XrVector3f const kl = Add(hl, Mul(dir(-0.30f, -0.95f, 0.0f), 0.245f * H));
    XrVector3f const al = Add(kl, Mul(dir(-0.75f, -0.66f, 0.0f), 0.245f * H));
    BodyShape b;
    b.parts = {{{pelvis, chest, 0.085f * H}, {chest, neck, 0.095f * H}, {head, head, 0.062f * H}, {sl, el, 0.032f * H},
                {el, wl, 0.028f * H}, {sr, er, 0.032f * H}, {er, wr, 0.028f * H}, {hl, kl, 0.050f * H}, {kl, al, 0.036f * H},
                {hr, kr, 0.050f * H}, {kr, ar, 0.036f * H}, {sl, sr, 0.045f * H}, {hl, hr, 0.060f * H},
                {Add(wl, Mul(dir(-0.45f, -0.85f, 0.0f), 0.035f * H)), Add(wl, Mul(dir(-0.45f, -0.85f, 0.0f), 0.035f * H)), 0.034f * H},
                {Add(wr, Mul(dir(1.0f, 0.05f, -0.05f), 0.035f * H)), Add(wr, Mul(dir(1.0f, 0.05f, -0.05f), 0.035f * H)), 0.036f * H}}};
    // Standing: the lowest foot on the floor.
    float lowest = 1e9f;
    for (Capsule const& c : b.parts) {
        lowest = std::min({lowest, c.a.y - c.radius, c.b.y - c.radius});
    }
    XrVector3f const lift = Mul(up, feet.y - lowest);
    float front = -1e9f, back = 1e9f;
    for (int k = 0; k < kParts; ++k) {
        Capsule& c = b.parts[static_cast<std::size_t>(k)];
        c.a = Add(c.a, lift);
        c.b = Add(c.b, lift);
        float const len = Length(Sub(c.b, c.a));
        b.area[static_cast<std::size_t>(k)] = len > 1e-4f ? 2.0f * kPi * c.radius * len : 4.0f * kPi * c.radius * c.radius;
        b.total += b.area[static_cast<std::size_t>(k)];
        for (XrVector3f const& p : {c.a, c.b}) {
            front = std::max(front, Dot(p, fwd) + c.radius);
            back = std::min(back, Dot(p, fwd) - c.radius);
        }
    }
    b.centre = Add(pelvis, lift);
    b.centre = Add(b.centre, Mul(fwd, 0.5f * (front + back) - Dot(b.centre, fwd)));
    b.extent = std::max(0.1f, 0.5f * (front - back));
    return b;
}

float SegmentDistance(XrVector3f p, Capsule const& c) {
    XrVector3f const ab = Sub(c.b, c.a);
    float const l2 = Dot(ab, ab);
    float const u = l2 > 1e-8f ? Clamp01(Dot(Sub(p, c.a), ab) / l2) : 0.0f;
    return Length(Sub(p, Add(c.a, Mul(ab, u))));
}

// The body as points on its capsules' surfaces (none inside another part), brightest where the surface turns away from the eyes
// (its outline). `dissolve` 0 whole .. 1 gone eats it from its back (against the dash) to its front, each point shed at the
// front drifting back and fading.
void EmitBody(Frame& out, BodyShape const& body, Settings const& s, int count, std::uint32_t salt, float opacity, float dissolve,
    float heat, XrVector3f eyes, DashFrame const& d) {
    if (opacity <= 0.0f || dissolve >= 1.3f) {
        return;
    }
    constexpr float kShed = 0.30f;  // how much more dissolve a shed point lives through
    for (int i = 0; i < count; ++i) {
        std::uint32_t const id = salt + static_cast<std::uint32_t>(i);
        float pick = Hash(id, 1) * body.total;
        int k = 0;
        while (k < kParts - 1 && pick > body.area[static_cast<std::size_t>(k)]) {
            pick -= body.area[static_cast<std::size_t>(k)];
            ++k;
        }
        Capsule const& c = body.parts[static_cast<std::size_t>(k)];
        XrVector3f const axis = Sub(c.b, c.a);
        float const len = Length(axis);
        XrVector3f normal, p;
        if (len < 1e-4f) {
            float const z = 2.0f * Hash(id, 2) - 1.0f, phi = 2.0f * kPi * Hash(id, 3), q = std::sqrt(std::max(0.0f, 1.0f - z * z));
            normal = {q * std::cos(phi), z, q * std::sin(phi)};
            p = Add(c.a, Mul(normal, c.radius));
        } else {
            XrVector3f const t = Mul(axis, 1.0f / len);
            XrVector3f const n1 = Normalize(std::fabs(t.y) < 0.9f ? XrVector3f{t.z, 0.0f, -t.x} : XrVector3f{0.0f, -t.z, t.y});
            XrVector3f const n2 = {t.y * n1.z - t.z * n1.y, t.z * n1.x - t.x * n1.z, t.x * n1.y - t.y * n1.x};
            float const theta = 2.0f * kPi * Hash(id, 3);
            normal = Add(Mul(n1, std::cos(theta)), Mul(n2, std::sin(theta)));
            p = Add(Add(c.a, Mul(axis, Hash(id, 2))), Mul(normal, c.radius));
        }
        bool inside = false;
        for (int j = 0; j < kParts && !inside; ++j) {
            inside = j != k && SegmentDistance(p, body.parts[static_cast<std::size_t>(j)]) < 0.97f * body.parts[static_cast<std::size_t>(j)].radius;
        }
        if (inside) {
            continue;
        }
        float const e = Clamp01((Dot(Sub(p, body.centre), d.forward) / body.extent + 1.0f) * 0.5f);  // 0 its back .. 1 its front
        float const threshold = 0.85f * e + 0.15f * Hash(id, 4);
        if (dissolve > threshold + kShed) {
            continue;
        }
        float const rim = 1.0f - std::fabs(Dot(normal, Normalize(Sub(eyes, p))));
        Sprite sp;
        sp.kind = SpriteKind::Point;
        sp.size = s.projectionPointSize * (0.7f + 0.6f * Hash(id, 5));
        sp.seed = Hash(id, 6);
        if (dissolve > threshold) {
            // Shed: it drifts back off the body and fades.
            float const age = (dissolve - threshold) / kShed;
            XrVector3f const jitter{Hash(id, 7) - 0.5f, Hash(id, 8) - 0.5f, Hash(id, 9) - 0.5f};
            sp.pos = Add(Add(Add(p, Mul(d.forward, -0.6f * age)), Mul(normal, 0.18f * age)), Add(Mul(kUp, 0.08f * age), Mul(jitter, 0.12f * age)));
            sp.colour = Scaled(Heat(s, heat - 0.35f * age), 0.9f, opacity * (1.0f - age));
        } else {
            // On the body: the outline bright, the middle a faint glow, the dissolve's edge burning.
            float const edge = 1.0f - Ss(0.0f, 0.08f, threshold - dissolve);
            float const light = 0.30f + 1.7f * rim * rim + 1.4f * edge;
            sp.pos = p;
            sp.colour = Scaled(Heat(s, heat * (0.55f + 0.45f * rim) + 0.25f * edge), light, opacity);
        }
        out.sprites.push_back(sp);
    }
}

// Where Ss(a, b, x) reaches y (a <= result <= b).
float InverseSs(float a, float b, float y) {
    float lo = a, hi = b;
    for (int i = 0; i < 20; ++i) {
        float const mid = 0.5f * (lo + hi);
        (Ss(a, b, mid) < y ? lo : hi) = mid;
    }
    return 0.5f * (lo + hi);
}

void AddLight(Frame& out, XrVector3f pos, Colour c, float k, float radius) {
    if (k <= 0.0f || out.lightCount >= kMaxLights) {
        return;
    }
    out.lights[static_cast<std::size_t>(out.lightCount++)] = {pos, Scaled(c, k, 1.0f), radius};
}

void AddWave(Frame& out, Wave const& w) {
    if ((w.distort <= 0.0f && w.glow <= 0.0f) || out.waveCount >= kMaxWaves) {
        return;
    }
    out.waves[static_cast<std::size_t>(out.waveCount++)] = w;
}

}  // namespace

Palette PaletteOf(Settings const& settings) {
    return {settings.hot, settings.bright, settings.biotic, settings.deep, settings.smoke};
}

Palette TechPalette() {
    // The biotics' ramp's brightness, in the omni-tool's orange (the power wheel's tiles, the gauntlet's light).
    return {{3.4f, 2.6f, 1.6f, 1.0f}, {2.6f, 1.1f, 0.25f, 1.0f}, {1.6f, 0.42f, 0.06f, 1.0f}, {0.35f, 0.07f, 0.01f, 1.0f},
        {0.035f, 0.012f, 0.004f, 1.0f}};
}

Colour Heat(Settings const& s, float h) {
    h = Clamp01(h);
    auto mix = [](Colour a, Colour b, float t) { return Colour{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1.0f}; };
    if (h >= 0.75f) return mix(s.bright, s.hot, (h - 0.75f) / 0.25f);
    if (h >= 0.45f) return mix(s.biotic, s.bright, (h - 0.45f) / 0.30f);
    if (h >= 0.15f) return mix(s.deep, s.biotic, (h - 0.15f) / 0.30f);
    return mix(s.smoke, s.deep, h / 0.15f);
}

float ImpactTime(Timing const& timing) {
    return kTeleport + std::max(0.05f, timing.impactDelay - timing.teleportDelay);
}

float EndTime(Timing const& timing) {
    return std::max(kEnd, ImpactTime(timing) + 1.0f);
}

float EndGameSeconds(Timing const& timing) {
    return std::max(timing.startDelay + 0.01f, timing.teleportDelay) + (EndTime(timing) - kTeleport);
}

namespace move {
namespace {
float Smooth(float x) {
    x = Clamp01(x);
    return x * x * (3.0f - 2.0f * x);
}
}  // namespace

float Sweep(float clock, float teleportDelay, Timing const& timing) {
    float const span = std::max(0.01f, timing.sweepS);
    return Smooth((clock - (teleportDelay - span)) / span);
}

float Speed(float clock, float teleportDelay, Timing const& timing) {
    float const span = std::max(0.01f, timing.sweepS);
    float const x = (clock - (teleportDelay - span)) / span;
    return x <= 0.0f || x >= 1.0f ? 0.0f : 4.0f * x * (1.0f - x);  // smoothstep's slope, 1 at its peak
}

float Tunnel(float clock, float teleportDelay, Timing const& timing) {
    float const start = teleportDelay - std::max(0.01f, timing.sweepS);
    if (clock < teleportDelay) {
        return Smooth((clock - (start - timing.leadS)) / std::max(0.01f, timing.leadS));
    }
    return 1.0f - Smooth((clock - teleportDelay) / std::max(0.01f, timing.openS));
}

XrVector3f Step(Hold& hold, HoldInput const& in) {
    if (!in.active || in.serial != hold.serial) {
        hold = {};
        hold.serial = in.serial;
    }
    float const length = Length(in.move);
    if (!in.active || length < 1.0f || length > in.maxMove || in.sweep <= 0.0f) {
        hold.offset = {};
        return hold.offset;
    }
    if (!hold.anchored) {
        hold.anchored = true;
        hold.anchor = in.camera;
    }
    float const s = std::min(1.0f, in.sweep);
    XrVector3f const place = Add(hold.anchor, Mul(in.move, s));
    XrVector3f offset = Sub(place, in.camera);
    if (s >= 1.0f) {
        if (!hold.swept) {
            hold.swept = true;
            hold.sweptAtClock = in.clock;
        }
        // The game's camera at B: within half the move of the swept place (the teleport landed), or waited for long enough on the
        // dash's clock (a pause waits nothing: the view stays at B until the game moves the pawn there).
        bool const landed = Length(offset) < 0.5f * length;
        if (!hold.settling && (landed || in.clock - hold.sweptAtClock >= in.waitS)) {
            hold.settling = true;
            hold.settleFromS = in.nowS;
            hold.settleSpanS = landed ? in.settleS : in.returnS;
        }
        if (hold.settling) {
            offset = Mul(offset, 1.0f - Smooth(static_cast<float>(in.nowS - hold.settleFromS) / std::max(0.01f, hold.settleSpanS)));
        }
    }
    hold.offset = offset;
    return offset;
}
}  // namespace move

float ResonanceTime(float t, Timing const& timing) {
    float const start = std::max(0.01f, timing.startDelay);
    float const teleport = std::max(start + 0.01f, timing.teleportDelay);
    if (t < 0.0f) {
        return t;
    }
    if (t <= start) {
        return 0.30f * t / start;
    }
    if (t <= teleport) {
        return 0.30f + 0.40f * (t - start) / (teleport - start);
    }
    return kTeleport + (t - teleport);
}

Input ToInput(DashEvent const& e, float ahead, XrVector3f eyes) {
    Input in;
    in.gameSeconds = e.gameSeconds + (e.running != 0 ? std::max(0.0f, ahead) : 0.0f);
    in.timing = {e.startDelay, e.teleportDelay, e.impactDelay};
    in.a = e.a;
    in.b = e.b;
    in.target = e.target;
    in.haveTarget = e.haveTarget != 0;
    in.eyes = eyes;
    in.body.valid = e.bodyValid != 0;
    in.body.head = e.head;
    in.body.leftShoulder = e.leftShoulder;
    in.body.leftElbow = e.leftElbow;
    in.body.leftWrist = e.leftWrist;
    in.body.rightShoulder = e.rightShoulder;
    in.body.rightElbow = e.rightElbow;
    in.body.rightWrist = e.rightWrist;
    return in;
}

DashFrame MakeDashFrame(XrVector3f a, XrVector3f b) {
    DashFrame f;
    XrVector3f d = Sub(b, a);
    d.y = 0.0f;
    float const len = Length(d);
    if (len > 1e-4f) {
        f.forward = Mul(d, 1.0f / len);
    }
    f.length = len;
    // right = forward x up
    f.side = {f.forward.y * kUp.z - f.forward.z * kUp.y, f.forward.z * kUp.x - f.forward.x * kUp.z,
              f.forward.x * kUp.y - f.forward.y * kUp.x};
    return f;
}

void Evaluate(Input const& in, Settings const& s, Frame& out) {
    out.sprites.clear();
    out.trails.clear();
    out.shell = {};
    out.lightCount = 0;
    out.waveCount = 0;
    float const r = ResonanceTime(in.gameSeconds, in.timing);
    out.resonanceT = r;
    out.done = r > EndTime(in.timing);
    {
        DashFrame const d = MakeDashFrame(in.a, in.b);
        // On the side of the target the hit lands on (0.6 m toward the player from its centre: its body would hide the flash).
        XrVector3f const target = in.haveTarget ? in.target : Add(Add(in.b, Mul(d.forward, 1.6f)), Mul(kUp, 1.0f));
        out.impactAt = Sub(target, Mul(d.forward, 0.6f));
        // The player's move (section 9.11): the tunnel and the streaks on the game's clock, along the dash.
        out.travel = d.forward;
        out.tunnel = d.length > 0.01f ? move::Tunnel(in.gameSeconds, in.timing.teleportDelay) : 0.0f;
        out.streak = d.length > 0.01f ? move::Speed(in.gameSeconds, in.timing.teleportDelay) : 0.0f;
    }
    if (r < 0.0f || out.done) {
        out.tunnel = out.streak = 0.0f;
        return;
    }
    DashFrame const dash = MakeDashFrame(in.a, in.b);
    float const dt = 1.0f / 120.0f;
    float const energy = BodyEnergy(r);
    // Where the hands are (the light they hold), and the player's eye height above the floor they stand on.
    XrVector3f const hands = in.body.valid ? Lerp(in.body.leftWrist, in.body.rightWrist, 0.5f)
                                           : Add(Sub(in.eyes, Mul(kUp, 0.5f)), Mul(dash.forward, 0.3f));
    XrVector3f const standing = r < kTeleport ? in.a : in.b;
    float const eyeHeight = std::max(0.5f, in.eyes.y - standing.y);

    // The arms' crackle: motes.
    if (energy > 0.0f) {
        for (int k = 0; k < s.sparks; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            float const cycle = r * 18.0f + Hash(kk, 1);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
            float const phase = cycle - std::floor(cycle);
            if (phase > 0.45f || Hash(kk * 7919u + c, 2) > energy) {
                continue;
            }
            Sprite sp;
            sp.kind = SpriteKind::Spark;
            // After the teleport the crackle gathers on the forearms and hands, where the player looks.
            sp.pos = BodyPoint(in, kk * 7919u + c, 3, r >= kTeleport ? (k % 5) != 0 : (k % 3) != 0);
            sp.size = s.sparkSize * (0.5f + 0.9f * Hash(kk, 4));
            float const flicker = 1.0f - phase / 0.45f;
            sp.colour = Scaled(Heat(s, 0.75f + 0.25f * Hash(kk + c, 5)), 1.0f, energy * flicker);
            sp.seed = Hash(kk, 6);
            out.sprites.push_back(sp);
        }
        // The corona: wisps flickering up off the arms (short-lived, re-born at another place of the arm each cycle).
        for (int k = 0; k < s.coronaWisps; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            float const period = 0.22f + 0.18f * Hash(kk, 50);
            float const cycle = r / period + Hash(kk, 51);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
            float const age = cycle - std::floor(cycle);
            std::uint32_t const id = kk * 131u + c;
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            XrVector3f const anchor = BodyPoint(in, id, 51, (k % 3) != 0);
            XrVector3f const drift = Add(Mul(dash.side, (Hash(id, 53) - 0.5f) * 0.06f * age), Mul(kUp, 0.03f + 0.10f * age));
            sp.pos = Add(anchor, drift);
            sp.velocity = Mul(kUp, 0.4f);
            sp.stretch = 2.2f;
            sp.size = s.wispSize * 1.3f * (0.45f + 0.7f * age) * (0.7f + 0.6f * Hash(id, 54));
            sp.life = age;
            sp.seed = Hash(id, 52);
            sp.heat = 0.95f - 0.45f * age;
            sp.colour = {1.0f, 1.0f, 1.0f, energy * Ss(0.0f, 0.15f, age) * (1.0f - Ss(0.6f, 1.0f, age))};
            sp.distort = 0.25f;
            if (sp.colour.a > 0.0f) {
                out.sprites.push_back(sp);
            }
        }
        // The shimmer around the lit arms.
        for (int k = 0; k < s.hazeSprites / 3; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            Sprite sp;
            sp.kind = SpriteKind::Haze;
            sp.pos = BodyPoint(in, kk + 7000u, 61, (k % 2) != 0);
            sp.size = 0.22f + 0.10f * Hash(kk, 62);
            sp.seed = Hash(kk, 63);
            sp.life = std::fmod(r * 2.0f + sp.seed, 1.0f);
            sp.distort = 0.55f * energy;
            sp.colour = {0.0f, 0.0f, 0.0f, 1.0f};
            out.sprites.push_back(sp);
        }
        AddLight(out, hands, s.bright, s.handLight * energy, 2.5f);
    }

    // The departing stream: needles along the spiral paths (thinner while the body's projection runs).
    int const shards = s.projection ? s.shards / 2 : s.shards;
    int const trails = s.projection ? s.trails / 2 : s.trails;
    for (int i = 0; i < shards; ++i) {
        std::uint32_t const ii = static_cast<std::uint32_t>(i);
        Path const path = DepartPath(in, dash, ii, r);
        float const opacity = PathOpacity(path, r);
        if (opacity <= 0.0f) {
            continue;
        }
        XrVector3f const now = PathAt(path, dash, r);
        Sprite sp;
        sp.kind = SpriteKind::Shard;
        sp.pos = now;
        sp.size = s.shardSize * (0.7f + 0.6f * Hash(ii, 25));
        Streak(sp, now, PathAt(path, dash, r + dt), dt);
        sp.colour = Scaled(Heat(s, 0.60f + 0.40f * Hash(ii, 30)), 1.0f, opacity);
        sp.seed = Hash(ii, 31);
        out.sprites.push_back(sp);
    }
    // The comet's ribbons: more paths, each drawn as its last few hundredths of a second.
    for (int i = 0; i < trails; ++i) {
        std::uint32_t const ii = static_cast<std::uint32_t>(i) + 50000u;
        Path const path = DepartPath(in, dash, ii, r);
        float const opacity = PathOpacity(path, r);
        if (opacity <= 0.0f) {
            continue;
        }
        Trail t;
        for (int k = 0; k < kTrailPoints; ++k) {
            t.points[static_cast<std::size_t>(k)] = PathAt(path, dash, r - kTrailStep * static_cast<float>(k));
        }
        t.width = s.trailWidth * (0.6f + 0.8f * Hash(ii, 40));
        t.heat = 0.80f + 0.20f * Hash(ii, 41);
        t.opacity = opacity;
        out.trails.push_back(t);
    }
    // The smoke: dragged part of the way, slower, growing and eaten by noise as it goes.
    for (int i = 0; i < s.smokeWisps; ++i) {
        std::uint32_t const ii = static_cast<std::uint32_t>(i) + 70000u;
        Path const path = DepartPath(in, dash, ii, r, 0.15f + 0.40f * Hash(ii, 42), 1.6f);
        float const end = path.arrive + 0.10f;
        if (r < path.peel || r > end) {
            continue;
        }
        float const life = Clamp01((r - path.peel) / (end - path.peel));
        Sprite sp;
        sp.kind = SpriteKind::Wisp;
        sp.pos = PathAt(path, dash, r);
        Streak(sp, sp.pos, PathAt(path, dash, r + dt), dt);
        sp.stretch = 1.4f;
        sp.size = s.wispSize * (2.0f + 4.0f * life) * (0.7f + 0.6f * Hash(ii, 43));
        sp.life = life;
        sp.seed = Hash(ii, 44);
        sp.heat = 0.50f * (1.0f - life) + 0.08f;
        sp.colour = {1.0f, 1.0f, 1.0f, Ss(path.peel, path.peel + 0.04f, r) * (1.0f - Ss(0.6f, 1.0f, life))};
        sp.distort = 0.35f;
        out.sprites.push_back(sp);
    }
    // The shimmer riding the stream.
    for (int i = 0; i < s.hazeSprites / 2; ++i) {
        std::uint32_t const ii = static_cast<std::uint32_t>(i) + 90000u;
        Path const path = DepartPath(in, dash, ii, r);
        float const opacity = PathOpacity(path, r);
        if (opacity <= 0.0f) {
            continue;
        }
        Sprite sp;
        sp.kind = SpriteKind::Haze;
        sp.pos = PathAt(path, dash, r);
        sp.size = 0.45f + 0.25f * Hash(ii, 45);
        sp.seed = Hash(ii, 46);
        sp.life = PathU(path, r);
        sp.distort = 0.85f * opacity;
        sp.colour = {0.0f, 0.0f, 0.0f, 1.0f};
        out.sprites.push_back(sp);
    }

    // The arrival: needles and ribbons converge from behind onto the body.
    for (int j = 0; j < s.reformShards; ++j) {
        std::uint32_t const jj = static_cast<std::uint32_t>(j);
        ReformPath const path = MakeReform(in, dash, jj);
        float const opacity = ReformOpacity(path, r);
        if (opacity <= 0.0f) {
            continue;
        }
        Sprite sp;
        sp.kind = SpriteKind::Reform;
        sp.pos = ReformAt(path, r);
        sp.size = s.shardSize * (0.6f + 0.5f * Hash(jj, 36));
        Streak(sp, sp.pos, ReformAt(path, r + dt), dt);
        sp.colour = Scaled(Heat(s, 0.70f + 0.30f * Hash(jj, 37)), 1.0f, opacity);
        sp.seed = Hash(jj, 38);
        out.sprites.push_back(sp);
    }
    for (int j = 0; j < s.reformTrails; ++j) {
        std::uint32_t const jj = static_cast<std::uint32_t>(j) + 120000u;
        ReformPath const path = MakeReform(in, dash, jj);
        float const opacity = ReformOpacity(path, r);
        if (opacity <= 0.0f) {
            continue;
        }
        Trail t;
        for (int k = 0; k < kTrailPoints; ++k) {
            t.points[static_cast<std::size_t>(k)] = ReformAt(path, r - kTrailStep * static_cast<float>(k));
        }
        t.width = s.trailWidth * (0.5f + 0.6f * Hash(jj, 39));
        t.heat = 0.85f;
        t.opacity = opacity;
        out.trails.push_back(t);
    }

    // The arrowhead: from ahead of the player to the landing point (Resonance's shieldStart 0.34, shieldTravel 0.27), fading
    // after the teleport. It carries the stream's light.
    if ((s.arrowhead || !s.projection) && r >= 0.34f && r <= 0.66f) {
        float const ahead = s.shellAheadM + ShellDepth(kShells, s.shellLength);
        XrVector3f const start = Add(Add(in.a, Mul(kUp, s.shellHeightM)), Mul(dash.forward, ahead));
        float const along = Ss(0.34f, 0.61f, r) * std::max(0.0f, dash.length - ahead);
        out.shell.visible = true;
        out.shell.tip = Add(start, Mul(dash.forward, along));
        out.shell.forward = dash.forward;
        out.shell.up = kUp;
        // It leads the stream and is gone as it arrives: the arrival is the burst's, at the game's impact.
        out.shell.opacity = Ss(0.34f, 0.40f, r) * (1.0f - Ss(0.56f, 0.66f, r));
        out.shell.warp = out.shell.opacity;
        AddLight(out, Sub(out.shell.tip, Mul(dash.forward, 0.4f)), s.bright, s.streamLight * out.shell.opacity, 4.5f);
    }
    // The body's projection: a body of light in a charge pose lunges from just ahead of the player to the target (level with the
    // stream's front, as Resonance's hologram), shedding from its back as it goes, and leaves echoes along the path that fade.
    if (s.projection && r >= 0.34f) {
        float const height = std::clamp(eyeHeight + 0.12f, 1.4f, 2.1f);
        XrVector3f const start = Add(in.a, Mul(dash.forward, 0.9f));
        XrVector3f const end = Sub(in.b, Mul(dash.forward, 0.2f));
        float const p = Ss(0.36f, 0.62f, r);
        if (r <= 0.70f) {
            XrVector3f const feet = Add(Lerp(start, end, p), Mul(kUp, 0.12f * std::sin(kPi * p)));
            BodyShape const body = ChargePose(feet, dash, height, 0.55f);
            float const opacity = Ss(0.34f, 0.40f, r) * (1.0f - Ss(0.60f, 0.69f, r));
            float const dissolve = 0.10f + 0.90f * Ss(0.44f, 0.67f, r);
            EmitBody(out, body, s, s.projectionPoints, 160000u, opacity, dissolve, 0.85f, in.eyes, dash);
            if (!(s.arrowhead)) {
                AddLight(out, Add(body.centre, Mul(kUp, 0.2f)), s.bright, s.streamLight * opacity, 4.5f);
            }
        }
        for (int k = 0; k < s.echoes; ++k) {
            float const f = 0.12f + 0.76f * (static_cast<float>(k) + 0.5f) / static_cast<float>(std::max(1, s.echoes));
            float const born = InverseSs(0.36f, 0.62f, f);   // when the projection passes the echo's place
            float const age = r - born;
            if (age < 0.0f || age > 0.5f) {
                continue;
            }
            BodyShape const echo = ChargePose(Lerp(start, end, f), dash, height, 0.50f + 0.04f * static_cast<float>(k % 3));
            float const opacity = 0.75f * std::pow(1.0f - age / 0.5f, 1.2f) * Ss(0.0f, 0.03f, age);
            float const dissolve = 0.25f + 0.75f * Ss(0.0f, 0.5f, age);
            EmitBody(out, echo, s, s.echoPoints, 170000u + static_cast<std::uint32_t>(k) * 4099u, opacity, dissolve, 0.65f, in.eyes, dash);
        }
    }
    // The flash as the body breaks up.
    if (r >= 0.30f && r <= 0.42f) {
        XrVector3f const at = Add(Add(in.a, Mul(kUp, eyeHeight - 0.45f)), Mul(dash.forward, 0.5f));
        AddLight(out, at, s.hot, 1.2f * Ss(0.30f, 0.33f, r) * (1.0f - Ss(0.33f, 0.42f, r)), 3.5f);
    }

    // The impact: a partial biotic explosion at what the charge hits, at the game's ImpactDelay (when its own blast plays),
    // opening away from the player so it never engulfs the view: a flash, debris thrown outward, smoke billowing, a shock front
    // that bends the picture, a ring along the floor, the room lit.
    float const rImpact = ImpactTime(in.timing);
    if (r >= rImpact && r <= rImpact + 1.0f) {
        float const t = r - rImpact;  // seconds since the hit (after the teleport Resonance's clock is the game's)
        XrVector3f const c = out.impactAt;  // on the struck side of the target (Frame::impactAt)
        XrVector3f const away = dash.forward;
        // The flash: a blue-white core in a glow, gone in a sixth of a second. The hit is about a metre from the eyes (a charge
        // ends at melee range): a white-hot flash the size of the view would blind the player.
        float const flash = Ss(0.0f, 0.02f, t) * (1.0f - Ss(0.03f, 0.16f, t));
        if (flash > 0.0f) {
            Sprite core;
            core.kind = SpriteKind::Spark;
            core.pos = c;
            core.size = 0.30f + 0.60f * Ss(0.0f, 0.08f, t);
            core.colour = Scaled(Heat(s, 0.85f), 1.0f, flash);
            out.sprites.push_back(core);
            Sprite halo = core;
            halo.size = 0.8f + 1.2f * Ss(0.0f, 0.12f, t);
            halo.colour = Scaled(s.biotic, 0.35f, flash);
            out.sprites.push_back(halo);
        }
        // Debris: needles thrown out in a hemisphere opening away from the player, slowed by the air, falling a little.
        for (int i = 0; i < s.burstDebris; ++i) {
            std::uint32_t const ii = static_cast<std::uint32_t>(i) + 130000u;
            float const life = 0.30f + 0.40f * Hash(ii, 70);
            if (t > life) {
                continue;
            }
            float const theta = 1.35f * std::sqrt(Hash(ii, 71));   // up to about 77 degrees off the axis
            float const phi = 2.0f * kPi * Hash(ii, 72);
            XrVector3f dir = Add(Mul(away, std::cos(theta)), Mul(Side(dash, phi), std::sin(theta)));
            dir = Add(dir, Mul(kUp, 0.25f));
            dir = Mul(dir, 1.0f / std::max(1e-4f, Length(dir)));
            float const v0 = 7.0f + 10.0f * Hash(ii, 73);
            float const drag = 4.0f;
            auto at = [&](float tt) {
                float const travel = v0 * (1.0f - std::exp(-drag * tt)) / drag;
                return Sub(Add(c, Mul(dir, travel)), Mul(kUp, 2.0f * tt * tt));
            };
            Sprite sp;
            sp.kind = SpriteKind::Shard;
            sp.pos = at(t);
            sp.size = s.shardSize * (1.0f + 0.8f * Hash(ii, 74));
            Streak(sp, sp.pos, at(t + dt), dt);
            float const age = t / life;
            sp.colour = Scaled(Heat(s, 0.98f - 0.45f * age), 1.0f, Ss(0.0f, 0.02f, t) * (1.0f - Ss(0.6f, 1.0f, age)));
            sp.seed = Hash(ii, 75);
            out.sprites.push_back(sp);
        }
        // Smoke billowing out the same way, slower, growing and eaten by noise.
        for (int j = 0; j < s.burstSmoke; ++j) {
            std::uint32_t const jj = static_cast<std::uint32_t>(j) + 140000u;
            float const life = 0.65f + 0.40f * Hash(jj, 76);
            if (t > life) {
                continue;
            }
            float const theta = 1.45f * std::sqrt(Hash(jj, 77));
            float const phi = 2.0f * kPi * Hash(jj, 78);
            XrVector3f dir = Add(Mul(away, std::cos(theta)), Mul(Side(dash, phi), std::sin(theta)));
            dir = Mul(dir, 1.0f / std::max(1e-4f, Length(dir)));
            float const v0 = 2.0f + 2.5f * Hash(jj, 79);
            float const drag = 3.0f;
            float const travel = v0 * (1.0f - std::exp(-drag * t)) / drag;
            float const age = t / life;
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            sp.pos = Add(Add(c, Mul(dir, 0.3f + travel)), Mul(kUp, 0.25f * t));  // from 0.3 m past the hit: away from the eyes
            sp.velocity = Mul(dir, v0 * std::exp(-drag * t));
            sp.stretch = 1.3f;
            sp.size = (0.08f + 0.22f * age) * (0.7f + 0.6f * Hash(jj, 80));
            sp.life = age;
            sp.seed = Hash(jj, 81);
            sp.heat = 0.65f * (1.0f - age) + 0.05f;
            sp.colour = {1.0f, 1.0f, 1.0f, 0.5f * Ss(0.0f, 0.04f, t) * (1.0f - Ss(0.45f, 1.0f, age))};
            sp.distort = 0.45f;
            out.sprites.push_back(sp);
        }
        // Shimmer where it went off.
        for (int k = 0; k < 8; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k) + 95000u;
            float const a = 2.0f * kPi * Hash(kk, 64);
            float const d = 0.2f + 0.9f * Hash(kk, 65);
            Sprite sp;
            sp.kind = SpriteKind::Haze;
            sp.pos = Add(Add(c, Mul(kUp, (Hash(kk, 66) - 0.5f) * 1.0f)), Add(Mul(dash.side, std::cos(a) * d), Mul(away, std::sin(a) * d)));
            sp.size = 0.7f + 0.5f * Hash(kk, 67);
            sp.seed = Hash(kk, 68);
            sp.life = Clamp01(t / 0.8f);
            sp.distort = 0.9f * Ss(0.0f, 0.03f, t) * (1.0f - Ss(0.15f, 0.8f, t));
            sp.colour = {0.0f, 0.0f, 0.0f, 1.0f};
            out.sprites.push_back(sp);
        }
        // The shock front: the expanding sphere's outline as the player sees it (a ring facing them).
        {
            float const k = Ss(0.0f, 0.35f, t);
            Wave w;
            w.centre = c;
            w.normal = Mul(away, -1.0f);
            w.radius = 0.2f + s.burstRadiusM * std::sqrt(k);
            w.width = 0.55f;
            w.distort = 1.0f - Ss(0.05f, 0.45f, t);
            w.glow = 0.06f * (1.0f - Ss(0.0f, 0.25f, t));
            AddWave(out, w);
        }
        // Along the floor under it.
        {
            float const k = Ss(0.0f, 0.5f, t);
            Wave w;
            w.centre = {c.x, in.b.y + 0.02f, c.z};
            w.normal = kUp;
            w.radius = 0.3f + 4.5f * k;
            w.width = 0.6f;
            w.distort = 1.0f - Ss(0.1f, 0.5f, t);
            w.glow = 0.08f * (1.0f - Ss(0.0f, 0.4f, t));
            AddWave(out, w);
        }
        AddLight(out, c, s.bright, s.impactLight * Ss(0.0f, 0.02f, t) * (1.0f - Ss(0.02f, 0.45f, t)), 7.0f);
    }

    // The pressure waves.
    if (r >= 0.30f && r <= 0.62f) {  // on the floor where the player breaks away
        float const k = Ss(0.30f, 0.62f, r);
        Wave w;
        w.centre = Add(in.a, Mul(kUp, 0.02f));
        w.normal = kUp;
        w.radius = 0.3f + 3.2f * k;
        w.width = 0.45f + 0.30f * k;
        w.distort = 0.9f * (1.0f - k) * Ss(0.30f, 0.33f, r);
        w.glow = 0.0f;
        AddWave(out, w);
    }
    if (r >= 0.30f && r <= 0.46f) {  // across the path ahead, as the dash breaks through
        float const k = Ss(0.30f, 0.46f, r);
        Wave w;
        w.centre = Add(Add(in.a, Mul(kUp, eyeHeight)), Mul(dash.forward, 1.4f));
        w.normal = dash.forward;
        w.radius = 0.15f + 2.4f * k;
        w.width = 0.5f;
        w.distort = (1.0f - k) * Ss(0.30f, 0.32f, r);
        w.glow = 0.0f;
        AddWave(out, w);
    }
    if (r >= kTeleport && r <= 0.95f) {  // around the player as the body re-forms
        float const k = Ss(kTeleport, 0.95f, r);
        Wave w;
        w.centre = Add(in.b, Mul(kUp, std::max(0.4f, eyeHeight - 0.65f)));
        w.normal = kUp;
        w.radius = 0.25f + 2.0f * k;
        w.width = 0.4f;
        w.distort = 0.7f * (1.0f - k);
        w.glow = 0.04f * (1.0f - k);
        AddWave(out, w);
    }
}

namespace {
constexpr float kStep = 0.32f;  // how far back each further shell starts (vfx_shell_mesh.py's `step`)...
constexpr float kGrow = 0.28f;  // ...and how much larger it is (`grow`)
}  // namespace

float ShellDepth(int shells, float length) {
    float const last = static_cast<float>(std::max(0, shells - 1));
    return kStep * last + length * (1.0f + kGrow * last);
}

Mesh ShellMesh(int shells, float length, float radius, float flatten, float flare, int segU, int segV) {
    Mesh mesh;
    segU = std::max(1, segU);
    segV = std::max(3, segV);
    for (int k = 0; k < shells; ++k) {
        float const lengthK = length * (1.0f + kGrow * static_cast<float>(k));
        float const radiusK = radius * (1.0f + kGrow * static_cast<float>(k));
        float const offset = kStep * static_cast<float>(k);
        std::uint32_t const base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (int i = 0; i <= segU; ++i) {
            float const sParam = 1e-3f + (1.0f - 1e-3f) * static_cast<float>(i) / static_cast<float>(segU);  // no degenerate tip
            float const rr = radiusK * std::pow(sParam, flare);
            for (int j = 0; j <= segV; ++j) {
                float const th = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(segV);
                MeshVertex v;
                // vfx_shell_mesh.py's design frame (x forward, y lateral, z up) in ours (x forward, y up, z right).
                v.pos = {-offset - sParam * lengthK, flatten * rr * std::sin(th), rr * std::cos(th)};
                v.u = static_cast<float>(k) + std::min(sParam, 0.999f);
                v.v = th / (2.0f * kPi);
                mesh.vertices.push_back(v);
            }
        }
        std::uint32_t const n = static_cast<std::uint32_t>(segV + 1);
        for (int i = 0; i < segU; ++i) {
            for (int j = 0; j < segV; ++j) {
                std::uint32_t const a = base + static_cast<std::uint32_t>(i) * n + static_cast<std::uint32_t>(j);
                std::uint32_t const b = a + 1;
                std::uint32_t const c = a + n;
                std::uint32_t const d = c + 1;
                mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
            }
        }
    }
    return mesh;
}

// ---- The biotic hand ----------------------------------------------------------------------------------------------------

void EvaluateHand(HandEvent const& h, float t, Settings const& base, Frame& out) {
    if (h.visible == 0) {
        return;
    }
    // The Tech tile's hand: the same light in the omni-tool's orange (its sprites on the frame's kTechPalette, its explicit
    // colours from the same ramp).
    Settings s = base;
    if (h.tech != 0) {
        Palette const tech = TechPalette();
        s.hot = tech.hot;
        s.bright = tech.bright;
        s.biotic = tech.biotic;
        s.deep = tech.deep;
        s.smoke = tech.smoke;
    }
    std::size_t const sprite0 = out.sprites.size();
    std::size_t const trail0 = out.trails.size();
    auto cross = [](XrVector3f a, XrVector3f b) { return XrVector3f{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
    float const glow = Clamp01(h.glow);
    float const flare = Clamp01(h.flare);
    float const energy = std::max(glow, flare);
    XrVector3f const fingers = Normalize(h.fingers);
    XrVector3f const palm = Normalize(h.palm);
    // The hand: from the wrist along the fingers, a little out of the palm (where the light gathers).
    XrVector3f const centre = Add(Add(h.wrist, Mul(fingers, 0.075f)), Mul(palm, 0.025f));
    XrVector3f const side = Normalize(cross(fingers, palm));
    XrVector3f const forearm = Sub(h.wrist, h.elbow);
    float const forearmLength = std::min(Length(forearm), 0.4f);
    XrVector3f const forearmDir = forearmLength > 0.01f ? Normalize(forearm) : fingers;

    // The aura: motes born on the hand, drifting out and up, each on its own cycle.
    if (energy > 0.0f) {
        // The core: soft biotic light wrapped around the hand (a few slow wisps on the palm and the back of the hand).
        for (int k = 0; k < 7; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            float const period = 0.7f + 0.5f * Hash(kk, 251);
            float const cycle = t / period + Hash(kk, 252);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
            float const age = cycle - std::floor(cycle);
            std::uint32_t const id = kk * 389u + c;
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            sp.pos = Add(Add(centre, Mul(fingers, (Hash(id, 253) - 0.5f) * 0.07f)),
                Add(Mul(side, (Hash(id, 254) - 0.5f) * 0.05f), Mul(palm, (Hash(id, 255) - 0.5f) * 0.05f)));
            sp.velocity = Mul(kUp, 0.15f);
            sp.stretch = 1.2f;
            sp.size = s.wispSize * (0.7f + 0.5f * Hash(id, 256));
            sp.life = 0.2f + 0.6f * age;
            sp.seed = Hash(id, 257);
            sp.heat = 0.85f + 0.15f * flare;
            sp.colour = {1.0f, 1.0f, 1.0f, 0.75f * energy * Ss(0.0f, 0.25f, age) * (1.0f - Ss(0.65f, 1.0f, age))};
            sp.distort = 0.15f;
            if (sp.colour.a > 0.01f) out.sprites.push_back(sp);
        }
        for (int k = 0; k < 56; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            float const period = 0.55f + 0.45f * Hash(kk, 201);
            float const cycle = t / period + Hash(kk, 202);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
            float const age = cycle - std::floor(cycle);
            std::uint32_t const id = kk * 977u + c;
            // A point on the hand: along it, across it, a little off its surface toward the palm's side.
            XrVector3f const born = Add(Add(Add(h.wrist, Mul(fingers, 0.02f + 0.12f * Hash(id, 203))), Mul(side, (Hash(id, 204) - 0.5f) * 0.08f)),
                Mul(palm, (Hash(id, 205) - 0.3f) * 0.05f));
            XrVector3f const out1 = Normalize(Add(Sub(born, centre), Mul(kUp, 0.02f)));
            Sprite sp;
            sp.kind = SpriteKind::Spark;
            sp.pos = Add(born, Add(Mul(out1, 0.05f * age), Mul(kUp, 0.04f * age)));
            sp.velocity = Mul(Add(out1, kUp), 0.15f);
            sp.size = s.sparkSize * 0.8f * (0.6f + 0.8f * Hash(id, 206));
            float const life = Ss(0.0f, 0.15f, age) * (1.0f - Ss(0.55f, 1.0f, age));
            sp.colour = Scaled(Heat(s, 0.55f + 0.35f * Hash(id, 207) + 0.2f * flare), 1.0f, energy * life);
            sp.seed = Hash(id, 208);
            if (sp.colour.a > 0.01f) out.sprites.push_back(sp);
        }
        // The corona: soft wisps off the hand and the wrist, flickering up.
        for (int k = 0; k < 16; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            float const period = 0.35f + 0.25f * Hash(kk, 211);
            float const cycle = t / period + Hash(kk, 212);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
            float const age = cycle - std::floor(cycle);
            std::uint32_t const id = kk * 613u + c;
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            XrVector3f const anchor = Add(h.wrist, Mul(fingers, -0.03f + 0.13f * Hash(id, 213)));
            sp.pos = Add(anchor, Add(Mul(side, (Hash(id, 214) - 0.5f) * 0.05f), Mul(kUp, 0.01f + 0.06f * age)));
            sp.velocity = Mul(kUp, 0.3f);
            sp.stretch = 1.8f;
            sp.size = s.wispSize * 0.7f * (0.5f + 0.7f * age);
            sp.life = age;
            sp.seed = Hash(id, 215);
            sp.heat = 0.9f - 0.4f * age;
            sp.colour = {1.0f, 1.0f, 1.0f, 0.85f * energy * Ss(0.0f, 0.15f, age) * (1.0f - Ss(0.6f, 1.0f, age))};
            sp.distort = 0.2f;
            if (sp.colour.a > 0.01f) out.sprites.push_back(sp);
        }
        // The forearm's crackle: quick flickers along the last two thirds of it.
        for (int k = 0; k < 14; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            float const cycle = t * 14.0f + Hash(kk, 221);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
            float const phase = cycle - std::floor(cycle);
            if (phase > 0.4f || Hash(kk * 7919u + c, 222) > energy) continue;
            std::uint32_t const id = kk * 7919u + c;
            Sprite sp;
            sp.kind = SpriteKind::Spark;
            float const along = forearmLength * (0.05f + 0.6f * Hash(id, 223));
            XrVector3f const around = Normalize(Add(Mul(side, Hash(id, 224) - 0.5f), Mul(palm, Hash(id, 225) - 0.5f)));
            sp.pos = Add(Sub(h.wrist, Mul(forearmDir, along)), Mul(around, 0.035f));
            sp.size = s.sparkSize * 0.45f;
            sp.colour = Scaled(Heat(s, 0.7f + 0.3f * Hash(id, 226)), 1.0f, 0.8f * energy * (1.0f - phase / 0.4f));
            sp.seed = Hash(id, 227);
            out.sprites.push_back(sp);
        }
        // The room lit by the hand.
        if (out.lightCount < kMaxLights) {
            Light& l = out.lights[static_cast<std::size_t>(out.lightCount++)];
            l.pos = centre;
            l.colour = Scaled(s.biotic, 0.5f * glow + 1.2f * flare, 1.0f);
            l.radius = 1.4f;
        }
    }
    // The flare: a ring of motes thrown out from the hand the moment a power is ready again.
    if (flare > 0.0f) {
        float const spread = 0.04f + 0.18f * (1.0f - flare);
        for (int k = 0; k < 24; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            float const a = 2.0f * kPi * (static_cast<float>(k) + Hash(kk, 231)) / 24.0f;
            XrVector3f const dir = Normalize(Add(Add(Mul(side, std::cos(a)), Mul(fingers, std::sin(a))), Mul(palm, 0.4f)));
            Sprite sp;
            sp.kind = SpriteKind::Spark;
            sp.pos = Add(centre, Mul(dir, spread));
            sp.velocity = Mul(dir, 1.2f);
            sp.stretch = 2.5f;
            sp.size = s.sparkSize * 0.6f;
            sp.colour = Scaled(Heat(s, 0.9f), 1.0f, flare);
            sp.seed = Hash(kk, 232);
            out.sprites.push_back(sp);
        }
    }
    // The ring around the wrist: a bracelet of points, lit as far as each segment has recharged; a ready segment breathes.
    int const segments = std::clamp(static_cast<int>(h.ring), 0, kHandRingMax);
    if (segments > 0) {
        XrVector3f const axis = forearmDir;
        XrVector3f u = Normalize(cross(axis, palm));
        if (Length(u) < 0.5f) u = side;
        XrVector3f const v = Normalize(cross(axis, u));
        XrVector3f const c = Sub(h.wrist, Mul(axis, 0.025f));
        float const radius = 0.05f;
        float const gapDeg = segments > 1 ? 14.0f : 0.0f;
        float const span = (360.0f - gapDeg * static_cast<float>(segments)) / static_cast<float>(segments);
        // 64 points, more for many segments (ME1's fist layer: up to nine) so each keeps about 12 lit ones (the peer session's
        // note, 2026-11-23: at nine segments 64 left about 5 each).
        float const litDeg = 360.0f - gapDeg * static_cast<float>(segments);
        int const points = std::max(64, static_cast<int>(std::ceil(12.0f * static_cast<float>(segments) * 360.0f / std::max(litDeg, 1.0f))));
        for (int i = 0; i < points; ++i) {
            float const deg = 360.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(points);
            // Which segment (starting on the back of the wrist, palm side last), and how far along it.
            float const pitch = span + gapDeg;
            int const seg = std::min(segments - 1, static_cast<int>(deg / pitch));
            float const within = deg - static_cast<float>(seg) * pitch;
            if (within > span) continue;  // a gap between segments
            float const along = within / span;
            bool const lit = along <= Clamp01(h.fill[seg]);
            bool const ready = h.ready[seg] != 0;
            float const a = (deg + 90.0f) * kPi / 180.0f;
            Sprite sp;
            sp.kind = SpriteKind::Point;
            sp.pos = Add(c, Add(Mul(u, std::cos(a) * radius), Mul(v, std::sin(a) * radius)));
            sp.size = 0.0045f;
            float const breathe = ready ? 0.85f + 0.15f * std::sin(t * 5.0f) : 1.0f;
            sp.colour = lit ? Scaled(ready ? s.bright : s.biotic, breathe * (ready ? 1.2f : 0.8f), 0.9f)
                            : Scaled(s.deep, 1.0f, 0.35f);
            sp.seed = Hash(static_cast<std::uint32_t>(i), 241);
            out.sprites.push_back(sp);
        }
    }
    // The arm wrapped in its energy (the owner's concept art of 2026-12-01, research/88 section 16), from the Charge's own pieces:
    // its surface lit in points as the Charge's body of light was (bands of light flowing toward the hand), veins of light
    // running along it to the fingertips, arcs crackling over it, wisps rising off it, the room lit by it. The arm is a chain from
    // the elbow (0) to the fingertips (1): the forearm a tapering round, the hand flat across the palm.
    float const armE = Clamp01(h.arm);
    if (armE > 0.0f) {
        constexpr float kHandM = 0.17f;  // the wrist to the fingertips
        float const forearmM = std::max(0.08f, Length(Sub(h.wrist, h.elbow)));
        float const totalM = forearmM + kHandM;
        float const atWrist = forearmM / totalM;
        auto axisAt = [&](float sv) {
            return sv <= atWrist ? Add(h.elbow, Mul(Sub(h.wrist, h.elbow), sv / atWrist)) : Add(h.wrist, Mul(fingers, (sv - atWrist) * totalM));
        };
        auto radiusAt = [&](float sv) {
            // The armoured arm as drawn (ME2's fake-headset snapshot, 2026-12-01: the first radii, 4.4 to 2.9 cm, sat inside it).
            if (sv <= atWrist) return 0.062f + (0.047f - 0.062f) * (sv / atWrist);
            float const u = (sv - atWrist) / (1.0f - atWrist);
            return u < 0.5f ? 0.047f + 0.008f * std::sin(u * kPi) : 0.051f - 0.034f * (u - 0.5f) * 2.0f;
        };
        // A point `lift` (of the radius) off the surface at `sv` along, angle `a` round it (0 the back of the arm and hand).
        auto surface = [&](float sv, float a, float lift) {
            XrVector3f const d = sv <= atWrist ? forearmDir : fingers;
            XrVector3f back = Sub(Mul(palm, -1.0f), Mul(d, Dot(Mul(palm, -1.0f), d)));
            back = Length(back) > 1e-3f ? Normalize(back) : side;
            XrVector3f const across = Normalize(cross(d, back));
            float const r = radiusAt(sv) * (1.0f + lift);
            float const thick = sv > atWrist ? 0.6f : 1.0f;  // the hand is flat
            return Add(axisAt(sv), Add(Mul(back, std::cos(a) * r * thick), Mul(across, std::sin(a) * r)));
        };
        // The surface in points of light, bands of it flowing toward the hand.
        constexpr int kRings = 34;
        constexpr int kAround = 12;
        for (int i = 0; i < kRings; ++i) {
            for (int k = 0; k < kAround; ++k) {
                std::uint32_t const id = static_cast<std::uint32_t>(i * kAround + k);
                float const sv = (static_cast<float>(i) + Hash(id, 301)) / static_cast<float>(kRings);
                float const a = 2.0f * kPi * (static_cast<float>(k) + Hash(id, 302)) / static_cast<float>(kAround) + 0.37f * static_cast<float>(i);
                float const band = 0.5f + 0.5f * std::sin(2.0f * kPi * (sv * 3.0f - t * 0.9f) + a);
                float const flicker = 0.75f + 0.25f * std::sin(t * (9.0f + 7.0f * Hash(id, 303)) + 2.0f * kPi * Hash(id, 304));
                float const bright = armE * (0.32f + 0.68f * band * band * band) * flicker;
                Sprite sp;
                sp.kind = (id % 3u == 0u) ? SpriteKind::Spark : SpriteKind::Point;  // every third a glowing spark
                sp.pos = surface(sv, a, 0.12f);
                sp.size = 0.0042f * (0.7f + 0.6f * Hash(id, 305));
                sp.colour = Scaled(Heat(s, 0.5f + 0.4f * band), 1.0f, 0.9f * bright);
                sp.seed = Hash(id, 306);
                if (sp.colour.a > 0.02f) out.sprites.push_back(sp);
            }
        }
        // Veins of light running along it to the fingertips, two pulses on each, winding a little round it.
        constexpr int kVeins = 14;
        for (int v = 0; v < kVeins; ++v) {
            std::uint32_t const vv = static_cast<std::uint32_t>(v);
            float const a0 = 2.0f * kPi * static_cast<float>(v) / static_cast<float>(kVeins) + Hash(vv, 311);
            float const twist = (Hash(vv, 312) - 0.5f) * 3.0f;
            for (int pulse = 0; pulse < 2; ++pulse) {
                std::uint32_t const pid = vv * 7u + static_cast<std::uint32_t>(pulse);
                float const speed = 0.45f + 0.35f * Hash(pid, 313);
                float const cycle = t * speed + Hash(pid, 314);
                float const head = cycle - std::floor(cycle);
                Trail tr;
                tr.width = 0.0055f;
                tr.heat = 0.95f;
                tr.opacity = armE * Ss(0.0f, 0.1f, head) * (1.0f - Ss(0.85f, 1.0f, head));
                for (int j = 0; j < kTrailPoints; ++j) {
                    float const sv = std::max(0.0f, head - 0.04f * static_cast<float>(j));
                    float const a = a0 + twist * sv + 0.35f * std::sin(9.0f * sv + 2.0f * kPi * Hash(vv, 315) + t * 1.3f);
                    tr.points[static_cast<std::size_t>(j)] = surface(sv, a, 0.22f);
                }
                if (tr.opacity > 0.02f) out.trails.push_back(tr);
            }
        }
        // Arcs crackling over it, a new set fourteen times a second.
        for (int k = 0; k < 10; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(t * 14.0f + Hash(kk, 321)));
            std::uint32_t const id = kk * 733u + c;
            if (Hash(id, 322) > 0.55f + 0.45f * armE) continue;
            float const s0 = Hash(id, 323);
            float const s1 = Clamp01(s0 + (Hash(id, 325) - 0.5f) * 0.25f);
            float const a0 = 2.0f * kPi * Hash(id, 324);
            float const a1 = a0 + (Hash(id, 326) - 0.5f) * 2.5f;
            Trail tr;
            tr.width = 0.003f;
            tr.heat = 1.0f;
            tr.opacity = armE * (0.6f + 0.4f * Hash(id, 327));
            for (int j = 0; j < kTrailPoints; ++j) {
                float const f = static_cast<float>(j) / static_cast<float>(kTrailPoints - 1);
                float const jitter = (j == 0 || j == kTrailPoints - 1) ? 0.0f : (Hash(id * 13u + static_cast<std::uint32_t>(j), 328) - 0.5f) * 0.6f;
                tr.points[static_cast<std::size_t>(j)] = surface(s0 + (s1 - s0) * f, a0 + (a1 - a0) * f, 0.3f + jitter + 0.35f * std::sin(f * kPi));
            }
            out.trails.push_back(tr);
        }
        // Wisps rising off it.
        for (int k = 0; k < 14; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            float const period = 0.5f + 0.4f * Hash(kk, 331);
            float const cycle = t / period + Hash(kk, 332);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
            float const age = cycle - std::floor(cycle);
            std::uint32_t const id = kk * 541u + c;
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            XrVector3f const anchor = surface(Hash(id, 333), 2.0f * kPi * Hash(id, 334), 0.1f);
            sp.pos = Add(anchor, Mul(kUp, 0.01f + 0.05f * age));
            sp.velocity = Mul(kUp, 0.25f);
            sp.stretch = 1.6f;
            sp.size = s.wispSize * 0.55f * (0.6f + 0.6f * age);
            sp.life = age;
            sp.seed = Hash(id, 335);
            sp.heat = 0.85f - 0.4f * age;
            sp.colour = {1.0f, 1.0f, 1.0f, 0.6f * armE * Ss(0.0f, 0.15f, age) * (1.0f - Ss(0.6f, 1.0f, age))};
            sp.distort = 0.15f;
            if (sp.colour.a > 0.01f) out.sprites.push_back(sp);
        }
        // A sheath of soft flame hugging the arm, flowing toward the hand (its volume: the concept's glow round the whole arm).
        for (int k = 0; k < 24; ++k) {
            std::uint32_t const kk = static_cast<std::uint32_t>(k);
            float const period = 0.7f + 0.5f * Hash(kk, 341);
            float const cycle = t / period + Hash(kk, 342);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
            float const age = cycle - std::floor(cycle);
            std::uint32_t const id = kk * 829u + c;
            float const sv = Clamp01(Hash(id, 343) * 0.85f + 0.25f * age);
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            sp.pos = surface(sv, 2.0f * kPi * Hash(id, 344), 0.05f);
            sp.velocity = Sub(axisAt(Clamp01(sv + 0.05f)), axisAt(sv));
            sp.stretch = 2.2f;
            sp.size = s.wispSize * 0.85f * (0.7f + 0.5f * Hash(id, 345));
            sp.life = age;
            sp.seed = Hash(id, 346);
            sp.heat = 0.8f - 0.3f * age;
            sp.colour = {1.0f, 1.0f, 1.0f, 0.45f * armE * Ss(0.0f, 0.2f, age) * (1.0f - Ss(0.55f, 1.0f, age))};
            sp.distort = 0.1f;
            if (sp.colour.a > 0.01f) out.sprites.push_back(sp);
        }
        // The room lit by the arm.
        if (out.lightCount < kMaxLights) {
            Light& l = out.lights[static_cast<std::size_t>(out.lightCount++)];
            l.pos = axisAt(0.45f);
            l.colour = Scaled(s.biotic, 0.9f * armE, 1.0f);
            l.radius = 1.2f;
        }
    }
    // All of it is on the player's own hand and arm, half a metre from the eyes.
    for (std::size_t i = sprite0; i < out.sprites.size(); ++i) out.sprites[i].nearOk = 1;
    for (std::size_t i = trail0; i < out.trails.size(); ++i) out.trails[i].nearOk = 1;
    if (h.tech != 0) {
        out.palettes[static_cast<std::size_t>(kTechPalette)] = PaletteOf(s);
        out.palettesSet |= 1u << kTechPalette;
        for (std::size_t i = sprite0; i < out.sprites.size(); ++i) out.sprites[i].palette = static_cast<std::uint8_t>(kTechPalette);
        for (std::size_t i = trail0; i < out.trails.size(); ++i) out.trails[i].palette = static_cast<std::uint8_t>(kTechPalette);
    }
}

std::size_t AppendShell(ShellPoint const* points, std::size_t count, XrVector3f eye, Frame& out) {
    // The probe's colours (game/ArmFxProbe's debug lines): the forearm cyan, the wrist yellow, the fingers magenta, the rest white.
    static constexpr Colour kColour[4] = {{0.0f, 1.6f, 1.6f, 1.0f}, {1.6f, 1.4f, 0.0f, 1.0f}, {1.6f, 0.0f, 1.6f, 1.0f}, {1.4f, 1.4f, 1.4f, 1.0f}};
    std::size_t added = 0;
    for (std::size_t i = 0; points != nullptr && i < count; ++i) {
        ShellPoint const& p = points[i];
        if ((p.kind & kShellLine) != 0 || Dot(p.normal, Sub(eye, p.pos)) <= 0.0f) continue;  // a line's vertex; the far side
        Sprite sp;
        sp.kind = SpriteKind::Point;
        sp.pos = p.pos;
        sp.size = 0.0025f;
        std::uint8_t const part = static_cast<std::uint8_t>(p.kind & kShellPart);
        sp.colour = kColour[part < 4 ? part : 3];
        sp.nearOk = 1;
        out.sprites.push_back(sp);
        ++added;
    }
    return added;
}

namespace {

// How much of a point the eye sees: its normal toward the eye (1 face on, 0 edge on, below 0 the far side).
float Facing(ShellPoint const& p, XrVector3f eye) {
    XrVector3f const to = Sub(eye, p.pos);
    float const d = Length(to);
    return d > 1e-4f ? Dot(p.normal, to) / d : 0.0f;
}

// Stage 1 (research/106 section 10): energy along the armour's own plate lines. Each line a run of ribbons that keep their width and
// heat (Trail::even), lifted 1.5 mm off the plates, in three layers: a wide violet glow (the channel's body), a white-blue core in
// it, and electric filaments crackling along it (jittered off the line in the plate's plane, re-struck a dozen times a second);
// pulses flowing toward the hand (the heat rising as one passes, gently: a step from one ribbon to the next read as dashes, round
// one), sparks riding the lines. Finer on the hand. A segment longer than kJump is a jump between two lines (a skipped sample, an
// island's edge): the line breaks there. The far side of the arm left out by the normals (ME1 gives the effects no depth).
void AppendChannels(ShellPoint const* points, std::size_t count, XrVector3f eye, float t, float strength, Settings const& s, Frame& out) {
    constexpr float kLift = 0.0015f;    // metres off the plate
    constexpr float kCore = 0.0030f;    // the hot core's width (its halo three times it)
    constexpr float kGlow = 0.0065f;    // the violet body's width (its halo three times it: about 2 cm across)
    constexpr float kFilament = 0.0007f;
    constexpr float kJitter = 0.0035f;  // how far a filament strays off the line
    constexpr float kSpacing = 0.26f;   // metres between pulses along a line
    constexpr float kSpeed = 0.22f;     // metres a second toward the hand
    constexpr float kJump = 0.03f;      // metres: a longer segment is a break in the line
    constexpr float kSparkEvery = 0.05f;
    constexpr int kPiece = kTrailPoints - 1;  // segments a ribbon carries (its eight points on the line's own vertices)
    std::uint32_t lineIndex = 0;
    std::uint32_t const strike = static_cast<std::uint32_t>(std::max(0.0f, t * 12.0f));  // the filaments' shape, re-struck 12 times a second
    auto lifted = [&](std::size_t k) { return Add(points[k].pos, Mul(points[k].normal, kLift)); };
    // A run [start, end) of a line's vertices with no jump in it.
    auto drawRun = [&](std::size_t start, std::size_t end, std::uint32_t runIndex) {
        if (end - start < 2) return;
        std::vector<float> at(end - start, 0.0f);  // distance along the run at each vertex
        for (std::size_t k = start + 1; k < end; ++k) at[k - start] = at[k - start - 1] + Length(Sub(points[k].pos, points[k - 1].pos));
        float const length = at.back();
        if (length < 0.01f) return;
        float const seed = Hash(runIndex, 977);
        auto pulse = [&](float d) {
            float phase = (d - t * kSpeed) / kSpacing + seed * 3.0f;
            phase -= std::floor(phase);
            float const x = (phase - 0.5f) * 2.2f;  // a broad swell, not a blip
            return std::exp(-x * x);
        };
        for (std::size_t k = start; k + 1 < end; k += kPiece) {
            std::size_t const last = std::min(k + kPiece, end - 1);
            float seen = -1.0f;
            for (std::size_t v = k; v <= last; ++v) seen = std::max(seen, Facing(points[v], eye));
            if (seen < 0.02f) continue;  // the far side
            std::uint8_t const part = static_cast<std::uint8_t>(points[k].kind & kShellPart);
            float const fine = part == 1 || part == 2 ? 0.6f : 1.0f;  // the wrist's and the fingers' lines are finer
            float const d = 0.5f * (at[k - start] + at[last - start]);
            float const bump = pulse(d);
            float const fade = Ss(0.02f, 0.25f, seen);
            auto place = [&](Trail& tr, float jitter, std::uint32_t salt) {
                for (int j = 0; j < kTrailPoints; ++j) {
                    float const u = static_cast<float>(j) / static_cast<float>(kTrailPoints - 1);
                    float const pos = u * static_cast<float>(last - k);
                    std::size_t const a = k + static_cast<std::size_t>(std::floor(pos));
                    std::size_t const b = std::min(a + 1, last);
                    XrVector3f p = Lerp(lifted(a), lifted(b), pos - std::floor(pos));
                    if (jitter > 0.0f) {
                        // Off the line in the plate's plane, a new zigzag each strike (the ends stay on the line: no gaps).
                        XrVector3f const along = Sub(points[b].pos, points[a].pos);
                        XrVector3f side{points[a].normal.y * along.z - points[a].normal.z * along.y,
                                        points[a].normal.z * along.x - points[a].normal.x * along.z,
                                        points[a].normal.x * along.y - points[a].normal.y * along.x};
                        float const sl = Length(side);
                        float const edge = (j == 0 || j == kTrailPoints - 1) ? 0.0f : 1.0f;
                        if (sl > 1e-6f) {
                            float const r = Hash(salt * 7919u + static_cast<std::uint32_t>(j) + static_cast<std::uint32_t>(k) * 31u, strike) * 2.0f - 1.0f;
                            p = Add(p, Mul(side, jitter * fine * edge * r / sl));
                        }
                    }
                    tr.points[static_cast<std::size_t>(j)] = p;
                }
            };
            // The channel's violet body (low heat reads as the palette's violet), then its hot core.
            Trail glow;
            place(glow, 0.0f, 0);
            glow.width = kGlow * fine;
            glow.heat = 0.22f + 0.10f * bump;
            glow.opacity = strength * (0.55f + 0.25f * bump) * fade;
            glow.even = 1;
            glow.nearOk = 1;
            out.trails.push_back(glow);
            Trail core;
            place(core, 0.0f, 0);
            core.width = kCore * fine;
            core.heat = 0.46f + 0.30f * bump;  // blue-white, white-hot only as a pulse passes
            core.opacity = strength * (0.70f + 0.30f * bump) * fade;
            core.even = 1;
            core.nearOk = 1;
            out.trails.push_back(core);
            // Two filaments crackling along it.
            for (std::uint32_t f = 1; f <= 2; ++f) {
                Trail filament;
                place(filament, kJitter, runIndex * 13u + f);
                filament.width = kFilament;
                filament.heat = 0.80f;
                filament.opacity = strength * (0.55f + 0.35f * bump) * fade * (0.6f + 0.4f * Hash(f + runIndex, strike));
                filament.even = 1;
                filament.nearOk = 1;
                out.trails.push_back(filament);
            }
        }
        // Sparks riding the line toward the hand, flickering.
        int const sparks = std::max(1, static_cast<int>(length / kSparkEvery));
        for (int n = 0; n < sparks; ++n) {
            float const h = Hash(runIndex * 131u + static_cast<std::uint32_t>(n), 4513);
            float d = (h + t * kSpeed * (0.6f + 0.8f * Hash(static_cast<std::uint32_t>(n), runIndex)) / length) * length;
            d -= std::floor(d / length) * length;
            std::size_t k = start;
            while (k + 1 < end && at[k + 1 - start] < d) ++k;
            std::size_t const b = std::min(k + 1, end - 1);
            float const span = at[b - start] - at[k - start];
            float const f = span > 1e-6f ? (d - at[k - start]) / span : 0.0f;
            ShellPoint const& pa = points[k];
            if (Facing(pa, eye) < 0.05f) continue;
            Sprite sp;
            sp.kind = SpriteKind::Spark;
            sp.pos = Lerp(lifted(k), lifted(b), f);
            sp.velocity = Mul(Sub(points[b].pos, pa.pos), 1.0f / std::max(span, 1e-4f) * kSpeed);
            sp.size = 0.0020f;
            sp.stretch = 2.5f;
            float const flicker = 0.6f + 0.4f * std::sin(t * 23.0f + h * 40.0f);
            sp.colour = Scaled(s.hot, 0.45f * flicker * strength, 1.0f);
            sp.seed = h;
            sp.nearOk = 1;
            out.sprites.push_back(sp);
        }
    };
    std::size_t i = 0;
    while (i < count) {
        if ((points[i].kind & kShellLine) == 0) {
            ++i;
            continue;
        }
        std::size_t const start = i++;
        while (i < count && (points[i].kind & kShellLine) != 0 && (points[i].kind & kShellLineStart) == 0) ++i;
        std::size_t const end = i;
        ++lineIndex;
        // Broken at every jump.
        std::size_t run = start;
        for (std::size_t k = start + 1; k <= end; ++k) {
            if (k == end || Length(Sub(points[k].pos, points[k - 1].pos)) > kJump) {
                drawRun(run, k, lineIndex * 64u + static_cast<std::uint32_t>(run - start));
                run = k;
            }
        }
    }
}

}  // namespace

namespace {

// The way along the forearm toward the hand, from the surface's own points (their `along`: 0 the elbow, 1 the wrist). Zero if the
// shell has no such spread.
XrVector3f TowardHand(ShellPoint const* points, std::size_t count) {
    XrVector3f lo{}, hi{};
    int nlo = 0, nhi = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if ((points[i].kind & kShellLine) != 0) continue;
        if (points[i].along < 0.25f) lo = Add(lo, points[i].pos), ++nlo;
        else if (points[i].along > 0.75f && points[i].along < 1.05f) hi = Add(hi, points[i].pos), ++nhi;
    }
    if (nlo == 0 || nhi == 0) return {};
    XrVector3f const d = Sub(Mul(hi, 1.0f / static_cast<float>(nhi)), Mul(lo, 1.0f / static_cast<float>(nlo)));
    float const l = Length(d);
    return l > 1e-4f ? Mul(d, 1.0f / l) : XrVector3f{};
}

// The plates lit by the energy (research/106 section 10, the owner of 2026-12-01: "they don't have the ethereal nature of
// biotics. It looks very flat"): soft violet light painted on the surface round each plate line, fading over 3 cm, breathing
// slowly along the arm, so the armour glows rather than staying black beside a bright line.
void AppendPlateLight(ShellPoint const* points, std::size_t count, XrVector3f eye, float t, float strength, Settings const& s, Frame& out) {
    constexpr float kReach = 0.03f;
    for (std::size_t i = 0; i < count; ++i) {
        ShellPoint const& p = points[i];
        if ((p.kind & kShellLine) != 0 || p.lineDist >= kReach) continue;
        float const seen = Facing(p, eye);
        if (seen < 0.05f) continue;
        float const close = 1.0f - p.lineDist / kReach;  // (not `near`: Windows.h's macro, CLAUDE.md)
        float const breathe = 0.75f + 0.25f * std::sin(t * 1.7f - p.along * 9.0f + Hash(static_cast<std::uint32_t>(i), 71) * 2.0f);
        Sprite sp;
        sp.kind = SpriteKind::Point;
        sp.pos = Add(p.pos, Mul(p.normal, 0.001f));
        sp.size = 0.011f + 0.006f * close;
        sp.colour = Scaled(s.biotic, 0.22f * close * close * breathe * strength, Ss(0.05f, 0.3f, seen));
        sp.nearOk = 1;
        out.sprites.push_back(sp);
    }
}

// The energy coming off the veins: wisps (the Charge's noise flames) born on a plate line, flowing toward the hand and lifting off
// the plates as they burn out, a dozen centimetres a second; each anchor reborn elsewhere every cycle. Their thin parts are violet,
// their dense parts hot, and they warp what is behind them a little.
void AppendWisps(ShellPoint const* points, std::size_t count, XrVector3f eye, float t, float strength, Settings const& s, Frame& out) {
    std::vector<std::size_t> anchors;
    for (std::size_t i = 0; i < count; ++i) {
        if ((points[i].kind & kShellLine) != 0 && Facing(points[i], eye) > 0.08f) anchors.push_back(i);
    }
    if (anchors.empty()) return;
    XrVector3f const hand = TowardHand(points, count);
    // Round 4 (frozen frames): small quick wisps read as separate feathers; fewer, bigger, slower, thinner ones overlap into a flowing
    // mist.
    int const wisps = std::min(70, static_cast<int>(anchors.size() / 5) + 10);
    for (int k = 0; k < wisps; ++k) {
        std::uint32_t const kk = static_cast<std::uint32_t>(k);
        float const period = 1.0f + 0.7f * Hash(kk, 80);
        float const cycle = t / period + Hash(kk, 81);
        std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
        float const age = cycle - std::floor(cycle);
        std::uint32_t const id = kk * 131u + c;
        ShellPoint const& a = points[anchors[static_cast<std::size_t>(Hash(id, 82) * static_cast<float>(anchors.size())) % anchors.size()]];
        float const rise = 0.003f + 0.020f * age;
        float const flow = (0.03f + 0.07f * Hash(id, 83)) * age;
        XrVector3f const drift = Add(Mul(a.normal, rise), Mul(hand, flow));
        Sprite sp;
        sp.kind = SpriteKind::Wisp;
        sp.pos = Add(a.pos, drift);
        sp.velocity = Add(Mul(hand, 0.10f), Mul(a.normal, 0.04f));
        sp.stretch = 3.0f;
        sp.size = 0.016f + 0.022f * age * (0.7f + 0.6f * Hash(id, 84));
        sp.life = 0.15f + 0.85f * age;
        sp.seed = Hash(id, 85);
        sp.heat = 0.62f - 0.35f * age;
        sp.colour = {1.0f, 1.0f, 1.0f, 0.45f * strength * Ss(0.0f, 0.2f, age) * (1.0f - Ss(0.5f, 1.0f, age))};
        sp.distort = 0.22f;
        sp.nearOk = 1;
        if (sp.colour.a > 0.0f) out.sprites.push_back(sp);
    }
    // The aura: a faint violet mist floating a centimetre or two off the veins, drifting toward the hand (most of what reads as
    // ethereal rather than drawn).
    int const mist = std::min(60, static_cast<int>(anchors.size() / 6) + 8);
    for (int k = 0; k < mist; ++k) {
        std::uint32_t const kk = static_cast<std::uint32_t>(k) + 5000u;
        float const period = 2.2f + 1.2f * Hash(kk, 90);
        float const cycle = t / period + Hash(kk, 91);
        std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
        float const age = cycle - std::floor(cycle);
        std::uint32_t const id = kk * 131u + c;
        ShellPoint const& a = points[anchors[static_cast<std::size_t>(Hash(id, 92) * static_cast<float>(anchors.size())) % anchors.size()]];
        Sprite sp;
        sp.kind = SpriteKind::Point;
        sp.pos = Add(Add(a.pos, Mul(a.normal, 0.008f + 0.012f * age)), Mul(hand, 0.04f * age));
        sp.size = 0.030f + 0.020f * Hash(id, 93);
        sp.colour = Scaled(s.biotic, 0.10f * strength * std::sin(age * 3.14159f), 1.0f);
        sp.nearOk = 1;
        out.sprites.push_back(sp);
    }
    // The shimmer over the forearm: the picture behind the energy wobbles (ME's biotics warp what is behind them).
    for (int k = 0; k < 6; ++k) {
        std::uint32_t const kk = static_cast<std::uint32_t>(k);
        ShellPoint const& a = points[anchors[(anchors.size() * kk) / 6]];
        Sprite sp;
        sp.kind = SpriteKind::Haze;
        sp.pos = Add(a.pos, Mul(a.normal, 0.01f));
        sp.size = 0.06f + 0.03f * Hash(kk, 86);
        sp.seed = Hash(kk, 87);
        sp.life = std::fmod(t * 0.7f + sp.seed, 1.0f);
        sp.distort = 0.30f * strength;
        sp.colour = {0.0f, 0.0f, 0.0f, 1.0f};
        sp.nearOk = 1;
        out.sprites.push_back(sp);
    }
}

}  // namespace

std::size_t AppendArmSkin(ArmShellHeader const& header, ShellPoint const* points, std::size_t count, XrVector3f eye, float timeS,
                          Settings const& settings, Frame& out) {
    if (points == nullptr || count == 0 || header.size != sizeof(ArmShellHeader) || header.mode != 1) return 0;
    std::size_t const before = out.sprites.size() + out.trails.size();
    float const strength = Clamp01(header.strength);
    if ((header.layers & kSkinChannels) != 0) {
        // Stage 1 (research/106 section 10, as the owner redirected it): the plates' light under the veins, the veins, the energy
        // coming off them.
        AppendPlateLight(points, count, eye, timeS, strength, settings, out);
        AppendChannels(points, count, eye, timeS, strength, settings, out);
        AppendWisps(points, count, eye, timeS, strength, settings, out);
    }
    return out.sprites.size() + out.trails.size() - before;
}

}  // namespace mevr::vr::vfx
