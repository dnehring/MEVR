// SPDX-License-Identifier: MIT
// mevr-contact-bench (research/104 section 6, step 0): how far off a hand collider set is from the model the player sees.
//   mevr-contact-bench --probe <name.probe.json> [--tier a|b|c|all] [--radius 4.5] [--samples 4000] [--csv out.csv] [--list]
// The probe is `mevr-rig contact probe`'s (the mesh's LOD 0 surface, its skeleton's bind pose, a physics asset's bodies). For a
// sample of surface points the hand's sphere (the palm's radius, 4.5 cm) is walked in along the point's outward normal from
// 20 cm out, and the walk stops at the first touch of (a) the mesh itself (the ideal) and (b) a tier's colliders; the difference
// is how the tier errs there: SINK (the hand went deeper into the model than it should: positive) or AIR (stopped short of it:
// negative), per region of the body, in centimetres. A walk the colliders never stop within 15 cm of the skin is a MISS (the hand
// goes through the whole body). ALL leaves out the feet (no tier covers them). The mesh is a point set (its vertices, edge midpoints and triangle centres: a resolution of about 4 mm), so numbers
// under a few mm are noise. --poses adds the six test poses (each elbow and knee at 90 degrees, the shoulders raised, a bow;
// the mesh skinned by its weights, the tiers' shapes riding the posed bones); a trunk point is labelled bust, belly, back, glute or side by where it is.
// Tier C: today's capsules by bone name (core/ik/HandContact PartsFor). Tier B: the physics asset's bodies (the game's own).
#include "core/Json.hpp"
#include "core/ik/ContactShapes.hpp"
#include "core/ik/HandContact.hpp"
#include "core/ik/Rigid.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace mevr;
namespace hc = mevr::ik::hand_contact;
using ik::Vec3;

namespace {

struct Probe {
    std::string mesh;
    std::vector<std::string> names;
    std::vector<int> parents;
    std::vector<ik::Transform> bind;  // component space
    std::vector<Vec3> positions;
    std::vector<std::uint8_t> weights;  // 4 a vertex
    std::vector<std::uint16_t> bones;   // 4 a vertex
    std::vector<std::uint32_t> triangles;
    json::Value bodies;
    std::shared_ptr<ik::contact_shapes::File> shapesFile;  // --shapes-file: the builder's contact-shapes.bin, read by the mod's own reader
    std::uint32_t vertexCount = 0;
    json::Value fitted;  // tier A: <mesh>.shapes.json's shapes (bone, a, b, r in the bone's frame), if the file is there
};

template <typename T>
bool ReadVec(std::ifstream& in, std::vector<T>& out, std::size_t count) {
    out.resize(count);
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(count * sizeof(T)));
    return static_cast<bool>(in);
}

bool Load(std::string const& jsonPath, Probe& p) {
    std::ifstream jf(jsonPath, std::ios::binary);
    std::string const text((std::istreambuf_iterator<char>(jf)), std::istreambuf_iterator<char>());
    std::string error;
    auto const parsed = json::Parse(text, &error);
    if (!parsed) {
        std::fprintf(stderr, "%s: %s\n", jsonPath.c_str(), error.c_str());
        return false;
    }
    p.mesh = parsed->String("mesh");
    std::vector<ik::Transform> local;
    for (json::Value const& b : parsed->Get("bones").Items()) {
        p.names.push_back(b.String("name"));
        p.parents.push_back(static_cast<int>(b.Number("parent", -1)));
        auto const& t = b.Get("p").Items();
        auto const& q = b.Get("q").Items();
        if (t.size() < 3 || q.size() < 4) {
            return false;
        }
        ik::Transform x;
        x.translation = {t[0].AsNumber(), t[1].AsNumber(), t[2].AsNumber()};
        x.rotation = ik::Normalize({q[0].AsNumber(), q[1].AsNumber(), q[2].AsNumber(), q[3].AsNumber()});
        local.push_back(x);
    }
    p.bind.resize(local.size());
    for (std::size_t i = 0; i < local.size(); ++i) {
        int const parent = p.parents[i];
        p.bind[i] = parent >= 0 ? ik::Compose(local[i], p.bind[static_cast<std::size_t>(parent)]) : local[i];
    }
    p.bodies = parsed->Get("bodies");
    {
        std::ifstream sf(jsonPath.substr(0, jsonPath.size() - std::strlen(".probe.json")) + ".shapes.json", std::ios::binary);
        if (sf) {
            std::string const stext((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>());
            if (auto const sp = json::Parse(stext, &error)) {
                p.fitted = sp->Get("shapes");
            }
        }
    }
    std::string const binPath = jsonPath.substr(0, jsonPath.size() - std::strlen(".json")) + ".bin";
    std::ifstream bf(binPath, std::ios::binary);
    std::uint32_t vertexCount = 0, triangleCount = 0;
    bf.read(reinterpret_cast<char*>(&vertexCount), 4);
    bf.read(reinterpret_cast<char*>(&triangleCount), 4);
    std::vector<float> xyz;
    if (!bf || !ReadVec(bf, xyz, std::size_t{vertexCount} * 3) || !ReadVec(bf, p.weights, std::size_t{vertexCount} * 4) ||
        !ReadVec(bf, p.bones, std::size_t{vertexCount} * 4) || !ReadVec(bf, p.triangles, std::size_t{triangleCount} * 3)) {
        std::fprintf(stderr, "%s: unreadable\n", binPath.c_str());
        return false;
    }
    p.positions.resize(vertexCount);
    p.vertexCount = vertexCount;
    for (std::uint32_t i = 0; i < vertexCount; ++i) {
        p.positions[i] = {xyz[i * 3], xyz[i * 3 + 1], xyz[i * 3 + 2]};
    }
    return true;
}

// ---- The mesh as a point set with a grid ---------------------------------------------------------------------------------
struct Cloud {
    std::vector<Vec3> points;
    std::vector<int> bone;  // the heaviest bone of the vertex each point came from
    std::vector<int> vert;  // that vertex
    double cell = 2.0;
    std::unordered_map<std::uint64_t, std::vector<int>> grid;

    static std::uint64_t Key(int x, int y, int z) {
        return (static_cast<std::uint64_t>(x + 4096) & 0x1FFFFF) | ((static_cast<std::uint64_t>(y + 4096) & 0x1FFFFF) << 21) |
               ((static_cast<std::uint64_t>(z + 4096) & 0x1FFFFF) << 42);
    }
    void Add(Vec3 p, int b, int v) {
        points.push_back(p);
        bone.push_back(b);
        vert.push_back(v);
        grid[Key(static_cast<int>(std::floor(p.x / cell)), static_cast<int>(std::floor(p.y / cell)),
                 static_cast<int>(std::floor(p.z / cell)))]
            .push_back(static_cast<int>(points.size()) - 1);
    }
    // The nearest point within `reach` of `c`: its distance (or reach + 1 if none) and index.
    double Nearest(Vec3 c, double reach, int* index) const {
        int const n = static_cast<int>(std::ceil(reach / cell));
        int const cx = static_cast<int>(std::floor(c.x / cell)), cy = static_cast<int>(std::floor(c.y / cell)),
                  cz = static_cast<int>(std::floor(c.z / cell));
        double best = reach + 1.0;
        int bi = -1;
        for (int x = cx - n; x <= cx + n; ++x) {
            for (int y = cy - n; y <= cy + n; ++y) {
                for (int z = cz - n; z <= cz + n; ++z) {
                    auto const it = grid.find(Key(x, y, z));
                    if (it == grid.end()) {
                        continue;
                    }
                    for (int i : it->second) {
                        double const d = ik::Length(points[static_cast<std::size_t>(i)] - c);
                        if (d < best) {
                            best = d;
                            bi = i;
                        }
                    }
                }
            }
        }
        if (index != nullptr) {
            *index = bi;
        }
        return best;
    }
};

int HeaviestBone(Probe const& p, std::uint32_t v) {
    int best = 0;
    for (int k = 1; k < 4; ++k) {
        if (p.weights[v * 4 + static_cast<std::uint32_t>(k)] > p.weights[v * 4 + static_cast<std::uint32_t>(best)]) {
            best = k;
        }
    }
    return p.bones[v * 4 + static_cast<std::uint32_t>(best)];
}

// ---- Regions ------------------------------------------------------------------------------------------------------------
bool Has(std::string const& s, char const* token) { return s.find(token) != std::string::npos; }

std::string RegionOf(std::string name) {
    for (char& c : name) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (Has(name, "breast")) return "breast";
    if (Has(name, "glute") || Has(name, "butt")) return "glute";
    if (Has(name, "head") || Has(name, "neck") || Has(name, "jaw") || Has(name, "eye") || Has(name, "brow") || Has(name, "skull") ||
        Has(name, "ear") || Has(name, "crest") || Has(name, "hair") || Has(name, "tongue") || Has(name, "lip") || Has(name, "cheek") ||
        Has(name, "mandible") || Has(name, "horn") || Has(name, "tentacle"))
        return "head";
    if (Has(name, "hand") || Has(name, "finger") || Has(name, "thumb") || Has(name, "index") || Has(name, "middle") ||
        Has(name, "ring") || Has(name, "pinky") || Has(name, "pinkie") || Has(name, "palm"))
        return "hand";
    if (Has(name, "forearm") || Has(name, "elbow") || Has(name, "wrist") || Has(name, "lowerarm")) return "forearm";
    if (Has(name, "shoulder") || Has(name, "collar") || Has(name, "clav") || Has(name, "upperarm") || Has(name, "bicep") ||
        Has(name, "arm"))
        return "upperarm";
    if (Has(name, "thigh") || Has(name, "hip") || Has(name, "upleg") || Has(name, "upperleg")) return "thigh";
    if (Has(name, "calf") || Has(name, "shin") || Has(name, "knee") || Has(name, "lowerleg") || Has(name, "leg")) return "shin";
    if (Has(name, "foot") || Has(name, "toe") || Has(name, "ankle") || Has(name, "heel") || Has(name, "ball")) return "foot";
    if (Has(name, "pelvis") || Has(name, "root")) return "pelvis";
    if (Has(name, "spine") || Has(name, "chest") || Has(name, "torso") || Has(name, "belly") || Has(name, "abdom") || Has(name, "back"))
        return "torso";
    return "other";
}

// ---- Tiers --------------------------------------------------------------------------------------------------------------
struct Shape {
    Vec3 a;
    Vec3 b;
    double radius = 0.0;
};

double DistanceToSegment(Vec3 p, Vec3 a, Vec3 b) { return ik::Length(p - hc::ClosestOnSegment(p, a, b)); }

std::vector<Shape> TierC(Probe const& p, std::vector<ik::Transform> const& pose, std::vector<std::string>* described) {
    std::vector<Vec3> positions(pose.size());
    for (std::size_t i = 0; i < positions.size(); ++i) {
        positions[i] = pose[i].translation;
    }
    std::vector<Shape> out;
    for (hc::BonePart const& part : hc::PartsFor(p.names, p.parents)) {
        if (auto const c = hc::CapsuleOf(part, positions, 100.0)) {
            out.push_back({c->a, c->b, c->radius});
            if (described != nullptr) {
                described->push_back(std::string(hc::PartName(c->part)) + " " + p.names[static_cast<std::size_t>(part.to)]);
            }
        }
    }
    return out;
}

// The physics asset's bodies the probe carries: {"bone", "shapes":[{"type":"sphere","c":[..],"r":..} | {"type":"sphyl",
// "a":[..],"b":[..],"r":..} | {"type":"box","c":[..],"x":[..],"y":[..],"z":[..],"h":[..]}]} with positions in the BONE's frame.
std::vector<Shape> TierB(Probe const& p, std::vector<ik::Transform> const& pose, std::vector<std::string>* described) {
    std::vector<Shape> out;
    std::map<std::string, int> byName;
    for (std::size_t i = 0; i < p.names.size(); ++i) {
        byName[p.names[i]] = static_cast<int>(i);
    }
    for (json::Value const& body : p.bodies.Items()) {
        auto const it = byName.find(body.String("bone"));
        if (it == byName.end()) {
            continue;
        }
        ik::Transform const& w = pose[static_cast<std::size_t>(it->second)];
        auto V = [&](json::Value const& v) {
            auto const& i = v.Items();
            return i.size() < 3 ? Vec3{} : Vec3{i[0].AsNumber(), i[1].AsNumber(), i[2].AsNumber()};
        };
        for (json::Value const& s : body.Get("shapes").Items()) {
            std::string const type = s.String("type");
            Shape shape;
            if (type == "sphere") {
                shape.a = shape.b = ik::Apply(w, V(s.Get("c")));
                shape.radius = s.Number("r");
            } else if (type == "sphyl") {
                shape.a = ik::Apply(w, V(s.Get("a")));
                shape.b = ik::Apply(w, V(s.Get("b")));
                shape.radius = s.Number("r");
            } else if (type == "box") {
                // A box as the capsule along its longest side, the mean of the other two halves as the radius.
                Vec3 const c = V(s.Get("c"));
                double const h[3] = {s.Get("h").Items().size() > 0 ? s.Get("h").Items()[0].AsNumber() : 0.0,
                                     s.Get("h").Items().size() > 1 ? s.Get("h").Items()[1].AsNumber() : 0.0,
                                     s.Get("h").Items().size() > 2 ? s.Get("h").Items()[2].AsNumber() : 0.0};
                Vec3 const axes[3] = {V(s.Get("x")), V(s.Get("y")), V(s.Get("z"))};
                int longest = 0;
                for (int k = 1; k < 3; ++k) {
                    if (h[k] > h[longest]) longest = k;
                }
                double other = 0.0;
                for (int k = 0; k < 3; ++k) {
                    if (k != longest) other += h[k] * 0.5;
                }
                Vec3 const along = axes[longest] * std::max(0.0, h[longest] - other);
                shape.a = ik::Apply(w, c - along);
                shape.b = ik::Apply(w, c + along);
                shape.radius = other;
            } else {
                continue;
            }
            if (shape.radius > 0.0) {
                out.push_back(shape);
                if (described != nullptr) {
                    described->push_back(type + " " + body.String("bone"));
                }
            }
        }
    }
    return out;
}

// Tier A: the fitted shapes (tools/rig ContactFit): per shape its bone and two points in the BONE's frame and a radius.
std::vector<Shape> TierA(Probe const& p, std::vector<ik::Transform> const& pose) {
    std::vector<Shape> out;
    if (p.shapesFile) {  // the file the mod reads, through the mod's reader and placer (core/ik/ContactShapes)
        std::string name = p.mesh;
        if (auto const dot = name.rfind('.'); dot != std::string::npos) name = name.substr(dot + 1);
        auto const* mesh = p.shapesFile->Find(name, static_cast<int>(p.names.size()), p.vertexCount);
        if (mesh == nullptr) {
            return out;
        }
        std::vector<int> const bound = ik::contact_shapes::Bind(*mesh, p.names);
        std::vector<hc::Capsule> capsules;
        ik::Affine identity;
        ik::contact_shapes::Place(*mesh, bound, pose, identity, 1.0, {0, 0, 0}, 1e9, capsules);
        for (hc::Capsule const& c : capsules) {
            out.push_back({c.a, c.b, c.radius});
        }
        return out;
    }
    std::map<std::string, int> byName;
    for (std::size_t i = 0; i < p.names.size(); ++i) {
        byName.emplace(p.names[i], static_cast<int>(i));
    }
    auto V = [&](json::Value const& v) {
        auto const& i = v.Items();
        return i.size() < 3 ? Vec3{} : Vec3{i[0].AsNumber(), i[1].AsNumber(), i[2].AsNumber()};
    };
    for (json::Value const& s : p.fitted.Items()) {
        auto const it = byName.find(s.String("bone"));
        if (it == byName.end()) {
            continue;
        }
        ik::Transform const& w = pose[static_cast<std::size_t>(it->second)];
        out.push_back({ik::Apply(w, V(s.Get("a"))), ik::Apply(w, V(s.Get("b"))), s.Number("r")});
    }
    return out;
}

struct Stat {
    std::vector<double> sink;  // signed: positive deeper than the skin, negative stopped short (cm)
    int misses = 0;
};

double Percentile(std::vector<double> v, double q) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, static_cast<std::size_t>(q * static_cast<double>(v.size())))];
}

// Step 0.2: every distinct skeleton of `mevr-rig contact census`'s meshes.csv (characters only: 30 bones or more, 1,500 vertices or
// more) against core/ik/HandContact's PartsFor: how many capsules of each kind a rig gets. A human has spine 3+, neck, head,
// collar 2, upper arm 2, forearm 2, hand 2, thigh 2, shin 2; a rig short of any of those is listed with an example mesh.
int Census(std::string const& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "%s: unreadable\n", path.c_str());
        return 1;
    }
    struct Rig {
        int meshes = 0;
        std::string example;
        std::vector<std::string> names;
        std::map<std::string, int> parts;
    };
    std::map<std::string, Rig> rigs;
    std::string line;
    std::getline(in, line);
    int characters = 0;
    while (std::getline(in, line)) {
        std::size_t pos = 0;
        std::vector<std::string> f;
        for (int i = 0; i < 5; ++i) {
            std::size_t const next = line.find(',', pos);
            if (next == std::string::npos) break;
            f.push_back(line.substr(pos, next - pos));
            pos = next + 1;
        }
        if (f.size() < 5 || f[2].empty() || !std::isdigit(static_cast<unsigned char>(f[2][0]))) continue;
        int const vertices = std::stoi(f[2]), bones = std::stoi(f[3]);
        if (vertices < 1500 || bones < 30) continue;
        ++characters;
        std::string const list = line.substr(pos);
        auto it = rigs.find(list);
        if (it == rigs.end()) {
            Rig rig;
            std::size_t p = 0;
            while (p <= list.size()) {
                std::size_t const sp = list.find(' ', p);
                rig.names.push_back(list.substr(p, sp == std::string::npos ? std::string::npos : sp - p));
                if (sp == std::string::npos) break;
                p = sp + 1;
            }
            std::vector<int> parents;
            {
                std::size_t q = 0;
                std::string const text = f[4];
                while (q < text.size()) {
                    std::size_t const sp = text.find(' ', q);
                    parents.push_back(std::stoi(text.substr(q, sp == std::string::npos ? std::string::npos : sp - q)));
                    if (sp == std::string::npos) break;
                    q = sp + 1;
                }
                parents.resize(rig.names.size(), -1);
            }
            for (hc::BonePart const& part : hc::PartsFor(rig.names, parents)) {
                ++rig.parts[hc::PartName(part.part)];
            }
            rig.example = f[1];
            it = rigs.emplace(list, std::move(rig)).first;
        }
        ++it->second.meshes;
    }
    int flagged = 0, flaggedMeshes = 0;
    std::printf("%d character meshes, %zu distinct skeletons\n\n", characters, rigs.size());
    std::printf("%-6s %-40s %5s %-5s | spine neck head collar uarm farm hand thigh shin\n", "meshes", "example", "bones", "");
    for (auto const& [list, rig] : rigs) {
        auto n = [&](char const* k) { auto const i = rig.parts.find(k); return i == rig.parts.end() ? 0 : i->second; };
        bool const ok = n("spine") >= 3 && n("neck") >= 1 && n("head") >= 1 && n("upper arm") >= 2 && n("forearm") >= 2 && n("hand") >= 2 &&
                        n("thigh") >= 2 && n("shin") >= 2;
        if (!ok) {
            ++flagged;
            flaggedMeshes += rig.meshes;
        }
        if (!ok || rig.meshes >= 8) {
            std::printf("%-6d %-40.40s %5zu %s | %5d %4d %4d %6d %4d %4d %4d %5d %4d\n", rig.meshes, rig.example.c_str(), rig.names.size(),
                        ok ? "ok" : "SHORT", n("spine"), n("neck"), n("head"), n("collar"), n("upper arm"), n("forearm"), n("hand"), n("thigh"), n("shin"));
        }
    }
    std::printf("\n%d of %zu skeletons short of a human's capsules, %d of %d meshes\n", flagged, rigs.size(), flaggedMeshes, characters);
    return 0;
}


// ---- The body's frame, finer regions and the test poses (research/104 step 0.5) ---------------------------------------------
std::string Lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

// Which way is up and forward in the bind pose, from the skeleton: pelvis to head, and the feet's ankle-to-toe.
struct Frame {
    bool ok = false;
    Vec3 pelvis;
    Vec3 head;
    Vec3 up;
    Vec3 fwd;
};

Frame FrameOf(Probe const& p, std::vector<hc::BonePart> const& parts) {
    Frame f;
    int pelvis = -1, head = -1;
    for (std::size_t i = 0; i < p.names.size(); ++i) {
        std::string const n = Lower(p.names[i]);
        if (pelvis < 0 && n == "pelvis") pelvis = static_cast<int>(i);
        if (head < 0 && n == "head") head = static_cast<int>(i);
    }
    if (pelvis < 0 || head < 0) {
        return f;
    }
    f.pelvis = p.bind[static_cast<std::size_t>(pelvis)].translation;
    f.head = p.bind[static_cast<std::size_t>(head)].translation;
    f.up = ik::Normalize(f.head - f.pelvis, {0, 0, 1});
    Vec3 fwd{};
    for (hc::BonePart const& part : parts) {  // a foot part, if the rig has them
        if (part.part != hc::Part::Foot || part.from < 0 || part.to < 0) continue;
        Vec3 d = p.bind[static_cast<std::size_t>(part.to)].translation - p.bind[static_cast<std::size_t>(part.from)].translation;
        d = d - f.up * ik::Dot(d, f.up);
        fwd = fwd + d;
    }
    for (std::size_t i = 0; i < p.names.size() && ik::Length(fwd) < 1e-6; ++i) {  // else each toe bone from its parent (ankle)
        if (Lower(p.names[i]).find("toe") == std::string::npos || p.parents[i] < 0) continue;
        Vec3 d = p.bind[i].translation - p.bind[static_cast<std::size_t>(p.parents[i])].translation;
        d = d - f.up * ik::Dot(d, f.up);
        fwd = fwd + d;
    }
    for (std::size_t i = 0; i < p.names.size() && ik::Length(fwd) < 1e-6; ++i) {  // the same for a "ball" bone
        if (Lower(p.names[i]).find("ball") == std::string::npos || p.parents[i] < 0) continue;
        Vec3 d = p.bind[i].translation - p.bind[static_cast<std::size_t>(p.parents[i])].translation;
        d = d - f.up * ik::Dot(d, f.up);
        fwd = fwd + d;
    }
    if (ik::Length(fwd) < 1e-6) {
        return f;
    }
    f.fwd = ik::Normalize(fwd, {1, 0, 0});
    f.ok = true;
    return f;
}

// A vertex's region: its heaviest bone's (RegionOf), and for the trunk and the top of the legs where the body's shape matters, a
// finer one by where it is and which way it faces: bust (the front of the upper torso, the owner's complaint of 2026-11-30 on
// the human female), belly (the front of the lower torso and pelvis), back, glute (the back of the pelvis and top of the thigh),
// side. Without a frame (no feet, no head bone) the bone's region stays.
std::string Label(Frame const& f, std::string const& base, Vec3 pos, Vec3 n) {
    if (!f.ok || (base != "torso" && base != "pelvis" && base != "thigh")) {
        return base;
    }
    double const span = ik::Dot(f.head - f.pelvis, f.up);
    double const hn = span > 1e-6 ? ik::Dot(pos - f.pelvis, f.up) / span : 0.0;  // 0 the pelvis bone, 1 the head bone
    double const nf = ik::Dot(n, f.fwd);
    if (base == "thigh") {
        return (nf < -0.5 && hn > -0.3) ? "glute" : base;
    }
    if (nf > 0.5) return hn >= 0.4 ? "bust" : "belly";
    if (nf < -0.5) return hn < 0.05 ? "glute" : "back";
    return "side";
}

bool Descends(std::vector<int> const& parents, int i, int root) {
    for (int guard = 0; i >= 0 && guard < 512; ++guard) {
        if (i == root) return true;
        i = parents[static_cast<std::size_t>(i)];
    }
    return false;
}

// Bones from `joint` down turned about `joint`'s current position.
void TurnAbout(Probe const& p, std::vector<ik::Transform>& pose, int joint, Vec3 axis, double radians) {
    Vec3 const a = ik::Normalize(axis, {0, 0, 1});
    double const s = std::sin(radians * 0.5);
    ik::Quat const q{a.x * s, a.y * s, a.z * s, std::cos(radians * 0.5)};
    Vec3 const pivot = pose[static_cast<std::size_t>(joint)].translation;
    for (std::size_t i = 0; i < pose.size(); ++i) {
        if (Descends(p.parents, static_cast<int>(i), joint)) {
            pose[i].translation = pivot + ik::Rotate(q, pose[i].translation - pivot);
            pose[i].rotation = ik::Normalize(q * pose[i].rotation);
        }
    }
}

struct Pose {
    std::string name;
    std::vector<ik::Transform> bones;
};

// Each elbow and each knee at 90 degrees, both shoulders raised forward 90 degrees, a bow of 45 degrees at the lowest spine bone
// above the pelvis. Only the joints the rig has by core/ik/HandContact's parts (a quadruped's list is shorter).
std::vector<Pose> TestPoses(Probe const& p, Frame const& f, std::vector<hc::BonePart> const& parts) {
    std::vector<Pose> out;
    if (!f.ok) {
        return out;
    }
    constexpr double kQuarter = 1.5707963267948966;
    auto pos = [&](std::vector<ik::Transform> const& x, int i) { return x[static_cast<std::size_t>(i)].translation; };
    auto bend = [&](std::vector<ik::Transform>& x, hc::BonePart const& part, Vec3 toward) {
        Vec3 const d = pos(x, part.to) - pos(x, part.from);
        Vec3 const axis = ik::Cross(d, toward);
        if (ik::Length(axis) < 1e-6) return false;
        TurnAbout(p, x, part.from, axis, kQuarter);
        return true;
    };
    int n = 0;
    for (hc::BonePart const& part : parts) {
        if (part.part != hc::Part::Forearm || part.from < 0 || part.to < 0) continue;
        Pose pose{"elbow-" + std::to_string(++n), p.bind};
        if (bend(pose.bones, part, f.fwd)) out.push_back(std::move(pose));
    }
    n = 0;
    for (hc::BonePart const& part : parts) {
        if (part.part != hc::Part::Shin || part.from < 0 || part.to < 0) continue;
        Pose pose{"knee-" + std::to_string(++n), p.bind};
        if (bend(pose.bones, part, f.fwd * -1.0)) out.push_back(std::move(pose));
    }
    {
        Pose pose{"shoulders-forward", p.bind};
        int arms = 0;
        for (hc::BonePart const& part : parts) {
            if (part.part != hc::Part::UpperArm || part.from < 0 || part.to < 0) continue;
            if (bend(pose.bones, part, f.fwd)) ++arms;
        }
        if (arms > 0) out.push_back(std::move(pose));
    }
    {
        int joint = -1;
        double lowest = 1e300;
        for (hc::BonePart const& part : parts) {
            if (part.part != hc::Part::Spine || part.to < 0) continue;
            double const h = ik::Dot(pos(p.bind, part.to) - f.pelvis, f.up);
            if (h > 0.0 && h < lowest) {
                lowest = h;
                joint = part.to;
            }
        }
        if (joint >= 0) {
            Pose pose{"bow", p.bind};
            TurnAbout(p, pose.bones, joint, ik::Cross(f.up, f.fwd), kQuarter * 0.5);
            out.push_back(std::move(pose));
        }
    }
    return out;
}

// Linear-blend skinning of the probe's vertices by its weights to a pose.
std::vector<Vec3> Skin(Probe const& p, std::vector<ik::Transform> const& pose) {
    std::vector<ik::Transform> inverse(p.bind.size());
    for (std::size_t i = 0; i < inverse.size(); ++i) {
        inverse[i] = ik::Inverse(p.bind[i]);
    }
    std::vector<Vec3> out(p.positions.size());
    for (std::size_t v = 0; v < out.size(); ++v) {
        Vec3 sum{};
        double total = 0.0;
        for (std::size_t k = 0; k < 4; ++k) {
            double const w = p.weights[v * 4 + k] / 255.0;
            std::size_t const b = p.bones[v * 4 + k];
            if (w <= 0.0 || b >= pose.size()) continue;
            sum = sum + ik::Apply(pose[b], ik::Apply(inverse[b], p.positions[v])) * w;
            total += w;
        }
        out[v] = total > 1e-6 ? sum * (1.0 / total) : p.positions[v];
    }
    return out;
}

// A mesh in some pose: the point set and each vertex's outward normal.
struct Scene {
    Cloud cloud;
    std::vector<Vec3> normal;
};

Scene Build(Probe const& p, std::vector<Vec3> const& pos, std::vector<int> const& vbone, std::vector<ik::Transform> const& pose) {
    Scene s;
    std::uint32_t const vertexCount = static_cast<std::uint32_t>(pos.size());
    for (std::uint32_t v = 0; v < vertexCount; ++v) {
        s.cloud.Add(pos[v], vbone[v], static_cast<int>(v));
    }
    std::vector<Vec3> normal(vertexCount);
    for (std::size_t t = 0; t + 2 < p.triangles.size(); t += 3) {
        std::uint32_t const i0 = p.triangles[t], i1 = p.triangles[t + 1], i2 = p.triangles[t + 2];
        if (i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount) {
            continue;
        }
        Vec3 const p0 = pos[i0], p1 = pos[i1], p2 = pos[i2];
        Vec3 const n = ik::Cross(p1 - p0, p2 - p0);  // area weighted
        for (std::uint32_t i : {i0, i1, i2}) {
            normal[i] = normal[i] + n;
        }
        s.cloud.Add((p0 + p1) * 0.5, vbone[i0], static_cast<int>(i0));
        s.cloud.Add((p1 + p2) * 0.5, vbone[i1], static_cast<int>(i1));
        s.cloud.Add((p2 + p0) * 0.5, vbone[i2], static_cast<int>(i2));
        s.cloud.Add((p0 + p1 + p2) * (1.0 / 3.0), vbone[i0], static_cast<int>(i0));
    }
    // Orient each normal away from the bone it follows (the skeleton lies inside the body).
    for (std::uint32_t v = 0; v < vertexCount; ++v) {
        Vec3 const n = ik::Normalize(normal[v], {0, 0, 0});
        Vec3 const toVertex = pos[v] - pose[static_cast<std::size_t>(vbone[v])].translation;
        normal[v] = ik::Dot(n, toVertex) < 0.0 ? n * -1.0 : n;
    }
    s.normal = std::move(normal);
    return s;
}

bool g_debugAir = false;  // --debug-air: print each tier A walk that stops 8 cm or more short of the skin, and what stopped it

constexpr double kStart = 20.0;  // cm out along the normal
constexpr double kStep = 0.25;   // cm per step of the walk

struct Sink {
    std::map<std::string, Stat> c;
    std::map<std::string, Stat> b;
    std::map<std::string, Stat> a;
    std::map<std::string, int> boneSamples;  // to refine the regions (bind pose, --list)
    int samples = 0;
};

// Every `step`th vertex's inward walk against the mesh and each tier's shapes.
void Measure(Probe const& probe, Scene const& scene, std::vector<std::string> const& label, std::vector<Shape> const& tierC,
             std::vector<Shape> const& tierB, std::vector<Shape> const& tierA, double radius, std::uint32_t step, bool wantC, bool wantB,
             bool wantA, Sink& sink, std::ofstream* csv) {
    Cloud const& cloud = scene.cloud;
    std::uint32_t const vertexCount = static_cast<std::uint32_t>(scene.normal.size());
    for (std::uint32_t v = 0; v < vertexCount; v += step) {
        Vec3 const n = scene.normal[v];
        if (ik::Length(n) < 0.5) {
            continue;
        }
        Vec3 const start = cloud.points[static_cast<std::size_t>(v)] + n * kStart;  // points[v] is vertex v's own point
        if (cloud.Nearest(start, radius, nullptr) <= radius) {
            continue;  // starts inside something (an arm across the torso)
        }
        // The ideal: the first step where the sphere touches the mesh.
        double tIdeal = -1.0;
        int touched = -1;
        for (double t = 0.0; t <= kStart + 15.0; t += kStep) {
            Vec3 const c = start - n * t;
            int index = -1;
            if (cloud.Nearest(c, radius, &index) <= radius) {
                tIdeal = t;
                touched = index;
                break;
            }
        }
        if (tIdeal < 0.0 || touched < 0) {
            continue;
        }
        int const touchedBone = cloud.bone[static_cast<std::size_t>(touched)];
        std::string const& region = label[static_cast<std::size_t>(cloud.vert[static_cast<std::size_t>(touched)])];
        ++sink.samples;
        if (sink.boneSamples.size() < 400) {
            ++sink.boneSamples[region + ":" + probe.names[static_cast<std::size_t>(touchedBone)]];
        }
        auto walk = [&](std::vector<Shape> const& shapes, std::map<std::string, Stat>& stats) {
            double tTier = -1.0;
            for (double t = 0.0; t <= kStart + 15.0; t += kStep) {
                Vec3 const c = start - n * t;
                bool hit = false;
                Shape const* hitShape = nullptr;
                for (Shape const& s : shapes) {
                    if (DistanceToSegment(c, s.a, s.b) <= s.radius + radius) {
                        hit = true;
                        hitShape = &s;
                        break;
                    }
                }
                if (hit) {
                    tTier = t;
                    if (g_debugAir && t < tIdeal - 8.0) {  // debugging: an early stop and what stopped it
                        Vec3 const mid = (hitShape->a + hitShape->b) * 0.5;
                        int near = -1;
                        double const gap = cloud.Nearest(mid, 40.0, &near);
                        std::printf("AIR %s v%u early %.1f cm: shape r %.1f len %.1f at (%.0f,%.0f,%.0f), nearest mesh point %.1f cm from its middle (bone %s)\n",
                                    region.c_str(), v, tIdeal - t, hitShape->radius, ik::Length(hitShape->b - hitShape->a), mid.x, mid.y, mid.z, gap,
                                    near >= 0 ? probe.names[static_cast<std::size_t>(cloud.bone[static_cast<std::size_t>(near)])].c_str() : "?");
                    }
                    break;
                }
            }
            Stat& st = stats[region];
            Stat& all = stats["ALL"];
            bool const counted = region != "foot";  // no tier covers feet (a hand seldom meets them): listed, left out of ALL
            if (tTier < 0.0) {
                ++st.misses;
                if (counted) ++all.misses;
                return 1e9;
            }
            double const e = tTier - tIdeal;
            st.sink.push_back(e);
            if (counted) all.sink.push_back(e);
            return e;
        };
        double eC = 0.0, eB = 0.0, eA = 0.0;
        if (wantC) eC = walk(tierC, sink.c);
        if (wantB && !tierB.empty()) eB = walk(tierB, sink.b);
        if (wantA && !tierA.empty()) eA = walk(tierA, sink.a);
        if (csv != nullptr && *csv) {
            *csv << v << ',' << region << ',' << probe.names[static_cast<std::size_t>(touchedBone)] << ','
                 << (eC > 1e8 ? "miss" : std::to_string(eC)) << ',' << (eB > 1e8 ? "miss" : std::to_string(eB)) << ','
                 << (eA > 1e8 ? "miss" : std::to_string(eA)) << '\n';
        }
    }
}

void Report(char const* name, std::map<std::string, Stat> const& stats) {
    if (stats.empty()) return;
    std::printf("\n%s\n%-10s %6s %7s %7s %7s %7s %7s %7s %6s\n", name, "region", "n", "meanSnk", "p95Snk", "maxSnk", "meanAir", "p95Air",
                "maxAir", "miss%");
    for (auto const& [region, st] : stats) {
        std::vector<double> sinks, airs;
        double meanSink = 0.0, meanAir = 0.0;
        for (double e : st.sink) {
            if (e >= 0) {
                sinks.push_back(e);
                meanSink += e;
            } else {
                airs.push_back(-e);
                meanAir += -e;
            }
        }
        std::size_t const n = st.sink.size() + static_cast<std::size_t>(st.misses);
        if (n == 0) continue;
        std::printf("%-10s %6zu %7.2f %7.2f %7.2f %7.2f %7.2f %7.2f %5.1f%%\n", region.c_str(), n,
                    sinks.empty() ? 0.0 : meanSink / static_cast<double>(st.sink.size()), Percentile(sinks, 0.95), Percentile(sinks, 1.0),
                    airs.empty() ? 0.0 : meanAir / static_cast<double>(st.sink.size()), Percentile(airs, 0.95), Percentile(airs, 1.0),
                    100.0 * st.misses / static_cast<double>(n));
    }
}

} // namespace

int main(int argc, char** argv) {
    std::map<std::string, std::string> a{{"--tier", "all"}, {"--radius", "4.5"}, {"--samples", "4000"}};
    for (int i = 1; i < argc; ++i) {
        std::string const key = argv[i];
        if (key == "--list" || key == "--poses" || key == "--debug-air") {
            a[key] = "1";
        } else if (i + 1 < argc && key.rfind("--", 0) == 0) {
            a[key] = argv[++i];
        }
    }
    if (a.count("--census")) {
        return Census(a["--census"]);
    }
    if (!a.count("--probe")) {
        std::fprintf(stderr,
                     "mevr-contact-bench --probe <name.probe.json> [--tier c|b|all] [--radius 4.5] [--samples 4000] [--csv out.csv] [--list] [--poses] [--shapes-file contact-shapes.bin]\n"
                     "mevr-contact-bench --census <meshes.csv>   (which rigs today's bone names give capsules to: research/104 step 0.2)\n"
                     "--poses: also each elbow and knee at 90 degrees, the shoulders raised, a bow (the mesh skinned by its weights)\n");
        return 2;
    }
    Probe probe;
    if (!Load(a["--probe"], probe)) {
        return 1;
    }
    if (a.count("--shapes-file")) {
        std::ifstream sf(a["--shapes-file"], std::ios::binary);
        std::string const bytes((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>());
        std::string why;
        auto parsed = ik::contact_shapes::File::Parse(bytes, &why);
        if (!parsed) {
            std::fprintf(stderr, "%s: %s\n", a["--shapes-file"].c_str(), why.c_str());
            return 1;
        }
        std::printf("shapes file: %zu meshes, %zu shapes, stamp %llx\n", parsed->MeshCount(), parsed->ShapeCount(),
                    static_cast<unsigned long long>(parsed->Stamp()));
        probe.shapesFile = std::make_shared<ik::contact_shapes::File>(std::move(*parsed));
    }
    g_debugAir = a.count("--debug-air") != 0;
    double const radius = std::stod(a["--radius"]);
    int const wantSamples = std::stoi(a["--samples"]);
    bool const wantC = a["--tier"] == "all" || a["--tier"] == "c", wantB = a["--tier"] == "all" || a["--tier"] == "b",
               wantA = a["--tier"] == "all" || a["--tier"] == "a";

    std::uint32_t const vertexCount = static_cast<std::uint32_t>(probe.positions.size());
    std::vector<int> vbone(vertexCount);
    for (std::uint32_t v = 0; v < vertexCount; ++v) {
        vbone[v] = HeaviestBone(probe, v);
    }
    std::vector<hc::BonePart> const parts = hc::PartsFor(probe.names, probe.parents);
    Frame const frame = FrameOf(probe, parts);

    // The bind pose: the regions are decided here (by the vertex's bind place and facing) and kept for the posed meshes.
    Scene const bindScene = Build(probe, probe.positions, vbone, probe.bind);
    std::vector<std::string> label(vertexCount);
    for (std::uint32_t v = 0; v < vertexCount; ++v) {
        label[v] = Label(frame, RegionOf(probe.names[static_cast<std::size_t>(vbone[v])]), probe.positions[v], bindScene.normal[v]);
    }

    std::vector<std::string> describedC, describedB;
    std::vector<Shape> const tierC = TierC(probe, probe.bind, &describedC);
    std::vector<Shape> const tierB = TierB(probe, probe.bind, &describedB);
    std::vector<Shape> const tierA = TierA(probe, probe.bind);
    std::printf("%s: %u vertices, %zu bones; tier C %zu capsules, tier B %zu shapes, tier A %zu shapes; body frame %s\n", probe.mesh.c_str(),
                vertexCount, probe.names.size(), tierC.size(), tierB.size(), tierA.size(), frame.ok ? "found (bust, belly, back, glute, side regions)" : "not found (bone regions only)");
    if (a.count("--list")) {
        for (std::string const& s : describedC) std::printf("  C %s\n", s.c_str());
        for (std::string const& s : describedB) std::printf("  B %s\n", s.c_str());
    }

    std::uint32_t const step = std::max<std::uint32_t>(1, vertexCount / static_cast<std::uint32_t>(wantSamples));
    std::ofstream csv;
    if (a.count("--csv")) {
        csv.open(a["--csv"]);
        csv << "vertex,region,bone,tierC_cm,tierB_cm,tierA_cm\n";
    }
    Sink bind;
    Measure(probe, bindScene, label, tierC, tierB, tierA, radius, step, wantC, wantB, wantA, bind, &csv);
    std::printf("%d samples, the hand's radius %.1f cm; sink > 0 deeper than the skin, < 0 stopped short (air), in cm\n", bind.samples, radius);
    if (wantC) Report("tier C (today's capsules by bone name)", bind.c);
    if (wantB && !tierB.empty()) Report("tier B (the game's physics bodies)", bind.b);
    if (wantA && !tierA.empty()) Report("tier A (the fitted shapes)", bind.a);
    if (a.count("--list")) {
        std::printf("\nregions' bones:\n");
        for (auto const& [k, n] : bind.boneSamples) std::printf("  %s x%d\n", k.c_str(), n);
    }

    if (a.count("--poses")) {
        std::vector<Pose> const poses = TestPoses(probe, frame, parts);
        if (poses.empty()) {
            std::printf("\nposes: none (no body frame, or no elbows, knees or spine)\n");
        }
        for (Pose const& pose : poses) {
            std::vector<Vec3> const skinned = Skin(probe, pose.bones);
            Scene const scene = Build(probe, skinned, vbone, pose.bones);
            Sink s;
            Measure(probe, scene, label, TierC(probe, pose.bones, nullptr), TierB(probe, pose.bones, nullptr), TierA(probe, pose.bones), radius,
                    step, wantC, wantB, wantA, s, nullptr);
            std::printf("\n=== pose %s: %d samples\n", pose.name.c_str(), s.samples);
            if (wantC) Report("tier C", s.c);
            if (wantB && !tierB.empty()) Report("tier B", s.b);
            if (wantA && !tierA.empty()) Report("tier A", s.a);
        }
    }
    return 0;
}
