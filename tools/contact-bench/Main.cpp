// SPDX-License-Identifier: MIT
// mevr-contact-bench (research/104 section 6, step 0): how far off a hand collider set is from the model the player sees.
//   mevr-contact-bench --probe <name.probe.json> [--tier c|b|all] [--radius 4.5] [--samples 4000] [--csv out.csv] [--list]
// The probe is `mevr-rig contact probe`'s (the mesh's LOD 0 surface, its skeleton's bind pose, a physics asset's bodies). For a
// sample of surface points the hand's sphere (the palm's radius, 4.5 cm) is walked in along the point's outward normal from
// 20 cm out, and the walk stops at the first touch of (a) the mesh itself (the ideal) and (b) a tier's colliders; the difference
// is how the tier errs there: SINK (the hand went deeper into the model than it should: positive) or AIR (stopped short of it:
// negative), per region of the body, in centimetres. A walk the colliders never stop within 15 cm of the skin is a MISS (the hand
// goes through the whole body). ALL leaves out the feet (no tier covers them). The mesh is a point set (its vertices, edge midpoints and triangle centres: a resolution of about 4 mm), so numbers
// under a few mm are noise. Bind pose only for now (the six test poses of the plan come after the first table).
// Tier C: today's capsules by bone name (core/ik/HandContact PartsFor). Tier B: the physics asset's bodies (the game's own).
#include "core/Json.hpp"
#include "core/ik/HandContact.hpp"
#include "core/ik/Rigid.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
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
    for (std::uint32_t i = 0; i < vertexCount; ++i) {
        p.positions[i] = {xyz[i * 3], xyz[i * 3 + 1], xyz[i * 3 + 2]};
    }
    return true;
}

// ---- The mesh as a point set with a grid ---------------------------------------------------------------------------------
struct Cloud {
    std::vector<Vec3> points;
    std::vector<int> bone;  // the heaviest bone of the vertex each point came from
    double cell = 2.0;
    std::unordered_map<std::uint64_t, std::vector<int>> grid;

    static std::uint64_t Key(int x, int y, int z) {
        return (static_cast<std::uint64_t>(x + 4096) & 0x1FFFFF) | ((static_cast<std::uint64_t>(y + 4096) & 0x1FFFFF) << 21) |
               ((static_cast<std::uint64_t>(z + 4096) & 0x1FFFFF) << 42);
    }
    void Add(Vec3 p, int b) {
        points.push_back(p);
        bone.push_back(b);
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

std::vector<Shape> TierC(Probe const& p, std::vector<std::string>* described) {
    std::vector<Vec3> positions(p.bind.size());
    for (std::size_t i = 0; i < positions.size(); ++i) {
        positions[i] = p.bind[i].translation;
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
std::vector<Shape> TierB(Probe const& p, std::vector<std::string>* described) {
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
        ik::Transform const& w = p.bind[static_cast<std::size_t>(it->second)];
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

} // namespace

int main(int argc, char** argv) {
    std::map<std::string, std::string> a{{"--tier", "all"}, {"--radius", "4.5"}, {"--samples", "4000"}};
    for (int i = 1; i < argc; ++i) {
        std::string const key = argv[i];
        if (key == "--list") {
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
                     "mevr-contact-bench --probe <name.probe.json> [--tier c|b|all] [--radius 4.5] [--samples 4000] [--csv out.csv] [--list]\n"
                     "mevr-contact-bench --census <meshes.csv>   (which rigs today's bone names give capsules to: research/104 step 0.2)\n");
        return 2;
    }
    Probe probe;
    if (!Load(a["--probe"], probe)) {
        return 1;
    }
    double const radius = std::stod(a["--radius"]);
    int const wantSamples = std::stoi(a["--samples"]);

    // The point set and each point's bone.
    Cloud cloud;
    std::uint32_t const vertexCount = static_cast<std::uint32_t>(probe.positions.size());
    std::vector<int> vbone(vertexCount);
    for (std::uint32_t v = 0; v < vertexCount; ++v) {
        vbone[v] = HeaviestBone(probe, v);
        cloud.Add(probe.positions[v], vbone[v]);
    }
    std::vector<Vec3> normal(vertexCount);
    for (std::size_t t = 0; t + 2 < probe.triangles.size(); t += 3) {
        std::uint32_t const i0 = probe.triangles[t], i1 = probe.triangles[t + 1], i2 = probe.triangles[t + 2];
        if (i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount) {
            continue;
        }
        Vec3 const p0 = probe.positions[i0], p1 = probe.positions[i1], p2 = probe.positions[i2];
        Vec3 const n = ik::Cross(p1 - p0, p2 - p0);  // area weighted
        for (std::uint32_t i : {i0, i1, i2}) {
            normal[i] = normal[i] + n;
        }
        cloud.Add((p0 + p1) * 0.5, vbone[i0]);
        cloud.Add((p1 + p2) * 0.5, vbone[i1]);
        cloud.Add((p2 + p0) * 0.5, vbone[i2]);
        cloud.Add((p0 + p1 + p2) * (1.0 / 3.0), vbone[i0]);
    }
    // Orient each normal away from the bone it follows (the skeleton lies inside the body).
    for (std::uint32_t v = 0; v < vertexCount; ++v) {
        Vec3 const n = ik::Normalize(normal[v], {0, 0, 0});
        Vec3 const toVertex = probe.positions[v] - probe.bind[static_cast<std::size_t>(vbone[v])].translation;
        normal[v] = ik::Dot(n, toVertex) < 0.0 ? n * -1.0 : n;
    }

    std::vector<std::string> describedC, describedB;
    std::vector<Shape> const tierC = TierC(probe, &describedC);
    std::vector<Shape> const tierB = TierB(probe, &describedB);
    std::printf("%s: %u vertices, %zu bones; tier C %zu capsules, tier B %zu shapes\n", probe.mesh.c_str(), vertexCount,
                probe.names.size(), tierC.size(), tierB.size());
    if (a.count("--list")) {
        for (std::string const& s : describedC) std::printf("  C %s\n", s.c_str());
        for (std::string const& s : describedB) std::printf("  B %s\n", s.c_str());
    }
    bool const wantC = a["--tier"] != "b", wantB = a["--tier"] != "c";

    std::uint32_t const step = std::max<std::uint32_t>(1, vertexCount / static_cast<std::uint32_t>(wantSamples));
    constexpr double kStart = 20.0;   // cm out along the normal
    constexpr double kStep = 0.25;    // cm per step of the walk
    std::map<std::string, Stat> statsC, statsB;
    std::map<std::string, int> boneSamples;  // a region's bone names, to refine the regions
    std::ofstream csv;
    if (a.count("--csv")) {
        csv.open(a["--csv"]);
        csv << "vertex,region,bone,tierC_cm,tierB_cm\n";
    }
    int samples = 0;
    for (std::uint32_t v = 0; v < vertexCount; v += step) {
        Vec3 const n = normal[v];
        if (ik::Length(n) < 0.5) {
            continue;
        }
        Vec3 const start = probe.positions[v] + n * kStart;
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
        std::string const region = RegionOf(probe.names[static_cast<std::size_t>(cloud.bone[static_cast<std::size_t>(touched)])]);
        ++samples;
        if (boneSamples.size() < 400) {
            ++boneSamples[region + ":" + probe.names[static_cast<std::size_t>(cloud.bone[static_cast<std::size_t>(touched)])]];
        }
        auto walk = [&](std::vector<Shape> const& shapes, std::map<std::string, Stat>& stats) {
            double tTier = -1.0;
            for (double t = 0.0; t <= kStart + 15.0; t += kStep) {
                Vec3 const c = start - n * t;
                bool hit = false;
                for (Shape const& s : shapes) {
                    if (DistanceToSegment(c, s.a, s.b) <= s.radius + radius) {
                        hit = true;
                        break;
                    }
                }
                if (hit) {
                    tTier = t;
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
        double eC = 0.0, eB = 0.0;
        if (wantC) eC = walk(tierC, statsC);
        if (wantB && !tierB.empty()) eB = walk(tierB, statsB);
        if (csv) {
            csv << v << ',' << region << ',' << probe.names[static_cast<std::size_t>(cloud.bone[static_cast<std::size_t>(touched)])] << ','
                << (eC > 1e8 ? "miss" : std::to_string(eC)) << ',' << (eB > 1e8 ? "miss" : std::to_string(eB)) << '\n';
        }
    }
    std::printf("%d samples, the hand's radius %.1f cm; sink > 0 deeper than the skin, < 0 stopped short (air), in cm\n", samples, radius);
    auto report = [&](char const* name, std::map<std::string, Stat> const& stats) {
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
                        sinks.empty() ? 0.0 : meanSink / static_cast<double>(st.sink.size()), Percentile(sinks, 0.95),
                        Percentile(sinks, 1.0), airs.empty() ? 0.0 : meanAir / static_cast<double>(st.sink.size()), Percentile(airs, 0.95),
                        Percentile(airs, 1.0), 100.0 * st.misses / static_cast<double>(n));
        }
    };
    if (wantC) report("tier C (today's capsules by bone name)", statsC);
    if (wantB && !tierB.empty()) report("tier B (the game's physics bodies)", statsB);
    if (a.count("--list")) {
        std::printf("\nregions' bones:\n");
        for (auto const& [k, n] : boneSamples) std::printf("  %s x%d\n", k.c_str(), n);
    }
    return 0;
}
