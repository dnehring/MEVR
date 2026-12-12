// SPDX-License-Identifier: MIT
#include "game/SkycarHide.hpp"

#include "game/SkycarRestyle.hpp"

#if defined(MEVR_GAME_LE2)
#include "core/Log.hpp"

#include <d3d11.h>

#include <cstdint>
#include <format>
#include <string>
#include <vector>

namespace mevr::game::skycar_hide {
namespace {

struct HideRange {
    std::uint32_t first;
    std::uint32_t count;
};
#include "game/SkycarHideTable.inc"

constexpr std::uint32_t kByteWidth = kMeshTriangles * 3 * kIndexSize;

struct State {
    IndexFinder finder = nullptr;   // the host's (HostServices v53), set each tick
    IndexEditor editor = nullptr;
    bool watching = false;           // the finder asked once, so the host watches from the first tick on
    ID3D11Buffer* buffer = nullptr;  // AddRef'd while its triangles are hidden
    void const* mesh = nullptr;
    bool hidden = false;
    bool restyled = false;           // the console's faces our section draws hidden too (research/130 5g)
    std::string last = "nothing done";
    unsigned hides = 0, shows = 0;
} g;

// The table's triangles, and once our section draws them (skycar_restyle::Filled) the console's faces.
std::vector<std::uint32_t> Triangles(bool restyled) {
    std::vector<std::uint32_t> out;
    for (HideRange const& r : kHideRanges) {
        for (std::uint32_t t = r.first; t < r.first + r.count && t < kMeshTriangles; ++t) out.push_back(t);
    }
    if (restyled) {
        for (std::uint32_t t : skycar_restyle::Triangles()) {
            if (t < kMeshTriangles) out.push_back(t);
        }
    }
    return out;
}

void Note(std::string text, bool warn) {
    if (text == g.last) return;
    g.last = std::move(text);
    if (warn) log::Warn("LE2 Skycar hide: {}", g.last);
    else log::Info("LE2 Skycar hide: {}", g.last);
}

} // namespace

void SetHost(IndexFinder finder, IndexEditor editor) {
    g.finder = finder;
    g.editor = editor;
    if (finder != nullptr && !g.watching) {
        g.watching = true;
        if (void* const found = finder(kByteWidth, kIndexHash)) static_cast<ID3D11Buffer*>(found)->Release();
    }
    // Our section was filled after the car's triangles were hidden (its buffers are made on the render thread after the load):
    // hide again with the console's faces.
    if (g.hidden && g.restyled != skycar_restyle::Filled()) Hide(const_cast<void*>(g.mesh));
}

void Hide(void* mesh) {
    bool const restyled = skycar_restyle::Filled();
    if (g.hidden && g.mesh == mesh && g.restyled == restyled) return;
    if (g.finder == nullptr || g.editor == nullptr) {
        Note("not hidden: the host can't edit index buffers (HostServices v53)", true);
        return;
    }
    if (g.hidden && g.mesh != mesh) Show();
    if (g.buffer != nullptr) {  // the same mesh again (the console's faces now ours): the new edit rewrites the original whole
        g.buffer->Release();
        g.buffer = nullptr;
    }
    g.hidden = false;
    auto* const buffer = static_cast<ID3D11Buffer*>(g.finder(kByteWidth, kIndexHash));
    if (buffer == nullptr) {
        Note(std::format("not hidden: the host met no index buffer of {} bytes with hash 0x{:016X} (created before the host watched?)",
                 kByteWidth, kIndexHash),
            true);
        return;
    }
    std::vector<std::uint32_t> const triangles = Triangles(restyled);
    if (!g.editor(buffer, kIndexSize, triangles.data(), static_cast<std::uint32_t>(triangles.size()))) {
        buffer->Release();
        Note("not hidden: the host refused the edit", true);
        return;
    }
    g.buffer = buffer;
    g.mesh = mesh;
    g.hidden = true;
    g.restyled = restyled;
    ++g.hides;
    D3D11_BUFFER_DESC desc{};
    buffer->GetDesc(&desc);
    g.last.clear();
    Note(std::format("{} of {} triangles hidden{} (index buffer of {} bytes, usage {})", triangles.size(), kMeshTriangles,
             restyled ? std::format(", {} of them the console's faces our section draws", skycar_restyle::Triangles().size()) : "",
             desc.ByteWidth, static_cast<int>(desc.Usage)),
        false);
}

void Show() {
    if (g.buffer == nullptr) return;
    if (g.hidden && g.editor != nullptr && g.editor(g.buffer, kIndexSize, nullptr, 0)) {
        ++g.shows;
        Note("put back", false);
    } else if (g.hidden) {
        Note("couldn't put the triangles back (no editor, or the host refused)", true);
    }
    g.buffer->Release();
    g.buffer = nullptr;
    g.mesh = nullptr;
    g.hidden = false;
}

void Shutdown() { Show(); }

std::string Status() {
    return std::format("hide: {}, hides {}, shows {}, host {}; {}", g.hidden ? "hidden" : "shown", g.hides, g.shows,
        g.finder != nullptr ? "yes" : "no", g.last);
}

std::string Probe() {
    if (g.finder == nullptr) return "the host has no index buffer finder (HostServices v53)";
    auto* const buffer = static_cast<ID3D11Buffer*>(g.finder(kByteWidth, kIndexHash));
    if (buffer == nullptr) return std::format("no index buffer of {} bytes with hash 0x{:016X} met", kByteWidth, kIndexHash);
    D3D11_BUFFER_DESC desc{};
    buffer->GetDesc(&desc);
    buffer->Release();
    return std::format("the car's index buffer: {} bytes, usage {}, bind 0x{:X}", desc.ByteWidth, static_cast<int>(desc.Usage), desc.BindFlags);
}

} // namespace mevr::game::skycar_hide
#endif
