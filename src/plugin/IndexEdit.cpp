// SPDX-License-Identifier: MIT
#include "plugin/IndexEdit.hpp"

#include "core/Hook.hpp"
#if defined(MEVR_WITH_HALCYON_LE2)
#include "plugin/SkycarControls.hpp"
#endif
#include "core/Log.hpp"

#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

namespace mevr::host::index_edit {
namespace {

struct Edit {
    ID3D11Buffer* buffer = nullptr;  // AddRef'd until done
    std::uint32_t indexSize = 0;
    std::vector<std::uint32_t> triangles;
};

struct Kept {
    ID3D11Buffer* buffer = nullptr;  // AddRef'd
    std::vector<std::uint8_t> original;
    std::uint32_t width = 0;
    std::uint64_t hash = 0;  // a watched buffer's (0: kept only for an edit)
    bool edited = false;
};

struct Watch {
    std::uint32_t width = 0;
    std::uint64_t hash = 0;
    bool vertex = false;  // a vertex buffer's (v54: only its bytes are kept), else an index buffer's
};

// v54: a watched vertex buffer's creation bytes.
struct VertexKept {
    std::uint32_t width = 0;
    std::uint64_t hash = 0;
    std::vector<std::uint8_t> bytes;
};

// v54: a fill armed by the mod: a vertex buffer whose last `count` records of `stride` bytes each begin with `match`'s `prefix`
// bytes is created with them replaced by `replace`'s.
struct Fill {
    int id = 0;
    std::uint32_t stride = 0, prefix = 0, count = 0;
    std::vector<std::uint8_t> match, replace;
    unsigned fired = 0;
};

std::mutex gLock;  // never held across a call into d3d11 that can create a buffer of a watched width
std::vector<Edit> gPending;
std::vector<Kept> gKept;
std::vector<Watch> gWatches;
std::vector<VertexKept> gVertexKept;
std::vector<Fill> gFills;
std::atomic<int> gFillsArmed{0};  // the hook's lock-free first look
int gNextFill = 1;
constexpr std::size_t kMaxFills = 4;
constexpr int kMaxWatchWidths = 4;
std::atomic<std::uint32_t> gWatchWidths[kMaxWatchWidths]{};  // the CreateBuffer hook's lock-free first look

hook::Context* gInit = nullptr;
bool gHookTried = false;  // render thread
using CreateBufferFn = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, D3D11_BUFFER_DESC const*, D3D11_SUBRESOURCE_DATA const*, ID3D11Buffer**);
CreateBufferFn gCreateBufferOrig = nullptr;
std::atomic<unsigned> gMismatches{0};

bool Watched(std::uint32_t width) {
    for (auto const& w : gWatchWidths) {
        if (w.load(std::memory_order_relaxed) == width) return true;
    }
    return false;
}

// Under gLock: watch for a buffer of `width` bytes hashing to `hash` from now on (once).
void WatchFor(std::uint32_t width, std::uint64_t hash, bool vertex) {
    for (Watch const& w : gWatches) {
        if (w.vertex == vertex && w.width == width && w.hash == hash) return;
    }
    gWatches.push_back({width, hash, vertex});
    bool slot = false;
    for (auto& w : gWatchWidths) {
        std::uint32_t empty = 0;
        if (w.load() == width || w.compare_exchange_strong(empty, width)) {
            slot = true;
            break;
        }
    }
    log::Info("index edit: watching for {} buffer of {} bytes, hash 0x{:016X}{}", vertex ? "a vertex" : "an index", width, hash,
        slot ? "" : " (no slot left: not watched)");
}

// v54: the vertex buffer about to be created with an armed fill's bytes, into `filled`; false when no fill matches its tail.
bool FillTail(D3D11_BUFFER_DESC const& desc, void const* source, std::vector<std::uint8_t>& filled) {
    std::lock_guard guard(gLock);
    auto const* bytes = static_cast<std::uint8_t const*>(source);
    for (Fill& f : gFills) {
        std::uint64_t const tail = static_cast<std::uint64_t>(f.count) * f.stride;
        if (f.stride == 0 || desc.ByteWidth % f.stride != 0 || tail > desc.ByteWidth) continue;
        std::size_t const at = desc.ByteWidth - static_cast<std::size_t>(tail);
        bool same = true;
        for (std::uint32_t r = 0; r < f.count && same; ++r) {
            same = std::memcmp(bytes + at + std::size_t{r} * f.stride, f.match.data() + std::size_t{r} * f.prefix, f.prefix) == 0;
        }
        if (!same) continue;
        filled.assign(bytes, bytes + desc.ByteWidth);
        for (std::uint32_t r = 0; r < f.count; ++r) {
            std::memcpy(filled.data() + at + std::size_t{r} * f.stride, f.replace.data() + std::size_t{r} * f.prefix, f.prefix);
        }
        ++f.fired;
        log::Info("index edit: fill {} done in a vertex buffer of {} bytes ({} records of {} bytes, the first {} of each), {} so far",
            f.id, desc.ByteWidth, f.count, f.stride, f.prefix, f.fired);
        return true;
    }
    return false;
}

// v54: a watched vertex buffer's bytes kept (the newest wins).
void KeepVertex(D3D11_BUFFER_DESC const& desc, void const* source) {
    std::uint64_t const hash = Hash(source, desc.ByteWidth);
    std::lock_guard guard(gLock);
    bool wanted = false;
    for (Watch const& w : gWatches) wanted = wanted || (w.vertex && w.width == desc.ByteWidth && w.hash == hash);
    if (!wanted) {
        if (gMismatches.fetch_add(1) < 8) {
            log::Info("index edit: a vertex buffer of a watched size ({} bytes) with another hash 0x{:016X}", desc.ByteWidth, hash);
        }
        return;
    }
    std::erase_if(gVertexKept, [&](VertexKept const& k) { return k.width == desc.ByteWidth && k.hash == hash; });
    auto const* bytes = static_cast<std::uint8_t const*>(source);
    gVertexKept.push_back(VertexKept{desc.ByteWidth, hash, std::vector<std::uint8_t>(bytes, bytes + desc.ByteWidth)});
    log::Info("index edit: met the watched vertex buffer ({} bytes, hash 0x{:016X})", desc.ByteWidth, hash);
}

HRESULT STDMETHODCALLTYPE CreateBufferHook(ID3D11Device* device, D3D11_BUFFER_DESC const* desc, D3D11_SUBRESOURCE_DATA const* data,
    ID3D11Buffer** out) {
    bool const vertex = desc != nullptr && data != nullptr && data->pSysMem != nullptr && desc->ByteWidth != 0 &&
        (desc->BindFlags & D3D11_BIND_VERTEX_BUFFER) != 0;
    D3D11_SUBRESOURCE_DATA changed{};
    std::vector<std::uint8_t> filled;
    if (vertex && gFillsArmed.load(std::memory_order_relaxed) > 0) {
        try {
            if (FillTail(*desc, data->pSysMem, filled)) {
                changed = *data;
                changed.pSysMem = filled.data();
                data = &changed;
            }
        } catch (...) {
        }
    }
    HRESULT const result = gCreateBufferOrig(device, desc, data, out);
    if (FAILED(result) || desc == nullptr || out == nullptr || *out == nullptr || data == nullptr || data->pSysMem == nullptr ||
        desc->ByteWidth == 0 || !Watched(desc->ByteWidth)) {
        return result;
    }
    if (vertex) {
        try {
            KeepVertex(*desc, data->pSysMem);
        } catch (...) {
        }
        return result;
    }
    if ((desc->BindFlags & D3D11_BIND_INDEX_BUFFER) == 0) return result;
    std::uint64_t const hash = Hash(data->pSysMem, desc->ByteWidth);
    try {
        std::lock_guard guard(gLock);
        bool wanted = false;
        for (Watch const& w : gWatches) wanted = wanted || (!w.vertex && w.width == desc->ByteWidth && w.hash == hash);
        if (!wanted) {
            if (gMismatches.fetch_add(1) < 8) {
                log::Info("index edit: an index buffer of a watched size ({} bytes) with another hash 0x{:016X}", desc->ByteWidth, hash);
            }
            return result;
        }
        // The newest one wins: an older copy no edit holds is let go (its level is gone or going).
        for (std::size_t i = gKept.size(); i-- > 0;) {
            if (gKept[i].hash == hash && gKept[i].width == desc->ByteWidth && !gKept[i].edited) {
                gKept[i].buffer->Release();
                gKept.erase(gKept.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        Kept kept;
        auto const* bytes = static_cast<std::uint8_t const*>(data->pSysMem);
        kept.original.assign(bytes, bytes + desc->ByteWidth);
        kept.width = desc->ByteWidth;
        kept.hash = hash;
        (*out)->AddRef();
        kept.buffer = *out;
        gKept.push_back(std::move(kept));
        log::Info("index edit: met the watched index buffer ({} bytes, hash 0x{:016X}, usage {})", desc->ByteWidth, hash,
            static_cast<int>(desc->Usage));
    } catch (...) {
    }
    return result;
}

void InstallHook(ID3D11DeviceContext* context) {
    gHookTried = true;
    if (gInit == nullptr) return;
    ID3D11Device* device = nullptr;
    context->GetDevice(&device);
    if (device == nullptr) return;
#if defined(MEVR_WITH_HALCYON_LE2)
    skycar::InstallAmber(*gInit,device,context);
#endif
    void* const target = (*reinterpret_cast<void***>(device))[3];  // ID3D11Device::CreateBuffer
    device->Release();
    if (!hook::Install(*gInit, "ID3D11Device::CreateBuffer", target, reinterpret_cast<void*>(&CreateBufferHook),
            reinterpret_cast<void**>(&gCreateBufferOrig))) {
        log::Warn("index edit: ID3D11Device::CreateBuffer couldn't be hooked; no mesh's triangles can be hidden");
    }
}

bool ReadBack(ID3D11DeviceContext* context, ID3D11Buffer* buffer, D3D11_BUFFER_DESC const& desc, std::vector<std::uint8_t>& out) {
    ID3D11Device* device = nullptr;
    context->GetDevice(&device);
    if (device == nullptr) return false;
    D3D11_BUFFER_DESC staging{};
    staging.ByteWidth = desc.ByteWidth;
    staging.Usage = D3D11_USAGE_STAGING;
    staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Buffer* copy = nullptr;
    HRESULT const made = device->CreateBuffer(&staging, nullptr, &copy);
    device->Release();
    if (FAILED(made) || copy == nullptr) {
        log::Warn("index edit: no staging buffer (0x{:08X})", static_cast<unsigned>(made));
        return false;
    }
    context->CopyResource(copy, buffer);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    bool ok = false;
    if (SUCCEEDED(context->Map(copy, 0, D3D11_MAP_READ, 0, &mapped))) {
        out.assign(static_cast<std::uint8_t const*>(mapped.pData), static_cast<std::uint8_t const*>(mapped.pData) + desc.ByteWidth);
        context->Unmap(copy, 0);
        ok = true;
    }
    copy->Release();
    return ok;
}

void Write(ID3D11DeviceContext* context, ID3D11Buffer* buffer, D3D11_BUFFER_DESC const& desc, std::vector<std::uint8_t> const& bytes) {
    if (desc.Usage == D3D11_USAGE_DYNAMIC) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            std::memcpy(mapped.pData, bytes.data(), bytes.size());
            context->Unmap(buffer, 0);
        }
    } else {
        context->UpdateSubresource(buffer, 0, nullptr, bytes.data(), 0, 0);
    }
}

void Collapse(std::vector<std::uint8_t>& bytes, std::uint32_t indexSize, std::vector<std::uint32_t> const& triangles) {
    std::size_t const count = bytes.size() / indexSize / 3;
    for (std::uint32_t const t : triangles) {
        if (t >= count) continue;
        if (indexSize == 4) {
            auto* const i = reinterpret_cast<std::uint32_t*>(bytes.data()) + std::size_t{t} * 3;
            i[1] = i[2] = i[0];
        } else {
            auto* const i = reinterpret_cast<std::uint16_t*>(bytes.data()) + std::size_t{t} * 3;
            i[1] = i[2] = i[0];
        }
    }
}

Kept* KeptFor(ID3D11Buffer* buffer) {
    for (Kept& k : gKept) {
        if (k.buffer == buffer) return &k;
    }
    return nullptr;
}

void Do(ID3D11DeviceContext* context, Edit const& edit) {
    D3D11_BUFFER_DESC desc{};
    edit.buffer->GetDesc(&desc);
    std::vector<std::uint8_t> bytes;
    {
        std::lock_guard guard(gLock);
        Kept* const kept = KeptFor(edit.buffer);
        if (edit.triangles.empty()) {
            if (kept == nullptr || !kept->edited) return;
            bytes = kept->original;
            kept->edited = false;
            if (kept->hash == 0) {
                kept->buffer->Release();
                *kept = std::move(gKept.back());
                gKept.pop_back();
            }
        } else if (kept != nullptr) {
            bytes = kept->original;
            kept->edited = true;
        }
    }
    if (edit.triangles.empty()) {
        Write(context, edit.buffer, desc, bytes);
        log::Info("index edit: {} bytes put back", desc.ByteWidth);
        return;
    }
    if (bytes.empty()) {
        // Not a watched buffer: read it back (outside the lock: the staging buffer is created through the hook) and keep that.
        if (!ReadBack(context, edit.buffer, desc, bytes)) {
            log::Warn("index edit: the buffer couldn't be read back; nothing hidden");
            return;
        }
        std::lock_guard guard(gLock);
        if (Kept* const kept = KeptFor(edit.buffer)) {
            bytes = kept->original;
            kept->edited = true;
        } else {
            edit.buffer->AddRef();
            gKept.push_back(Kept{edit.buffer, bytes, desc.ByteWidth, 0, true});
        }
    }
    Collapse(bytes, edit.indexSize, edit.triangles);
    Write(context, edit.buffer, desc, bytes);
    log::Info("index edit: {} triangles hidden in {} bytes (usage {})", edit.triangles.size(), desc.ByteWidth, static_cast<int>(desc.Usage));
}

} // namespace

std::uint64_t Hash(void const* bytes, std::size_t size) noexcept {
    std::uint64_t hash = 14695981039346656037ull;
    auto const* p = static_cast<std::uint8_t const*>(bytes);
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= p[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

void Install(hook::Context& init) noexcept { gInit = &init; }

void* Find(std::uint32_t byteWidth, std::uint64_t hash) noexcept {
    try {
        std::lock_guard guard(gLock);
        WatchFor(byteWidth, hash, false);
        for (std::size_t i = gKept.size(); i-- > 0;) {
            if (gKept[i].width == byteWidth && gKept[i].hash == hash) {
                gKept[i].buffer->AddRef();
                return gKept[i].buffer;
            }
        }
    } catch (...) {
    }
    return nullptr;
}

bool Queue(void* raw, std::uint32_t indexSize, std::uint32_t const* triangles, std::uint32_t count) noexcept {
    auto* const buffer = static_cast<ID3D11Buffer*>(raw);
    if (buffer == nullptr || (indexSize != 2 && indexSize != 4) || (count > 0 && triangles == nullptr)) return false;
    D3D11_BUFFER_DESC desc{};
    buffer->GetDesc(&desc);
    if (desc.Usage == D3D11_USAGE_IMMUTABLE || desc.Usage == D3D11_USAGE_STAGING || (desc.BindFlags & D3D11_BIND_INDEX_BUFFER) == 0 ||
        desc.ByteWidth % (indexSize * 3) != 0) {
        log::Warn("index edit: refused (usage {}, bind 0x{:X}, {} bytes)", static_cast<int>(desc.Usage), desc.BindFlags, desc.ByteWidth);
        return false;
    }
    try {
        std::vector<std::uint32_t> list(triangles, triangles + count);
        std::lock_guard guard(gLock);
        for (Edit& e : gPending) {
            if (e.buffer == buffer) {
                e.indexSize = indexSize;
                e.triangles = std::move(list);
                return true;
            }
        }
        buffer->AddRef();
        gPending.push_back(Edit{buffer, indexSize, std::move(list)});
        return true;
    } catch (...) {
        return false;
    }
}

bool Copy(std::uint32_t byteWidth, std::uint64_t hash, void* out) noexcept {
    if (out == nullptr || byteWidth == 0) return false;
    try {
        std::lock_guard guard(gLock);
        bool index = false;
        for (Watch const& w : gWatches) index = index || (!w.vertex && w.width == byteWidth && w.hash == hash);
        if (!index) WatchFor(byteWidth, hash, true);
        for (std::size_t i = gVertexKept.size(); i-- > 0;) {
            if (gVertexKept[i].width == byteWidth && gVertexKept[i].hash == hash) {
                std::memcpy(out, gVertexKept[i].bytes.data(), byteWidth);
                return true;
            }
        }
        // An index buffer the mod already watches (findIndexBuffer) is kept too: its creation bytes.
        for (std::size_t i = gKept.size(); i-- > 0;) {
            if (gKept[i].width == byteWidth && gKept[i].hash == hash && gKept[i].original.size() == byteWidth) {
                std::memcpy(out, gKept[i].original.data(), byteWidth);
                return true;
            }
        }
    } catch (...) {
    }
    return false;
}

int ArmFill(std::uint32_t stride, std::uint32_t prefix, std::uint32_t count, void const* match, void const* replace) noexcept {
    if (stride == 0 || prefix == 0 || prefix > stride || count == 0 || match == nullptr || replace == nullptr) return 0;
    try {
        std::size_t const size = std::size_t{count} * prefix;
        auto const* m = static_cast<std::uint8_t const*>(match);
        auto const* r = static_cast<std::uint8_t const*>(replace);
        std::lock_guard guard(gLock);
        for (Fill& f : gFills) {
            if (f.stride == stride && f.prefix == prefix && f.count == count && std::memcmp(f.match.data(), m, size) == 0) {
                f.replace.assign(r, r + size);
                return f.id;
            }
        }
        if (gFills.size() >= kMaxFills) {
            log::Warn("index edit: a fill refused ({} armed already)", gFills.size());
            return 0;
        }
        Fill f;
        f.id = gNextFill++;
        f.stride = stride;
        f.prefix = prefix;
        f.count = count;
        f.match.assign(m, m + size);
        f.replace.assign(r, r + size);
        gFills.push_back(std::move(f));
        gFillsArmed.store(static_cast<int>(gFills.size()));
        log::Info("index edit: fill {} armed ({} records of {} bytes, the first {} of each)", gFills.back().id, count, stride, prefix);
        return gFills.back().id;
    } catch (...) {
        return 0;
    }
}

unsigned Fills(int id) noexcept {
    try {
        std::lock_guard guard(gLock);
        for (Fill const& f : gFills) {
            if (f.id == id) return f.fired;
        }
    } catch (...) {
    }
    return 0;
}

void Apply(ID3D11DeviceContext* context) noexcept {
    if (context == nullptr || gInit == nullptr) return;
    if (!gHookTried) InstallHook(context);
    std::vector<Edit> pending;
    {
        std::lock_guard guard(gLock);
        if (gPending.empty()) return;
        pending.swap(gPending);
    }
    for (Edit const& edit : pending) {
        try {
            Do(context, edit);
        } catch (...) {
            log::Warn("index edit: failed (out of memory)");
        }
        edit.buffer->Release();
    }
}

void ResetModState() noexcept {
    std::vector<Edit> dropped;
    {
        std::lock_guard guard(gLock);
        dropped.swap(gPending);
        gFills.clear();
        gFillsArmed.store(0, std::memory_order_release);
    }
    for (Edit const& edit : dropped) {
        if (edit.buffer != nullptr) {
            edit.buffer->Release();
        }
    }
}

} // namespace mevr::host::index_edit
