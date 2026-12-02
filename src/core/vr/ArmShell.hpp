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

struct Shell {
    std::uint32_t vertices = 0;              // the mesh's LOD 0 vertex count and ...
    std::uint16_t bones = 0;                 // ... its skeleton's bone count: the check that a live mesh is the one it was cut from
    std::vector<std::string> carriers;       // bone names
    std::vector<std::uint32_t> first;        // per point its first influence; one more entry, the end
    std::vector<Influence> influences;
    std::vector<std::uint32_t> triangles;    // three point indices each
    std::size_t Points() const { return first.empty() ? 0 : first.size() - 1; }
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

} // namespace mevr::vr::arm_shell
