// SPDX-License-Identifier: MIT
#pragma once
#include <d3d11.h>

#include <cstddef>
#include <cstdint>

namespace mevr::hook {
class Context;
}

// Triangles of an engine mesh hidden by editing its D3D11 index buffer, for the mod (HostServices v53 findIndexBuffer and
// editIndexBuffer; game/SkycarHide, research/130).
//
// Finding the buffer: the engine's layout from a mesh to its RHI buffer isn't walked (research/130 5c: four pointers deep from
// the LOD model reached no D3D11 object). Instead the host hooks ID3D11Device::CreateBuffer (installed at the first Present,
// before any level loads) and, for each index buffer the mod asked to watch (its byte width and an FNV-1a 64 hash of its
// initial bytes), keeps the newest one created with those bytes, AddRef'd, and a copy of them.
//
// Editing it: the device is single-threaded, so the mod queues an edit from the game thread and the host does it on the
// render thread at the start of its next Present (the sequels' MevrSeams::PerfPresentBegin). Each edit writes the original
// (the creation bytes, else a read-back) with the listed triangles collapsed to their first corner (drawn as nothing); an edit
// with no triangles writes the original back. The host holds a reference to each buffer it keeps, so a put-back outlives a
// mod unloaded in between.
namespace mevr::host::index_edit {
// Attach: keeps the host's hook context for the CreateBuffer hook.
void Install(hook::Context& init) noexcept;
// Any thread: watch for an index buffer of `byteWidth` bytes whose initial bytes hash to `hash` (from now on); the newest one
// created so far, AddRef'd (the caller releases it), else null.
void* Find(std::uint32_t byteWidth, std::uint64_t hash) noexcept;
// Any thread. `indexSize` 2 or 4; an immutable or staging buffer is refused. Replaces a pending edit of the same buffer.
bool Queue(void* buffer, std::uint32_t indexSize, std::uint32_t const* triangles, std::uint32_t count) noexcept;
// v54 (research/130 5g, the game's console faces in our material): any thread. Watch for a vertex buffer of `byteWidth` bytes
// whose initial bytes hash to `hash` (from now on) and copy the newest one's creation bytes into `out` (`byteWidth` bytes; an
// index buffer Find watches is served too); false while none was met.
bool Copy(std::uint32_t byteWidth, std::uint64_t hash, void* out) noexcept;
// v54, any thread: from now on a vertex buffer whose last `count` records of `stride` bytes each begin with `match`'s `prefix`
// bytes is created with those replaced by `replace`'s (the CreateBuffer hook, before the call). Arming the same match again
// updates its replacement. Up to 4 fills; an id, else 0.
int ArmFill(std::uint32_t stride, std::uint32_t prefix, std::uint32_t count, void const* match, void const* replace) noexcept;
// v54: how many buffers fill `id` changed.
unsigned Fills(int id) noexcept;
// Render thread: the hook installed once, then the pending edits done.
void Apply(ID3D11DeviceContext* context) noexcept;
// Mod unload / reload: clears armed vertex fills and discards unapplied pending edits.
void ResetModState() noexcept;
// FNV-1a 64 (the hash Find takes).
std::uint64_t Hash(void const* bytes, std::size_t size) noexcept;
} // namespace mevr::host::index_edit
