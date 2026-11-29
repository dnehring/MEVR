// SPDX-License-Identifier: MIT
// The display answer for the three games (research/27 7c, research/le2-hdr.md): one policy (Answer), reached from LE1's
// GetDesc1 patch in Halcyon's d3d_capture.cpp (MELEVR::MevrBridge::HdrDisplayDesc forwards here) and from our own hook
// on the sequels (OnFactory). Windows HDR can select a float game output despite DesiredRange=SDR; the default (-1)
// answers SDR to the game. This changes the application's DXGI answer, never Windows/display settings.
#include "plugin/HdrDisplayPolicy.hpp"
#include "plugin/Renderer.hpp"
#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/SettingsFile.hpp"
#include <dxgi1_6.h>
#include <algorithm>
#include <atomic>
#include <format>
#include <mutex>
#include <string>
#include <vector>

namespace mevr::host::hdr_display {
constexpr int kHdrDisplayDefault = -1;
namespace {
int Setting(bool moveOldDefault);
using GetDesc1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGIOutput6*, DXGI_OUTPUT_DESC1*);
std::atomic<int> gHdrAnswerLogs{0};
std::mutex gAnswerMutex;
std::vector<std::string> gAnswerKinds;  // "<output>|<colour space>|<answer>" already logged

// Every IDXGIOutput6 implementation the game can reach has its GetDesc1 slot patched (2026-11-29: only the first adapter's
// first output was, and the owner's ME2 made a float swap chain beside three logged SDR answers while Virtual Desktop's and
// Meta's virtual monitors were installed). The original is kept per vtable.
struct PatchedSlot {
    void** vtable = nullptr;
    GetDesc1Fn real = nullptr;
};
constexpr std::size_t kMaxVtables = 8;
PatchedSlot gGetDesc1[kMaxVtables];
std::atomic<std::size_t> gGetDesc1Count{0};

std::string Narrow(wchar_t const* text) {
    std::string out;
    for (std::size_t i = 0; text != nullptr && text[i] != L'\0' && i < 128; ++i) {
        out.push_back(text[i] < 128 ? static_cast<char>(text[i]) : '?');
    }
    return out;
}

GetDesc1Fn RealGetDesc1(IDXGIOutput6* self) {
    void** const vtable = *reinterpret_cast<void***>(self);
    std::size_t const n = std::min(gGetDesc1Count.load(std::memory_order_acquire), kMaxVtables);
    for (std::size_t i = 0; i < n; ++i) {
        if (gGetDesc1[i].vtable == vtable) {
            return gGetDesc1[i].real;
        }
    }
    return n > 0 ? gGetDesc1[0].real : nullptr;  // never expected: an object whose slot we patched has a vtable we saw
}

HRESULT STDMETHODCALLTYPE GetDesc1Hook(IDXGIOutput6* self, DXGI_OUTPUT_DESC1* desc) {
    GetDesc1Fn const real = self != nullptr ? RealGetDesc1(self) : nullptr;
    HRESULT const hr = real != nullptr ? real(self, desc) : E_FAIL;
    if (FAILED(hr) || desc == nullptr) {
        return hr;
    }
    Answer(desc, false);  // the sequels never had 0 as a default: a 0 in their file is the player's own
    return hr;
}

// ---- The swap chain's own HDR questions and its format at every resize (diagnostics, and the -1 answer) -----------------
using ResizeBuffersFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using CheckColorSpaceSupportFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE, UINT*);
using SetColorSpace1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE);
using ResizeBuffers1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT const*, IUnknown* const*);
ResizeBuffersFn gRealResizeBuffers = nullptr;
CheckColorSpaceSupportFn gRealCheckColorSpaceSupport = nullptr;
SetColorSpace1Fn gRealSetColorSpace1 = nullptr;
ResizeBuffers1Fn gRealResizeBuffers1 = nullptr;
void** gSwapChainVtable = nullptr;
std::atomic<int> gColorSpaceChecks{0};

bool HdrColourSpace(DXGI_COLOR_SPACE_TYPE space) {
    return space == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 || space == DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
}

std::string ContainingOutput(IDXGISwapChain* swapChain) {
    IDXGIOutput* output = nullptr;
    if (swapChain == nullptr || FAILED(swapChain->GetContainingOutput(&output)) || output == nullptr) {
        return "no containing output";
    }
    DXGI_OUTPUT_DESC d{};
    output->GetDesc(&d);
    output->Release();
    return std::format("on {}", Narrow(d.DeviceName));
}

HRESULT STDMETHODCALLTYPE ResizeBuffersHook(IDXGISwapChain* self, UINT count, UINT width, UINT height, DXGI_FORMAT format, UINT flags) {
    HRESULT const hr = gRealResizeBuffers != nullptr ? gRealResizeBuffers(self, count, width, height, format, flags) : E_FAIL;
    DXGI_SWAP_CHAIN_DESC d{};
    if (self != nullptr) {
        self->GetDesc(&d);
    }
    mevr::log::Info("hdr display: the game resized its swap chain: asked {}x{} format {} ({} buffers), now {}x{} format {}, {} "
                    "(hr 0x{:08X}; {} display answers so far)",
        width, height, static_cast<int>(format), count, d.BufferDesc.Width, d.BufferDesc.Height, static_cast<int>(d.BufferDesc.Format),
        ContainingOutput(self), static_cast<unsigned>(hr), AnswersSoFar());
    return hr;
}

HRESULT STDMETHODCALLTYPE ResizeBuffers1Hook(IDXGISwapChain3* self, UINT count, UINT width, UINT height, DXGI_FORMAT format,
                                             UINT const* masks, IUnknown* const* queues) {
    HRESULT const hr = gRealResizeBuffers1 != nullptr ? gRealResizeBuffers1(self, count, width, height, format, masks, queues) : E_FAIL;
    mevr::log::Info("hdr display: the game resized its swap chain (ResizeBuffers1): asked {}x{} format {} (hr 0x{:08X})", width, height,
        static_cast<int>(format), static_cast<unsigned>(hr));
    return hr;
}

// With [Colour] hdrDisplay = -1 an HDR colour space (HDR10 or scRGB) is answered as not presentable, as GetDesc1 answers SDR.
HRESULT STDMETHODCALLTYPE CheckColorSpaceSupportHook(IDXGISwapChain3* self, DXGI_COLOR_SPACE_TYPE space, UINT* support) {
    HRESULT const hr = gRealCheckColorSpaceSupport != nullptr ? gRealCheckColorSpaceSupport(self, space, support) : E_FAIL;
    if (FAILED(hr) || support == nullptr) {
        return hr;
    }
    UINT const was = *support;
    int const want = Setting(false);
    if (want < 0 && HdrColourSpace(space)) {
        *support = 0;
    }
    if (gColorSpaceChecks.fetch_add(1, std::memory_order_relaxed) < 16) {
        mevr::log::Info("hdr display: the game asked whether its swap chain presents colour space {}: supported 0x{:X}, answered "
                        "0x{:X} ([Colour] hdrDisplay = {})",
            static_cast<int>(space), was, *support, want);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE SetColorSpace1Hook(IDXGISwapChain3* self, DXGI_COLOR_SPACE_TYPE space) {
    HRESULT const hr = gRealSetColorSpace1 != nullptr ? gRealSetColorSpace1(self, space) : E_FAIL;
    mevr::log::Info("hdr display: the game set its swap chain's colour space {} (hr 0x{:08X})", static_cast<int>(space),
        static_cast<unsigned>(hr));
    return hr;
}

template <typename Fn>
bool PatchSlot(void** vtable, std::size_t slot, void* hook, Fn* real) {
    void** const at = vtable + slot;
    if (*at == hook) {
        return false;
    }
    DWORD old = 0;
    if (!VirtualProtect(at, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) {
        return false;
    }
    *real = reinterpret_cast<Fn>(*at);
    *at = hook;
    VirtualProtect(at, sizeof(void*), old, &old);
    return true;
}

// [Colour] hdrDisplay as -1, 0 or 1; -1 for a missing or unreadable key. `moveOldDefault` (LE1): a file that says 0,
// LE1's default before 2026-11-14, moves to -1 once ([Colour] hdrDisplayMoved = 1 marks it; a 0 set after that stays).
int Setting(bool moveOldDefault) {
    std::wstring const& path = mevr::host::SettingsPath();
    if (path.empty()) {
        return kHdrDisplayDefault;
    }
    wchar_t text[32]{};
    mevr::vr::settings_file::String(L"Colour", L"hdrDisplay", L"", text, 32, path.c_str());
    std::string narrow;
    for (wchar_t const c : text) {
        if (c == L'\0') {
            break;
        }
        narrow.push_back(c < 128 ? static_cast<char>(c) : '?');
    }
    auto const value = mevr::ini::Number(narrow);
    if (!value) {
        return kHdrDisplayDefault;
    }
    int const want = *value > 0.5 ? 1 : (*value < -0.5 ? -1 : 0);
    if (want != 0 || !moveOldDefault || mevr::vr::settings_file::Int(L"Colour", L"hdrDisplayMoved", 0, path.c_str()) != 0) {
        return want;
    }
    static std::atomic<bool> moved{false};
    if (!moved.exchange(true)) {
        mevr::vr::settings_file::Write(L"Colour", L"hdrDisplay", L"-1", path.c_str());
        mevr::vr::settings_file::Write(L"Colour", L"hdrDisplayMoved", L"1", path.c_str());
        mevr::log::Info("hdr display: [Colour] hdrDisplay = 0 (the default before 2026-11-14) moved to -1 once: the game is "
                        "answered SDR on an HDR display; hdrDisplay = 0 again gives the display's own answer");
    }
    return kHdrDisplayDefault;
}
} // namespace

// research/27 7c: the game takes DXGI_OUTPUT_DESC1::ColorSpace == HDR10 as "HDR capable" and, windowed, drops an HDR
// range to SDR otherwise. [Colour] hdrDisplay:
//    1  an SDR answer becomes HDR10 (10 bits, 1000 nits if the display gives no luminance): the game's HDR range then
//       makes its R16G16B16A16_FLOAT scRGB swapchain without Windows HDR (the eyes get our tonemap)
//    0  the display's own answer
//   -1  (the default on every game since 2026-11-14) an HDR answer becomes SDR: the game keeps its 8-bit SDR frame
//       whatever Windows' HDR switch and [HDR] DesiredRange say. That frame is what the VR renderers are built and
//       measured for; the float path under our tonemaps measured worse than it (research/27 7d); players with HDR
//       monitors reported trouble launching ME1 (the owner, 2026-11-14; gotchas/windows-hdr-desktop).
void Answer(DXGI_OUTPUT_DESC1* desc, bool moveOldDefault) noexcept {
    if (desc == nullptr) {
        return;
    }
    int const want = Setting(moveOldDefault);
    int const was = static_cast<int>(desc->ColorSpace);
    unsigned const wasBits = desc->BitsPerColor;
    bool const hdr = desc->ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    char const* answered = "its own answer";
    if (want > 0 && !hdr) {
        desc->ColorSpace = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        desc->BitsPerColor = 10;
        if (desc->MaxLuminance <= 0.0f) {
            desc->MinLuminance = 0.005f;
            desc->MaxLuminance = 1000.0f;
            desc->MaxFullFrameLuminance = 1000.0f;
        }
        answered = "HDR10: its HDR range makes the float backbuffer without Windows HDR (research/27 7c)";
    } else if (want < 0 && hdr) {
        desc->ColorSpace = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
        desc->BitsPerColor = 8;
        answered = "SDR: the game keeps its 8-bit frame";
    }
    // Every distinct output and answer is logged, whatever the count (the owner's float swap chain of 2026-11-29 followed three
    // logged SDR answers: the one that decided may have come later, from another output); repeats only count.
    std::string const output = Narrow(desc->DeviceName);
    std::string const key = std::format("{}|{}|{}", output, was, answered);
    bool firstOfKind = false;
    {
        std::lock_guard lock(gAnswerMutex);
        if (gAnswerKinds.size() < 64 && std::find(gAnswerKinds.begin(), gAnswerKinds.end(), key) == gAnswerKinds.end()) {
            gAnswerKinds.push_back(key);
            firstOfKind = true;
        }
    }
    int const n = gHdrAnswerLogs.fetch_add(1, std::memory_order_relaxed) + 1;
    if (firstOfKind || n <= 3) {
        mevr::log::Info("hdr display: {} reports colour space {} ({}), {} bits per colour, {:.0f} nits; answered {} "
                        "([Colour] hdrDisplay = {}; answer {} of the session)",
            output.empty() ? std::string("the display") : output, was, hdr ? "HDR10" : "SDR", wasBits, desc->MaxLuminance, answered,
            want, n);
    }
}

int AnswersSoFar() noexcept { return gHdrAnswerLogs.load(std::memory_order_relaxed); }

void OnFactory(void* factory) noexcept {
    // Every factory the game makes, every adapter and every output (not only the first adapter's first output): each
    // IDXGIOutput6 vtable not seen yet gets the hook, and every adapter and output is named once in the log.
    static std::vector<std::string> named;  // under Halcyon's hook mutex
    if (factory == nullptr) {
        return;
    }
    IDXGIFactory1* f1 = nullptr;
    if (FAILED(static_cast<IUnknown*>(factory)->QueryInterface(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&f1))) ||
        f1 == nullptr) {
        return;
    }
    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; a < 16 && f1->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
        if (adapter == nullptr) {
            continue;
        }
        DXGI_ADAPTER_DESC1 ad{};
        adapter->GetDesc1(&ad);
        IDXGIOutput* output = nullptr;
        UINT outputs = 0;
        for (UINT o = 0; o < 16 && adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
            if (output == nullptr) {
                continue;
            }
            ++outputs;
            DXGI_OUTPUT_DESC od{};
            output->GetDesc(&od);
            IDXGIOutput6* output6 = nullptr;
            bool patched = false;
            if (SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6), reinterpret_cast<void**>(&output6))) && output6 != nullptr) {
                void** const vtable = *reinterpret_cast<void***>(output6);
                std::size_t const n = gGetDesc1Count.load(std::memory_order_acquire);
                if (n < kMaxVtables && vtable[27] != reinterpret_cast<void*>(&GetDesc1Hook)) {  // IDXGIOutput6::GetDesc1
                    // The entry is visible before the slot points at the hook (a call in between finds its original).
                    gGetDesc1[n].vtable = vtable;
                    gGetDesc1[n].real = reinterpret_cast<GetDesc1Fn>(vtable[27]);
                    gGetDesc1Count.store(n + 1, std::memory_order_release);
                    GetDesc1Fn unused = nullptr;
                    patched = PatchSlot(vtable, 27, reinterpret_cast<void*>(&GetDesc1Hook), &unused);
                }
                output6->Release();
            }
            std::string const name = std::format("adapter {} '{}' output {} {} ({}x{} at {},{}, {} the desktop)", a, Narrow(ad.Description), o,
                Narrow(od.DeviceName), od.DesktopCoordinates.right - od.DesktopCoordinates.left,
                od.DesktopCoordinates.bottom - od.DesktopCoordinates.top, od.DesktopCoordinates.left, od.DesktopCoordinates.top,
                od.AttachedToDesktop ? "on" : "off");
            if (patched || std::find(named.begin(), named.end(), name) == named.end()) {
                if (named.size() < 64) {
                    named.push_back(name);
                }
                mevr::log::Info("hdr display: {}{}", name,
                    patched ? ": IDXGIOutput6::GetDesc1 hooked there (the game's HDR question; [Colour] hdrDisplay)" : "");
            }
            output->Release();
        }
        if (outputs == 0 && std::find(named.begin(), named.end(), Narrow(ad.Description)) == named.end() && named.size() < 64) {
            named.push_back(Narrow(ad.Description));
            mevr::log::Info("hdr display: adapter {} '{}' has no outputs", a, Narrow(ad.Description));
        }
        adapter->Release();
    }
    f1->Release();
}

void OnSwapChain(void* swapChain) noexcept {
    // Present thread. Once per swap chain vtable: its ResizeBuffers, ResizeBuffers1, CheckColorSpaceSupport and SetColorSpace1
    // (IDXGISwapChain slots 13, IDXGISwapChain3 37 to 39), and where the swap chain is now.
    auto* const sc = static_cast<IDXGISwapChain*>(swapChain);
    if (sc == nullptr) {
        return;
    }
    void** const vtable = *reinterpret_cast<void***>(sc);
    if (vtable == gSwapChainVtable) {
        return;
    }
    gSwapChainVtable = vtable;
    bool ok = PatchSlot(vtable, 13, reinterpret_cast<void*>(&ResizeBuffersHook), &gRealResizeBuffers);
    IDXGISwapChain3* sc3 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void**>(&sc3))) && sc3 != nullptr) {
        void** const vt3 = *reinterpret_cast<void***>(sc3);
        ok = PatchSlot(vt3, 37, reinterpret_cast<void*>(&CheckColorSpaceSupportHook), &gRealCheckColorSpaceSupport) && ok;
        ok = PatchSlot(vt3, 38, reinterpret_cast<void*>(&SetColorSpace1Hook), &gRealSetColorSpace1) && ok;
        ok = PatchSlot(vt3, 39, reinterpret_cast<void*>(&ResizeBuffers1Hook), &gRealResizeBuffers1) && ok;
        sc3->Release();
    }
    DXGI_SWAP_CHAIN_DESC d{};
    sc->GetDesc(&d);
    mevr::log::Info("hdr display: the game's swap chain {}x{} format {}, {}; its resizes and colour-space questions are watched{}",
        d.BufferDesc.Width, d.BufferDesc.Height, static_cast<int>(d.BufferDesc.Format), ContainingOutput(sc),
        ok ? "" : " (not every slot could be hooked)");
}
} // namespace mevr::host::hdr_display
