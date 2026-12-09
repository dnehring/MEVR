// SPDX-License-Identifier: MIT
// LE1's side of the frame-breakdown probe (plugin/PerfProbe.cpp is the shared module; plugin/PerfProbeHost.hpp the
// adapter it asks): the capture JSON's renderer members from Halcyon's ME1 renderer and our LE1-only modules, and the
// seams Halcyon's ME1 code calls (src/halcyon/le1/mevr_bridge.h: PerfPresentBegin/End, PerfPass0Captured, PerfPoint,
// g_perfDraws, EarlyFrameWait, PerEyeViewState), moved here unchanged from PerfProbe.cpp when the module was shared
// (2026-11-16, research/sequel-render-levers.md).

#include "plugin/PerfProbe.hpp"
#include "plugin/PerfProbeHost.hpp"

#include "plugin/QuestPacing.hpp"
#include "plugin/Colour.hpp"
#include "plugin/Renderer.hpp"
#include "plugin/RenderLevers.hpp"
#if defined(MEVR_WITH_MAIN_MENU)
#include "plugin/MainMenu.hpp"
#endif
#include "plugin/Upscale.hpp"
#include "plugin/Voice.hpp"

#include "core/Log.hpp"
#include "core/d3d11/VideoMemory.hpp"
#include "core/vr/FrameProbe.hpp"
#include "core/vr/TestRequest.hpp"
#include "halcyon/le1/mevr_bridge.h"
#include "halcyon/le1/vr_config.h"
#include "halcyon/le1/xr_session.h"
#include "core/vr/SettingsFile.hpp"

#include <Windows.h>

#include <cstdint>
#include <format>
#include <iterator>
#include <string>

namespace mevr::host::perf::adapter {

ID3D11DeviceContext* FrameContext(XrFrameEndInfo const*) noexcept {
    return nullptr;  // never asked: Halcyon's Present hook hands the probe its context
}

void FrameClosed(ID3D11DeviceContext*) noexcept {}  // never asked: MevrBridge::PerfPresentEnd below does the rest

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
    // The shared module's rule (plugin/QuestPacing, T10), ME1's auto: the early wait for every headset but a streamed Meta one.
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
    mevr::d3d11::video_memory::Frame(context);   // the `video memory:` lines, as the sequels' (research/78)
#if defined(MEVR_WITH_MAIN_MENU)
    mevr::host::main_menu::OnPresent();  // every Present, VR frame or not: an open menu nobody can see is closed
#endif
    mevr::host::voice::OnPresent();  // the push-to-talk key, the voice.request channel, the listen state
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
