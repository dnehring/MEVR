// SPDX-License-Identifier: MIT
// Offline tests for the biotic arm's surface (core/vr/ArmShell; research/106 section 9): a file as `mevr-rig shell` writes it
// read back, the refusals (a wrong magic, a truncated file, weights that don't sum to 1, a triangle past the points), the
// wireframe's edges once each, the carriers bound by name, and the points posed: a bone moved and turned carries its points, two
// bones blend, a missing carrier drops out.

#include "core/vr/ArmShell.hpp"
#include "core/vr/VfxDash.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/ArmShellTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace shell = mevr::vr::arm_shell;
namespace ik = mevr::ik;

bool Near(ik::Vec3 a, ik::Vec3 b, double tolerance = 1e-4) {
    return std::abs(a.x - b.x) <= tolerance && std::abs(a.y - b.y) <= tolerance && std::abs(a.z - b.z) <= tolerance;
}

// Writes the builder's format (tools/rig/Shell.cs).
class Writer {
public:
    template <class T>
    void Put(T value) {
        char bytes[sizeof(T)];
        std::memcpy(bytes, &value, sizeof(T));
        out.append(bytes, sizeof(T));
    }
    void Text(std::string const& s) {
        Put(static_cast<std::uint16_t>(s.size()));
        out += s;
    }
    std::string out;
};

struct Inf {
    std::uint16_t carrier;
    float weight;
    float p[3];
    float n[3];
};

// Two carriers (LeftElbow, LeftWrist), three points: one on each bone, one shared half and half; one triangle.
std::string Sample(float sharedWeight = 0.5f, std::uint32_t lastIndex = 2, float otherWeight = -1.0f) {
    if (otherWeight < 0.0f) otherWeight = 1.0f - sharedWeight;
    Writer w;
    w.out = "MEVRSH01";
    w.Put<std::uint32_t>(1);
    w.Put<std::uint32_t>(1234);  // the mesh's vertices
    w.Put<std::uint16_t>(110);   // its bones
    w.Put<std::uint16_t>(2);
    w.Text("LeftElbow");
    w.Text("LeftWrist");
    std::vector<std::vector<Inf>> points = {
        {{0, 1.0f, {10, 0, 0}, {0, 0, 1}}},
        {{1, 1.0f, {0, 5, 0}, {0, 1, 0}}},
        {{0, sharedWeight, {0, 0, 4}, {0, 0, 1}}, {1, otherWeight, {0, 0, 4}, {0, 0, 1}}},
    };
    w.Put<std::uint32_t>(static_cast<std::uint32_t>(points.size()));
    for (auto const& point : points) {
        w.Put<std::uint8_t>(static_cast<std::uint8_t>(point.size()));
        for (Inf const& f : point) {
            w.Put(f.carrier);
            w.Put(f.weight);
            for (float v : f.p) w.Put(v);
            for (float v : f.n) w.Put(v);
        }
    }
    w.Put<std::uint32_t>(1);
    w.Put<std::uint32_t>(0);
    w.Put<std::uint32_t>(1);
    w.Put<std::uint32_t>(lastIndex);
    return w.out;
}

void TestParse() {
    std::string why;
    auto const parsed = shell::Parse(Sample(), &why);
    CHECK(parsed.has_value());
    if (!parsed) {
        std::printf("  why: %s\n", why.c_str());
        return;
    }
    CHECK(parsed->vertices == 1234);
    CHECK(parsed->bones == 110);
    CHECK(parsed->carriers.size() == 2 && parsed->carriers[1] == "LeftWrist");
    CHECK(parsed->Points() == 3);
    CHECK(parsed->influences.size() == 4);
    CHECK(parsed->first.back() == 4);
    CHECK(parsed->triangles.size() == 3);
}

void TestRefusals() {
    std::string bad = Sample();
    bad[3] = 'X';
    CHECK(!shell::Parse(bad).has_value());
    std::string const whole = Sample();
    for (std::size_t cut : {std::size_t{10}, whole.size() / 2, whole.size() - 1}) {
        CHECK(!shell::Parse(whole.substr(0, cut)).has_value());
    }
    CHECK(!shell::Parse(Sample(0.5f, 3)).has_value());  // a triangle past the points
    // Weights 0.7 + 0.3 sum to 1: fine; 0.9 + 0.5 is refused.
    CHECK(shell::Parse(Sample(0.7f)).has_value());
    CHECK(!shell::Parse(Sample(0.9f, 2, 0.5f)).has_value());
}

void TestEdges() {
    auto const parsed = shell::Parse(Sample());
    if (!parsed) return;
    shell::Shell twice = *parsed;
    twice.triangles.insert(twice.triangles.end(), {2, 1, 0});  // the same triangle wound the other way
    auto const edges = shell::Edges(twice);
    CHECK(edges.size() == 3);
    for (auto const& [a, b] : edges) CHECK(a < b);
}

void TestPose() {
    auto const parsed = shell::Parse(Sample());
    if (!parsed) return;
    std::vector<std::string> const names = {"Root", "leftwrist", "LEFTELBOW"};
    std::vector<int> const bound = shell::Bind(*parsed, names);
    CHECK(bound.size() == 2 && bound[0] == 2 && bound[1] == 1);

    // The elbow at (100, 0, 0) unturned; the wrist at (0, 50, 0) turned 90 degrees about Z (X -> Y, Y -> -X).
    std::vector<ik::Transform> pose(3);
    pose[2].translation = {100, 0, 0};
    double const s = std::sqrt(0.5);
    pose[1].rotation = {0, 0, s, s};
    pose[1].translation = {0, 50, 0};
    shell::Posed posed;
    shell::Pose(*parsed, bound, pose, posed);
    CHECK(posed.unbound == 0);
    CHECK(Near(posed.points[0], {110, 0, 0}));
    CHECK(Near(posed.normals[0], {0, 0, 1}));
    CHECK(Near(posed.points[1], {-5, 50, 0}));    // (0, 5, 0) turned to (-5, 0, 0), then moved
    CHECK(Near(posed.normals[1], {-1, 0, 0}));
    CHECK(Near(posed.points[2], {50, 25, 4}));    // half (100, 0, 4), half (0, 50, 4)
    CHECK(Near(posed.normals[2], {0, 0, 1}));

    // A skeleton without the wrist: its point is unbound, the shared one follows the elbow alone.
    std::vector<std::string> const elbowOnly = {"LeftElbow"};
    std::vector<int> const half = shell::Bind(*parsed, elbowOnly);
    std::vector<ik::Transform> one(1);
    one[0].translation = {100, 0, 0};
    shell::Pose(*parsed, half, one, posed);
    CHECK(posed.unbound == 1);
    CHECK(Near(posed.points[2], {100, 0, 4}));
}

// Our renderer's dots (core/vr/VfxDash AppendShell): only the side facing the eye, coloured by part, close-up sprites.
void TestDots() {
    namespace kit = mevr::vr::vfx;
    kit::ShellPoint points[3];
    points[0].pos = {0.0f, 1.0f, -0.4f};
    points[0].normal = {0.0f, 0.0f, 1.0f};   // toward the eye at the origin's height ahead: seen
    points[0].kind = 1;
    points[1].pos = {0.0f, 1.0f, -0.5f};
    points[1].normal = {0.0f, 0.0f, -1.0f};  // away: the far side, left out
    points[2].pos = {0.1f, 1.0f, -0.4f};
    points[2].normal = {0.0f, 1.0f, 0.2f};   // up, leaning toward the eye: seen
    points[2].kind = 3;                      // "other": white
    kit::Frame frame;
    std::size_t const added = kit::AppendShell(points, 3, {0.0f, 1.0f, 0.0f}, frame);
    CHECK(added == 2);
    CHECK(frame.sprites.size() == 2);
    if (frame.sprites.size() == 2) {
        CHECK(frame.sprites[0].kind == kit::SpriteKind::Point && frame.sprites[0].nearOk == 1);
        CHECK(frame.sprites[0].colour.b < 0.5f);   // the wrist's yellow
        CHECK(frame.sprites[1].colour.r > 1.0f && frame.sprites[1].colour.g > 1.0f && frame.sprites[1].colour.b > 1.0f);  // white
    }
    CHECK(kit::AppendShell(nullptr, 5, {}, frame) == 0);
}

// Version 3: the points' attributes, the mesh's chains and the normal map's lines read back, a line's sample placed on the posed
// surface.
void TestVersion3() {
    Writer w;
    w.out = "MEVRSH01";
    w.Put<std::uint32_t>(3);
    w.Put<std::uint32_t>(100);
    w.Put<std::uint16_t>(110);
    w.Put<std::uint16_t>(1);
    w.Text("LeftElbow");
    w.Put<std::uint32_t>(3);
    float const corners[3][3] = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}};
    for (int i = 0; i < 3; ++i) {
        w.Put<std::uint8_t>(1);
        w.Put<std::uint16_t>(0);
        w.Put(1.0f);
        for (float v : corners[i]) w.Put(v);
        w.Put(0.0f), w.Put(0.0f), w.Put(1.0f);
        w.Put(0.25f * static_cast<float>(i));  // along
        w.Put(i == 0 ? 1.0f : 0.0f);           // seam
        w.Put(2.0f + static_cast<float>(i));   // lineDist
    }
    w.Put<std::uint32_t>(1);
    w.Put<std::uint32_t>(0), w.Put<std::uint32_t>(1), w.Put<std::uint32_t>(2);
    w.Put<std::uint32_t>(1);  // one chain in the mesh
    w.Put<std::uint16_t>(2);
    w.Put<std::uint32_t>(0), w.Put<std::uint32_t>(1);
    w.Put<std::uint32_t>(1);  // one line in the normal map, two samples
    w.Put<std::uint16_t>(2);
    w.Put<std::uint32_t>(0), w.Put(0.5f), w.Put(0.5f);
    w.Put<std::uint32_t>(0), w.Put(0.0f), w.Put(0.0f);
    std::string why;
    auto const parsed = shell::Parse(w.out, &why);
    CHECK(parsed.has_value());
    if (!parsed) {
        std::printf("  why: %s\n", why.c_str());
        return;
    }
    CHECK(parsed->version == 3);
    CHECK(parsed->along.size() == 3 && std::abs(parsed->along[2] - 0.5f) < 1e-6f);
    CHECK(parsed->seam.size() == 3 && parsed->seam[0] == 1.0f);
    CHECK(parsed->lineDist.size() == 3 && parsed->lineDist[1] == 3.0f);
    CHECK(parsed->chains.size() == 1 && parsed->chains[0].size() == 2);
    CHECK(parsed->lines.size() == 1 && parsed->lines[0].size() == 2);
    std::vector<int> const bound = {0};
    std::vector<ik::Transform> pose(1);
    pose[0].translation = {100, 0, 0};
    shell::Posed posed;
    shell::Pose(*parsed, bound, pose, posed);
    ik::Vec3 at, n;
    CHECK(shell::PlaceSample(*parsed, posed, parsed->lines[0][0], at, n));
    CHECK(Near(at, {105, 0, 0}));  // half the first corner (0, 0, 0), half the second (10, 0, 0), moved by the bone
    CHECK(Near(n, {0, 0, 1}));
    CHECK(shell::PlaceSample(*parsed, posed, parsed->lines[0][1], at, n) && Near(at, {100, 10, 0}));  // all the third corner
    // A sample in a triangle past the shell's is refused.
    shell::Shell broken = *parsed;
    broken.lines[0][0].triangle = 5;
    CHECK(!shell::PlaceSample(broken, posed, broken.lines[0][0], at, n));
    // A version the reader doesn't know.
    std::string bad = w.out;
    bad[8] = 4;
    CHECK(!shell::Parse(bad).has_value());
}

// The skin's channels (core/vr/VfxDash AppendArmSkin): a line facing the eye becomes even ribbons and sparks; one facing away
// draws nothing; the fit check's mode or the layer off draws nothing.
void TestChannels() {
    namespace kit = mevr::vr::vfx;
    std::vector<kit::ShellPoint> points;
    auto line = [&](float z, float nz) {
        for (int i = 0; i < 6; ++i) {
            kit::ShellPoint p;
            p.pos = {0.02f * static_cast<float>(i), 1.0f, z};
            p.normal = {0.0f, 0.0f, nz};
            p.kind = static_cast<std::uint8_t>(kit::kShellLine | (i == 0 ? kit::kShellLineStart : 0));
            p.along = 0.5f;  // mid forearm (the elbow's end fades out)
            points.push_back(p);
        }
    };
    kit::ShellPoint surface;
    surface.pos = {0.0f, 1.0f, -0.4f};
    surface.normal = {0.0f, 0.0f, 1.0f};
    surface.along = 0.5f;
    points.push_back(surface);
    line(-0.4f, 1.0f);  // faces the eye at the origin's height
    kit::Settings settings;
    kit::ArmShellHeader header;
    header.mode = 1;
    header.layers = kit::kSkinChannels;
    kit::Frame frame;
    std::size_t const added = kit::AppendArmSkin(header, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 1.0f, settings, frame);
    CHECK(added > 0);
    CHECK(!frame.trails.empty());
    bool even = !frame.trails.empty();
    bool billows = false;
    for (auto const& t : frame.trails) {
        even = even && t.even == 1 && t.nearOk == 1 && t.opacity > 0.0f;
        billows = billows || (t.soft == 1 && t.billow == 1 && t.along[7] > t.along[0]);  // the light's cloud drifts toward the hand
    }
    CHECK(even);
    CHECK(billows);
    std::size_t const facing = frame.trails.size();
    points.clear();
    points.push_back(surface);
    line(-0.4f, -1.0f);  // faces away: the far side
    kit::Frame away;
    kit::AppendArmSkin(header, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 1.0f, settings, away);
    CHECK(away.trails.empty() && away.sprites.empty());
    CHECK(facing >= 2);
    // The same line at the elbow's end (where the shell is cut) fades out: nothing drawn.
    points.clear();
    points.push_back(surface);
    line(-0.4f, 1.0f);
    for (auto& p : points) p.along = 0.0f;
    kit::Frame elbow;
    kit::AppendArmSkin(header, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 1.0f, settings, elbow);
    bool dark = true;
    for (auto const& t : elbow.trails) {
        for (float const k : t.shade) dark = dark && t.opacity * k <= 1e-6f;
    }
    CHECK(dark);
    // A shell that reaches the shoulder (a point of it at -1): the elbow is lit, the shoulder's end fades out, and the colour runs
    // through the zones (each ribbon coloured by its points' zone coordinate).
    auto lit = [&](float along) {
        points.clear();
        kit::ShellPoint shoulder = surface;
        shoulder.along = -1.0f;
        points.push_back(shoulder);
        line(-0.4f, 1.0f);
        for (std::size_t i = 1; i < points.size(); ++i) points[i].along = along;
        kit::Frame f;
        kit::AppendArmSkin(header, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 1.0f, settings, f);
        float most = 0.0f;
        bool zoned = !f.trails.empty();
        for (auto const& t : f.trails) {
            zoned = zoned && t.zoned == 1;
            for (float const k : t.shade) most = std::max(most, t.opacity * k);
        }
        CHECK(f.trails.empty() || zoned);
        return most;
    };
    CHECK(lit(0.0f) > 0.01f);
    CHECK(lit(-0.98f) <= 1e-6f);
    // Stage 4's badges, placed as the badges concept places them: two powers make the forearm's column (three or fewer all there),
    // round the arm a third of the way from the elbow, the second row a step further toward the wrist; each lying on the armour
    // with its +x along the arm, its icon, fill and count as sent. The arm here: a flat patch facing the eye, running up (+y).
    {
        points.clear();
        for (int a = 0; a <= 50; ++a) {
            for (int x = -10; x <= 10; ++x) {
                kit::ShellPoint p = surface;
                p.along = 0.02f * static_cast<float>(a);
                p.pos = {0.005f * static_cast<float>(x), 1.0f + 0.26f * p.along, -0.4f};
                points.push_back(p);
            }
        }
        line(-0.4f, 1.0f);
        kit::ArmShellHeader bands = header;
        bands.layers = static_cast<std::uint8_t>(kit::kSkinChannels | kit::kSkinBands);
        bands.meters = 2;
        bands.fill[0] = 0.4f;
        bands.fill[1] = 1.0f;
        bands.icon[0] = 1022;
        bands.icon[1] = 1024;
        bands.seconds[0] = 3.5f;
        kit::Frame f;
        kit::AppendArmSkin(bands, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 1.0f, settings, f);
        CHECK(f.emblemCount == 2);
        CHECK(f.emblemCount < 2 || (f.emblems[0].icon == 1022 && f.emblems[0].fill > 0.39f && f.emblems[0].fill < 0.41f &&
                                    f.emblems[0].seconds > 3.4f && f.emblems[0].alpha > 0.5f && f.emblems[1].icon == 1024));
        if (f.emblemCount == 2) {
            kit::Emblem const& first = f.emblems[0];
            kit::Emblem const& second = f.emblems[1];
            CHECK(std::abs(first.pos.x) < 0.006f && std::abs(second.pos.x) < 0.006f);  // in one line down the arm's middle ...
            CHECK(first.pos.y > 1.0f + 0.26f * 0.9f);                                   // ... from its hand's end (no hand here: the wrist)
            CHECK(first.pos.y - second.pos.y > 0.045f && first.pos.y - second.pos.y < 0.055f);  // 5 cm apart toward the elbow
            CHECK(first.normal.z > 0.99f && first.right.x > 0.99f);         // parallel to the armour, reading across the arm
            CHECK(first.pos.z > -0.4f && first.pos.z < -0.395f);            // its light on the armour ...
            CHECK(first.hover > 0.005f && first.hover < 0.02f);             // ... the badge a centimetre over it
            CHECK(first.size > 0.035f && first.size < 0.045f && first.curve < 1.0f);  // 2.6 cm tall; a flat plate doesn't bend it
        }
        // The badges alone (the veins off, to judge the placement): no ribbon, no sprite.
        kit::ArmShellHeader alone = bands;
        alone.layers = kit::kSkinBands;
        kit::Frame g;
        kit::AppendArmSkin(alone, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 1.0f, settings, g);
        CHECK(g.emblemCount == 2 && g.trails.empty() && g.sprites.empty());
        CHECK(f.emblemCount < 1 || f.emblems[0].palette == 0);  // the biotic badges: the arm's zones
        // The Tech tile's powers (kShellTech): the game's omni-tool is on the arm, so the same badges alone, in its orange
        // (kTechPalette), whatever the layers ask for (no strands, no mist).
        kit::ArmShellHeader tech = bands;
        tech.layers = static_cast<std::uint8_t>(kit::kSkinSwirl | kit::kSkinBands);
        tech.flags = static_cast<std::uint8_t>(tech.flags | kit::kShellTech);
        kit::Frame o;
        kit::AppendArmSkin(tech, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 1.0f, settings, o);
        CHECK(o.emblemCount == 2 && o.trails.empty() && o.sprites.empty());
        CHECK(o.emblemCount < 2 || (o.emblems[0].palette == kit::kTechPalette && o.emblems[1].palette == kit::kTechPalette &&
                                    o.emblems[0].seconds > 3.4f && o.emblems[1].icon == 1024));
        kit::Palette const& orange = o.palettes[static_cast<std::size_t>(kit::kTechPalette)];
        CHECK((o.palettesSet & (1u << kit::kTechPalette)) != 0 && orange.bright.r > 2.0f * orange.bright.b);
        // The gestures' marks (the owner, 2026-12-20; animated 2026-12-21): a head tracing each motion beside its badge, a tail
        // behind it: a lift's rising (its head a ring, two halves), a fist push's level (its head a filled dot); nothing while the
        // loop rests; a ready power's brighter than a cooling one's.
        kit::ArmShellHeader marked = alone;
        marked.gesture[0] = 1;  // lift (cooling: fill 0.4)
        marked.gesture[1] = 7;  // fistpush (ready)
        auto marksAt = [&](float u) {
            kit::Frame f2;
            kit::AppendArmSkin(marked, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, u * kit::kMarkTravelS, settings, f2);
            return f2;
        };
        kit::Frame const early = marksAt(0.4f), late = marksAt(0.6f);
        CHECK(early.emblemCount == 2 && early.trails.size() == 10);  // lift: tail, a ring (two halves); fist push: tail, three rings
        if (early.emblemCount == 2 && early.trails.size() == 10 && late.trails.size() == 10) {
            CHECK(early.emblems[0].gesture == 1 && early.emblems[1].gesture == 7);
            kit::Trail const& liftTail = early.trails[0];
            CHECK(late.trails[0].points[0].y > liftTail.points[0].y + 0.002f);                   // the lift's head rises
            CHECK(liftTail.points[0].y > liftTail.points[7].y);                                   // its tail below it
            kit::Trail const& punchTail = early.trails[3];
            CHECK(std::abs(late.trails[3].points[0].y - punchTail.points[0].y) < 1e-4f);          // the punch's level ...
            CHECK(std::hypot(late.trails[3].points[0].x - punchTail.points[0].x, late.trails[3].points[0].z - punchTail.points[0].z) > 0.002f);  // ... and travels
            CHECK(early.trails[1].even == 1 && early.trails[4].even == 1 && early.trails[9].even == 1);  // the heads: rings
            float const half = early.emblems[0].size * 0.5f;
            CHECK(std::abs(liftTail.points[0].x - early.emblems[0].pos.x) > half);                // beside the badge
            CHECK(liftTail.opacity < punchTail.opacity && liftTail.opacity > 0.0f && liftTail.zoned == 1);
        }
        CHECK(marksAt(1.5f).trails.empty());  // resting between traces
        kit::ArmShellHeader techMarked = marked;
        techMarked.flags = static_cast<std::uint8_t>(techMarked.flags | kit::kShellTech);
        kit::Frame tm;
        kit::AppendArmSkin(techMarked, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 0.4f * kit::kMarkTravelS, settings, tm);
        CHECK(tm.trails.size() == 10 && tm.trails[0].palette == kit::kTechPalette && tm.trails[0].zoned == 0);
    }
    // The marks' shapes, the trace's loop, and the header's two sizes (v59 and v58's; HostServices v59).
    {
        CHECK(kit::ArmGestureMark(0).head == kit::MarkHead::None && kit::ArmGestureMark(10).head == kit::MarkHead::None);
        CHECK(kit::ArmGestureMark(1).way == kit::MarkWay::Up && kit::ArmGestureMark(5).way == kit::MarkWay::Down);
        CHECK(kit::ArmGestureMark(2).way == kit::MarkWay::Away && kit::ArmGestureMark(3).way == kit::MarkWay::Toward);
        CHECK(kit::ArmGestureMark(4).head == kit::MarkHead::Open && kit::ArmGestureMark(4).way == kit::MarkWay::None);
        for (std::uint8_t g = 1; g <= 5; ++g) CHECK(kit::ArmGestureMark(g).head == kit::MarkHead::Open);
        for (std::uint8_t g = 6; g <= 9; ++g) CHECK(kit::ArmGestureMark(g).head == kit::MarkHead::Fist);
        CHECK(kit::ArmGestureMark(6).way == kit::ArmGestureMark(1).way && kit::ArmGestureMark(9).way == kit::ArmGestureMark(5).way);
        CHECK(kit::MarkTravel(0.0f) == 0.0f && kit::MarkTravel(kit::kMarkTravelS * 0.5f) > 0.49f);
        CHECK(kit::MarkTravel(kit::kMarkTravelS + 0.05f) < 0.0f && kit::MarkTravel(kit::kMarkPeriodS + 0.1f) > 0.0f);
        kit::ArmShellHeader sent;
        sent.meters = 3;
        sent.gesture[0] = 4;
        kit::ArmShellHeader read;
        CHECK(kit::ReadArmShellHeader(sent, read) && read.meters == 3 && read.gesture[0] == 4);
        sent.size = kit::kArmShellHeaderV2;  // an older mod's: no gestures, the rest kept
        CHECK(kit::ReadArmShellHeader(sent, read) && read.size == sizeof(kit::ArmShellHeader) && read.meters == 3 && read.gesture[0] == 0);
        sent.size = kit::kArmShellHeaderV1;
        CHECK(!kit::ReadArmShellHeader(sent, read));
    }
    // v2's energy (kSkinSwirl): strands round a round arm (4 cm across, running up +y in front of the eye), just off its surface, the
    // far side dark (no depth on ME1).
    {
        points.clear();
        for (int a = 0; a <= 60; ++a) {
            for (int k = 0; k < 24; ++k) {
                float const angle = 6.2831853f * static_cast<float>(k) / 24.0f;
                kit::ShellPoint p;
                p.along = 1.3f * static_cast<float>(a) / 60.0f;
                p.normal = {std::sin(angle), 0.0f, std::cos(angle)};
                p.pos = {0.04f * p.normal.x, 1.0f + 0.26f * p.along, -0.4f + 0.04f * p.normal.z};
                points.push_back(p);
            }
        }
        kit::ArmShellHeader swirl = header;
        swirl.layers = kit::kSkinSwirl;
        kit::Frame f;
        kit::AppendArmSkin(swirl, points.data(), points.size(), {0.0f, 1.1f, 0.0f}, 1.0f, settings, f);
        CHECK(f.trails.size() >= 8);
        // The strands and arcs hug the armour; the mist (round 5: billowing bands) rolls a few centimetres further out and keeps a
        // faint far side (its volume); the weave blooms fully (its soft diffusion, the owner 2026-12-02), the mist only in part (so
        // it doesn't smother that).
        bool hugs = !f.trails.empty(), farDark = true, mistNear = true, mist = false, bloomRight = true;
        float rmin = 1e9f, rmax = 0.0f;
        for (auto const& tr : f.trails) {
            mist = mist || tr.billow != 0;
            if (tr.billow == 0 && tr.width > 0.0015f && tr.width < 0.004f) bloomRight = bloomRight && tr.bloom >= 1.0f;  // strand halos
            if (tr.billow != 0) bloomRight = bloomRight && tr.bloom > 0.1f && tr.bloom < 0.75f;  // the mist
            for (int q = 0; q < kit::kTrailPoints; ++q) {
                XrVector3f const p = tr.points[static_cast<std::size_t>(q)];
                float const r = std::sqrt(p.x * p.x + (p.z + 0.4f) * (p.z + 0.4f));
                float const seen = tr.opacity * tr.shade[static_cast<std::size_t>(q)];
                if (tr.billow != 0) {
                    mistNear = mistNear && r > 0.045f && r < 0.08f;
                    if (p.z < -0.43f) farDark = farDark && seen < 0.12f;
                    continue;
                }
                rmin = std::min(rmin, r), rmax = std::max(rmax, r);
                hugs = hugs && r > 0.0405f && r < 0.065f;  // off the armour, never more than a couple of centimetres
                if (p.z < -0.43f) farDark = farDark && seen < 0.02f;
            }
        }
        CHECK(hugs);
        if (!hugs) std::printf("  the strands from %.4f to %.4f m off the axis (the arm 0.04)\n", rmin, rmax);
        CHECK(farDark);
        CHECK(mist && mistNear);
        CHECK(bloomRight);
        // The mist rolls: the same band a third of a second later has moved round the arm.
        kit::Frame later;
        kit::AppendArmSkin(swirl, points.data(), points.size(), {0.0f, 1.1f, 0.0f}, 1.33f, settings, later);
        CHECK(later.trails.size() != f.trails.size() || std::memcmp(&later.trails[0].points[0], &f.trails[0].points[0], sizeof(XrVector3f)) != 0);
    }
    kit::Frame none;
    header.mode = 0;
    CHECK(kit::AppendArmSkin(header, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 1.0f, settings, none) == 0);
    header.mode = 1;
    header.layers = 0;
    CHECK(kit::AppendArmSkin(header, points.data(), points.size(), {0.0f, 1.0f, 0.0f}, 1.0f, settings, none) == 0);
}

} // namespace

int RunArmShellTests() {
    gFailures = 0;
    TestParse();
    TestRefusals();
    TestEdges();
    TestPose();
    TestDots();
    TestVersion3();
    TestChannels();
    std::printf("arm shell tests: %s (%d failures)\n", gFailures == 0 ? "ok" : "FAILED", gFailures);
    return gFailures;
}
