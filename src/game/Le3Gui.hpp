// SPDX-License-Identifier: MIT
#pragma once
#include "ue3/Types.hpp"
#include <cstdint>
#include <string>

// LE3's GFx movie manager replaces BioSFManager/BioSFPanel. Game thread only.
// Contracts: installed SFXGame.pcc + LE3 SDK metadata; research/le3-native-gui.md.
namespace mevr::game::le3_gui {
ue3::Object* Manager();
ue3::Object* FocusMovie();
ue3::Object* Browser(ue3::Object* manager);
std::string Tag(ue3::Object* movie);
// The player's open intro-text movie (BioSFHandler_IntroText: ME3 prologue's text crawl, never the focused movie), found as the
// game finds it (SFXGUIInteraction.GetMovie with the interaction's MovieTag_IntroText); nullptr when none is open.
ue3::Object* IntroText();
bool PageAllowed(ue3::Object* browser, std::uint8_t type);
// Read-only, on demand: verified HUD clips in native stage/local coordinates; never a crop/placement claim.
std::string HudReport(bool parents = false);
// Tests (`mevr guimouse locker`, lane BETA12, T39): the armour locker's screen opened as the locker opens it
// (SFXGUIInteraction.ShowPersonalizationGUI for the player's controller), to reach it by script without walking to the cabin.
std::string ShowLocker();
}
