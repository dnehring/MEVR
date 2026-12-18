// SPDX-License-Identifier: MIT
#include "core/d3d11/Blit.hpp"

#include "core/Log.hpp"
#include "core/d3d11/VideoMemory.hpp"

#include <d3dcompiler.h>

#include <algorithm>
#include <cstring>
#include <format>

namespace mevr::d3d11 {
namespace {

using Microsoft::WRL::ComPtr;

constexpr char kShaderSource[] = R"hlsl(
Texture2D source : register(t0);
SamplerState linearClamp : register(s0);

struct VSOut {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

// Fullscreen triangle from SV_VertexID; no vertex buffer.
VSOut VSMain(uint id : SV_VertexID) {
    VSOut o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.position = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float3 SrgbToLinear(float3 c) {
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

float3 PqToLinearRec709(float3 pq) {
    // ITU-R BT.2100 ST.2084 EOTF normalized to 203-nit SDR reference white, then Rec.2020 -> Rec.709 primaries.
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

float3 RollOffHdr(float3 c) {
    // Keep [0, 0.8] linear SDR 1:1 and smoothly roll off highlights above the knee to [0.8, 1.0)
    // so PQ HDR10 content (>203 nits) does not hard-clip in sRGB UNORM eye targets.
    const float k = 0.8;
    const float s = 1.0 - k;
    float3 hi = k + s * ((c - k) / ((c - k) + s));
    return (c <= k) ? c : hi;
}

float4 PSMain(VSOut i) : SV_Target {
    float3 c = source.Sample(linearClamp, i.uv).rgb;
#if DECODE_PQ
    c = RollOffHdr(PqToLinearRec709(c));
#elif DECODE_SRGB
    c = SrgbToLinear(c);
#endif
    return float4(c, 1.0);
}
)hlsl";

ComPtr<ID3DBlob> Compile(char const* entry, char const* target, bool decodeSrgb, bool decodePq = false) {
    D3D_SHADER_MACRO const defines[] = {
        {"DECODE_SRGB", decodeSrgb ? "1" : "0"},
        {"DECODE_PQ", decodePq ? "1" : "0"},
        {nullptr, nullptr},
    };
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    HRESULT const hr = D3DCompile(kShaderSource, sizeof(kShaderSource) - 1, "MEVR_Blit", defines, nullptr,
        entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        log::Error("blit shader {} failed: {}", entry,
            errors ? static_cast<char const*>(errors->GetBufferPointer()) : "unknown error");
        return nullptr;
    }
    return code;
}

} // namespace

bool IsGammaEncodedUnorm(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        return true;
    default:
        return false;
    }
}

char const* FormatName(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return "R8G8B8A8_UNORM_SRGB";
    case DXGI_FORMAT_B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return "B8G8R8A8_UNORM_SRGB";
    case DXGI_FORMAT_B8G8R8X8_UNORM: return "B8G8R8X8_UNORM";
    case DXGI_FORMAT_R10G10B10A2_UNORM: return "R10G10B10A2_UNORM";
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return "R16G16B16A16_FLOAT";
    default: return "other";
    }
}

bool Blit::Initialize(ID3D11Device* device) {
    device_ = device;
    UINT const creationFlags = device->GetCreationFlags();
    D3D_FEATURE_LEVEL const featureLevel = device->GetFeatureLevel();
    log::Info("blit: game device flags 0x{:x}, feature level 0x{:x}", creationFlags, static_cast<int>(featureLevel));

    ComPtr<ID3D11Device1> device1;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&device1)))) {
        log::Error("blit: ID3D11Device1 unavailable");
        return false;
    }
    UINT const stateFlags = (creationFlags & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0
        ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED
        : 0;
    HRESULT const hr = device1->CreateDeviceContextState(stateFlags, &featureLevel, 1, D3D11_SDK_VERSION,
        __uuidof(ID3D11Device), nullptr, &state_);
    if (FAILED(hr)) {
        log::Error("blit: CreateDeviceContextState failed: 0x{:08x}", static_cast<unsigned>(hr));
        return false;
    }
    auto const vsCode = Compile("VSMain", "vs_5_0", false);
    auto const psCode = Compile("PSMain", "ps_5_0", false);
    auto const psDecodeCode = Compile("PSMain", "ps_5_0", true);
    auto const psDecodePqCode = Compile("PSMain", "ps_5_0", false, true);
    if (!vsCode || !psCode || !psDecodeCode || !psDecodePqCode) {
        Shutdown();
        return false;
    }
    if (FAILED(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vs_)) ||
        FAILED(device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &psPassthrough_)) ||
        FAILED(device->CreatePixelShader(psDecodeCode->GetBufferPointer(), psDecodeCode->GetBufferSize(), nullptr, &psDecodeSrgb_)) ||
        FAILED(device->CreatePixelShader(psDecodePqCode->GetBufferPointer(), psDecodePqCode->GetBufferSize(), nullptr, &psDecodePq_))) {
        log::Error("blit: shader creation failed");
        Shutdown();
        return false;
    }

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&sd, &sampler_))) {
        log::Error("blit: sampler creation failed");
        Shutdown();
        return false;
    }
    return true;
}

void Blit::Shutdown() {
    copySrv_.Reset();
    copy_.Reset();
    sampler_.Reset();
    psDecodePq_.Reset();
    psDecodeSrgb_.Reset();
    psPassthrough_.Reset();
    vs_.Reset();
    state_.Reset();
    device_.Reset();
    copyDesc_ = {};
}

bool Blit::EnsureCopy(D3D11_TEXTURE2D_DESC const& desc) {
    if (copy_ && desc.Width == copyDesc_.Width && desc.Height == copyDesc_.Height &&
        desc.Format == copyDesc_.Format && sourceIsMultisampled_ == (desc.SampleDesc.Count > 1)) {
        return true;
    }
    copySrv_.Reset();
    copy_.Reset();

    sourceIsMultisampled_ = desc.SampleDesc.Count > 1;
    decodeSrgb_ = IsGammaEncodedUnorm(desc.Format);
    D3D11_TEXTURE2D_DESC copyDesc = desc;
    copyDesc.MipLevels = 1;
    copyDesc.ArraySize = 1;
    copyDesc.SampleDesc = {1, 0};
    copyDesc.Usage = D3D11_USAGE_DEFAULT;
    copyDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    copyDesc.CPUAccessFlags = 0;
    copyDesc.MiscFlags = 0;
    HRESULT hr = device_->CreateTexture2D(&copyDesc, nullptr, &copy_);
    if (SUCCEEDED(hr)) {
        hr = device_->CreateShaderResourceView(copy_.Get(), nullptr, &copySrv_);
    }
    if (FAILED(hr)) {
        // The code says which (research/78: ME2's heap corruption 11 ms after one, with memory to spare): 0x8007000E out of
        // memory, 0x80070057 a bad description, 0x887A0005 the device removed.
        log::Error("blit: copy texture {}x{} {} failed (0x{:08X})", desc.Width, desc.Height, FormatName(desc.Format),
                   static_cast<unsigned>(hr));
        video_memory::Failed(device_.Get(), std::format("blit: copy texture {}x{} {} (0x{:08X})", desc.Width, desc.Height,
                                                FormatName(desc.Format), static_cast<unsigned>(hr)));
        copy_.Reset();
        return false;
    }
    copyDesc_ = copyDesc;
    log::Info("blit: source {}x{} {} (format {}), msaa {}, decode sRGB {}", desc.Width, desc.Height,
        FormatName(desc.Format), static_cast<int>(desc.Format), desc.SampleDesc.Count, decodeSrgb_);
    return true;
}

ID3D11ShaderResourceView* Blit::PrepareSource(ID3D11DeviceContext* ctx, ID3D11Texture2D* source, bool allowDirect,
    D3D11_TEXTURE2D_DESC& desc, ComPtr<ID3D11ShaderResourceView>& transientSrv) {
    source->GetDesc(&desc);
    // The fullscreen sampler handles one colour image. Typeless/default SRVs, arrays and
    // integer/depth sampling require a different view/shader contract; do not report a draw.
    switch (desc.Format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
    case DXGI_FORMAT_R10G10B10A2_UNORM: case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_UNORM: case DXGI_FORMAT_R32G32B32A32_FLOAT:
        break;
    default: return nullptr;
    }
    if (desc.MipLevels != 1 || desc.ArraySize != 1) return nullptr;
    decodeSrgb_ = IsGammaEncodedUnorm(desc.Format);
    // Fast path: bind a transient SRV on single-sampled SRV-capable textures, avoiding a full-res GPU
    // CopyResource without pinning a cross-frame COM ref on swapchain backbuffers (which breaks ResizeBuffers).
    if (allowDirect && desc.SampleDesc.Count == 1 && (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0) {
        D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = desc.Format;
        sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        sd.Texture2D.MipLevels = 1;
        if (SUCCEEDED(device_->CreateShaderResourceView(source, &sd, &transientSrv)) && transientSrv) {
            return transientSrv.Get();
        }
    }
    if (!EnsureCopy(desc)) {
        return nullptr;
    }
    // Copies don't touch pipeline state, so they can run in the game's state.
    if (sourceIsMultisampled_) {
        ctx->ResolveSubresource(copy_.Get(), 0, source, 0, copyDesc_.Format);
    } else {
        ctx->CopyResource(copy_.Get(), source);
    }
    return copySrv_.Get();
}

bool Blit::Draw(ID3D11DeviceContext* immediate, ID3D11Texture2D* source, ID3D11RenderTargetView* target,
    UINT targetWidth, UINT targetHeight, int shiftX, bool preserveAspect, bool sourceIsHdr10) {
    return DrawWithShader(immediate, source, target, targetWidth, targetHeight, shiftX, nullptr, nullptr, preserveAspect,
        sourceIsHdr10);
}

bool Blit::DrawWith(ID3D11DeviceContext* immediate, ID3D11Texture2D* source, ID3D11RenderTargetView* target,
    UINT targetWidth, UINT targetHeight, int shiftX, ID3D11PixelShader* pixelShader, ID3D11Buffer* constantsB1) {
    if (pixelShader == nullptr) {
        return false;
    }
    return DrawWithShader(immediate, source, target, targetWidth, targetHeight, shiftX, pixelShader, constantsB1);
}

bool Blit::DrawWithShader(ID3D11DeviceContext* immediate, ID3D11Texture2D* source, ID3D11RenderTargetView* target,
    UINT targetWidth, UINT targetHeight, int shiftX, ID3D11PixelShader* pixelShader, ID3D11Buffer* constantsB1,
    bool preserveAspect, bool sourceIsHdr10) {
    if (!state_ || !immediate || !source || !target || targetWidth == 0 || targetHeight == 0 ||
        immediate->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return false;
    ComPtr<ID3D11Device> contextDevice, sourceDevice, targetDevice;
    immediate->GetDevice(&contextDevice); source->GetDevice(&sourceDevice); target->GetDevice(&targetDevice);
    if (contextDevice.Get() != device_.Get() || sourceDevice.Get() != device_.Get() || targetDevice.Get() != device_.Get()) {
        return false;
    }
    ComPtr<ID3D11DeviceContext1> ctx;
    if (FAILED(immediate->QueryInterface(IID_PPV_ARGS(&ctx)))) {
        return false;
    }
    ComPtr<ID3D11Resource> targetRes;
    target->GetResource(&targetRes);
    bool const allowDirect = targetRes.Get() != source;
    D3D11_TEXTURE2D_DESC sourceDesc{};
    ComPtr<ID3D11ShaderResourceView> transientSrv;
    ID3D11ShaderResourceView* const srv = PrepareSource(ctx.Get(), source, allowDirect, sourceDesc, transientSrv);
    if (srv == nullptr) {
        return false;
    }

    // Swap in our own pipeline state; the game's comes back untouched afterwards.
    ComPtr<ID3DDeviceContextState> gameState;
    ctx->SwapDeviceContextState(state_.Get(), &gameState);

    D3D11_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(targetWidth), static_cast<float>(targetHeight), 0.0f, 1.0f};
    if (preserveAspect) {
        float const width = viewport.Width, height = viewport.Height;
        float const aspect = static_cast<float>(sourceDesc.Width) / static_cast<float>(sourceDesc.Height);
        viewport.Width = std::min(width, height * aspect);
        viewport.Height = std::min(height, width / aspect);
        viewport.TopLeftX = (width - viewport.Width) * 0.5f;
        viewport.TopLeftY = (height - viewport.Height) * 0.5f;
        float const black[4]{0, 0, 0, 1};
        ctx->ClearRenderTargetView(target, black);
    }
    ID3D11SamplerState* const sampler = sampler_.Get();
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetInputLayout(nullptr);
    ctx->VSSetShader(vs_.Get(), nullptr, 0);
    if (pixelShader != nullptr) {
        ctx->PSSetShader(pixelShader, nullptr, 0);
        ctx->PSSetConstantBuffers(1, 1, &constantsB1);
    } else if (sourceIsHdr10 && sourceDesc.Format == DXGI_FORMAT_R10G10B10A2_UNORM) {
        ctx->PSSetShader(psDecodePq_.Get(), nullptr, 0);
    } else {
        ctx->PSSetShader(decodeSrgb_ ? psDecodeSrgb_.Get() : psPassthrough_.Get(), nullptr, 0);
    }
    ctx->PSSetShaderResources(0, 1, &srv);
    ctx->PSSetSamplers(0, 1, &sampler);
    ctx->RSSetState(nullptr);
    ctx->RSSetViewports(1, &viewport);
    ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    ctx->OMSetDepthStencilState(nullptr, 0);
    ctx->OMSetRenderTargets(1, &target, nullptr);
    ctx->Draw(3, 0);
    if (shiftX != 0) {
        D3D11_VIEWPORT shifted = viewport;
        shifted.TopLeftX += static_cast<float>(shiftX);
        ctx->RSSetViewports(1, &shifted);
        ctx->Draw(3, 0);
    }

    // Don't keep the XR swapchain image or our copy bound inside our state object.
    ID3D11ShaderResourceView* const nullSrv = nullptr;
    ctx->PSSetShaderResources(0, 1, &nullSrv);
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    if (pixelShader != nullptr) {
        ID3D11Buffer* const nullBuffer = nullptr;
        ctx->PSSetConstantBuffers(1, 1, &nullBuffer);
    }

    ctx->SwapDeviceContextState(gameState.Get(), nullptr);
    return SUCCEEDED(device_->GetDeviceRemovedReason());
}

bool Blit::Run(ID3D11DeviceContext* immediate, ID3D11Texture2D* source, bool (*passes)(Stage const& stage, void* user),
    void* user) {
    if (!state_ || !immediate || !source || passes == nullptr ||
        immediate->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return false;
    ComPtr<ID3D11Device> contextDevice, sourceDevice;
    immediate->GetDevice(&contextDevice); source->GetDevice(&sourceDevice);
    if (contextDevice.Get() != device_.Get() || sourceDevice.Get() != device_.Get()) {
        return false;
    }
    ComPtr<ID3D11DeviceContext1> ctx;
    if (FAILED(immediate->QueryInterface(IID_PPV_ARGS(&ctx)))) {
        return false;
    }
    D3D11_TEXTURE2D_DESC sourceDesc{};
    ComPtr<ID3D11ShaderResourceView> transientSrv;
    ID3D11ShaderResourceView* const srv = PrepareSource(ctx.Get(), source, true, sourceDesc, transientSrv);
    if (srv == nullptr) {
        return false;
    }
    ComPtr<ID3DDeviceContextState> gameState;
    ctx->SwapDeviceContextState(state_.Get(), &gameState);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetInputLayout(nullptr);
    ctx->RSSetState(nullptr);
    ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    ctx->OMSetDepthStencilState(nullptr, 0);
    Stage const stage{ctx.Get(), srv, sampler_.Get()};
    bool const drawn = passes(stage, user);
    ID3D11ShaderResourceView* const nullSrv = nullptr;
    ID3D11Buffer* const nullBuffers[3] = {nullptr, nullptr, nullptr};
    ctx->PSSetShaderResources(0, 1, &nullSrv);
    ctx->OMSetRenderTargets(0, nullptr, nullptr);
    ctx->PSSetConstantBuffers(0, 3, nullBuffers);
    ctx->SwapDeviceContextState(gameState.Get(), nullptr);
    return drawn && SUCCEEDED(device_->GetDeviceRemovedReason());
}

} // namespace mevr::d3d11
