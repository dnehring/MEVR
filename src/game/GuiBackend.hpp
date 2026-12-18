// SPDX-License-Identifier: MIT
#pragma once

#include "ue3/Types.hpp"

#include <cstdint>
#include <string>

// Unified Scaleform / GFx GUI backend across the trilogy:
//   - LegacyGuiBackend (LE1/LE2): Engine.PlayerController.m_oCachedScaleFormManager -> BioSFManager / BioSFPanel
//   - Le3GuiBackend (LE3): SFXGame.BioPlayerController.GetSFXUIController -> SFXGUIInteraction / SFXGUIMovie
// Keeps game/Le3Gui.hpp intact as a thin LE3 compatibility layer for callers (including Codex-owned dialogue).
// Game thread only.
namespace mevr::game::gui_backend {

struct FocusSurface {
    ue3::Object* surface = nullptr;  // BioSFPanel (LE1/LE2) or SFXGUIMovie (LE3)
    ue3::Object* handler = nullptr;  // BioSFPanel.m_DefaultHandler (LE1/LE2) or SFXGUIMovie (LE3)
    std::string tag;
};

ue3::Object* Manager();
FocusSurface Focused();
ue3::Object* FocusSurfaceObject();
std::string Tag(ue3::Object* surface);
ue3::Object* IntroText();

#if defined(MEVR_GAME_LE3)
ue3::Object* Browser(ue3::Object* manager);
bool PageAllowed(ue3::Object* browser, std::uint8_t type);
std::string HudReport(bool parents = false);
std::string ShowLocker();
#endif

} // namespace mevr::game::gui_backend
