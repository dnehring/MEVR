// SPDX-License-Identifier: MIT
// Unified host adapter for the frame-breakdown probe (plugin/PerfProbe.cpp + plugin/PerfProbeHost.hpp),
// merging PerfProbeLe1.cpp and PerfProbeSequel.cpp into one game-parameterized adapter.

#include "plugin/PerfProbe.hpp"
#include "plugin/PerfProbeHost.hpp"

#include "plugin/RenderLevers.hpp"
#include "plugin/Upscale.hpp"
#include "core/Log.hpp"

#if defined(MEVR_WITH_HALCYON)
#include "plugin/Colour.hpp"
#include "plugin/QuestPacing.hpp"
#include "plugin/Renderer.hpp"
#if defined(MEVR_WITH_MAIN_MENU)
#include "plugin/MainMenu.hpp"
#endif
#include "plugin/Voice.hpp"

#include "core/d3d11/VideoMemory.hpp"
#include "core/vr/FrameProbe.hpp"
#include "core/vr/SettingsFile.hpp"
#include "core/vr/TestRequest.hpp"
#include "halcyon/le1/mevr_bridge.h"
#include "halcyon/le1/vr_config.h"
#include "halcyon/le1/xr_session.h"
#else
#include "core/d3d11/DeviceResourceTracker.hpp"
#include <d3d11.h>
#include <wrl/client.h>
#ifndef XR_USE_GRAPHICS_API_D3D11
#define XR_USE_GRAPHICS_API_D3D11
#endif
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <atomic>
#include <vector>
#endif

#include <Windows.h>

#include <cstdint>
#include <format>
#include <string>

#if defined(MEVR_WITH_HALCYON)

namespace mevr::host::perf::adapter {

ID3D11DeviceContext* FrameContext(XrFrameEndInfo const*) noexcept {
    return nullptr;  // Halcyon's Present hook hands the probe its context directly
}

void FrameClosed(ID3D11DeviceContext*) noexcept {}

std::string RendererJson() {
    auto const J = [](double value) { return vr::test_request::JsonNumber(value); };
    MELEVR::Config::VrConfig const& h = MELEVR::Config::Get();
    MELEVR::XrSession::ResolutionStats resolution;
    MELEVR::XrSession::GetResolutionStats(&resolution);
    return std::format(
        "  \"halcyon\": {{\"sfr2\": {}, \"dynResFraction\": {}, \"mirrorPresentEvery\": {}, \"stereoFramePacing\": {}, "
        "\"cineFpsCap\": {}, \"disableDof\": {}, \"hudPanel\": {}, \"handReticle\": {}, \"sfr2Metric\": {}, "
        "\"sfr2MetricEyeFrustum\": {}}},\n  \"renderLevers\": {},\n  \"upscale\": {},\n"
        "  \"resolution\": {{\"render\": [{}, {}], \"eye\": [{}, {}], \"recommendedEye\": [{}, {}]}}",
        h.sfr2Enabled ? "true" : "false", J(h.dynResFraction),
        h.mirrorPresentEvery, h.stereoFramePacing ? "true" : "false", h.cineFpsCap ? "true" : "false",
        h.disableDof ? "true" : "false", h.hudPanel ? "true" : "false", h.handReticle ? "true" : "false",
        h.sfr2Metric ? "true" : "false", h.sfr2MetricEyeFrustum ? "true" : "false", render_levers::SettingsJson(),
        upscale::StatusJson(), resolution.renderWidth, resolution.renderHeight, resolution.eyeWidth, resolution.eyeHeight,
        resolution.recommendedEyeWidth, resolution.recommendedEyeHeight);
}

} // namespace mevr::host::perf::adapter

namespace MELEVR::MevrBridge {

std::uint32_t g_perfDraws = 0;

bool PerEyeViewState() noexcept {
    return mevr::host::render_levers::PerEyeViewState();
}

bool EarlyFrameWait() noexcept {
    return mevr::host::quest_pacing::EarlyFrameWait(true);
}

void PerfPresentBegin(ID3D11DeviceContext* context) noexcept {
    mevr::host::quest_pacing::PresentBegin();
    mevr::host::perf::Mark(mevr::vr::frame_probe::kPresent, context);
}

void PerfPresentEnd(ID3D11DeviceContext* context) noexcept {
    mevr::host::quest_pacing::PresentEnd();
    mevr::host::perf::Mark(mevr::vr::frame_probe::kEnd, context);
    mevr::host::render_levers::OnPresentEnd(context);
    mevr::d3d11::video_memory::Frame(context);
#if defined(MEVR_WITH_MAIN_MENU)
    mevr::host::main_menu::OnPresent();
#endif
    mevr::host::voice::OnPresent();
}

void PerfPass0Captured(ID3D11DeviceContext* context) noexcept {
    mevr::host::perf::Mark(mevr::vr::frame_probe::kPass0, context);
}

void PerfPoint(int point) noexcept {
    switch (point) {
    case kPerfPreamble: mevr::host::perf::Mark(mevr::vr::frame_probe::kPreamble); break;
    case kPerfFrameEntry: mevr::host::perf::Mark(mevr::vr::frame_probe::kFrameEntry); break;
    case kPerfFrameReads: mevr::host::perf::Mark(mevr::vr::frame_probe::kFrameReads); break;
    case kPerfFrameCine: mevr::host::perf::Mark(mevr::vr::frame_probe::kFrameCine); break;
    case kPerfFramePrepared: mevr::host::perf::Mark(mevr::vr::frame_probe::kFramePrepared); break;
    case kPerfFrameReady: mevr::host::perf::Mark(mevr::vr::frame_probe::kFrameReady); break;
    default: break;
    }
}

} // namespace MELEVR::MevrBridge

#else

namespace mevr::host::perf {
namespace {

using Microsoft::WRL::ComPtr;

std::atomic<std::uint32_t> gDraws{0};
ComPtr<ID3D11DeviceContext>& gFrameContext = *new ComPtr<ID3D11DeviceContext>();
XrSwapchain gContextFrom = XR_NULL_HANDLE;
std::atomic<std::int32_t> gEyeWidth{0}, gEyeHeight{0};
std::atomic<std::uint32_t> gEyeViews{0};

void ReleaseFrameContext() {
    gFrameContext.Reset();
    gContextFrom = XR_NULL_HANDLE;
}
d3d11::resources::Registration const kRegisterPerfHost("PerfProbeHost", &ReleaseFrameContext);

} // namespace

void NoteDraws(std::uint32_t count) noexcept {
    gDraws.fetch_add(count, std::memory_order_relaxed);
}

namespace adapter {

std::uint32_t Draws() noexcept {
    return gDraws.load(std::memory_order_relaxed);
}

ID3D11DeviceContext* FrameContext(XrFrameEndInfo const* info) noexcept {
    if (info == nullptr || info->layers == nullptr) {
        return gFrameContext.Get();
    }
    XrSwapchain swapchain = XR_NULL_HANDLE;
    for (std::uint32_t i = 0; i < info->layerCount && swapchain == XR_NULL_HANDLE; ++i) {
        XrCompositionLayerBaseHeader const* const layer = info->layers[i];
        if (layer == nullptr || layer->type != XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
            continue;
        }
        auto const* const projection = reinterpret_cast<XrCompositionLayerProjection const*>(layer);
        if (projection->viewCount == 0 || projection->views == nullptr) {
            continue;
        }
        swapchain = projection->views[0].subImage.swapchain;
        gEyeWidth.store(projection->views[0].subImage.imageRect.extent.width, std::memory_order_relaxed);
        gEyeHeight.store(projection->views[0].subImage.imageRect.extent.height, std::memory_order_relaxed);
        gEyeViews.store(projection->viewCount, std::memory_order_relaxed);
    }
    if (swapchain == XR_NULL_HANDLE || swapchain == gContextFrom) {
        return gFrameContext.Get();
    }
    std::uint32_t count = 0;
    if (XR_FAILED(xrEnumerateSwapchainImages(swapchain, 0, &count, nullptr)) || count == 0) {
        return gFrameContext.Get();
    }
    try {
        std::vector<XrSwapchainImageD3D11KHR> images(count, XrSwapchainImageD3D11KHR{XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
        if (XR_FAILED(xrEnumerateSwapchainImages(swapchain, count, &count,
                reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data()))) ||
            count == 0 || images[0].texture == nullptr) {
            return gFrameContext.Get();
        }
        ComPtr<ID3D11Device> device;
        images[0].texture->GetDevice(device.GetAddressOf());
        if (device == nullptr) {
            return gFrameContext.Get();
        }
        ComPtr<ID3D11DeviceContext> context;
        device->GetImmediateContext(context.GetAddressOf());
        if (context != gFrameContext) {
            log::Info("perf probe: the game's device context found from the frame's eye swapchain ({} images)", count);
        }
        gFrameContext = context;
        gContextFrom = swapchain;
    } catch (...) {
    }
    return gFrameContext.Get();
}

void FrameClosed(ID3D11DeviceContext* context) noexcept {
    render_levers::OnPresentEnd(context != nullptr ? context : gFrameContext.Get());
}

std::string RendererJson() {
#if defined(MEVR_GAME_LE2)
    char const* const renderer = "halcyon-le2";
#else
    char const* const renderer = "halcyon-le3";
#endif
    return std::format(
        "  \"renderer\": \"{}\",\n  \"frameBounds\": \"{}\",\n  \"renderLevers\": {},\n  \"upscale\": {},\n"
        "  \"resolution\": {{\"eye\": [{}, {}], \"eyeViews\": {}}}",
        renderer, PresentSeamSeen() ? "Present" : "xrEndFrame", render_levers::SettingsJson(), upscale::StatusJson(),
        gEyeWidth.load(std::memory_order_relaxed), gEyeHeight.load(std::memory_order_relaxed), gEyeViews.load(std::memory_order_relaxed));
}

} // namespace adapter
} // namespace mevr::host::perf

#endif
