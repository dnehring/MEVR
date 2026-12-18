// SPDX-License-Identifier: MIT
// The game's texture samplers with a mip bias while DLSS reconstructs the eyes (plugin/MipBias.hpp, research/78
// "Exhausting DLSS").
#include "plugin/MipBias.hpp"

#include "core/Log.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "core/WriteJournal.hpp"

#include <MinHook.h>
#include <Windows.h>
#include <intrin.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

namespace mevr::host::mip_bias {
namespace {
using Microsoft::WRL::ComPtr;
using SetSamplers = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, ID3D11SamplerState* const*);
constexpr int kPSSetSamplersSlot = 10;   // ID3D11DeviceContext: IUnknown 0-2, DeviceChild 3-6, VSSetConstantBuffers 7 ...

SetSamplers gOriginal = nullptr;
std::atomic<ID3D11DeviceContext*> gContext{nullptr};
std::atomic<float> gBias{0.f};
std::uintptr_t gExeBegin = 0, gExeEnd = 0;

// The game's samplers and their biased copies, render thread only. A flat list: the game makes a handful (8 at Freedom's
// Progress) and sets them about 5,500 times a frame; a hash lookup per sampler cost the render thread about 1 ms a frame
// (measured 2026-12-09). Each entry holds the original, so its address can't be reused by another sampler while listed.
struct Entry {
    ID3D11SamplerState* key = nullptr;
    ID3D11SamplerState* use = nullptr;   // the biased copy, or the original where none is made
    ComPtr<ID3D11SamplerState> original, biased;
};
constexpr std::size_t kMaxEntries = 256;   // past this (samplers of levels gone), the list starts again
std::vector<Entry>& gCache = *new std::vector<Entry>();

d3d11::resources::Registration const gResourceCleanup("MipBias", [] {
    gCache.clear();
});
float gCacheBias = 0.f;
unsigned gMade = 0, gKept = 0, gFailed = 0;
bool gLoggedFirst = false, gLoggedKept = false;
// The game's calls while a bias is set: swapped, or passed through as not the exe's own; logged every 10 s or so.
std::uint64_t gSwapped = 0, gOtherCaller = 0, gNextLogMs = 0;
std::uintptr_t gFirstOtherCaller = 0;
std::atomic<bool> gEverCalled{false};
std::uint64_t gInstalledMs = 0;
bool gLoggedSilence = false;

std::string ModuleOf(std::uintptr_t address) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(address), &module) || module == nullptr)
        return std::format("{:#x}", address);
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(module, path, MAX_PATH);
    std::wstring const name = std::filesystem::path(path).filename().wstring();
    std::string narrow;
    for (wchar_t c : name) narrow += static_cast<char>(c < 128 ? c : L'?');
    return std::format("{}+{:#x}", narrow, address - reinterpret_cast<std::uintptr_t>(module));
}

ID3D11SamplerState* Make(ID3D11SamplerState* sampler, float bias) {
    Entry entry;
    entry.key = sampler;
    entry.original = sampler;
    D3D11_SAMPLER_DESC desc{};
    sampler->GetDesc(&desc);
    // Comparison (shadow) and min/max reduction filters stay as they are, and so do samplers that never leave mip 0.
    bool const reduction = (static_cast<unsigned>(desc.Filter) & 0x180u) != 0;
    if (!reduction && desc.MaxLOD > desc.MinLOD) {
        desc.MipLODBias = std::clamp(desc.MipLODBias + bias, D3D11_MIP_LOD_BIAS_MIN, D3D11_MIP_LOD_BIAS_MAX);
        ComPtr<ID3D11Device> device;
        sampler->GetDevice(&device);
        if (device != nullptr && SUCCEEDED(device->CreateSamplerState(&desc, &entry.biased))) {
            ++gMade;
            if (!gLoggedFirst) {
                gLoggedFirst = true;
                log::Info("mip bias: the game's first sampler with mips biased by {:.2f} (filter {:#x}, its own bias {:.2f})",
                          bias, static_cast<unsigned>(desc.Filter), desc.MipLODBias - bias);
            }
        } else {
            entry.biased.Reset();
            ++gFailed;
        }
    } else {
        ++gKept;
        if (!gLoggedKept) {
            gLoggedKept = true;
            log::Info("mip bias: the game's first sampler kept as it is (filter {:#x}, LOD {:.1f} to {:.1f})",
                      static_cast<unsigned>(desc.Filter), desc.MinLOD, desc.MaxLOD);
        }
    }
    entry.use = entry.biased ? entry.biased.Get() : sampler;
    gCache.push_back(std::move(entry));
    return gCache.back().use;
}

inline ID3D11SamplerState* Biased(ID3D11SamplerState* sampler, float bias) {
    if (sampler == nullptr) return nullptr;
    for (Entry const& entry : gCache)
        if (entry.key == sampler) return entry.use;
    return Make(sampler, bias);
}

void Report() {
    std::uint64_t const now = GetTickCount64();
    if (now < gNextLogMs) return;
    if (gNextLogMs)
        log::Info("mip bias: {} of the game's calls swapped, {} from outside the exe passed (first {}); {} samplers biased, "
                  "{} kept, {} failed", gSwapped, gOtherCaller,
                  gFirstOtherCaller ? ModuleOf(gFirstOtherCaller) : std::string("none"), gMade, gKept, gFailed);
    gNextLogMs = now + 10000;
    gSwapped = gOtherCaller = 0;
}

void STDMETHODCALLTYPE PSSetSamplersHook(ID3D11DeviceContext* context, UINT start, UINT count,
    ID3D11SamplerState* const* samplers) {
    float const bias = gBias.load(std::memory_order_relaxed);
    if (bias == 0.f || context != gContext.load(std::memory_order_relaxed) || samplers == nullptr || count == 0 ||
        count > D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT) {
        gOriginal(context, start, count, samplers);
        return;
    }
    if (!gEverCalled.load(std::memory_order_relaxed)) gEverCalled.store(true, std::memory_order_relaxed);
    auto const caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    if (caller < gExeBegin || caller >= gExeEnd) {
        ++gOtherCaller;
        if (!gFirstOtherCaller) gFirstOtherCaller = caller;
        gOriginal(context, start, count, samplers);
        return;
    }
    if ((++gSwapped & 0xFFFF) == 0) Report();
    if (bias != gCacheBias) {
        if (!gCache.empty())
            log::Info("mip bias: {} samplers biased by {:.2f}, {} kept, {} failed; now {:.2f}", gMade, gCacheBias, gKept,
                      gFailed, bias);
        gCache.clear();
        gCacheBias = bias;
        gMade = gKept = gFailed = 0;
    }
    // Started again only between calls, so no copy handed out in this call loses its last reference before d3d11 takes it.
    if (gCache.size() > kMaxEntries - D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT) gCache.clear();
    ID3D11SamplerState* swapped[D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT];
    for (UINT i = 0; i < count; ++i) swapped[i] = Biased(samplers[i], bias);
    gOriginal(context, start, count, swapped);
}
} // namespace

void Install(ID3D11DeviceContext* gameContext) noexcept {
    if (gameContext == nullptr || gOriginal != nullptr) return;
    auto* const exe = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
    auto const* const dos = reinterpret_cast<IMAGE_DOS_HEADER const*>(exe);
    auto const* const nt = reinterpret_cast<IMAGE_NT_HEADERS const*>(exe + dos->e_lfanew);
    gExeBegin = reinterpret_cast<std::uintptr_t>(exe);
    gExeEnd = gExeBegin + nt->OptionalHeader.SizeOfImage;
    // The function itself, not the vtable slot: this game calls some context functions through pointers it kept, so a
    // patched slot never hears them (measured 2026-12-09: no call in 10 s; Halcyon's ClearDepthStencilView note says the same).
    void** const vtable = *reinterpret_cast<void***>(gameContext);
    void* const target = vtable[kPSSetSamplersSlot];
    gContext.store(gameContext, std::memory_order_relaxed);
    MH_STATUS const started = MH_Initialize();
    MH_STATUS made = started == MH_OK || started == MH_ERROR_ALREADY_INITIALIZED
                         ? MH_CreateHook(target, reinterpret_cast<void*>(&PSSetSamplersHook),
                                         reinterpret_cast<void**>(&gOriginal))
                         : started;
    if (made == MH_OK) made = MH_EnableHook(target);
    if (made != MH_OK) {
        log::Warn("mip bias: d3d11's PSSetSamplers couldn't be hooked (MinHook {}): no texture bias", static_cast<int>(made));
        gContext.store(nullptr, std::memory_order_relaxed);
        if (gOriginal == nullptr) gOriginal = reinterpret_cast<SetSamplers>(target);   // tried once; never again
        return;
    }
    write_journal::Wrote("MipBias.PSSetSamplers", target, 16);
    gInstalledMs = GetTickCount64();
    log::Info("mip bias: d3d11's PSSetSamplers hooked at {} (the game's context {}), bias {:.2f}", target,
              static_cast<void*>(gameContext), gBias.load(std::memory_order_relaxed));
}

void SetBias(float bias) noexcept {
    gBias.store(bias, std::memory_order_relaxed);
    if (gOriginal != nullptr && !gLoggedSilence && GetTickCount64() > gInstalledMs + 10000 &&
        !gEverCalled.load(std::memory_order_relaxed)) {
        gLoggedSilence = true;
        log::Warn("mip bias: no PSSetSamplers call reached the hook in 10 s");
    }
}

float Bias() noexcept { return gBias.load(std::memory_order_relaxed); }

} // namespace mevr::host::mip_bias
