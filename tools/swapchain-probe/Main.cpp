// SPDX-License-Identifier: MIT
// How many swapchains the active OpenXR runtime lets one session hold (XR_ERROR_LIMIT_REACHED: SteamVR refused the sights',
// the calibration's and a dozen other overlays' swapchains in the user's session, 2026-11-06; research/21 section 18). A
// session of its own on a D3D11 device, then swapchains of each size until the runtime refuses one (or `cap`), then all
// destroyed: whether the limit is a count (the same for every size) or memory, and whether a destroyed one is given back.
//
//   mevr-swapchain-probe [cap]   (default 200)
//
//   mevr-swapchain-probe frames [seconds] [depth|nodepth] [views|window] [steady|toggle|bursts] [dlss]
//   (default 12 depth views steady, no DLSS; `dlss` needs a tree configured with MEVR_NGX_SDK: DLSS Super Resolution runs on
//   the session's device from the first second, its output copied into the eyes, as the ME2 host's did)
//
// `frames` (research/78 "Broken on Quest 3 through Virtual Desktop"): a session that submits frames shaped like the ME2
// host's: two 2688x1512 eye swapchains (Halcyon's full-size eyes) and, with `depth`, the depth layer's D32 two-slice
// swapchain chained to each view (XR_KHR_composition_layer_depth: depth 0..1, near 0.1 m, far 10000 m). `window` declares
// one symmetric field of view for both eyes (the widest of the runtime's angles), as the host's mode 1 does; `views` the
// runtime's own. Every second a 64x64 swapchain is made and destroyed: a refusal says the runtime's session broke, and when.
//
// It starts a session like any VR app: run it with the game closed (on the fake headset, tools/fake-headset.ps1 -On).

#define XR_USE_GRAPHICS_API_D3D11
#define XR_USE_PLATFORM_WIN32
#include <Windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(MEVR_PROBE_DLSS)
#include "core/d3d11/StereoDlss.hpp"
#include <exception>
#include <filesystem>
#endif

namespace {

using Microsoft::WRL::ComPtr;

#if defined(MEVR_PROBE_DLSS)
ComPtr<ID3D11ShaderResourceView> Texture(ID3D11Device* device, UINT w, UINT h, DXGI_FORMAT format, UINT stride, void const* pixels) {
    D3D11_TEXTURE2D_DESC t{};
    t.Width = w;
    t.Height = h;
    t.ArraySize = t.MipLevels = t.SampleDesc.Count = 1;
    t.Format = format;
    t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{pixels, w * stride, 0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    if (FAILED(device->CreateTexture2D(&t, &data, texture.GetAddressOf())) ||
        FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()))) {
        return nullptr;
    }
    return view;
}

// DLSS Super Resolution on the session's own device, as the ME2 host ran it on the owner's settings the evening Virtual
// Desktop broke (research/78): 3488x1960 to 5232x2944 per eye, Quality, both eyes every frame, NVIDIA's runtime from
// %LOCALAPPDATA%\MEVR\ngx. Opened a second into the frames, so its setup stalls the frame loop as the game's did.
struct Sr {
    mevr::dlss::Stereo stereo;
    ComPtr<ID3D11ShaderResourceView> colour, depth, motion;
    bool open = false;
    unsigned evaluated = 0;

    bool Open(ID3D11Device* device) {
        mevr::dlss::Grid const grid{3488, 1960, 5232, 2944, false, mevr::dlss::Quality::Quality};
        wchar_t local[MAX_PATH]{};
        GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
        std::filesystem::path const runtime = std::filesystem::path(local) / L"MEVR" / L"ngx";
        ULONGLONG const start = GetTickCount64();
        try {
            stereo.Open(device, grid, runtime, std::filesystem::temp_directory_path() / L"MEVR-swapchain-probe-ngx");
        } catch (std::exception const& error) {
            std::printf("  DLSS refused: %s\n", error.what());
            return false;
        }
        UINT const n = grid.width * grid.height;
        std::vector<std::uint32_t> pixels(n);
        for (UINT k = 0; k < n; ++k) {
            UINT const x = k % grid.width, y = k / grid.width;
            pixels[k] = 0xff000000u | (((x / 23 ^ y / 17) & 1) ? 0x00a08060u : 0x00403020u);
        }
        std::vector<float> z(static_cast<std::size_t>(n) * 2, 0.5f), mv(static_cast<std::size_t>(n) * 4, 0.0f);
        colour = Texture(device, grid.width, grid.height, DXGI_FORMAT_R8G8B8A8_UNORM, 4, pixels.data());
        depth = Texture(device, grid.width, grid.height, DXGI_FORMAT_R32G32_FLOAT, 8, z.data());
        motion = Texture(device, grid.width, grid.height, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, mv.data());
        if (!colour || !depth || !motion) {
            std::printf("  DLSS's input textures could not be made\n");
            return false;
        }
        auto const recommended = stereo.RecommendedInput();
        std::printf("  DLSS open after %.0f ms: 3488x1960 to 5232x2944 per eye (driver recommends %ux%u)\n",
            static_cast<double>(GetTickCount64() - start), recommended[0], recommended[1]);
        open = true;
        return true;
    }

    std::array<ID3D11Texture2D*, 2> Evaluate() {
        if (!open) {
            return {};
        }
        std::array<mevr::dlss::Input, 2> pair{};
        for (int e = 0; e < 2; ++e) {
            pair[e] = {colour.Get(), depth.Get(), motion.Get(), {}};
            pair[e].forwardUv = {e ? 0.39f : 0.61f, 0.45f};
        }
        try {
            auto const out = stereo.Evaluate(pair, evaluated == 0);
            ++evaluated;
            return out;
        } catch (std::exception const& error) {
            std::printf("  DLSS evaluation failed after %u frames: %s (off from here)\n", evaluated, error.what());
            open = false;
            return {};
        }
    }
};
#endif

char const* ResultName(XrInstance instance, XrResult r) {
    static char text[XR_MAX_RESULT_STRING_SIZE];
    if (instance == XR_NULL_HANDLE || XR_FAILED(xrResultToString(instance, r, text))) {
        std::snprintf(text, sizeof(text), "%d", static_cast<int>(r));
    }
    return text;
}

// Swapchains of `size` until the runtime refuses one or `cap` exist; returns how many it made (and destroys them).
int Fill(XrInstance instance, XrSession session, std::int64_t format, std::uint32_t size, int cap, XrResult& refusal) {
    std::vector<XrSwapchain> made;
    refusal = XR_SUCCESS;
    for (int i = 0; i < cap; ++i) {
        XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        info.format = format;
        info.sampleCount = 1;
        info.width = size;
        info.height = size;
        info.faceCount = 1;
        info.arraySize = 1;
        info.mipCount = 1;
        XrSwapchain chain = XR_NULL_HANDLE;
        XrResult const r = xrCreateSwapchain(session, &info, &chain);
        if (XR_FAILED(r)) {
            refusal = r;
            break;
        }
        made.push_back(chain);
    }
    int const count = static_cast<int>(made.size());
    // A destroyed one given back: free one, make one.
    if (refusal != XR_SUCCESS && !made.empty()) {
        xrDestroySwapchain(made.back());
        made.pop_back();
        XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        info.format = format;
        info.sampleCount = 1;
        info.width = info.height = size;
        info.faceCount = info.arraySize = info.mipCount = 1;
        XrSwapchain again = XR_NULL_HANDLE;
        XrResult const r = xrCreateSwapchain(session, &info, &again);
        std::printf("    after destroying one, another %s (%s)\n", XR_SUCCEEDED(r) ? "was made" : "was refused", ResultName(instance, r));
        if (XR_SUCCEEDED(r)) {
            made.push_back(again);
        }
    }
    for (XrSwapchain chain : made) {
        xrDestroySwapchain(chain);
    }
    return count;
}

struct Chain {
    XrSwapchain handle = XR_NULL_HANDLE;
    std::vector<ID3D11Texture2D*> images;
};

bool MakeChain(XrInstance instance, XrSession session, std::int64_t format, std::uint32_t arraySize, XrSwapchainUsageFlags usage,
    char const* what, Chain& chain) {
    XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    info.usageFlags = usage;
    info.format = format;
    info.sampleCount = 1;
    info.width = 2688;
    info.height = 1512;
    info.faceCount = 1;
    info.arraySize = arraySize;
    info.mipCount = 1;
    XrResult const r = xrCreateSwapchain(session, &info, &chain.handle);
    if (XR_FAILED(r)) {
        std::printf("  %s swapchain refused (%s)\n", what, ResultName(instance, r));
        return false;
    }
    std::uint32_t count = 0;
    xrEnumerateSwapchainImages(chain.handle, 0, &count, nullptr);
    std::vector<XrSwapchainImageD3D11KHR> images(count, {XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
    xrEnumerateSwapchainImages(chain.handle, count, &count, reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data()));
    for (auto const& image : images) {
        chain.images.push_back(image.texture);
    }
    return true;
}

std::uint32_t Acquire(XrSwapchain chain) {
    std::uint32_t index = 0;
    XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    xrAcquireSwapchainImage(chain, &acquire, &index);
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout = XR_INFINITE_DURATION;
    xrWaitSwapchainImage(chain, &wait);
    return index;
}

void Release(XrSwapchain chain) {
    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xrReleaseSwapchainImage(chain, &release);
}

double Since(ULONGLONG start) {
    return static_cast<double>(GetTickCount64() - start) / 1000.0;
}

// pattern: 0 depth on every frame, 1 every second frame (the host's held pairs), 2 bursts (45 frames with, 10 without).
int Frames(XrInstance instance, XrSession session, ID3D11Device* device, int seconds, bool depth, bool window, int pattern,
           bool dlss) {
#if defined(MEVR_PROBE_DLSS)
    Sr sr;
#else
    (void)dlss;
#endif
    XrSessionState state = XR_SESSION_STATE_UNKNOWN;
    auto poll = [&] {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(instance, &event) == XR_SUCCESS) {
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                state = reinterpret_cast<XrEventDataSessionStateChanged const&>(event).state;
            }
            event = {XR_TYPE_EVENT_DATA_BUFFER};
        }
    };
    ULONGLONG const readyBy = GetTickCount64() + 10000;
    while (state != XR_SESSION_STATE_READY && GetTickCount64() < readyBy) {
        poll();
        Sleep(10);
    }
    if (state != XR_SESSION_STATE_READY) {
        std::printf("  the session never became ready (state %d)\n", static_cast<int>(state));
        return 1;
    }
    XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
    begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    XrResult r = xrBeginSession(session, &begin);
    if (XR_FAILED(r)) {
        std::printf("  xrBeginSession failed (%s)\n", ResultName(instance, r));
        return 1;
    }
    XrReferenceSpaceCreateInfo spaceInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    spaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    spaceInfo.poseInReferenceSpace.orientation.w = 1.0f;
    XrSpace space = XR_NULL_HANDLE;
    xrCreateReferenceSpace(session, &spaceInfo, &space);

    Chain eyes[2];
    Chain depthChain;
    for (Chain& eye : eyes) {
        if (!MakeChain(instance, session, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 1,
                XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT, "eye", eye)) {
            return 1;
        }
    }
    if (depth && !MakeChain(instance, session, DXGI_FORMAT_D32_FLOAT, 2, XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, "depth",
                     depthChain)) {
        return 1;
    }
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());

    ULONGLONG const start = GetTickCount64();
    ULONGLONG nextCheck = start + 1000;
    unsigned frames = 0;
    unsigned endFailures = 0;
    double brokeAt = -1.0;
    while (GetTickCount64() - start < static_cast<ULONGLONG>(seconds) * 1000) {
        poll();
        if (state == XR_SESSION_STATE_STOPPING || state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) {
            std::printf("  session state %d at %.1f s: stopped\n", static_cast<int>(state), Since(start));
            break;
        }
        XrFrameWaitInfo waitInfo{XR_TYPE_FRAME_WAIT_INFO};
        XrFrameState frame{XR_TYPE_FRAME_STATE};
        r = xrWaitFrame(session, &waitInfo, &frame);
        if (XR_FAILED(r)) {
            std::printf("  xrWaitFrame failed at %.1f s (%s)\n", Since(start), ResultName(instance, r));
            break;
        }
        XrFrameBeginInfo beginInfo{XR_TYPE_FRAME_BEGIN_INFO};
        xrBeginFrame(session, &beginInfo);
        XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
        locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        locate.displayTime = frame.predictedDisplayTime;
        locate.space = space;
        XrViewState viewState{XR_TYPE_VIEW_STATE};
        XrView views[2]{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
        std::uint32_t viewCount = 0;
        xrLocateViews(session, &locate, &viewState, 2, &viewCount, views);
        if (window) {
            // One symmetric window for both eyes, the widest of the runtime's angles (the host's mode 1).
            float h = 0.0f;
            float v = 0.0f;
            for (XrView const& view : views) {
                h = std::max({h, -view.fov.angleLeft, view.fov.angleRight});
                v = std::max({v, view.fov.angleUp, -view.fov.angleDown});
            }
            for (XrView& view : views) {
                view.fov = {-h, h, v, -v};
            }
        }

        XrCompositionLayerProjectionView projected[2]{{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},
            {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
        XrCompositionLayerDepthInfoKHR depthInfo[2]{{XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR}, {XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR}};
        bool const depthNow = depth && (pattern == 0 || (pattern == 1 && frames % 2 == 0) || (pattern == 2 && frames % 55 < 45));
        if (depthNow) {
            std::uint32_t const index = Acquire(depthChain.handle);
            for (UINT slice = 0; slice < 2 && index < depthChain.images.size(); ++slice) {
                D3D11_DEPTH_STENCIL_VIEW_DESC dsv{};
                dsv.Format = DXGI_FORMAT_D32_FLOAT;
                dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
                dsv.Texture2DArray.FirstArraySlice = slice;
                dsv.Texture2DArray.ArraySize = 1;
                ComPtr<ID3D11DepthStencilView> view;
                if (SUCCEEDED(device->CreateDepthStencilView(depthChain.images[index], &dsv, view.GetAddressOf()))) {
                    context->ClearDepthStencilView(view.Get(), D3D11_CLEAR_DEPTH, 0.5f, 0);
                }
            }
            Release(depthChain.handle);
        }
        std::array<ID3D11Texture2D*, 2> srOut{};
#if defined(MEVR_PROBE_DLSS)
        if (dlss && frames == 90 && !sr.open) {
            sr.Open(device);
        }
        srOut = sr.Evaluate();
#endif
        for (int e = 0; e < 2; ++e) {
            std::uint32_t const index = Acquire(eyes[e].handle);
            if (index < eyes[e].images.size() && srOut[e] != nullptr) {
                D3D11_BOX const box{0, 0, 0, 2688, 1512, 1};   // DLSS's output (5232x2944) copied into the eye, as the host's eye copy
                context->CopySubresourceRegion(eyes[e].images[index], 0, 0, 0, 0, srOut[e], 0, &box);
            } else if (index < eyes[e].images.size()) {
                D3D11_RENDER_TARGET_VIEW_DESC rtv{};
                rtv.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
                rtv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                ComPtr<ID3D11RenderTargetView> view;
                if (SUCCEEDED(device->CreateRenderTargetView(eyes[e].images[index], &rtv, view.GetAddressOf()))) {
                    float const grey[4] = {0.2f, 0.2f, 0.25f, 1.0f};
                    context->ClearRenderTargetView(view.Get(), grey);
                }
            }
            Release(eyes[e].handle);
            projected[e].pose = views[e].pose;
            projected[e].fov = views[e].fov;
            projected[e].subImage = {eyes[e].handle, {{0, 0}, {2688, 1512}}, 0};
            if (depthNow) {
                depthInfo[e].subImage = {depthChain.handle, {{0, 0}, {2688, 1512}}, static_cast<std::uint32_t>(e)};
                depthInfo[e].minDepth = 0.0f;
                depthInfo[e].maxDepth = 1.0f;
                depthInfo[e].nearZ = 0.1f;
                depthInfo[e].farZ = 10000.0f;
                projected[e].next = &depthInfo[e];
            }
        }
        XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        layer.space = space;
        layer.viewCount = 2;
        layer.views = projected;
        XrCompositionLayerBaseHeader const* layers[] = {reinterpret_cast<XrCompositionLayerBaseHeader const*>(&layer)};
        XrFrameEndInfo endInfo{XR_TYPE_FRAME_END_INFO};
        endInfo.displayTime = frame.predictedDisplayTime;
        endInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        endInfo.layerCount = frame.shouldRender ? 1u : 0u;
        endInfo.layers = layers;
        r = xrEndFrame(session, &endInfo);
        if (r != XR_SUCCESS && ++endFailures <= 5) {
            std::printf("  xrEndFrame returned %s at %.1f s\n", ResultName(instance, r), Since(start));
        }
        ++frames;
        if (GetTickCount64() >= nextCheck) {
            nextCheck += 1000;
            XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
            info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
            info.format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            info.sampleCount = 1;
            info.width = info.height = 64;
            info.faceCount = info.arraySize = info.mipCount = 1;
            XrSwapchain check = XR_NULL_HANDLE;
            r = xrCreateSwapchain(session, &info, &check);
            if (XR_FAILED(r)) {
                if (brokeAt < 0.0) {
                    brokeAt = Since(start);
                    std::printf("  a 64x64 swapchain refused at %.1f s (%s): the runtime's session broke\n", brokeAt, ResultName(instance, r));
                }
            } else {
                xrDestroySwapchain(check);
            }
        }
    }
    std::printf("  %u frames in %.1f s, %u xrEndFrame results other than success; %s\n", frames, Since(start), endFailures,
        brokeAt < 0.0 ? "every second's check swapchain was made" : "the session broke");
#if defined(MEVR_PROBE_DLSS)
    if (dlss) {
        std::printf("  DLSS evaluated on %u frames\n", sr.evaluated);
    }
#endif
    for (Chain& eye : eyes) {
        xrDestroySwapchain(eye.handle);
    }
    if (depthChain.handle != XR_NULL_HANDLE) {
        xrDestroySwapchain(depthChain.handle);
    }
    xrDestroySpace(space);
    return brokeAt < 0.0 ? 0 : 2;
}

} // namespace

int main(int argc, char** argv) {
    bool const frames = argc > 1 && std::string(argv[1]) == "frames";
    int const cap = !frames && argc > 1 ? std::max(1, std::atoi(argv[1])) : 200;
    int const seconds = frames && argc > 2 ? std::max(1, std::atoi(argv[2])) : 12;
    bool const depth = !(frames && argc > 3 && std::string(argv[3]) == "nodepth");
    bool const window = frames && argc > 4 && std::string(argv[4]) == "window";
    std::string const patternWord = frames && argc > 5 ? argv[5] : "steady";
    int const pattern = patternWord == "toggle" ? 1 : patternWord == "bursts" ? 2 : 0;
    bool const dlss = frames && argc > 6 && std::string(argv[6]) == "dlss";
#if !defined(MEVR_PROBE_DLSS)
    if (dlss) {
        std::printf("this build has no DLSS: configure the tree with MEVR_NGX_SDK\n");
        return 1;
    }
#endif
    char const* extensions[] = {XR_KHR_D3D11_ENABLE_EXTENSION_NAME, XR_KHR_COMPOSITION_LAYER_DEPTH_EXTENSION_NAME};
    XrInstanceCreateInfo ici{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy_s(ici.applicationInfo.applicationName, "MEVR swapchain probe");
    ici.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    ici.enabledExtensionCount = frames && depth ? 2 : 1;
    ici.enabledExtensionNames = extensions;
    XrInstance instance = XR_NULL_HANDLE;
    XrResult r = xrCreateInstance(&ici, &instance);
    if (XR_FAILED(r)) {
        std::printf("xrCreateInstance failed (%d)\n", static_cast<int>(r));
        return 1;
    }
    XrInstanceProperties ip{XR_TYPE_INSTANCE_PROPERTIES};
    xrGetInstanceProperties(instance, &ip);
    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO};
    sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    r = xrGetSystem(instance, &sgi, &system);
    if (XR_FAILED(r)) {
        std::printf("xrGetSystem failed (%s)\n", ResultName(instance, r));
        xrDestroyInstance(instance);
        return 1;
    }
    XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES};
    xrGetSystemProperties(instance, system, &sp);
    std::printf("runtime %s %u.%u.%u, system '%s', max layers %u\n", ip.runtimeName, XR_VERSION_MAJOR(ip.runtimeVersion),
        XR_VERSION_MINOR(ip.runtimeVersion), XR_VERSION_PATCH(ip.runtimeVersion), sp.systemName, sp.graphicsProperties.maxLayerCount);

    PFN_xrGetD3D11GraphicsRequirementsKHR requirements = nullptr;
    xrGetInstanceProcAddr(instance, "xrGetD3D11GraphicsRequirementsKHR", reinterpret_cast<PFN_xrVoidFunction*>(&requirements));
    XrGraphicsRequirementsD3D11KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
    if (requirements == nullptr || XR_FAILED(requirements(instance, system, &req))) {
        std::printf("no D3D11 requirements\n");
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
    ComPtr<ID3D11Device> device;
    D3D_FEATURE_LEVEL const levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    if (FAILED(D3D11CreateDevice(adapter.Get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
            D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, nullptr))) {
        std::printf("no D3D11 device\n");
        xrDestroyInstance(instance);
        return 1;
    }
    XrGraphicsBindingD3D11KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};
    binding.device = device.Get();
    XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
    sci.next = &binding;
    sci.systemId = system;
    XrSession session = XR_NULL_HANDLE;
    r = xrCreateSession(instance, &sci, &session);
    if (XR_FAILED(r)) {
        std::printf("xrCreateSession failed (%s)\n", ResultName(instance, r));
        xrDestroyInstance(instance);
        return 1;
    }
    if (frames) {
        std::printf("frames for %d s, %s (%s), %s%s\n", seconds, depth ? "a D32 two-slice depth layer on each view" : "no depth layer",
            pattern == 1 ? "every second frame" : pattern == 2 ? "45 frames with, 10 without" : "every frame",
            window ? "one symmetric window" : "the runtime's own views", dlss ? ", DLSS from the first second" : "");
        int const result = Frames(instance, session, device.Get(), seconds, depth, window, pattern, dlss);
        xrDestroySession(session);
        xrDestroyInstance(instance);
        return result;
    }
    std::uint32_t formatCount = 0;
    xrEnumerateSwapchainFormats(session, 0, &formatCount, nullptr);
    std::vector<std::int64_t> formats(formatCount);
    xrEnumerateSwapchainFormats(session, formatCount, &formatCount, formats.data());
    std::int64_t format = formats.empty() ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : formats[0];
    for (std::int64_t f : formats) {
        if (f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) {
            format = f;
        }
    }
    std::printf("format %lld; at most %d swapchains per size\n", static_cast<long long>(format), cap);
    for (std::uint32_t size : {64u, 256u, 1024u, 2048u}) {
        XrResult refusal = XR_SUCCESS;
        int const count = Fill(instance, session, format, size, cap, refusal);
        std::printf("  %ux%u: %d swapchains%s%s\n", size, size, count, refusal != XR_SUCCESS ? ", then " : " (the cap)",
            refusal != XR_SUCCESS ? ResultName(instance, refusal) : "");
    }
    xrDestroySession(session);
    xrDestroyInstance(instance);
    return 0;
}
