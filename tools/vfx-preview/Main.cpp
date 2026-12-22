// SPDX-License-Identifier: MIT
// The power VFX, offline (plugin/VfxDraw over core/vr/VfxDash; research/86 section 9): the Biotic Charge dash in a grey test room
// (a floor with a metre grid, a back wall, a pillar beside the path to show occlusion, a box at B for the target), drawn by the
// host's own renderer against the room's depth, as PNG strips across the dash's clock: first person (the player at A until
// the teleport, at B after it) and from the side.
//
//     mevr-vfx-preview <out folder> [--distance <m>] [--distort <uv>] [--bloom <k>]
//     mevr-vfx-preview <out folder> --bolt throw|pull|warp [--distance <m>]   the bolt kit (core/vr/VfxBolt, research/86 section 10):
//         the cast from the raised left palm to the target box, first person and from the side, as strips and a few large frames
#include "core/PngFile.hpp"
#include "core/vr/ArmShell.hpp"
#include "core/vr/VfxBolt.hpp"
#include "core/vr/VfxDash.hpp"
#include "plugin/PowerIcons.hpp"
#include "plugin/VfxDraw.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <objbase.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;
namespace vfx = mevr::vr::vfx;
namespace vd = mevr::host::vfx_draw;

// The emblems' icons painted before the one frame is drawn: the host paints them on a worker (power_icons::Ready), each
// badge's slot clear until then.
void PaintIcons(vfx::Frame const& frame) {
    for (int k = 0; k < frame.emblemCount && k < vfx::kMaxEmblems; ++k) {
        mevr::host::power_icons::Want(frame.emblems[static_cast<std::size_t>(k)].icon);
    }
    mevr::host::power_icons::WaitPainted();
}

constexpr float kDeg = 3.14159265358979f / 180.0f;

XrQuaternionf YawPitch(float yawDeg, float pitchDeg) {
    float const hy = yawDeg * kDeg * 0.5f, hp = pitchDeg * kDeg * 0.5f;
    XrQuaternionf const y{0.0f, std::sin(hy), 0.0f, std::cos(hy)};
    XrQuaternionf const p{std::sin(hp), 0.0f, 0.0f, std::cos(hp)};
    return {y.w * p.x + y.x * p.w + y.y * p.z - y.z * p.y, y.w * p.y - y.x * p.z + y.y * p.w + y.z * p.x,
            y.w * p.z + y.x * p.y - y.y * p.x + y.z * p.w, y.w * p.w - y.x * p.x - y.y * p.y - y.z * p.z};
}

// ---- The test room: lit boxes, the colour and the linear depth the effect is tested against ---------------------------------
constexpr char kRoomShader[] = R"(
cbuffer Frame : register(b0) {
    row_major float4x4 view;
    row_major float4x4 proj;
};
struct VIn { float3 pos : POSITION; float3 normal : NORMAL; float3 colour : COLOR0; };
struct VOut { float4 pos : SV_Position; float3 world : TEXCOORD0; float3 normal : NORMAL; float3 colour : COLOR0; float depth : TEXCOORD1; };
VOut VS(VIn v) {
    VOut o;
    float3 vp = mul(view, float4(v.pos, 1.0)).xyz;
    o.pos = mul(proj, float4(vp, 1.0));
    o.world = v.pos;
    o.normal = v.normal;
    o.colour = v.colour;
    o.depth = -vp.z;
    return o;
}
struct POut { float4 colour : SV_Target0; float depth : SV_Target1; };
POut PS(VOut i) {
    POut o;
    float3 l = normalize(float3(0.4, 1.0, 0.3));
    float lit = 0.25 + 0.75 * saturate(dot(normalize(i.normal), l));
    float3 c = i.colour * lit;
    if (i.normal.y > 0.9) {
        float2 g = abs(frac(i.world.xz) - 0.5);
        float gridLine = 1.0 - smoothstep(0.47, 0.49, max(g.x, g.y));
        c += gridLine * 0.03;
    }
    o.colour = float4(c, 1.0);
    o.depth = i.depth;
    return o;
}
)";

struct RoomVertex {
    float pos[3];
    float normal[3];
    float colour[3];
};

void Box(std::vector<RoomVertex>& out, XrVector3f lo, XrVector3f hi, XrVector3f colour) {
    struct Face { XrVector3f n; XrVector3f c[4]; };
    Face const faces[] = {
        {{0, 1, 0}, {{lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}}},
        {{0, -1, 0}, {{lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, lo.y, lo.z}}},
        {{1, 0, 0}, {{hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z}}},
        {{-1, 0, 0}, {{lo.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {lo.x, hi.y, hi.z}, {lo.x, lo.y, hi.z}}},
        {{0, 0, 1}, {{lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, lo.y, hi.z}}},
        {{0, 0, -1}, {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z}}},
    };
    for (Face const& f : faces) {
        int const order[6] = {0, 1, 2, 0, 2, 3};
        for (int k : order) {
            out.push_back({{f.c[k].x, f.c[k].y, f.c[k].z}, {f.n.x, f.n.y, f.n.z}, {colour.x, colour.y, colour.z}});
        }
    }
}

struct Room {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vertices;
    ComPtr<ID3D11Buffer> constants;
    UINT count = 0;
};

bool MakeRoom(ID3D11Device* device, float distance, Room& room) {
    ComPtr<ID3DBlob> vs, ps, errors;
    if (FAILED(D3DCompile(kRoomShader, sizeof(kRoomShader) - 1, "room", nullptr, nullptr, "VS", "vs_5_0", 0, 0, vs.GetAddressOf(), errors.GetAddressOf())) ||
        FAILED(D3DCompile(kRoomShader, sizeof(kRoomShader) - 1, "room", nullptr, nullptr, "PS", "ps_5_0", 0, 0, ps.GetAddressOf(), errors.GetAddressOf()))) {
        std::fprintf(stderr, "room shader: %s\n", errors ? static_cast<char const*>(errors->GetBufferPointer()) : "?");
        return false;
    }
    device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, room.vs.GetAddressOf());
    device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, room.ps.GetAddressOf());
    D3D11_INPUT_ELEMENT_DESC const layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(layout, 3, vs->GetBufferPointer(), vs->GetBufferSize(), room.layout.GetAddressOf());
    std::vector<RoomVertex> v;
    XrVector3f const floor{0.060f, 0.064f, 0.072f}, wall{0.075f, 0.078f, 0.090f}, pillar{0.12f, 0.12f, 0.13f}, crate{0.13f, 0.11f, 0.08f},
        target{0.20f, 0.07f, 0.06f};
    Box(v, {-4.0f, -0.1f, -distance - 8.0f}, {4.0f, 0.0f, 4.0f}, floor);                        // the floor
    Box(v, {-4.0f, 0.0f, -distance - 8.0f}, {4.0f, 6.0f, -distance - 7.8f}, wall);              // the back wall
    Box(v, {-4.2f, 0.0f, -distance - 8.0f}, {-4.0f, 6.0f, 4.0f}, wall);                         // a corridor's side walls
    Box(v, {4.0f, 0.0f, -distance - 8.0f}, {4.2f, 6.0f, 4.0f}, wall);
    Box(v, {0.9f, 0.0f, -distance * 0.55f - 0.4f}, {1.7f, 3.0f, -distance * 0.55f + 0.4f}, pillar);  // beside the path
    Box(v, {-2.0f, 0.0f, -distance * 0.25f - 0.4f}, {-1.2f, 0.8f, -distance * 0.25f + 0.4f}, crate);  // crates along it
    Box(v, {1.4f, 0.0f, -distance * 0.80f - 0.5f}, {2.4f, 1.0f, -distance * 0.80f + 0.5f}, crate);
    Box(v, {-2.6f, 0.0f, -distance * 0.90f - 0.45f}, {-1.7f, 0.9f, -distance * 0.90f + 0.45f}, crate);
    Box(v, {-0.35f, 0.0f, -distance - 1.95f}, {0.35f, 1.8f, -distance - 1.25f}, target);       // the target, 1.6 m beyond B
    room.count = static_cast<UINT>(v.size());
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = static_cast<UINT>(v.size() * sizeof(RoomVertex));
    bd.Usage = D3D11_USAGE_IMMUTABLE;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA data{v.data(), 0, 0};
    device->CreateBuffer(&bd, &data, room.vertices.GetAddressOf());
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = 128;
    cb.Usage = D3D11_USAGE_DYNAMIC;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    device->CreateBuffer(&cb, nullptr, room.constants.GetAddressOf());
    return room.vs && room.ps && room.layout && room.vertices && room.constants;
}

// The same matrices as plugin/VfxDraw (row-major, column vectors).
void ViewProj(vd::Eye const& eye, float* view, float* proj) {
    XrQuaternionf const q = eye.pose.orientation;
    float const xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float const xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z, wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    float const r[3][3] = {{1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy)},
                           {2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx)},
                           {2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy)}};
    XrVector3f const t = eye.pose.position;
    for (int row = 0; row < 3; ++row) {
        view[row * 4 + 0] = r[0][row];
        view[row * 4 + 1] = r[1][row];
        view[row * 4 + 2] = r[2][row];
        view[row * 4 + 3] = -(r[0][row] * t.x + r[1][row] * t.y + r[2][row] * t.z);
    }
    view[12] = view[13] = view[14] = 0.0f;
    view[15] = 1.0f;
    float const l = std::tan(eye.fov.angleLeft), rr = std::tan(eye.fov.angleRight), u = std::tan(eye.fov.angleUp), d = std::tan(eye.fov.angleDown);
    std::memset(proj, 0, 16 * sizeof(float));
    proj[0] = 2.0f / (rr - l);
    proj[2] = (rr + l) / (rr - l);
    proj[5] = 2.0f / (u - d);
    proj[6] = (u + d) / (u - d);
    proj[10] = eye.farM / (eye.nearM - eye.farM);
    proj[11] = eye.farM * eye.nearM / (eye.nearM - eye.farM);
    proj[14] = -1.0f;
}

struct Targets {
    int w = 0, h = 0;
    ComPtr<ID3D11Texture2D> colour, copy, depthLinear, depthBuffer, staging;
    ComPtr<ID3D11RenderTargetView> colourRtv, depthRtv;
    ComPtr<ID3D11ShaderResourceView> copySrv, depthSrv;
    ComPtr<ID3D11DepthStencilView> dsv;
};

bool MakeTargets(ID3D11Device* device, int w, int h, Targets& t) {
    t.w = w;
    t.h = h;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = static_cast<UINT>(w);
    td.Height = static_cast<UINT>(h);
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.SampleDesc.Count = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&td, nullptr, t.colour.GetAddressOf())) || FAILED(device->CreateTexture2D(&td, nullptr, t.copy.GetAddressOf()))) {
        return false;
    }
    device->CreateRenderTargetView(t.colour.Get(), nullptr, t.colourRtv.GetAddressOf());
    device->CreateShaderResourceView(t.copy.Get(), nullptr, t.copySrv.GetAddressOf());
    td.Format = DXGI_FORMAT_R32_FLOAT;
    device->CreateTexture2D(&td, nullptr, t.depthLinear.GetAddressOf());
    device->CreateRenderTargetView(t.depthLinear.Get(), nullptr, t.depthRtv.GetAddressOf());
    device->CreateShaderResourceView(t.depthLinear.Get(), nullptr, t.depthSrv.GetAddressOf());
    td.Format = DXGI_FORMAT_D32_FLOAT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    device->CreateTexture2D(&td, nullptr, t.depthBuffer.GetAddressOf());
    device->CreateDepthStencilView(t.depthBuffer.Get(), nullptr, t.dsv.GetAddressOf());
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    td.BindFlags = 0;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&td, nullptr, t.staging.GetAddressOf());
    return t.colourRtv && t.depthRtv && t.dsv && t.staging;
}

std::vector<std::uint32_t> Render(ID3D11DeviceContext* context, Room& room, Targets& t, vd::Renderer& renderer, vd::Eye const& eye,
    vfx::Frame const& frame, vfx::Settings const& settings, float timeS, vd::Look const& look) {
    float const clear[4] = {0.004f, 0.005f, 0.008f, 1.0f};
    float const noDepth[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    context->ClearRenderTargetView(t.colourRtv.Get(), clear);
    context->ClearRenderTargetView(t.depthRtv.Get(), noDepth);
    context->ClearDepthStencilView(t.dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    float m[32];
    ViewProj(eye, m, m + 16);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    context->Map(room.constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    std::memcpy(mapped.pData, m, sizeof(m));
    context->Unmap(room.constants.Get(), 0);
    ID3D11RenderTargetView* rtvs[] = {t.colourRtv.Get(), t.depthRtv.Get()};
    context->OMSetRenderTargets(2, rtvs, t.dsv.Get());
    context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    context->OMSetDepthStencilState(nullptr, 0);
    context->RSSetState(nullptr);
    D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(t.w), static_cast<float>(t.h), 0.0f, 1.0f};
    context->RSSetViewports(1, &vp);
    UINT const stride = sizeof(RoomVertex), offset = 0;
    ID3D11Buffer* vbs[] = {room.vertices.Get()};
    context->IASetVertexBuffers(0, 1, vbs, &stride, &offset);
    context->IASetInputLayout(room.layout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(room.vs.Get(), nullptr, 0);
    context->PSSetShader(room.ps.Get(), nullptr, 0);
    ID3D11Buffer* cbs[] = {room.constants.Get()};
    context->VSSetConstantBuffers(0, 1, cbs);
    context->Draw(room.count, 0);
    ID3D11RenderTargetView* none[2] = {nullptr, nullptr};
    context->OMSetRenderTargets(2, none, nullptr);
    context->CopyResource(t.copy.Get(), t.colour.Get());
    vd::Inputs inputs;
    inputs.sceneColour = t.copySrv.Get();
    inputs.sceneDepth = t.depthSrv.Get();
    inputs.timeS = timeS;
    PaintIcons(frame);
    renderer.Draw(context, t.colourRtv.Get(), 0, 0, t.w, t.h, eye, inputs, frame, settings, look);
    context->CopyResource(t.staging.Get(), t.colour.Get());
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(t.w) * t.h);
    if (SUCCEEDED(context->Map(t.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        for (int y = 0; y < t.h; ++y) {
            std::memcpy(&pixels[static_cast<std::size_t>(y) * t.w], static_cast<std::uint8_t const*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch,
                static_cast<std::size_t>(t.w) * 4);
        }
        context->Unmap(t.staging.Get(), 0);
    }
    return pixels;
}

// The player's arms held out in front, at the eyes' place.
vfx::Body Arms(XrVector3f eyes) {
    vfx::Body b;
    b.valid = true;
    auto at = [&](float x, float y, float z) { return XrVector3f{eyes.x + x, eyes.y + y, eyes.z + z}; };
    b.head = eyes;
    b.leftShoulder = at(-0.18f, -0.20f, 0.05f);
    b.leftElbow = at(-0.24f, -0.45f, -0.18f);
    b.leftWrist = at(-0.16f, -0.50f, -0.45f);
    b.rightShoulder = at(0.18f, -0.20f, 0.05f);
    b.rightElbow = at(0.24f, -0.45f, -0.18f);
    b.rightWrist = at(0.16f, -0.50f, -0.45f);
    return b;
}

// The game time at which Resonance's clock reads r.
float GameTime(float r, vfx::Timing const& timing) {
    if (r <= 0.30f) return r / 0.30f * timing.startDelay;
    if (r <= vfx::kTeleport) return timing.startDelay + (r - 0.30f) / 0.40f * (timing.teleportDelay - timing.startDelay);
    return timing.teleportDelay + (r - vfx::kTeleport);
}

// The bolt kit: the player at the origin with the left palm raised (0.45 m ahead, 0.20 m left, 0.15 m down: the audit's
// replayed hand), cast at the target box; first person (a little down) and from the side, at the kit's moments.
bool Bolt(ID3D11DeviceContext* context, ID3D11Device* device, Room& room, Targets& targets, vd::Renderer& renderer, vfx::Settings const& base,
    vd::Look const& look, std::string const& kindName, float distance, std::filesystem::path const& out) {
    namespace bolt = mevr::vr::vfx::bolt;
    bolt::Kind const kind = kindName == "pull" ? bolt::Kind::Pull : kindName == "warp" ? bolt::Kind::Warp : bolt::Kind::Throw;
    vfx::Settings const settings = base;  // the bolt's own colours travel with its frame (Frame::palettes), as in the game
    XrVector3f const eyes{0.0f, 1.65f, 0.0f};
    bolt::Event e;
    e.active = 1;
    e.serial = 1;
    e.kind = static_cast<std::uint8_t>(kind);
    e.releaseS = 0.30f;
    e.speedMS = kind == bolt::Kind::Throw ? 40.0f : 30.0f;
    e.holdS = kind == bolt::Kind::Pull ? 2.0f : 0.0f;
    e.palm = {eyes.x - 0.20f, eyes.y - 0.15f, eyes.z - 0.45f};
    e.palmOut = {0.0f, 0.0f, -1.0f};
    e.target = {0.0f, 1.2f, -(distance + 1.6f)};
    bolt::Timeline const tl = bolt::TimelineOf(e);
    std::vector<float> times{0.10f, 0.22f, 0.29f, 0.33f, 0.37f, tl.release + 0.45f * (tl.arrive - tl.release), tl.arrive - 0.03f,
        tl.arrive + 0.03f, tl.arrive + 0.10f, tl.arrive + 0.30f};
    if (kind == bolt::Kind::Pull) times.push_back(tl.arrive + 1.0f);
    struct View {
        char const* name;
        int kind;  // 0 first person, 1 from the side, 2 the hand close up
    };
    auto shoot = [&](View const& view, float t, Targets& tg, std::size_t& sprites) {
        e.gameSeconds = t;
        vfx::Frame frame;
        bolt::Evaluate(e, 0.0f, eyes, settings, bolt::Look{}, frame);
        sprites = frame.sprites.size();
        vd::Eye eye;
        float const tanH = std::tan(50.0f * kDeg);
        float const vHalf = std::atan(tanH * static_cast<float>(tg.h) / static_cast<float>(tg.w));
        eye.fov = {-50.0f * kDeg, 50.0f * kDeg, vHalf, -vHalf};
        if (view.kind == 0) {
            eye.pose.position = eyes;
            eye.pose.orientation = YawPitch(0.0f, -6.0f);
        } else if (view.kind == 2) {
            eye.pose.position = eyes;
            eye.pose.orientation = YawPitch(14.0f, -16.0f);
        } else {
            eye.pose.position = {3.2f, 2.6f, -distance * 0.35f};
            eye.pose.orientation = YawPitch(70.0f, -12.0f);
        }
        return Render(context, room, tg, renderer, eye, frame, settings, t, look);
    };
    View const views[] = {{"first-person", 0}, {"side", 1}};
    int const w = targets.w, h = targets.h, n = static_cast<int>(times.size());
    for (View const& view : views) {
        std::vector<std::uint32_t> strip(static_cast<std::size_t>(w) * n * h);
        for (int f = 0; f < n; ++f) {
            std::size_t sprites = 0;
            std::vector<std::uint32_t> const pixels = shoot(view, times[static_cast<std::size_t>(f)], targets, sprites);
            for (int y = 0; y < h; ++y) {
                std::memcpy(&strip[(static_cast<std::size_t>(y) * n + f) * w], &pixels[static_cast<std::size_t>(y) * w], static_cast<std::size_t>(w) * 4);
            }
            std::printf("%s %s t=%.2f: %zu sprites\n", bolt::Name(kind), view.name, times[static_cast<std::size_t>(f)], sprites);
        }
        std::string pngError;
        std::string const name = std::string("bolt-") + bolt::Name(kind) + "-" + view.name + "-strip.png";
        if (!mevr::png::Write(out / name, w * n, h, strip.data(), &pngError)) {
            std::fprintf(stderr, "%s: %s\n", name.c_str(), pngError.c_str());
            return false;
        }
    }
    Targets big;
    if (!MakeTargets(device, 1280, 720, big)) {
        return false;
    }
    struct Shot {
        View view;
        float t;
        char const* label;
    };
    std::vector<Shot> shots{{{"hand", 2}, 0.24f, "charge"}, {{"hand", 2}, 0.34f, "release"},
        {{"first-person", 0}, tl.release + 0.45f * (tl.arrive - tl.release), "flight"}, {{"first-person", 0}, tl.arrive + 0.06f, "impact"},
        {{"side", 1}, tl.release + 0.45f * (tl.arrive - tl.release), "flight"}};
    if (kind == bolt::Kind::Pull) shots.push_back({{"first-person", 0}, tl.arrive + 1.0f, "held"});
    for (Shot const& shot : shots) {
        std::size_t sprites = 0;
        std::vector<std::uint32_t> const pixels = shoot(shot.view, shot.t, big, sprites);
        std::string const name = std::string("bolt-") + bolt::Name(kind) + "-" + shot.view.name + "-" + shot.label + ".png";
        std::string pngError;
        if (!mevr::png::Write(out / name, big.w, big.h, pixels.data(), &pngError)) {
            std::fprintf(stderr, "%s: %s\n", name.c_str(), pngError.c_str());
            return false;
        }
    }
    return true;
}

}  // namespace

// ---- The arm's skin on a frozen frame (research/106 section 10) ------------------------------------------------------------
// `mevr-vfx-preview --arm <dump> --frame <snapshot>-left.png --json <snapshot>.json --out <png> [--time s] [--layers n]
// [--strength k] [--crop x0,y0,x1,y1] [--eye left|right]`: the probe's dump (`mevr armfx shell dump`: exactly what the host was sent)
// drawn by the host's own renderer over the bare snapshot of the same held pose, with that snapshot's eye pose and field of view.
// No depth (as ME1). Seconds per look, so the skin is worked between game runs.

// The numbers of the JSON array after `"key":[` at or after `from` (a flat array of numbers), or empty.
std::vector<double> ArrayAfter(std::string const& text, std::string const& key, std::size_t from) {
    std::size_t const at = text.find("\"" + key + "\"", from);
    if (at == std::string::npos) return {};
    std::size_t const open = text.find('[', at), close = text.find(']', at);
    if (open == std::string::npos || close == std::string::npos || close < open) return {};
    std::vector<double> out;
    std::string const body = text.substr(open + 1, close - open - 1);
    char const* p = body.c_str();
    while (*p != 0) {
        char* end = nullptr;
        double const v = std::strtod(p, &end);
        if (end == p) {
            ++p;
            continue;
        }
        out.push_back(v);
        p = end;
    }
    return out;
}

double NumberAfter(std::string const& text, std::string const& key, std::size_t from) {
    std::size_t const at = text.find("\"" + key + "\"", from);
    if (at == std::string::npos) return 0.0;
    std::size_t const colon = text.find(':', at);
    return colon == std::string::npos ? 0.0 : std::strtod(text.c_str() + colon + 1, nullptr);
}

int ArmFrozen(int argc, char** argv) {
    auto arg = [&](char const* name) -> std::string {
        for (int i = 1; i + 1 < argc; ++i) {
            if (std::string(argv[i]) == name) return argv[i + 1];
        }
        return {};
    };
    std::string const dumpPath = arg("--arm"), framePath = arg("--frame"), jsonPath = arg("--json"), outPath = arg("--out");
    if (dumpPath.empty() || framePath.empty() || jsonPath.empty() || outPath.empty()) {
        std::fprintf(stderr, "mevr-vfx-preview --arm <dump> --frame <png> --json <snapshot json> --out <png> [--time s] [--layers n] "
                             "[--strength k] [--crop x0,y0,x1,y1] [--eye left|right] [--shell file] [--meters a,b,..] [--since a,b,..] [--gestures a,b,..] [--tech]\n");
        return 2;
    }
    // The dump: "MEVRSK01", u32 header size, the header, u32 point size, u32 count, the points.
    std::ifstream in(dumpPath, std::ios::binary);
    std::string const bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::uint32_t headerSize = 0, pointSize = 0, count = 0;
    if (bytes.size() < 8 + 4 || bytes.compare(0, 8, "MEVRSK01") != 0) {
        std::fprintf(stderr, "%s: not a shell dump\n", dumpPath.c_str());
        return 1;
    }
    std::memcpy(&headerSize, bytes.data() + 8, 4);
    // This build's header, or an earlier, shorter one (vfx::kArmShellHeaderV1: no meters; 84 bytes: no icons): what it lacks
    // keeps its defaults.
    if (headerSize < vfx::kArmShellHeaderV1 || headerSize > sizeof(vfx::ArmShellHeader) || bytes.size() < 12 + headerSize + 8) {
        std::fprintf(stderr, "%s: a header of %u bytes (this build's is %zu)\n", dumpPath.c_str(), headerSize, sizeof(vfx::ArmShellHeader));
        return 1;
    }
    vfx::ArmShellHeader header;
    std::memcpy(&header, bytes.data() + 12, headerSize);
    header.size = sizeof(header);
    std::memcpy(&pointSize, bytes.data() + 12 + headerSize, 4);
    std::memcpy(&count, bytes.data() + 16 + headerSize, 4);
    if (pointSize != sizeof(vfx::ShellPoint) || bytes.size() < 20 + headerSize + static_cast<std::size_t>(count) * pointSize) {
        std::fprintf(stderr, "%s: points of %u bytes (this build's are %zu)\n", dumpPath.c_str(), pointSize, sizeof(vfx::ShellPoint));
        return 1;
    }
    std::vector<vfx::ShellPoint> points(count);
    std::memcpy(points.data(), bytes.data() + 20 + headerSize, static_cast<std::size_t>(count) * pointSize);
    // `--shell <file>`: the lines rebuilt from a (newer) shell file of the same mesh over the dump's posed surface (its first points,
    // in the shell's order: one piece), as the probe would send them; the shell's cut is worked without a game run.
    if (std::string const shellPath = arg("--shell"); !shellPath.empty()) {
        std::ifstream sf(shellPath, std::ios::binary);
        std::string const shellBytes((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>());
        std::string why;
        auto const shell = mevr::vr::arm_shell::Parse(shellBytes, &why);
        if (!shell || shell->Points() > points.size()) {
            std::fprintf(stderr, "%s: %s\n", shellPath.c_str(), shell ? "more points than the dump's surface" : why.c_str());
            return 1;
        }
        std::size_t const n = shell->Points();
        mevr::vr::arm_shell::Posed posed;
        for (std::size_t i = 0; i < n; ++i) {
            posed.points.push_back({points[i].pos.x, points[i].pos.y, points[i].pos.z});
            posed.normals.push_back({points[i].normal.x, points[i].normal.y, points[i].normal.z});
        }
        std::vector<mevr::vr::arm_shell::LineVertex> verts;
        mevr::vr::arm_shell::LineVertices(*shell, posed, true, verts);
        std::vector<vfx::ShellPoint> rebuilt(points.begin(), points.begin() + static_cast<std::ptrdiff_t>(n));
        for (auto const& v : verts) {
            vfx::ShellPoint sp;
            sp.pos = {static_cast<float>(v.pos.x), static_cast<float>(v.pos.y), static_cast<float>(v.pos.z)};
            sp.normal = {static_cast<float>(v.normal.x), static_cast<float>(v.normal.y), static_cast<float>(v.normal.z)};
            std::uint8_t const part = v.corner < n ? static_cast<std::uint8_t>(points[v.corner].kind & vfx::kShellPart) : 3;
            sp.kind = static_cast<std::uint8_t>(part | vfx::kShellLine | (v.start ? vfx::kShellLineStart : 0) | (v.stream ? vfx::kShellStream : 0));
            sp.along = v.corner < n ? points[v.corner].along : 0.0f;
            sp.lineDist = 0.0f;
            rebuilt.push_back(sp);
        }
        points = std::move(rebuilt);
        count = static_cast<std::uint32_t>(points.size());
    }
    header.mode = 1;
    if (!arg("--layers").empty()) header.layers = static_cast<std::uint8_t>(std::atoi(arg("--layers").c_str()));
    if (!arg("--strength").empty()) header.strength = std::strtof(arg("--strength").c_str(), nullptr);
    // `--tech`: the Tech tile's look (kShellTech: the badges alone, in the omni-tool's orange; the gauntlet itself is the game's).
    if (std::find_if(argv + 2, argv + argc, [](char const* a) { return std::string(a) == "--tech"; }) != argv + argc) {
        header.flags = static_cast<std::uint8_t>(header.flags | vfx::kShellTech);
    }
    // `--open k`: how open the player's left hand is (0 a fist .. 1 open; the badges' palm side with the palm toward the eye).
    if (!arg("--open").empty()) header.open = std::strtof(arg("--open").c_str(), nullptr);
    // `--meters a,b,..`: stage 4's bands and their fills (0 just cast .. 1 ready), the layers then with kSkinBands; `--since a,b,..`:
    // the seconds since each was ready again (its surge).
    auto list = [&](char const* name) {
        std::vector<float> out;
        std::string const text = arg(name);
        char const* p = text.c_str();
        while (*p != 0 && out.size() < static_cast<std::size_t>(vfx::kArmMeters)) {
            char* end = nullptr;
            float const v = std::strtof(p, &end);
            if (end == p) {
                ++p;
                continue;
            }
            out.push_back(v);
            p = end;
        }
        return out;
    };
    // `--gestures a,b,..`: each band's gesture (1 lift .. 9 fistslam, 0 none; ArmShellHeader::gesture): the marks beside the badges.
    if (std::vector<float> const gestures = list("--gestures"); !gestures.empty()) {
        for (std::size_t i = 0; i < gestures.size(); ++i) header.gesture[i] = static_cast<std::uint8_t>(gestures[i]);
    }
    if (std::vector<float> const fills = list("--meters"); !fills.empty()) {
        header.layers = static_cast<std::uint8_t>(header.layers | vfx::kSkinBands);
        header.meters = static_cast<std::uint8_t>(fills.size());
        std::vector<float> const since = list("--since");
        // `--icons a,b,..`: each band's power's icon (the emblems; vr::power_wheel's ids, 1000 + 100 x LE1's frame + ours); `--seconds a,b,..`:
        // each one's seconds still to run.
        // `--icon-game LE2|LE3`: whose frames those are (LE1's without it), from the game-art cache.
        if (std::string const game = arg("--icon-game"); game == "LE2" || game == "LE3") {
            mevr::host::power_icons::PaintGameIconsOf(
                game == "LE2" ? mevr::host::power_icons::GameIcons::Le2 : mevr::host::power_icons::GameIcons::Le3);
        }
        std::vector<float> const iconIds = list("--icons");
        std::vector<float> const seconds = list("--seconds");
        for (std::size_t i = 0; i < fills.size(); ++i) {
            header.fill[i] = fills[i];
            header.since[i] = i < since.size() ? since[i] : 1e3f;
            header.icon[i] = i < iconIds.size() ? static_cast<std::int32_t>(iconIds[i]) : 0;
            header.seconds[i] = i < seconds.size() ? seconds[i] : 0.0f;
        }
    }
    // The eye the snapshot was taken with.
    std::ifstream js(jsonPath, std::ios::binary);
    std::string const json((std::istreambuf_iterator<char>(js)), std::istreambuf_iterator<char>());
    bool const right = arg("--eye") == "right";
    std::size_t const head = json.find("\"head\"");
    std::size_t const eyeAt = json.find(right ? "\"rightEye\"" : "\"leftEye\"", head);
    std::size_t const fovAt = json.find(right ? "\"rightFov\"" : "\"leftFov\"", head);
    std::vector<double> const o = ArrayAfter(json, "orientation", eyeAt), p = ArrayAfter(json, "position", eyeAt);
    if (head == std::string::npos || eyeAt == std::string::npos || fovAt == std::string::npos || o.size() != 4 || p.size() != 3) {
        std::fprintf(stderr, "%s: no eye pose and field of view under \"head\"\n", jsonPath.c_str());
        return 1;
    }
    constexpr double kRad = 3.14159265358979 / 180.0;
    vd::Eye eye;
    eye.pose.orientation = {static_cast<float>(o[0]), static_cast<float>(o[1]), static_cast<float>(o[2]), static_cast<float>(o[3])};
    eye.pose.position = {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
    eye.fov.angleLeft = static_cast<float>(NumberAfter(json, "leftDeg", fovAt) * kRad);
    eye.fov.angleRight = static_cast<float>(NumberAfter(json, "rightDeg", fovAt) * kRad);
    eye.fov.angleUp = static_cast<float>(NumberAfter(json, "upDeg", fovAt) * kRad);
    eye.fov.angleDown = static_cast<float>(NumberAfter(json, "downDeg", fovAt) * kRad);
    int w = 0, h = 0;
    std::vector<std::uint32_t> scene;
    std::string error;
    if (!mevr::png::Read(framePath, w, h, scene, &error)) {
        std::fprintf(stderr, "%s: %s\n", framePath.c_str(), error.c_str());
        return 1;
    }
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
            context.GetAddressOf()))) {
        std::fprintf(stderr, "no D3D11 device\n");
        return 1;
    }
    vd::Renderer renderer;
    if (!renderer.Init(device.Get(), &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    Targets t;
    if (!MakeTargets(device.Get(), w, h, t)) {
        std::fprintf(stderr, "targets failed\n");
        return 1;
    }
    context->UpdateSubresource(t.colour.Get(), 0, nullptr, scene.data(), static_cast<UINT>(w * 4), 0);
    context->CopyResource(t.copy.Get(), t.colour.Get());
    vfx::Settings const settings;
    vfx::Frame frame;
    float const time = arg("--time").empty() ? 1.0f : std::strtof(arg("--time").c_str(), nullptr);
    // `--before <dump>`: that dump's frame evaluated first at the same time (the host's choices kept from it, as in a game run whose
    // pose changed while the skin stayed on).
    if (std::string const beforePath = arg("--before"); !beforePath.empty()) {
        std::ifstream bf(beforePath, std::ios::binary);
        std::string const b((std::istreambuf_iterator<char>(bf)), std::istreambuf_iterator<char>());
        std::uint32_t bh = 0, bps = 0, bn = 0;
        if (b.size() > 20 && b.compare(0, 8, "MEVRSK01") == 0) {
            std::memcpy(&bh, b.data() + 8, 4);
            if (bh >= vfx::kArmShellHeaderV1 && bh <= sizeof(vfx::ArmShellHeader) && b.size() >= 20 + bh) {
                vfx::ArmShellHeader bhd;
                std::memcpy(&bhd, b.data() + 12, bh);
                bhd.size = sizeof(bhd);
                bhd.mode = 1;
                bhd.layers = header.layers;
                std::memcpy(&bps, b.data() + 12 + bh, 4);
                std::memcpy(&bn, b.data() + 16 + bh, 4);
                if (bps == sizeof(vfx::ShellPoint) && b.size() >= 20 + bh + static_cast<std::size_t>(bn) * bps) {
                    std::vector<vfx::ShellPoint> bp(bn);
                    std::memcpy(bp.data(), b.data() + 20 + bh, static_cast<std::size_t>(bn) * bps);
                    vfx::Frame scratch;
                    vfx::AppendArmSkin(bhd, bp.data(), bp.size(), eye.pose.position, time, settings, scratch);
                }
            }
        }
    }
    std::size_t const drawn = vfx::AppendArmSkin(header, points.data(), points.size(), eye.pose.position, time, settings, frame);
    // `--dots`: the shell's points too, a dot each coloured by its part (the fit check's, AppendShell): where the arm data is.
    bool dots = false;
    for (int i = 2; i < argc; ++i) dots = dots || std::string(argv[i]) == "--dots";
    if (dots) vfx::AppendShell(points.data(), points.size(), eye.pose.position, frame);
    // `--only <kinds>`: draw only these of the frame (a comma list of point, lit (the lights on the armour), wisp, haze, spark, line, soft, mist (billowing soft ribbons), badge), to find which
    // piece of the skin makes what a render shows (round 5: what painted ME2's forearm violet).
    if (std::string const only = "," + arg("--only") + ","; only != ",,") {
        auto wants = [&](char const* k) { return only.find("," + std::string(k) + ",") != std::string::npos; };
        std::erase_if(frame.sprites, [&](vfx::Sprite const& sp) {
            switch (sp.kind) {
            case vfx::SpriteKind::Point: return sp.lights != 0 ? !wants("lit") : !wants("point");
            case vfx::SpriteKind::Wisp: return !wants("wisp");
            case vfx::SpriteKind::Haze: return !wants("haze");
            default: return !wants("spark");
            }
        });
        std::erase_if(frame.trails, [&](vfx::Trail const& tr) { return tr.billow != 0 ? !wants("mist") : tr.soft != 0 ? !wants("soft") : !wants("line"); });
        if (!wants("badge")) frame.emblemCount = 0;
    }
    // `--skin-bloom w`: every element that blooms only in part (the skin's weave and mist) blooms by w instead (`share`), to tune its share.
    if (!arg("--skin-bloom").empty()) {
        float const share = std::strtof(arg("--skin-bloom").c_str(), nullptr);
        for (vfx::Sprite& sp : frame.sprites) sp.bloom = sp.bloom < 1.0f ? share : sp.bloom;
        for (vfx::Trail& tr : frame.trails) tr.bloom = tr.bloom < 1.0f ? share : tr.bloom;
    }
    // `--lit-size k` / `--lit-gain k`: the lights on the armour (Sprite `lights`) k times as wide / as bright, to tune them.
    for (auto [flag, size] : {std::pair{"--lit-size", true}, std::pair{"--lit-gain", false}}) {
        if (arg(flag).empty()) continue;
        float const k = std::strtof(arg(flag).c_str(), nullptr);
        for (vfx::Sprite& sp : frame.sprites) {
            if (sp.lights == 0) continue;
            if (size) {
                sp.size *= k;
            } else {
                sp.colour.r *= k, sp.colour.g *= k, sp.colour.b *= k;
            }
        }
    }
    // `--flat-light`: the lights on the armour (Sprite `lights`) laid over it as plain glows again, to compare.
    if (std::find_if(argv + 2, argv + argc, [](char const* a) { return std::string(a) == "--flat-light"; }) != argv + argc) {
        for (vfx::Sprite& sp : frame.sprites) sp.lights = 0;
    }
    vd::Inputs inputs;
    inputs.sceneColour = t.copySrv.Get();
    inputs.timeS = time;
    vd::Look look;  // `--bloom k`: the bloom added to the effect (the host's [Vfx] bloom, 0.9)
    if (!arg("--bloom").empty()) look.bloom = std::strtof(arg("--bloom").c_str(), nullptr);
    PaintIcons(frame);
    renderer.Draw(context.Get(), t.colourRtv.Get(), 0, 0, w, h, eye, inputs, frame, settings, look);
    context->CopyResource(t.staging.Get(), t.colour.Get());
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(w) * h);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context->Map(t.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        for (int y = 0; y < h; ++y) {
            std::memcpy(&pixels[static_cast<std::size_t>(y) * w], static_cast<std::uint8_t const*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch,
                static_cast<std::size_t>(w) * 4);
        }
        context->Unmap(t.staging.Get(), 0);
    }
    // An optional crop (fractions of the frame).
    int x0 = 0, y0 = 0, cw = w, ch = h;
    if (std::string const crop = arg("--crop"); !crop.empty()) {
        float c[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        char const* q = crop.c_str();
        for (float& v : c) {
            char* end = nullptr;
            v = std::strtof(q, &end);
            if (end == q) break;
            q = *end == ',' ? end + 1 : end;
        }
        x0 = std::clamp(static_cast<int>(c[0] * static_cast<float>(w)), 0, w - 1);
        y0 = std::clamp(static_cast<int>(c[1] * static_cast<float>(h)), 0, h - 1);
        cw = std::clamp(static_cast<int>(c[2] * static_cast<float>(w)), x0 + 1, w) - x0;
        ch = std::clamp(static_cast<int>(c[3] * static_cast<float>(h)), y0 + 1, h) - y0;
    }
    std::vector<std::uint32_t> cropped(static_cast<std::size_t>(cw) * ch);
    for (int y = 0; y < ch; ++y) {
        std::memcpy(&cropped[static_cast<std::size_t>(y) * cw], &pixels[static_cast<std::size_t>(y + y0) * w + x0], static_cast<std::size_t>(cw) * 4);
    }
    if (!mevr::png::Write(outPath, cw, ch, cropped.data(), &error)) {
        std::fprintf(stderr, "%s: %s\n", outPath.c_str(), error.c_str());
        return 1;
    }
    std::printf("%s: %u points, layers %u, %zu sprites and %zu ribbons drawn (%zu appended)\n", outPath.c_str(), count,
        static_cast<unsigned>(header.layers), frame.sprites.size(), frame.trails.size(), drawn);
    // The badges: where each is in the eye's picture (crop pixels), how much shows, its fill (the arm's back: the dump's marks or not);
    // and the kit's own note of their places (each badge's place on the arm, where in the room, how it faces the eye).
    if (header.meters > 0 && vfx::LastBadgeNote().serial > 0) std::printf("  %s\n", vfx::LastBadgeNote().text);
    if (frame.emblemCount > 0) {
        std::printf("  badges (%s):", (header.flags & vfx::kShellDorsal) != 0 ? "the arm's back" : "facing the eye");
        float view[16], proj[16];
        ViewProj(eye, view, proj);
        float const tl = std::tan(eye.fov.angleLeft), tr = std::tan(eye.fov.angleRight), tu = std::tan(eye.fov.angleUp),
                    td = std::tan(eye.fov.angleDown);
        for (int k = 0; k < frame.emblemCount; ++k) {
            vfx::Emblem const& e = frame.emblems[static_cast<std::size_t>(k)];
            float v[3];
            for (int row = 0; row < 3; ++row) v[row] = view[row * 4] * e.pos.x + view[row * 4 + 1] * e.pos.y + view[row * 4 + 2] * e.pos.z + view[row * 4 + 3];
            float const u = v[2] < -1e-3f ? (v[0] / -v[2] - tl) / (tr - tl) : -1.0f;
            float const vv = v[2] < -1e-3f ? (tu - v[1] / -v[2]) / (tu - td) : -1.0f;
            std::printf(" [%d icon %d at %d,%d alpha %.2f fill %.2f]", k, e.icon, static_cast<int>(u * static_cast<float>(w)) - x0,
                static_cast<int>(vv * static_cast<float>(h)) - y0, e.alpha, e.fill);
        }
        std::printf("\n");
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc >= 2 && std::string(argv[1]) == "--arm") {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // the PNG reader and writer are WIC
        return ArmFrozen(argc, argv);
    }
    if (argc < 2) {
        std::fprintf(stderr, "mevr-vfx-preview <out folder> [--distance <m>] [--distort <uv>] [--bloom <k>] [--bolt throw|pull|warp]\n");
        return 2;
    }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // the PNG writer is WIC
    std::filesystem::path const out = argv[1];
    std::filesystem::create_directories(out);
    float distance = 12.0f;
    vd::Look look;
    std::string boltKind;
    for (int i = 2; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--bolt") boltKind = argv[i + 1];
        if (std::string(argv[i]) == "--distance") distance = std::strtof(argv[i + 1], nullptr);
        if (std::string(argv[i]) == "--distort") look.distortUv = std::strtof(argv[i + 1], nullptr);
        if (std::string(argv[i]) == "--bloom") look.bloom = std::strtof(argv[i + 1], nullptr);
    }
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
            context.GetAddressOf())) &&
        FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
            context.GetAddressOf()))) {
        std::fprintf(stderr, "no D3D11 device\n");
        return 1;
    }
    vd::Renderer renderer;
    std::string error;
    if (!renderer.Init(device.Get(), &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    Room room;
    if (!MakeRoom(device.Get(), distance, room)) {
        return 1;
    }
    int const w = 480, h = 270;
    Targets targets;
    if (!MakeTargets(device.Get(), w, h, targets)) {
        std::fprintf(stderr, "targets failed\n");
        return 1;
    }
    vfx::Settings const settings;
    if (!boltKind.empty()) {
        return Bolt(context.Get(), device.Get(), room, targets, renderer, settings, look, boltKind, distance, out) ? 0 : 1;
    }
    vfx::Timing timing;
    timing.impactDelay = 1.1f + 0.7f * std::min(1.0f, distance / 40.0f);  // the game's rule: later for a longer dash
    XrVector3f const a{0.0f, 0.0f, 0.0f}, b{0.0f, 0.0f, -distance};
    float const impact = vfx::ImpactTime(timing);
    float const times[] = {0.20f, 0.36f, 0.48f, 0.56f, 0.64f, 0.74f, impact - 0.05f, impact + 0.03f, impact + 0.10f, impact + 0.22f,
                           impact + 0.45f};
    int const n = static_cast<int>(sizeof(times) / sizeof(times[0]));
    struct View {
        char const* name;
        int kind;  // 0 first person, 1 a chase camera behind and above, 2 first person looking down at the hands
    };
    View const views[] = {{"first-person", 0}, {"chase", 1}};
    // One frame at Resonance time r: the player at A until the teleport, at B after it.
    auto shoot = [&](View const& view, float r, Targets& t, std::size_t& sprites) {
        XrVector3f const feet = r < vfx::kTeleport ? a : b;
        XrVector3f const eyes{feet.x, 1.65f, feet.z};
        vfx::Input in;
        in.timing = timing;
        in.gameSeconds = GameTime(r, timing);
        in.a = a;
        in.b = b;
        in.eyes = eyes;
        in.body = Arms(eyes);
        vfx::Frame frame;
        vfx::Evaluate(in, settings, frame);
        sprites = frame.sprites.size();
        vd::Eye eye;
        float const tanH = std::tan(50.0f * kDeg);
        float const vHalf = std::atan(tanH * static_cast<float>(t.h) / static_cast<float>(t.w));
        eye.fov = {-50.0f * kDeg, 50.0f * kDeg, vHalf, -vHalf};
        if (view.kind == 0 || view.kind == 2) {
            eye.pose.position = eyes;
            eye.pose.orientation = YawPitch(0.0f, view.kind == 2 ? -38.0f : -10.0f);
        } else {
            eye.pose.position = {3.6f, 3.4f, 2.5f};
            eye.pose.orientation = YawPitch(std::atan2(3.6f, 2.5f + distance * 0.5f) / kDeg, -16.0f);
        }
        return Render(context.Get(), room, t, renderer, eye, frame, settings, in.gameSeconds, look);
    };
    for (View const& view : views) {
        std::vector<std::uint32_t> strip(static_cast<std::size_t>(w) * n * h);
        for (int f = 0; f < n; ++f) {
            std::size_t sprites = 0;
            std::vector<std::uint32_t> const pixels = shoot(view, times[f], targets, sprites);
            for (int y = 0; y < h; ++y) {
                std::memcpy(&strip[(static_cast<std::size_t>(y) * n + f) * w], &pixels[static_cast<std::size_t>(y) * w], static_cast<std::size_t>(w) * 4);
            }
            std::printf("%s r=%.2f: %zu sprites\n", view.name, times[f], sprites);
        }
        std::string pngError;
        if (!mevr::png::Write(out / (std::string(view.name) + "-strip.png"), w * n, h, strip.data(), &pngError)) {
            std::fprintf(stderr, "%s: %s\n", view.name, pngError.c_str());
            return 1;
        }
    }
    // A few frames at twice the size, to look at closely.
    Targets big;
    if (!MakeTargets(device.Get(), 1280, 720, big)) {
        return 1;
    }
    View const hands{"hands", 2};
    for (float r : {0.20f, 0.80f}) {
        std::size_t sprites = 0;
        std::vector<std::uint32_t> const pixels = shoot(hands, r, big, sprites);
        char name[64];
        std::snprintf(name, sizeof(name), "hands-%03d.png", static_cast<int>(std::lround(r * 100.0f)));
        std::string pngError;
        if (!mevr::png::Write(out / name, big.w, big.h, pixels.data(), &pngError)) {
            std::fprintf(stderr, "%s: %s\n", name, pngError.c_str());
            return 1;
        }
    }
    for (View const& view : views) {
        for (float r : {0.36f, 0.48f, 0.60f, impact + 0.03f, impact + 0.10f, impact + 0.25f}) {
            std::size_t sprites = 0;
            std::vector<std::uint32_t> const pixels = shoot(view, r, big, sprites);
            char name[64];
            std::snprintf(name, sizeof(name), "%s-%03d.png", view.name, static_cast<int>(std::lround(r * 100.0f)));
            std::string pngError;
            if (!mevr::png::Write(out / name, big.w, big.h, pixels.data(), &pngError)) {
                std::fprintf(stderr, "%s: %s\n", name, pngError.c_str());
                return 1;
            }
        }
    }
    return 0;
}
