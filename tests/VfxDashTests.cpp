// SPDX-License-Identifier: MIT
// The Biotic Charge dash kit (core/vr/VfxDash, research/86 section 9): its clock on the game's delays, a stream that leaves the
// body and runs along the dash to B, the arrowhead leading it and landing at B, the re-form from behind, the landing ring only
// after the arrowhead lands, a clean end, and the arrowhead's mesh. The checks follow Resonance Blast's own gate (the owner's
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
    CHECK(f.sprites.empty() && !f.shell.visible && !f.ring.visible && !f.done);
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

void TestArrowheadAndRing() {
    vfx::Settings const s;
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
    // The ring: not before the arrowhead lands, then at B, gone after the re-form.
    vfx::Evaluate(Dash(0.44f), s, f);
    CHECK(!f.ring.visible);
    vfx::Evaluate(Dash(0.62f), s, f);
    CHECK(f.ring.visible && f.ring.opacity > 0.5f && Close(Along(f.ring.centre), 12.0f));
    vfx::Evaluate(Dash(0.90f), s, f);
    CHECK(!f.ring.visible);
}

void TestTeleportAndReform() {
    vfx::Settings const s;
    vfx::Frame f;
    // After the teleport the mod's A and B jump back by the dash in tracking space (the player now stands at B): the arrowhead
    // stays at the same place in the world (at B, under the player).
    vfx::Input moved = Dash(0.74f);
    for (XrVector3f* p : {&moved.a, &moved.b, &moved.eyes, &moved.body.head, &moved.body.leftShoulder, &moved.body.leftElbow,
                          &moved.body.leftWrist, &moved.body.rightShoulder, &moved.body.rightElbow, &moved.body.rightWrist}) {
        p->z += 12.0f;
    }
    vfx::Evaluate(moved, s, f);
    CHECK(f.shell.visible && std::fabs(f.shell.tip.z - moved.b.z) < 0.12f * 12.0f);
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
    vfx::Evaluate(Dash(1.81f), s, f);
    CHECK(f.done && f.sprites.empty() && !f.shell.visible && !f.ring.visible);
    vfx::Evaluate(Dash(1.70f), s, f);
    CHECK(Of(f, vfx::SpriteKind::Reform).empty() && !f.shell.visible);
}

// The look's parts (research/86 section 9.6): the corona's wisps on the body, ribbons trailing their heads along the dash, the
// lights where they belong, the pressure waves at A and B, shimmer with no light of its own, and a clean end.
void TestLookParts() {
    vfx::Settings const s;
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
    // The landing: a shockwave and a flash at B.
    vfx::Evaluate(Dash(0.66f), s, f);
    bool waveAtB = false, flashAtB = false;
    for (int k = 0; k < f.waveCount; ++k) {
        vfx::Wave const& w = f.waves[static_cast<std::size_t>(k)];
        waveAtB |= Close(Along(w.centre), 12.0f, 0.05f) && w.normal.y > 0.99f;
    }
    for (int k = 0; k < f.lightCount; ++k) {
        vfx::Light const& l = f.lights[static_cast<std::size_t>(k)];
        flashAtB |= Close(Along(l.pos), 12.0f, 0.05f) && l.colour.b > 1.0f;
    }
    CHECK(waveAtB && flashAtB);
    CHECK(f.lightCount <= vfx::kMaxLights && f.waveCount <= vfx::kMaxWaves);
    // The palette runs from smoke to white-hot.
    vfx::Colour const cold = vfx::Heat(s, 0.0f), hot = vfx::Heat(s, 1.0f);
    CHECK(cold.b < 0.1f && hot.r > 2.0f && hot.b > hot.r);
    // A clean end: nothing lit, nothing rippling.
    vfx::Evaluate(Dash(1.81f), s, f);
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

}  // namespace

int RunVfxDashTests() {
    TestClock();
    TestStream();
    TestArrowheadAndRing();
    TestTeleportAndReform();
    TestLookParts();
    TestNoBody();
    TestShellMesh();
    return gFailures;
}
