// SPDX-License-Identifier: MIT
// The power VFX's renderer (plugin/VfxDraw.hpp).
#include "plugin/VfxDraw.hpp"

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace mevr::host::vfx_draw {
namespace {

using Microsoft::WRL::ComPtr;

constexpr char kShader[] = R"(
cbuffer Frame : register(b0) {
    row_major float4x4 view;
    row_major float4x4 proj;
    float4 eyePos;        // xyz: the eye in the room
    float4 params;        // x time (s), y has depth, z has scene colour, w the sprites' soft depth (m)
    float4 viewport;      // xy origin, zw size (pixels)
    float4 shellRight;
    float4 shellUp;
    float4 shellForward;
    float4 shellTip;      // xyz the tip, w opacity
    float4 shellInfo;     // x warp
    float4 colBiotic;
    float4 colCore;
    float4 colShard;
    float4 ring;          // xyz the centre, w the radius
    float4 ringInfo;      // x opacity
};

struct SpriteGpu {
    float3 pos;
    float size;
    float3 vel;
    float stretch;
    float4 colour;
    uint kind;            // 0 spark, 1 departing shard, 2 re-forming shard
    float3 pad;
};
StructuredBuffer<SpriteGpu> sprites : register(t0);
Texture2D<float4> sceneColour : register(t1);
Texture2D<float> sceneDepth : register(t2);

static const float TAU = 6.2831853;

int2 Pixel(float2 svpos) { return int2(svpos - viewport.xy); }

float SceneDepthAt(float2 svpos) {
    if (params.y < 0.5) return 1e9;
    float d = sceneDepth.Load(int3(Pixel(svpos), 0));
    return d > 0.0 ? d : 1e9;
}

// 1 in front of what the eye sees there, fading to 0 within `soft` metres of it, 0 behind it.
float DepthFade(float2 svpos, float depth, float soft) {
    return saturate((SceneDepthAt(svpos) - depth) / soft);
}

// ---- Sprites: sparks are round glows, shards are kites flying head first --------------------------------------------------
struct SpriteOut {
    float4 pos : SV_Position;
    float2 local : TEXCOORD0;
    float4 colour : COLOR0;
    nointerpolation uint kind : KIND;
    float depth : TEXCOORD1;
};
static const float2 kCorners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };

SpriteOut SpriteVS(uint id : SV_VertexID) {
    SpriteOut o;
    SpriteGpu s = sprites[id / 6];
    float2 c = kCorners[id % 6];
    float3 vp = mul(view, float4(s.pos, 1.0)).xyz;
    float3 vv = mul((float3x3)view, s.vel);
    float2 axis = float2(1.0, 0.0);
    float len = s.size;
    float speed = length(vv);
    if (s.kind != 0 && speed > 1e-4 && vp.z < -1e-3) {
        // The streak lies along its motion as the eye sees it: a shard flying straight away runs toward the view's centre.
        float dt = 0.02;
        float3 vq = vp + vv * dt;
        float2 n0 = vp.xy / -vp.z;
        float2 n1 = vq.xy / -min(vq.z, -1e-3);
        float2 screen = (n1 - n0) * -vp.z;  // in the view plane at the sprite's depth (metres)
        float moved = length(screen);
        if (moved > 1e-6) {
            axis = screen / moved;
            // Seen end-on it is short: its length foreshortened by how much of the flight crosses the view.
            len = s.size * (1.0 + (s.stretch - 1.0) * saturate(moved / (speed * dt)));
        }
    }
    float2 perp = float2(-axis.y, axis.x);
    vp.xy += axis * c.x * len * 0.5 + perp * c.y * s.size * 0.5;
    o.pos = mul(proj, float4(vp, 1.0));
    o.local = c;
    o.colour = s.colour;
    o.kind = s.kind;
    o.depth = -vp.z;
    return o;
}

float4 SpritePS(SpriteOut i) : SV_Target {
    float fade = DepthFade(i.pos.xy, i.depth, params.w);
    if (fade <= 0.0) discard;
    // Nothing bright right at the eyes: sprites fade out within 0.7 m of them.
    float a = i.colour.a * fade * smoothstep(0.25, 0.70, i.depth);
    float2 c = i.local;
    if (i.kind == 0) {
        float r2 = dot(c, c);
        float glow = exp(-r2 * 4.0) * saturate(1.0 - r2);
        float core = exp(-r2 * 30.0);
        return float4((i.colour.rgb * glow + colCore.rgb * core) * a * 1.6, 0.0);
    }
    // The kite: tail at -x, head at +x (where it flies).
    float t = c.x * 0.5 + 0.5;
    float w = t < 0.78 ? t / 0.78 : (1.0 - t) / 0.22;
    float m = saturate((w - abs(c.y)) * 2.5);  // soft edges: energy, not glass
    if (m <= 0.0) discard;
    float head = pow(saturate(t), 6.0);
    // Mass Effect's biotic glow along the body, brightening toward a small white-hot head.
    float3 emit = i.colour.rgb * (0.15 + 0.55 * t) + colCore.rgb * head * 1.3;
    // A departing shard's dark body covers what is behind it a little (readable against a lit room); the re-forming ones only glow.
    float cover = i.kind == 1 ? 0.30 * (1.0 - head) : 0.0;
    return float4((emit + colShard.rgb * cover) * m * a, cover * m * a);
}

// ---- The arrowhead: fresnel shells, banded rims, energy lines; and the bend of the image behind it ----------------------------
struct ShellIn {
    float3 pos : POSITION;
    float2 uv : TEXCOORD0;
};
struct ShellOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float3 world : TEXCOORD1;
    float depth : TEXCOORD2;
};

ShellOut ShellVS(ShellIn v) {
    ShellOut o;
    float3 w = shellTip.xyz + shellForward.xyz * v.pos.x + shellUp.xyz * v.pos.y + shellRight.xyz * v.pos.z;
    float3 vp = mul(view, float4(w, 1.0)).xyz;
    o.pos = mul(proj, float4(vp, 1.0));
    o.uv = v.uv;
    o.world = w;
    o.depth = -vp.z;
    return o;
}

float3 ShellNormal(float3 world) { return normalize(cross(ddx(world), ddy(world))); }

float4 ShellPS(ShellOut i) : SV_Target {
    float fade = DepthFade(i.pos.xy, i.depth, 0.15);
    if (fade <= 0.0) discard;
    float k = floor(i.uv.x);
    float s = frac(i.uv.x);
    float3 n = ShellNormal(i.world);
    float fres = pow(1.0 - abs(dot(n, normalize(eyePos.xyz - i.world))), 2.0);
    float rim = smoothstep(0.80, 1.0, s);
    float lines = 0.5 + 0.5 * sin(i.uv.y * TAU * 10.0 + s * 18.0 - params.x * 14.0);
    float glow = (0.45 * fres + 0.7 * rim + 0.25 * lines * fres) * (1.0 - 0.2 * k) * smoothstep(0.0, 0.12, s);
    float3 col = lerp(colBiotic.rgb, colCore.rgb, pow(1.0 - s, 4.0) * 0.6 + rim * 0.3);
    return float4(col * glow * shellTip.w * fade, 0.0);
}

// The bend: the eye's own image, moved sideways where the shells lean across the line of sight (Resonance's warp, done the way
// its notes found to work: the scene colour sampled at an offset, no colour split).
float4 WarpPS(ShellOut i) : SV_Target {
    if (params.z < 0.5) discard;
    float fade = DepthFade(i.pos.xy, i.depth, 0.15);
    float3 n = ShellNormal(i.world);
    float3 nv = mul((float3x3)view, n);
    float facing = abs(dot(n, normalize(eyePos.xyz - i.world)));
    float bend = shellInfo.x * fade * (0.35 + 0.65 * (1.0 - facing));
    if (bend <= 0.0) discard;
    float2 offset = nv.xy * float2(1.0, -1.0) * bend * 0.02 * viewport.w;
    int2 p = clamp(Pixel(i.pos.xy + offset), int2(0, 0), int2(viewport.zw) - 1);
    return float4(sceneColour.Load(int3(p, 0)).rgb, saturate(bend * 1.2));
}

// ---- The landing ring on the floor ---------------------------------------------------------------------------------------------
struct RingOut {
    float4 pos : SV_Position;
    float2 local : TEXCOORD0;
    float depth : TEXCOORD1;
};

RingOut RingVS(uint id : SV_VertexID) {
    RingOut o;
    float2 c = kCorners[id % 6] * 1.25;
    float3 w = ring.xyz + float3(c.x, 0.0, c.y) * ring.w;
    float3 vp = mul(view, float4(w, 1.0)).xyz;
    o.pos = mul(proj, float4(vp, 1.0));
    o.local = c;
    o.depth = -vp.z;
    return o;
}

float4 RingPS(RingOut i) : SV_Target {
    float d = length(i.local);
    float band = smoothstep(0.82, 0.96, d) * (1.0 - smoothstep(0.98, 1.04, d));
    float inner = 0.12 * saturate(1.0 - d);
    float ang = atan2(i.local.y, i.local.x);
    float ticks = step(0.55, frac(ang / TAU * 16.0 + params.x * 0.5)) * smoothstep(0.60, 0.70, d) * (1.0 - smoothstep(0.74, 0.80, d));
    float o = ringInfo.x * DepthFade(i.pos.xy, i.depth, 0.04);
    float3 rgb = colBiotic.rgb * (band + inner + ticks * 0.6) + colCore.rgb * band * 0.5;
    return float4(rgb * o, 0.0);
}
)";

struct Constants {
    float view[16];
    float proj[16];
    float eyePos[4];
    float params[4];
    float viewport[4];
    float shellRight[4];
    float shellUp[4];
    float shellForward[4];
    float shellTip[4];
    float shellInfo[4];
    float colBiotic[4];
    float colCore[4];
    float colShard[4];
    float ring[4];
    float ringInfo[4];
};
static_assert(sizeof(Constants) % 16 == 0);

struct SpriteGpu {
    float pos[3];
    float size;
    float vel[3];
    float stretch;
    float colour[4];
    std::uint32_t kind;
    float pad[3];
};
static_assert(sizeof(SpriteGpu) == 64);

bool Compile(char const* entry, char const* target, ComPtr<ID3DBlob>& out, std::string* error) {
    ComPtr<ID3DBlob> errors;
    HRESULT const hr = D3DCompile(kShader, sizeof(kShader) - 1, "VfxDraw", nullptr, nullptr, entry, target,
        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(hr)) {
        if (error != nullptr) {
            *error = std::string("vfx draw: ") + entry + ": " +
                     (errors ? std::string(static_cast<char const*>(errors->GetBufferPointer()), errors->GetBufferSize()) : "compile failed");
        }
        return false;
    }
    return true;
}

void Set4(float* dst, float x, float y, float z, float w) {
    dst[0] = x;
    dst[1] = y;
    dst[2] = z;
    dst[3] = w;
}

// The room-to-eye matrix (row-major, for column vectors) of an OpenXR pose, and the eye's D3D projection (depth 0 near, 1 far).
void ViewMatrix(XrPosef const& pose, float* m) {
    XrQuaternionf const q = pose.orientation;
    float const xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float const xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z, wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    // R (the pose's rotation, columns = the eye's axes in the room); the view is R^T (p - t).
    float const r[3][3] = {{1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy)},
                           {2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx)},
                           {2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy)}};
    XrVector3f const t = pose.position;
    for (int row = 0; row < 3; ++row) {
        m[row * 4 + 0] = r[0][row];
        m[row * 4 + 1] = r[1][row];
        m[row * 4 + 2] = r[2][row];
        m[row * 4 + 3] = -(r[0][row] * t.x + r[1][row] * t.y + r[2][row] * t.z);
    }
    Set4(m + 12, 0.0f, 0.0f, 0.0f, 1.0f);
}

void ProjMatrix(XrFovf const& fov, float nearM, float farM, float* m) {
    float const l = std::tan(fov.angleLeft), r = std::tan(fov.angleRight), u = std::tan(fov.angleUp), d = std::tan(fov.angleDown);
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f / (r - l);
    m[2] = (r + l) / (r - l);
    m[5] = 2.0f / (u - d);
    m[6] = (u + d) / (u - d);
    m[10] = farM / (nearM - farM);
    m[11] = farM * nearM / (nearM - farM);
    m[14] = -1.0f;
}

XrVector3f Cross(XrVector3f a, XrVector3f b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

}  // namespace

bool Renderer::Init(ID3D11Device* device, std::string* error) {
    ready_ = false;
    device_ = device;
    ComPtr<ID3DBlob> spriteVs, spritePs, shellVs, shellPs, warpPs, ringVs, ringPs;
    if (!Compile("SpriteVS", "vs_5_0", spriteVs, error) || !Compile("SpritePS", "ps_5_0", spritePs, error) ||
        !Compile("ShellVS", "vs_5_0", shellVs, error) || !Compile("ShellPS", "ps_5_0", shellPs, error) ||
        !Compile("WarpPS", "ps_5_0", warpPs, error) || !Compile("RingVS", "vs_5_0", ringVs, error) ||
        !Compile("RingPS", "ps_5_0", ringPs, error)) {
        return false;
    }
    auto failed = [&](HRESULT hr, char const* what) {
        if (FAILED(hr) && error != nullptr) {
            *error = std::string("vfx draw: ") + what + " failed";
        }
        return FAILED(hr);
    };
    if (failed(device->CreateVertexShader(spriteVs->GetBufferPointer(), spriteVs->GetBufferSize(), nullptr, spriteVs_.GetAddressOf()), "sprite VS") ||
        failed(device->CreatePixelShader(spritePs->GetBufferPointer(), spritePs->GetBufferSize(), nullptr, spritePs_.GetAddressOf()), "sprite PS") ||
        failed(device->CreateVertexShader(shellVs->GetBufferPointer(), shellVs->GetBufferSize(), nullptr, shellVs_.GetAddressOf()), "shell VS") ||
        failed(device->CreatePixelShader(shellPs->GetBufferPointer(), shellPs->GetBufferSize(), nullptr, shellPs_.GetAddressOf()), "shell PS") ||
        failed(device->CreatePixelShader(warpPs->GetBufferPointer(), warpPs->GetBufferSize(), nullptr, warpPs_.GetAddressOf()), "warp PS") ||
        failed(device->CreateVertexShader(ringVs->GetBufferPointer(), ringVs->GetBufferSize(), nullptr, ringVs_.GetAddressOf()), "ring VS") ||
        failed(device->CreatePixelShader(ringPs->GetBufferPointer(), ringPs->GetBufferSize(), nullptr, ringPs_.GetAddressOf()), "ring PS")) {
        return false;
    }
    D3D11_INPUT_ELEMENT_DESC const layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    static_assert(sizeof(vr::vfx::MeshVertex) == 20);
    if (failed(device->CreateInputLayout(layout, 2, shellVs->GetBufferPointer(), shellVs->GetBufferSize(), shellLayout_.GetAddressOf()), "input layout")) {
        return false;
    }
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(Constants);
    cb.Usage = D3D11_USAGE_DYNAMIC;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (failed(device->CreateBuffer(&cb, nullptr, constants_.GetAddressOf()), "constants")) {
        return false;
    }
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    D3D11_BLEND_DESC pm{};
    pm.RenderTarget[0].BlendEnable = TRUE;
    pm.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    pm.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    pm.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    pm.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    pm.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    pm.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    pm.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_BLEND_DESC al = pm;
    al.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    D3D11_DEPTH_STENCIL_DESC dd{};
    dd.DepthEnable = FALSE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
    if (failed(device->CreateRasterizerState(&rd, raster_.GetAddressOf()), "rasterizer") ||
        failed(device->CreateBlendState(&pm, premultiplied_.GetAddressOf()), "blend") ||
        failed(device->CreateBlendState(&al, alpha_.GetAddressOf()), "alpha blend") ||
        failed(device->CreateDepthStencilState(&dd, noDepth_.GetAddressOf()), "depth state")) {
        return false;
    }
    ready_ = true;
    return true;
}

bool Renderer::EnsureSprites(ID3D11Device* device, std::size_t count) {
    if (count <= spriteCapacity_ && sprites_) {
        return true;
    }
    std::size_t const capacity = std::max<std::size_t>(1024, count + count / 2);
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = static_cast<UINT>(capacity * sizeof(SpriteGpu));
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    bd.StructureByteStride = sizeof(SpriteGpu);
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> view;
    if (FAILED(device->CreateBuffer(&bd, nullptr, buffer.GetAddressOf()))) {
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = DXGI_FORMAT_UNKNOWN;
    sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    sd.Buffer.NumElements = static_cast<UINT>(capacity);
    if (FAILED(device->CreateShaderResourceView(buffer.Get(), &sd, view.GetAddressOf()))) {
        return false;
    }
    sprites_ = buffer;
    spritesView_ = view;
    spriteCapacity_ = capacity;
    return true;
}

void Renderer::Draw(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, int x, int y, int width, int height, Eye const& eye,
    Inputs const& inputs, vr::vfx::Frame const& frame, vr::vfx::Settings const& settings) {
    if (!ready_ || context == nullptr || target == nullptr || width <= 0 || height <= 0) {
        return;
    }
    // The arrowhead's mesh, made again when its size changes.
    if (!shellVertices_ || shellRadius_ != settings.shellRadius || shellLength_ != settings.shellLength) {
        vr::vfx::Mesh const mesh = vr::vfx::ShellMesh(vr::vfx::kShells, settings.shellLength, settings.shellRadius, 0.42f, 1.0f);
        D3D11_BUFFER_DESC vb{};
        vb.ByteWidth = static_cast<UINT>(mesh.vertices.size() * sizeof(vr::vfx::MeshVertex));
        vb.Usage = D3D11_USAGE_IMMUTABLE;
        vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vd{mesh.vertices.data(), 0, 0};
        D3D11_BUFFER_DESC ib{};
        ib.ByteWidth = static_cast<UINT>(mesh.indices.size() * sizeof(std::uint32_t));
        ib.Usage = D3D11_USAGE_IMMUTABLE;
        ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA id{mesh.indices.data(), 0, 0};
        shellVertices_.Reset();
        shellIndices_.Reset();
        if (FAILED(device_->CreateBuffer(&vb, &vd, shellVertices_.GetAddressOf())) ||
            FAILED(device_->CreateBuffer(&ib, &id, shellIndices_.GetAddressOf()))) {
            shellVertices_.Reset();
            return;
        }
        shellIndexCount_ = static_cast<UINT>(mesh.indices.size());
        shellRadius_ = settings.shellRadius;
        shellLength_ = settings.shellLength;
    }

    Constants c{};
    ViewMatrix(eye.pose, c.view);
    ProjMatrix(eye.fov, eye.nearM, eye.farM, c.proj);
    Set4(c.eyePos, eye.pose.position.x, eye.pose.position.y, eye.pose.position.z, 1.0f);
    Set4(c.params, inputs.timeS, inputs.sceneDepth != nullptr ? 1.0f : 0.0f, inputs.sceneColour != nullptr ? 1.0f : 0.0f, 0.06f);
    Set4(c.viewport, static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height));
    vr::vfx::Shell const& shell = frame.shell;
    XrVector3f const right = Cross(shell.forward, shell.up);
    Set4(c.shellRight, right.x, right.y, right.z, 0.0f);
    Set4(c.shellUp, shell.up.x, shell.up.y, shell.up.z, 0.0f);
    Set4(c.shellForward, shell.forward.x, shell.forward.y, shell.forward.z, 0.0f);
    Set4(c.shellTip, shell.tip.x, shell.tip.y, shell.tip.z, shell.opacity);
    Set4(c.shellInfo, shell.warp, 0.0f, 0.0f, 0.0f);
    Set4(c.colBiotic, settings.biotic.r, settings.biotic.g, settings.biotic.b, 1.0f);
    Set4(c.colCore, settings.core.r, settings.core.g, settings.core.b, 1.0f);
    Set4(c.colShard, settings.shard.r, settings.shard.g, settings.shard.b, 1.0f);
    Set4(c.ring, frame.ring.centre.x, frame.ring.centre.y, frame.ring.centre.z, frame.ring.radius);
    Set4(c.ringInfo, frame.ring.opacity, 0.0f, 0.0f, 0.0f);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(constants_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return;
    }
    std::memcpy(mapped.pData, &c, sizeof(c));
    context->Unmap(constants_.Get(), 0);

    std::size_t const spriteCount = frame.sprites.size();
    if (spriteCount > 0 && EnsureSprites(device_.Get(), spriteCount) &&
        SUCCEEDED(context->Map(sprites_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        auto* gpu = static_cast<SpriteGpu*>(mapped.pData);
        for (std::size_t i = 0; i < spriteCount; ++i) {
            vr::vfx::Sprite const& s = frame.sprites[i];
            SpriteGpu& g = gpu[i];
            g = {};
            g.pos[0] = s.pos.x;
            g.pos[1] = s.pos.y;
            g.pos[2] = s.pos.z;
            g.size = s.size;
            g.vel[0] = s.velocity.x;
            g.vel[1] = s.velocity.y;
            g.vel[2] = s.velocity.z;
            g.stretch = s.stretch;
            g.colour[0] = s.colour.r;
            g.colour[1] = s.colour.g;
            g.colour[2] = s.colour.b;
            g.colour[3] = s.colour.a;
            g.kind = static_cast<std::uint32_t>(s.kind);
        }
        context->Unmap(sprites_.Get(), 0);
    }

    D3D11_VIEWPORT vp{static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
    context->RSSetViewports(1, &vp);
    context->RSSetState(raster_.Get());
    context->OMSetRenderTargets(1, &target, nullptr);
    context->OMSetDepthStencilState(noDepth_.Get(), 0);
    float const blendFactor[4] = {0, 0, 0, 0};
    ID3D11Buffer* cbs[] = {constants_.Get()};
    context->VSSetConstantBuffers(0, 1, cbs);
    context->PSSetConstantBuffers(0, 1, cbs);
    ID3D11ShaderResourceView* srvs[] = {spritesView_.Get(), inputs.sceneColour, inputs.sceneDepth};
    context->VSSetShaderResources(0, 3, srvs);
    context->PSSetShaderResources(0, 3, srvs);
    context->GSSetShader(nullptr, nullptr, 0);
    context->HSSetShader(nullptr, nullptr, 0);
    context->DSSetShader(nullptr, nullptr, 0);

    // The arrowhead: its bend of the image first, then its own light.
    if (shell.visible && shell.opacity > 0.0f && shellVertices_) {
        UINT const stride = sizeof(vr::vfx::MeshVertex), offset = 0;
        ID3D11Buffer* vbs[] = {shellVertices_.Get()};
        context->IASetVertexBuffers(0, 1, vbs, &stride, &offset);
        context->IASetIndexBuffer(shellIndices_.Get(), DXGI_FORMAT_R32_UINT, 0);
        context->IASetInputLayout(shellLayout_.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(shellVs_.Get(), nullptr, 0);
        if (inputs.sceneColour != nullptr && shell.warp > 0.0f) {
            context->OMSetBlendState(alpha_.Get(), blendFactor, 0xFFFFFFFF);
            context->PSSetShader(warpPs_.Get(), nullptr, 0);
            context->DrawIndexed(shellIndexCount_, 0, 0);
        }
        context->OMSetBlendState(premultiplied_.Get(), blendFactor, 0xFFFFFFFF);
        context->PSSetShader(shellPs_.Get(), nullptr, 0);
        context->DrawIndexed(shellIndexCount_, 0, 0);
    }

    context->IASetInputLayout(nullptr);
    context->IASetVertexBuffers(0, 0, nullptr, nullptr, nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->OMSetBlendState(premultiplied_.Get(), blendFactor, 0xFFFFFFFF);

    if (frame.ring.visible && frame.ring.opacity > 0.0f) {
        context->VSSetShader(ringVs_.Get(), nullptr, 0);
        context->PSSetShader(ringPs_.Get(), nullptr, 0);
        context->Draw(6, 0);
    }
    if (spriteCount > 0 && spritesView_) {
        context->VSSetShader(spriteVs_.Get(), nullptr, 0);
        context->PSSetShader(spritePs_.Get(), nullptr, 0);
        context->Draw(static_cast<UINT>(spriteCount * 6), 0);
    }

    ID3D11ShaderResourceView* none[3] = {nullptr, nullptr, nullptr};
    context->VSSetShaderResources(0, 3, none);
    context->PSSetShaderResources(0, 3, none);
}

}  // namespace mevr::host::vfx_draw
