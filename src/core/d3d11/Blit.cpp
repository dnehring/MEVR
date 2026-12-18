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

float4 PSMain(VSOut i) : SV_Target {
    float3 c = source.Sample(linearClamp, i.uv).rgb;
#if DECODE_SRGB
    c = SrgbToLinear(c);
#endif
    return float4(c, 1.0);
}
)hlsl";

ComPtr<ID3DBlob> Compile(char const* entry, char const* target, bool decodeSrgb) {
    D3D_SHADER_MACRO const defines[] = {{"DECODE_SRGB", decodeSrgb ? "1" : "0"}, {nullptr, nullptr}};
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
    if (!vsCode || !psCode || !psDecodeCode) {
        Shutdown();
        return false;
    }
    if (FAILED(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vs_)) ||
        FAILED(device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &psPassthrough_)) ||
        FAILED(device->CreatePixelShader(psDecodeCode->GetBufferPointer(), psDecodeCode->GetBufferSize(), nullptr, &psDecodeSrgb_))) {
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
    psDecodeSrgb_.Reset();
    psPassthrough_.Reset();
    vs_.Reset();
    state_.Reset();
    device_.Reset();
    copyDesc_ = {};
}

bool Blit::EnsureCopy(ID3D11Texture2D* source) {
    D3D11_TEXTURE2D_DESC desc{};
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
    default: return false;
    }
    if (desc.MipLevels != 1 || desc.ArraySize != 1) return false;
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

bool Blit::Draw(ID3D11DeviceContext* immediate, ID3D11Texture2D* source, ID3D11RenderTargetView* target,
    UINT targetWidth, UINT targetHeight, int shiftX, bool preserveAspect) {
    return DrawWithShader(immediate, source, target, targetWidth, targetHeight, shiftX, nullptr, nullptr, preserveAspect);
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
    bool preserveAspect) {
    if (!state_ || !immediate || !source || !target || targetWidth == 0 || targetHeight == 0 ||
        immediate->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return false;
    ComPtr<ID3D11Device> contextDevice, sourceDevice, targetDevice;
    immediate->GetDevice(&contextDevice); source->GetDevice(&sourceDevice); target->GetDevice(&targetDevice);
    if (contextDevice.Get() != device_.Get() || sourceDevice.Get() != device_.Get() || targetDevice.Get() != device_.Get() ||
        !EnsureCopy(source)) {
        return false;
    }
    ComPtr<ID3D11DeviceContext1> ctx;
    if (FAILED(immediate->QueryInterface(IID_PPV_ARGS(&ctx)))) {
        return false;
    }
    // Copies don't touch pipeline state, so they can run in the game's state.
    if (sourceIsMultisampled_) {
        ctx->ResolveSubresource(copy_.Get(), 0, source, 0, copyDesc_.Format);
    } else {
        ctx->CopyResource(copy_.Get(), source);
    }

    // Swap in our own pipeline state; the game's comes back untouched afterwards.
    ComPtr<ID3DDeviceContextState> gameState;
    ctx->SwapDeviceContextState(state_.Get(), &gameState);

    D3D11_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(targetWidth), static_cast<float>(targetHeight), 0.0f, 1.0f};
    if (preserveAspect) {
        float const width = viewport.Width, height = viewport.Height;
        float const aspect = static_cast<float>(copyDesc_.Width) / static_cast<float>(copyDesc_.Height);
        viewport.Width = std::min(width, height * aspect);
        viewport.Height = std::min(height, width / aspect);
        viewport.TopLeftX = (width - viewport.Width) * 0.5f;
        viewport.TopLeftY = (height - viewport.Height) * 0.5f;
        float const black[4]{0, 0, 0, 1};
        ctx->ClearRenderTargetView(target, black);
    }
    ID3D11ShaderResourceView* const srv = copySrv_.Get();
    ID3D11SamplerState* const sampler = sampler_.Get();
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetInputLayout(nullptr);
    ctx->VSSetShader(vs_.Get(), nullptr, 0);
    if (pixelShader != nullptr) {
        ctx->PSSetShader(pixelShader, nullptr, 0);
        ctx->PSSetConstantBuffers(1, 1, &constantsB1);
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
    if (contextDevice.Get() != device_.Get() || sourceDevice.Get() != device_.Get() || !EnsureCopy(source)) {
        return false;
    }
    ComPtr<ID3D11DeviceContext1> ctx;
    if (FAILED(immediate->QueryInterface(IID_PPV_ARGS(&ctx)))) {
        return false;
    }
    if (sourceIsMultisampled_) {
        ctx->ResolveSubresource(copy_.Get(), 0, source, 0, copyDesc_.Format);
    } else {
        ctx->CopyResource(copy_.Get(), source);
    }
    ComPtr<ID3DDeviceContextState> gameState;
    ctx->SwapDeviceContextState(state_.Get(), &gameState);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetInputLayout(nullptr);
    ctx->RSSetState(nullptr);
    ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);
    ctx->OMSetDepthStencilState(nullptr, 0);
    Stage const stage{ctx.Get(), copySrv_.Get(), sampler_.Get()};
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
