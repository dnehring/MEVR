// SPDX-License-Identifier: MIT
#include "plugin/SkycarControls.hpp"

#include "core/Log.hpp"
#include "core/vr/DepthLayer.hpp"
#include "core/vr/HostView.hpp"
#include "core/d3d11/Blit.hpp"
#include "engine/XrToUnreal.hpp"
#include "halcyon/le2/engine_probe.h"
#include "plugin/DepthCapture.hpp"
#include "plugin/GalaxyHologramDraw.hpp"
#include "plugin/MenusLe2.hpp"
#include "plugin/Renderer.hpp"

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <numbers>
#include <vector>

namespace mevr::host::skycar {
namespace {
using Microsoft::WRL::ComPtr;
using ik::Vec3;
constexpr float kMaxAngle = std::numbers::pi_v<float> / 2.f;
constexpr float kGrabRadius = .14f;

struct Header {
    char magic[4];
    std::uint32_t vertices, width, height;
    float pivot[3], axis[3], grips[2][3];
};
struct Vertex {
    float position[3], uv[2], layer, strength;
};
static_assert(sizeof(Header) == 64);
static_assert(sizeof(Vertex) == 28);
struct Model {
    Header header{};
    std::vector<Vertex> vertices;
    std::vector<unsigned char> textures;
};

Model LoadModel() {
    wchar_t exe[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return {};
    const auto path = std::filesystem::path(exe).parent_path() / L"ASI" / L"SkycarCockpit.sky";
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    Model model;
    auto& h = model.header;
    if (!input.read(reinterpret_cast<char*>(&h), sizeof h) || std::memcmp(h.magic, "SKY1", 4) != 0 ||
        h.vertices == 0 || h.vertices > 100000 || h.vertices % 3 || h.width != 1024 || h.height != 512) return {};
    model.vertices.resize(h.vertices);
    model.textures.resize(std::size_t(h.width) * h.height * 4 * 3);
    if (!input.read(reinterpret_cast<char*>(model.vertices.data()), model.vertices.size() * sizeof(Vertex)) ||
        !input.read(reinterpret_cast<char*>(model.textures.data()), model.textures.size()) ||
        input.peek() != std::char_traits<char>::eof()) return {};
    log::Info("LE2 Skycar: loaded {} electronics triangles", h.vertices / 3);
    return model;
}

Model const& Electronics() {
    static const Model model = LoadModel();
    return model;
}

struct Seat {
    ME2VR::EngineProbe::SkycarCabin cabin;
    engine::TrackingFrame tracking;
    Vec3 eye;
};

bool GetSeat(Seat& seat) {
    ME2VR::EngineProbe::VehicleSeatPose pose{};
    if (!ME2VR::EngineProbe::GetSkycarSeatPose(pose, seat.cabin)) return false;
    const auto view = vr::host_view::Latest();
    if (!view.valid || view.unitsPerMeter <= 0.f) return false;
    const auto yaw = static_cast<int>(std::lround(pose.yawDeg * (65536.0 / 360.0)));
    seat.eye = {pose.x, pose.y, pose.z};
    seat.tracking = engine::FromCameraView({}, {0, yaw, 0}, {view.lookPitch, view.lookYaw, 0},
        {view.offsetForward, view.offsetRight, view.offsetUp}, view.head, view.unitsPerMeter);
    return true;
}

Vec3 V(float const (&p)[3]) { return {p[0], p[1], p[2]}; }

XrVector3f ToTracking(Seat const& seat, Vec3 const& local) {
    const auto p = (V(seat.cabin.axes[0]) * local.x + V(seat.cabin.axes[1]) * local.y +
                    V(seat.cabin.axes[2]) * local.z) * engine::kUnitsPerMeter;
    return engine::ToTracking(seat.tracking, {p.x, p.y, p.z});
}

Vec3 ToCabin(Seat const& seat, XrVector3f const& point) {
    const auto world = engine::ToWorld(seat.tracking, point);
    const Vec3 p{world.x / engine::kUnitsPerMeter, world.y / engine::kUnitsPerMeter, world.z / engine::kUnitsPerMeter};
    const auto coordinate = [&](int row) {
        const auto axis = V(seat.cabin.axes[row]);
        return ik::Dot(p, axis) / std::max(ik::Dot(axis, axis), .001);
    };
    return {coordinate(0), coordinate(1), coordinate(2)};
}

std::atomic<float> gAngle{0.f};
struct HoldSample {
    std::uintptr_t taxi{};
    std::uint64_t at{};
    unsigned mask{};
};
std::mutex gHoldMutex;
HoldSample gHold;

Vec3 RotateWheel(Vec3 v, Vec3 axis, float angle) {
    double const c = std::cos(angle), s = std::sin(angle);
    return v * c + ik::Cross(axis, v) * s + axis * (ik::Dot(axis, v) * (1 - c));
}

struct Grip {
    bool armed{};
    bool held{};
    Vec3 radial{};
    float angle{};
};

char const kShader[] = R"(
cbuffer Frame : register(b0) {
    float4 vp[4];
    float4 toRoom[3];
    float4 pivot; // w = cos(wheel angle)
    float4 axis;  // w = sin(wheel angle)
    float4 depth; // d = x + y / distance; z is tolerance in metres
    float4 screen; // inverse viewport, depth UV scale
};
Texture2DArray Artwork : register(t0);
Texture2D WorldDepth : register(t1);
SamplerState Linear : register(s0);
struct VertexIn { float3 pos : POSITION; float2 uv : TEXCOORD; float2 style : COLOR; };
struct Varying {
    float4 pos : SV_Position; float2 uv : TEXCOORD0;
    nointerpolation float2 style : TEXCOORD1; float metres : TEXCOORD2;
};
Varying VS(VertexIn i) {
    Varying o;
    float3 p = i.pos;
    if (i.style.x == 0) {
        float3 q = p - pivot.xyz;
        p = pivot.xyz + q * pivot.w + cross(axis.xyz, q) * axis.w +
            axis.xyz * dot(axis.xyz, q) * (1 - pivot.w);
    }
    float4 v = float4(p, 1);
    float4 room = float4(dot(toRoom[0], v), dot(toRoom[1], v), dot(toRoom[2], v), 1);
    o.pos = float4(dot(vp[0], room), dot(vp[1], room), dot(vp[2], room), dot(vp[3], room));
    o.uv = i.uv;
    o.style = i.style;
    o.metres = o.pos.w;
    return o;
}
float4 PS(Varying i) : SV_Target {
    if (depth.y != 0) {
        uint w, h;
        WorldDepth.GetDimensions(w, h);
        int2 xy = min(int2(w - 1, h - 1), int2(i.pos.xy * screen.xy * screen.zw * float2(w, h)));
        float raw = WorldDepth.Load(int3(xy, 0)).r;
        float q = raw - depth.x;
        if (raw > 0 && abs(q) > 1e-8 && depth.y / q > 0 && depth.y / q + depth.z < i.metres) discard;
    }
    float strength = i.style.y;
    if (i.style.x < 3) {
        float4 px = Artwork.Sample(Linear, float3(i.uv, i.style.x));
        float light = max(px.r, max(px.g, px.b));
        strength *= i.style.x == 0 ? px.a * (.10 + .90 * light) : saturate(light * 1.3) * px.a;
    }
    return float4(float3(1.0, .205, .028) * strength, 0);
}
)";

struct Constants {
    float vp[4][4], toRoom[3][4], pivot[4], axis[4], depth[4], screen[4];
};
struct Gpu {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3DDeviceContextState> contextState;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vertexBuffer, constants;
    ComPtr<ID3D11ShaderResourceView> artwork;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11SamplerState> sampler;
    bool ready{};
};
Gpu gGpu;

struct Mirror {
    ComPtr<ID3D11Texture2D> image;
    D3D11_TEXTURE2D_DESC description{};
    d3d11::Blit blit;
    bool blitReady{};
    std::uintptr_t taxi{};
    std::uint64_t at{};
};
Mirror gMirror;

void RememberMirror(ID3D11DeviceContext* context, ID3D11Texture2D* image, std::uintptr_t taxi) {
    D3D11_TEXTURE2D_DESC desc{};
    image->GetDesc(&desc);
    auto& mirror = gMirror;
    const auto now = GetTickCount64();
    if (mirror.taxi == taxi && now - mirror.at < 16) return;
    if (!mirror.image || desc.Width != mirror.description.Width || desc.Height != mirror.description.Height ||
        desc.Format != mirror.description.Format) {
        mirror = {};
        ComPtr<ID3D11Device> device;
        image->GetDevice(&device);
        mirror.description = desc;
        switch (desc.Format) {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; break;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; break;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; break;
        default: break;
        }
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = 0;
        desc.MiscFlags = 0;
        desc.CPUAccessFlags = 0;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &mirror.image))) return;
    }
    // Store the composited eye while its XR image is still acquired.
    context->CopyResource(mirror.image.Get(), image);
    mirror.taxi = taxi;
    mirror.at = now;
}

bool InitGpu(ID3D11Device* device, Model const& model) {
    auto& g = gGpu;
    ComPtr<ID3DBlob> vs, ps, errors;
    if (FAILED(D3DCompile(kShader, sizeof kShader - 1, "Skycar", nullptr, nullptr, "VS", "vs_5_0",
                          0, 0, &vs, &errors)) ||
        FAILED(D3DCompile(kShader, sizeof kShader - 1, "Skycar", nullptr, nullptr, "PS", "ps_5_0",
                          0, 0, &ps, &errors))) {
        if (errors) log::Warn("LE2 Skycar shader: {}", static_cast<char const*>(errors->GetBufferPointer()));
        return false;
    }
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    D3D11_BUFFER_DESC vb{};
    vb.ByteWidth = static_cast<UINT>(model.vertices.size() * sizeof(Vertex));
    vb.Usage = D3D11_USAGE_IMMUTABLE;
    vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    const D3D11_SUBRESOURCE_DATA geometry{model.vertices.data(), 0, 0};
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = sizeof(Constants);
    cb.Usage = D3D11_USAGE_DEFAULT;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g.vs)) ||
        FAILED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g.ps)) ||
        FAILED(device->CreateInputLayout(elements, 3, vs->GetBufferPointer(), vs->GetBufferSize(), &g.layout)) ||
        FAILED(device->CreateBuffer(&vb, &geometry, &g.vertexBuffer)) ||
        FAILED(device->CreateBuffer(&cb, nullptr, &g.constants))) return false;

    D3D11_TEXTURE2D_DESC texture{};
    texture.Width = model.header.width;
    texture.Height = model.header.height;
    texture.MipLevels = 1;
    texture.ArraySize = 3;
    texture.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texture.SampleDesc.Count = 1;
    texture.Usage = D3D11_USAGE_IMMUTABLE;
    texture.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA slices[3]{};
    const UINT rowBytes = texture.Width * 4;
    for (UINT i = 0; i < 3; ++i) slices[i] = {model.textures.data() + i * rowBytes * texture.Height, rowBytes, 0};
    ComPtr<ID3D11Texture2D> pixels;
    if (FAILED(device->CreateTexture2D(&texture, slices, &pixels)) ||
        FAILED(device->CreateShaderResourceView(pixels.Get(), nullptr, &g.artwork))) return false;
    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD,
        D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    ComPtr<ID3D11Device1> device1;
    const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
    const UINT flags = (device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0
        ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0;
    return SUCCEEDED(device->CreateBlendState(&blend, &g.blend)) &&
        SUCCEEDED(device->CreateRasterizerState(&raster, &g.raster)) &&
        SUCCEEDED(device->CreateSamplerState(&sampler, &g.sampler)) &&
        SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&device1))) &&
        SUCCEEDED(device1->CreateDeviceContextState(flags, &level, 1, D3D11_SDK_VERSION,
            __uuidof(ID3D11Device), nullptr, &g.contextState));
}
} // namespace

std::optional<float> Steering(vr::controllers::State const& hands, bool allowed, unsigned recenters, std::uint64_t now) {
    static Grip grips[2]{};
    static std::uintptr_t vehicle{};
    static unsigned lastRecenter{};
    static std::uint64_t previous{};
    Seat seat;
    if (!allowed || !hands.active || !GetSeat(seat) || Electronics().vertices.empty()) {
        vehicle = 0;
        grips[0] = grips[1] = {};
        const std::lock_guard lock(gHoldMutex);
        gHold = {};
        return {};
    }
    if (vehicle != seat.cabin.vehicle || recenters != lastRecenter || now - previous > 250) {
        grips[0] = grips[1] = {};
        vehicle = seat.cabin.vehicle;
        lastRecenter = recenters;
    }
    previous = now;
    const auto& h = Electronics().header;
    const auto pivot = V(h.pivot);
    const auto axis = V(h.axis);
    const float angle = gAngle.load(std::memory_order_relaxed);
    static bool reported = false;
    if (!reported) {
        reported = true;
        log::Info("LE2 Skycar: taxi pad is sampling tracked steering grips");
    }
    const auto& physicalLeft = hands.gunInLeft ? hands.right : hands.left;
    const auto& physicalRight = hands.gunInLeft ? hands.left : hands.right;
    const vr::controllers::Hand* input[] = {&physicalLeft, &physicalRight};
    float total{};
    int held{};
    unsigned mask{};
    for (int hand = 0; hand < 2; ++hand) {
        auto& grip = grips[hand];
        const auto& in = *input[hand];
        if (!in.gripValid) { grip = {}; continue; }
        if (in.squeeze < .4f) { grip = {}; grip.armed = true; continue; }
        const auto point = ToCabin(seat, in.grip.position);
        const auto offset = point - pivot;
        const auto radial = offset - axis * ik::Dot(axis, offset);
        // There is no heading at the hub. Keep the last usable direction until the hand moves back out.
        const bool haveDirection = ik::Dot(radial, radial) > .0001;
        if (!grip.held && grip.armed && in.squeeze >= .6f) {
            grip.armed = false;
            const auto onWheel = pivot + RotateWheel(V(h.grips[hand]) - pivot, axis, angle);
            const auto distance = ik::Length(point - onWheel);
            if (haveDirection && distance <= kGrabRadius) {
                grip.held = true;
                grip.radial = radial;
                grip.angle = angle;
                log::Info("LE2 Skycar: {} grip engaged", hand == 0 ? "left" : "right");
            } else if (distance > kGrabRadius) {
                static bool missed[2]{};
                if (!missed[hand]) {
                    missed[hand] = true;
                    log::Info("LE2 Skycar: {} squeeze outside the grip by {:.1f} cm",
                        hand == 0 ? "left" : "right", (distance - kGrabRadius) * 100.0);
                }
            }
        }
        if (!grip.held) continue;
        if (haveDirection) {
            // Integrate successive samples so a sweep from one lock to the other does not wrap at 180 degrees.
            const auto delta = std::atan2(ik::Dot(axis, ik::Cross(grip.radial, radial)), ik::Dot(grip.radial, radial));
            grip.angle += static_cast<float>(delta);
            grip.radial = radial;
        }
        total += grip.angle;
        ++held;
        mask |= 1u << hand;
    }
    const std::lock_guard lock(gHoldMutex);
    gHold = {vehicle, now, mask};
    if (!held) return {};
    return std::clamp(total / (held * kMaxAngle), -1.f, 1.f);
}

void ShowSteering(float stick) noexcept {
    const float angle = std::clamp(stick, -1.f, 1.f) * kMaxAngle;
    const float previous = gAngle.exchange(angle, std::memory_order_relaxed);
    if (std::abs(previous) < kMaxAngle * .999f && std::abs(angle) >= kMaxAngle * .999f) {
        ME2VR::EngineProbe::VehicleSeatPose pose{};
        ME2VR::EngineProbe::SkycarCabin cabin{};
        static bool reported[2]{};
        const int side = angle > 0 ? 1 : 0;
        if (!reported[side] && ME2VR::EngineProbe::GetSkycarSeatPose(pose, cabin)) {
            reported[side] = true;
            log::Info("LE2 Skycar: steering projection reached {:+.1f} degrees", angle * (180.f / std::numbers::pi_v<float>));
        }
    }
}

bool ReadDriverSeat(vr::skycar_seat::Frame* frame) noexcept {
    if (frame == nullptr || renderer::OwnMenuOpen() || menus_le2::PadWanted()) return false;
    Seat seat;
    if (!GetSeat(seat)) return false;
    auto const& model = Electronics();
    if (model.vertices.empty()) return false;
    *frame = {};
    frame->taxi = seat.cabin.vehicle;
    const auto put = [](float (&out)[3], Vec3 v) {
        out[0] = static_cast<float>(v.x);
        out[1] = static_cast<float>(v.y);
        out[2] = static_cast<float>(v.z);
    };
    const auto toWorld = [&](Vec3 v) {
        return V(seat.cabin.axes[0]) * v.x + V(seat.cabin.axes[1]) * v.y + V(seat.cabin.axes[2]) * v.z;
    };
    put(frame->eye, seat.eye);
    std::memcpy(frame->axes, seat.cabin.axes, sizeof frame->axes);
    frame->tracking = seat.tracking;
    frame->tracking.headWorld.x += seat.eye.x;
    frame->tracking.headWorld.y += seat.eye.y;
    frame->tracking.headWorld.z += seat.eye.z;
    const auto& h = model.header;
    const auto pivot = V(h.pivot);
    const auto axis = V(h.axis);
    float const angle = gAngle.load(std::memory_order_relaxed);
    for (int hand = 0; hand < 2; ++hand) {
        const auto radial = V(h.grips[hand]) - pivot;
        auto tangent = ik::Cross(axis, radial);
        // Choose thumb-up at neutral and carry that direction through the whole turn.
        if (tangent.z < 0) tangent = tangent * -1;
        put(frame->grip[hand], seat.eye + toWorld(pivot + RotateWheel(radial, axis, angle)) * engine::kUnitsPerMeter);
        put(frame->tangent[hand], ik::Normalize(toWorld(RotateWheel(tangent, axis, angle))));
    }
    const std::lock_guard lock(gHoldMutex);
    if (gHold.taxi == frame->taxi && GetTickCount64() - gHold.at <= 250) frame->held = gHold.mask;
    return true;
}

bool Installed() {
    return !Electronics().vertices.empty();
}

bool WantsDepth() noexcept {
    ME2VR::EngineProbe::VehicleSeatPose pose{};
    ME2VR::EngineProbe::SkycarCabin cabin{};
    try {
        return ME2VR::EngineProbe::GetSkycarSeatPose(pose, cabin) && Installed();
    } catch (...) {
        return false;
    }
}

namespace {
bool Draw(Seat const& seat, ID3D11DeviceContext* context, int eye, ID3D11Texture2D* image,
          XrPosef const& pose, XrFovf const& fov) {
    const auto& model = Electronics();
    if (model.vertices.empty()) return false;
    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    auto& gpu = gGpu;
    if (gpu.device != device) {
        gpu = {};
        gpu.device = device;
        gpu.ready = InitGpu(device.Get(), model);
        if (!gpu.ready) log::Warn("LE2 Skycar: the electronics renderer failed to initialize");
    }
    if (!gpu.ready) return false;
    D3D11_TEXTURE2D_DESC desc{};
    image->GetDesc(&desc);
    if (desc.SampleDesc.Count != 1 || desc.ArraySize != 1) return false;
    D3D11_RENDER_TARGET_VIEW_DESC rv{};
    rv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    rv.Format = desc.Format;
    switch (desc.Format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: rv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; break;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: rv.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; break;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: rv.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; break;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: rv.Format = DXGI_FORMAT_R10G10B10A2_UNORM; break;
    default: break;
    }
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DeviceContext1> context1;
    if (FAILED(device->CreateRenderTargetView(image, &rv, &target)) ||
        FAILED(context->QueryInterface(IID_PPV_ARGS(&context1)))) return false;

    Constants data{};
    galaxy_draw::Renderer::ViewProjection({pose, fov}, .03f, 50.f, data.vp);
    const auto at = ToTracking(seat, {});
    const XrVector3f ends[] = {ToTracking(seat, {1, 0, 0}), ToTracking(seat, {0, 1, 0}), ToTracking(seat, {0, 0, 1})};
    for (int col = 0; col < 3; ++col) {
        data.toRoom[0][col] = ends[col].x - at.x;
        data.toRoom[1][col] = ends[col].y - at.y;
        data.toRoom[2][col] = ends[col].z - at.z;
    }
    data.toRoom[0][3] = at.x;
    data.toRoom[1][3] = at.y;
    data.toRoom[2][3] = at.z;
    std::memcpy(data.pivot, model.header.pivot, sizeof model.header.pivot);
    std::memcpy(data.axis, model.header.axis, sizeof model.header.axis);
    const auto angle = gAngle.load(std::memory_order_relaxed);
    data.pivot[3] = std::cos(angle);
    data.axis[3] = std::sin(angle);
    data.screen[0] = 1.f / desc.Width;
    data.screen[1] = 1.f / desc.Height;
    depth_layer::capture::Peek peek{};
    ID3D11ShaderResourceView* depth = nullptr;
    if (depth_layer::capture::PeekWorld(eye, GetTickCount64(), &peek) && peek.haveTerms && peek.width && peek.height) {
        const auto range = vr::depth_layer::FromProjection(peek.terms, static_cast<float>(seat.tracking.unitsPerMeter));
        if (range.valid) {
            data.depth[0] = static_cast<float>(range.a);
            data.depth[1] = static_cast<float>(range.b / seat.tracking.unitsPerMeter);
            data.depth[2] = .013f;
            data.screen[2] = std::min(1.f, static_cast<float>(peek.usedWidth) / peek.width);
            data.screen[3] = std::min(1.f, static_cast<float>(peek.usedHeight) / peek.height);
            depth = peek.view;
        }
    }
    ComPtr<ID3DDeviceContextState> previous;
    context1->SwapDeviceContextState(gpu.contextState.Get(), &previous);
    const D3D11_VIEWPORT viewport{0, 0, static_cast<float>(desc.Width), static_cast<float>(desc.Height), 0, 1};
    context->RSSetViewports(1, &viewport);
    context->RSSetState(gpu.raster.Get());
    context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
    context->OMSetBlendState(gpu.blend.Get(), nullptr, 0xffffffffu);
    const UINT stride = sizeof(Vertex), offset = 0;
    context->IASetInputLayout(gpu.layout.Get());
    context->IASetVertexBuffers(0, 1, gpu.vertexBuffer.GetAddressOf(), &stride, &offset);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->UpdateSubresource(gpu.constants.Get(), 0, nullptr, &data, 0, 0);
    context->VSSetConstantBuffers(0, 1, gpu.constants.GetAddressOf());
    context->PSSetConstantBuffers(0, 1, gpu.constants.GetAddressOf());
    context->VSSetShader(gpu.vs.Get(), nullptr, 0);
    context->PSSetShader(gpu.ps.Get(), nullptr, 0);
    ID3D11ShaderResourceView* views[] = {gpu.artwork.Get(), depth};
    context->PSSetShaderResources(0, 2, views);
    context->PSSetSamplers(0, 1, gpu.sampler.GetAddressOf());
    context->Draw(model.header.vertices, 0);
    context1->SwapDeviceContextState(previous.Get(), nullptr);
    return true;
}
} // namespace

void DrawEye(ID3D11DeviceContext* context, int eye, ID3D11Texture2D* image, XrPosef const& pose, XrFovf const& fov) {
    Seat seat;
    if (renderer::OwnMenuOpen() || menus_le2::PadWanted() || !GetSeat(seat) ||
        !Draw(seat, context, eye, image, pose, fov)) return;
    if (eye == 1) RememberMirror(context, image, seat.cabin.vehicle);
    static bool logged = false;
    if (!logged) {
        logged = true;
        log::Info("LE2 Skycar: drew stereo electronics");
    }
}

void DrawMirror(IDXGISwapChain* swapChain) {
    auto& mirror = gMirror;
    if (!swapChain || !mirror.image || GetTickCount64() - mirror.at > 250 ||
        renderer::OwnMenuOpen() || menus_le2::PadWanted()) return;
    Seat seat;
    if (!GetSeat(seat) || seat.cabin.vehicle != mirror.taxi) return;
    ComPtr<ID3D11Texture2D> backbuffer;
    if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(&backbuffer)))) return;
    ComPtr<ID3D11Device> device;
    backbuffer->GetDevice(&device);
    ComPtr<ID3D11Device> eyeDevice;
    mirror.image->GetDevice(&eyeDevice);
    if (device != eyeDevice) return;
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(&context);
    D3D11_TEXTURE2D_DESC desc{};
    backbuffer->GetDesc(&desc);
    if (desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM &&
        (mirror.description.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS || mirror.description.Format == desc.Format) &&
        desc.Width == mirror.description.Width && desc.Height == mirror.description.Height && desc.SampleDesc.Count == 1) {
        context->CopyResource(backbuffer.Get(), mirror.image.Get());
    } else {
        D3D11_RENDER_TARGET_VIEW_DESC targetDesc{};
        targetDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        switch (desc.Format) {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_UNORM: targetDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; break;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8A8_UNORM: targetDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; break;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: targetDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; break;
        default: targetDesc.Format = desc.Format; break;
        }
        ComPtr<ID3D11RenderTargetView> target;
        if (desc.SampleDesc.Count != 1 || FAILED(device->CreateRenderTargetView(backbuffer.Get(), &targetDesc, &target))) return;
        if (!mirror.blitReady) mirror.blitReady = mirror.blit.Initialize(device.Get());
        if (!mirror.blitReady || !mirror.blit.Draw(context.Get(), mirror.image.Get(), target.Get(), desc.Width, desc.Height, 0, true)) return;
    }
    static bool logged = false;
    if (!logged) {
        logged = true;
        log::Info("LE2 Skycar: drew cockpit electronics in the desktop mirror");
    }
}

} // namespace mevr::host::skycar
