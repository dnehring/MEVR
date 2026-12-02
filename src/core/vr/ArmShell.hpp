// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The biotic arm's surface (research/106 section 9): one character mesh's left forearm and hand, cut from the player's own game
// files by `mevr-rig shell` (tools/rig/Shell.cs documents the file: "MEVRSH01"), posed each frame with the live skeleton so what is
// drawn on it sits on that armour's own plates, whatever the armour. Engine-agnostic; tested offline (tests/ArmShellTests.cpp).
namespace mevr::vr::arm_shell {

struct Influence {
    std::uint16_t carrier = 0;  // index into Shell::carriers
    float weight = 0.0f;        // a point's weights sum to 1
    ik::Vec3 p;                 // the point in the carrier bone's bind frame (game units)
    ik::Vec3 n;                 // its outward normal in that frame (unit)
};

// A point of a plate line in the normal map (version 3): in triangle `triangle`, its first corner weighted b0, the second b1, the
// third the rest.
struct LineSample {
    std::uint32_t triangle = 0;
    float b0 = 0.0f;
    float b1 = 0.0f;
};

struct Shell {
    std::uint32_t version = 1;
    std::uint32_t vertices = 0;              // the mesh's LOD 0 vertex count and ...
    std::uint16_t bones = 0;                 // ... its skeleton's bone count: the check that a live mesh is the one it was cut from
    std::vector<std::string> carriers;       // bone names
    std::vector<std::uint32_t> first;        // per point its first influence; one more entry, the end
    std::vector<Influence> influences;
    std::vector<std::uint32_t> triangles;    // three point indices each
    // Version 2 on (empty before): per point where it lies along the arm (0 the elbow, 1 the wrist, past 1 the hand) and whether it
    // lies on a plate line in the mesh (0..1); version 3: its distance to the nearest plate line (game units).
    std::vector<float> along;
    std::vector<float> seam;
    std::vector<float> lineDist;
    std::vector<std::vector<std::uint32_t>> chains;  // version 2: the mesh's plate lines, point indices from the elbow's end
    std::vector<std::vector<LineSample>> lines;      // version 3: the normal map's plate lines
    std::vector<std::vector<LineSample>> streams;    // version 4: the channels (streams along the forearm, steered by the lines)
    std::size_t Points() const { return first.empty() ? 0 : first.size() - 1; }
};

// A vertex of a plate line or a channel on the posed surface (LineVertices).
struct LineVertex {
    ik::Vec3 pos;
    ik::Vec3 normal;
    std::uint32_t corner = 0;  // a point of its triangle (for its part and its place along the arm)
    bool start = false;        // the first of its line
    bool stream = false;       // a channel's (else a plate line's)
};

// Nullopt (with `why`) for anything that isn't the builder's file: a wrong magic or version, a truncated record, an index or
// a number out of range. Nothing in the bytes is trusted.
std::optional<Shell> Parse(std::string_view bytes, std::string* why = nullptr);

// The triangles' edges, each once (first < second): the wireframe.
std::vector<std::pair<std::uint32_t, std::uint32_t>> Edges(Shell const& shell);

// Each carrier's bone index in the live skeleton (names compared ASCII case-insensitively), -1 where the skeleton lacks it.
std::vector<int> Bind(Shell const& shell, std::span<std::string const> boneNames);

struct Posed {
    std::vector<ik::Vec3> points;   // in the pose's space (the component's)
    std::vector<ik::Vec3> normals;  // unit
    std::size_t unbound = 0;        // points none of whose carriers are on the skeleton (left at the origin)
};
// Every point and normal posed linearly by its carriers' bones, as the GPU skins the mesh: `pose` the skeleton's bones in the
// component's space (SpaceBases). A carrier missing from the skeleton or the pose drops out and the rest are renormalised.
void Pose(Shell const& shell, std::span<int const> carrierBone, std::span<ik::Transform const> pose, Posed& out);

// A plate line's sample on the posed surface: its triangle's posed corners blended by its weights (and their normals). False for a
// sample whose triangle is out of range.
bool PlaceSample(Shell const& shell, Posed const& posed, LineSample const& sample, ik::Vec3& point, ik::Vec3& normal);

// Every channel's (and, with `plateLines`, every plate line's: the mesh's chains and the normal map's) vertices on the posed surface,
// each line's first placed vertex flagged (a sample that can't be placed is skipped without joining two lines). Appended to `out`.
void LineVertices(Shell const& shell, Posed const& posed, bool plateLines, std::vector<LineVertex>& out);

} // namespace mevr::vr::arm_shell
