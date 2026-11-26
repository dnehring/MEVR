// SPDX-License-Identifier: MIT
#include "core/vr/VfxBolt.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace mevr::vr::vfx::bolt {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr XrVector3f kUp{0.0f, 1.0f, 0.0f};

XrVector3f Add(XrVector3f a, XrVector3f b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
XrVector3f Sub(XrVector3f a, XrVector3f b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
XrVector3f Mul(XrVector3f a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(XrVector3f a, XrVector3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(XrVector3f a) { return std::sqrt(Dot(a, a)); }
XrVector3f Lerp(XrVector3f a, XrVector3f b, float t) { return Add(a, Mul(Sub(b, a), t)); }
XrVector3f Cross(XrVector3f a, XrVector3f b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
XrVector3f Normalize(XrVector3f v, XrVector3f fallback = {0.0f, 0.0f, -1.0f}) {
    float const l = Length(v);
    return l > 1e-5f ? Mul(v, 1.0f / l) : fallback;
}
float Clamp01(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }
float Ss(float a, float b, float x) {
    float const u = b > a ? Clamp01((x - a) / (b - a)) : (x >= b ? 1.0f : 0.0f);
    return u * u * (3.0f - 2.0f * u);
}
// A particle's random draws: the same every frame (stateless), different per particle and per draw.
float Hash(std::uint32_t particle, std::uint32_t draw) {
    std::uint32_t x = particle * 747796405u + draw * 2891336453u + 0x51ED270Bu;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return static_cast<float>(x >> 8) * (1.0f / 16777216.0f);
}
Colour Scaled(Colour c, float k, float alpha) { return {c.r * k, c.g * k, c.b * k, alpha}; }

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

// The axis of the flight and two directions across it.
struct Axis {
    XrVector3f along{0.0f, 0.0f, -1.0f};
    XrVector3f s1{1.0f, 0.0f, 0.0f};
    XrVector3f s2{0.0f, 1.0f, 0.0f};
};
Axis AxisOf(XrVector3f along) {
    Axis a;
    a.along = along;
    XrVector3f const ref = std::fabs(along.y) > 0.95f ? XrVector3f{1.0f, 0.0f, 0.0f} : kUp;
    a.s1 = Normalize(Cross(along, ref), {1.0f, 0.0f, 0.0f});
    a.s2 = Cross(a.s1, along);
    return a;
}
XrVector3f Around(Axis const& a, float angle, float radius) {
    return Add(Mul(a.s1, std::cos(angle) * radius), Mul(a.s2, std::sin(angle) * radius));
}

// Nothing in the face: sprites and trails from `sprite0`/`trail0` on lose their light near the eyes and are gone inside
// `faceClearM`; a sprite never looks bigger than about 25 degrees across (its size at most 0.45 of its distance).
void KeepOffFace(Frame& out, std::size_t sprite0, std::size_t trail0, XrVector3f eyes, Look const& look) {
    for (std::size_t i = sprite0; i < out.sprites.size(); ++i) {
        Sprite& sp = out.sprites[i];
        float const d = Length(Sub(sp.pos, eyes));
        float const keep = d <= look.faceClearM ? 0.0f : Ss(look.faceClearM, look.faceFadeM, d);
        sp.colour.a *= keep;
        sp.distort *= keep;
        sp.size = std::min(sp.size, 0.45f * d);
    }
    out.sprites.erase(std::remove_if(out.sprites.begin() + static_cast<std::ptrdiff_t>(sprite0), out.sprites.end(),
                          [](Sprite const& sp) { return sp.colour.a <= 0.002f && sp.distort <= 0.002f; }),
        out.sprites.end());
    for (std::size_t i = trail0; i < out.trails.size(); ++i) {
        Trail& tr = out.trails[i];
        float nearest = 1e9f;
        for (XrVector3f const& p : tr.points) nearest = std::min(nearest, Length(Sub(p, eyes)));
        tr.opacity *= nearest <= look.faceClearM ? 0.0f : Ss(look.faceClearM, look.faceFadeM, nearest);
    }
    out.trails.erase(std::remove_if(out.trails.begin() + static_cast<std::ptrdiff_t>(trail0), out.trails.end(),
                         [](Trail const& tr) { return tr.opacity <= 0.002f; }),
        out.trails.end());
}

}  // namespace

char const* Name(Kind kind) {
    switch (kind) {
    case Kind::Throw: return "throw";
    case Kind::Pull: return "pull";
    case Kind::Warp: return "warp";
    }
    return "throw";
}

XrVector3f PathAt(Event const& e, float u) {
    u = Clamp01(u);
    if (e.curved == 0) {
        return Lerp(e.palm, e.target, u);
    }
    float const v = 1.0f - u;
    return Add(Add(Mul(e.palm, v * v), Mul(e.bend, 2.0f * v * u)), Mul(e.target, u * u));
}

float PathLength(Event const& e) {
    if (e.curved == 0) {
        return Length(Sub(e.target, e.palm));
    }
    float total = 0.0f;
    XrVector3f previous = e.palm;
    for (int i = 1; i <= 16; ++i) {
        XrVector3f const p = PathAt(e, static_cast<float>(i) / 16.0f);
        total += Length(Sub(p, previous));
        previous = p;
    }
    return total;
}

namespace {
// The nearest point of the way to `p`, as its u (sampled).
float NearestU(Event const& e, XrVector3f p) {
    if (e.curved == 0) {
        XrVector3f const line = Sub(e.target, e.palm);
        float const l2 = Dot(line, line);
        return l2 > 1e-8f ? Clamp01(Dot(Sub(p, e.palm), line) / l2) : 1.0f;
    }
    float best = 1e30f, bestU = 0.0f;
    for (int i = 0; i <= 32; ++i) {
        float const u = static_cast<float>(i) / 32.0f;
        float const d = Length(Sub(PathAt(e, u), p));
        if (d < best) {
            best = d;
            bestU = u;
        }
    }
    return bestU;
}
}  // namespace

Timeline TimelineOf(Event const& e) {
    Timeline tl;
    tl.release = std::max(0.0f, e.releaseS);
    float const distance = PathLength(e);
    float const flight = std::clamp(distance / std::max(5.0f, e.speedMS), 0.03f, 3.0f);
    tl.arrive = e.impactS >= tl.release ? e.impactS : tl.release + flight;
    tl.end = tl.arrive + std::max(0.6f, (e.kind == static_cast<std::uint8_t>(Kind::Pull) ? e.holdS : 0.0f) + 0.3f);
    return tl;
}

bool KindOfPower(std::string_view name, Kind* kind, float* holdS) {
    auto is = [&](std::string_view word) {
        if (name.size() != word.size()) return false;
        for (std::size_t i = 0; i < name.size(); ++i) {
            char a = name[i], b = word[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) return false;
        }
        return true;
    };
    Kind k = Kind::Throw;
    float hold = 0.0f;
    if (is("throw")) {
        k = Kind::Throw;
    } else if (is("pull") || is("lift")) {
        k = Kind::Pull;
        hold = 2.5f;  // the target floats a few seconds (by rank); the wreath is drawn this long
    } else if (is("lash")) {
        k = Kind::Pull;
    } else if (is("warp") || is("flare") || is("singularity")) {
        k = Kind::Warp;
    } else {
        return false;
    }
    if (kind != nullptr) *kind = k;
    if (holdS != nullptr) *holdS = hold;
    return true;
}

unsigned KindsFromList(std::string_view list) {
    unsigned kinds = 0;
    bool named = false;  // a word was read (so "none" is none, not the default)
    std::size_t i = 0;
    while (i < list.size()) {
        while (i < list.size() && (list[i] == ',' || list[i] == ' ' || list[i] == '\t' || list[i] == ';')) ++i;
        std::size_t const start = i;
        while (i < list.size() && list[i] != ',' && list[i] != ' ' && list[i] != '\t' && list[i] != ';') ++i;
        std::string word(list.substr(start, i - start));
        for (char& c : word) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        if (word.empty()) continue;
        if (word == "all") {
            kinds |= 0x7u;
            named = true;
        } else if (word == "none") {
            named = true;
        } else {
            for (Kind const k : {Kind::Throw, Kind::Pull, Kind::Warp}) {
                if (word == Name(k)) {
                    kinds |= 1u << static_cast<unsigned>(k);
                    named = true;
                }
            }
        }
    }
    return named ? kinds : kDefaultBoltKinds;
}

Settings Palette(Kind kind, Settings const& base) {
    Settings s = base;
    switch (kind) {
    case Kind::Throw:
        break;  // the dash's: a blue-white core in electric blue, violet edges
    case Kind::Pull:
        s.hot = {2.3f, 2.9f, 3.4f, 1.0f};
        s.bright = {0.45f, 1.05f, 2.6f, 1.0f};
        s.biotic = {0.30f, 0.40f, 1.7f, 1.0f};
        s.deep = {0.06f, 0.08f, 0.35f, 1.0f};
        break;
    case Kind::Warp:
        s.hot = {2.6f, 1.8f, 3.4f, 1.0f};
        s.bright = {1.1f, 0.35f, 2.6f, 1.0f};
        s.biotic = {0.75f, 0.12f, 1.5f, 1.0f};
        s.deep = {0.22f, 0.02f, 0.32f, 1.0f};
        s.smoke = {0.02f, 0.005f, 0.03f, 1.0f};
        break;
    }
    return s;
}

XrVector3f HeadAt(Event const& e, Timeline const& tl, float t, bool* flying) {
    bool const inFlight = t >= tl.release && t < tl.arrive;
    if (flying != nullptr) *flying = inFlight;
    if (t < tl.release) return e.palm;
    if (t >= tl.arrive) return e.target;
    if (e.haveProjectile != 0) return e.projectile;
    float const u = Clamp01((t - tl.release) / std::max(1e-3f, tl.arrive - tl.release));
    return PathAt(e, u);
}

void Evaluate(Event const& e, float ahead, XrVector3f eyes, Settings const& base, Look const& look, Frame& out) {
    if (e.active == 0 || e.size != sizeof(Event)) {
        return;
    }
    float const t = e.gameSeconds + (e.running != 0 ? std::max(0.0f, ahead) : 0.0f);
    Timeline const tl = TimelineOf(e);
    if (t < 0.0f || t > tl.end) {
        return;
    }
    Kind const kind = e.kind <= 2 ? static_cast<Kind>(e.kind) : Kind::Throw;
    Settings const s = Palette(kind, base);
    std::size_t const sprite0 = out.sprites.size();
    std::size_t const trail0 = out.trails.size();
    XrVector3f const palmOut = Normalize(e.palmOut);
    XrVector3f const toTarget = Normalize(Sub(e.target, e.palm), palmOut);
    Axis const axis = AxisOf(toTarget);
    // A curved way (round cover): the release opens along its first part, the burst along the way it arrives.
    bool const curved = e.curved != 0;
    XrVector3f const startDir = curved ? Normalize(Sub(e.bend, e.palm), toTarget) : toTarget;
    XrVector3f const arriveDir = curved ? Normalize(Sub(e.target, e.bend), toTarget) : toTarget;
    Axis const startAxis = curved ? AxisOf(startDir) : axis;
    Axis const arriveAxis = curved ? AxisOf(arriveDir) : axis;
    XrVector3f const orbAt = Add(e.palm, Mul(palmOut, 0.035f));
    std::uint32_t const salt = e.serial * 2654435761u;

    // 1. The charge: an orb in the palm, motes drawn into it, the hand lit.
    if (t < tl.release + 0.06f) {
        float const k = tl.release > 1e-3f ? Ss(0.0f, tl.release, t) : 1.0f;
        float const fade = 1.0f - Ss(tl.release, tl.release + 0.06f, t);
        float const flicker = 0.85f + 0.15f * std::sin(t * 53.0f + 1.7f * std::sin(t * 23.0f));
        float const alpha = Ss(0.0f, 0.04f, t) * fade;
        Sprite core;
        core.kind = SpriteKind::Spark;
        core.pos = orbAt;
        core.size = look.orbMaxM * (0.35f + 0.65f * k) * flicker;
        core.colour = Scaled(Heat(s, 0.95f), 1.0f, alpha);
        out.sprites.push_back(core);
        Sprite halo = core;
        halo.size = core.size * 2.4f;
        halo.colour = Scaled(s.bright, 0.5f, 0.55f * alpha);
        out.sprites.push_back(halo);
        for (int i = 0; i < 28; ++i) {
            std::uint32_t const ii = static_cast<std::uint32_t>(i);
            float const period = 0.25f + 0.15f * Hash(ii, 1);
            float const cycle = t / period + Hash(ii, 2);
            std::uint32_t const id = ii * 977u + static_cast<std::uint32_t>(std::floor(cycle)) + salt;
            float const age = cycle - std::floor(cycle);
            float const radius = 0.06f + 0.08f * Hash(id, 3);
            float const theta = std::acos(1.0f - 2.0f * Hash(id, 4));
            float const phi = 2.0f * kPi * Hash(id, 5);
            XrVector3f const dir{std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi)};
            XrVector3f const born = Add(orbAt, Mul(dir, radius));
            Sprite m;
            m.kind = SpriteKind::Spark;
            m.pos = Lerp(born, orbAt, std::pow(age, 1.5f));
            m.velocity = Mul(Sub(orbAt, born), 1.0f / period);
            m.size = s.sparkSize * 0.6f * (0.6f + 0.8f * Hash(id, 6));
            m.colour = Scaled(Heat(s, 0.6f + 0.3f * Hash(id, 7)), 1.0f, k * alpha * Ss(0.0f, 0.2f, age) * (1.0f - Ss(0.85f, 1.0f, age)));
            m.seed = Hash(id, 8);
            if (m.colour.a > 0.01f) out.sprites.push_back(m);
        }
        AddLight(out, orbAt, s.bright, s.handLight * 0.6f * k * fade, 1.5f);
    }

    // 2. The release: the palm flares, and a short fan of streaks opens forward, beyond the hand.
    if (t >= tl.release && t <= tl.release + 0.18f) {
        float const tr = t - tl.release;
        Sprite flash;
        flash.kind = SpriteKind::Spark;
        flash.pos = orbAt;
        flash.size = look.orbMaxM * 1.3f * (1.0f - 0.5f * Ss(0.0f, 0.08f, tr));
        flash.colour = Scaled(Heat(s, 1.0f), 1.0f, 1.0f - Ss(0.02f, 0.08f, tr));
        if (flash.colour.a > 0.01f) out.sprites.push_back(flash);
        float const spread = std::tan(15.0f * kPi / 180.0f);
        for (int i = 0; i < 22; ++i) {
            std::uint32_t const id = static_cast<std::uint32_t>(i) + 1000u + salt;
            float const r = spread * std::sqrt(Hash(id, 11));
            float const a = 2.0f * kPi * Hash(id, 12);
            XrVector3f const dir = Normalize(Add(startDir, Around(startAxis, a, r)));
            XrVector3f const start = Add(e.palm, Mul(dir, look.fanStartM));
            Sprite sp;
            sp.kind = SpriteKind::Shard;
            sp.pos = Add(start, Mul(dir, look.fanLengthM * Ss(0.0f, 0.12f, tr) * (0.5f + 0.5f * Hash(id, 13))));
            sp.velocity = Mul(dir, 8.0f);
            sp.stretch = 6.0f;
            sp.size = s.shardSize * 1.2f;
            sp.colour = Scaled(Heat(s, 0.92f - 0.3f * tr / 0.18f), 1.0f, 1.0f - Ss(0.06f, 0.18f, tr));
            sp.seed = Hash(id, 14);
            if (sp.colour.a > 0.01f) out.sprites.push_back(sp);
        }
        AddLight(out, Add(e.palm, Mul(startDir, 0.4f)), s.hot, 1.0f - Ss(0.0f, 0.15f, tr), 2.5f);
    }

    // 3. The flight: the comet riding the projectile.
    bool flying = false;
    XrVector3f const head = HeadAt(e, tl, t, &flying);
    float const travelled = Length(Sub(head, e.palm));
    // Where the head is along the way (a curve: its nearest point; the projectile may stand a little off it) and back along it.
    float const headU = NearestU(e, head);
    float const pathLength = std::max(1e-3f, PathLength(e));
    XrVector3f const headOff = Sub(head, PathAt(e, headU));
    XrVector3f const back = curved ? Normalize(Sub(PathAt(e, headU - 0.03f), PathAt(e, headU + 0.01f)), Mul(toTarget, -1.0f))
                                   : Normalize(Sub(e.palm, head), Mul(toTarget, -1.0f));
    // A point `metres` back along the way from the head (attached to the head).
    auto behind = [&](float metres) {
        if (!curved) return Add(head, Mul(back, metres));
        return Add(PathAt(e, headU - metres / pathLength), headOff);
    };
    if (flying) {
        float const dEyes = Length(Sub(head, eyes));
        float const awayFromEyes = Ss(look.faceClearM, look.nearHaloM, dEyes);
        Sprite core;
        core.kind = SpriteKind::Spark;
        core.pos = head;
        core.size = look.cometCoreM;
        core.colour = Scaled(Heat(s, 1.0f), 1.3f, 1.0f);
        out.sprites.push_back(core);
        Sprite glow = core;
        glow.size = look.cometCoreM * 2.2f;
        glow.colour = Scaled(Heat(s, 0.85f), 1.0f, 0.8f);
        out.sprites.push_back(glow);
        Sprite halo = core;
        halo.size = look.cometHaloM * (0.4f + 0.6f * awayFromEyes);
        halo.colour = Scaled(s.bright, 0.5f, 0.55f * awayFromEyes);
        out.sprites.push_back(halo);
        // Its body flickers like flame: quick wisps round the head, stretched back along the way it flies.
        for (int i = 0; i < 6; ++i) {
            std::uint32_t const ii = static_cast<std::uint32_t>(i) + 2500u;
            float const cycle = t * 20.0f + Hash(ii, 27);
            std::uint32_t const id = ii * 131u + static_cast<std::uint32_t>(std::floor(cycle));
            float const age = cycle - std::floor(cycle);
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            sp.pos = Add(Add(head, Around(axis, 2.0f * kPi * Hash(id, 28), 0.04f)), Mul(back, 0.05f * age));
            sp.velocity = Mul(back, 3.0f);
            sp.stretch = 2.0f;
            sp.size = s.wispSize * (0.8f + 0.5f * Hash(id, 29));
            sp.life = 0.2f + 0.5f * age;
            sp.seed = Hash(id, 30);
            sp.heat = 0.95f;
            sp.colour = {1.0f, 1.0f, 1.0f, 0.7f * awayFromEyes * (1.0f - Ss(0.6f, 1.0f, age))};
            sp.distort = 0.2f;
            out.sprites.push_back(sp);
        }
        Sprite haze;
        haze.kind = SpriteKind::Haze;
        haze.pos = head;
        haze.size = look.cometHaloM * 1.4f;
        haze.seed = Hash(salt, 21);
        haze.life = 0.3f;
        haze.distort = 0.5f * awayFromEyes;
        haze.colour = {0.0f, 0.0f, 0.0f, 1.0f};
        out.sprites.push_back(haze);
        // The tail: ribbons twisting back along the way it came.
        float const tail = std::min(look.tailM, travelled);
        for (int i = 0; i < 8; ++i) {
            std::uint32_t const id = static_cast<std::uint32_t>(i) + 2000u;
            float const angle0 = 2.0f * kPi * Hash(id, 22) + t * (6.0f + 4.0f * Hash(id, 23));
            float const radius = 0.005f + 0.025f * Hash(id, 24);
            Trail tr;
            for (int j = 0; j < kTrailPoints; ++j) {
                float const f = static_cast<float>(j) / static_cast<float>(kTrailPoints - 1);
                XrVector3f const along = behind(tail * f * (0.6f + 0.4f * Hash(id, 25)));
                tr.points[static_cast<std::size_t>(j)] = Add(along, Around(axis, angle0 + 3.0f * f, radius * (0.3f + 0.7f * f)));
            }
            tr.width = s.trailWidth * 2.2f * (0.7f + 0.6f * Hash(id, 26));
            tr.heat = 0.95f;
            tr.opacity = 0.85f;
            out.trails.push_back(tr);
        }
        // Sparks shed along the way, each where the head was when it was shed.
        for (int i = 0; i < 30; ++i) {
            std::uint32_t const id = static_cast<std::uint32_t>(i) + 3000u + salt;
            float const age = Hash(id, 31);
            float const shedAt = t - age * 0.25f;
            if (shedAt < tl.release) continue;
            XrVector3f const from = HeadAt(e, tl, shedAt);
            XrVector3f const drift = Add(Around(axis, 2.0f * kPi * Hash(id, 32), 0.08f * age), Mul(kUp, 0.03f * age));
            Sprite sp;
            sp.kind = SpriteKind::Spark;
            float const shedBack = (curved ? headU * pathLength : travelled) * Clamp01((t - shedAt) / std::max(1e-3f, t - tl.release));
            sp.pos = Add(e.haveProjectile != 0 ? behind(shedBack) : from, drift);
            sp.size = s.sparkSize * (0.5f + 0.6f * Hash(id, 33));
            sp.colour = Scaled(Heat(s, 0.85f - 0.4f * age), 1.0f, 1.0f - Ss(0.5f, 1.0f, age));
            sp.seed = Hash(id, 34);
            out.sprites.push_back(sp);
        }
        if (kind == Kind::Pull) {
            // The tether: a flowing ribbon from the palm to the head (the renderer's trails are widest at points[0]: the palm).
            for (int i = 0; i < 3; ++i) {
                Trail tr;
                for (int j = 0; j < kTrailPoints; ++j) {
                    float const f = static_cast<float>(j) / static_cast<float>(kTrailPoints - 1);
                    float const amp = 0.035f * std::sin(kPi * f);
                    float const phase = t * 18.0f + f * 6.0f + static_cast<float>(i) * 2.1f;
                    XrVector3f const on = curved ? Add(Add(PathAt(e, headU * f), Mul(Sub(orbAt, e.palm), 1.0f - f)), Mul(headOff, f))
                                                 : Lerp(orbAt, head, f);
                    tr.points[static_cast<std::size_t>(j)] = Add(on, Around(axis, phase, amp));
                }
                tr.width = s.trailWidth * (i == 0 ? 2.0f : 1.2f);
                tr.heat = 0.95f;
                tr.opacity = 0.8f;
                out.trails.push_back(tr);
            }
        }
        if (kind == Kind::Warp) {
            // Dark energy churning round the head.
            for (int i = 0; i < 10; ++i) {
                std::uint32_t const id = static_cast<std::uint32_t>(i) + 4000u;
                Sprite sp;
                sp.kind = SpriteKind::Wisp;
                sp.pos = Add(head, Around(axis, 2.0f * kPi * Hash(id, 41) + t * 9.0f, 0.10f + 0.05f * Hash(id, 42)));
                sp.velocity = Mul(back, 2.0f);
                sp.stretch = 1.6f;
                sp.size = s.wispSize * 1.2f;
                sp.life = 0.3f + 0.4f * Hash(id, 43);
                sp.seed = Hash(id, 44);
                sp.heat = 0.5f;
                sp.colour = {1.0f, 1.0f, 1.0f, 0.6f};
                sp.distort = 0.3f;
                out.sprites.push_back(sp);
            }
        }
        AddLight(out, head, s.bright, s.streamLight * 0.5f * awayFromEyes, 3.0f);
    }

    // The way it went: a faint haze along the path, each part fading half a second after the head passed it.
    if (t >= tl.release && t <= tl.arrive + 0.5f) {
        for (int i = 0; i < 12; ++i) {
            float const f = (static_cast<float>(i) + 0.5f) / 12.0f;
            float const passedAt = tl.release + f * (tl.arrive - tl.release);
            if (t < passedAt) continue;
            float const age = Clamp01((t - passedAt) / 0.5f);
            std::uint32_t const id = static_cast<std::uint32_t>(i) + 5000u + salt;
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            sp.pos = Add(PathAt(e, f), Around(axis, 2.0f * kPi * Hash(id, 51), 0.03f));
            sp.velocity = curved ? Normalize(Sub(PathAt(e, f + 0.02f), PathAt(e, f - 0.02f)), toTarget) : toTarget;
            sp.stretch = 2.5f;
            sp.size = std::min(0.12f, 0.02f + 0.01f * pathLength) * (1.0f + age);
            sp.life = age;
            sp.seed = Hash(id, 52);
            sp.heat = 0.35f;
            sp.colour = {1.0f, 1.0f, 1.0f, 0.25f * (1.0f - age)};
            sp.distort = 0.1f * (1.0f - age);
            out.sprites.push_back(sp);
        }
    }

    // 4. The impact: a burst on the struck side, opening away from the player; nearer than `burstNearM` it is smaller and dimmer.
    if (t >= tl.arrive && t <= tl.arrive + 0.6f) {
        float const ti = t - tl.arrive;
        XrVector3f const c = Sub(e.target, Mul(arriveDir, 0.5f));  // the struck side: a body is about 0.35 m deep
        float const scale = std::clamp(Length(Sub(c, eyes)) / look.burstNearM, 0.25f, 1.0f);
        float const flash = Ss(0.0f, 0.02f, ti) * (1.0f - Ss(0.03f, 0.16f, ti));
        if (flash > 0.0f) {
            Sprite core;
            core.kind = SpriteKind::Spark;
            core.pos = c;
            core.size = (0.25f + 0.35f * Ss(0.0f, 0.08f, ti)) * scale;
            core.colour = Scaled(Heat(s, 0.9f), scale, flash);
            out.sprites.push_back(core);
            Sprite halo = core;
            halo.size = (0.6f + 0.8f * Ss(0.0f, 0.12f, ti)) * scale;
            halo.colour = Scaled(s.biotic, 0.35f * scale, flash);
            out.sprites.push_back(halo);
        }
        for (int i = 0; i < 70; ++i) {
            std::uint32_t const id = static_cast<std::uint32_t>(i) + 6000u + salt;
            float const life = 0.25f + 0.30f * Hash(id, 61);
            if (ti > life) continue;
            float const theta = 1.35f * std::sqrt(Hash(id, 62));
            XrVector3f dir = Add(Mul(arriveDir, std::cos(theta)), Around(arriveAxis, 2.0f * kPi * Hash(id, 63), std::sin(theta)));
            dir = Normalize(Add(dir, Mul(kUp, 0.2f)));
            float const v0 = (5.0f + 7.0f * Hash(id, 64)) * scale;
            float const drag = 4.0f;
            auto at = [&](float tt) { return Sub(Add(c, Mul(dir, v0 * (1.0f - std::exp(-drag * tt)) / drag)), Mul(kUp, 2.0f * tt * tt)); };
            Sprite sp;
            sp.kind = SpriteKind::Shard;
            sp.pos = at(ti);
            sp.velocity = Sub(at(ti + 0.01f), sp.pos);
            sp.velocity = Mul(sp.velocity, 100.0f);
            sp.stretch = 4.0f;
            sp.size = s.shardSize * (1.0f + 0.6f * Hash(id, 65));
            float const age = ti / life;
            sp.colour = Scaled(Heat(s, 0.95f - 0.45f * age), scale, Ss(0.0f, 0.02f, ti) * (1.0f - Ss(0.6f, 1.0f, age)));
            sp.seed = Hash(id, 66);
            out.sprites.push_back(sp);
        }
        for (int j = 0; j < 6; ++j) {
            std::uint32_t const id = static_cast<std::uint32_t>(j) + 7000u + salt;
            float const life = 0.5f + 0.3f * Hash(id, 71);
            if (ti > life) continue;
            float const theta = 1.4f * std::sqrt(Hash(id, 72));
            XrVector3f const dir = Normalize(Add(Mul(arriveDir, std::cos(theta)), Around(arriveAxis, 2.0f * kPi * Hash(id, 73), std::sin(theta))));
            float const travel = 2.0f * scale * (1.0f - std::exp(-3.0f * ti)) / 3.0f;
            float const age = ti / life;
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            sp.pos = Add(c, Mul(dir, 0.25f + travel));
            sp.velocity = Mul(dir, 1.0f);
            sp.stretch = 1.3f;
            sp.size = (0.07f + 0.18f * age) * scale;
            sp.life = age;
            sp.seed = Hash(id, 74);
            sp.heat = 0.6f * (1.0f - age) + 0.05f;
            sp.colour = {1.0f, 1.0f, 1.0f, 0.45f * Ss(0.0f, 0.04f, ti) * (1.0f - Ss(0.45f, 1.0f, age))};
            sp.distort = 0.4f;
            out.sprites.push_back(sp);
        }
        Wave w;
        w.centre = c;
        w.normal = Mul(arriveDir, -1.0f);
        w.radius = 0.15f + look.burstRadiusM * scale * std::sqrt(Ss(0.0f, 0.3f, ti));
        w.width = 0.4f * scale;
        w.distort = 1.0f - Ss(0.05f, 0.4f, ti);
        w.glow = 0.05f * (1.0f - Ss(0.0f, 0.2f, ti));
        AddWave(out, w);
        AddLight(out, c, s.bright, s.impactLight * 0.7f * scale * Ss(0.0f, 0.02f, ti) * (1.0f - Ss(0.02f, 0.4f, ti)), 5.0f);
    }

    // 5. Pull's hold: the target wreathed in wisps and crackle while it floats, the palm crackling with it.
    if (kind == Kind::Pull && e.holdS > 0.0f && t >= tl.arrive && t <= tl.arrive + e.holdS + 0.3f) {
        float const th = t - tl.arrive;
        float const env = Ss(0.0f, 0.15f, th) * (1.0f - Ss(e.holdS, e.holdS + 0.3f, th));
        // A soft light round the floating body (Andromeda's rim light): a few large dim glows over its height.
        for (int i = 0; i < 3; ++i) {
            Sprite sp;
            sp.kind = SpriteKind::Spark;
            sp.pos = Add(e.target, XrVector3f{0.0f, -0.45f + 0.45f * static_cast<float>(i), 0.0f});
            sp.size = 0.9f;
            sp.colour = Scaled(s.bright, 0.4f, 0.30f * env * (0.85f + 0.15f * std::sin(th * 7.0f + static_cast<float>(i))));
            out.sprites.push_back(sp);
        }
        // The tether stays, faint, pulsing while the target is held.
        {
            Trail tr;
            for (int j = 0; j < kTrailPoints; ++j) {
                float const f = static_cast<float>(j) / static_cast<float>(kTrailPoints - 1);
                XrVector3f const on = curved ? Add(PathAt(e, f), Mul(Sub(orbAt, e.palm), 1.0f - f)) : Lerp(orbAt, e.target, f);
                tr.points[static_cast<std::size_t>(j)] = Add(on, Around(axis, th * 9.0f + f * 5.0f, 0.04f * std::sin(kPi * f)));
            }
            tr.width = s.trailWidth * 1.2f;
            tr.heat = 0.8f;
            tr.opacity = 0.3f * env * (0.6f + 0.4f * std::sin(th * 6.0f));
            out.trails.push_back(tr);
        }
        for (int i = 0; i < 18; ++i) {
            std::uint32_t const ii = static_cast<std::uint32_t>(i) + 8000u;
            float const period = 0.6f + 0.4f * Hash(ii, 81);
            float const cycle = th / period + Hash(ii, 82);
            std::uint32_t const id = ii * 613u + static_cast<std::uint32_t>(std::floor(cycle));
            float const age = cycle - std::floor(cycle);
            Sprite sp;
            sp.kind = SpriteKind::Wisp;
            float const a = 2.0f * kPi * Hash(id, 83);
            sp.pos = Add(Add(e.target, XrVector3f{std::cos(a) * 0.3f, -0.6f + 1.2f * Hash(id, 84), std::sin(a) * 0.3f}), Mul(kUp, 0.25f * age));
            sp.velocity = Mul(kUp, 0.4f);
            sp.stretch = 1.8f;
            sp.size = s.wispSize * 3.0f * (0.8f + 0.6f * age);
            sp.life = age;
            sp.seed = Hash(id, 85);
            sp.heat = 0.75f - 0.3f * age;
            sp.colour = {1.0f, 1.0f, 1.0f, 0.5f * env * Ss(0.0f, 0.2f, age) * (1.0f - Ss(0.6f, 1.0f, age))};
            sp.distort = 0.2f;
            if (sp.colour.a > 0.01f) out.sprites.push_back(sp);
        }
        for (int i = 0; i < 24; ++i) {
            std::uint32_t const ii = static_cast<std::uint32_t>(i) + 9000u;
            float const cycle = th * 12.0f + Hash(ii, 91);
            std::uint32_t const id = ii * 7919u + static_cast<std::uint32_t>(std::floor(cycle));
            float const phase = cycle - std::floor(cycle);
            if (phase > 0.45f) continue;
            bool const atPalm = i < 10;
            XrVector3f const centre = atPalm ? orbAt : e.target;
            float const reach = atPalm ? 0.06f : 0.45f;
            float const a = 2.0f * kPi * Hash(id, 92), b = std::acos(1.0f - 2.0f * Hash(id, 93));
            Sprite sp;
            sp.kind = SpriteKind::Spark;
            sp.pos = Add(centre, Mul(XrVector3f{std::sin(b) * std::cos(a), std::cos(b), std::sin(b) * std::sin(a)}, reach * Hash(id, 94)));
            sp.size = s.sparkSize * (atPalm ? 0.6f : 2.5f);
            sp.colour = Scaled(Heat(s, 0.8f), 1.0f, env * (1.0f - phase / 0.45f));
            sp.seed = Hash(id, 95);
            out.sprites.push_back(sp);
        }
        AddLight(out, orbAt, s.bright, s.handLight * 0.4f * env, 1.2f);
    }

    KeepOffFace(out, sprite0, trail0, eyes, look);
    // Its colours go with the frame, so a bolt of another kind than the dash or the hand is drawn in the same pass.
    std::uint8_t const palette = static_cast<std::uint8_t>(1 + static_cast<int>(kind));
    out.palettes[palette] = PaletteOf(s);
    out.palettesSet |= 1u << palette;
    for (std::size_t i = sprite0; i < out.sprites.size(); ++i) out.sprites[i].palette = palette;
    for (std::size_t i = trail0; i < out.trails.size(); ++i) out.trails[i].palette = palette;
}

}  // namespace mevr::vr::vfx::bolt
