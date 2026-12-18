// SPDX-License-Identifier: MIT
// The spectator camera's host side (plugin/Spectator.hpp, research/49). Present (render) thread.

#include "plugin/Spectator.hpp"

#include "core/Log.hpp"
#include "core/vr/ScopeCapture.hpp"
#include "core/vr/Spectator.hpp"
#include "core/vr/TestRequest.hpp"
#include "plugin/ScopeCaptureSource.hpp"
#include "plugin/TestLoop.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace mevr::host::spectator {
namespace {

using Microsoft::WRL::ComPtr;
namespace sp = vr::spectator;
namespace sc = vr::scope_capture;

constexpr unsigned kResolveTries = 240;      // frames per render target before giving up on finding its texture
constexpr std::uint32_t kWarmupTicks = 3;    // without a pair arm: ticks after enabling before the texture counts
constexpr std::uint64_t kPictureFreshMs = 200;
constexpr std::uint64_t kEyeMirrorFreshMs = 3000;
constexpr double kStatsSeconds = 10.0;

// ---- Shaders ----------------------------------------------------------------------------------------------------------
char const kShader[] = R"(
cbuffer Params : register(b0) {
    float4 corners[4];  // VSQuad: clip space; VSQuadCurved: camera space xyz (TL, TR, BL, BR)
    float4 uvRect;      // u0, v0, u1, v1
    float4 mode;        // x: copy gamma / present encode sRGB; y: scale; z: 1 = opaque alpha; w: 1 = sRGB decode in PSQuad
    float4 proj;        // VSQuadCurved: tanHalfX, tanHalfY, yCenter, verticalCurve
};
cbuffer EyeParams : register(b1) {
    float4 eyeProj;     // tanHalfX, tanHalfY, yCenter, verticalCurve
    float4 qCamToPrim;  // xyzw: Conjugate(primOri) * camOri
    float4 qCamToSec;   // xyzw: Conjugate(secOri) * camOri
    float4 eyeDelta;    // xyz: Rotate(Conjugate(secOri), primPos - secPos); w: convergence distance (m)
    float4 primFov;     // tanL, tanR, tanD, tanU
    float4 primRect;    // u0, v0, u1, v1 (half-texel inset)
    float4 secFov;      // tanL, tanR, tanD, tanU
    float4 secRect;     // u0, v0, u1, v1 (half-texel inset)
    float4 eyeFlags;    // x: hasSec; y: primDecodeSrgb; z: secDecodeSrgb; w: 1 = opaque alpha
};
Texture2D tex : register(t0);
Texture2D texSec : register(t1);
SamplerState samp : register(s0);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
float3 QRot(float4 q, float3 v) {
    float3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}
float SolveCubicV(float s, float k) {
    if (k <= 1e-6) return s;
    float av = abs(s);
    float y = (av > 1.5) ? pow(av / k, 1.0 / 3.0) : (av / (1.0 + k * min(av * av, 1.0)));
    [unroll]
    for (int it = 0; it < 4; ++it) {
        float f = y * (1.0 + k * y * y) - av;
        float df = 1.0 + 3.0 * k * y * y;
        y -= f / df;
    }
    return (s < 0.0) ? -y : y;
}
V VSFull(uint id : SV_VertexID) {
    V o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = uv;
    return o;
}
V VSQuad(uint id : SV_VertexID) {
    static const uint order[6] = {0, 1, 2, 2, 1, 3};
    uint c = order[id];
    V o;
    o.pos = corners[c];
    o.uv = lerp(uvRect.xy, uvRect.zw, float2(c & 1, c >> 1));
    return o;
}
V VSQuadCurved(uint id : SV_VertexID) {
    static const uint kGrid = 8;
    uint cell = id / 6;
    uint tri = id % 6;
    uint cx = cell % kGrid;
    uint cy = cell / kGrid;
    static const uint ox[6] = {0, 1, 0, 0, 1, 1};
    static const uint oy[6] = {0, 0, 1, 1, 0, 1};
    float2 f = float2(float(cx + ox[tri]), float(cy + oy[tri])) / float(kGrid);
    float3 q = lerp(lerp(corners[0].xyz, corners[1].xyz, f.x),
                    lerp(corners[2].xyz, corners[3].xyz, f.x), f.y);
    float w = -q.z;
    float xClip = q.x / proj.x;
    float yClip;
    if (w > 0.01) {
        float ty = q.y / w;
        float ndcY = SolveCubicV((ty - proj.z) / proj.y, proj.w);
        yClip = ndcY * w;
    } else {
        yClip = (q.y - proj.z * w) / proj.y;
    }
    V o;
    o.pos = float4(xClip, yClip, w - 0.01, w);
    o.uv = lerp(uvRect.xy, uvRect.zw, f);
    return o;
}
float3 LinearToSrgb(float3 c) {
    c = saturate(c);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}
float3 SrgbToLinear(float3 c) {
    c = saturate(c);
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}
float4 SampleEye(Texture2D t, float4 rect, float2 uv, bool decodeSrgb) {
    float2 suv = lerp(rect.xy, rect.zw, saturate(uv));
    float4 c = t.Sample(samp, suv);
    c.rgb = max(c.rgb, 0.0);
    if (decodeSrgb) c.rgb = SrgbToLinear(c.rgb);
    return c;
}
float4 PSEyeMirror(V i) : SV_Target {
    float ndcX = i.uv.x * 2.0 - 1.0;
    float ndcY = 1.0 - i.uv.y * 2.0;
    float tx = ndcX * eyeProj.x;
    float ty = eyeProj.z + eyeProj.y * (ndcY * (1.0 + eyeProj.w * ndcY * ndcY));
    float3 dCam = float3(tx, ty, -1.0);
    float3 dPrim = QRot(qCamToPrim, dCam);
    float pW = max(-dPrim.z, 1e-5);
    float2 uvP = float2(
        (dPrim.x / pW - primFov.x) / max(primFov.y - primFov.x, 1e-5),
        (primFov.w - dPrim.y / pW) / max(primFov.w - primFov.z, 1e-5));
    float4 colP = SampleEye(tex, primRect, uvP, eyeFlags.y > 0.5);
    float4 outCol = colP;
    if (eyeFlags.x > 0.5) {
        float3 dSecDir = normalize(QRot(qCamToSec, dCam));
        float3 dSec = eyeDelta.xyz + eyeDelta.w * dSecDir;
        float sW = max(-dSec.z, 1e-5);
        float2 uvS = float2(
            (dSec.x / sW - secFov.x) / max(secFov.y - secFov.x, 1e-5),
            (secFov.w - dSec.y / sW) / max(secFov.w - secFov.z, 1e-5));
        float4 colS = SampleEye(texSec, secRect, uvS, eyeFlags.z > 0.5);
        float mP = (dPrim.z < -1e-4) ? min(min(uvP.x, 1.0 - uvP.x), min(uvP.y, 1.0 - uvP.y)) : -1.0;
        float mS = (dSec.z  < -1e-4) ? min(min(uvS.x, 1.0 - uvS.x), min(uvS.y, 1.0 - uvS.y)) : -1.0;
        float edgeFade = 1.0 - smoothstep(0.0, 0.06, mP);
        float adv = smoothstep(0.0, 0.02, mS - mP);
        float b = edgeFade * adv;
        outCol = lerp(colP, colS, b);
    }
    if (eyeFlags.w > 0.5) outCol.a = 1.0;
    return outCol;
}
float4 PSCopy(V i) : SV_Target {
    float3 c = max(tex.Sample(samp, i.uv).rgb, 0.0);
    if (mode.x > 1.0) c = pow(c, mode.x);
    return float4(c * mode.y, 1.0);
}
float4 PSQuad(V i) : SV_Target {
    float4 c = tex.Sample(samp, i.uv);
    c.rgb = max(c.rgb, 0.0);
    if (mode.w > 0.5) c.rgb = SrgbToLinear(c.rgb);
    c.rgb *= mode.y;
    if (mode.z > 0.5) c.a = 1.0;
    return c;
}
float4 PSPresent(V i) : SV_Target {
    float3 c = max(tex.Sample(samp, i.uv).rgb, 0.0) * mode.y;
    if (mode.x > 0.5) c = LinearToSrgb(c);
    return float4(c, 1.0);
}
)";

struct Params {
    float corners[4][4];
    float uvRect[4];
    float mode[4];
    float proj[4];
};
static_assert(sizeof(Params) == 7 * 16);

struct EyeParams {
    float eyeProj[4];
    float qCamToPrim[4];
    float qCamToSec[4];
    float eyeDelta[4];
    float primFov[4];
    float primRect[4];
    float secFov[4];
    float secRect[4];
    float eyeFlags[4];
};
static_assert(sizeof(EyeParams) == 9 * 16);

using D3DCompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, D3D_SHADER_MACRO const*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT,
    ID3DBlob**, ID3DBlob**);

bool Compile(char const* entry, char const* profile, ComPtr<ID3DBlob>& out) {
    static D3DCompileFn const compile = [] {
        HMODULE const module = LoadLibraryW(L"d3dcompiler_47.dll");
        return module != nullptr ? reinterpret_cast<D3DCompileFn>(GetProcAddress(module, "D3DCompile")) : nullptr;
    }();
    if (compile == nullptr) {
        log::Error("spectator: d3dcompiler_47.dll unavailable; the desktop window keeps Halcyon's mirror");
        return false;
    }
    ComPtr<ID3DBlob> errors;
    if (FAILED(compile(kShader, sizeof(kShader) - 1, "MEVR_Spectator", nullptr, nullptr, entry, profile, 0x8000 /* OPTIMIZATION_LEVEL3 */, 0,
            out.ReleaseAndGetAddressOf(), errors.GetAddressOf()))) {
        log::Error("spectator: shader {} failed to compile: {}", entry, errors ? static_cast<char const*>(errors->GetBufferPointer()) : "(no message)");
        return false;
    }
    return true;
}

struct Pipeline {
    ComPtr<ID3D11VertexShader> vsFull;
    ComPtr<ID3D11VertexShader> vsQuad;
    ComPtr<ID3D11VertexShader> vsQuadCurved;
    ComPtr<ID3D11PixelShader> psCopy;
    ComPtr<ID3D11PixelShader> psQuad;
    ComPtr<ID3D11PixelShader> psPresent;
    ComPtr<ID3D11PixelShader> psEyeMirror;
    ComPtr<ID3D11Buffer> params;
    ComPtr<ID3D11Buffer> eyeParams;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11BlendState> opaque;
    ComPtr<ID3D11BlendState> premultiplied;
    ComPtr<ID3D11BlendState> straight;
    ComPtr<ID3D11DepthStencilState> noDepth;
    ComPtr<ID3D11RasterizerState> raster;
    bool tried = false;
    bool ready = false;
};
Pipeline gPipeline;

bool EnsurePipeline(ID3D11Device* device) {
    if (gPipeline.tried) {
        return gPipeline.ready;
    }
    gPipeline.tried = true;
    ComPtr<ID3DBlob> vsFull, vsQuad, vsQuadCurved, psCopy, psQuad, psPresent, psEyeMirror;
    if (!Compile("VSFull", "vs_5_0", vsFull) || !Compile("VSQuad", "vs_5_0", vsQuad) ||
        !Compile("VSQuadCurved", "vs_5_0", vsQuadCurved) || !Compile("PSCopy", "ps_5_0", psCopy) ||
        !Compile("PSQuad", "ps_5_0", psQuad) || !Compile("PSPresent", "ps_5_0", psPresent) ||
        !Compile("PSEyeMirror", "ps_5_0", psEyeMirror)) {
        return false;
    }
    bool ok = SUCCEEDED(device->CreateVertexShader(vsFull->GetBufferPointer(), vsFull->GetBufferSize(), nullptr, gPipeline.vsFull.GetAddressOf())) &&
        SUCCEEDED(device->CreateVertexShader(vsQuad->GetBufferPointer(), vsQuad->GetBufferSize(), nullptr, gPipeline.vsQuad.GetAddressOf())) &&
        SUCCEEDED(device->CreateVertexShader(vsQuadCurved->GetBufferPointer(), vsQuadCurved->GetBufferSize(), nullptr, gPipeline.vsQuadCurved.GetAddressOf())) &&
        SUCCEEDED(device->CreatePixelShader(psCopy->GetBufferPointer(), psCopy->GetBufferSize(), nullptr, gPipeline.psCopy.GetAddressOf())) &&
        SUCCEEDED(device->CreatePixelShader(psQuad->GetBufferPointer(), psQuad->GetBufferSize(), nullptr, gPipeline.psQuad.GetAddressOf())) &&
        SUCCEEDED(device->CreatePixelShader(psPresent->GetBufferPointer(), psPresent->GetBufferSize(), nullptr, gPipeline.psPresent.GetAddressOf())) &&
        SUCCEEDED(device->CreatePixelShader(psEyeMirror->GetBufferPointer(), psEyeMirror->GetBufferSize(), nullptr, gPipeline.psEyeMirror.GetAddressOf()));
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(Params);
    cb.Usage = D3D11_USAGE_DEFAULT;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ok = ok && SUCCEEDED(device->CreateBuffer(&cb, nullptr, gPipeline.params.GetAddressOf()));
    cb.ByteWidth = sizeof(EyeParams);
    ok = ok && SUCCEEDED(device->CreateBuffer(&cb, nullptr, gPipeline.eyeParams.GetAddressOf()));
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    ok = ok && SUCCEEDED(device->CreateSamplerState(&sd, gPipeline.sampler.GetAddressOf()));
    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ok = ok && SUCCEEDED(device->CreateBlendState(&bd, gPipeline.opaque.GetAddressOf()));
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    ok = ok && SUCCEEDED(device->CreateBlendState(&bd, gPipeline.premultiplied.GetAddressOf()));
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    ok = ok && SUCCEEDED(device->CreateBlendState(&bd, gPipeline.straight.GetAddressOf()));
    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    ok = ok && SUCCEEDED(device->CreateDepthStencilState(&dd, gPipeline.noDepth.GetAddressOf()));
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    ok = ok && SUCCEEDED(device->CreateRasterizerState(&rd, gPipeline.raster.GetAddressOf()));
    gPipeline.ready = ok;
    if (!ok) {
        log::Error("spectator: pipeline creation failed; the desktop window keeps Halcyon's mirror");
    }
    return ok;
}

// Saves and restores what our passes touch on the game's context (UE3 caches its own state).
class StateGuard {
public:
    explicit StateGuard(ID3D11DeviceContext* c) : c_(c) {
        c_->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs_, &dsv_);
        c_->OMGetBlendState(&blend_, blendFactor_, &sampleMask_);
        c_->OMGetDepthStencilState(&depth_, &stencilRef_);
        c_->RSGetState(&raster_);
        c_->RSGetViewports(&viewportCount_, viewports_);
        c_->RSGetScissorRects(&scissorCount_, scissors_);
        c_->IAGetPrimitiveTopology(&topology_);
        c_->IAGetInputLayout(&layout_);
        c_->VSGetShader(&vs_, nullptr, nullptr);
        c_->PSGetShader(&ps_, nullptr, nullptr);
        c_->GSGetShader(&gs_, nullptr, nullptr);
        c_->HSGetShader(&hs_, nullptr, nullptr);
        c_->DSGetShader(&ds_, nullptr, nullptr);
        c_->VSGetConstantBuffers(0, 1, &vsCb_);
        c_->PSGetShaderResources(0, 2, srvs_);
        c_->PSGetConstantBuffers(0, 2, cbs_);
        c_->PSGetSamplers(0, 1, &sampler_);
    }
    ~StateGuard() {
        ID3D11ShaderResourceView* none[2] = {};
        c_->PSSetShaderResources(0, 2, none);
        c_->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs_, dsv_);
        c_->OMSetBlendState(blend_, blendFactor_, sampleMask_);
        c_->OMSetDepthStencilState(depth_, stencilRef_);
        c_->RSSetState(raster_);
        c_->RSSetViewports(viewportCount_, viewports_);
        c_->RSSetScissorRects(scissorCount_, scissors_);
        c_->IASetPrimitiveTopology(topology_);
        c_->IASetInputLayout(layout_);
        c_->VSSetShader(vs_, nullptr, 0);
        c_->PSSetShader(ps_, nullptr, 0);
        c_->GSSetShader(gs_, nullptr, 0);
        c_->HSSetShader(hs_, nullptr, 0);
        c_->DSSetShader(ds_, nullptr, 0);
        c_->VSSetConstantBuffers(0, 1, &vsCb_);
        c_->PSSetShaderResources(0, 2, srvs_);
        c_->PSSetConstantBuffers(0, 2, cbs_);
        c_->PSSetSamplers(0, 1, &sampler_);
        for (auto*& r : rtvs_) {
            Drop(r);
        }
        Drop(dsv_);
        Drop(blend_);
        Drop(depth_);
        Drop(raster_);
        Drop(layout_);
        Drop(vs_);
        Drop(ps_);
        Drop(gs_);
        Drop(hs_);
        Drop(ds_);
        Drop(vsCb_);
        for (auto*& s : srvs_) {
            Drop(s);
        }
        for (auto*& b : cbs_) {
            Drop(b);
        }
        Drop(sampler_);
    }
    StateGuard(StateGuard const&) = delete;
    StateGuard& operator=(StateGuard const&) = delete;

private:
    template <typename T>
    static void Drop(T*& p) {
        if (p != nullptr) {
            p->Release();
            p = nullptr;
        }
    }
    ID3D11DeviceContext* c_;
    ID3D11RenderTargetView* rtvs_[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    ID3D11DepthStencilView* dsv_ = nullptr;
    ID3D11BlendState* blend_ = nullptr;
    FLOAT blendFactor_[4] = {};
    UINT sampleMask_ = 0xFFFFFFFFu;
    ID3D11DepthStencilState* depth_ = nullptr;
    UINT stencilRef_ = 0;
    ID3D11RasterizerState* raster_ = nullptr;
    D3D11_VIEWPORT viewports_[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE] = {};
    UINT viewportCount_ = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    D3D11_RECT scissors_[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE] = {};
    UINT scissorCount_ = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    D3D11_PRIMITIVE_TOPOLOGY topology_ = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    ID3D11InputLayout* layout_ = nullptr;
    ID3D11VertexShader* vs_ = nullptr;
    ID3D11PixelShader* ps_ = nullptr;
    ID3D11GeometryShader* gs_ = nullptr;
    ID3D11HullShader* hs_ = nullptr;
    ID3D11DomainShader* ds_ = nullptr;
    ID3D11Buffer* vsCb_ = nullptr;
    ID3D11ShaderResourceView* srvs_[2] = {};
    ID3D11Buffer* cbs_[2] = {};
    ID3D11SamplerState* sampler_ = nullptr;
};

// ---- Formats ---------------------------------------------------------------------------------------------------------
// A swapchain's copy: stored typeless where the family has one, read through the sRGB view (Halcyon and our quads write
// display-encoded 8-bit values into every 8-bit image: core/vr/ImageConvert), or as float (linear), or 10-bit UNORM with
// sRGB decoded in the shader.
struct CopyFormat {
    DXGI_FORMAT storage = DXGI_FORMAT_UNKNOWN;
    DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
    bool needsSrgbDecode = false;
};
std::optional<CopyFormat> CopyFormatFor(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return CopyFormat{DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, false};
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return CopyFormat{DXGI_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, false};
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return CopyFormat{DXGI_FORMAT_R16G16B16A16_TYPELESS, DXGI_FORMAT_R16G16B16A16_FLOAT, false};
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_UNORM: return CopyFormat{DXGI_FORMAT_R10G10B10A2_TYPELESS, DXGI_FORMAT_R10G10B10A2_UNORM, true};
    default: return std::nullopt;
    }
}

// ---- State -----------------------------------------------------------------------------------------------------------
struct LayerCopy {
    // One ArraySize=1 Texture2D per slice so every sliceSrv uses D3D11_SRV_DIMENSION_TEXTURE2D (matching HLSL Texture2D).
    std::vector<ComPtr<ID3D11Texture2D>> sliceTextures;
    std::vector<ComPtr<ID3D11ShaderResourceView>> sliceSrvs;
    UINT width = 0;
    UINT height = 0;
    UINT arraySize = 0;
    UINT mipLevels = 1;
    DXGI_FORMAT sourceFormat = DXGI_FORMAT_UNKNOWN;
    bool needsSrgbDecode = false;
    bool isStatic = false;
    bool failed = false;
    bool written = false;
    std::uint64_t lastSeenFrame = 0;
};
std::unordered_map<XrSwapchain, LayerCopy> gCopies;
std::unordered_set<XrSwapchain> gProjection;  // projection swapchains: skipped in OnImageReleased when kCapturing
std::uint64_t gFrameCounter = 0;

ID3D11ShaderResourceView* SrvFor(LayerCopy const& copy, std::uint32_t arrayIndex) {
    if (!copy.written || copy.sliceSrvs.empty()) {
        return nullptr;
    }
    return arrayIndex < copy.sliceSrvs.size() ? copy.sliceSrvs[arrayIndex].Get() : copy.sliceSrvs[0].Get();
}

struct Capture {
    std::uint64_t generation = 0;
    std::uint64_t resource = 0;
    unsigned tries = 0;
    bool gaveUp = false;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    D3D11_TEXTURE2D_DESC desc{};
    float decode = 1.0f;
    bool floatTexture = false;
};
Capture gCapture;
// The game's device, from the window's swap chain (MirrorPresent), for frames before any quad was copied. Held WITHOUT a
// reference: the game's device outlives us, and a static's Release at process exit would run after d3d11 may be gone.
ID3D11Device* gWindowDevice = nullptr;
sc::TexturePath gHint;
std::uint64_t gSeenResets = 0;

struct Picture {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11ShaderResourceView> srv;
    UINT width = 0;
    UINT height = 0;
};
Picture gPicture;
std::uint64_t gPictureMs = 0;
bool gPictureMirror = false;
float gPicturePresentHz = 0.0f;  // the Frame's presentHz with that picture
float gPictureFovDeg = 0.0f;
float gPictureVFovDeg = 0.0f;
float gPictureVerticalCurve = 0.0f;
std::string gPictureMode = "off";
sp::ViewFraming gLastViewFraming = sp::kViewFull;
sp::Stabilize gLastStabilize = sp::kStabGentle;
sp::EyeStabilizer gStabilizer;
std::chrono::steady_clock::time_point gLastEyeTime{};
bool gHaveEyeTime = false;
sp::PresentPace gPace;
bool gComposedThisFrame = false;
std::uint64_t gLastEndFrameUs = 0;
decltype(sp::Frame::state) gComposeState = sp::kOff;
decltype(sp::Frame::generation) gComposeGeneration = 0;
std::uint64_t gPresentsShown = 0;    // window Presents let through while the picture owns the window
std::uint64_t gPresentsSkipped = 0;
std::uint64_t gShownSinceStats = 0;
std::uint64_t gSkippedSinceStats = 0;
bool gLoggedPace = false;

// Metadata only — never hold a persistent RTV on swapchain buffer 0 or DXGI ResizeBuffers fails with INVALID_CALL.
struct Backbuffer {
    ID3D11Texture2D* identity = nullptr;  // identity only
    DXGI_FORMAT rtvFormat = DXGI_FORMAT_UNKNOWN;
    bool encode = false;
    bool isFloat = false;
    UINT width = 0;
    UINT height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    bool failed = false;
};
Backbuffer gBackbuffer;

std::atomic<bool> gWanted{false};
std::atomic<bool> gEyeMirror{false};
std::uint64_t PictureFreshMs() {
    return gEyeMirror.load(std::memory_order_relaxed) ? kEyeMirrorFreshMs : kPictureFreshMs;
}
std::uint64_t gPairArm = 0;
float gWhiteScale = 1.0f;

// Statistics (Present thread).
std::uint64_t gFramesComposed = 0;
std::uint64_t gFramesMirrored = 0;
std::uint64_t gFramesFromArm = 0;
std::uint64_t gLayersDrawn = 0;
std::uint64_t gComposedSinceStats = 0;
std::uint64_t gMirroredSinceStats = 0;
double gComposeMs = 0.0;
double gMirrorMs = 0.0;
double gCopyMs = 0.0;
std::chrono::steady_clock::time_point gStatsStart = std::chrono::steady_clock::now();
std::string gLastReason = "off";
std::string gLoggedReason;
bool gLoggedFirst = false;
bool gLoggedMirror = false;
std::string gLastLayers;

double Ms(std::chrono::steady_clock::time_point since) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
}

void Reason(std::string reason) {
    if (reason != gLoggedReason) {
        gLoggedReason = reason;
        log::Info("spectator: {}", reason);
    }
    gLastReason = std::move(reason);
}

bool ResolveCapture(ID3D11Device* device, sp::Frame const& frame) {
    if (std::uint64_t const resets = sp::Resets(); resets != gSeenResets) {
        gSeenResets = resets;
        gCapture = Capture{};
    }
    if (gCapture.generation != frame.generation || gCapture.resource != frame.resource) {
        gCapture = Capture{};
        gCapture.generation = frame.generation;
        gCapture.resource = frame.resource;
    }
    if (gCapture.srv != nullptr) {
        return true;
    }
    if (gCapture.gaveUp) {
        return false;
    }
    ++gCapture.tries;
    // A capture target's texture sits behind an unaligned pointer (+0xA0 -> +0x8, research/39 section 11): the search finds it
    // only by the class of a texture of our own on the game's device, which NoteDevice learns. Until 2026-11-07 only the scope,
    // the galaxy map, the world UI's figure and the sights noted it, so on a walk with none of them the spectator never found
    // its picture and the window kept Halcyon's one-eye mirror (research/49, the first run).
    scope_capture_source::NoteDevice(device);
    D3D11_TEXTURE2D_DESC desc{};
    ID3D11Texture2D* const found = scope_capture_source::FindTargetTexture(frame.resource, frame.width, frame.height, gHint, &desc);
    if (found == nullptr) {
        if (gCapture.tries >= kResolveTries) {
            gCapture.gaveUp = true;
            log::Warn("spectator: no {}x{} D3D11 texture found behind the render target's resource 0x{:X} in {} frames (last search: {}; the "
                      "known class's textures there:{}); the desktop window keeps Halcyon's mirror", frame.width, frame.height,
                frame.resource, gCapture.tries, scope_capture_source::LastSearch(), scope_capture_source::DescribeTextures(frame.resource));
        }
        return false;
    }
    gCapture.texture.Attach(found);
    gCapture.desc = desc;
    DXGI_FORMAT view = DXGI_FORMAT_UNKNOWN;
    if (!scope_capture_source::CaptureViewFormat(desc.Format, view, gCapture.decode)) {
        gCapture.gaveUp = true;
        gCapture.texture.Reset();
        log::Warn("spectator: the capture's texture has format {}, which isn't read; the desktop window keeps Halcyon's mirror",
            static_cast<int>(desc.Format));
        return false;
    }
    gCapture.floatTexture = view == DXGI_FORMAT_R16G16B16A16_FLOAT || view == DXGI_FORMAT_R32G32B32A32_FLOAT || view == DXGI_FORMAT_R11G11B10_FLOAT;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = view;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    if (FAILED(device->CreateShaderResourceView(gCapture.texture.Get(), &sd, gCapture.srv.GetAddressOf()))) {
        gCapture.gaveUp = true;
        gCapture.texture.Reset();
        log::Warn("spectator: no view of format {} on the capture's texture (format {})", static_cast<int>(view), static_cast<int>(desc.Format));
        return false;
    }
    log::Info("spectator: the render target's D3D11 texture: {}x{} format {}, read as format {}{} (found in {} frames)", desc.Width, desc.Height,
        static_cast<int>(desc.Format), static_cast<int>(view),
        gCapture.decode != 1.0f ? std::format(", decoded with gamma {:.1f}", gCapture.decode) : std::string(), gCapture.tries);
    return true;
}

bool EnsurePicture(ID3D11Device* device, UINT width, UINT height) {
    if (gPicture.texture != nullptr && gPicture.width == width && gPicture.height == height) {
        return true;
    }
    gPicture = Picture{};
    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&td, nullptr, gPicture.texture.GetAddressOf())) ||
        FAILED(device->CreateRenderTargetView(gPicture.texture.Get(), nullptr, gPicture.rtv.GetAddressOf())) ||
        FAILED(device->CreateShaderResourceView(gPicture.texture.Get(), nullptr, gPicture.srv.GetAddressOf()))) {
        gPicture = Picture{};
        log::Error("spectator: the {}x{} picture texture failed", width, height);
        return false;
    }
    gPicture.width = width;
    gPicture.height = height;
    log::Info("spectator: the picture is {}x{} FP16", width, height);
    return true;
}

void SetParams(ID3D11DeviceContext* context, Params const& p) {
    context->UpdateSubresource(gPipeline.params.Get(), 0, nullptr, &p, 0, 0);
}

void SetEyeParams(ID3D11DeviceContext* context, EyeParams const& p) {
    context->UpdateSubresource(gPipeline.eyeParams.Get(), 0, nullptr, &p, 0, 0);
}

void Bind(ID3D11DeviceContext* context, ID3D11VertexShader* vs, ID3D11PixelShader* ps, ID3D11BlendState* blend) {
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vs, nullptr, 0);
    context->PSSetShader(ps, nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    context->HSSetShader(nullptr, nullptr, 0);
    context->DSSetShader(nullptr, nullptr, 0);
    ID3D11Buffer* const vsCb = gPipeline.params.Get();
    context->VSSetConstantBuffers(0, 1, &vsCb);
    ID3D11Buffer* const psCbs[2] = {gPipeline.params.Get(), gPipeline.eyeParams.Get()};
    context->PSSetConstantBuffers(0, 2, psCbs);
    ID3D11SamplerState* const sampler = gPipeline.sampler.Get();
    context->PSSetSamplers(0, 1, &sampler);
    float const factor[4] = {};
    context->OMSetBlendState(blend, factor, 0xFFFFFFFFu);
    context->OMSetDepthStencilState(gPipeline.noDepth.Get(), 0);
    context->RSSetState(gPipeline.raster.Get());
}

// A quad's static image (the reticle): its pixels uploaded once (premultiplied sRGB RGBA8).
LayerCopy* StaticCopy(ID3D11Device* device, XrSwapchain swapchain) {
    std::uint32_t width = 0, height = 0;
    std::vector<std::uint32_t> pixels;
    if (!testloop::CopyStaticImage(swapchain, width, height, pixels)) {
        return nullptr;
    }
    LayerCopy& copy = gCopies[swapchain];
    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels.data(), width * 4u, 0};
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device->CreateTexture2D(&td, &data, tex.GetAddressOf())) ||
        FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, srv.GetAddressOf()))) {
        copy.failed = true;
        return nullptr;
    }
    copy.sliceTextures.clear();
    copy.sliceTextures.push_back(std::move(tex));
    copy.sliceSrvs.clear();
    copy.sliceSrvs.push_back(std::move(srv));
    copy.width = width;
    copy.height = height;
    copy.arraySize = 1;
    copy.mipLevels = 1;
    copy.needsSrgbDecode = false;
    copy.isStatic = true;
    copy.written = true;
    copy.lastSeenFrame = gFrameCounter;
    return &copy;
}

void SubImageUvRect(XrRect2Di const& rect, UINT texW, UINT texH, bool insetHalfTexel, float out[4]) {
    if (texW == 0 || texH == 0) {
        out[0] = 0.0f;
        out[1] = 0.0f;
        out[2] = 1.0f;
        out[3] = 1.0f;
        return;
    }
    float const w = static_cast<float>(texW);
    float const h = static_cast<float>(texH);
    bool const fullRect = rect.extent.width <= 0 || rect.extent.height <= 0;
    float x0 = fullRect ? 0.0f : static_cast<float>(rect.offset.x);
    float y0 = fullRect ? 0.0f : static_cast<float>(rect.offset.y);
    float x1 = fullRect ? w : static_cast<float>(rect.offset.x + rect.extent.width);
    float y1 = fullRect ? h : static_cast<float>(rect.offset.y + rect.extent.height);
    if (insetHalfTexel) {
        if (x1 - x0 > 1.0f) {
            x0 += 0.5f;
            x1 -= 0.5f;
        }
        if (y1 - y0 > 1.0f) {
            y0 += 0.5f;
            y1 -= 0.5f;
        }
    }
    out[0] = x0 / w;
    out[1] = y0 / h;
    out[2] = x1 / w;
    out[3] = y1 / h;
}

D3D11_VIEWPORT AspectViewport(UINT dstW, UINT dstH, float srcAspect, float scale) {
    float const dw = static_cast<float>(dstW);
    float const dh = static_cast<float>(dstH);
    float const clampedAspect = (std::isfinite(srcAspect) && srcAspect > 0.05f && srcAspect < 20.0f) ? srcAspect : (dw / dh);
    float const maxW = dw * scale;
    float const maxH = dh * scale;
    float vw = maxW;
    float vh = maxW / clampedAspect;
    if (vh > maxH) {
        vh = maxH;
        vw = maxH * clampedAspect;
    }
    return {std::floor(0.5f * (dw - vw)), std::floor(0.5f * (dh - vh)), std::max(1.0f, std::floor(vw)), std::max(1.0f, std::floor(vh)), 0.0f, 1.0f};
}

// The quad's corners in the camera's clip space (top left, top right, bottom left, bottom right); false if it faces away.
bool QuadCorners(Layer const& layer, XrPosef const& camera, float tanX, float tanY, float out[4][4]) {
    XrVector3f const normal = sp::Rotate(layer.pose.orientation, {0.0f, 0.0f, 1.0f});
    XrVector3f const toCamera{camera.position.x - layer.pose.position.x, camera.position.y - layer.pose.position.y,
        camera.position.z - layer.pose.position.z};
    if (!(normal.x * toCamera.x + normal.y * toCamera.y + normal.z * toCamera.z > 0.0f)) {
        return false;  // seen from behind: the compositor's front only (as core/vr/LayerComposite)
    }
    XrQuaternionf const inverse = sp::Conjugate(sp::Normalize(camera.orientation));
    float const hw = 0.5f * layer.size.width, hh = 0.5f * layer.size.height;
    float const local[4][2] = {{-hw, hh}, {hw, hh}, {-hw, -hh}, {hw, -hh}};
    bool anyInFront = false;
    for (int c = 0; c < 4; ++c) {
        XrVector3f const offset = sp::Rotate(layer.pose.orientation, {local[c][0], local[c][1], 0.0f});
        XrVector3f const world{layer.pose.position.x + offset.x - camera.position.x, layer.pose.position.y + offset.y - camera.position.y,
            layer.pose.position.z + offset.z - camera.position.z};
        XrVector3f const q = sp::Rotate(inverse, world);
        float const w = -q.z;
        out[c][0] = q.x / tanX;
        out[c][1] = q.y / tanY;
        out[c][2] = w - 0.01f;  // the near plane 1 cm out: 0 <= z <= w clips what is behind
        out[c][3] = w;
        anyInFront = anyInFront || w > 0.01f;
    }
    return anyInFront;
}

// The quad's corners in camera space (for VSQuadCurved, which applies the eye-mirror's cubic vertical projection per grid vertex).
bool QuadCameraCorners(Layer const& layer, XrPosef const& camera, float out[4][4]) {
    XrVector3f const normal = sp::Rotate(layer.pose.orientation, {0.0f, 0.0f, 1.0f});
    XrVector3f const toCamera{camera.position.x - layer.pose.position.x, camera.position.y - layer.pose.position.y,
        camera.position.z - layer.pose.position.z};
    if (!(normal.x * toCamera.x + normal.y * toCamera.y + normal.z * toCamera.z > 0.0f)) {
        return false;
    }
    XrQuaternionf const inverse = sp::Conjugate(sp::Normalize(camera.orientation));
    float const hw = 0.5f * layer.size.width, hh = 0.5f * layer.size.height;
    float const local[4][2] = {{-hw, hh}, {hw, hh}, {-hw, -hh}, {hw, -hh}};
    bool anyInFront = false;
    for (int c = 0; c < 4; ++c) {
        XrVector3f const offset = sp::Rotate(layer.pose.orientation, {local[c][0], local[c][1], 0.0f});
        XrVector3f const world{layer.pose.position.x + offset.x - camera.position.x, layer.pose.position.y + offset.y - camera.position.y,
            layer.pose.position.z + offset.z - camera.position.z};
        XrVector3f const q = sp::Rotate(inverse, world);
        out[c][0] = q.x;
        out[c][1] = q.y;
        out[c][2] = q.z;
        out[c][3] = 1.0f;
        anyInFront = anyInFront || (-q.z > 0.01f);
    }
    return anyInFront;
}

void EmitPeriodicStats() {
    double const elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - gStatsStart).count();
    if (elapsed < kStatsSeconds) {
        return;
    }
    double const n = static_cast<double>(std::max<std::uint64_t>(gComposedSinceStats, 1));
    log::Info("spectator ({}): {} pictures and {} mirrored in {:.0f} s ({:.1f} a second shown in the window, {} Presents held back for "
              "presentHz {:.0f}); {:.1f}x{:.1f} deg; CPU per picture: copies {:.3f} ms, composite {:.3f} ms, mirror {:.3f} ms; layers: {}",
        gPictureMode, gComposedSinceStats, gMirroredSinceStats, elapsed, static_cast<double>(gShownSinceStats) / elapsed, gSkippedSinceStats,
        gPicturePresentHz, gPictureFovDeg, gPictureVFovDeg, gCopyMs / n, gComposeMs / n,
        gMirrorMs / static_cast<double>(std::max<std::uint64_t>(gMirroredSinceStats, 1)), gLastLayers.empty() ? "none" : gLastLayers);
    gShownSinceStats = gSkippedSinceStats = 0;
    gStatsStart = std::chrono::steady_clock::now();
    gComposedSinceStats = gMirroredSinceStats = 0;
    gComposeMs = gMirrorMs = gCopyMs = 0.0;
}

LayerCopy* LookupCopy(ID3D11Device* device, XrSwapchain swapchain) {
    if (auto const it = gCopies.find(swapchain); it != gCopies.end()) {
        if (it->second.written && !it->second.sliceSrvs.empty()) {
            return &it->second;
        }
        if (it->second.failed) {
            return nullptr;
        }
    }
    return StaticCopy(device, swapchain);
}

char const* ViewFramingName(sp::ViewFraming v) {
    switch (v) {
    case sp::kViewFull: return "full";
    case sp::kViewWide: return "wide";
    case sp::kViewTight: return "tight";
    default: return "full";
    }
}

char const* StabilizeName(sp::Stabilize s) {
    switch (s) {
    case sp::kStabOff: return "off";
    case sp::kStabGentle: return "gentle";
    case sp::kStabStrong: return "strong";
    default: return "gentle";
    }
}

void PruneUnusedCopies(std::vector<ProjectionView> const& projectionViews, std::vector<Layer> const& layers) {
    for (ProjectionView const& v : projectionViews) {
        if (auto const it = gCopies.find(v.swapchain); it != gCopies.end()) {
            it->second.lastSeenFrame = gFrameCounter;
        }
    }
    for (Layer const& l : layers) {
        if (auto const it = gCopies.find(l.swapchain); it != gCopies.end()) {
            it->second.lastSeenFrame = gFrameCounter;
        }
    }
    for (auto it = gCopies.begin(); it != gCopies.end();) {
        if (!it->second.isStatic && gFrameCounter - it->second.lastSeenFrame > 600) {
            it = gCopies.erase(it);
        } else {
            ++it;
        }
    }
}

ID3D11Texture2D* ComposeEyeMirror(sp::Frame const& latest, std::vector<ProjectionView> const& projectionViews,
    std::vector<Layer> const& layers, std::chrono::steady_clock::time_point begin) {
    UINT const outW = (latest.width >= 320 && latest.width <= 3840) ? latest.width : 1920u;
    UINT const outH = (latest.height >= 180 && latest.height <= 2160) ? latest.height : 1080u;
    auto const framing = (latest.viewFraming >= sp::kViewFull && latest.viewFraming <= sp::kViewTight)
        ? static_cast<sp::ViewFraming>(latest.viewFraming) : sp::kViewFull;
    auto const stab = (latest.stabilize >= sp::kStabOff && latest.stabilize <= sp::kStabStrong)
        ? static_cast<sp::Stabilize>(latest.stabilize) : sp::kStabGentle;
    gLastViewFraming = framing;
    gLastStabilize = stab;

    // Find a D3D11 device from any copied swapchain or the desktop window.
    ComPtr<ID3D11Device> deviceRef;
    for (auto const& [swapchain, copy] : gCopies) {
        if (!copy.sliceTextures.empty() && copy.sliceTextures[0] != nullptr) {
            copy.sliceTextures[0]->GetDevice(deviceRef.GetAddressOf());
            break;
        }
    }
    if (deviceRef == nullptr) {
        deviceRef = gWindowDevice;
    }
    ID3D11Device* const device = deviceRef.Get();
    if (device == nullptr) {
        Reason("waiting: eye images not copied yet");
        return nullptr;
    }
    if (!EnsurePipeline(device)) {
        Reason("off: no pipeline");
        return nullptr;
    }

    // Group non-backdrop projection views by OpenXR submission layerIndex.
    struct EyeGroup {
        std::uint32_t layerIndex = 0;
        XrCompositionLayerFlags flags = 0;
        ProjectionView const* left = nullptr;
        LayerCopy* leftCopy = nullptr;
        ProjectionView const* right = nullptr;
        LayerCopy* rightCopy = nullptr;
    };
    std::vector<EyeGroup> groups;
    for (ProjectionView const& v : projectionViews) {
        if (v.name == "backdrop") {
            continue;  // CinemaBackdrop is for the headset's surround behind the 3D cinema screen, not the flat streamer feed
        }
        LayerCopy* const copy = LookupCopy(device, v.swapchain);
        if (copy == nullptr || SrvFor(*copy, v.arrayIndex) == nullptr) {
            continue;
        }
        EyeGroup* grp = nullptr;
        for (EyeGroup& g : groups) {
            if (g.layerIndex == v.layerIndex) {
                grp = &g;
                break;
            }
        }
        if (grp == nullptr) {
            groups.push_back({v.layerIndex, v.flags, nullptr, nullptr, nullptr, nullptr});
            grp = &groups.back();
        }
        if (v.eye == 0) {
            grp->left = &v;
            grp->leftCopy = copy;
        } else if (v.eye == 1) {
            grp->right = &v;
            grp->rightCopy = copy;
        }
    }

    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());
    std::string drawn;
    std::size_t layersDrawn = 0;

    // Find the first opaque (non-blended) world projection group. Blended overlay projections alone (e.g.
    // GalaxyHologram over an opaque flat screen quad) stay in the screen passthrough path so they draw over the screen.
    std::size_t baseGroupIdx = SIZE_MAX;
    for (std::size_t gi = 0; gi < groups.size(); ++gi) {
        if ((groups[gi].flags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT) == 0) {
            baseGroupIdx = gi;
            break;
        }
    }

    auto planForGroup = [&](EyeGroup const& g, sp::Stabilize useStab, XrQuaternionf& outHeadOri, sp::EyePlan& outPlan) -> bool {
        ProjectionView const* const prim = g.right != nullptr ? g.right : g.left;
        if (prim == nullptr) return false;
        outHeadOri = (g.left != nullptr && g.right != nullptr)
            ? sp::MidpointOrientation(g.left->pose.orientation, g.right->pose.orientation)
            : sp::Normalize(prim->pose.orientation);
        XrQuaternionf const invHead = sp::Conjugate(outHeadOri);
        XrFovf const leftFov = g.left != nullptr
            ? sp::ProjectFovIntoFrame(g.left->fov, sp::Multiply(invHead, sp::Normalize(g.left->pose.orientation)))
            : sp::ProjectFovIntoFrame(prim->fov, sp::Multiply(invHead, sp::Normalize(prim->pose.orientation)));
        XrFovf const rightFov = g.right != nullptr
            ? sp::ProjectFovIntoFrame(g.right->fov, sp::Multiply(invHead, sp::Normalize(g.right->pose.orientation)))
            : leftFov;
        outPlan = sp::PlanEyeView(leftFov, rightFov, static_cast<int>(outW), static_cast<int>(outH), framing, useStab);
        if (!outPlan.valid) {
            outPlan = sp::PlanEyeView(prim->fov, prim->fov, static_cast<int>(outW), static_cast<int>(outH), framing, useStab);
        }
        return outPlan.valid;
    };

    auto drawEyeGroup = [&](EyeGroup const& g, sp::EyePlan const& usePlan, XrPosef const& useCamPose, bool blend, bool countAsOverlay) {
        ProjectionView const* const gPrim = g.right != nullptr ? g.right : g.left;
        LayerCopy const* const gPrimCopy = g.right != nullptr ? g.rightCopy : g.leftCopy;
        ProjectionView const* const gSec = (g.right != nullptr && g.left != nullptr) ? g.left : nullptr;
        LayerCopy const* const gSecCopy = gSec != nullptr ? g.leftCopy : nullptr;
        ID3D11ShaderResourceView* const primSrv = (gPrim != nullptr && gPrimCopy != nullptr) ? SrvFor(*gPrimCopy, gPrim->arrayIndex) : nullptr;
        ID3D11ShaderResourceView* const secSrv = (gSec != nullptr && gSecCopy != nullptr) ? SrvFor(*gSecCopy, gSec->arrayIndex) : primSrv;
        if (primSrv == nullptr) {
            return;
        }
        EyeParams ep{};
        ep.eyeProj[0] = usePlan.tanHalfX;
        ep.eyeProj[1] = usePlan.tanHalfY;
        ep.eyeProj[2] = usePlan.yCenter;
        ep.eyeProj[3] = usePlan.verticalCurve;
        XrQuaternionf const qPrim = sp::Normalize(sp::Multiply(sp::Conjugate(sp::Normalize(gPrim->pose.orientation)), useCamPose.orientation));
        ep.qCamToPrim[0] = qPrim.x;
        ep.qCamToPrim[1] = qPrim.y;
        ep.qCamToPrim[2] = qPrim.z;
        ep.qCamToPrim[3] = qPrim.w;
        ep.primFov[0] = std::tan(gPrim->fov.angleLeft);
        ep.primFov[1] = std::tan(gPrim->fov.angleRight);
        ep.primFov[2] = std::tan(gPrim->fov.angleDown);
        ep.primFov[3] = std::tan(gPrim->fov.angleUp);
        SubImageUvRect(gPrim->rect, gPrimCopy->width, gPrimCopy->height, true, ep.primRect);
        if (gSec != nullptr && secSrv != nullptr) {
            XrQuaternionf const secNorm = sp::Normalize(gSec->pose.orientation);
            XrQuaternionf const qSec = sp::Normalize(sp::Multiply(sp::Conjugate(secNorm), useCamPose.orientation));
            ep.qCamToSec[0] = qSec.x;
            ep.qCamToSec[1] = qSec.y;
            ep.qCamToSec[2] = qSec.z;
            ep.qCamToSec[3] = qSec.w;
            XrVector3f const posDiff{gPrim->pose.position.x - gSec->pose.position.x,
                gPrim->pose.position.y - gSec->pose.position.y,
                gPrim->pose.position.z - gSec->pose.position.z};
            XrVector3f const eyeDeltaSec = sp::Rotate(sp::Conjugate(secNorm), posDiff);
            ep.eyeDelta[0] = eyeDeltaSec.x;
            ep.eyeDelta[1] = eyeDeltaSec.y;
            ep.eyeDelta[2] = eyeDeltaSec.z;
            ep.eyeDelta[3] = 2.5f;  // convergence distance (m) for outer nasal-edge blend
            ep.secFov[0] = std::tan(gSec->fov.angleLeft);
            ep.secFov[1] = std::tan(gSec->fov.angleRight);
            ep.secFov[2] = std::tan(gSec->fov.angleDown);
            ep.secFov[3] = std::tan(gSec->fov.angleUp);
            SubImageUvRect(gSec->rect, gSecCopy->width, gSecCopy->height, true, ep.secRect);
            ep.eyeFlags[0] = 1.0f;
            ep.eyeFlags[2] = gSecCopy->needsSrgbDecode ? 1.0f : 0.0f;
        } else {
            ep.qCamToSec[3] = 1.0f;
            ep.eyeFlags[0] = 0.0f;
        }
        bool const premultiplied = blend && (g.flags & XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT) == 0;
        ep.eyeFlags[1] = gPrimCopy->needsSrgbDecode ? 1.0f : 0.0f;
        ep.eyeFlags[3] = blend ? 0.0f : 1.0f;
        SetEyeParams(context.Get(), ep);
        Bind(context.Get(), gPipeline.vsFull.Get(), gPipeline.psEyeMirror.Get(),
            !blend ? gPipeline.opaque.Get() : premultiplied ? gPipeline.premultiplied.Get() : gPipeline.straight.Get());
        ID3D11ShaderResourceView* const srvs[2] = {primSrv, secSrv};
        context->PSSetShaderResources(0, 2, srvs);
        context->Draw(3, 0);
        if (countAsOverlay) {
            ++layersDrawn;
            drawn += (drawn.empty() ? "" : ", ") + (gPrim->name.empty() ? std::string("proj") : gPrim->name);
        }
    };

    if (baseGroupIdx != SIZE_MAX) {
        // ---- World VR eyes path ----
        EyeGroup const& base = groups[baseGroupIdx];
        ProjectionView const* const prim = base.right != nullptr ? base.right : base.left;
        XrQuaternionf headOri{0.0f, 0.0f, 0.0f, 1.0f};
        sp::EyePlan plan{};
        if (!planForGroup(base, stab, headOri, plan)) {
            Reason("waiting: eye FOV not valid yet");
            return nullptr;
        }
        if (!EnsurePicture(device, outW, outH)) {
            Reason("off: no picture texture");
            return nullptr;
        }
        auto const now = std::chrono::steady_clock::now();
        float dtS = 0.0f;
        if (!gHaveEyeTime) {
            sp::Reset(gStabilizer);
            gHaveEyeTime = true;
        } else {
            double const sec = std::chrono::duration<double>(now - gLastEyeTime).count();
            if (sec > 0.5 || sec < 0.0) {
                sp::Reset(gStabilizer);
            } else {
                dtS = static_cast<float>(sec);
            }
        }
        gLastEyeTime = now;
        sp::StabilizedView const sv = sp::StepEyeStabilizer(gStabilizer, headOri, dtS, stab, plan);
        XrPosef const camPose{sv.orientation, prim->pose.position};

        {
            StateGuard const guard(context.Get());
            ID3D11RenderTargetView* const rtv = gPicture.rtv.Get();
            context->OMSetRenderTargets(1, &rtv, nullptr);
            D3D11_VIEWPORT const viewport{0.0f, 0.0f, static_cast<float>(gPicture.width), static_cast<float>(gPicture.height), 0.0f, 1.0f};
            context->RSSetViewports(1, &viewport);
            D3D11_RECT const scissor{0, 0, static_cast<LONG>(gPicture.width), static_cast<LONG>(gPicture.height)};
            context->RSSetScissorRects(1, &scissor);

            // Base opaque world eyes first, then overlay projections and located quads in true OpenXR layerIndex order.
            drawEyeGroup(base, plan, camPose, false, false);

            struct DrawItem {
                std::uint32_t layerIndex = 0;
                bool isGroup = false;
                std::size_t idx = 0;
            };
            std::vector<DrawItem> items;
            for (std::size_t gi = 0; gi < groups.size(); ++gi) {
                if (gi != baseGroupIdx) {
                    items.push_back({groups[gi].layerIndex, true, gi});
                }
            }
            if ((latest.flags & sp::kFlagLayers) != 0) {
                for (std::size_t li = 0; li < layers.size(); ++li) {
                    Layer const& layer = layers[li];
                    if (!layer.located || layer.name == "vignette" || layer.visibility == XR_EYE_VISIBILITY_LEFT) {
                        continue;
                    }
                    items.push_back({layer.layerIndex, false, li});
                }
            }
            std::stable_sort(items.begin(), items.end(),
                [](DrawItem const& a, DrawItem const& b) { return a.layerIndex < b.layerIndex; });

            Params params{};
            params.proj[0] = plan.tanHalfX;
            params.proj[1] = plan.tanHalfY;
            params.proj[2] = plan.yCenter;
            params.proj[3] = plan.verticalCurve;
            for (DrawItem const& item : items) {
                if (item.isGroup) {
                    EyeGroup const& g = groups[item.idx];
                    bool const blend = (g.flags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT) != 0;
                    drawEyeGroup(g, plan, camPose, blend, true);
                    continue;
                }
                Layer const& layer = layers[item.idx];
                LayerCopy* const copy = LookupCopy(device, layer.swapchain);
                ID3D11ShaderResourceView* const srv = copy != nullptr ? SrvFor(*copy, layer.arrayIndex) : nullptr;
                if (srv == nullptr || !QuadCameraCorners(layer, camPose, params.corners)) {
                    continue;
                }
                SubImageUvRect(layer.rect, copy->width, copy->height, false, params.uvRect);
                bool const blend = (layer.flags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT) != 0;
                bool const premultiplied = blend && (layer.flags & XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT) == 0;
                params.mode[0] = 0.0f;
                params.mode[1] = 1.0f;
                params.mode[2] = blend ? 0.0f : 1.0f;
                params.mode[3] = copy->needsSrgbDecode ? 1.0f : 0.0f;
                SetParams(context.Get(), params);
                Bind(context.Get(), gPipeline.vsQuadCurved.Get(), gPipeline.psQuad.Get(),
                    !blend ? gPipeline.opaque.Get() : premultiplied ? gPipeline.premultiplied.Get() : gPipeline.straight.Get());
                context->PSSetShaderResources(0, 1, &srv);
                context->Draw(384, 0);  // 8x8 grid = 64 quads * 6 verts
                ++layersDrawn;
                drawn += (drawn.empty() ? "" : ", ") + (layer.name.empty() ? std::string("quad") : layer.name);
            }
        }

        gPictureMs = GetTickCount64();
        gPictureMirror = (latest.flags & sp::kFlagMirror) != 0;
        gPicturePresentHz = latest.presentHz;
        gPictureFovDeg = plan.hFovDeg;
        gPictureVFovDeg = plan.vFovDeg;
        gPictureVerticalCurve = plan.verticalCurve;
        gPictureMode = "eyes";
        ++gFramesComposed;
        ++gComposedSinceStats;
        gLayersDrawn += layersDrawn;
        gLastLayers = drawn;
        gComposeMs += Ms(begin);
        Reason(std::format("eye-mirror: {}x{} ({:.0f}x{:.0f} deg, view={}, stabilize={})", gPicture.width, gPicture.height,
            plan.hFovDeg, plan.vFovDeg, ViewFramingName(framing), StabilizeName(stab)));
        if (!gLoggedFirst) {
            gLoggedFirst = true;
            log::Info("spectator: first eye-mirror picture: {}x{} ({:.1f}x{:.1f} deg, curve {:.2f}, view={}, stabilize={}), {} layer{} ({})",
                gPicture.width, gPicture.height, plan.hFovDeg, plan.vFovDeg, plan.verticalCurve, ViewFramingName(framing), StabilizeName(stab),
                layersDrawn, layersDrawn == 1 ? "" : "s", drawn.empty() ? "none" : drawn);
        }
        EmitPeriodicStats();
        return gPicture.texture.Get();
    }

    // ---- Cinema screen / flat menu / transition passthrough path (no opaque world projection layer) ----
    sp::Reset(gStabilizer);
    gHaveEyeTime = false;
    bool const showLayers = (latest.flags & sp::kFlagLayers) != 0;
    Layer const* screenLayer = nullptr;
    LayerCopy* screenCopy = nullptr;
    Layer const* menuLayer = nullptr;
    LayerCopy* menuCopy = nullptr;
    Layer const* fadeLayer = nullptr;
    LayerCopy* fadeCopy = nullptr;
    struct PassOverlay {
        std::uint32_t layerIndex = 0;
        enum class Kind { QuadOnScreen, Menu, Fade, BlendedProj } kind = Kind::QuadOnScreen;
        Layer const* layer = nullptr;
        LayerCopy const* copy = nullptr;
        std::size_t groupIdx = 0;
    };
    std::vector<PassOverlay> overlays;
    for (Layer const& layer : layers) {
        if (layer.name == "vignette" || layer.visibility == XR_EYE_VISIBILITY_LEFT) {
            continue;
        }
        LayerCopy* const copy = LookupCopy(device, layer.swapchain);
        if (copy == nullptr || SrvFor(*copy, layer.arrayIndex) == nullptr) {
            continue;
        }
        bool const opaque = (layer.flags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT) == 0;
        if (layer.name == "mainmenu" || layer.name == "menu") {
            menuLayer = &layer;
            menuCopy = copy;
        } else if (layer.name == "fade") {
            fadeLayer = &layer;
            fadeCopy = copy;
        } else if (layer.name == "hud" || layer.name == "gamepointer" || layer.name == "wheel" ||
                   layer.name == "convosub" || layer.name == "label") {
            overlays.push_back({layer.layerIndex, PassOverlay::Kind::QuadOnScreen, &layer, copy, 0});
        } else if (layer.name.empty() || layer.name.rfind("quad", 0) == 0) {
            bool const preferRight = layer.visibility == XR_EYE_VISIBILITY_RIGHT || layer.visibility == XR_EYE_VISIBILITY_BOTH;
            if (opaque) {
                if (screenLayer == nullptr || preferRight) {
                    screenLayer = &layer;
                    screenCopy = copy;
                }
            } else {
                overlays.push_back({layer.layerIndex, PassOverlay::Kind::QuadOnScreen, &layer, copy, 0});
            }
        }
    }
    if (menuLayer != nullptr && menuCopy != nullptr) {
        overlays.push_back({menuLayer->layerIndex, PassOverlay::Kind::Menu, menuLayer, menuCopy, 0});
    }
    if (fadeLayer != nullptr && fadeCopy != nullptr) {
        overlays.push_back({fadeLayer->layerIndex, PassOverlay::Kind::Fade, fadeLayer, fadeCopy, 0});
    }
    for (std::size_t gi = 0; gi < groups.size(); ++gi) {
        overlays.push_back({groups[gi].layerIndex, PassOverlay::Kind::BlendedProj, nullptr, nullptr, gi});
    }
    if (screenLayer == nullptr && (!showLayers || overlays.empty())) {
        Reason("waiting: no eye or screen image copied yet");
        return nullptr;
    }
    if (!EnsurePicture(device, outW, outH)) {
        Reason("off: no picture texture");
        return nullptr;
    }

    {
        StateGuard const guard(context.Get());
        ID3D11RenderTargetView* const rtv = gPicture.rtv.Get();
        context->OMSetRenderTargets(1, &rtv, nullptr);
        float const black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        context->ClearRenderTargetView(rtv, black);
        D3D11_RECT const scissor{0, 0, static_cast<LONG>(gPicture.width), static_cast<LONG>(gPicture.height)};
        context->RSSetScissorRects(1, &scissor);

        auto drawQuad2D = [&](Layer const& layer, LayerCopy const& copy, D3D11_VIEWPORT const& vp, bool forceOpaque) {
            ID3D11ShaderResourceView* const srv = SrvFor(copy, layer.arrayIndex);
            if (srv == nullptr) {
                return;
            }
            context->RSSetViewports(1, &vp);
            Params params{};
            params.corners[0][0] = -1.0f; params.corners[0][1] = 1.0f;  params.corners[0][2] = 0.0f; params.corners[0][3] = 1.0f;
            params.corners[1][0] = 1.0f;  params.corners[1][1] = 1.0f;  params.corners[1][2] = 0.0f; params.corners[1][3] = 1.0f;
            params.corners[2][0] = -1.0f; params.corners[2][1] = -1.0f; params.corners[2][2] = 0.0f; params.corners[2][3] = 1.0f;
            params.corners[3][0] = 1.0f;  params.corners[3][1] = -1.0f; params.corners[3][2] = 0.0f; params.corners[3][3] = 1.0f;
            SubImageUvRect(layer.rect, copy.width, copy.height, true, params.uvRect);
            bool const blend = !forceOpaque && (layer.flags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT) != 0;
            bool const premultiplied = blend && (layer.flags & XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT) == 0;
            params.mode[0] = 0.0f;
            params.mode[1] = 1.0f;
            params.mode[2] = blend ? 0.0f : 1.0f;
            params.mode[3] = copy.needsSrgbDecode ? 1.0f : 0.0f;
            SetParams(context.Get(), params);
            Bind(context.Get(), gPipeline.vsQuad.Get(), gPipeline.psQuad.Get(),
                !blend ? gPipeline.opaque.Get() : premultiplied ? gPipeline.premultiplied.Get() : gPipeline.straight.Get());
            context->PSSetShaderResources(0, 1, &srv);
            context->Draw(6, 0);
            ++layersDrawn;
            drawn += (drawn.empty() ? "" : ", ") + (layer.name.empty() ? std::string("screen") : layer.name);
        };

        auto layerAspect = [](Layer const& layer, LayerCopy const& copy) {
            if (layer.size.width > 1e-4f && layer.size.height > 1e-4f) {
                return layer.size.width / layer.size.height;
            }
            if (layer.rect.extent.width > 0 && layer.rect.extent.height > 0) {
                return static_cast<float>(layer.rect.extent.width) / static_cast<float>(layer.rect.extent.height);
            }
            return copy.height > 0 ? static_cast<float>(copy.width) / static_cast<float>(copy.height) : (16.0f / 9.0f);
        };

        D3D11_VIEWPORT const fullVp{0.0f, 0.0f, static_cast<float>(gPicture.width), static_cast<float>(gPicture.height), 0.0f, 1.0f};
        D3D11_VIEWPORT screenVp = fullVp;
        if (screenLayer != nullptr && screenCopy != nullptr) {
            screenVp = AspectViewport(gPicture.width, gPicture.height, layerAspect(*screenLayer, *screenCopy), 1.0f);
            drawQuad2D(*screenLayer, *screenCopy, screenVp, true);
        }
        if (showLayers) {
            std::stable_sort(overlays.begin(), overlays.end(),
                [](PassOverlay const& a, PassOverlay const& b) { return a.layerIndex < b.layerIndex; });
            for (PassOverlay const& ov : overlays) {
                if (ov.kind == PassOverlay::Kind::QuadOnScreen && ov.layer != nullptr && ov.copy != nullptr) {
                    drawQuad2D(*ov.layer, *ov.copy, screenVp, false);
                } else if (ov.kind == PassOverlay::Kind::Menu && ov.layer != nullptr && ov.copy != nullptr) {
                    D3D11_VIEWPORT const menuVp = AspectViewport(gPicture.width, gPicture.height,
                        layerAspect(*ov.layer, *ov.copy), screenLayer != nullptr ? 0.88f : 0.94f);
                    drawQuad2D(*ov.layer, *ov.copy, menuVp, false);
                } else if (ov.kind == PassOverlay::Kind::Fade && ov.layer != nullptr && ov.copy != nullptr) {
                    drawQuad2D(*ov.layer, *ov.copy, fullVp, false);
                } else if (ov.kind == PassOverlay::Kind::BlendedProj) {
                    EyeGroup const& g = groups[ov.groupIdx];
                    ProjectionView const* const gPrim = g.right != nullptr ? g.right : g.left;
                    XrQuaternionf projHeadOri{0.0f, 0.0f, 0.0f, 1.0f};
                    sp::EyePlan projPlan{};
                    if (gPrim != nullptr && planForGroup(g, sp::kStabOff, projHeadOri, projPlan)) {
                        context->RSSetViewports(1, &fullVp);
                        XrPosef const projCam{projHeadOri, gPrim->pose.position};
                        drawEyeGroup(g, projPlan, projCam, true, true);
                    }
                }
            }
        }
    }

    gPictureMs = GetTickCount64();
    gComposeState = latest.state;
    gComposeGeneration = latest.generation;
    gPictureMirror = (latest.flags & sp::kFlagMirror) != 0;
    gPicturePresentHz = latest.presentHz;
    gPictureFovDeg = 0.0f;
    gPictureVFovDeg = 0.0f;
    gPictureVerticalCurve = 0.0f;
    gPictureMode = "screen";
    ++gFramesComposed;
    ++gComposedSinceStats;
    gLayersDrawn += layersDrawn;
    gLastLayers = drawn;
    gComposeMs += Ms(begin);
    Reason(std::format("screen-passthrough: {}x{} ({})", gPicture.width, gPicture.height, drawn.empty() ? "black" : drawn));
    if (!gLoggedFirst) {
        gLoggedFirst = true;
        log::Info("spectator: first screen-passthrough picture: {}x{}, {} layer{} ({})", gPicture.width, gPicture.height, layersDrawn,
            layersDrawn == 1 ? "" : "s", drawn.empty() ? "none" : drawn);
    }
    EmitPeriodicStats();
    return gPicture.texture.Get();
}

// Eye-mirror frames hold only config (no engine pointers), so tolerate up to 3 s of level-load hitches without
// tearing down the picture or flashing back to Halcyon's raw mirror; SceneCapture2D frames keep the strict 250 ms cap.
sp::Frame LatestFrame() {
    sp::Frame frame = sp::Latest(3000);
    if (frame.state == sp::kCapturing && GetTickCount64() - frame.timeMs > 250) {
        frame.state = sp::kOff;
    }
    return frame;
}

} // namespace

void OnSessionCreated() {
    gCopies.clear();
    gProjection.clear();
    sp::Reset(gStabilizer);
    gHaveEyeTime = false;
    gPace = {};
    gComposedThisFrame = false;
    gLastEndFrameUs = 0;
    gComposeState = sp::kOff;
    gComposeGeneration = 0;
}

void NoteFrame(std::uint64_t pairArm, float floatWhiteScale) {
    gPairArm = pairArm;
    gWhiteScale = floatWhiteScale > 0.0f && std::isfinite(floatWhiteScale) ? floatWhiteScale : 1.0f;
    sp::Frame const latest = LatestFrame();
    bool const eyeMode = latest.state == sp::kEyeMirror;
    bool const wanted = eyeMode || (latest.state == sp::kCapturing && latest.resource != 0);
    bool const wasEyeMode = gEyeMirror.load(std::memory_order_relaxed);
    if (!wanted && gWanted.load(std::memory_order_relaxed)) {
        gCopies.clear();  // the memory back: nothing is copied while it's off
        gCapture = Capture{};
        gPicture = Picture{};
        gBackbuffer = Backbuffer{};
        gPictureMirror = false;
        gPictureMode = "off";
        sp::Reset(gStabilizer);
        gHaveEyeTime = false;
        gPace = {};
        gComposedThisFrame = false;
        gLastEndFrameUs = 0;
        gComposeState = sp::kOff;
        gComposeGeneration = 0;
        Reason(latest.state == sp::kCapturing ? "no render target yet" : "off: the mod isn't capturing");
    } else if (wanted && eyeMode != wasEyeMode) {
        if (eyeMode) {
            gCapture = Capture{};  // switching from SceneCapture2D to eye-mirror
        } else {
            for (XrSwapchain const s : gProjection) {
                gCopies.erase(s);  // switching from eye-mirror to SceneCapture2D: free eye copies
            }
            sp::Reset(gStabilizer);
            gHaveEyeTime = false;
        }
    }
    gEyeMirror.store(eyeMode, std::memory_order_relaxed);
    gWanted.store(wanted, std::memory_order_relaxed);
}

void NoteDrawArm(std::uint64_t arm) {
    sp::NoteDrawArm(arm);
}

bool Wanted() {
    return gWanted.load(std::memory_order_relaxed);
}

void OnImageReleased(XrSwapchain swapchain, ID3D11Texture2D* image) {
    if (!Wanted() || image == nullptr) {
        return;
    }
    if (!gEyeMirror.load(std::memory_order_relaxed) && gProjection.count(swapchain) != 0) {
        return;
    }
    auto const begin = std::chrono::steady_clock::now();
    LayerCopy& copy = gCopies[swapchain];
    copy.lastSeenFrame = gFrameCounter;
    if (copy.failed || copy.isStatic) {
        return;
    }
    D3D11_TEXTURE2D_DESC desc{};
    image->GetDesc(&desc);
    if (desc.SampleDesc.Count != 1 || desc.ArraySize == 0) {
        copy.failed = true;
        log::Info("spectator: a swapchain ({}x{}, {} samples, {} layers) isn't copied: left out of the picture", desc.Width, desc.Height,
            desc.SampleDesc.Count, desc.ArraySize);
        return;
    }
    ComPtr<ID3D11Device> device;
    image->GetDevice(device.GetAddressOf());
    if (copy.sliceTextures.empty() || copy.width != desc.Width || copy.height != desc.Height || copy.arraySize != desc.ArraySize ||
        copy.mipLevels != desc.MipLevels || copy.sourceFormat != desc.Format) {
        auto const format = CopyFormatFor(desc.Format);
        if (!format) {
            copy.failed = true;
            log::Info("spectator: a swapchain has format {}: left out of the picture", static_cast<int>(desc.Format));
            return;
        }
        D3D11_TEXTURE2D_DESC td = desc;
        td.ArraySize = 1;  // each slice gets its own Texture2D so HLSL Texture2D SRVs always match dimension
        td.Format = format->storage;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.CPUAccessFlags = 0;
        td.MiscFlags = 0;
        copy.sliceTextures.clear();
        copy.sliceSrvs.clear();
        copy.sliceTextures.resize(desc.ArraySize);
        copy.sliceSrvs.resize(desc.ArraySize);
        for (UINT slice = 0; slice < desc.ArraySize; ++slice) {
            if (FAILED(device->CreateTexture2D(&td, nullptr, copy.sliceTextures[slice].GetAddressOf()))) {
                copy.failed = true;
                copy.sliceTextures.clear();
                copy.sliceSrvs.clear();
                log::Warn("spectator: no copy of a {}x{} swapchain (format {}, slice {}): left out of the picture",
                    desc.Width, desc.Height, static_cast<int>(desc.Format), slice);
                return;
            }
            D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
            sd.Format = format->view;
            sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            sd.Texture2D.MipLevels = desc.MipLevels;
            if (FAILED(device->CreateShaderResourceView(copy.sliceTextures[slice].Get(), &sd, copy.sliceSrvs[slice].GetAddressOf()))) {
                copy.failed = true;
                copy.sliceTextures.clear();
                copy.sliceSrvs.clear();
                log::Warn("spectator: no SRV of format {} on {}x{} swapchain slice {}", static_cast<int>(format->view), desc.Width, desc.Height, slice);
                return;
            }
        }
        copy.width = desc.Width;
        copy.height = desc.Height;
        copy.arraySize = desc.ArraySize;
        copy.mipLevels = desc.MipLevels;
        copy.sourceFormat = desc.Format;
        copy.needsSrgbDecode = format->needsSrgbDecode;
    }
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());
    if (desc.ArraySize == 1) {
        context->CopyResource(copy.sliceTextures[0].Get(), image);
    } else {
        UINT const mips = desc.MipLevels != 0 ? desc.MipLevels : 1u;
        for (UINT slice = 0; slice < desc.ArraySize; ++slice) {
            for (UINT mip = 0; mip < mips; ++mip) {
                context->CopySubresourceRegion(copy.sliceTextures[slice].Get(), mip, 0, 0, 0, image,
                    D3D11CalcSubresource(mip, slice, mips), nullptr);
            }
        }
    }
    copy.written = true;
    gCopyMs += Ms(begin);
}

ID3D11Texture2D* OnEndFrame(std::vector<ProjectionView> const& projectionViews, std::vector<Layer> const& layers) {
    ++gFrameCounter;
    bool const eyeMode = gEyeMirror.load(std::memory_order_relaxed);
    for (ProjectionView const& v : projectionViews) {
        if (gProjection.insert(v.swapchain).second && !eyeMode) {
            gCopies.erase(v.swapchain);  // copied once before it was known to be an eye (kCapturing doesn't need it)
        }
    }
    PruneUnusedCopies(projectionViews, layers);
    if (!Wanted()) {
        gPictureMirror = false;
        return nullptr;
    }
    auto const begin = std::chrono::steady_clock::now();
    auto const nowUs = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(begin.time_since_epoch()).count());
    gLastEndFrameUs = nowUs;
    sp::Frame const latest = LatestFrame();
    // Single PresentPace bucket drives both GPU compose (here) and desktop MirrorPresent (PresentDecision),
    // eliminating phase-beat judder and wasted GPU composes above latest.presentHz.
    bool const paced = latest.presentHz > 0.0f && std::isfinite(latest.presentHz);
    bool const snapArmed = testloop::SnapshotArmed();
    bool const canReuse = paced && gPicture.texture != nullptr && gPictureMs != 0 &&
        latest.state == gComposeState && latest.generation == gComposeGeneration;
    if (canReuse) {
        std::uint64_t const nowMs = GetTickCount64();
        std::uint64_t const freshMs = PictureFreshMs();
        // Keep picture well within PictureFreshMs() AND eye stabilizer dtS < 0.5 s (2.5 Hz floor).
        float const minFreshHz = std::max(latest.state == sp::kEyeMirror ? 2.5f : 0.0f, 2000.0f / static_cast<float>(freshMs));
        float const composeHz = std::max(latest.presentHz, minFreshHz);
        bool const due = sp::PresentDue(gPace, nowUs, composeHz);
        bool const freshnessNeeded = nowMs < gPictureMs || (nowMs - gPictureMs) >= (freshMs / 2);
        if (!due && !freshnessNeeded && !snapArmed) {
            gComposedThisFrame = false;
            gPictureMirror = (latest.flags & sp::kFlagMirror) != 0;
            gPicturePresentHz = latest.presentHz;
            return gPicture.texture.Get();
        }
        gComposedThisFrame = due || freshnessNeeded;
    } else {
        gPace = {};
        if (paced) {
            (void)sp::PresentDue(gPace, nowUs, latest.presentHz);  // anchor bucket at first composed frame
        }
        gComposedThisFrame = true;
    }
    if (latest.state == sp::kEyeMirror) {
        ID3D11Texture2D* const pic = ComposeEyeMirror(latest, projectionViews, layers, begin);
        if (pic != nullptr) {
            gComposeState = latest.state;
            gComposeGeneration = latest.generation;
        } else if ((latest.flags & sp::kFlagMirror) == 0) {
            gPictureMirror = false;
        }
        return pic;
    }
    gPictureMirror = false;
    if (latest.state != sp::kCapturing || latest.width == 0 || latest.height == 0) {
        Reason("no render target yet");
        return nullptr;
    }
    // The publish the presented Draw rendered (its pair arm), else the one before the latest (research/39 section 5).
    std::optional<sp::Frame> rendered;
    bool fromArm = false;
    if (auto const sequence = sp::SequenceForArm(gPairArm)) {
        rendered = sp::BySequence(*sequence);
        fromArm = rendered && rendered->state == sp::kCapturing && rendered->generation == latest.generation;
        if (!fromArm) {
            Reason("waiting: the presented Draw rendered before the capture was on");
            return nullptr;
        }
    } else {
        if (latest.enabledTicks < kWarmupTicks) {
            Reason("waiting: just enabled");
            return nullptr;
        }
        rendered = sp::BySequence(latest.sequence - 1);
        if (!rendered || rendered->state != sp::kCapturing || rendered->generation != latest.generation) {
            rendered = latest;
        }
    }
    // A context and device: from any quad's copy, else from the capture search's d3d11 (the game's device).
    ID3D11Device* device = nullptr;
    ComPtr<ID3D11Device> deviceRef;
    for (auto const& [swapchain, copy] : gCopies) {
        if (!copy.sliceTextures.empty() && copy.sliceTextures[0] != nullptr) {
            copy.sliceTextures[0]->GetDevice(deviceRef.GetAddressOf());
            break;
        }
    }
    if (deviceRef == nullptr && gCapture.texture != nullptr) {
        gCapture.texture->GetDevice(deviceRef.GetAddressOf());
    }
    if (deviceRef == nullptr) {
        deviceRef = gWindowDevice;  // a reference of our own for this frame (ComPtr's assignment AddRefs)
    }
    if (deviceRef == nullptr) {
        // The first frames: the capture's texture through the search, which needs no device to find it.
        D3D11_TEXTURE2D_DESC desc{};
        sc::TexturePath hint = gHint;
        if (ID3D11Texture2D* const t = scope_capture_source::FindTargetTexture(latest.resource, latest.width, latest.height, hint, &desc)) {
            t->GetDevice(deviceRef.GetAddressOf());
            t->Release();
        }
    }
    device = deviceRef.Get();
    if (device == nullptr) {
        Reason("looking for the render target's texture");
        return nullptr;
    }
    if (!EnsurePipeline(device)) {
        Reason("off: no pipeline");
        return nullptr;
    }
    if (!ResolveCapture(device, latest)) {
        Reason(gCapture.gaveUp ? "off: the render target's texture wasn't found" : "looking for the render target's texture");
        return nullptr;
    }
    if (!EnsurePicture(device, gCapture.desc.Width, gCapture.desc.Height)) {
        Reason("off: no picture texture");
        return nullptr;
    }
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());
    std::string drawn;
    std::size_t layersDrawn = 0;
    {
        StateGuard const guard(context.Get());
        ID3D11RenderTargetView* const rtv = gPicture.rtv.Get();
        context->OMSetRenderTargets(1, &rtv, nullptr);
        D3D11_VIEWPORT const viewport{0.0f, 0.0f, static_cast<float>(gPicture.width), static_cast<float>(gPicture.height), 0.0f, 1.0f};
        context->RSSetViewports(1, &viewport);
        D3D11_RECT const scissor{0, 0, static_cast<LONG>(gPicture.width), static_cast<LONG>(gPicture.height)};
        context->RSSetScissorRects(1, &scissor);
        // The world: the capture, in "SDR white = 1" linear light (a float capture is in the game's float frame's scale).
        Params params{};
        params.mode[0] = gCapture.decode;
        params.mode[1] = gCapture.floatTexture ? gWhiteScale : 1.0f;
        SetParams(context.Get(), params);
        Bind(context.Get(), gPipeline.vsFull.Get(), gPipeline.psCopy.Get(), gPipeline.opaque.Get());
        ID3D11ShaderResourceView* const captureSrv = gCapture.srv.Get();
        context->PSSetShaderResources(0, 1, &captureSrv);
        context->Draw(3, 0);
        // Our layers over it, in submission order, from where the capture rendered.
        if ((rendered->flags & sp::kFlagLayers) != 0) {
            for (Layer const& layer : layers) {
                if (!layer.located || layer.name == "vignette" || layer.visibility == XR_EYE_VISIBILITY_LEFT) {
                    continue;  // the comfort vignette isn't part of the view; one eye's layers: the right eye's
                }
                LayerCopy* const copy = LookupCopy(device, layer.swapchain);
                ID3D11ShaderResourceView* const srv = copy != nullptr ? SrvFor(*copy, layer.arrayIndex) : nullptr;
                if (srv == nullptr) {
                    continue;
                }
                if (!QuadCorners(layer, rendered->pose, rendered->tanHalfX, rendered->tanHalfY, params.corners)) {
                    continue;
                }
                SubImageUvRect(layer.rect, copy->width, copy->height, false, params.uvRect);
                bool const blend = (layer.flags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT) != 0;
                bool const premultiplied = blend && (layer.flags & XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT) == 0;
                params.mode[0] = 0.0f;
                params.mode[1] = 1.0f;
                params.mode[2] = blend ? 0.0f : 1.0f;
                params.mode[3] = copy->needsSrgbDecode ? 1.0f : 0.0f;
                SetParams(context.Get(), params);
                Bind(context.Get(), gPipeline.vsQuad.Get(), gPipeline.psQuad.Get(),
                    !blend ? gPipeline.opaque.Get() : premultiplied ? gPipeline.premultiplied.Get() : gPipeline.straight.Get());
                context->PSSetShaderResources(0, 1, &srv);
                context->Draw(6, 0);
                ++layersDrawn;
                drawn += (drawn.empty() ? "" : ", ") + (layer.name.empty() ? std::string("quad") : layer.name);
            }
        }
    }
    gPictureMs = GetTickCount64();
    gComposeState = latest.state;
    gComposeGeneration = latest.generation;
    gPictureMirror = (latest.flags & sp::kFlagMirror) != 0;
    gPicturePresentHz = latest.presentHz;
    gPictureFovDeg = rendered->fovDeg;
    gPictureVFovDeg = 2.0f * std::atan(rendered->tanHalfY) * (180.0f / 3.14159265358979323846f);
    gPictureVerticalCurve = 0.0f;
    gPictureMode = "capture";
    ++gFramesComposed;
    ++gComposedSinceStats;
    gFramesFromArm += fromArm ? 1u : 0u;
    gLayersDrawn += layersDrawn;
    gLastLayers = drawn;
    gComposeMs += Ms(begin);
    Reason(std::format("composing: {}x{} from the {} camera{}", gPicture.width, gPicture.height, rendered->camera == sp::kHead ? "head" : "free",
        (rendered->flags & sp::kFlagLayers) != 0 ? "" : " (no layers: no head-tracked view, or [Spectator] layers = 0)"));
    if (!gLoggedFirst) {
        gLoggedFirst = true;
        log::Info("spectator: first picture: {}x{}, {} layer{} ({}), pose {}", gPicture.width, gPicture.height, layersDrawn, layersDrawn == 1 ? "" : "s",
            drawn.empty() ? "none" : drawn, fromArm ? "from the presented Draw's arm" : "the publish before the latest");
    }
    EmitPeriodicStats();
    return gPicture.texture.Get();
}

bool OwnsWindow() {
    std::uint64_t const now = GetTickCount64();
    return gPictureMirror && gPicture.srv != nullptr && now >= gPictureMs && now - gPictureMs <= PictureFreshMs() && gPipeline.ready;
}

int PresentDecision() {
    if (!OwnsWindow() || !(gPicturePresentHz > 0.0f)) {
        gPace = {};
        gComposedThisFrame = false;
        return -1;
    }
    auto const nowUs = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    // When XR OnEndFrame is actively running, consume its single-bucket decision directly so every composed
    // picture is shown on that exact Present with zero phase-beat judder; fall back to PresentDue if XR stalled.
    bool due = false;
    if (gLastEndFrameUs != 0 && nowUs >= gLastEndFrameUs && (nowUs - gLastEndFrameUs) < 250000ULL) {
        due = std::exchange(gComposedThisFrame, false);
    } else {
        due = sp::PresentDue(gPace, nowUs, gPicturePresentHz);
    }
    if (due) {
        ++gPresentsShown;
        ++gShownSinceStats;
    } else {
        ++gPresentsSkipped;
        ++gSkippedSinceStats;
    }
    if (!gLoggedPace) {
        gLoggedPace = true;
        log::Info("spectator: the window is presented at about {:.0f} Hz while it shows the picture, in place of the renderer's mirror "
                  "throttle ([Spectator] presentHz; 0 keeps the renderer's)", gPicturePresentHz);
    }
    return due ? 1 : 0;
}

void NoteEndFrame(XrFrameEndInfo const& info) {
    for (std::uint32_t i = 0; i < info.layerCount && info.layers != nullptr; ++i) {
        XrCompositionLayerBaseHeader const* const base = info.layers[i];
        if (base == nullptr || base->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
            continue;
        }
        auto const* const p = reinterpret_cast<XrCompositionLayerProjection const*>(base);
        if (p->viewCount >= 2 && p->views != nullptr) {
            sp::NoteEyeFovs(p->views[0].fov, p->views[1].fov);
            return;
        }
    }
}

void MirrorPresent(IDXGISwapChain* swapChain) {
    if (gWindowDevice == nullptr && swapChain != nullptr) {
        ComPtr<ID3D11Device> d;
        if (SUCCEEDED(swapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(d.GetAddressOf())))) {
            gWindowDevice = d.Get();
        }
    }
    std::uint64_t const nowMs = GetTickCount64();
    if (!gPictureMirror || gPicture.srv == nullptr || swapChain == nullptr || nowMs < gPictureMs ||
        nowMs - gPictureMs > PictureFreshMs() || !gPipeline.ready) {
        return;
    }
    auto const begin = std::chrono::steady_clock::now();
    ComPtr<ID3D11Texture2D> backbuffer;
    if (FAILED(swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backbuffer.GetAddressOf()))) || backbuffer == nullptr) {
        return;
    }
    ComPtr<ID3D11Device> device;
    backbuffer->GetDevice(device.GetAddressOf());
    D3D11_TEXTURE2D_DESC desc{};
    backbuffer->GetDesc(&desc);
    if (gBackbuffer.identity != backbuffer.Get() || gBackbuffer.width != desc.Width || gBackbuffer.height != desc.Height ||
        gBackbuffer.format != desc.Format) {
        gBackbuffer = Backbuffer{};
        gBackbuffer.identity = backbuffer.Get();
        gBackbuffer.width = desc.Width;
        gBackbuffer.height = desc.Height;
        gBackbuffer.format = desc.Format;
        switch (desc.Format) {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: gBackbuffer.rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM; gBackbuffer.encode = true; break;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: gBackbuffer.rtvFormat = DXGI_FORMAT_B8G8R8A8_UNORM; gBackbuffer.encode = true; break;
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_R10G10B10A2_UNORM: gBackbuffer.rtvFormat = desc.Format; gBackbuffer.encode = true; break;
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: gBackbuffer.rtvFormat = desc.Format; break;
        case DXGI_FORMAT_R16G16B16A16_FLOAT: gBackbuffer.rtvFormat = desc.Format; gBackbuffer.isFloat = true; break;
        default: gBackbuffer.failed = true; break;
        }
        log::Info("spectator: the desktop window's backbuffer is {}x{} format {}: {}", desc.Width, desc.Height, static_cast<int>(desc.Format),
            gBackbuffer.failed ? "not drawn into (Halcyon's mirror stays)"
                               : gBackbuffer.isFloat ? "linear (scRGB)" : gBackbuffer.encode ? "sRGB-encoded by the shader" : "sRGB view");
    }
    if (gBackbuffer.failed) {
        return;
    }
    // Transient RTV: never keep a reference to swapchain buffer 0 across Present so ResizeBuffers / Alt+Enter succeeds.
    D3D11_RENDER_TARGET_VIEW_DESC rd{};
    rd.Format = gBackbuffer.rtvFormat;
    rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    ComPtr<ID3D11RenderTargetView> bbRtv;
    if (FAILED(device->CreateRenderTargetView(backbuffer.Get(), &rd, bbRtv.GetAddressOf())) || bbRtv == nullptr) {
        return;
    }
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());
    {
        StateGuard const guard(context.Get());
        float const black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        context->ClearRenderTargetView(bbRtv.Get(), black);
        // Letterboxed: the picture's aspect, as large as the backbuffer allows, centred.
        float const bw = static_cast<float>(gBackbuffer.width), bh = static_cast<float>(gBackbuffer.height);
        float const aspect = static_cast<float>(gPicture.width) / static_cast<float>(gPicture.height);
        float w = bw, h = bw / aspect;
        if (h > bh) {
            h = bh;
            w = bh * aspect;
        }
        D3D11_VIEWPORT const viewport{std::floor(0.5f * (bw - w)), std::floor(0.5f * (bh - h)), std::floor(w), std::floor(h), 0.0f, 1.0f};
        ID3D11RenderTargetView* const rtv = bbRtv.Get();
        context->OMSetRenderTargets(1, &rtv, nullptr);
        context->RSSetViewports(1, &viewport);
        D3D11_RECT const scissor{0, 0, static_cast<LONG>(gBackbuffer.width), static_cast<LONG>(gBackbuffer.height)};
        context->RSSetScissorRects(1, &scissor);
        Params params{};
        params.mode[0] = gBackbuffer.encode ? 1.0f : 0.0f;
        params.mode[1] = gBackbuffer.isFloat ? 1.0f / gWhiteScale : 1.0f;
        SetParams(context.Get(), params);
        Bind(context.Get(), gPipeline.vsFull.Get(), gPipeline.psPresent.Get(), gPipeline.opaque.Get());
        ID3D11ShaderResourceView* const srv = gPicture.srv.Get();
        context->PSSetShaderResources(0, 1, &srv);
        context->Draw(3, 0);
    }
    ++gFramesMirrored;
    ++gMirroredSinceStats;
    gMirrorMs += Ms(begin);
    if (!gLoggedMirror) {
        gLoggedMirror = true;
        log::Info("spectator: the desktop window shows the spectator's picture (letterboxed into {}x{})", gBackbuffer.width, gBackbuffer.height);
    }
}

std::string StatusJson() {
    namespace json = vr::test_request;
    return std::format("{{\"state\": {}, \"mode\": {}, \"wanted\": {}, \"picture\": [{}, {}], \"hFovDeg\": {}, \"vFovDeg\": {}, "
                       "\"verticalCurve\": {}, \"viewFraming\": {}, \"stabilize\": {}, \"capture\": {{\"size\": [{}, {}], \"format\": {}, "
                       "\"decodeGamma\": {}, \"float\": {}, \"tries\": {}}}, \"whiteScale\": {}, \"framesComposed\": {}, \"framesMirrored\": {}, "
                       "\"framesFromArm\": {}, \"layersDrawn\": {}, \"lastLayers\": {}, \"backbuffer\": {{\"size\": [{}, {}], \"format\": {}}}}}",
        json::JsonString(gLastReason), json::JsonString(gPictureMode), Wanted() ? "true" : "false", gPicture.width, gPicture.height,
        json::JsonNumber(gPictureFovDeg), json::JsonNumber(gPictureVFovDeg), json::JsonNumber(gPictureVerticalCurve),
        json::JsonString(ViewFramingName(gLastViewFraming)), json::JsonString(StabilizeName(gLastStabilize)),
        gCapture.desc.Width, gCapture.desc.Height,
        static_cast<int>(gCapture.desc.Format), json::JsonNumber(gCapture.decode), gCapture.floatTexture ? "true" : "false", gCapture.tries,
        json::JsonNumber(gWhiteScale), gFramesComposed, gFramesMirrored, gFramesFromArm, gLayersDrawn, json::JsonString(gLastLayers),
        gBackbuffer.width, gBackbuffer.height, static_cast<int>(gBackbuffer.format));
}

} // namespace mevr::host::spectator
