// SPDX-License-Identifier: MIT
// The bolt kit (core/vr/VfxBolt, research/86 shape A and section 10): the charge at the palm, the release's fan opening beyond
// the hand, the comet at the game's projectile when it is seen (else on the straight way to the target), Pull's tether from
// the palm, the burst at the target and smaller when it is near, nothing in the face at any moment, and a clean end.

#include "core/vr/VfxBolt.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/VfxBoltTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace vfx = mevr::vr::vfx;
namespace bolt = mevr::vr::vfx::bolt;

float Dot(XrVector3f a, XrVector3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
XrVector3f Sub(XrVector3f a, XrVector3f b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Length(XrVector3f a) { return std::sqrt(Dot(a, a)); }

XrVector3f const kEyes{0.0f, 1.65f, 0.0f};
XrVector3f const kPalm{-0.20f, 1.50f, -0.45f};

bolt::Event Make(bolt::Kind kind, float t, XrVector3f target = {0.0f, 1.2f, -10.0f}) {
    bolt::Event e;
    e.active = 1;
    e.serial = 7;
    e.kind = static_cast<std::uint8_t>(kind);
    e.gameSeconds = t;
    e.releaseS = 0.30f;
    e.speedMS = 40.0f;
    e.palm = kPalm;
    e.palmOut = {0.0f, 0.0f, -1.0f};
    e.target = target;
    e.holdS = kind == bolt::Kind::Pull ? 2.0f : 0.0f;
    return e;
}

vfx::Frame Run(bolt::Event const& e, XrVector3f eyes = kEyes) {
    vfx::Frame f;
    bolt::Evaluate(e, 0.0f, eyes, vfx::Settings{}, bolt::Look{}, f);
    return f;
}

float NearestToEyes(vfx::Frame const& f, XrVector3f eyes) {
    float d = 1e9f;
    for (auto const& sp : f.sprites) d = std::min(d, Length(Sub(sp.pos, eyes)));
    for (auto const& tr : f.trails)
        for (auto const& p : tr.points) d = std::min(d, Length(Sub(p, eyes)));
    return d;
}

void TestTimeline() {
    bolt::Event const e = Make(bolt::Kind::Throw, 0.0f);
    bolt::Timeline const tl = bolt::TimelineOf(e);
    float const distance = Length(Sub(e.target, e.palm));
    CHECK(std::fabs(tl.release - 0.30f) < 1e-4f);
    CHECK(std::fabs(tl.arrive - (0.30f + distance / 40.0f)) < 1e-3f);
    CHECK(tl.end >= tl.arrive + 0.6f - 1e-4f);
    bolt::Event seen = e;
    seen.impactS = 0.70f;  // the mod saw the hit
    CHECK(std::fabs(bolt::TimelineOf(seen).arrive - 0.70f) < 1e-4f);
    bolt::Event pull = Make(bolt::Kind::Pull, 0.0f);
    CHECK(bolt::TimelineOf(pull).end >= bolt::TimelineOf(pull).arrive + 2.0f);
}

void TestChargeAtThePalm() {
    for (float t : {0.05f, 0.15f, 0.28f}) {
        vfx::Frame const f = Run(Make(bolt::Kind::Throw, t));
        CHECK(!f.sprites.empty());
        for (auto const& sp : f.sprites) {
            CHECK(Length(Sub(sp.pos, kPalm)) < 0.20f);
            CHECK(sp.size <= 0.15f * 2.4f + 1e-4f);  // the orb (and its halo) stays hand-sized
        }
    }
}

void TestFanBeyondTheHand() {
    vfx::Frame const f = Run(Make(bolt::Kind::Throw, 0.36f));
    int shards = 0;
    for (auto const& sp : f.sprites) {
        if (sp.kind != vfx::SpriteKind::Shard) continue;
        ++shards;
        CHECK(Length(Sub(sp.pos, kPalm)) >= 0.29f);
        CHECK(Dot(Sub(sp.pos, kPalm), XrVector3f{0.0f, 0.0f, -1.0f}) > 0.0f);  // forward, never back toward the eyes
    }
    CHECK(shards > 10);
}

void TestCometRidesTheProjectile() {
    bolt::Event e = Make(bolt::Kind::Throw, 0.40f);
    e.haveProjectile = 1;
    e.projectile = {0.3f, 1.4f, -4.0f};
    vfx::Frame const f = Run(e);
    // The hottest, largest spark is the core, at the projectile.
    bool found = false;
    for (auto const& sp : f.sprites) {
        if (sp.kind == vfx::SpriteKind::Spark && std::fabs(sp.size - bolt::Look{}.cometCoreM) < 1e-4f) {
            found = Length(Sub(sp.pos, e.projectile)) < 1e-3f;
        }
    }
    CHECK(found);
    // Unseen: on the straight way, the right share of it.
    bolt::Event unseen = Make(bolt::Kind::Throw, 0.40f);
    bolt::Timeline const tl = bolt::TimelineOf(unseen);
    XrVector3f const head = bolt::HeadAt(unseen, tl, 0.40f);
    float const u = (0.40f - tl.release) / (tl.arrive - tl.release);
    CHECK(std::fabs(Length(Sub(head, kPalm)) - u * Length(Sub(unseen.target, kPalm))) < 1e-3f);
}

void TestPullTether() {
    vfx::Frame const f = Run(Make(bolt::Kind::Pull, 0.40f));
    int fromPalm = 0;
    for (auto const& tr : f.trails) {
        if (Length(Sub(tr.points[0], kPalm)) < 0.05f) ++fromPalm;  // the ribbon's wide end at the palm's orb
    }
    CHECK(fromPalm >= 3);
    // Held: wisps at the target while it floats.
    bolt::Event held = Make(bolt::Kind::Pull, 0.0f);
    held.gameSeconds = bolt::TimelineOf(held).arrive + 1.0f;
    vfx::Frame const h = Run(held);
    int atTarget = 0;
    for (auto const& sp : h.sprites) {
        if (Length(Sub(sp.pos, held.target)) < 1.0f) ++atTarget;
    }
    CHECK(atTarget > 5);
}

void TestNothingInTheFace() {
    // A target straight ahead, one beside the head (a bolt flying past the face) and one behind the palm (back through it).
    XrVector3f const targets[] = {{0.0f, 1.2f, -10.0f}, {0.05f, 1.65f, 0.6f}, {-0.1f, 1.7f, 2.0f}, {0.0f, 1.6f, -1.0f}};
    for (XrVector3f const& target : targets) {
        for (int kind = 0; kind < 3; ++kind) {
            for (float t = 0.0f; t < 3.0f; t += 0.02f) {
                vfx::Frame const f = Run(Make(static_cast<bolt::Kind>(kind), t, target));
                CHECK(NearestToEyes(f, kEyes) > 0.20f);
                for (auto const& sp : f.sprites) {
                    CHECK(sp.size <= 0.45f * Length(Sub(sp.pos, kEyes)) + 1e-4f);
                }
            }
        }
    }
}

void TestNearImpactIsSmaller() {
    auto biggest = [](XrVector3f target) {
        bolt::Event e = Make(bolt::Kind::Throw, 0.0f, target);
        e.gameSeconds = bolt::TimelineOf(e).arrive + 0.06f;
        vfx::Frame const f = Run(e);
        float size = 0.0f;
        for (auto const& sp : f.sprites) size = std::max(size, sp.size);
        return size;
    };
    CHECK(biggest({0.0f, 1.2f, -10.0f}) > 0.5f);
    CHECK(biggest({0.0f, 1.4f, -1.5f}) < 0.5f);
}

void TestKindOfPower() {
    bolt::Kind k = bolt::Kind::Warp;
    float hold = -1.0f;
    CHECK(bolt::KindOfPower("Throw", &k, &hold) && k == bolt::Kind::Throw && hold == 0.0f);
    CHECK(bolt::KindOfPower("pull", &k, &hold) && k == bolt::Kind::Pull && hold > 1.0f);
    CHECK(bolt::KindOfPower("Lift", &k, &hold) && k == bolt::Kind::Pull && hold > 1.0f);
    CHECK(bolt::KindOfPower("Lash", &k, &hold) && k == bolt::Kind::Pull && hold == 0.0f);
    CHECK(bolt::KindOfPower("Singularity", &k, nullptr) && k == bolt::Kind::Warp);
    CHECK(bolt::KindOfPower("FLARE", &k, nullptr) && k == bolt::Kind::Warp);
    CHECK(!bolt::KindOfPower("Warp Ammo", &k, nullptr));
    CHECK(!bolt::KindOfPower("Stasis", &k, nullptr));
    CHECK(!bolt::KindOfPower("", &k, nullptr));
    // [Vfx] boltPowers (the owner, 2026-11-25: the throw kind only by default).
    CHECK(bolt::KindsFromList("") == bolt::kDefaultBoltKinds);
    CHECK(bolt::Flies(bolt::KindsFromList("throw"), bolt::Kind::Throw) && !bolt::Flies(bolt::KindsFromList("throw"), bolt::Kind::Warp));
    CHECK(!bolt::Flies(bolt::kDefaultBoltKinds, bolt::Kind::Pull) && !bolt::Flies(bolt::kDefaultBoltKinds, bolt::Kind::Warp));
    CHECK(bolt::KindsFromList("Throw, Warp") == ((1u << 0) | (1u << 2)));
    CHECK(bolt::KindsFromList("all") == 0x7u && bolt::KindsFromList("throw pull;warp") == 0x7u);
    CHECK(bolt::KindsFromList("none") == 0u);
    CHECK(bolt::KindsFromList("nonsense") == bolt::kDefaultBoltKinds);
}

void TestPalettesTagged() {
    // A bolt's sprites and ribbons carry its kind's palette, and the frame holds it (the dash and the hand keep palette 0).
    for (int kind = 0; kind < 3; ++kind) {
        vfx::Frame f;
        f.sprites.push_back({});
        bolt::Evaluate(Make(static_cast<bolt::Kind>(kind), 0.45f), 0.0f, kEyes, vfx::Settings{}, bolt::Look{}, f);
        CHECK(f.sprites.size() > 1);
        CHECK(f.sprites[0].palette == 0);
        bool tagged = true;
        for (std::size_t i = 1; i < f.sprites.size(); ++i) tagged = tagged && f.sprites[i].palette == 1 + kind;
        for (auto const& tr : f.trails) tagged = tagged && tr.palette == 1 + kind;
        CHECK(tagged);
        CHECK((f.palettesSet & (1u << (1 + kind))) != 0);
    }
    // Pull's palette differs from the dash's; Throw's is the dash's.
    vfx::Frame f;
    bolt::Evaluate(Make(bolt::Kind::Pull, 0.45f), 0.0f, kEyes, vfx::Settings{}, bolt::Look{}, f);
    CHECK(f.palettes[2].bright.g != vfx::Settings{}.bright.g);
}

void TestCleanEnd() {
    bolt::Event e = Make(bolt::Kind::Warp, 0.0f);
    e.gameSeconds = bolt::TimelineOf(e).end + 0.01f;
    vfx::Frame const f = Run(e);
    CHECK(f.sprites.empty() && f.trails.empty() && f.lightCount == 0 && f.waveCount == 0);
    bolt::Event off = Make(bolt::Kind::Throw, 0.4f);
    off.active = 0;
    CHECK(Run(off).sprites.empty());
    bolt::Event wrongSize = Make(bolt::Kind::Throw, 0.4f);
    wrongSize.size = 4;
    CHECK(Run(wrongSize).sprites.empty());
}

// A curved way round cover (core/vr/PowerArc, research/86 section 10.10): the comet flies the curve when no projectile is seen,
// its tail lies back along the curve, Pull's tether follows it, and the burst opens along the way it arrived.
void TestCurvedWay() {
    bolt::Event e = Make(bolt::Kind::Pull, 0.0f);
    e.curved = 1;
    e.bend = {3.0f, 1.3f, -5.0f};  // a swing 1.5 m to the right at the middle
    float const chord = Length(Sub(e.target, e.palm));
    CHECK(bolt::PathLength(e) > chord + 0.2f);
    bolt::Timeline const tl = bolt::TimelineOf(e);
    CHECK(tl.arrive > 0.30f + chord / 40.0f);  // the curve is longer
    float const mid = 0.5f * (tl.release + tl.arrive);
    XrVector3f const head = bolt::HeadAt(e, tl, mid);
    CHECK(head.x > 1.0f);                       // off the straight line (x -0.2 .. 0), to the right
    CHECK(Length(Sub(head, bolt::PathAt(e, 0.5f))) < 0.05f);
    e.gameSeconds = mid;
    vfx::Frame const f = Run(e);
    CHECK(!f.trails.empty());
    // Every tail and tether point lies near the curve (its twist and the tether's wave are a few cm).
    float worst = 0.0f;
    for (auto const& tr : f.trails) {
        for (auto const& p : tr.points) {
            float nearest = 1e9f;
            for (int i = 0; i <= 200; ++i) nearest = std::min(nearest, Length(Sub(bolt::PathAt(e, i / 200.0f), p)));
            worst = std::max(worst, nearest);
        }
    }
    CHECK(worst < 0.12f);
    // The burst: on the side it came from (from the bend), not the palm's: its core 0.5 m back along the way it arrived.
    bolt::Event hit = e;
    hit.gameSeconds = tl.arrive + 0.05f;
    vfx::Frame const b = Run(hit);
    XrVector3f const in = Sub(e.target, e.bend);
    float const inLength = Length(in);
    XrVector3f const struck{e.target.x - in.x / inLength * 0.5f, e.target.y - in.y / inLength * 0.5f, e.target.z - in.z / inLength * 0.5f};
    bool core = false;
    for (auto const& sp : b.sprites) {
        core = core || (sp.kind == vfx::SpriteKind::Spark && Length(Sub(sp.pos, struck)) < 1e-3f);
    }
    CHECK(core);
    CHECK(struck.x > e.target.x + 0.2f);
}

}  // namespace

int RunVfxBoltTests() {
    TestTimeline();
    TestChargeAtThePalm();
    TestFanBeyondTheHand();
    TestCometRidesTheProjectile();
    TestPullTether();
    TestNothingInTheFace();
    TestNearImpactIsSmaller();
    TestCleanEnd();
    TestKindOfPower();
    TestPalettesTagged();
    TestCurvedWay();
    std::printf("vfx bolt tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
