// SPDX-License-Identifier: MIT
// Unified overlay composition for ME2 and ME3 (plugin/OverlayComposer.hpp), replacing SequelOverlays.cpp,
// SequelWeaponLayers.cpp, and SequelSquadLayers.cpp.
// Every layer module is shared with LE1; renderer differences are runtime capabilities (plugin/Renderer.hpp),
// and game-specific hooks live behind HalcyonSequelBridge::game.

#include "plugin/OverlayComposer.hpp"

#include "plugin/HalcyonSequelBridge.hpp"
#include "plugin/Spectator.hpp"

#include "core/Log.hpp"
#include "core/vr/Colour.hpp"
#include "core/vr/ConversationWorld.hpp"
#include "core/vr/HudPieces.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/SquadMenu.hpp"
#include "core/vr/SquadPlace.hpp"
#include "engine/GameAdapter.hpp"
#include "plugin/Colour.hpp"
#include "plugin/ConversationUi.hpp"
#include "plugin/GalaxyHologram.hpp"
#include "plugin/GamePointer.hpp"
#include "plugin/HandReticle.hpp"
#include "plugin/HudPanel.hpp"
#include "plugin/HudPieceLayers.hpp"
#include "plugin/MenusLe2.hpp"
#include "plugin/PowerWheel.hpp"
#include "plugin/RecenterTilt.hpp"
#include "plugin/Renderer.hpp"
#include "plugin/SightLayers.hpp"
#include "plugin/SquadPlaceDraw.hpp"
#include "plugin/TraversalCue.hpp"
#include "plugin/Vignette.hpp"
#include "plugin/WheelPanel.hpp"
#if defined(MEVR_WITH_MAIN_MENU)
#include "plugin/Thespian.hpp"
#include "plugin/UiWorldFigure.hpp"
#endif

#include <Windows.h>
#include <d3d11.h>
#include <openxr/openxr.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace mevr::host::overlay_composer {
namespace {

// Room-locked conversation panel pose (Present thread); cleared on Recentered() and ForgetSession().
std::uint32_t gConvoPlacedFor = 0;
XrPosef gConvoPose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
std::uint64_t gSightSeenMs = 0;

} // namespace

unsigned WeaponLayers(MevrSeams::OverlayFrame const& frame, ID3D11Device* device, int reticleMode,
    void const** layersOut, unsigned count, unsigned capacity, bool handAim, bool* ringShown) noexcept {
    if (ringShown) *ringShown = false;
    if (!layersOut || count >= capacity) return count;

    sight_layers::Frame sights;
    sights.session = static_cast<XrSession>(frame.session);
    sights.appSpace = static_cast<XrSpace>(frame.appSpace);
    sights.context = frame.context;
    sights.device = device;
    sights.worldFrame = frame.worldFrame;
    sights.menuOpen = frame.menuOpen;
    sights.onFoot = frame.gameMode == 0;
    sights.eyesValid = frame.eyesValid;
    sights.projectionValid = frame.projectionValid;
    for (int e = 0; e < 2; ++e) {
        auto const& eye = frame.eyePosition[e];
        sights.eyes[e].position = {eye[0], eye[1], eye[2]};
        if (frame.projectionValid) {
            auto const& rect = frame.projectionRect[e];
            auto const& orientation = frame.projectionOrientation[e];
            auto const& position = frame.projectionPosition[e];
            auto const& fov = frame.projectionFov[e];
            sights.projectionSwapchain[e] = static_cast<XrSwapchain>(frame.projectionSwapchain[e]);
            sights.projectionRect[e] = {{rect[0], rect[1]}, {rect[2], rect[3]}};
            sights.projectionPose[e] = {{orientation[0], orientation[1], orientation[2], orientation[3]},
                                        {position[0], position[1], position[2]}};
            sights.projectionFov[e] = {fov[0], fov[1], fov[2], fov[3]};
        }
    }
    auto const sightLayers = sight_layers::Layers(sights);
    std::uint64_t const nowMs = GetTickCount64();
    if (sightLayers.looking && sightLayers.replaceRing) {
        gSightSeenMs = nowMs;
    }
    {
        renderer::HudSettings const cfg = renderer::Hud();
        hand_reticle::Frame reticle;
        reticle.session = static_cast<XrSession>(frame.session);
        reticle.appSpace = static_cast<XrSpace>(frame.appSpace);
        reticle.context = frame.context;
        reticle.device = device;
        reticle.worldFrame = frame.worldFrame;
        reticle.menuOpen = frame.menuOpen;
        reticle.headValid = frame.headValid;
        reticle.headPosition = {frame.headPosition[0], frame.headPosition[1], frame.headPosition[2]};
        reticle.gameMode = reticleMode;
        reticle.handAim = handAim;
        reticle.sightHidesRing = gSightSeenMs != 0 && nowMs >= gSightSeenMs && nowMs - gSightSeenMs < 300;
        reticle.enabled = cfg.handReticle;
        reticle.distanceM = cfg.handReticleDistanceM;
        reticle.sizeDeg = cfg.handReticleSizeDeg;
        XrCompositionLayerQuad const* const ring = hand_reticle::Layer(reticle);
        if (ringShown) *ringShown = ring != nullptr;
        if (ring != nullptr && count < capacity) {
            layersOut[count++] = ring;
        }
    }
    for (unsigned i = 0; i < sightLayers.count && count < capacity; ++i) {
        layersOut[count++] = sightLayers.layers[i];
    }
    return count;
}

unsigned SquadPlaceLayer(MevrSeams::OverlayFrame const& f, ID3D11Device* device,
    void const** out, unsigned count, unsigned capacity) noexcept {
    if (!out || count >= capacity || !f.worldFrame || f.menuOpen || !f.headValid || !f.projectionValid) return count;
    squad_place_draw::Frame place;
    place.session = static_cast<XrSession>(f.session);
    place.appSpace = static_cast<XrSpace>(f.appSpace);
    place.context = f.context;
    place.device = device;
    place.headValid = true;
    place.head = {{f.headOrientation[0], f.headOrientation[1], f.headOrientation[2], f.headOrientation[3]},
                  {f.headPosition[0], f.headPosition[1], f.headPosition[2]}};
    place.eyeWidth = f.projectionRect[0][2];
    place.eyeHeight = f.projectionRect[0][3];
    for (int e = 0; e < 2; ++e) {
        auto const& q = f.projectionOrientation[e];
        auto const& p = f.projectionPosition[e];
        auto const& v = f.projectionFov[e];
        place.eyes[e] = {{q[0], q[1], q[2], q[3]}, {p[0], p[1], p[2]}};
        place.fov[e] = {v[0], v[1], v[2], v[3]};
    }
    if (auto const* layer = squad_place_draw::Layer(place)) {
        out[count++] = layer;
    }
    return count;
}

void Recentered() noexcept {
    gConvoPlacedFor = 0;
    gConvoPose = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    vr::squad_place::Publish({});
    conversation_ui::Recentered();
}

void ForgetSession() noexcept {
    gConvoPlacedFor = 0;
    gConvoPose = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    gSightSeenMs = 0;
    squad_place_draw::ForgetSession();
    vr::squad_place::Publish({});
}

} // namespace mevr::host::overlay_composer

namespace MevrSeams {

namespace sb = mevr::host::sequel_bridge;
namespace oc = mevr::host::overlay_composer;

unsigned OverlayLayers(const OverlayFrame& frame, const void** layersOut, unsigned capacity) noexcept {
    bool const usable = layersOut != nullptr && capacity != 0 && frame.session != nullptr && frame.context != nullptr;
    sb::game::OverlayBegin(frame, usable);
    if (!usable) {
        sb::Screen() = {};
        return 0;
    }
    mevr::host::recenter_tilt::NoteHead(frame.headOrientation, frame.headValid);
    mevr::host::spectator::NoteFrame(frame.pairArm, frame.floatWhiteScale);
    mevr::host::renderer::Caps const& caps = mevr::host::renderer::Capabilities();
    sb::game::Facts const& facts = sb::game::Get();
    unsigned count = 0;
    ID3D11Device* device = nullptr;
    frame.context->GetDevice(&device);
    static int lastGameMode = -1;
    if (frame.gameMode >= 0) {
        lastGameMode = frame.gameMode;
    }
    auto const session = static_cast<XrSession>(frame.session);
    auto const appSpace = static_cast<XrSpace>(frame.appSpace);
    XrVector3f const headPosition{frame.headPosition[0], frame.headPosition[1], frame.headPosition[2]};
    XrQuaternionf const headOrientation{frame.headOrientation[0], frame.headOrientation[1], frame.headOrientation[2],
        frame.headOrientation[3]};
    bool const ownMenus = mevr::host::renderer::OwnMenuOpen() || mevr::host::menus_le2::PadWanted();

    sb::OverlayContext ctx;
    ctx.frame = &frame;
    ctx.device = device;
    ctx.onFoot = mevr::engine::adapter::GameMode(frame.gameMode) == mevr::engine::adapter::Mode::OnFoot;
    ctx.lastGameMode = lastGameMode;
    ctx.menuOpen = frame.menuOpen;
    bool const anyMenu = ctx.menuOpen || ownMenus;

    // 1. Comfort vignette (head-locked, beneath all overlays).
    {
        mevr::host::vignette::Frame vignette;
        vignette.session = session;
        vignette.context = frame.context;
        vignette.device = device;
        vignette.worldFrame = frame.worldFrame;
        vignette.menuOpen = ctx.menuOpen;
        vignette.fovValid = frame.projectionValid;
        std::memcpy(vignette.fov, frame.projectionFov, sizeof vignette.fov);
        if (XrCompositionLayerQuad const* layer = mevr::host::vignette::Layer(vignette); layer != nullptr && count < capacity) {
            layersOut[count++] = layer;
        }
    }

    // 2. Stereo galaxy window on the CIC projector, beneath the map UI.
    if (capacity - count >= 2) {
        mevr::host::galaxy_hologram::Frame galaxy;
        galaxy.session = session;
        galaxy.appSpace = appSpace;
        galaxy.context = frame.context;
        galaxy.device = device;
        galaxy.gameMode = frame.gameMode;
        galaxy.menuOpen = ctx.menuOpen || !frame.worldFrame;
        galaxy.headValid = frame.headValid;
        galaxy.head = {headOrientation, headPosition};
        XrCompositionLayerBaseHeader const* window[2]{};
        int const n = mevr::host::galaxy_hologram::WindowLayers(galaxy, window);
        for (int i = 0; i < n; ++i) {
            layersOut[count++] = window[i];
        }
    }

    // 3. Body-locked HUD panel, world UI figure/backdrop, conversation UI, interaction label, HUD pieces, and game wheel.
    mevr::host::hud_panel::Frame panel;
    XrCompositionLayerQuad const* gameWheelLayer = nullptr;
    {
        mevr::host::renderer::HudSettings const cfg = mevr::host::renderer::Hud();
        if (facts.panelColour) {
            static bool const colourHooked = [] {
                mevr::host::hud_panel::SetColour({mevr::vr::colour::ShaderPrelude(), &mevr::host::colour::BeginPanel,
                    &mevr::host::colour::EndPanel});
                return true;
            }();
            (void)colourHooked;
        }
        panel.session = session;
        panel.appSpace = appSpace;
        panel.context = frame.context;
        panel.device = device;
        panel.worldFrame = frame.worldFrame && !ctx.menuOpen;
        panel.stereo = frame.stereo;
        panel.headValid = frame.headValid;
        panel.head.orientation = headOrientation;
        panel.head.position = headPosition;
        panel.enabled = caps.hudPanelGameplay ? cfg.hudPanel : !ctx.menuOpen;
        panel.distanceM = cfg.hudPanelDistanceM;
        panel.dropM = cfg.hudPanelDropM;
        panel.followDeg = cfg.hudPanelFollowDeg;
        panel.widthM = cfg.hudPanelWidthM;
        if (caps.worldUi) {
            mevr::host::menus_le2::WorldUiPanel const worldUi = mevr::host::menus_le2::BeforePanel(frame,
                mevr::host::hud_panel::Width(), mevr::host::hud_panel::Height());
            ctx.worldUiOwns = worldUi.owns;
            panel.backdrop = worldUi.backdrop;
#if defined(MEVR_WITH_MAIN_MENU)
            auto const pw = static_cast<float>(mevr::host::hud_panel::Width());
            auto const ph = static_cast<float>(mevr::host::hud_panel::Height());
            if (worldUi.owns && device != nullptr && pw > 1.0f && ph > 1.0f) {
                if (auto const figure = mevr::host::ui_world_figure::ForFrame(device, panel.backdrop);
                    figure && figure->srv != nullptr && figure->wholeWindow) {
                    panel.figure = figure->srv;
                    panel.figureRect[0] = 0.0f;
                    panel.figureRect[1] = 0.0f;
                    panel.figureRect[2] = 1.0f / pw;
                    panel.figureRect[3] = 1.0f / ph;
                    panel.figureOpacity = figure->opacity;
                    panel.figureGamma = figure->decodeGamma;
                } else if (worldUi.windowBackdrop > 0.0f) {
                    for (int i = 0; i < 4; ++i) {
                        panel.windowRect[i] = worldUi.windowRect[i];
                    }
                    panel.windowBackdrop = worldUi.windowBackdrop;
                }
            }
#endif
        }
        namespace hpl = mevr::host::hud_piece_layers;
        bool const room = capacity - count >= (caps.hudPieces ? 4u : 2u);
        bool const labelBase = ctx.onFoot && frame.worldFrame && frame.headValid && !anyMenu && room &&
            !mevr::vr::power_wheel::Latest().open && sb::game::OverlayLabel(ctx);
        panel.gameplay = caps.hudPanelGameplay
            ? (mevr::engine::adapter::IsHudGameplayMode(frame.gameMode) || ctx.worldUiOwns) : labelBase;
        mevr::host::sequel_cinema::FillUi(sb::Screen(), frame.headPosition, panel);
        bool const galaxyUi = mevr::engine::adapter::IsMapMode(frame.gameMode) && mevr::host::galaxy_hologram::Holds(frame.gameMode);
        if (galaxyUi) {
            float const uiWidth = mevr::host::galaxy_hologram::UiPanelWidthM(1.50f);
            panel.gameplay = true;
            panel.screenUi = true;
            panel.screenSpace = appSpace;
            panel.screenPose = mevr::host::galaxy_hologram::UiPanelPose(headPosition);
            panel.screenSize = {uiWidth, uiWidth * static_cast<float>(mevr::host::hud_panel::Height()) /
                static_cast<float>(std::max(1u, mevr::host::hud_panel::Width()))};
            panel.screenPart[0] = panel.screenPart[1] = 0.0f;
            panel.screenPart[2] = panel.screenPart[3] = 1.0f;
            panel.screenForwardM = 0.0f;
        }
        XrCompositionLayerQuad const* convoLayers[2] = {};
        unsigned convoCount = 0;
        if (!galaxyUi) {
            auto const convo = mevr::vr::conversation_world::Latest(1500);
            bool const held = convo && convo->size == sizeof(mevr::vr::conversation_world::State) && convo->active != 0;
            if (held && convo->conversation != oc::gConvoPlacedFor && frame.headValid) {
                XrQuaternionf const q = headOrientation;
                float const fx = -(2.0f * (q.x * q.z + q.w * q.y));
                float const fz = -(1.0f - 2.0f * (q.x * q.x + q.y * q.y));
                float const len = std::sqrt(fx * fx + fz * fz);
                float const nx = len > 1e-4f ? fx / len : 0.0f;
                float const nz = len > 1e-4f ? fz / len : -1.0f;
                float const theta = std::atan2(-nx, -nz);
                oc::gConvoPose.orientation = {0.0f, std::sin(theta * 0.5f), 0.0f, std::cos(theta * 0.5f)};
                oc::gConvoPose.position = {headPosition.x + nx * 0.9f, headPosition.y - 0.25f, headPosition.z + nz * 0.9f};
                oc::gConvoPlacedFor = convo->conversation;
                mevr::log::Info("conversation world: conversation {}'s wheel and subtitles fixed in the room 0.9 m ahead, 0.25 m "
                                "below the eyes", oc::gConvoPlacedFor);
            }
            if (held && oc::gConvoPlacedFor == convo->conversation) {
                float const uiWidth = 1.1f;
                panel.gameplay = true;
                panel.screenUi = true;
                panel.screenSpace = appSpace;
                panel.screenPose = oc::gConvoPose;
                panel.screenSize = {uiWidth, uiWidth * static_cast<float>(mevr::host::hud_panel::Height()) /
                    static_cast<float>(std::max(1u, mevr::host::hud_panel::Width()))};
                panel.screenPart[0] = panel.screenPart[1] = 0.0f;
                panel.screenPart[2] = panel.screenPart[3] = 1.0f;
                panel.screenForwardM = 0.0f;
                panel.screenMasks = true;
                mevr::host::conversation_ui::Frame ui;
                ui.session = session;
                ui.appSpace = appSpace;
                ui.context = frame.context;
                ui.device = device;
                ui.head = {headOrientation, headPosition};
                ui.whiteScale = panel.whiteScale;
                ui.options.colourSeed = 3;
                ui.allowed = panel.enabled && panel.stereo && frame.worldFrame && frame.headValid && !anyMenu &&
                    mevr::host::hud_panel::Ready();
#if defined(MEVR_WITH_MAIN_MENU)
                ui.wheelAllowed = !mevr::host::thespian::HidesGameWheel();
#endif
                convoCount = mevr::host::conversation_ui::Layers(ui, *convo, panel.masks, convoLayers);
            }
        }
        mevr::host::renderer::SetAuthoredHudLayout(panel.enabled && panel.stereo && mevr::host::hud_panel::Usable());
        bool const panelReady = panel.enabled && panel.stereo && mevr::host::hud_panel::Ready() && device != nullptr;

        struct PiecesPass {
            hpl::Common common;
            hpl::Plan plan;
            void const* layers[2] = {};
            unsigned count = 0;
            mevr::host::wheel_panel::Common wheelCommon;
            mevr::host::wheel_panel::Plan wheelPlan;
            bool onFoot = false;
            XrCompositionLayerQuad const* wheelLayer = nullptr;
        } pass;
        pass.common.session = session;
        pass.common.appSpace = appSpace;
        pass.common.context = frame.context;
        pass.common.device = device;
        pass.common.head = headPosition;
        pass.common.nowMs = GetTickCount64();
        pass.common.options.colourSeed = 3;

        namespace wp = mevr::host::wheel_panel;
        pass.wheelPlan = wp::Decide(frame.context, frame.gameMode, caps.hudPanelGameplay && panelReady && panel.gameplay &&
            !panel.screenUi && !ctx.worldUiOwns && frame.worldFrame && !anyMenu);
        if (pass.wheelPlan.wanted) {
            panel.masks.Add(pass.wheelPlan.px.x, pass.wheelPlan.px.y, pass.wheelPlan.px.width, pass.wheelPlan.px.height);
        }
        pass.wheelCommon.session = session;
        pass.wheelCommon.appSpace = appSpace;
        pass.wheelCommon.context = frame.context;
        pass.wheelCommon.device = device;
        pass.wheelCommon.head = {headOrientation, headPosition};
        pass.wheelCommon.whiteScale = panel.whiteScale;
        pass.wheelCommon.nowMs = pass.common.nowMs;
        pass.wheelCommon.options = pass.common.options;
        pass.onFoot = ctx.onFoot;
        panel.user = &pass;
        panel.beforeClear = [](void* user, bool shown) {
            auto& p = *static_cast<PiecesPass*>(user);
            p.wheelLayer = wp::Layer(p.wheelCommon, p.wheelPlan, shown, p.onFoot);
        };
        if (caps.hudPieces) {
            hpl::Frame pieceFrame;
            pieceFrame.gameplayOnFoot = lastGameMode == 0;
            pieceFrame.worldFrame = panel.worldFrame;
            pieceFrame.headValid = frame.headValid;
            pieceFrame.panelReady = panelReady;
            pieceFrame.panelWidth = mevr::host::hud_panel::Width();
            pieceFrame.panelHeight = mevr::host::hud_panel::Height();
            pieceFrame.layout = static_cast<mevr::vr::hud_pieces::Layout>(facts.hudLayout);
            pass.plan = hpl::Decide(pieceFrame, pass.common.nowMs, panel.masks);
            panel.user = &pass;
            panel.beforeClear = [](void* user, bool shown) {
                auto& p = *static_cast<PiecesPass*>(user);
                p.wheelLayer = wp::Layer(p.wheelCommon, p.wheelPlan, shown, p.onFoot);
                p.count = hpl::Layers(p.common, p.plan, shown, p.layers, 0, 2);
            };
        }
        XrCompositionLayerQuad const* const interactionLayer =
            hpl::Interaction(pass.common, labelBase && panelReady && !panel.screenUi, panel.masks,
                static_cast<mevr::vr::hud_pieces::Layout>(facts.hudLayout));
        XrCompositionLayerQuad const* const panelLayer = mevr::host::hud_panel::Layer(panel);
        if (caps.worldUi && !galaxyUi) {
            count = mevr::host::menus_le2::PanelLayers(frame, device, panelLayer, layersOut, count, capacity);
        } else if (panelLayer != nullptr && count < capacity) {
            layersOut[count++] = panelLayer;
        }
#if defined(MEVR_WITH_MAIN_MENU)
        static bool frontEndPointer = false;
        float const partW = panel.screenPart[2] - panel.screenPart[0];
        float const partH = panel.screenPart[3] - panel.screenPart[1];
        if (!galaxyUi && panel.screenUi && panelLayer != nullptr && !anyMenu && partW > 0.05f && partH > 0.05f &&
            ::MevrSeams::FrontEndOnScreen()) {
            mevr::host::game_pointer::NoteGameUiQuad(panel.screenPose, panel.screenSize.width / partW,
                panel.screenSize.height / partH, mevr::host::game_pointer::PanelKind::GameMenu);
            frontEndPointer = true;
        } else if (frontEndPointer) {
            mevr::host::game_pointer::ForgetGameUiQuad();
            frontEndPointer = false;
        }
        static bool galaxyPointer = false;
        int const galaxyKind = mevr::host::game_pointer::GalaxyMapPointer(facts.galaxyUiPointer);
        if (galaxyUi && panelLayer != nullptr && !anyMenu && galaxyKind != 0 && mevr::engine::adapter::IsGalaxyMode(frame.gameMode)) {
            mevr::host::game_pointer::NoteGameUiQuad(panelLayer->pose, panelLayer->size.width, panelLayer->size.height,
                galaxyKind == 2 ? mevr::host::game_pointer::PanelKind::GameMenu : mevr::host::game_pointer::PanelKind::GalaxyMap);
            galaxyPointer = true;
        } else if (galaxyPointer) {
            mevr::host::game_pointer::ForgetGameUiQuad();
            galaxyPointer = false;
        }
#endif
        if (interactionLayer != nullptr && panelLayer != nullptr && count < capacity) {
            layersOut[count++] = interactionLayer;
        }
        for (unsigned i = 0; i < convoCount && panelLayer != nullptr && count < capacity; ++i) {
            layersOut[count++] = convoLayers[i];
        }
        for (unsigned i = 0; i < pass.count && count < capacity; ++i) {
            layersOut[count++] = pass.layers[i];
        }
        gameWheelLayer = pass.wheelLayer;
    }

    // 4. Sights and hand reticle.
    OverlayFrame gameplay = frame;
    gameplay.menuOpen = ctx.menuOpen;
    bool ringShown = false;
    count = oc::WeaponLayers(gameplay, device, sb::game::OverlayReticleMode(ctx), layersOut, count,
        capacity, sb::ControllerAimActive(), &ringShown);
    auto const seatMode = mevr::engine::adapter::GameMode(lastGameMode);
    bool const inSeat = seatMode == mevr::engine::adapter::Mode::Vehicle || seatMode == mevr::engine::adapter::Mode::Atlas;
    mevr::host::renderer::SetScreenReticleHidden(mevr::host::renderer::Hud().handReticle &&
        mevr::engine::adapter::IsHudGameplayMode(lastGameMode) && (!inSeat || ringShown));

    // 5. Traversal cue & blink.
    if (count < capacity) {
        mevr::host::traversal_cue::Frame cue;
        cue.session = session;
        cue.appSpace = appSpace;
        cue.context = frame.context;
        cue.device = device;
        cue.worldFrame = frame.worldFrame;
        cue.menuOpen = ctx.menuOpen;
        cue.headValid = frame.headValid;
        cue.head = headPosition;
        count += mevr::host::traversal_cue::Layers(cue, layersOut + count, capacity - count);
    }

    // 6. Power wheel, hint, lock, and squad wheel.
    if (count < capacity) {
        mevr::host::power_wheel::Frame wheel;
        wheel.session = session;
        wheel.appSpace = appSpace;
        wheel.context = frame.context;
        wheel.device = device;
        wheel.worldFrame = frame.worldFrame && ctx.onFoot;
        wheel.menuOpen = ctx.menuOpen || mevr::host::renderer::OwnMenuOpen();
        wheel.head = headPosition;
        wheel.headValid = frame.headValid;
        XrCompositionLayerQuad const* quads[5]{};
        int const n = mevr::host::power_wheel::Layers(wheel, quads, static_cast<int>(std::min(5u, capacity - count)));
        for (int i = 0; i < n; ++i) {
            layersOut[count++] = quads[i];
        }
    }

    // 7. Squad placement arc.
    OverlayFrame squadFrame = frame;
    squadFrame.worldFrame = frame.worldFrame && ctx.onFoot;
    squadFrame.menuOpen = anyMenu;
    count = oc::SquadPlaceLayer(squadFrame, device, layersOut, count, capacity);

#if defined(MEVR_WITH_MAIN_MENU)
    // 8. Spoken-reply panel (Thespian).
    {
        mevr::host::thespian::Frame spoken;
        spoken.session = session;
        spoken.appSpace = appSpace;
        spoken.context = frame.context;
        spoken.device = device;
        spoken.head = {headOrientation, headPosition};
        spoken.othersOwnInput = !mevr::engine::adapter::IsConversationMode(frame.gameMode) || !frame.headValid ||
            count >= capacity || anyMenu || sb::game::OverlaySpokenBlocked(ctx);
        sb::game::OverlaySpokenContext(!spoken.othersOwnInput);
        if (auto const* layer = mevr::host::thespian::Layer(spoken)) {
            layersOut[count++] = layer;
        }
    }
#endif

    // 9. Game wheel, game-specific layers, and our menus/calibration on top.
    if (gameWheelLayer != nullptr && count < capacity) {
        layersOut[count++] = gameWheelLayer;
        mevr::host::wheel_panel::Submitted();
    }
    count = sb::game::OverlayGameLayers(ctx, panel, layersOut, count, capacity);
    count = mevr::host::menus_le2::Layers(frame, device, layersOut, count, capacity);
    sb::game::OverlayEnd(ctx);
    if (device != nullptr) {
        device->Release();
    }
    sb::Screen() = {};
    return count;
}

} // namespace MevrSeams
