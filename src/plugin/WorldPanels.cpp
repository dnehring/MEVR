// SPDX-License-Identifier: MIT
// World-locked flat panels (seam in src/halcyon/le1/mevr_bridge.h, MevrBridge::PlacePanel): Halcyon's
// flat screen (menus, galaxy map, flat conversations, cutscenes, movies) and its Insert menu stay
// put in the app space where they appeared, instead of riding the head (VIEW space). The placement
// rules are core/vr/OverlayPlacement's WorldPanel (unit-tested); this file feeds it Halcyon's
// frames and settings (MELEVR.ini worldLockedPanels, panelFollowDeg). Both Halcyon hosts: LE2 places
// its 3D cinema screen here (research/le2-cinema.md); LE1's seams forward to world_panels.

#include "plugin/WorldPanels.hpp"
#include "plugin/Renderer.hpp"

#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
#include "plugin/GalaxyHologram.hpp"
#endif
#if defined(MEVR_WITH_HALCYON)
#include "halcyon/le1/mevr_bridge.h"
#endif

#include "core/Log.hpp"
#include "core/vr/BodyHeading.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/OverlayPlacement.hpp"

#include <openxr/openxr.h>

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace mevr::host::world_panels {
namespace {

namespace overlay = mevr::vr::overlay;

constexpr float kDegToRad = 3.14159265358979f / 180.0f;
constexpr unsigned kMaxPlacementLogs = 200;  // a kind that flickers mustn't flood the log

// Present thread only.
struct Slot {
    overlay::WorldPanel panel;
    bool on = false;            // world-locked (the setting was on the last time it was shown)
    void* appSpace = nullptr;   // the app space it was placed in: a new one (recenter, new session) re-places
    std::uint64_t lastMs = 0;   // for dt
};
Slot gSlots[kSlotCount];  // SlotOf: 0 the flat screen, 1 the Insert menu, 2 the sequels' cinema screen
std::uint64_t gFrame = 1;
mevr::vr::body_heading::Tracker gBody;  // BodyYaw
std::uint64_t gBodyMs = 0;              // its last update (0: none since a gap)
unsigned gPlacementLogs = 0;

char const* KindName(Kind kind) {
    switch (kind) {
    case Kind::HalcyonMenu: return "Insert menu";
    case Kind::GameMenu: return "game menu";
    case Kind::GalaxyMap: return "galaxy map";
    case Kind::Conversation: return "conversation";
    case Kind::Cutscene: return "cutscene/movie";
    case Kind::CinemaScreen: return "3D cinema screen";
    }
    return "?";
}

} // namespace

void NoteFrame() noexcept {
    ++gFrame;
    // The body's heading, while a head-tracked view of the world is on screen (not in a scene: the screen then faces the heading
    // the body had when it began).
    std::uint64_t const now = GetTickCount64();
    mevr::vr::host_view::State const view = mevr::vr::host_view::Latest();
    if (view.valid) {
        double const dt = gBodyMs == 0 ? 0.0 : static_cast<double>(now - gBodyMs) / 1000.0;
        gBody.Update(view.head, mevr::vr::controllers::Latest(), dt);
        gBodyMs = now;
    } else {
        gBodyMs = 0;
    }
}

float BodyYaw() noexcept {
    return gBody.Valid() ? static_cast<float>(gBody.Yaw()) : std::numeric_limits<float>::quiet_NaN();
}

void Recenter() noexcept {
    for (Slot& slot : gSlots) {
        slot.panel.Recenter();
    }
    gBody.Reset();  // its heading was in the space that's gone
    gBodyMs = 0;
}

Pose Place(Kind kind, float const viewPosition[3], void* viewSpace, void* appSpace, bool headValid,
    float const headOrientation[4], float const headPosition[3]) noexcept {
    Pose out;
    out.space = viewSpace;
    out.position[0] = viewPosition[0];
    out.position[1] = viewPosition[1];
    out.position[2] = viewPosition[2];
    out.headLocked = true;

    mevr::host::renderer::PanelSettings const cfg = mevr::host::renderer::Panels();
    int const slotIndex = SlotOf(kind);
    Slot& slot = gSlots[slotIndex];
    bool const on = cfg.worldLockedPanels && appSpace != nullptr;
    if (on != slot.on) {
        mevr::log::Info("world panels: the {} slot is {}",
            slotIndex == 1 ? "Insert menu" : slotIndex == 2 ? "3D cinema screen" : "flat screen",
            on ? "world-locked (stays where it appears)" : "head-locked (Halcyon's VIEW space)");
        slot = Slot{};
        slot.on = on;
    }
    if (!on) {
        return out;
    }
    if (appSpace != slot.appSpace) {
        if (slot.appSpace != nullptr) {
            slot.panel.Recenter();  // the old pose is in a space that's gone
        }
        slot.appSpace = appSpace;
    }

    // Conversations and cutscenes are one showing on the cinema screen (and the flat panel's movies inside them): ME1 flips
    // between the two modes mid-scene, and each flip was a kind change that re-placed the screen at the head.
    bool const cinema = kind == Kind::Conversation || kind == Kind::Cutscene || kind == Kind::CinemaScreen;
    int const kindId = cinema ? static_cast<int>(Kind::Cutscene) : static_cast<int>(kind);
    overlay::WorldPanelSettings settings = cinema ? overlay::ScreenPanelSettings() : overlay::WorldPanelSettings{};
    if (!cinema) {
        settings.followAfter = cfg.panelFollowDeg > 0.0f ? std::clamp(cfg.panelFollowDeg, 10.0f, 170.0f) * kDegToRad : 0.0f;
    } else {
        settings.placeYaw = BodyYaw();  // in front of the body, not of where the eyes looked as it began (NaN: the head's)
    }
    XrPosef head{};
    head.orientation = {0.0f, 0.0f, 0.0f, 1.0f};
    if (headValid) {
        head.orientation = {headOrientation[0], headOrientation[1], headOrientation[2], headOrientation[3]};
        head.position = {headPosition[0], headPosition[1], headPosition[2]};
        bool const finite = std::isfinite(head.orientation.x) && std::isfinite(head.orientation.y) &&
            std::isfinite(head.orientation.z) && std::isfinite(head.orientation.w) && std::isfinite(head.position.x) &&
            std::isfinite(head.position.y) && std::isfinite(head.position.z);
        headValid = finite;
    }
    std::uint64_t const now = GetTickCount64();
    float const dt = slot.lastMs == 0 ? 0.0f : static_cast<float>(now - slot.lastMs) / 1000.0f;
    slot.lastMs = now;

    overlay::Placement const why = slot.panel.Update(kindId, gFrame, head, headValid, settings, dt);
    XrPosef pose = slot.panel.PoseOf({viewPosition[0], viewPosition[1], viewPosition[2]});
#if defined(MEVR_WITH_HALCYON) || defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    if (kind == Kind::GalaxyMap && mevr::host::galaxy_hologram::Active()) {
        // The galaxy hologram is up (research/51 section 8): the game's own map moves back and up, a screen behind the table.
        XrVector3f const away = overlay::Rotate(pose.orientation, {0.0f, 0.0f, -1.0f});
        pose.position = {pose.position.x + away.x * 1.0f, pose.position.y + 0.75f + away.y * 1.0f, pose.position.z + away.z * 1.0f};
    }
#endif
    if (why != overlay::Placement::Kept && gPlacementLogs < kMaxPlacementLogs) {
        ++gPlacementLogs;
        XrVector3f const anchor = slot.panel.Anchor();
        mevr::log::Info("world panels: {} {}: heading {:.0f} deg ({}), eyes at ({:.2f}, {:.2f}, {:.2f}), quad at ({:.2f}, "
                        "{:.2f}, {:.2f}) m{}",
            KindName(kind), overlay::PlacementName(why), slot.panel.Yaw() / kDegToRad,
            std::isfinite(settings.placeYaw) ? "the body's" : "the head's", anchor.x, anchor.y, anchor.z,
            pose.position.x, pose.position.y, pose.position.z, headValid ? "" : " (no head yet: at the origin)");
    }
    out.space = appSpace;
    out.orientation[0] = pose.orientation.x;
    out.orientation[1] = pose.orientation.y;
    out.orientation[2] = pose.orientation.z;
    out.orientation[3] = pose.orientation.w;
    out.position[0] = pose.position.x;
    out.position[1] = pose.position.y;
    out.position[2] = pose.position.z;
    out.headLocked = false;
    return out;
}

} // namespace mevr::host::world_panels

#if defined(MEVR_WITH_HALCYON)
// LE1's seams, forwarded to world_panels (the kinds have the same values).
namespace MELEVR::MevrBridge {

void NoteWorldPanelFrame() noexcept {
    mevr::host::world_panels::NoteFrame();
}

void RecenterWorldPanels() noexcept {
    mevr::host::world_panels::Recenter();
}

} // namespace MELEVR::MevrBridge
namespace MevrSeams {
// LE1's PlacePanel: every flat panel through world_panels (the kinds have the same values); always placed, the size the
// renderer's.
PanelPose PlacePanel(PanelKind kind, OverlayFrame const& frame, float const viewPosition[3], float widthM, float heightM,
    bool /*imageReady*/) noexcept {
    mevr::host::world_panels::Pose const placed = mevr::host::world_panels::Place(
        static_cast<mevr::host::world_panels::Kind>(static_cast<int>(kind == PanelKind::ByGameMode ? PanelKind::GameMenu : kind)),
        viewPosition, frame.viewSpace, frame.appSpace, frame.headValid, frame.headOrientation, frame.headPosition);
    PanelPose out;
    out.placed = true;
    out.space = placed.space;
    for (int i = 0; i < 4; ++i) {
        out.orientation[i] = placed.orientation[i];
    }
    for (int i = 0; i < 3; ++i) {
        out.position[i] = placed.position[i];
    }
    out.headLocked = placed.headLocked;
    out.widthM = widthM;
    out.heightM = heightM;
    return out;
}
} // namespace MevrSeams
#endif
