// SPDX-License-Identifier: MIT
// Offline tests for the hands' collision shapes fitted to each character's model (core/ik/ContactShapes, research/104): the file's
// parser (and everything it must refuse), the mesh lookup, binding the carrier bones to a live skeleton, and placing the capsules
// of the bones near the hand with the bone's pose, the request's scale and the cull.

#include "core/ik/ContactShapes.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/ContactShapesTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace ik = mevr::ik;
namespace cs = mevr::ik::contact_shapes;
namespace hc = mevr::ik::hand_contact;

bool Near(double a, double b, double eps = 1e-5) { return std::abs(a - b) <= eps; }
bool Near(ik::Vec3 a, ik::Vec3 b, double eps = 1e-5) { return Near(a.x, b.x, eps) && Near(a.y, b.y, eps) && Near(a.z, b.z, eps); }

// The builder's file, written the way ContactFit.RunAll writes it.
struct Writer {
    std::string bytes;
    template <class T>
    void Put(T v) { bytes.append(reinterpret_cast<char const*>(&v), sizeof v); }
    void Text(std::string const& s) { Put<std::uint16_t>(static_cast<std::uint16_t>(s.size())); bytes += s; }
};

struct ShapeSpec {
    std::uint16_t carrier;
    float a[3];
    float b[3];
    float r;
};
struct MeshSpec {
    std::string name;
    std::uint32_t vertices;
    std::uint16_t bones;
    std::vector<std::string> carriers;
    std::vector<ShapeSpec> shapes;
};

std::string Build(std::vector<MeshSpec> const& meshes, std::uint32_t version = 1, std::string const& magic = "MEVRCS01") {
    Writer w;
    w.bytes = magic;
    w.Put<std::uint32_t>(version);
    w.Put<std::uint64_t>(0x1234);
    w.Put<std::uint32_t>(static_cast<std::uint32_t>(meshes.size()));
    for (MeshSpec const& m : meshes) {
        w.Text(m.name);
        w.Put<std::uint32_t>(m.vertices);
        w.Put<std::uint16_t>(m.bones);
        w.Put<std::uint16_t>(static_cast<std::uint16_t>(m.carriers.size()));
        for (std::string const& c : m.carriers) {
            w.Text(c);
        }
        w.Put<std::uint32_t>(static_cast<std::uint32_t>(m.shapes.size()));
        for (ShapeSpec const& s : m.shapes) {
            w.Put<std::uint16_t>(s.carrier);
            for (float f : s.a) w.Put<float>(f);
            for (float f : s.b) w.Put<float>(f);
            w.Put<float>(s.r);
        }
    }
    return w.bytes;
}

MeshSpec Krogan() {
    // Three carriers: the chest (two shapes, given out of order), an arm with no shapes, a head with one.
    return {"KRO_ARM_CTHb_MDL", 7932, 123, {"Chest2", "RightElbow", "Head"},
            {{2, {0, 0, 5}, {0, 0, 5}, 9.0f}, {0, {10, 0, 0}, {10, 0, 20}, 8.0f}, {0, {-10, 0, 0}, {-10, 0, 20}, 8.0f}}};
}

void Parse() {
    std::string why;
    auto const f = cs::File::Parse(Build({Krogan(), {"HMF_ARM_FBDd_MDL", 13556, 110, {"Chest2"}, {{0, {0, 6, 0}, {0, 6, 10}, 7.0f}}}}), &why);
    CHECK(f && f->MeshCount() == 2 && f->ShapeCount() == 4 && f->Stamp() == 0x1234);
    cs::MeshShapes const* k = f ? f->Find("KRO_ARM_CTHb_MDL", 123) : nullptr;
    CHECK(k != nullptr && k->vertices == 7932 && k->carriers.size() == 3 && k->shapes.size() == 3);
    // Grouped by carrier: carrier 0's two shapes, carrier 1's none, carrier 2's one.
    CHECK(k != nullptr && k->first.size() == 4 && k->first[0] == 0 && k->first[1] == 2 && k->first[2] == 2 && k->first[3] == 3);
    CHECK(k != nullptr && k->shapes[0].carrier == 0 && k->shapes[1].carrier == 0 && k->shapes[2].carrier == 2);
    CHECK(k != nullptr && Near(k->extent[0], std::sqrt(500.0) + 8.0) && Near(k->extent[1], 0.0) && Near(k->extent[2], 14.0));  // |(10,0,20)| + 8, |(0,0,5)| + 9
    // Lookup: case-insensitive, the bone count must agree, a vertex count prefers its own.
    CHECK(f && f->Find("kro_arm_cthb_mdl", 123) == k);
    CHECK(f && f->Find("KRO_ARM_CTHb_MDL", 110) == nullptr && f->Find("KRO_ARM_CTHb_MDL", 123, 99) == k);
    CHECK(f && f->Find("NOPE", 123) == nullptr);
}

void TwoOfOneName() {
    MeshSpec a = {"HMF_ARM_X", 1000, 110, {"Chest2"}, {{0, {0, 0, 0}, {0, 0, 0}, 5.0f}}};
    MeshSpec b = {"HMF_ARM_X", 2000, 110, {"Chest2"}, {{0, {0, 0, 0}, {0, 0, 0}, 6.0f}}};
    auto const f = cs::File::Parse(Build({b, a}));
    CHECK(f && f->MeshCount() == 2);
    CHECK(f && f->Find("HMF_ARM_X", 110, 2000) != nullptr && f->Find("HMF_ARM_X", 110, 2000)->vertices == 2000);
    CHECK(f && f->Find("HMF_ARM_X", 110, 1000)->vertices == 1000);
    CHECK(f && f->Find("HMF_ARM_X", 110, 0) != nullptr);  // any
    CHECK(f && f->Find("HMF_ARM_X", 110, 3000) != nullptr);  // none exact: one with the name and bones
}

void Refusals() {
    std::string const good = Build({Krogan()});
    CHECK(cs::File::Parse(good).has_value());
    CHECK(!cs::File::Parse(""));
    CHECK(!cs::File::Parse(Build({Krogan()}, 1, "MEVRCS02")));
    CHECK(!cs::File::Parse(Build({Krogan()}, 2)));
    CHECK(!cs::File::Parse(good.substr(0, good.size() - 1)));       // truncated
    CHECK(!cs::File::Parse(good.substr(0, 40)));                    // cut inside a record
    CHECK(!cs::File::Parse(good + "x"));                            // bytes after the last mesh
    MeshSpec bad = Krogan();
    bad.shapes[0].carrier = 3;  // no such carrier
    CHECK(!cs::File::Parse(Build({bad})));
    bad = Krogan();
    bad.shapes[1].r = 0.0f;
    CHECK(!cs::File::Parse(Build({bad})));
    bad = Krogan();
    bad.shapes[1].r = -2.0f;
    CHECK(!cs::File::Parse(Build({bad})));
    bad = Krogan();
    bad.shapes[1].a[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!cs::File::Parse(Build({bad})));
    bad = Krogan();
    bad.shapes[1].b[2] = 1e9f;
    CHECK(!cs::File::Parse(Build({bad})));
    bad = Krogan();
    bad.name.clear();
    CHECK(!cs::File::Parse(Build({bad})));
    // A shape count the rest of the file can't hold.
    std::string lie = good;
    std::size_t const countAt = 8 + 4 + 8 + 4 + 2 + 16 + 4 + 2 + 2 + (2 + 6) + (2 + 10) + (2 + 4);  // the first mesh's shapeCount
    std::uint32_t const huge = 150000;
    std::memcpy(lie.data() + countAt, &huge, 4);
    CHECK(!cs::File::Parse(lie));
}

void Binding() {
    auto const f = cs::File::Parse(Build({Krogan()}));
    cs::MeshShapes const* k = f ? f->Find("KRO_ARM_CTHb_MDL", 123) : nullptr;
    CHECK(k != nullptr);
    if (k == nullptr) {
        return;
    }
    std::vector<std::string> const bones = {"God", "Root", "HEAD", "chest2", "Pelvis"};
    std::vector<int> const bound = cs::Bind(*k, bones);
    CHECK(bound.size() == 3 && bound[0] == 3 && bound[1] == -1 && bound[2] == 2);  // RightElbow is missing: no shapes there
}

hc::Capsule const* First(std::vector<hc::Capsule> const& v, ik::Vec3 near, double eps = 1e-4) {
    for (hc::Capsule const& c : v) {
        if (Near(c.a, near, eps) || Near(c.b, near, eps)) return &c;
    }
    return nullptr;
}

void Placing() {
    auto const f = cs::File::Parse(Build({Krogan()}));
    cs::MeshShapes const* k = f ? f->Find("KRO_ARM_CTHb_MDL", 123) : nullptr;
    CHECK(k != nullptr);
    if (k == nullptr) {
        return;
    }
    // Chest2 is bone 0, Head bone 1; the chest turned a quarter about Z and moved to (100, 0, 0); the head at (100, 0, 40).
    double const s = std::sqrt(0.5);
    std::vector<ik::Transform> pose(2);
    pose[0].rotation = {0, 0, s, s};
    pose[0].translation = {100, 0, 0};
    pose[1].translation = {100, 0, 40};
    std::vector<int> const carrierBone = {0, -1, 1};
    ik::Affine identity;
    std::vector<hc::Capsule> out;
    std::size_t const n = cs::Place(*k, carrierBone, pose, identity, 1.0, {100, 0, 20}, 200.0, out);
    CHECK(n == 3 && out.size() == 3);
    // (10,0,0) turned a quarter about Z is (0,10,0): then moved to (100,10,0); its radius stays 8.
    hc::Capsule const* c = First(out, {100, 10, 0});
    CHECK(c != nullptr && Near(c->radius, 8.0) && c->part == hc::Part::Body && Near(c->b, {100, 10, 20}));
    CHECK(First(out, {100, -10, 0}) != nullptr);
    // The head ball: (0,0,5) in the head's frame, at (100,0,45).
    CHECK(First(out, {100, 0, 45}) != nullptr);
    // Culled: a hand far from the chest (the chest's extent is 30.4, its bone 300 away: out; the head's 14 and 300 away: out).
    out.clear();
    CHECK(cs::Place(*k, carrierBone, pose, identity, 1.0, {100, 300, 20}, 100.0, out) == 0 && out.empty());
    // Culled by the shape, not the bone: the hand 45 cm from the chest's bone on +Y can reach the (100,10,*) capsule (edge 8 + 10
    // away is far less than the reach) but not the (100,-10,*) one when the reach is just under their distance.
    out.clear();
    CHECK(cs::Place(*k, carrierBone, pose, identity, 1.0, {100, 40, 10}, 25.0, out) == 1);
    CHECK(out.size() == 1 && First(out, {100, 10, 0}) != nullptr);
    // The request's space: scaled by 2 and moved by (0, 0, 7): points and radii follow, and the pose's own scale too.
    ik::Affine scaled;
    scaled.m[0][0] = scaled.m[1][1] = scaled.m[2][2] = 2.0;
    scaled.m[3][2] = 7.0;
    out.clear();
    pose[1].scale = 1.5;
    CHECK(cs::Place(*k, carrierBone, pose, scaled, 2.0, {200, 0, 47}, 400.0, out) == 3);
    hc::Capsule const* head = First(out, {200, 0, 7 + 2 * (40 + 1.5 * 5)});
    CHECK(head != nullptr && Near(head->radius, 9.0 * 1.5 * 2.0));
    hc::Capsule const* chest = First(out, {200, 20, 7});
    CHECK(chest != nullptr && Near(chest->radius, 16.0));
    // A bone index past the pose, or a carrier past the binding, is passed over, never read.
    out.clear();
    std::vector<int> const wild = {7, 0};
    CHECK(cs::Place(*k, wild, pose, identity, 1.0, {100, 0, 20}, 200.0, out) == 0);
}

} // namespace

int RunContactShapesTests() {
    gFailures = 0;
    Parse();
    TwoOfOneName();
    Refusals();
    Binding();
    Placing();
    std::printf("contact shapes tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
