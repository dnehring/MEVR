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
constexpr wchar_t kHeavyTip[] =
    L"Heavy weapon: reach both hands over your shoulders and squeeze both grips together to pull it off your back.";
// The squad's lessons say ours too (the owner, 2026-12-20: "the custom buttons not being obvious in me2 ... a better tutorial
// message indicating the right analog stick click to select the skill. Also ordering the squad"). Lazarus' LS65
// (BioD_ProCer_200Catwalk, LS65_PullTuto_Spawn_Wave_2: BioSeqVar_StrRef_1 = 335129, "RB: hold to access the Power Wheel", PC
// 339293) and the game wheel's tutorial (BIOGame.ini's TutorialPull/OverloadSelect/HighlightHint) name the game's power wheel;
// VR's is the right stick click's squad power wheel at the right hand (docs/systems/powers.md). Freedom's Progress
// (BioD_ProFre_400Turrets, Follower_Direction_Ambients: BioSeqVar_StrRef_0 = 242463, "D-pad left/right: send your squad members
// to separate waypoints", PC 339317) names the D-pad; VR's is Y's arc from the left hand (docs/systems/squad.md). The ids were
// read from the installed BIOGame_INT.tlk and the packages (tools/conversation-scan --sequence) on 2026-12-20.
constexpr wchar_t kSquadPowersTip[] =
    L"Squad powers: click the right stick to open your squad's powers at your right hand. Point at a power with your hand or the "
    L"right stick, then press A to give the order.";
constexpr wchar_t kSquadPullSelectTip[] = L"Point at Pull with your right hand or the right stick.";
constexpr wchar_t kSquadPullUseTip[] = L"Press A to order Pull.";
constexpr wchar_t kSquadOverloadSelectTip[] = L"Point at Overload with your right hand or the right stick.";
constexpr wchar_t kSquadOverloadUseTip[] = L"Press A to order Overload.";
constexpr wchar_t kSquadMoveTip[] =
    L"Squad orders: hold Y and move your left hand to pick who goes, then aim the arc and let go to send them there. Double-tap "
    L"Y to call them back.";
struct Rewrite {
    std::int32_t defaultText;  // ShowHint's srDefaultText
    wchar_t const* text;
    bool heavy;                // only with [Holsters] heavyBackGrab on
    char const* what;          // for the log
};
constexpr Rewrite kRewrites[] = {
    {333755, kHeavyTip, true, "a heavy weapon tip"},
    {338686, kHeavyTip, true, "a heavy weapon tip"},
    {338688, kHeavyTip, true, "a heavy weapon tip"},
    {335129, kSquadPowersTip, false, "the squad power lesson (the right stick click)"},
    {338634, kSquadPullSelectTip, false, "the squad power lesson (pick Pull)"},
    {338639, kSquadPullUseTip, false, "the squad power lesson (order Pull)"},
    {338682, kSquadOverloadSelectTip, false, "the squad power lesson (pick Overload)"},
    {338684, kSquadOverloadUseTip, false, "the squad power lesson (order Overload)"},
    {242463, kSquadMoveTip, false, "the squad order lesson (Y's arc)"},
};
int gRewriteLeft = 0;                // GetSimpleString calls inside this ShowHint still to replace
Rewrite const* gRewrite = nullptr;   // what they are replaced with
std::uint64_t gRewritten = 0;        // hints shown with our text
bool gRewriteReady = false;          // the post-handler is in (GetSimpleString found, no opcode of its own)

Rewrite const* RewriteFor(std::uint8_t* showHintLocals) {
    if (!gRewriteReady || showHintLocals == nullptr) {
        return nullptr;
    }
    std::int32_t const text = gShowHintDefault.Read<std::int32_t>(showHintLocals).value_or(0);
    auto const it = std::find_if(std::begin(kRewrites), std::end(kRewrites),
                                 [text](Rewrite const& r) { return r.defaultText == text; });
    if (it == std::end(kRewrites) || (it->heavy && !hand_calibration::GetHolsters().heavyBackGrab)) {
        return nullptr;
    }
    return it;
}

// After each GetSimpleString inside a rewritten hint's ShowHint: its returned string is ours (the engine frees it as its own).
void OnSimpleStringPost(ue3::Object*, ue3::Function*, ue3::Function* caller, std::uint8_t*, void* result) {
    if (gRewriteLeft <= 0 || gRewrite == nullptr || caller == nullptr || caller != gShowHint.Get() || result == nullptr) {
        return;
    }
    --gRewriteLeft;
    ue3::memory::OwnedString fresh{std::wstring_view(gRewrite->text)};
    if (!fresh.Valid()) {
        return;
    }
    auto* const text = static_cast<ue3::FString*>(result);
    ue3::memory::FreeString(*text);
    *text = fresh.Take();
    write_journal::Wrote("TutorialHints.rewrite", text);
    if (gRewriteLeft == 0) {
        ++gRewritten;
        log::Info("hints: {} shown with ours (hint {}; {} so far)", gRewrite->what, gRewrite->defaultText, gRewritten);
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
    gRewrite = RewriteFor(callerLocals);
    if (gRewrite != nullptr) {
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
    // The rewritten tips (above): only a native without an opcode of its own reaches CallFunction's post-handlers.
    ue3::Function* const simple = gGetSimpleString.Get();
    if (allow == nullptr || show == nullptr || simple == nullptr || gShowHintDefault.Get() == nullptr) {
        log::Warn("hints: the heavy weapon and squad tips keep the game's text (ShowHint, its srDefaultText or "
                  "SFXGame.GetSimpleString not found)");
    } else if (std::uint16_t const native = ue3::runtime::Get().NativeIndex(simple); native != 0) {
        log::Warn("hints: the heavy weapon and squad tips keep the game's text (SFXGame.GetSimpleString has an opcode of its "
                  "own, {}: no post-handler sees it)", native);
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
