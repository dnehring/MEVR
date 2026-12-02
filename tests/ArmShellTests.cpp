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
    points[2].kind = 9;                      // out of range: drawn as "other"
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

} // namespace

int RunArmShellTests() {
    gFailures = 0;
    TestParse();
    TestRefusals();
    TestEdges();
    TestPose();
    TestDots();
    std::printf("arm shell tests: %s (%d failures)\n", gFailures == 0 ? "ok" : "FAILED", gFailures);
    return gFailures;
}
