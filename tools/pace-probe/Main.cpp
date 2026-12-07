// SPDX-License-Identifier: MIT
// How an OpenXR runtime paces an app, with no game (research/125 step 2): a stereo session on its own D3D11 device that
// spends a set CPU time and a set GPU time each frame, and times xrWaitFrame, xrBeginFrame, xrEndFrame and the frame
// interval. It answers whether a fake headset holds the real one's rate and whether its xrWaitFrame blocks or returns at
// once (the PS VR2: 0.02 ms, research/124), before any game run is read on it.
//
//   mevr-pace-probe [--seconds 60] [--cpu-ms 3] [--gpu-ms 3] [--warmup 3] [--runtime <manifest.json>] [--out <prefix>]
//
// --gpu-ms is held by a feedback loop on the GPU's own timestamps (a pixel shader's loop count per eye). --runtime sets
// XR_RUNTIME_JSON for this process (the fake headset is SteamVR's: <SteamVR>\steamxr_win64.json). --out writes
// <prefix>-frames.csv and <prefix>-summary.json. The last line is `RESULT pace-probe: ...`; exit 0 when frames were timed.
// Run it with the game closed: it starts a session like any VR app.

#define XR_USE_GRAPHICS_API_D3D11
#define XR_USE_PLATFORM_WIN32
#include <Windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;

double Now() {
    static LARGE_INTEGER const frequency = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / static_cast<double>(frequency.QuadPart);
}

double IdleSeconds() {
    LASTINPUTINFO info{sizeof(info), 0};
    if (!GetLastInputInfo(&info)) {
        return -1.0;
    }
    return static_cast<double>(GetTickCount() - info.dwTime) / 1000.0;
}

struct Options {
    double seconds = 60.0;
    double cpuMs = 3.0;
    double gpuMs = 3.0;
    double warmup = 3.0;
    std::string runtime;
    std::string out;
};

bool Parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        std::string const a = argv[i];
        bool const hasValue = i + 1 < argc;
        if (a == "--seconds" && hasValue) {
            o.seconds = std::atof(argv[++i]);
        } else if (a == "--cpu-ms" && hasValue) {
            o.cpuMs = std::atof(argv[++i]);
        } else if (a == "--gpu-ms" && hasValue) {
            o.gpuMs = std::atof(argv[++i]);
        } else if (a == "--warmup" && hasValue) {
            o.warmup = std::atof(argv[++i]);
        } else if (a == "--runtime" && hasValue) {
            o.runtime = argv[++i];
        } else if (a == "--out" && hasValue) {
            o.out = argv[++i];
        } else {
            std::printf("unknown or incomplete argument: %s\n", a.c_str());
            return false;
        }
    }
    return o.seconds > 0.0;
}

char const* ResultName(XrInstance instance, XrResult r) {
    static char text[XR_MAX_RESULT_STRING_SIZE];
    if (instance == XR_NULL_HANDLE || XR_FAILED(xrResultToString(instance, r, text))) {
        std::snprintf(text, sizeof(text), "%d", static_cast<int>(r));
    }
    return text;
}

// The GPU load: a full-screen triangle whose pixel shader runs a loop `iterations` times.
char const kShader[] = R"(
cbuffer Load : register(b0) { uint iterations; float seed; float2 pad; };
float4 Vs(uint id : SV_VertexID) : SV_Position {
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 Ps(float4 p : SV_Position) : SV_Target {
    float v = frac(p.x * 0.0013 + p.y * 0.0007 + seed);
    [loop] for (uint i = 0; i < iterations; ++i) { v = frac(sin(v * 12.9898 + 78.233) * 43758.5453); }
    return float4(v * 0.2, 0.1, 0.15, 1);
}
)";

struct Gpu {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11RasterizerState> scissored;
    // Timestamp ring: a frame's GPU time is read a few frames later.
    struct Slot {
        ComPtr<ID3D11Query> disjoint, begin, end;
        long long frame = -1;
    };
    std::array<Slot, 6> slots;
};

bool CompileShaders(Gpu& g) {
    ComPtr<ID3DBlob> vs, ps, errors;
    if (FAILED(D3DCompile(kShader, sizeof(kShader) - 1, "pace", nullptr, nullptr, "Vs", "vs_5_0", 0, 0, vs.GetAddressOf(),
            errors.ReleaseAndGetAddressOf())) ||
        FAILED(D3DCompile(kShader, sizeof(kShader) - 1, "pace", nullptr, nullptr, "Ps", "ps_5_0", 0, 0, ps.GetAddressOf(),
            errors.ReleaseAndGetAddressOf()))) {
        std::printf("shader: %s\n", errors ? static_cast<char const*>(errors->GetBufferPointer()) : "compile failed");
        return false;
    }
    g.device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, g.vs.GetAddressOf());
    g.device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, g.ps.GetAddressOf());
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = 16;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    g.device->CreateBuffer(&bd, nullptr, g.constants.GetAddressOf());
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable = TRUE;
    g.device->CreateRasterizerState(&rd, g.scissored.GetAddressOf());
    for (auto& s : g.slots) {
        D3D11_QUERY_DESC qd{D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
        g.device->CreateQuery(&qd, s.disjoint.GetAddressOf());
        qd.Query = D3D11_QUERY_TIMESTAMP;
        g.device->CreateQuery(&qd, s.begin.GetAddressOf());
        g.device->CreateQuery(&qd, s.end.GetAddressOf());
    }
    return g.vs && g.ps && g.constants;
}

constexpr std::uint32_t kStrips = 48;  // draws an eye

struct Eye {
    XrSwapchain swapchain = XR_NULL_HANDLE;
    std::uint32_t width = 0, height = 0;
    std::vector<ComPtr<ID3D11RenderTargetView>> targets;
};

struct Frame {
    double t = 0;            // xrEndFrame's return, seconds since the probe's start
    double intervalMs = 0;   // from the previous xrEndFrame's return
    double waitMs = 0, beginMs = 0, cpuMs = 0, renderMs = 0, endMs = 0;
    double periodMs = 0;     // the period xrWaitFrame handed out
    double displayStepMs = 0;  // predictedDisplayTime minus the previous one
    double gpuMs = -1;       // from the GPU's timestamps (-1 when not read)
    std::uint32_t iterations = 0;
    double headYawDeg = 0;   // the left view's yaw from xrLocateViews: whether the runtime's head moves (research/125)
    bool shouldRender = true;
    bool counted = false;    // after the warmup
};

double Percentile(std::vector<double> v, double p) {
    if (v.empty()) {
        return 0.0;
    }
    std::sort(v.begin(), v.end());
    double const at = p * static_cast<double>(v.size() - 1);
    std::size_t const lo = static_cast<std::size_t>(at);
    std::size_t const hi = std::min(lo + 1, v.size() - 1);
    return v[lo] + (v[hi] - v[lo]) * (at - static_cast<double>(lo));
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    if (!Parse(argc, argv, o)) {
        std::printf("usage: mevr-pace-probe [--seconds s] [--cpu-ms ms] [--gpu-ms ms] [--warmup s] [--runtime json] [--out prefix]\n");
        return 2;
    }
    if (!o.runtime.empty()) {
        _putenv_s("XR_RUNTIME_JSON", o.runtime.c_str());
    }
    double const idleAtStart = IdleSeconds();

    char const* extensions[] = {XR_KHR_D3D11_ENABLE_EXTENSION_NAME};
    XrInstanceCreateInfo ici{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy_s(ici.applicationInfo.applicationName, "MEVR pace probe");
    ici.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    ici.enabledExtensionCount = 1;
    ici.enabledExtensionNames = extensions;
    XrInstance instance = XR_NULL_HANDLE;
    XrResult r = xrCreateInstance(&ici, &instance);
    if (XR_FAILED(r)) {
        std::printf("RESULT pace-probe: xrCreateInstance failed (%d)\n", static_cast<int>(r));
        return 1;
    }
    XrInstanceProperties ip{XR_TYPE_INSTANCE_PROPERTIES};
    xrGetInstanceProperties(instance, &ip);
    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO};
    sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    r = xrGetSystem(instance, &sgi, &system);
    if (XR_FAILED(r)) {
        std::printf("RESULT pace-probe: xrGetSystem failed (%s)\n", ResultName(instance, r));
        xrDestroyInstance(instance);
        return 1;
    }
    XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES};
    xrGetSystemProperties(instance, system, &sp);
    std::uint32_t viewCount = 0;
    xrEnumerateViewConfigurationViews(instance, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &viewCount, nullptr);
    std::vector<XrViewConfigurationView> configViews(viewCount, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    xrEnumerateViewConfigurationViews(instance, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, viewCount, &viewCount,
        configViews.data());
    if (viewCount != 2) {
        std::printf("RESULT pace-probe: %u views, not a stereo headset\n", viewCount);
        xrDestroyInstance(instance);
        return 1;
    }
    std::printf("runtime %s %u.%u.%u, system '%s', eye %ux%u\n", ip.runtimeName, XR_VERSION_MAJOR(ip.runtimeVersion),
        XR_VERSION_MINOR(ip.runtimeVersion), XR_VERSION_PATCH(ip.runtimeVersion), sp.systemName,
        configViews[0].recommendedImageRectWidth, configViews[0].recommendedImageRectHeight);

    PFN_xrGetD3D11GraphicsRequirementsKHR requirements = nullptr;
    xrGetInstanceProcAddr(instance, "xrGetD3D11GraphicsRequirementsKHR", reinterpret_cast<PFN_xrVoidFunction*>(&requirements));
    XrGraphicsRequirementsD3D11KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
    if (requirements == nullptr || XR_FAILED(requirements(instance, system, &req))) {
        std::printf("RESULT pace-probe: no D3D11 requirements\n");
        xrDestroyInstance(instance);
        return 1;
    }
    ComPtr<IDXGIFactory1> factory;
    CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory && factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 desc{};
        adapter->GetDesc1(&desc);
        if (std::memcmp(&desc.AdapterLuid, &req.adapterLuid, sizeof(LUID)) == 0) {
            break;
        }
    }
    Gpu gpu;
    D3D_FEATURE_LEVEL const levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    if (FAILED(D3D11CreateDevice(adapter.Get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
            D3D11_SDK_VERSION, gpu.device.GetAddressOf(), nullptr, gpu.context.GetAddressOf())) ||
        !CompileShaders(gpu)) {
        std::printf("RESULT pace-probe: no D3D11 device or shaders\n");
        xrDestroyInstance(instance);
        return 1;
    }

    XrGraphicsBindingD3D11KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};
    binding.device = gpu.device.Get();
    XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
    sci.next = &binding;
    sci.systemId = system;
    XrSession session = XR_NULL_HANDLE;
    r = xrCreateSession(instance, &sci, &session);
    if (XR_FAILED(r)) {
        std::printf("RESULT pace-probe: xrCreateSession failed (%s)\n", ResultName(instance, r));
        xrDestroyInstance(instance);
        return 1;
    }
    XrReferenceSpaceCreateInfo rsci{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    rsci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    rsci.poseInReferenceSpace.orientation.w = 1.0f;
    XrSpace space = XR_NULL_HANDLE;
    xrCreateReferenceSpace(session, &rsci, &space);

    std::array<Eye, 2> eyes;
    for (std::uint32_t e = 0; e < 2; ++e) {
        Eye& eye = eyes[e];
        eye.width = configViews[e].recommendedImageRectWidth;
        eye.height = configViews[e].recommendedImageRectHeight;
        XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        info.format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        info.sampleCount = 1;
        info.width = eye.width;
        info.height = eye.height;
        info.faceCount = info.arraySize = info.mipCount = 1;
        r = xrCreateSwapchain(session, &info, &eye.swapchain);
        if (XR_FAILED(r)) {
            std::printf("RESULT pace-probe: xrCreateSwapchain failed (%s)\n", ResultName(instance, r));
            return 1;
        }
        std::uint32_t count = 0;
        xrEnumerateSwapchainImages(eye.swapchain, 0, &count, nullptr);
        std::vector<XrSwapchainImageD3D11KHR> images(count, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
        xrEnumerateSwapchainImages(eye.swapchain, count, &count, reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data()));
        for (auto const& image : images) {
            D3D11_RENDER_TARGET_VIEW_DESC rtv{};
            rtv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            rtv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
            ComPtr<ID3D11RenderTargetView> target;
            gpu.device->CreateRenderTargetView(image.texture, &rtv, target.GetAddressOf());
            eye.targets.push_back(target);
        }
    }

    std::vector<Frame> frames;
    frames.reserve(static_cast<std::size_t>((o.seconds + o.warmup) * 150.0) + 64);
    double const start = Now();
    double lastEnd = 0.0;
    XrTime lastDisplayTime = 0;
    double iterations = 64.0;
    bool running = false, quit = false, exitRequested = false;
    std::string endedBy = "time";
    while (!quit) {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(instance, &event) == XR_SUCCESS) {
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                auto const& changed = *reinterpret_cast<XrEventDataSessionStateChanged const*>(&event);
                if (changed.state == XR_SESSION_STATE_READY) {
                    XrSessionBeginInfo sbi{XR_TYPE_SESSION_BEGIN_INFO};
                    sbi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    running = XR_SUCCEEDED(xrBeginSession(session, &sbi));
                } else if (changed.state == XR_SESSION_STATE_STOPPING) {
                    xrEndSession(session);
                    running = false;
                    if (!exitRequested) {
                        endedBy = "the runtime stopped the session";
                    }
                } else if (changed.state == XR_SESSION_STATE_EXITING || changed.state == XR_SESSION_STATE_LOSS_PENDING) {
                    quit = true;
                }
            } else if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
                quit = true;
                endedBy = "instance loss";
            }
            event = {XR_TYPE_EVENT_DATA_BUFFER};
        }
        if (!running) {
            if (Now() - start > o.seconds + o.warmup + 30.0) {
                endedBy = "the session never ran";
                break;
            }
            Sleep(10);
            continue;
        }
        if (!exitRequested && Now() - start > o.seconds + o.warmup + 2.0 && frames.size() > 0 &&
            frames.back().t > o.seconds + o.warmup) {
            xrRequestExitSession(session);
            exitRequested = true;
        }

        Frame f;
        f.iterations = static_cast<std::uint32_t>(iterations);
        XrFrameState state{XR_TYPE_FRAME_STATE};
        double t0 = Now();
        r = xrWaitFrame(session, nullptr, &state);
        double t1 = Now();
        if (XR_FAILED(r)) {
            endedBy = std::string("xrWaitFrame ") + ResultName(instance, r);
            break;
        }
        f.waitMs = (t1 - t0) * 1000.0;
        f.periodMs = static_cast<double>(state.predictedDisplayPeriod) / 1.0e6;
        f.displayStepMs = lastDisplayTime ? static_cast<double>(state.predictedDisplayTime - lastDisplayTime) / 1.0e6 : 0.0;
        lastDisplayTime = state.predictedDisplayTime;
        f.shouldRender = state.shouldRender == XR_TRUE;
        xrBeginFrame(session, nullptr);
        double t2 = Now();
        f.beginMs = (t2 - t1) * 1000.0;
        while (Now() - t2 < o.cpuMs / 1000.0) {
            YieldProcessor();
        }
        double t3 = Now();
        f.cpuMs = (t3 - t2) * 1000.0;

        XrViewLocateInfo vli{XR_TYPE_VIEW_LOCATE_INFO};
        vli.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        vli.displayTime = state.predictedDisplayTime;
        vli.space = space;
        XrViewState vs{XR_TYPE_VIEW_STATE};
        std::array<XrView, 2> views{{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}};
        std::uint32_t located = 0;
        xrLocateViews(session, &vli, &vs, 2, &located, views.data());
        {
            XrQuaternionf const& q = views[0].pose.orientation;
            f.headYawDeg = std::atan2(2.0 * (q.w * q.y + q.x * q.z), 1.0 - 2.0 * (q.x * q.x + q.y * q.y)) * 57.29577951308232;
        }
        std::array<XrCompositionLayerProjectionView, 2> projection{
            {{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}, {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}}};

        long long const index = static_cast<long long>(frames.size());
        Gpu::Slot& slot = gpu.slots[static_cast<std::size_t>(index) % gpu.slots.size()];
        // Read the slot's previous frame before reusing it.
        if (slot.frame >= 0) {
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
            UINT64 b = 0, e = 0;
            if (gpu.context->GetData(slot.disjoint.Get(), &dj, sizeof(dj), 0) == S_OK &&
                gpu.context->GetData(slot.begin.Get(), &b, sizeof(b), 0) == S_OK &&
                gpu.context->GetData(slot.end.Get(), &e, sizeof(e), 0) == S_OK && !dj.Disjoint && dj.Frequency) {
                double const ms = static_cast<double>(e - b) * 1000.0 / static_cast<double>(dj.Frequency);
                Frame& measured = frames[static_cast<std::size_t>(slot.frame)];
                measured.gpuMs = ms;
                if (ms > 0.05 && o.gpuMs > 0.0) {
                    // The count that frame ran with, scaled to the target: the reading is frames old, so scaling the
                    // current count again compounded every stale reading (the loop count ran to 388,711, 2026-12-07).
                    double const wanted = static_cast<double>(measured.iterations) * o.gpuMs / ms;
                    double const step = std::clamp(wanted / iterations, 0.9, 1.1);
                    iterations = std::clamp(iterations * step, 1.0, 50000.0);
                }
            }
        }
        if (f.shouldRender) {
            slot.frame = index;
            gpu.context->Begin(slot.disjoint.Get());
            gpu.context->End(slot.begin.Get());
            struct {
                std::uint32_t iterations;
                float seed;
                float pad[2];
            } load{o.gpuMs > 0.0 ? f.iterations : 0u, static_cast<float>(index % 97) * 0.01f, {0, 0}};
            gpu.context->UpdateSubresource(gpu.constants.Get(), 0, nullptr, &load, 0, 0);
            for (std::uint32_t e = 0; e < 2; ++e) {
                Eye& eye = eyes[e];
                std::uint32_t image = 0;
                xrAcquireSwapchainImage(eye.swapchain, nullptr, &image);
                XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                wi.timeout = XR_INFINITE_DURATION;
                xrWaitSwapchainImage(eye.swapchain, &wi);
                ID3D11RenderTargetView* target = eye.targets[image].Get();
                D3D11_VIEWPORT vp{0, 0, static_cast<float>(eye.width), static_cast<float>(eye.height), 0, 1};
                gpu.context->OMSetRenderTargets(1, &target, nullptr);
                gpu.context->RSSetViewports(1, &vp);
                gpu.context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                gpu.context->VSSetShader(gpu.vs.Get(), nullptr, 0);
                gpu.context->PSSetShader(gpu.ps.Get(), nullptr, 0);
                ID3D11Buffer* cb = gpu.constants.Get();
                gpu.context->PSSetConstantBuffers(0, 1, &cb);
                gpu.context->RSSetState(gpu.scissored.Get());
                // The load as many short draws (horizontal strips), as a game's frame is: one long draw an eye stalled
                // SteamVR's compositor for seconds on every driver (research/125, 2026-12-07).
                for (std::uint32_t s = 0; s < kStrips; ++s) {
                    D3D11_RECT strip{0, static_cast<LONG>(eye.height * s / kStrips), static_cast<LONG>(eye.width),
                        static_cast<LONG>(eye.height * (s + 1) / kStrips)};
                    gpu.context->RSSetScissorRects(1, &strip);
                    gpu.context->Draw(3, 0);
                }
                xrReleaseSwapchainImage(eye.swapchain, nullptr);
                projection[e].pose = views[e].pose;
                projection[e].fov = views[e].fov;
                projection[e].subImage.swapchain = eye.swapchain;
                projection[e].subImage.imageRect = {{0, 0}, {static_cast<std::int32_t>(eye.width), static_cast<std::int32_t>(eye.height)}};
            }
            gpu.context->End(slot.end.Get());
            gpu.context->End(slot.disjoint.Get());
            gpu.context->Flush();  // the frame's work goes to the GPU before xrEndFrame, as an engine's present sends it
        }
        double t4 = Now();
        f.renderMs = (t4 - t3) * 1000.0;

        XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        layer.space = space;
        layer.viewCount = 2;
        layer.views = projection.data();
        XrCompositionLayerBaseHeader const* layers[] = {reinterpret_cast<XrCompositionLayerBaseHeader const*>(&layer)};
        XrFrameEndInfo fei{XR_TYPE_FRAME_END_INFO};
        fei.displayTime = state.predictedDisplayTime;
        fei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        fei.layerCount = f.shouldRender ? 1u : 0u;
        fei.layers = layers;
        r = xrEndFrame(session, &fei);
        double t5 = Now();
        if (XR_FAILED(r)) {
            endedBy = std::string("xrEndFrame ") + ResultName(instance, r);
            break;
        }
        f.endMs = (t5 - t4) * 1000.0;
        f.t = t5 - start;
        f.intervalMs = lastEnd > 0.0 ? (t5 - lastEnd) * 1000.0 : 0.0;
        lastEnd = t5;
        f.counted = f.t > o.warmup && f.t <= o.warmup + o.seconds && f.intervalMs > 0.0;
        frames.push_back(f);
    }
    double const idleAtEnd = IdleSeconds();
    if (HRESULT const removed = gpu.device->GetDeviceRemovedReason(); FAILED(removed)) {
        endedBy += " (the D3D11 device was removed: 0x" + std::to_string(static_cast<unsigned long>(removed)) + ")";
    }
    for (auto& eye : eyes) {
        if (eye.swapchain) {
            xrDestroySwapchain(eye.swapchain);
        }
    }
    if (space) {
        xrDestroySpace(space);
    }
    xrDestroySession(session);
    xrDestroyInstance(instance);

    std::vector<double> interval, wait, end, period, gpuMs, display;
    std::size_t over = 0;
    double yawMin = 1e9, yawMax = -1e9;
    for (Frame const& f : frames) {
        if (!f.counted) {
            continue;
        }
        yawMin = std::min(yawMin, f.headYawDeg);
        yawMax = std::max(yawMax, f.headYawDeg);
        interval.push_back(f.intervalMs);
        wait.push_back(f.waitMs);
        end.push_back(f.endMs);
        period.push_back(f.periodMs);
        display.push_back(f.displayStepMs);
        if (f.gpuMs >= 0.0) {
            gpuMs.push_back(f.gpuMs);
        }
    }
    double const periodMedian = Percentile(period, 0.5);
    for (double i : interval) {
        if (periodMedian > 0.0 && i > 1.5 * periodMedian) {
            ++over;
        }
    }
    double const overShare = interval.empty() ? 0.0 : 100.0 * static_cast<double>(over) / static_cast<double>(interval.size());
    if (!o.out.empty()) {
        if (FILE* csv = std::fopen((o.out + "-frames.csv").c_str(), "w")) {
            std::fprintf(csv, "t,interval_ms,wait_ms,begin_ms,cpu_ms,render_ms,end_ms,period_ms,display_step_ms,gpu_ms,iterations,should_render,counted,head_yaw_deg\n");
            for (Frame const& f : frames) {
                std::fprintf(csv, "%.6f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%d,%d,%.3f\n", f.t, f.intervalMs, f.waitMs, f.beginMs,
                    f.cpuMs, f.renderMs, f.endMs, f.periodMs, f.displayStepMs, f.gpuMs, f.iterations, f.shouldRender ? 1 : 0,
                    f.counted ? 1 : 0, f.headYawDeg);
            }
            std::fclose(csv);
        }
        if (FILE* json = std::fopen((o.out + "-summary.json").c_str(), "w")) {
            std::fprintf(json,
                "{\n  \"runtime\": \"%s\",\n  \"system\": \"%s\",\n  \"eye\": [%u, %u],\n  \"seconds\": %.1f,\n  \"cpuMs\": %.2f,\n"
                "  \"gpuMsTarget\": %.2f,\n  \"frames\": %zu,\n  \"intervalMs\": {\"median\": %.3f, \"p90\": %.3f, \"p99\": %.3f, "
                "\"max\": %.3f},\n  \"overOneAndHalfPeriodsPct\": %.2f,\n  \"waitMs\": {\"median\": %.3f, \"p90\": %.3f},\n"
                "  \"endMs\": {\"median\": %.3f, \"p90\": %.3f},\n  \"periodMs\": %.3f,\n  \"displayStepMs\": {\"median\": %.3f, "
                "\"p90\": %.3f},\n  \"gpuMs\": {\"median\": %.3f, \"p90\": %.3f},\n  \"idleSeconds\": [%.0f, %.0f],\n"
                "  \"endedBy\": \"%s\"\n}\n",
                ip.runtimeName, sp.systemName, eyes[0].width, eyes[0].height, o.seconds, o.cpuMs, o.gpuMs, interval.size(),
                Percentile(interval, 0.5), Percentile(interval, 0.9), Percentile(interval, 0.99),
                interval.empty() ? 0.0 : *std::max_element(interval.begin(), interval.end()), overShare, Percentile(wait, 0.5),
                Percentile(wait, 0.9), Percentile(end, 0.5), Percentile(end, 0.9), periodMedian, Percentile(display, 0.5),
                Percentile(display, 0.9), Percentile(gpuMs, 0.5), Percentile(gpuMs, 0.9), idleAtStart, idleAtEnd,
                endedBy.c_str());
            std::fclose(json);
        }
    }
    double const median = Percentile(interval, 0.5);
    std::printf("RESULT pace-probe: '%s' %zu frames, interval median %.2f ms (%.1f fps) p90 %.2f p99 %.2f, over 1.5 periods "
                "%.1f%%, xrWaitFrame median %.2f ms, xrEndFrame median %.2f ms, period %.2f ms, gpu median %.2f ms (target %.1f), "
                "cpu %.1f ms, head yaw %.1f..%.1f deg, idle %.0f-%.0f s, ended by %s\n",
        sp.systemName, interval.size(), median, median > 0.0 ? 1000.0 / median : 0.0, Percentile(interval, 0.9),
        Percentile(interval, 0.99), overShare, Percentile(wait, 0.5), Percentile(end, 0.5), periodMedian, Percentile(gpuMs, 0.5),
        o.gpuMs, o.cpuMs, interval.empty() ? 0.0 : yawMin, interval.empty() ? 0.0 : yawMax, idleAtStart, idleAtEnd,
        endedBy.c_str());
    return interval.empty() ? 1 : 0;
}
