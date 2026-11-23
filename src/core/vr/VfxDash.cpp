// SPDX-License-Identifier: MIT
#include "core/vr/VfxDash.hpp"

#include <algorithm>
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

Colour Mix(Colour a, Colour b, float t, float alpha) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, alpha};
}

// A departing shard's place at Resonance time r: on the body until it peels (trailing side first, 0.30-0.43 s), a 0.05 s hold,
// then along the dash to where the same part of the body lands, with a sideways bulge. Nullopt-like: `visible` false.
struct ShardState {
    bool visible = false;
    XrVector3f pos{};
    float opacity = 0.0f;
};

ShardState DepartShard(Input const& in, DashFrame const& dash, std::uint32_t i, float r) {
    ShardState out;
    // The body's point relative to where the player stands now (A until the teleport, B after it), put at A where the stream
    // leaves and at B where it lands: a shard still flying after the teleport keeps its path in the world.
    XrVector3f const point = BodyPoint(in, i, 11);
    XrVector3f const rel = Sub(point, r < kTeleport ? in.a : in.b);
    XrVector3f const p0 = Add(in.a, rel);
    // Trailing side first: the part of the body furthest back along the dash (the shoulders and chest, in first person the arms
    // reach ahead) peels earliest.
    float const along = Dot(Sub(point, in.eyes), dash.forward);
    float const k = Clamp01((along + 0.15f) / 0.70f);
    float const peel = 0.30f + 0.13f * k + 0.05f * Hash(i, 21);
    float const start = peel + 0.05f;
    float const arrive = start + 0.16f + 0.10f * Hash(i, 22);
    if (r < peel || r > arrive) {
        return out;
    }
    float const u = Clamp01((r - start) / (arrive - start));
    float const e = u * u * (3.0f - 2.0f * u);
    XrVector3f const target = Add(in.b, rel);
    float const theta = 2.0f * kPi * Hash(i, 23);
    float const amp = (0.15f + 0.35f * Hash(i, 24)) * std::min(1.0f, dash.length / 5.0f);
    XrVector3f const bulgeDir = Add(Mul(dash.side, std::cos(theta)), Mul(kUp, std::sin(theta)));
    out.pos = Add(Lerp(p0, target, e), Mul(bulgeDir, amp * std::sin(kPi * u)));
    out.opacity = Ss(peel, peel + 0.03f, r) * (1.0f - Ss(0.7f, 1.0f, u));
    out.visible = out.opacity > 0.0f;
    return out;
}

// An arriving shard: from behind (along the dash, back toward A) onto the body as it re-forms, 0.70-0.98 s.
ShardState ReformShard(Input const& in, DashFrame const& dash, std::uint32_t j, float r) {
    ShardState out;
    float const t0 = kTeleport + 0.10f * Hash(j, 31);
    float const t1 = t0 + 0.14f + 0.08f * Hash(j, 32);
    if (r < t0 || r > t1) {
        return out;
    }
    XrVector3f const target = BodyPoint(in, j + 100003u, 41);
    XrVector3f const behind = Mul(dash.forward, -(0.7f + 0.9f * Hash(j, 33)));
    // They come past the head on its sides, never through the face: 0.35-0.75 m to the side of the eyes.
    float const lateral = Dot(Sub(target, in.eyes), dash.side);
    float const sideSign = std::fabs(lateral) > 0.05f ? (lateral > 0.0f ? 1.0f : -1.0f) : (Hash(j, 36) < 0.5f ? -1.0f : 1.0f);
    XrVector3f const spread = Add(Mul(dash.side, sideSign * (0.35f + 0.40f * Hash(j, 34)) - lateral),
                                  Mul(kUp, (Hash(j, 35) - 0.5f) * 0.5f));
    XrVector3f const start = Add(Add(target, behind), spread);
    float const u = Clamp01((r - t0) / (t1 - t0));
    float const e = u * u * (3.0f - 2.0f * u);
    out.pos = Lerp(start, target, e);
    out.opacity = Ss(0.0f, 0.15f, u) * (1.0f - Ss(0.85f, 1.0f, u));
    out.visible = out.opacity > 0.0f;
    return out;
}

// A streak's velocity by a short difference (Resonance-time seconds) and its length from the speed.
void Streak(Sprite& sprite, XrVector3f now, XrVector3f next, float dt) {
    sprite.velocity = Mul(Sub(next, now), 1.0f / dt);
    sprite.stretch = 1.0f + std::min(6.0f, Length(sprite.velocity) * 0.08f);
}

}  // namespace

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
    out.shell = {};
    out.ring = {};
    float const r = ResonanceTime(in.gameSeconds, in.timing);
    out.resonanceT = r;
    out.done = r > kEnd;
    if (r < 0.0f || out.done) {
        return;
    }
    DashFrame const dash = MakeDashFrame(in.a, in.b);
    float const dt = 1.0f / 120.0f;

    // The arms' crackle.
    float const energy = BodyEnergy(r);
    if (energy > 0.0f) {
        for (int k = 0; k < s.sparks; ++k) {
            float const cycle = r * 18.0f + Hash(static_cast<std::uint32_t>(k), 1);
            std::uint32_t const c = static_cast<std::uint32_t>(std::floor(cycle));
            float const phase = cycle - std::floor(cycle);
            if (phase > 0.45f || Hash(static_cast<std::uint32_t>(k) * 7919u + c, 2) > energy) {
                continue;
            }
            Sprite sp;
            sp.kind = SpriteKind::Spark;
            // After the teleport the crackle gathers on the forearms and hands, where the player looks.
            sp.pos = BodyPoint(in, static_cast<std::uint32_t>(k) * 7919u + c, 3, r >= kTeleport && (k % 5) != 0);
            sp.size = s.sparkSize * (0.6f + 0.8f * Hash(static_cast<std::uint32_t>(k), 4));
            sp.colour = Mix(s.core, s.biotic, Hash(static_cast<std::uint32_t>(k) + c, 5), energy * (1.0f - phase / 0.45f));
            out.sprites.push_back(sp);
        }
    }

    // The departing stream.
    for (int i = 0; i < s.shards; ++i) {
        ShardState const now = DepartShard(in, dash, static_cast<std::uint32_t>(i), r);
        if (!now.visible) {
            continue;
        }
        ShardState const next = DepartShard(in, dash, static_cast<std::uint32_t>(i), r + dt);
        Sprite sp;
        sp.kind = SpriteKind::Shard;
        sp.pos = now.pos;
        sp.size = s.shardSize * (0.7f + 0.6f * Hash(static_cast<std::uint32_t>(i), 25));
        Streak(sp, now.pos, next.visible ? next.pos : now.pos, dt);
        sp.colour = Mix(s.biotic, s.biotic, 0.0f, now.opacity);
        out.sprites.push_back(sp);
    }

    // The arrival: shards converge from behind onto the body.
    for (int j = 0; j < s.reformShards; ++j) {
        ShardState const now = ReformShard(in, dash, static_cast<std::uint32_t>(j), r);
        if (!now.visible) {
            continue;
        }
        ShardState const next = ReformShard(in, dash, static_cast<std::uint32_t>(j), r + dt);
        Sprite sp;
        sp.kind = SpriteKind::Reform;
        sp.pos = now.pos;
        sp.size = s.shardSize * (0.6f + 0.5f * Hash(static_cast<std::uint32_t>(j), 36));
        Streak(sp, now.pos, next.visible ? next.pos : now.pos, dt);
        sp.colour = Mix(s.biotic, s.core, 0.3f, now.opacity);
        out.sprites.push_back(sp);
    }

    // The arrowhead: from ahead of the player to the landing point (Resonance's shieldStart 0.34, shieldTravel 0.27), fading
    // after the teleport.
    if (r >= 0.34f && r <= 0.80f) {
        float const ahead = s.shellAheadM + ShellDepth(kShells, s.shellLength);
        XrVector3f const start = Add(Add(in.a, Mul(kUp, s.shellHeightM)), Mul(dash.forward, ahead));
        float const along = Ss(0.34f, 0.61f, r) * std::max(0.0f, dash.length - ahead);
        out.shell.visible = true;
        out.shell.tip = Add(start, Mul(dash.forward, along));
        out.shell.forward = dash.forward;
        out.shell.up = kUp;
        out.shell.opacity = Ss(0.34f, 0.40f, r) * (1.0f - Ss(0.70f, 0.80f, r));
        out.shell.warp = out.shell.opacity;
    }

    // The landing ring: only once the arrowhead lands, gone as the body re-forms.
    if (r >= 0.46f && r <= 0.88f) {
        out.ring.visible = true;
        out.ring.centre = Add(in.b, Mul(kUp, 0.02f));
        out.ring.radius = 0.35f + 0.85f * Ss(0.46f, 0.80f, r);
        out.ring.opacity = Ss(0.46f, 0.52f, r) * (1.0f - Ss(0.74f, 0.88f, r));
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

}  // namespace mevr::vr::vfx
