// SPDX-License-Identifier: MIT
// The Biotic Charge dash kit (core/vr/VfxDash, research/86 section 9): its clock on the game's delays, a stream that leaves the
// body and runs along the dash to B, the arrowhead leading it and gone as it lands, the re-form from behind, the impact's burst only
// at the game's impact, a clean end, and the arrowhead's mesh. The checks follow Resonance Blast's own gate (the owner's
// pipeline, docs/ai-vfx-unreal-state.md section 11: travel, shard-direction, arrow-lead, reform-direction, clean-end).

#include "core/vr/VfxDash.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/VfxDashTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace vfx = mevr::vr::vfx;

bool Close(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }
float Dot(XrVector3f a, XrVector3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
XrVector3f Sub(XrVector3f a, XrVector3f b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Length(XrVector3f a) { return std::sqrt(Dot(a, a)); }

vfx::Timing const kTiming{0.5f, 0.8667f};

// The game time at which Resonance's clock reads r (the inverse of ResonanceTime).
float GameTime(float r) {
    if (r <= 0.30f) return r / 0.30f * kTiming.startDelay;
    if (r <= vfx::kTeleport) return kTiming.startDelay + (r - 0.30f) / 0.40f * (kTiming.teleportDelay - kTiming.startDelay);
    return kTiming.teleportDelay + (r - vfx::kTeleport);
}

// A dash of 12 m straight ahead (-Z), the player standing at the origin with arms out in front.
vfx::Input Dash(float r) {
    vfx::Input in;
    in.timing = kTiming;
    in.gameSeconds = GameTime(r);
    in.a = {0.0f, 0.0f, 0.0f};
    in.b = {0.0f, 0.0f, -12.0f};
    in.eyes = {0.0f, 1.65f, 0.0f};
    in.body.valid = true;
    in.body.head = in.eyes;
    in.body.leftShoulder = {-0.18f, 1.45f, 0.0f};
    in.body.leftElbow = {-0.22f, 1.20f, -0.20f};
    in.body.leftWrist = {-0.18f, 1.15f, -0.45f};
    in.body.rightShoulder = {0.18f, 1.45f, 0.0f};
    in.body.rightElbow = {0.22f, 1.20f, -0.20f};
    in.body.rightWrist = {0.18f, 1.15f, -0.45f};
    return in;
}

std::vector<vfx::Sprite> Of(vfx::Frame const& f, vfx::SpriteKind kind) {
    std::vector<vfx::Sprite> out;
    for (vfx::Sprite const& s : f.sprites) {
        if (s.kind == kind) out.push_back(s);
    }
    return out;
}

// How far along the dash (-Z) a point is, in metres from A.
float Along(XrVector3f p) { return -p.z; }

float Quantile(std::vector<float> v, float q) {
    if (v.empty()) return 0.0f;
    std::sort(v.begin(), v.end());
    return v[static_cast<std::size_t>(q * static_cast<float>(v.size() - 1))];
}

std::vector<float> Alongs(std::vector<vfx::Sprite> const& sprites) {
    std::vector<float> out;
    for (vfx::Sprite const& s : sprites) out.push_back(Along(s.pos));
    return out;
}

void TestClock() {
    CHECK(Close(vfx::ResonanceTime(0.0f, kTiming), 0.0f));
    CHECK(Close(vfx::ResonanceTime(0.5f, kTiming), 0.30f));
    CHECK(Close(vfx::ResonanceTime(0.8667f, kTiming), 0.70f));
    CHECK(Close(vfx::ResonanceTime(1.3667f, kTiming), 1.20f));
    CHECK(vfx::ResonanceTime(-0.2f, kTiming) < 0.0f);
    // A broken timing (teleport before the start) still rises.
    CHECK(vfx::ResonanceTime(0.3f, vfx::Timing{0.5f, 0.2f}) < vfx::ResonanceTime(0.6f, vfx::Timing{0.5f, 0.2f}));
}

void TestStream() {
    vfx::Settings const s;
    vfx::Frame f;
    // Nothing before the cast.
    vfx::Input before = Dash(0.0f);
    before.gameSeconds = -0.1f;
    vfx::Evaluate(before, s, f);
    CHECK(f.sprites.empty() && !f.shell.visible && !f.done);
    // The charge: sparks on the body only.
    vfx::Evaluate(Dash(0.20f), s, f);
    CHECK(!Of(f, vfx::SpriteKind::Spark).empty() && Of(f, vfx::SpriteKind::Shard).empty());
    for (vfx::Sprite const& sp : Of(f, vfx::SpriteKind::Spark)) {
        CHECK(Length(Sub(sp.pos, XrVector3f{0.0f, 1.3f, -0.2f})) < 0.8f);
    }
    // The break-up starts on the body.
    vfx::Evaluate(Dash(0.35f), s, f);
    std::vector<vfx::Sprite> const early = Of(f, vfx::SpriteKind::Shard);
    CHECK(!early.empty());
    for (vfx::Sprite const& sp : early) {
        CHECK(Along(sp.pos) < 1.0f && sp.pos.y > 0.6f);
    }
    // Travel: the stream's middle advances, its front reaches B.
    float prev = -1.0f;
    for (float r : {0.45f, 0.50f, 0.55f, 0.60f}) {
        vfx::Evaluate(Dash(r), s, f);
        float const mid = Quantile(Alongs(Of(f, vfx::SpriteKind::Shard)), 0.5f);
        CHECK(mid > prev);
        prev = mid;
    }
    vfx::Evaluate(Dash(0.66f), s, f);
    float const front = Quantile(Alongs(Of(f, vfx::SpriteKind::Shard)), 0.9f);
    CHECK(front > 0.8f * 12.0f && front < 1.15f * 12.0f);
    // Shard direction: the streaks point along the dash, not across it.
    vfx::Evaluate(Dash(0.50f), s, f);
    float sum = 0.0f;
    int n = 0;
    for (vfx::Sprite const& sp : Of(f, vfx::SpriteKind::Shard)) {
        float const speed = Length(sp.velocity);
        if (speed > 1.0f) {
            sum += -sp.velocity.z / speed;
            ++n;
        }
    }
    CHECK(n > 50 && sum / static_cast<float>(n) > 0.7f);
}

void TestArrowheadAndBurst() {
    vfx::Settings s;
    s.arrowhead = true;  // off by default while the projection runs; its own rules still hold when it's on
    vfx::Frame f;
    // In flight it leads the stream's front.
    for (float r : {0.42f, 0.48f, 0.54f}) {
        vfx::Evaluate(Dash(r), s, f);
        float const front = Quantile(Alongs(Of(f, vfx::SpriteKind::Shard)), 0.9f);
        CHECK(f.shell.visible && Along(f.shell.tip) >= front);
    }
    // It lands within 12% of B.
    vfx::Evaluate(Dash(0.62f), s, f);
    CHECK(f.shell.visible && std::fabs(Along(f.shell.tip) - 12.0f) < 0.12f * 12.0f);
    CHECK(f.shell.forward.z < -0.99f);
    // It starts ahead of the eyes, never around the head.
    vfx::Evaluate(Dash(0.345f), s, f);
    CHECK(Along(f.shell.tip) - vfx::ShellDepth(vfx::kShells, s.shellLength) >= s.shellAheadM - 1e-3f);
    // Gone as it arrives: the arrival is the burst's.
    vfx::Evaluate(Dash(0.68f), s, f);
    CHECK(!f.shell.visible);
    // The burst at the game's impact (ImpactDelay after its teleport), on the target's near side (here none: 1.6 m past B, chest high, less 0.6 m):
    // nothing of it before, then debris thrown away from the player, a shock front facing them, the room lit.
    float const impact = vfx::ImpactTime(kTiming);
    CHECK(Close(impact, vfx::kTeleport + (kTiming.impactDelay - kTiming.teleportDelay), 1e-4f));
    vfx::Evaluate(Dash(impact - 0.02f), s, f);
    for (int k = 0; k < f.lightCount; ++k) {
        CHECK(Length(Sub(f.lights[static_cast<std::size_t>(k)].pos, f.impactAt)) > 0.5f);
    }
    CHECK(Close(Along(f.impactAt), 13.0f, 0.01f) && Close(f.impactAt.y, 1.0f, 0.01f));
    vfx::Evaluate(Dash(impact + 0.12f), s, f);
    std::vector<vfx::Sprite> debris;
    for (vfx::Sprite const& sp : Of(f, vfx::SpriteKind::Shard)) {
        if (Length(Sub(sp.pos, f.impactAt)) < 4.0f) debris.push_back(sp);
    }
    CHECK(debris.size() > 50);
    float away = 0.0f;
    for (vfx::Sprite const& sp : debris) away += Along(sp.pos) - Along(f.impactAt);
    CHECK(away / static_cast<float>(debris.size()) > 0.2f);  // it opens away from the player
    bool front = false, lit = false;
    for (int k = 0; k < f.waveCount; ++k) {
        vfx::Wave const& w = f.waves[static_cast<std::size_t>(k)];
        front |= Length(Sub(w.centre, f.impactAt)) < 0.01f && w.normal.z > 0.99f && w.distort > 0.0f;  // facing the player (+Z)
    }
    for (int k = 0; k < f.lightCount; ++k) {
        lit |= Length(Sub(f.lights[static_cast<std::size_t>(k)].pos, f.impactAt)) < 0.01f && f.lights[static_cast<std::size_t>(k)].colour.b > 1.0f;
    }
    CHECK(front && lit && !Of(f, vfx::SpriteKind::Wisp).empty());
    // A longer dash hits later (the game's ImpactDelay grows with the distance), and the kit ends after its burst.
    vfx::Timing late = kTiming;
    late.impactDelay = 1.8f;
    CHECK(vfx::ImpactTime(late) > impact + 0.6f && vfx::EndTime(late) > vfx::ImpactTime(late) + 0.9f);
    CHECK(Close(vfx::ResonanceTime(vfx::EndGameSeconds(late), late), vfx::EndTime(late), 1e-3f));
}

void TestTeleportAndReform() {
    vfx::Settings const s;
    vfx::Frame f;
    // After the teleport the mod's A and B jump back by the dash in tracking space (the player now stands at B): what the kit
    // places in the world stays put (the impact's place, 1.0 m past B).
    vfx::Input moved = Dash(0.74f);
    for (XrVector3f* p : {&moved.a, &moved.b, &moved.eyes, &moved.body.head, &moved.body.leftShoulder, &moved.body.leftElbow,
                          &moved.body.leftWrist, &moved.body.rightShoulder, &moved.body.rightElbow, &moved.body.rightWrist}) {
        p->z += 12.0f;
    }
    vfx::Evaluate(moved, s, f);
    CHECK(!f.shell.visible && Close(f.impactAt.z, moved.b.z - 1.0f, 0.01f));
    // The re-form converges from behind onto the body.
    std::vector<vfx::Sprite> const reform = Of(f, vfx::SpriteKind::Reform);
    CHECK(reform.size() > 20);
    float forward = 0.0f;
    for (vfx::Sprite const& sp : reform) {
        float const speed = Length(sp.velocity);
        forward += speed > 1e-3f ? -sp.velocity.z / speed : 0.0f;
    }
    CHECK(forward / static_cast<float>(reform.size()) > 0.5f);
    // The departing stream is done by then (nothing streaming from the old place).
    vfx::Evaluate(Dash(0.90f), s, f);
    CHECK(Of(f, vfx::SpriteKind::Shard).empty());
    // A clean end.
    vfx::Evaluate(Dash(vfx::EndTime(kTiming) + 0.01f), s, f);
    CHECK(f.done && f.sprites.empty() && !f.shell.visible);
    vfx::Evaluate(Dash(1.70f), s, f);
    CHECK(Of(f, vfx::SpriteKind::Reform).empty() && !f.shell.visible);
}

// The body's projection (research/86 section 9.9): a body of points lunging along the dash ahead of the player, never near the
// eyes, its echoes left behind it along the path, all gone after the teleport's next half second; no arrowhead with it.
void TestProjection() {
    vfx::Settings const s;
    vfx::Frame f;
    vfx::Evaluate(Dash(0.50f), s, f);
    std::vector<vfx::Sprite> const body = Of(f, vfx::SpriteKind::Point);
    CHECK(body.size() > 500 && !f.shell.visible);
    float nearest = 1e9f, lead = -1e9f;
    for (vfx::Sprite const& sp : body) {
        nearest = std::min(nearest, Length(Sub(sp.pos, XrVector3f{0.0f, 1.65f, 0.0f})));
        lead = std::max(lead, Along(sp.pos));
        CHECK(Along(sp.pos) > 0.0f && Along(sp.pos) < 12.5f && sp.pos.y > -0.05f && sp.pos.y < 2.3f);
    }
    CHECK(nearest > 0.6f && lead > 3.0f);
    // Later the projection is further on and echoes stand behind it.
    vfx::Evaluate(Dash(0.58f), s, f);
    std::vector<float> alongs = Alongs(Of(f, vfx::SpriteKind::Point));
    CHECK(!alongs.empty() && Quantile(alongs, 0.95f) - Quantile(alongs, 0.05f) > 3.0f);
    // A body is as tall as the player (the eyes at 1.65 m: the head's top about 0.12 m over them) at its tallest.
    vfx::Evaluate(Dash(0.42f), s, f);
    float top = 0.0f;
    for (vfx::Sprite const& sp : Of(f, vfx::SpriteKind::Point)) top = std::max(top, sp.pos.y);
    CHECK(top > 1.2f && top < 2.0f);
    vfx::Evaluate(Dash(1.25f), s, f);
    CHECK(Of(f, vfx::SpriteKind::Point).empty());
}

// The look's parts (research/86 section 9.6): the corona's wisps on the body, ribbons trailing their heads along the dash, the
// lights where they belong, the pressure waves at A and B, shimmer with no light of its own, and a clean end.
void TestLookParts() {
    vfx::Settings s;
    s.arrowhead = true;  // the stream's light rides in the arrowhead when it's on
    vfx::Frame f;
    // The charge: wisps on the arms, a light at the hands, no ribbons yet.
    vfx::Evaluate(Dash(0.20f), s, f);
    std::vector<vfx::Sprite> const wisps = Of(f, vfx::SpriteKind::Wisp);
    CHECK(!wisps.empty() && f.trails.empty());
    for (vfx::Sprite const& sp : wisps) {
        CHECK(Length(Sub(sp.pos, XrVector3f{0.0f, 1.3f, -0.2f})) < 0.9f && sp.life >= 0.0f && sp.life <= 1.0f);
    }
    CHECK(f.lightCount >= 1 && Length(Sub(f.lights[0].pos, XrVector3f{0.0f, 1.15f, -0.45f})) < 0.05f);
    // Shimmer bends, never lights.
    for (vfx::Sprite const& sp : Of(f, vfx::SpriteKind::Haze)) {
        CHECK(sp.colour.r == 0.0f && sp.colour.g == 0.0f && sp.colour.b == 0.0f && sp.distort > 0.0f);
    }
    // In flight: ribbons whose heads lead their tails along the dash; the stream's light rides in the arrowhead.
    vfx::Evaluate(Dash(0.50f), s, f);
    CHECK(f.trails.size() > 20);
    float lead = 0.0f;
    for (vfx::Trail const& t : f.trails) {
        lead += Along(t.points[0]) - Along(t.points[vfx::kTrailPoints - 1]);
        CHECK(t.width > 0.0f && t.opacity > 0.0f && t.opacity <= 1.0f);
    }
    CHECK(lead / static_cast<float>(f.trails.size()) > 0.3f);
    bool streamLight = false;
    for (int k = 0; k < f.lightCount; ++k) {
        streamLight |= Length(Sub(f.lights[static_cast<std::size_t>(k)].pos, f.shell.tip)) < 1.0f;
    }
    CHECK(f.shell.visible && streamLight);
    // The departure's waves: on the floor at A and across the path ahead.
    vfx::Evaluate(Dash(0.38f), s, f);
    bool floorAtA = false, across = false;
    for (int k = 0; k < f.waveCount; ++k) {
        vfx::Wave const& w = f.waves[static_cast<std::size_t>(k)];
        floorAtA |= w.normal.y > 0.99f && Length(Sub(w.centre, XrVector3f{0.0f, 0.0f, 0.0f})) < 0.1f && w.distort > 0.0f;
        across |= w.normal.z < -0.99f && Along(w.centre) > 0.5f && w.centre.y > 1.0f;
    }
    CHECK(floorAtA && across);
    // The impact: a ring along the floor under the target as well as its shock front.
    vfx::Evaluate(Dash(vfx::ImpactTime(kTiming) + 0.1f), s, f);
    bool floorAtTarget = false;
    for (int k = 0; k < f.waveCount; ++k) {
        vfx::Wave const& w = f.waves[static_cast<std::size_t>(k)];
        floorAtTarget |= Close(Along(w.centre), 13.0f, 0.05f) && w.normal.y > 0.99f && w.centre.y < 0.1f;
    }
    CHECK(floorAtTarget);
    CHECK(f.lightCount <= vfx::kMaxLights && f.waveCount <= vfx::kMaxWaves);
    // The palette runs from smoke to white-hot.
    vfx::Colour const cold = vfx::Heat(s, 0.0f), hot = vfx::Heat(s, 1.0f);
    CHECK(cold.b < 0.1f && hot.r > 2.0f && hot.b > hot.r);
    // A clean end: nothing lit, nothing rippling.
    vfx::Evaluate(Dash(vfx::EndTime(kTiming) + 0.01f), s, f);
    CHECK(f.trails.empty() && f.lightCount == 0 && f.waveCount == 0);
}

void TestNoBody() {
    vfx::Settings const s;
    vfx::Frame f;
    vfx::Input in = Dash(0.35f);
    in.body.valid = false;
    vfx::Evaluate(in, s, f);
    CHECK(!Of(f, vfx::SpriteKind::Shard).empty());
    for (vfx::Sprite const& sp : Of(f, vfx::SpriteKind::Shard)) {
        CHECK(sp.pos.y > 0.2f && sp.pos.y < 1.7f && Along(sp.pos) < 1.0f);  // a column under the eyes
    }
}

void TestShellMesh() {
    int const shells = 4, segU = 18, segV = 48;
    vfx::Mesh const m = vfx::ShellMesh(shells, 1.9f, 0.6f, 0.42f, 1.0f, segU, segV);
    CHECK(m.vertices.size() == static_cast<std::size_t>(shells * (segU + 1) * (segV + 1)));
    CHECK(m.indices.size() == static_cast<std::size_t>(shells * segU * segV * 6));
    float maxX = -1e9f, minX = 1e9f, maxY = 0.0f, maxZ = 0.0f;
    for (vfx::MeshVertex const& v : m.vertices) {
        maxX = std::max(maxX, v.pos.x);
        minX = std::min(minX, v.pos.x);
        maxY = std::max(maxY, std::fabs(v.pos.y));
        maxZ = std::max(maxZ, std::fabs(v.pos.z));
    }
    CHECK(maxX <= 0.0f && maxX > -0.01f);                           // the tip at the origin
    CHECK(Close(minX, -(0.32f * 3.0f + 1.9f * (1.0f + 0.28f * 3.0f)), 1e-3f));  // the last shell's rim
    CHECK(Close(maxY, 0.42f * maxZ, 1e-3f));                        // flattened vertically
    for (std::uint32_t i : m.indices) {
        CHECK(i < m.vertices.size());
        if (i >= m.vertices.size()) break;
    }
}

// The player's move (section 9.11): the view sweeps from A to B over the last 0.18 s before the teleport, the tunnel closed
// around it; the hold keeps the view's base on the line whatever the game's camera does, and never jumps when the game's
// teleport lands a frame early or late (or never).
void TestMove() {
    namespace mv = vfx::move;
    float const t = kTiming.teleportDelay;
    CHECK(mv::Sweep(t - 0.30f, t) == 0.0f);
    CHECK(mv::Sweep(t - 0.18f, t) == 0.0f);
    CHECK(Close(mv::Sweep(t - 0.09f, t), 0.5f));
    CHECK(mv::Sweep(t, t) == 1.0f);
    CHECK(mv::Sweep(t + 1.0f, t) == 1.0f);
    float last = 0.0f;
    for (float c = t - 0.25f; c <= t + 0.05f; c += 0.005f) {  // monotonic
        float const s = mv::Sweep(c, t);
        CHECK(s >= last - 1e-6f);
        last = s;
    }
    CHECK(Close(mv::Speed(t - 0.09f, t), 1.0f));
    CHECK(mv::Speed(t - 0.20f, t) == 0.0f && mv::Speed(t + 0.01f, t) == 0.0f);
    CHECK(mv::Tunnel(t - 0.30f, t) == 0.0f);                // open before
    CHECK(Close(mv::Tunnel(t - 0.18f, t), 1.0f));           // closed as the sweep starts
    CHECK(Close(mv::Tunnel(t - 0.05f, t), 1.0f));           // through it
    CHECK(mv::Tunnel(t + 0.15f, t) > 0.0f && mv::Tunnel(t + 0.15f, t) < 1.0f);
    CHECK(mv::Tunnel(t + 0.31f, t) == 0.0f);                // open after

    // The hold: an 870-unit move along +X, the game's camera at A, jittering 2 units, until the teleport lands on frame `land`.
    XrVector3f const a{100.0f, 200.0f, 50.0f};
    XrVector3f const move{870.0f, 0.0f, 0.0f};
    for (int land : {24, 27, 30, 45}) {  // before the sweep's end (frame 27 at 90 Hz), at it, after, 0.2 s late (within the wait)
        mv::Hold hold;
        XrVector3f prevView{};
        bool havePrev = false;
        float worstStep = 0.0f;
        XrVector3f view{};
        for (int f = 0; f < 120; ++f) {
            double const now = f / 90.0;
            float const clock = t - 0.30f + static_cast<float>(now);
            bool const landed = f >= land;
            XrVector3f camera = landed ? XrVector3f{a.x + move.x, a.y, a.z} : a;
            camera.y += (f % 2 == 0) ? 2.0f : -2.0f;  // the animation's jitter
            mv::HoldInput in;
            in.serial = 7;
            in.active = true;
            in.clock = clock;
            in.sweep = mv::Sweep(clock, t);
            in.move = move;
            in.camera = camera;
            in.nowS = now;
            XrVector3f const off = mv::Step(hold, in);
            view = {camera.x + off.x, camera.y + off.y, camera.z + off.z};
            if (havePrev) {
                worstStep = std::max(worstStep, Length(Sub(view, prevView)));
            }
            prevView = view;
            havePrev = true;
        }
        // The fastest frame of an eased 8.7 m sweep in 0.18 s is about 0.8 m; nothing steps further (no flash back to A or past B).
        CHECK(worstStep < 90.0f);
        CHECK(Close(view.x, a.x + move.x, 0.5f));  // at B, the offset settled
    }
    // Never landed: after the wait the view eases back to the game's camera (A), no jump.
    {
        mv::Hold hold;
        float worst = 0.0f;
        XrVector3f prev{};
        bool have = false;
        XrVector3f view{};
        for (int f = 0; f < 120; ++f) {
            double const now = f / 90.0;
            mv::HoldInput in;
            in.serial = 8;
            in.active = true;
            in.clock = t - 0.30f + static_cast<float>(now);
            in.sweep = mv::Sweep(in.clock, t);
            in.move = move;
            in.camera = a;
            in.nowS = now;
            XrVector3f const off = mv::Step(hold, in);
            view = {a.x + off.x, a.y + off.y, a.z + off.z};
            if (have) worst = std::max(worst, Length(Sub(view, prev)));
            prev = view;
            have = true;
        }
        CHECK(worst < 90.0f);
        CHECK(Close(view.x, a.x, 0.5f));
    }
    // Paused at the sweep's end, before the game's teleport (the clock stopped for 3 s of real time): the view stays at B, and the
    // teleport after the pause lands it there with no step (the frozen 0.864 s frame of 2026-11-23 eased back to A).
    {
        mv::Hold hold;
        float worst = 0.0f;
        XrVector3f prev{};
        bool have = false;
        XrVector3f view{};
        for (int f = 0; f < 400; ++f) {
            double const now = f / 90.0;
            float clock = t - 0.30f + static_cast<float>(now);
            bool const paused = clock >= t + 0.005f && f < 300;
            if (paused) clock = t + 0.005f;
            if (f >= 300) clock = t + 0.005f + static_cast<float>((f - 300) / 90.0);
            bool const landed = f >= 302;
            XrVector3f const camera = landed ? XrVector3f{a.x + move.x, a.y, a.z} : a;
            mv::HoldInput in;
            in.serial = 10;
            in.active = true;
            in.clock = clock;
            in.sweep = mv::Sweep(clock, t);
            in.move = move;
            in.camera = camera;
            in.nowS = now;
            XrVector3f const off = mv::Step(hold, in);
            view = {camera.x + off.x, camera.y + off.y, camera.z + off.z};
            if (paused) CHECK(Close(view.x, a.x + move.x, 1.0f));
            if (have) worst = std::max(worst, Length(Sub(view, prev)));
            prev = view;
            have = true;
        }
        CHECK(worst < 90.0f);
        CHECK(Close(view.x, a.x + move.x, 0.5f));
    }
    // No move, a move too long, or the dash inactive: nothing held.
    {
        mv::Hold hold;
        mv::HoldInput in;
        in.serial = 9;
        in.active = true;
        in.sweep = 0.5f;
        in.camera = a;
        in.move = {0.0f, 0.0f, 0.0f};
        CHECK(Length(mv::Step(hold, in)) == 0.0f);
        in.move = {9000.0f, 0.0f, 0.0f};
        CHECK(Length(mv::Step(hold, in)) == 0.0f);
        in.move = move;
        in.active = false;
        CHECK(Length(mv::Step(hold, in)) == 0.0f);
    }
    // The kit's frame carries the tunnel and the streaks along A to B.
    {
        vfx::Input in;
        in.timing = kTiming;
        in.a = {0.0f, 0.0f, 0.0f};
        in.b = {0.0f, 0.0f, -8.7f};
        in.eyes = {0.0f, 1.7f, 0.0f};
        vfx::Frame frame;
        in.gameSeconds = t - 0.09f;
        vfx::Evaluate(in, vfx::Settings{}, frame);
        CHECK(Close(frame.tunnel, 1.0f) && Close(frame.streak, 1.0f));
        CHECK(Close(frame.travel.z, -1.0f));
        in.gameSeconds = 0.2f;
        vfx::Evaluate(in, vfx::Settings{}, frame);
        CHECK(frame.tunnel == 0.0f && frame.streak == 0.0f);
    }
}

// The biotic hand (research/88 section 7): nothing while not visible; primed, motes on and around the hand (within 0.3 m of it),
// one light there, and the ring's points around the wrist (5 cm), ME1's four segments with gaps between them.
void TestHand() {
    vfx::HandEvent h;
    h.wrist = {-0.2f, 1.2f, -0.4f};
    h.elbow = {-0.2f, 1.2f, -0.12f};
    h.palm = {1.0f, 0.0f, 0.0f};
    h.fingers = {0.0f, 0.0f, -1.0f};
    vfx::Frame frame;
    vfx::EvaluateHand(h, 1.0f, vfx::Settings{}, frame);
    CHECK(frame.sprites.empty() && frame.lightCount == 0);
    h.visible = 1;
    h.glow = 1.0f;
    vfx::EvaluateHand(h, 1.0f, vfx::Settings{}, frame);
    CHECK(!frame.sprites.empty() && frame.lightCount == 1);
    bool near = true;
    for (vfx::Sprite const& s : frame.sprites) near = near && Length(Sub(s.pos, h.wrist)) < 0.45f;
    CHECK(near);
    // The ring: one segment full (64 points), then ME1's four (gaps leave fewer), each point 5 cm from the axis near the wrist.
    auto ringPoints = [&](int segments) {
        vfx::Frame f;
        vfx::HandEvent r = h;
        r.glow = 0.0f;
        r.ring = static_cast<std::uint8_t>(segments);
        for (int i = 0; i < 4; ++i) r.fill[i] = 0.5f;
        vfx::EvaluateHand(r, 1.0f, vfx::Settings{}, f);
        int n = 0;
        for (vfx::Sprite const& s : f.sprites) {
            if (s.kind != vfx::SpriteKind::Point) continue;
            ++n;
            XrVector3f const c{h.wrist.x, h.wrist.y, h.wrist.z + 0.025f};
            CHECK(std::fabs(Length(Sub(s.pos, c)) - 0.05f) < 1e-3f);
        }
        return n;
    };
    CHECK(ringPoints(1) == 64);
    int const four = ringPoints(4);
    CHECK(four < 64 && four > 48);
    // Nine (ME1's fist layer at most): more points, still about 12 a segment, none in the gaps.
    int const nine = ringPoints(9);
    CHECK(nine >= 9 * 11 && nine <= 9 * 13);
    // The Tech tile's hand (research/88 section 15): the same sprites on the frame's tech palette, its light orange; the biotic
    // hand's stay on the draw's own palette, blue.
    {
        vfx::Frame blue;
        vfx::EvaluateHand(h, 1.0f, vfx::Settings{}, blue);
        bool own = true;
        for (vfx::Sprite const& s : blue.sprites) own = own && s.palette == 0;
        CHECK(own && (blue.palettesSet & (1u << vfx::kTechPalette)) == 0);
        CHECK(blue.lights[0].colour.b > blue.lights[0].colour.r);
        vfx::HandEvent t = h;
        t.tech = 1;
        t.ring = 1;
        t.fill[0] = 0.5f;
        vfx::Frame orange;
        vfx::EvaluateHand(t, 1.0f, vfx::Settings{}, orange);
        bool tagged = !orange.sprites.empty();
        for (vfx::Sprite const& s : orange.sprites) tagged = tagged && s.palette == vfx::kTechPalette;
        CHECK(tagged);
        CHECK((orange.palettesSet & (1u << vfx::kTechPalette)) != 0);
        vfx::Palette const p = orange.palettes[static_cast<std::size_t>(vfx::kTechPalette)];
        CHECK(p.biotic.r > p.biotic.b && p.bright.r > p.bright.b);
        CHECK(orange.lightCount == 1 && orange.lights[0].colour.r > orange.lights[0].colour.b);
    }
    // The arm wrapped in its energy (research/88 section 16): nothing of it at 0; at 1 points over the forearm and hand, veins and
    // arcs as ribbons, a light of its own; everything within the arm's reach (elbow to fingertips, a few centimetres off it).
    {
        vfx::HandEvent a = h;
        a.glow = 0.0f;
        vfx::Frame none;
        vfx::EvaluateHand(a, 1.0f, vfx::Settings{}, none);
        CHECK(none.trails.empty() && none.lightCount == 0);
        a.arm = 1.0f;
        vfx::Frame lit;
        vfx::EvaluateHand(a, 1.0f, vfx::Settings{}, lit);
        int points = 0;
        for (vfx::Sprite const& s : lit.sprites) points += s.kind == vfx::SpriteKind::Point ? 1 : 0;
        CHECK(points > 200);
        CHECK(lit.trails.size() >= 10);
        CHECK(lit.lightCount == 1);
        // Within the arm: between the elbow (z -0.12) and the fingertips (z -0.4 - 0.17), within 12 cm of its axis (x -0.2, y 1.2).
        bool within = true;
        for (vfx::Sprite const& s : lit.sprites) {
            if (s.kind != vfx::SpriteKind::Point) continue;
            within = within && s.pos.z < -0.1f && s.pos.z > -0.6f && std::fabs(s.pos.x + 0.2f) < 0.12f && std::fabs(s.pos.y - 1.2f) < 0.12f;
        }
        CHECK(within);
        // Faded in from the elbow, not cut there (the owner, 2026-12-02: "it stops at my elbow pretty harshly"): the light on the
        // forearm's first 2.5 cm (z -0.12 to -0.145) is under a tenth of the same length's halfway down it (z -0.275 to -0.30).
        float nearElbow = 0.0f, halfway = 0.0f;
        for (vfx::Sprite const& s : lit.sprites) {
            if (s.kind != vfx::SpriteKind::Point && s.kind != vfx::SpriteKind::Spark) continue;
            if (s.pos.z <= -0.12f && s.pos.z > -0.145f) nearElbow += s.colour.a;
            if (s.pos.z <= -0.275f && s.pos.z > -0.30f) halfway += s.colour.a;
        }
        CHECK(halfway > 1.0f && nearElbow < 0.1f * halfway);
    }
}

// The omni-tool watch on the right arm's shell (2026-12-03): on a forearm of 4 cm radius running from the elbow at z 0 to the wrist
// at z -0.26 (along 0..1, the hand beyond), the arm's back up (+y, `dorsal`): the watch's face on top of the band, its emitter over
// it, its light only round the band and on the side the eye sees, powered up from the face round the arm as the wheel opens.
void TestWatch() {
    std::vector<vfx::ShellPoint> arm;
    constexpr float kRadius = 0.04f, kLength = 0.26f;
    for (int a = 0; a <= 130; ++a) {
        float const along = static_cast<float>(a) / 100.0f;
        for (int k = 0; k < 48; ++k) {
            float const angle = static_cast<float>(k) / 48.0f * 6.2831853f;
            vfx::ShellPoint p;
            p.normal = {std::sin(angle), std::cos(angle), 0.0f};
            p.pos = {p.normal.x * kRadius, p.normal.y * kRadius, -along * kLength};
            p.along = along;
            p.dorsal = static_cast<std::int8_t>(std::lround(127.0f * p.normal.y));
            arm.push_back(p);
        }
    }
    vfx::WatchPlace const place = vfx::WatchPlaceOf(arm.data(), arm.size());
    CHECK(place.valid);
    CHECK(place.back.y > 0.95f && place.axis.z < -0.95f);
    CHECK(place.face.y > 0.035f && -place.face.z / kLength > vfx::kWatchFrom && -place.face.z / kLength < vfx::kWatchTo);
    CHECK(place.emitter.y > place.face.y + 0.008f);

    XrVector3f const above{0.0f, 0.45f, -0.10f};
    vfx::Frame f;
    vfx::WatchLook look;
    std::size_t const lit = vfx::AppendWatch(arm.data(), arm.size(), above, 1.0f, look, f);
    CHECK(lit > 20 && lit == f.sprites.size() && f.lightCount == 1);
    int onArmour = 0;
    for (vfx::Sprite const& sp : f.sprites) {
        if (sp.lights == 0) continue;
        ++onArmour;
        float const along = -sp.pos.z / kLength;
        CHECK(along > vfx::kWatchFrom - 0.05f && along < vfx::kWatchTo + 0.05f);
        CHECK(sp.pos.y > -0.01f);  // the side the eye sees
    }
    CHECK(onArmour > 20);
    // Powering up: a quarter open lights only round the face.
    vfx::Frame partly;
    look.open = 0.25f;
    vfx::AppendWatch(arm.data(), arm.size(), above, 1.0f, look, partly);
    int partlyOn = 0;
    for (vfx::Sprite const& sp : partly.sprites) {
        if (sp.lights == 0) continue;
        ++partlyOn;
        CHECK(sp.pos.y > 0.0f);
    }
    CHECK(partlyOn > 0 && partlyOn < onArmour);
    // Closed: nothing.
    vfx::Frame closed;
    look.open = 0.0f;
    CHECK(vfx::AppendWatch(arm.data(), arm.size(), above, 1.0f, look, closed) == 0 && closed.sprites.empty());
    // No back of the arm known (no `dorsal`): no place, nothing drawn.
    for (vfx::ShellPoint& p : arm) p.dorsal = 0;
    vfx::Frame blind;
    look.open = 1.0f;
    CHECK(!vfx::WatchPlaceOf(arm.data(), arm.size()).valid && vfx::AppendWatch(arm.data(), arm.size(), above, 1.0f, look, blind) == 0);
}

// ME3's omni-blade on the right fist (the owner, 2026-12-03): nothing at no glow; out, every sprite in the omni-blade's palette
// (its orange set on the frame), one light, the blade reaching past the fist along the forearm (about 0.4 m from its root
// behind the wrist), shorter while still coming out; the strike adds sparks past the tip.
void TestOmniBlade() {
    vfx::HandEvent h;
    h.side = 1;
    h.look = vfx::HandLook::OmniBlade;
    h.visible = 1;
    h.wrist = {0.2f, 1.2f, -0.4f};
    h.elbow = {0.2f, 1.2f, -0.12f};  // the forearm along -Z
    h.palm = {-1.0f, 0.0f, 0.0f};
    h.fingers = {0.0f, 0.0f, -1.0f};
    vfx::Frame frame;
    vfx::EvaluateHand(h, 1.0f, vfx::Settings{}, frame);
    CHECK(frame.sprites.empty() && frame.lightCount == 0);
    auto reach = [&](float glow, float flare, vfx::Frame& f) {
        vfx::HandEvent r = h;
        r.glow = glow;
        r.flare = flare;
        f = {};
        vfx::EvaluateHand(r, 1.0f, vfx::Settings{}, f);
        float most = 0.0f;  // how far ahead of the wrist along the forearm
        for (vfx::Sprite const& s : f.sprites) most = std::max(most, h.wrist.z - s.pos.z);
        return most;
    };
    float const full = reach(1.0f, 0.0f, frame);
    CHECK(!frame.sprites.empty() && frame.lightCount == 1);
    CHECK((frame.palettesSet & (1u << vfx::kOmniBladePalette)) != 0);
    bool all = true;
    for (vfx::Sprite const& s : frame.sprites) all = all && s.palette == vfx::kOmniBladePalette;
    CHECK(all);
    vfx::Palette const orange = frame.palettes[vfx::kOmniBladePalette];
    CHECK(orange.bright.r > orange.bright.g && orange.bright.g > orange.bright.b);  // orange, not the biotic blue
    CHECK(full > 0.3f && full < 0.45f);
    vfx::Frame half;
    CHECK(reach(0.2f, 0.0f, half) < full);
    vfx::Frame strike;
    float const struck = reach(1.0f, 1.0f, strike);
    CHECK(strike.sprites.size() > frame.sprites.size() && struck >= full);
    // The biotic look on the right hand stays the biotic aura's (no omni palette).
    vfx::HandEvent b = h;
    b.look = vfx::HandLook::Biotic;
    b.glow = 1.0f;
    vfx::Frame bio;
    vfx::EvaluateHand(b, 1.0f, vfx::Settings{}, bio);
    CHECK(!bio.sprites.empty() && (bio.palettesSet & (1u << vfx::kOmniBladePalette)) == 0);
    // Frame::Reset clears all payload fields and vectors while keeping reserved capacity.
    bio.tunnel = 0.5f;
    bio.streak = 0.7f;
    bio.done = true;
    std::size_t const cap = bio.sprites.capacity();
    bio.Reset();
    CHECK(bio.sprites.empty() && bio.sprites.capacity() == cap && bio.trails.empty() &&
          bio.lightCount == 0 && bio.waveCount == 0 && bio.palettesSet == 0 &&
          bio.tunnel == 0.0f && bio.streak == 0.0f && !bio.done && !bio.shell.visible);
}

}  // namespace

int RunVfxDashTests() {
    TestWatch();
    TestMove();
    TestHand();
    TestOmniBlade();
    TestClock();
    TestStream();
    TestArrowheadAndBurst();
    TestTeleportAndReform();
    TestLookParts();
    TestProjection();
    TestNoBody();
    TestShellMesh();
    return gFailures;
}
