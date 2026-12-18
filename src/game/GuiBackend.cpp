// SPDX-License-Identifier: MIT
#include "game/GuiBackend.hpp"

#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"
#if defined(MEVR_GAME_LE3)
#include "game/Le3Gui.hpp"
#endif

namespace mevr::game::gui_backend {
namespace {

#if !defined(MEVR_GAME_LE3)
ue3::FieldRef gScaleFormManager{"Engine.PlayerController", "m_oCachedScaleFormManager", ue3::kEveryGame};
ue3::FieldRef gFocusPanel{"Engine.BioSFManager", "m_FocusPanel", ue3::kEveryGame};
ue3::FieldRef gPanelTag{"Engine.BioSFPanel", "nmTag", ue3::kEveryGame};
ue3::FieldRef gPanelHandler{"Engine.BioSFPanel", "m_DefaultHandler", ue3::kEveryGame};
#endif

} // namespace

ue3::Object* Manager() {
    if (!ue3::runtime::Up()) return nullptr;
#if defined(MEVR_GAME_LE3)
    return le3_gui::Manager();
#else
    ue3::Object* const pc = player::Controller();
    ue3::Object* const mgr = pc != nullptr ? gScaleFormManager.Read<ue3::Object*>(pc).value_or(nullptr) : nullptr;
    return mgr != nullptr && ue3::runtime::IsAlive(mgr) ? mgr : nullptr;
#endif
}

FocusSurface Focused() {
    FocusSurface out;
    if (!ue3::runtime::Up()) return out;
#if defined(MEVR_GAME_LE3)
    out.surface = le3_gui::FocusMovie();
    out.handler = out.surface;
    out.tag = le3_gui::Tag(out.surface);
#else
    ue3::Object* const manager = Manager();
    ue3::Object* const panel = manager != nullptr ? gFocusPanel.Read<ue3::Object*>(manager).value_or(nullptr) : nullptr;
    if (panel != nullptr && ue3::runtime::IsAlive(panel)) {
        out.surface = panel;
        out.handler = gPanelHandler.Read<ue3::Object*>(panel).value_or(nullptr);
        out.tag = Tag(panel);
    }
#endif
    return out;
}

ue3::Object* FocusSurfaceObject() {
    return Focused().surface;
}

std::string Tag(ue3::Object* surface) {
    if (surface == nullptr || !ue3::runtime::Up() || !ue3::runtime::IsAlive(surface)) return {};
#if defined(MEVR_GAME_LE3)
    return le3_gui::Tag(surface);
#else
    if (auto const tag = gPanelTag.Read<ue3::Name>(surface)) {
        return ue3::runtime::Get().ToString(*tag);
    }
    return {};
#endif
}

ue3::Object* IntroText() {
#if defined(MEVR_GAME_LE3)
    return le3_gui::IntroText();
#else
    return nullptr;
#endif
}

#if defined(MEVR_GAME_LE3)
ue3::Object* Browser(ue3::Object* manager) { return le3_gui::Browser(manager); }
bool PageAllowed(ue3::Object* browser, std::uint8_t type) { return le3_gui::PageAllowed(browser, type); }
std::string HudReport(bool parents) { return le3_gui::HudReport(parents); }
std::string ShowLocker() { return le3_gui::ShowLocker(); }
#endif

} // namespace mevr::game::gui_backend
