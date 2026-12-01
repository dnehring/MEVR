// SPDX-License-Identifier: MIT
#include "game/TutorialHints.hpp"

#include "core/Log.hpp"
#include "engine/CallFunction.hpp"
#include "engine/ProcessEvent.hpp"
#include "game/HandCalibration.hpp"
#include "ue3/Handles.hpp"

#include <cstdint>
#include <string>

namespace mevr::game::tutorial_hints {

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)

namespace {

// Our reflection layer (research/34); each has a row in engine/ReflectCheck (CheckTutorialHints).
constexpr auto kReach = ue3::kEveryGame;
ue3::FunctionRef gOptionDisabled{"SFXGame.BioHintSystemBase.IsHintsOptionDisabled", kReach};
ue3::FunctionRef gHintsEnabled{"SFXGame.SFXProfileSettings.AreHintsEnabled", kReach};
ue3::FieldRef gOptionDisabledReturn{gOptionDisabled, "ReturnValue"};
ue3::FieldRef gHintsEnabledReturn{gHintsEnabled, "ReturnValue"};
// The level scripts' hints (BioSeqAct_ShowHint, LS7's and LS15's) never ask the option: they reach the GUI's ShowHint, which
// returns at once when the mode manager's native ShouldAllowMessageUI() answers false (and the hint isn't forced visible). That
// question is answered false inside ShowHint only.
ue3::FunctionRef gAllowMessageUi{"SFXGame.SFXGameModeManager.ShouldAllowMessageUI", kReach};
#if defined(MEVR_GAME_LE2)
ue3::FunctionRef gShowHint{"SFXGame.MassEffectGuiManager.ShowHint", kReach};
#else
ue3::FunctionRef gShowHint{"SFXGame.SFXGUIInteraction.ShowHint", kReach};
#endif

std::uint64_t gAnswers = 0;
std::uint64_t gHintsHidden = 0;
bool gLogged = false;

bool Hide() {
    return !hand_calibration::GetGame().hints;
}

void Note(char const* how) {
    ++gAnswers;
    if (!gLogged) {
        gLogged = true;
        log::Info("hints: the game asked whether its hints are on ({}): answered off, as its own Gameplay option would "
                  "([Game] hints = 0; the profile isn't written)", how);
    }
}

// Native callers (ProcessEvent): the return value lives in the parameters.
void OnOptionDisabledEvent(ue3::Object*, ue3::Function*, void* parms, void*) {
    if (parms != nullptr && Hide() && gOptionDisabledReturn.WriteBool(parms, true)) Note("IsHintsOptionDisabled, from native code");
}
void OnHintsEnabledEvent(ue3::Object*, ue3::Function*, void* parms, void*) {
    if (parms != nullptr && Hide() && gHintsEnabledReturn.WriteBool(parms, false)) Note("AreHintsEnabled, from native code");
}

// Script callers (CallFunction): both take no parameters; a script bool is 4 bytes.
bool OnOptionDisabledCall(ue3::Object*, ue3::Function*, ue3::Function*, std::uint8_t*, void* result) {
    if (result == nullptr || !Hide()) return false;
    *static_cast<std::uint32_t*>(result) = 1;
    Note("IsHintsOptionDisabled, from script");
    return true;
}
bool OnHintsEnabledCall(ue3::Object*, ue3::Function*, ue3::Function*, std::uint8_t*, void* result) {
    if (result == nullptr || !Hide()) return false;
    *static_cast<std::uint32_t*>(result) = 0;
    Note("AreHintsEnabled, from script");
    return true;
}
// ShouldAllowMessageUI asked by ShowHint alone: false, so the hint isn't shown. Everyone else's question keeps the game's answer.
bool OnAllowMessageUiCall(ue3::Object*, ue3::Function*, ue3::Function* caller, std::uint8_t*, void* result) {
    if (result == nullptr || !Hide() || caller == nullptr || caller != gShowHint.Get()) return false;
    *static_cast<std::uint32_t*>(result) = 0;
    if (gHintsHidden++ == 0) {
        log::Info("hints: a hint the game was about to show was hidden (ShowHint's ShouldAllowMessageUI answered false; [Game] "
                  "hints = 0)");
    }
    return true;
}

bool gStarted = false;

} // namespace

bool TryStartup() {
    ue3::Function* const disabled = gOptionDisabled.Get();
    ue3::Function* const enabled = gHintsEnabled.Get();
    if (disabled != nullptr && gOptionDisabledReturn.Get() != nullptr) {
        engine::process_event::AddPostHandler(disabled, &OnOptionDisabledEvent);
        engine::call_function::AddAnswerHandler(disabled, &OnOptionDisabledCall);
    }
    if (enabled != nullptr && gHintsEnabledReturn.Get() != nullptr) {
        engine::process_event::AddPostHandler(enabled, &OnHintsEnabledEvent);
        engine::call_function::AddAnswerHandler(enabled, &OnHintsEnabledCall);
    }
    ue3::Function* const allow = gAllowMessageUi.Get();
    ue3::Function* const show = gShowHint.Get();
    if (allow != nullptr && show != nullptr) {
        engine::call_function::AddAnswerHandler(allow, &OnAllowMessageUiCall);
    }
    gStarted = disabled != nullptr || enabled != nullptr || (allow != nullptr && show != nullptr);
    if (!gStarted) {
        log::Warn("hints: none of the hint questions resolved (IsHintsOptionDisabled, AreHintsEnabled, ShowHint's "
                  "ShouldAllowMessageUI): the game's tutorial hints stay as its own option says");
        return false;
    }
    log::Info("hints: the game's tutorial hints {} in VR ([Game] hints; IsHintsOptionDisabled {}, AreHintsEnabled {}, "
              "ShowHint's ShouldAllowMessageUI {})",
        Hide() ? "off" : "as the game's own option says", disabled != nullptr ? "answered" : "not found",
        enabled != nullptr ? "answered" : "not found", allow != nullptr && show != nullptr ? "answered" : "not found");
    return true;
}

#else

bool TryStartup() {
    return false;
}

#endif

} // namespace mevr::game::tutorial_hints
