// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/OmniRail.hpp"
#include "plugin/WorldUi.hpp"

#include <openxr/openxr.h>

#include <optional>
#include <string>

struct ID3D11Device;
struct ID3D11DeviceContext;

// The omni-tool's rail in the host (research/57): the column of the game's screens on the selected side of the screen projected from
// the left wrist (or alone on the wrist), drawn with the main menu's RmlUi (assets/menu/omnitool.rml, a second context of
// plugin/menu's Ui) into a quad of its own. Its entries ask the mod to open a screen through the main menu's request slot
// (HostServices v19: vr::game_menu::Action); a controller's ray or the index fingertip is its mouse (vr::game_pointer). Tapping
// the left wrist with the right index fingertip opens and closes it (vr::omni_rail::Tap). The rules: core/vr/OmniRail.
namespace mevr::host::omni_rail {

struct Frame {
    XrSession session = XR_NULL_HANDLE;
    XrSpace appSpace = XR_NULL_HANDLE;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    bool headValid = false;
    XrVector3f eyes{};                          // app space
    std::optional<world_ui::Shown> screen;      // the game's screen this frame (on the wrist or in the room), if any
    bool wristValid = false;
    XrVector3f wrist{};                         // the left wrist's point (the HUD's wrist piece), app space: the tap's target
    std::optional<XrVector3f> display;          // the omni-tool's display on Shepard's arm (the mod's), app space: the rail
                                                // alone stands there when known
    std::optional<vr::omni_rail::Body> body;    // Shepard's drawn arms (the mod's, HudPieces): the tap's target and fingertip
    bool gunDrawn = false;                      // the mod's gun panel shows: no tap
    int gameMode = -1;                          // the game mode Halcyon last read (0 on foot, 7 the game's screens)
    bool gameScreenUp = false;                  // a game screen is up that isn't `screen` (ME2's on Halcyon's flat panel until
                                                // its world UI): Close and the closing tap close it too
    bool othersOwnInput = false;                // our main menu, Halcyon's menu or the calibration is up
};

// Every frame from the overlays (render thread). nullptr while the rail isn't shown.
XrCompositionLayerQuad const* Layer(Frame const& frame);
// The wrist tap's target (vr::omni_rail::TargetLookFor), as this frame's Layer call left it: nullptr while hidden.
XrCompositionLayerQuad const* TargetLayer();
// The rail opened or closed from elsewhere (the main menu's button, a test). Any thread.
void Toggle(char const* why);
// Present thread: release UI presses and close visibility; session swapchains remain usable after STOPPING/READY.
void HideForSessionStop();
// Present thread: play space recentered; discard cached lastPanel/slide poses in the old space.
void Recentered();
// A controller's ray is on the rail or a press on it is held: its trigger is ours, kept from the game. Any thread.
bool OwnsTriggers();
// The rail is shown (alone on the wrist or beside a screen): the mod puts the game's omni-tool on Shepard's arm for it
// (HostServices::mainMenu's kOmniRailOpen). Any thread.
bool Shown();
// For snapshots. Any thread.
std::string StatusJson();

} // namespace mevr::host::omni_rail
