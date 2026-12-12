// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <span>
#include <string>

// The game's own console faces in our material (research/130 5g; the owner, 2026-12-11: as if our console were the car's own).
// Our parts package (`mevr-skycar parts-build --restyle`) ends with a section in the dash's material whose triangles are
// placeholders: one point each, drawn as nothing. As the chase level loads, the host keeps the creation bytes of the player's
// cutscene car's skinned vertex buffer and index buffer (their sizes and hashes in SkycarRestyleTable.inc); from them this
// module works out, for each listed triangle of the car, its corners in the taxi's frame and its normals, and arms two fills
// (HostServices v54): when our package's position and tangent buffers are created, their placeholder records are written with
// those. Once both fills were done, game/SkycarHide hides the car's own copies of the triangles. Until then (an older host, a
// car or package that differs) the game's faces stay as they are and the placeholders draw nothing.
namespace mevr::game::skycar_restyle {
#if defined(MEVR_GAME_LE2)
using VertexCopier = bool (*)(std::uint32_t byteWidth, std::uint64_t hash, void* out);
using FillArmer = int (*)(std::uint32_t stride, std::uint32_t prefix, std::uint32_t count, void const* match, void const* replace);
using FillCounter = unsigned (*)(int id);
// Game thread, each tick: the host's services (null from an older host). The first call asks the host to watch for the car's
// vertex buffer; once its bytes and the index buffer's are in, the fills are armed.
void SetHost(VertexCopier copier, FillArmer armer, FillCounter counter);
// Whether our package's section holds the car's faces (both fills done at least once).
bool Filled();
// The car's triangles our section draws (their numbers in its index buffer).
std::span<std::uint32_t const> Triangles();
// What it found and did.
std::string Status();
#endif
} // namespace mevr::game::skycar_restyle
