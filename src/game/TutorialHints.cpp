// SPDX-License-Identifier: MIT
#include "game/TutorialHints.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "engine/CallFunction.hpp"
#include "engine/ProcessEvent.hpp"
#include "game/HandCalibration.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Memory.hpp"
#include "ue3/Reflect.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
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

#if defined(MEVR_GAME_LE2)
// ME2's heavy weapon tips say ours (the owner, 2026-12-03: "in me2 we should override it's tutorial tips to indicate picking up
// and the grip on the back"): the heavy weapon is drawn by both hands over the shoulders (game/Holsters' back grab), not the
// weapon wheel. Told apart by ShowHint's srDefaultText: LS36's BioSeqAct_ShowHint_1 (BioD_ProCer_150ServerRoom,
// LS36_EquipGrenadeLauncher, BioSeqVar_StrRef_3) and BIOGame.ini's TutorialWeaponWheelHint and TutorialWeaponEquipHint (the
// wheel's own tutorial, BioHintSystem.GeneratePowerWheelTutorialHint). Such a hint is shown even with hints off, and the two
// strings ShowHint reads (SFXGame.GetSimpleString of srDefaultText, then of srPCText, both before the message box gets them)
// are replaced with our text. Only with [Holsters] heavyBackGrab on (else the game's own text and the hints rule).
ue3::FieldRef gShowHintDefault{gShowHint, "srDefaultText"};
ue3::FunctionRef gGetSimpleString{"SFXGame.SFXGame.GetSimpleString", kReach};
constexpr std::int32_t kHeavyHints[] = {333755, 338686, 338688};
constexpr wchar_t kHeavyTip[] =
    L"Heavy weapon: reach both hands over your shoulders and squeeze both grips together to pull it off your back.";
int gRewriteLeft = 0;          // GetSimpleString calls inside this ShowHint still to replace
std::uint64_t gRewritten = 0;  // heavy weapon tips shown with our text
bool gRewriteReady = false;    // the post-handler is in (GetSimpleString found, no opcode of its own)

bool HeavyTip(std::uint8_t* showHintLocals) {
    if (!gRewriteReady || showHintLocals == nullptr || !hand_calibration::GetHolsters().heavyBackGrab) {
        return false;
    }
    std::int32_t const text = gShowHintDefault.Read<std::int32_t>(showHintLocals).value_or(0);
    return std::find(std::begin(kHeavyHints), std::end(kHeavyHints), text) != std::end(kHeavyHints);
}

// After each GetSimpleString inside a heavy weapon hint's ShowHint: its returned string is ours (the engine frees it as its own).
void OnSimpleStringPost(ue3::Object*, ue3::Function*, ue3::Function* caller, std::uint8_t*, void* result) {
    if (gRewriteLeft <= 0 || caller == nullptr || caller != gShowHint.Get() || result == nullptr) {
        return;
    }
    --gRewriteLeft;
    ue3::memory::OwnedString fresh{std::wstring_view(kHeavyTip)};
    if (!fresh.Valid()) {
        return;
    }
    auto* const text = static_cast<ue3::FString*>(result);
    ue3::memory::FreeString(*text);
    *text = fresh.Take();
    write_journal::Wrote("TutorialHints.heavyTip", text);
    if (gRewriteLeft == 0 && gRewritten++ == 0) {
        log::Info("hints: a heavy weapon tip shown with ours (both hands over the shoulders, both grips; [Holsters] heavyBackGrab)");
    }
}
#endif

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
bool OnAllowMessageUiCall(ue3::Object*, ue3::Function*, ue3::Function* caller, std::uint8_t* callerLocals, void* result) {
    if (result == nullptr || caller == nullptr || caller != gShowHint.Get()) return false;
#if defined(MEVR_GAME_LE2)
    gRewriteLeft = 0;
    if (HeavyTip(callerLocals)) {
        gRewriteLeft = 2;  // consoleText, then PCText
        return false;      // the game's own answer: shown as any hint is with hints on
    }
#else
    (void)callerLocals;
#endif
    if (!Hide()) return false;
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
#if defined(MEVR_GAME_LE2)
    // The heavy weapon tips (above): only a native without an opcode of its own reaches CallFunction's post-handlers.
    ue3::Function* const simple = gGetSimpleString.Get();
    if (allow == nullptr || show == nullptr || simple == nullptr || gShowHintDefault.Get() == nullptr) {
        log::Warn("hints: the heavy weapon tips keep the game's text (ShowHint, its srDefaultText or SFXGame.GetSimpleString not "
                  "found)");
    } else if (std::uint16_t const native = ue3::runtime::Get().NativeIndex(simple); native != 0) {
        log::Warn("hints: the heavy weapon tips keep the game's text (SFXGame.GetSimpleString has an opcode of its own, {}: no "
                  "post-handler sees it)", native);
    } else {
        engine::call_function::AddFramePostHandler(simple, &OnSimpleStringPost);
        gRewriteReady = true;
    }
#endif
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
