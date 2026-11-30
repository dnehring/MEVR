// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/HandContact.hpp"
#include "core/ik/Rigid.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The hands' collision shapes fitted to each character's own model (research/104 section 3.1, tier A): `mevr-rig contact fit-all`
// reads the player's game files (MEVR Setup runs it, install/Bodies BuildContact) and writes ONE file per game,
// %LOCALAPPDATA%\MEVR\rig\<GAME>\contact-shapes.bin: for every character mesh the capsules fitted just under its skin, each in the
// bone's own bind frame. This module reads that file, finds a mesh's record, binds its carrier bones to the live skeleton and
// places the capsules of the bones near the hand into the request (hand_contact::Capsule, Part::Body), so a hand stops at a
// krogan's chest or a woman's bust, not at a bone's tube. Engine-agnostic; tested offline (tests/ContactShapesTests.cpp).
//
// The file (little endian): "MEVRCS01", u32 version 1, u64 stamp, u32 meshCount, then per mesh: u16 nameLen + name (UTF-8), u32
// vertices, u16 bones (the skeleton's count: the check that the live mesh is this one), u16 carrierCount + each carrier's bone
// name (u16 len + bytes), u32 shapeCount, then per shape u16 carrier, f32 a[3], f32 b[3], f32 radius, in game units.
namespace mevr::ik::contact_shapes {

struct Shape {
    std::uint16_t carrier = 0;  // index into MeshShapes::carriers
    Vec3 a;                     // the capsule's ends in the carrier bone's frame
    Vec3 b;
    double radius = 0.0;
};

struct MeshShapes {
    std::string name;
    std::uint32_t vertices = 0;
    std::uint16_t bones = 0;
    std::vector<std::string> carriers;   // bone names
    std::vector<Shape> shapes;           // grouped by carrier (the parser sorts them)
    std::vector<std::uint32_t> first;    // per carrier the index of its first shape; one more entry, the end
    std::vector<double> extent;          // per carrier: the farthest a shape's edge reaches from the bone's origin (bone units)
};

class File {
public:
    // Nullopt (with `why`) for anything that isn't the builder's file: a wrong magic or version, a truncated record, a carrier or
    // radius out of range. Nothing in the bytes is trusted.
    static std::optional<File> Parse(std::string_view bytes, std::string* why = nullptr);

    std::uint64_t Stamp() const { return stamp_; }
    std::size_t MeshCount() const { return meshes_.size(); }
    std::size_t ShapeCount() const;
    // The record for a mesh asset by its name and its skeleton's bone count (the live mesh must be the one that was fitted:
    // another bone count is another mesh with the same name). `vertices` 0: any; else the one with that count if there is one.
    MeshShapes const* Find(std::string_view name, int bones, std::uint32_t vertices = 0) const;

private:
    std::uint64_t stamp_ = 0;
    std::vector<MeshShapes> meshes_;  // sorted by name, then vertices
};

// Each carrier's bone index in the live skeleton (names compared ASCII case-insensitively), -1 where the skeleton lacks it.
std::vector<int> Bind(MeshShapes const& mesh, std::span<std::string const> boneNames);

// Appends the capsules of the carriers whose bones are near `centre` to `out` (Part::Body): `pose` the skeleton's bones in the
// mesh's component space, `toRequest` that space to the request's (a hand's drawn space), `scale` the request's units per
// component unit (a uniform scale), `reach` how far from `centre` a capsule can matter (request units), the hand's radius
// included by the caller. A carrier whose bone and extent lie farther than `reach` is passed over whole; a shape whose edge
// does is too. Returns the number appended.
std::size_t Place(MeshShapes const& mesh, std::span<int const> carrierBone, std::span<Transform const> pose, Affine const& toRequest,
                  double scale, Vec3 centre, double reach, std::vector<hand_contact::Capsule>& out);

} // namespace mevr::ik::contact_shapes
