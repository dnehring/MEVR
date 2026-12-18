// SPDX-License-Identifier: MIT
// The footage at half rate (research/85): see FootageHold.hpp.
#include "plugin/FootageHold.hpp"

#include "plugin/CineScreen.hpp"

#include "core/Log.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "core/vr/CineScreen.hpp"
#include "core/vr/ConversationWorld.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <format>
#include <mutex>

namespace mevr::host::footage_hold {
namespace {

using Microsoft::WRL::ComPtr;
namespace cs = mevr::vr::cine_screen;

std::mutex gMutex;  // the status only: Sources runs on the Present thread alone
cs::FootageHold gRule;
std::array<ComPtr<ID3D11Texture2D>, 2>& gHeld = *new std::array<ComPtr<ID3D11Texture2D>, 2>();
D3D11_TEXTURE2D_DESC gHeldDesc[2] = {};
std::uint64_t gLastSerial = 0;
bool gFailed = false;           // a held texture couldn't be made: full rate for the session (logged once)
// The current span (a remote shot's stretch at half rate) and all of them.
bool gInSpan = false;
std::uint64_t gSpanStartMs = 0;
std::uint64_t gSpanPresents = 0, gSpanShown = 0, gSpanSkipped = 0, gSpanStale = 0;
std::uint64_t gSpans = 0, gPresents = 0;

bool SameShape(D3D11_TEXTURE2D_DESC const& a, D3D11_TEXTURE2D_DESC const& b) {
    return a.Width == b.Width && a.Height == b.Height && a.Format == b.Format && a.MipLevels == b.MipLevels && a.ArraySize == b.ArraySize &&
           a.SampleDesc.Count == b.SampleDesc.Count && a.SampleDesc.Quality == b.SampleDesc.Quality;
}

// The held copy for one eye, made in the source's shape (same format, size, samples and bind flags, never shared or CPU-mapped).
bool Ensure(ID3D11DeviceContext* context, int eye, ID3D11Texture2D* source, bool& made) {
    D3D11_TEXTURE2D_DESC desc = {};
    source->GetDesc(&desc);
    if (gHeld[eye] && SameShape(desc, gHeldDesc[eye])) {
        return true;
    }
    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    if (!device) {
        return false;
    }
    D3D11_TEXTURE2D_DESC own = desc;
    own.Usage = D3D11_USAGE_DEFAULT;
    own.CPUAccessFlags = 0;
    own.MiscFlags &= ~static_cast<UINT>(D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED_NTHANDLE |
                                        D3D11_RESOURCE_MISC_GDI_COMPATIBLE);
    own.BindFlags &= ~static_cast<UINT>(D3D11_BIND_DEPTH_STENCIL);
    if (own.BindFlags == 0) {
        own.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    }
    ComPtr<ID3D11Texture2D> texture;
    HRESULT const hr = device->CreateTexture2D(&own, nullptr, &texture);
    if (FAILED(hr) || !texture) {
        mevr::log::Warn("footage: the held copy of eye {} ({}x{}, format {}) couldn't be made (0x{:08X}): remote shots at the game's rate",
            eye, desc.Width, desc.Height, static_cast<int>(desc.Format), static_cast<std::uint32_t>(hr));
        return false;
    }
    gHeld[eye] = texture;
    gHeldDesc[eye] = desc;
    made = true;
    return true;
}

void EndSpan(char const* why) {
    if (!gInSpan) {
        return;
    }
    gInSpan = false;
    std::uint64_t const ms = GetTickCount64() - gSpanStartMs;
    mevr::log::Info("footage: the remote shot's half rate ends ({}) after {:.1f} s: {} presents on the screen, {} new game frames shown, "
                    "{} held over (every second one), {} presents without a new frame",
        why, ms / 1000.0, gSpanPresents, gSpanShown, gSpanSkipped, gSpanStale);
}

} // namespace

void Sources(ID3D11DeviceContext* context, ID3D11Texture2D** left, ID3D11Texture2D** right, std::uint64_t frameSerial, bool screenUp) noexcept {
    if (context == nullptr || left == nullptr || right == nullptr || *left == nullptr || *right == nullptr) {
        return;
    }
    // (The settings and the mod's word before our own lock: plugin/CineScreen's snapshot takes its lock, then ours.)
    bool const wanted = screenUp && !gFailed && mevr::vr::conversation_world::Footage() && mevr::host::cine_screen::RemoteHalfRate();
    bool const fresh = frameSerial != gLastSerial;
    gLastSerial = frameSerial;
    std::lock_guard lock(gMutex);
    if (!wanted) {
        gRule.Step(false, fresh);
        EndSpan(!screenUp ? "the 3D screen is down" : gFailed ? "no held copies" : "the shot is no longer remote, or remoteRate = full");
        return;
    }
    bool made = false;
    ID3D11Texture2D* const sources[2] = {*left, *right};
    for (int eye = 0; eye < 2; ++eye) {
        if (!Ensure(context, eye, sources[eye], made)) {
            gFailed = true;
            gRule.Step(false, fresh);
            EndSpan("no held copies");
            return;
        }
    }
    bool const refresh = gRule.Step(true, fresh) || made;
    if (refresh) {
        context->CopyResource(gHeld[0].Get(), sources[0]);
        context->CopyResource(gHeld[1].Get(), sources[1]);
    }
    if (!gInSpan) {
        gInSpan = true;
        gSpanStartMs = GetTickCount64();
        gSpanPresents = gSpanShown = gSpanSkipped = gSpanStale = 0;
        ++gSpans;
        mevr::log::Info("footage: a remote shot on the 3D screen: shown at half the game's rate ([Cinematics] remoteRate = half), "
                        "the held copies {}x{}", gHeldDesc[0].Width, gHeldDesc[0].Height);
    }
    ++gSpanPresents;
    ++gPresents;
    if (refresh) {
        ++gSpanShown;
    } else if (fresh) {
        ++gSpanSkipped;
    } else {
        ++gSpanStale;
    }
    *left = gHeld[0].Get();
    *right = gHeld[1].Get();
}

std::string StatusJson() {
    std::lock_guard lock(gMutex);
    return std::format("{{\"active\": {}, \"spans\": {}, \"presents\": {}, \"refreshed\": {}, \"skipped\": {}, \"span\": {{\"presents\": {}, "
                       "\"shown\": {}, \"held\": {}, \"stale\": {}}}, \"failed\": {}}}",
        gRule.Active() ? "true" : "false", gSpans, gPresents, gRule.Refreshed(), gRule.Skipped(), gSpanPresents, gSpanShown, gSpanSkipped,
        gSpanStale, gFailed ? "true" : "false");
}

void Release() noexcept {
    std::lock_guard lock(gMutex);
    gHeld[0].Reset();
    gHeld[1].Reset();
    gHeldDesc[0] = gHeldDesc[1] = {};
    gRule.Step(false, false);
}

namespace {
d3d11::resources::Registration const gResourceCleanup("FootageHold", [] { Release(); });
}

} // namespace mevr::host::footage_hold
