// SPDX-License-Identifier: MIT
#include "plugin/EyeCopy.hpp"

#include "core/Log.hpp"
#include "core/d3d11/Blit.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "core/vr/Colour.hpp"
#include "plugin/Colour.hpp"
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
#include "plugin/HdrDisplayPolicy.hpp"
#endif
#include "plugin/Upscale.hpp"

#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <string>
#include <unordered_map>

namespace mevr::host::eye_copy {
namespace {

using Microsoft::WRL::ComPtr;

// The colour correction's pass (core/vr/Colour's prelude in front): PSPlain reads the source as the pass wants it (an 8-bit
// source's encoded values, or a float source's linear light), PSDecode decodes an 8-bit source first (drawn through an sRGB
// view), PSDecodePq decodes an HDR10 ST.2084 PQ + Rec.2020 R10G10B10A2_UNORM source to linear Rec.709 before MEVR_TONE.
constexpr char kCorrectedShader[] = R"(
Texture2D mevrEyeSource : register(t0);
SamplerState mevrEyeSampler : register(s0);
struct MevrEyeIn { float4 position : SV_Position; float2 uv : TEXCOORD0; };
float3 MevrPqToLinear709(float3 pq) {
    const float m1 = 2610.0 / 16384.0;
    const float m2 = (2523.0 / 4096.0) * 128.0;
    const float c1 = 3424.0 / 4096.0;
    const float c2 = (2413.0 / 4096.0) * 32.0;
    const float c3 = (2392.0 / 4096.0) * 32.0;
    float3 p = pow(max(pq, 0.0), 1.0 / m2);
    float3 num = max(p - c1, 0.0);
    float3 den = max(c2 - c3 * p, 1e-6);
    float3 l2020 = (10000.0 / 203.0) * pow(num / den, 1.0 / m1);
    float3 l709;
    l709.r =  1.6604910 * l2020.r - 0.5876411 * l2020.g - 0.0728499 * l2020.b;
    l709.g = -0.1245505 * l2020.r + 1.1328999 * l2020.g - 0.0083494 * l2020.b;
    l709.b = -0.0181508 * l2020.r - 0.1005789 * l2020.g + 1.1187297 * l2020.b;
    return max(l709, 0.0);
}
float4 PSPlain(MevrEyeIn i) : SV_Target {
    return MEVR_EYE_OUT(float4(MEVR_TONE(mevrEyeSource.Sample(mevrEyeSampler, i.uv).rgb), 1.0), i.position);
}
float4 PSDecode(MevrEyeIn i) : SV_Target {
    return MEVR_EYE_OUT(float4(MevrDecode(mevrEyeSource.Sample(mevrEyeSampler, i.uv).rgb), 1.0), i.position);
}
float4 PSDecodePq(MevrEyeIn i) : SV_Target {
    return MEVR_EYE_OUT(float4(MEVR_TONE(MevrPqToLinear709(mevrEyeSource.Sample(mevrEyeSampler, i.uv).rgb)), 1.0), i.position);
}
)";
struct Corrected {
    ComPtr<ID3D11PixelShader> plain;
    ComPtr<ID3D11PixelShader> decode;
    ComPtr<ID3D11PixelShader> decodePq;
    ComPtr<ID3D11Buffer> constants;
    vr::colour::Constants uploaded{};
    bool haveUploaded = false;
    bool tried = false;
    bool ready = false;
};

// Heap-allocated so COM views and Blit resources never tear down under DLL_PROCESS_DETACH Loader Lock;
// deterministic session/device cleanup goes through d3d11::resources::Register().
struct State {
    d3d11::Blit blit;
    bool blitReady = false;
    bool blitFailed = false;
    ComPtr<ID3D11Device> device;
    std::unordered_map<ID3D11Texture2D*, ComPtr<ID3D11RenderTargetView>> views;
    std::unordered_map<ID3D11Texture2D*, ComPtr<ID3D11RenderTargetView>> unormViews;
    Corrected corrected;
    bool toldDraw = false;
    bool toldRefused = false;
    bool toldUpscale = false;
    std::string toldCorrected;
    bool registered = false;
};

State& Get() {
    static auto& s = *new State;
    if (!s.registered) {
        s.registered = true;
        mevr::d3d11::resources::Register("EyeCopy", [] {
            State& st = Get();
            st.views.clear();
            st.unormViews.clear();
            st.corrected = Corrected{};
            st.blit.Shutdown();
            st.blitReady = false;
            st.blitFailed = false;
            st.device.Reset();
        });
    }
    return s;
}

std::atomic<bool> gSourceHdr10Override{false};

bool IsSourceHdr10() noexcept {
    if (gSourceHdr10Override.load(std::memory_order_relaxed)) {
        return true;
    }
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    return hdr_display::SwapChainIsHdr10();
#else
    return false;
#endif
}

// The typeless parent of a format (what CopyResource compares), or the format itself.
DXGI_FORMAT Family(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_UINT:
    case DXGI_FORMAT_R8G8B8A8_SNORM:
    case DXGI_FORMAT_R8G8B8A8_SINT:
        return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8X8_TYPELESS;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R10G10B10A2_UINT:
        return DXGI_FORMAT_R10G10B10A2_TYPELESS;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_UNORM:
    case DXGI_FORMAT_R16G16B16A16_UINT:
    case DXGI_FORMAT_R16G16B16A16_SNORM:
    case DXGI_FORMAT_R16G16B16A16_SINT:
        return DXGI_FORMAT_R16G16B16A16_TYPELESS;
    default:
        return f;
    }
}

// The sRGB view the blit draws through (it writes linear light), or UNKNOWN for an image it can't draw into right.
DXGI_FORMAT SrgbView(DXGI_FORMAT image) {
    switch (image) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

ID3D11RenderTargetView* ViewOf(ID3D11Texture2D* image, D3D11_TEXTURE2D_DESC const& desc);

// The UNORM view an 8-bit source's encoded values are written through unchanged (as the raw copy leaves them), or
// UNKNOWN when the image has none (an image made in an _SRGB format).
DXGI_FORMAT UnormView(DXGI_FORMAT image) {
    switch (image) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

ID3D11RenderTargetView* UnormViewOf(ID3D11Texture2D* image, D3D11_TEXTURE2D_DESC const& desc) {
    State& s = Get();
    auto const it = s.unormViews.find(image);
    if (it != s.unormViews.end()) {
        return it->second.Get();
    }
    D3D11_RENDER_TARGET_VIEW_DESC view{};
    view.Format = UnormView(desc.Format);
    view.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    ComPtr<ID3D11RenderTargetView> rtv;
    if (view.Format == DXGI_FORMAT_UNKNOWN || (desc.BindFlags & D3D11_BIND_RENDER_TARGET) == 0 ||
        FAILED(s.device->CreateRenderTargetView(image, &view, &rtv))) {
        rtv.Reset();
    }
    s.unormViews.emplace(image, rtv);
    return rtv.Get();
}

bool EnsureBlit(ID3D11DeviceContext* context, DXGI_FORMAT sourceFormat) {
    State& s = Get();
    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    if (s.blitReady && s.device.Get() != device.Get()) return false;
    if (!s.blitReady && !s.blitFailed) {
        if (device != nullptr && s.blit.Initialize(device.Get())) {
            s.blitReady = true;
            s.device = device;
        } else {
            s.blitFailed = true;
            log::Error("eye copy: the blit didn't start; an eye whose source is format {} stays as it was",
                static_cast<int>(sourceFormat));
        }
    }
    return s.blitReady;
}

bool EnsureCorrected() {
    State& s = Get();
    if (s.corrected.tried) {
        return s.corrected.ready;
    }
    s.corrected.tried = true;
    std::string const source = std::string(vr::colour::ShaderPrelude()) + kCorrectedShader;
    ComPtr<ID3DBlob> blobs[3];
    char const* const entries[3] = {"PSPlain", "PSDecode", "PSDecodePq"};
    for (int i = 0; i < 3; ++i) {
        ComPtr<ID3DBlob> errors;
        if (FAILED(D3DCompile(source.data(), source.size(), "MEVR_EyeCopyColour", nullptr, nullptr, entries[i], "ps_5_0",
                D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blobs[i], &errors))) {
            log::Error("eye copy: the colour correction's shader {} failed: {}: the eyes stay uncorrected", entries[i],
                errors ? static_cast<char const*>(errors->GetBufferPointer()) : "(no message)");
            return false;
        }
    }
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = sizeof(vr::colour::Constants);
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(s.device->CreatePixelShader(blobs[0]->GetBufferPointer(), blobs[0]->GetBufferSize(), nullptr, &s.corrected.plain)) ||
        FAILED(s.device->CreatePixelShader(blobs[1]->GetBufferPointer(), blobs[1]->GetBufferSize(), nullptr, &s.corrected.decode)) ||
        FAILED(s.device->CreatePixelShader(blobs[2]->GetBufferPointer(), blobs[2]->GetBufferSize(), nullptr, &s.corrected.decodePq)) ||
        FAILED(s.device->CreateBuffer(&desc, nullptr, &s.corrected.constants))) {
        log::Error("eye copy: the colour correction's shaders couldn't be made: the eyes stay uncorrected");
        s.corrected = Corrected{};
        s.corrected.tried = true;
        return false;
    }
    s.corrected.ready = true;
    log::Info("eye copy: the colour correction's pass is ready (plugin/Colour's profile decides when it draws)");
    return true;
}

// The copy with the colour correction (plugin/Colour): false when nothing is to be corrected or it can't draw.
bool DrawCorrected(ID3D11DeviceContext* context, ID3D11Texture2D* image, ID3D11Texture2D* source,
    D3D11_TEXTURE2D_DESC const& from, D3D11_TEXTURE2D_DESC const& to, int shiftX, int eye, bool hdr10) {
    State& s = Get();
    vr::colour::Constants k{};
    bool const pq = hdr10 && from.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
    bool const encoded = !pq && d3d11::IsGammaEncodedUnorm(from.Format);
    if (!host::colour::EyeConstants(eye, !encoded, &k)) {
        return false;  // neutral or comparing: the copies as they were
    }
    if (!EnsureBlit(context, from.Format) || !EnsureCorrected()) {
        return false;
    }
    ID3D11RenderTargetView* view = nullptr;
    ID3D11PixelShader* shader = pq ? s.corrected.decodePq.Get() : s.corrected.plain.Get();
    bool linear = !encoded;
    char const* how = pq ? "its sRGB view (HDR10 PQ decoded)" : "its sRGB view (linear light)";
    if (encoded) {
        view = UnormViewOf(image, to);
        how = "its UNORM view (the encoded values)";
        if (view == nullptr) {
            view = ViewOf(image, to);
            shader = s.corrected.decode.Get();
            linear = true;
            how = "its sRGB view (decoded first)";
        }
    } else {
        view = ViewOf(image, to);
    }
    if (view == nullptr) {
        return false;
    }
    k.misc[1] = linear ? 1.0f : 0.0f;
    if (!s.corrected.haveUploaded || std::memcmp(&k, &s.corrected.uploaded, sizeof k) != 0) {
        context->UpdateSubresource(s.corrected.constants.Get(), 0, nullptr, &k, 0, 0);
        s.corrected.uploaded = k;
        s.corrected.haveUploaded = true;
    }
    if (!s.blit.DrawWith(context, source, view, to.Width, to.Height, shiftX, shader, s.corrected.constants.Get())) return false;
    std::string const line = std::format("eye copy: the colour correction draws the game's picture ({}x{}, format {}) into the "
                                         "images ({}x{}, format {}) through {}",
        from.Width, from.Height, static_cast<int>(from.Format), to.Width, to.Height, static_cast<int>(to.Format), how);
    if (line != s.toldCorrected) {
        s.toldCorrected = line;
        log::Info("{}", line);
    }
    return true;
}

ID3D11RenderTargetView* ViewOf(ID3D11Texture2D* image, D3D11_TEXTURE2D_DESC const& desc) {
    State& s = Get();
    auto const it = s.views.find(image);
    if (it != s.views.end()) {
        return it->second.Get();
    }
    D3D11_RENDER_TARGET_VIEW_DESC view{};
    view.Format = SrgbView(desc.Format);
    view.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    ComPtr<ID3D11RenderTargetView> rtv;
    if (view.Format == DXGI_FORMAT_UNKNOWN || (desc.BindFlags & D3D11_BIND_RENDER_TARGET) == 0 ||
        FAILED(s.device->CreateRenderTargetView(image, &view, &rtv))) {
        rtv.Reset();
    }
    s.views.emplace(image, rtv);  // a failure is remembered as null: not tried again for this image
    return rtv.Get();
}

} // namespace

bool CopyCompatible(DXGI_FORMAT a, DXGI_FORMAT b) {
    return Family(a) == Family(b);
}

void SetSourceHdr10(bool hdr10) noexcept {
    gSourceHdr10Override.store(hdr10, std::memory_order_relaxed);
}

bool Copy(ID3D11DeviceContext* context, ID3D11Texture2D* image, ID3D11Texture2D* source, int shiftX, int eye) {
    State& s = Get();
    if (context == nullptr || image == nullptr || source == nullptr || image == source ||
        context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
        return false;
    }
    ComPtr<ID3D11Device> device, sourceDevice, imageDevice;
    context->GetDevice(&device); source->GetDevice(&sourceDevice); image->GetDevice(&imageDevice);
    if (device.Get() != sourceDevice.Get() || device.Get() != imageDevice.Get()) return false;
    D3D11_TEXTURE2D_DESC from{};
    D3D11_TEXTURE2D_DESC to{};
    source->GetDesc(&from);
    image->GetDesc(&to);
    if (from.MipLevels != 1 || from.ArraySize != 1 || to.MipLevels != 1 || to.ArraySize != 1 ||
        to.SampleDesc.Count != 1 || to.Usage != D3D11_USAGE_DEFAULT || to.Width == 0 || to.Height == 0) return false;
    // One convergence policy for both raw and drawn eyes: unshifted fill followed by the
    // shifted overwrite. Clamp without abs(INT_MIN); the vacated strip never stays stale.
    shiftX = std::clamp(shiftX, -static_cast<int>(to.Width - 1), static_cast<int>(to.Width - 1));
    bool const hdr10 = IsSourceHdr10();
    bool const pq = hdr10 && from.Format == DXGI_FORMAT_R10G10B10A2_UNORM;
    // An 8-bit SDR picture smaller than the image: ME1's eye upscale (plugin/Upscale: FSR 1 with the colour correction at
    // its end, [Upscale] in the game's MEVR.ini), written through the image's UNORM view as LE1's blit writes it.
    if (!pq && d3d11::IsGammaEncodedUnorm(from.Format) && from.Width < to.Width && from.Height < to.Height &&
        EnsureBlit(context, from.Format)) {
        ID3D11RenderTargetView* const view = UnormViewOf(image, to);
        if (view != nullptr && upscale::Copy(context, s.blit, source, view, from.Width, from.Height, from.Format, to.Width,
                to.Height, shiftX, eye)) {
            if (!s.toldUpscale) {
                s.toldUpscale = true;
                log::Info("eye copy: FSR 1 scales the game's picture ({}x{}, format {}) up into the images ({}x{}, format {}) "
                          "through their UNORM view",
                    from.Width, from.Height, static_cast<int>(from.Format), to.Width, to.Height, static_cast<int>(to.Format));
            }
            return true;
        }
    }
    if (DrawCorrected(context, image, source, from, to, shiftX, eye, hdr10)) {
        return true;
    }
    if (!pq && CopyCompatible(from.Format, to.Format) && from.Width == to.Width && from.Height == to.Height &&
        from.SampleDesc.Count == to.SampleDesc.Count && from.SampleDesc.Quality == to.SampleDesc.Quality) {
        context->CopyResource(image, source);
        if (shiftX != 0) {
            UINT const offset = static_cast<UINT>(shiftX > 0 ? shiftX : -shiftX);
            D3D11_BOX box{shiftX < 0 ? offset : 0u, 0, 0, shiftX < 0 ? from.Width : from.Width - offset, from.Height, 1};
            context->CopySubresourceRegion(image, 0, shiftX > 0 ? offset : 0u, 0, 0, source, 0, &box);
        }
        return SUCCEEDED(device->GetDeviceRemovedReason());
    }
    if (!EnsureBlit(context, from.Format)) return false;
    ID3D11RenderTargetView* const view = s.blitReady ? ViewOf(image, to) : nullptr;
    if (view == nullptr) {
        if (!s.toldRefused) {
            s.toldRefused = true;
            log::Warn("eye copy: a source of format {} can't be drawn into an image of format {} (bind {:#x}); refused "
                      "without an incompatible raw copy",
                static_cast<int>(from.Format), static_cast<int>(to.Format), to.BindFlags);
        }
        return false;
    }
    if (!s.blit.Draw(context, source, view, to.Width, to.Height, shiftX, false, hdr10)) return false;
    if (!s.toldDraw) {
        s.toldDraw = true;
        log::Info("eye copy: the game's picture ({}x{}, format {}) is drawn into the eye images ({}x{}, format {}) through "
                  "an sRGB view{}: a full raw copy is unavailable",
            from.Width, from.Height, static_cast<int>(from.Format), to.Width, to.Height, static_cast<int>(to.Format),
            pq ? " (HDR10 PQ decoded)" : "");
    }
    return true;
}

void Reset() {
    State& s = Get();
    s.views.clear();
    s.unormViews.clear();
}

} // namespace mevr::host::eye_copy
