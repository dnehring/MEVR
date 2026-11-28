// SPDX-License-Identifier: MIT
// The squad member behind the sequels' figure screens (the squad record, the loadout, the armour locker): the host's side, the
// sequels' adapter of plugin/UiWorldFigure.hpp (research/57 section 12; LE1's adapter is plugin/UiWorldFigure.cpp).
//
// LE1 renders the UI world itself with a scene capture of ours through five native seams; none of them exists in the sequels'
// exes. There the screen keeps asking for its UI world (game/WorldUi's KeepsUiWorld), so the game renders it as its frame, from
// its own camera, as the flat game shows it. The renderer (MevrSeams::WorldUiFigure) renders that frame flat (one view, no head
// look: a picture, not a window that swims), keeps the eyes on the last clean pair (the level held around the screen), sends the
// screen's UI to our HUD panel and hands the frame here (MevrSeams::WorldUiFigureFrame); the panel draws it behind the UI over
// the whole window (the sequels' movies fill their window), at ME1's opacity.

#include "plugin/UiWorldFigure.hpp"

#include "core/Log.hpp"
#include "core/vr/WorldUi.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <atomic>
#include <format>
#include <optional>
#include <string>

namespace mevr::host::ui_world_figure {

namespace {

using Microsoft::WRL::ComPtr;
namespace wu = vr::world_ui;

constexpr std::uint64_t kFreshMs = 400;        // the mod sends every tick while a screen is up (plugin/WorldUi's kFreshMs)
constexpr std::uint64_t kShownWithinMs = 250;  // a frame handed over this recently is the picture
// The frame the figure state first arrives in was drawn under the previous presentation (the stereo passes with head look, a
// view held at Shepard's): it is never shown; the picture starts with the second frame in a row.
constexpr unsigned kFramesBeforeShown = 2;

// The copy's texture for a source format, and the view and decode the panel's shader reads it with (8-bit display-ready
// colour through an sRGB view: linear in the shader, as the UI's own decode).
bool CopyFormats(DXGI_FORMAT source, DXGI_FORMAT& texture, DXGI_FORMAT& view, float& decode) {
    decode = 1.0f;
    switch (source) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        texture = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        view = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        return true;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        texture = DXGI_FORMAT_B8G8R8A8_TYPELESS;
        view = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        return true;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:  // ME2's float swap chain on an HDR display (scRGB, linear)
        texture = view = source;
        return true;
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        texture = view = source;
        decode = 2.2f;
        return true;
    default:
        return false;
    }
}

// Present thread.
struct Copy {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    UINT width = 0;
    UINT height = 0;
    DXGI_FORMAT source = DXGI_FORMAT_UNKNOWN;
    float decode = 1.0f;
    bool failed = false;  // this size and format can't be copied (logged once)
};
Copy gCopy;
unsigned gRun = 0;  // frames handed over in a row
std::uint64_t gLastMs = 0;
bool gLoggedFirst = false;
// Any thread (the status).
std::atomic<std::uint64_t> gFrames{0};
std::atomic<std::uint64_t> gShown{0};
std::atomic<std::uint64_t> gLastFrameMs{0};
std::atomic<std::uint32_t> gWidth{0};
std::atomic<std::uint32_t> gHeight{0};
std::atomic<std::int32_t> gFormat{0};

bool Make(ID3D11Device* device, D3D11_TEXTURE2D_DESC const& desc) {
    gCopy = Copy{};
    gCopy.device = device;
    gCopy.width = desc.Width;
    gCopy.height = desc.Height;
    gCopy.source = desc.Format;
    DXGI_FORMAT texture = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
    if (desc.SampleDesc.Count != 1 || !CopyFormats(desc.Format, texture, view, gCopy.decode)) {
        gCopy.failed = true;
        log::Warn("ui world figure: the game's frame ({}x{}, format {}, {} samples) isn't copied: no squad member behind the screen",
            desc.Width, desc.Height, static_cast<int>(desc.Format), desc.SampleDesc.Count);
        return false;
    }
    D3D11_TEXTURE2D_DESC td{};
    td.Width = desc.Width;
    td.Height = desc.Height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = texture;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = view;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateTexture2D(&td, nullptr, gCopy.texture.GetAddressOf())) ||
        FAILED(device->CreateShaderResourceView(gCopy.texture.Get(), &sd, gCopy.srv.GetAddressOf()))) {
        gCopy.texture.Reset();
        gCopy.srv.Reset();
        gCopy.failed = true;
        log::Warn("ui world figure: no {}x{} texture of format {} for the game's frame: no squad member behind the screen", desc.Width,
            desc.Height, static_cast<int>(texture));
        return false;
    }
    gWidth.store(desc.Width, std::memory_order_relaxed);
    gHeight.store(desc.Height, std::memory_order_relaxed);
    gFormat.store(static_cast<std::int32_t>(desc.Format), std::memory_order_relaxed);
    log::Info("ui world figure: the game's frame is copied for the picture behind the screen: {}x{} format {}, read as format {}{}",
        desc.Width, desc.Height, static_cast<int>(desc.Format), static_cast<int>(view),
        gCopy.decode != 1.0f ? std::format(", decoded with gamma {:.1f}", gCopy.decode) : std::string());
    return true;
}

} // namespace

bool GameRenderWanted(int mode) noexcept {
    if (!wu::GuiMode(mode)) {
        return false;
    }
    std::optional<wu::State> const state = wu::Latest(kFreshMs);
    return state && state->figure == wu::kFigureGameRender;
}

void NoteGameFrame(ID3D11DeviceContext* context, ID3D11Texture2D* frame) noexcept {
    if (context == nullptr || frame == nullptr) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc{};
    frame->GetDesc(&desc);
    ComPtr<ID3D11Device> device;
    context->GetDevice(device.GetAddressOf());
    if (device == nullptr) {
        return;
    }
    if (gCopy.device.Get() != device.Get() || gCopy.width != desc.Width || gCopy.height != desc.Height || gCopy.source != desc.Format) {
        if (!Make(device.Get(), desc)) {
            return;
        }
    }
    if (gCopy.failed || gCopy.texture == nullptr) {
        return;
    }
    std::uint64_t const now = GetTickCount64();
    if (gLastMs == 0 || now - gLastMs > kShownWithinMs) {
        gRun = 0;  // a new figure screen (or the first after a gap): its first frame was drawn under the last presentation
    }
    context->CopyResource(gCopy.texture.Get(), frame);
    ++gRun;
    gLastMs = now;
    gLastFrameMs.store(now, std::memory_order_relaxed);
    gFrames.fetch_add(1, std::memory_order_relaxed);
    if (!gLoggedFirst && gRun >= kFramesBeforeShown) {
        gLoggedFirst = true;
        log::Info("ui world figure: the game renders its UI world for a screen of ours: its frame stands behind the screen's UI, the "
                  "eyes held on the level");
    }
}

std::optional<Picture> ForFrame(ID3D11Device* device, float backdrop) {
    std::optional<wu::State> const state = wu::Latest(kFreshMs);
    if (device == nullptr || !state || state->figure != wu::kFigureGameRender || gCopy.srv == nullptr ||
        gCopy.device.Get() != device || gRun < kFramesBeforeShown || GetTickCount64() - gLastMs > kShownWithinMs) {
        return std::nullopt;
    }
    gShown.fetch_add(1, std::memory_order_relaxed);
    Picture picture;
    picture.srv = gCopy.srv.Get();
    picture.decodeGamma = gCopy.decode;
    picture.opacity = state->figureOpacity > 0.0f ? state->figureOpacity : backdrop;
    picture.wholeWindow = true;
    return picture;
}

void Forget() {
    gCopy = Copy{};
    gRun = 0;
    gLastMs = 0;
}

std::string StatusJson() {
    std::uint64_t const last = gLastFrameMs.load(std::memory_order_relaxed);
    return std::format("{{\"adapter\": \"the game's own frame\", \"frames\": {}, \"shown\": {}, \"size\": [{}, {}], \"format\": {}, "
                       "\"lastFrameAgoMs\": {}}}",
        gFrames.load(std::memory_order_relaxed), gShown.load(std::memory_order_relaxed), gWidth.load(std::memory_order_relaxed),
        gHeight.load(std::memory_order_relaxed), gFormat.load(std::memory_order_relaxed),
        last != 0 ? static_cast<long long>(GetTickCount64() - last) : -1LL);
}

} // namespace mevr::host::ui_world_figure
