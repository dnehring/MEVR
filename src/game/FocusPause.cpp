// SPDX-License-Identifier: MIT
#include "game/FocusPause.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "engine/ProcessEvent.hpp"
#include "game/HandCalibration.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <cstdint>
#include <format>
#include <string>

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "core/Ini.hpp"

#include <Windows.h>

#include <algorithm>
#include <optional>
#include <sstream>
#include <vector>
#endif

namespace mevr::game::focus_pause {

#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)

namespace {

// ME1's handles are its modules' (its own tables); ME2's and ME3's every game's: their BioWorldInfo.Tick is ME1's, word for word
// in what it does here (read from the installed SFXGame.pcc, 2026-11-28, lane BETA13, research/95 section 2): without focus, with
// m_bAllowBrowserWheel and a game mode that CanPause, it stops the storm, sets m_bPausedByFocusLoss and freezes the world
// (ME2 bPlayersOnly = TRUE; ME3 PauseGame(TRUE), whose body is bPlayersOnly = bPause outside multiplayer).
// Our reflection layer (research/34); each has a row in engine/ReflectCheck.
#if defined(MEVR_GAME_LE1)
ue3::FunctionRef gWorldTick{"SFXGame.BioWorldInfo.Tick"};
ue3::FieldRef gPausedByFocusLoss{"SFXGame.BioWorldInfo", "m_bPausedByFocusLoss"};
ue3::FieldRef gPlayersOnly{"Engine.WorldInfo", "bPlayersOnly"};
#else
constexpr auto kReach = ue3::kEveryGame;
ue3::FunctionRef gWorldTick{"SFXGame.BioWorldInfo.Tick", kReach};
ue3::FieldRef gPausedByFocusLoss{"SFXGame.BioWorldInfo", "m_bPausedByFocusLoss", kReach};
ue3::FieldRef gPlayersOnly{"Engine.WorldInfo", "bPlayersOnly", kReach};
#endif

std::uint64_t gUndone = 0;
bool gLogged = false;

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
// The sequels' check (`mevr focus`, research/95 section 2): what the world says, a session override of [Game] pauseUnfocused, and
// the window's focus moved away for a few seconds to a 1x1 window of our own in the game's process (never another program's).
ue3::FunctionRef gHasFocus{"SFXGame.BioWorldInfo.HasFocus", kReach};
ue3::FieldRef gAllowBrowserWheel{"SFXGame.BioWorldInfo", "m_bAllowBrowserWheel", kReach};
std::optional<bool> gKeepOverride;  // `mevr focus pause keep|undo|auto` (this session)
std::uint64_t gTicks = 0;           // BioWorldInfo.Tick seen
std::uint64_t gPausedTicks = 0;     // ... with m_bPausedByFocusLoss set after it (kept or undone)
ue3::Object* gWorld = nullptr;      // the last world that ticked (identity only; read again through IsAlive)
HWND gAwayWindow = nullptr;
HWND gGameWindow = nullptr;
ULONGLONG gAwayUntilMs = 0;
constexpr wchar_t kAwayClass[] = L"MEVRFocusAway";
bool gAwayClassRegistered = false;

bool KeepsPause() {
    return gKeepOverride.value_or(hand_calibration::GetGame().pauseUnfocused);
}

bool GameInFront() {
    DWORD pid = 0;
    HWND const window = GetForegroundWindow();
    return window != nullptr && GetWindowThreadProcessId(window, &pid) != 0 && pid == GetCurrentProcessId();
}

void EndAway(char const* why) {
    if (gAwayWindow == nullptr) {
        return;
    }
    if (gGameWindow != nullptr && IsWindow(gGameWindow)) {
        SetForegroundWindow(gGameWindow);
    }
    DestroyWindow(gAwayWindow);
    gAwayWindow = nullptr;
    log::Info("focus pause: the game's window has the focus again ({}; in front: {})", why, GameInFront() ? "yes" : "no");
}

// `mevr focus lose <s>`: the game's own windows told they lost the activation and the keyboard focus (the messages Windows sends
// them when another program comes in front), and told they have them again after `seconds`. The real loss needs the game in
// front first (`away`); a fake-headset run's game usually isn't, yet its BioWorldInfo.HasFocus stays true until a deactivation
// reaches its window (2026-11-28 on ME3: in front no, HasFocus yes). Only this process's top-level windows get the messages.
std::vector<HWND> OwnWindows() {
    std::vector<HWND> windows;
    EnumWindows(
        [](HWND w, LPARAM out) -> BOOL {
            DWORD pid = 0;
            if (GetWindowThreadProcessId(w, &pid) != 0 && pid == GetCurrentProcessId() && IsWindowVisible(w) &&
                GetWindow(w, GW_OWNER) == nullptr) {
                reinterpret_cast<std::vector<HWND>*>(out)->push_back(w);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&windows));
    return windows;
}
std::vector<HWND> gToldLost;
ULONGLONG gLostUntilMs = 0;
HWND gFocusBefore = nullptr;  // the game thread's keyboard focus before `lose` (GetFocus)
void TellFocus(bool has) {
    std::vector<HWND> const windows = has ? gToldLost : OwnWindows();
    HWND const focusWas = GetFocus();
    if (!has) {
        gFocusBefore = focusWas;
        SetFocus(nullptr);  // the game thread's own keyboard focus: what the viewport's focus test reads [verify]
    }
    for (HWND w : windows) {
        if (!IsWindow(w)) {
            continue;
        }
        SendMessageW(w, WM_ACTIVATEAPP, has ? TRUE : FALSE, 0);
        SendMessageW(w, WM_ACTIVATE, has ? WA_ACTIVE : WA_INACTIVE, 0);
        SendMessageW(w, has ? WM_SETFOCUS : WM_KILLFOCUS, 0, 0);
    }
    if (has && gFocusBefore != nullptr && IsWindow(gFocusBefore)) {
        SetFocus(gFocusBefore);
    }
    log::Info("focus pause: {} window(s) of the game's told {} (`mevr focus lose`; the thread's focus was 0x{:X}, now 0x{:X})",
        windows.size(), has ? "they have the focus again" : "they lost the focus", reinterpret_cast<std::uintptr_t>(focusWas),
        reinterpret_cast<std::uintptr_t>(GetFocus()));
    gToldLost = has ? std::vector<HWND>{} : windows;
}

std::string StartAway(double seconds) {
    if (gAwayWindow != nullptr) {
        return "focus: already away";
    }
    HWND const front = GetForegroundWindow();
    DWORD pid = 0;
    if (front == nullptr || GetWindowThreadProcessId(front, &pid) == 0 || pid != GetCurrentProcessId()) {
        return "focus: the game's window isn't in front, so it has no focus already (nothing moved)";
    }
    HINSTANCE const exe = GetModuleHandleW(nullptr);  // DefWindowProcW is user32's: nothing of the mod's DLL runs in it
    if (!gAwayClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = exe;
        wc.lpszClassName = kAwayClass;
        gAwayClassRegistered = RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }
    gAwayWindow = gAwayClassRegistered ? CreateWindowExW(WS_EX_TOOLWINDOW, kAwayClass, L"", WS_POPUP | WS_VISIBLE, 0, 0, 1, 1, nullptr,
                                             nullptr, exe, nullptr)
                                       : nullptr;
    if (gAwayWindow == nullptr) {
        return std::format("focus: couldn't make the window to move the focus to (error {})", GetLastError());
    }
    gGameWindow = front;
    SetForegroundWindow(gAwayWindow);
    SetFocus(gAwayWindow);
    gAwayUntilMs = GetTickCount64() + static_cast<ULONGLONG>(std::clamp(seconds, 1.0, 60.0) * 1000.0);
    log::Info("focus pause: the focus moved to a window of ours for {:.0f} s (`mevr focus away`; in front: the game {})",
        std::clamp(seconds, 1.0, 60.0), GameInFront() && GetForegroundWindow() == front ? "still" : "no longer");
    return std::format("focus: away for {:.0f} s", std::clamp(seconds, 1.0, 60.0));
}
#endif

void OnWorldTick(ue3::Object* world, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (gAwayWindow != nullptr && GetTickCount64() >= gAwayUntilMs) {
        EndAway("its time is up");
    }
    if (!gToldLost.empty() && GetTickCount64() >= gLostUntilMs) {
        TellFocus(true);
    }
    if (world != nullptr) {
        gWorld = world;
        ++gTicks;
        if (gPausedByFocusLoss.ReadBool(world).value_or(false)) {
            ++gPausedTicks;
        }
    }
    if (world == nullptr || KeepsPause() || !gPausedByFocusLoss.ReadBool(world).value_or(false)) {
        return;
    }
#else
    if (world == nullptr || hand_calibration::GetGame().pauseUnfocused || !gPausedByFocusLoss.ReadBool(world).value_or(false)) {
        return;
    }
#endif
    gPausedByFocusLoss.WriteBool(world, false);
    gPlayersOnly.WriteBool(world, false);
    if (void* const field = gPlayersOnly.Address(world)) {
        write_journal::Wrote("FocusPause.bPlayersOnly", field, 4);
    }
    if (void* const field = gPausedByFocusLoss.Address(world)) {
        write_journal::Wrote("FocusPause.m_bPausedByFocusLoss", field, 4);
    }
    ++gUndone;
    if (!gLogged) {
        gLogged = true;
        log::Info("focus pause: the game window lost focus and the game froze the world; [Game] pauseUnfocused = 0: running on");
    }
}

} // namespace

bool TryStartup() {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    ue3::Function* const tick = ue3::runtime::Up() ? gWorldTick.Get() : nullptr;  // the sequels' layer: Up, never Ready (LE1's tables)
#else
    ue3::Function* const tick = ue3::runtime::Ready() ? gWorldTick.Get() : nullptr;
#endif
    if (tick == nullptr || gPausedByFocusLoss.Get() == nullptr || gPlayersOnly.Get() == nullptr) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        log::Warn("focus pause: BioWorldInfo.Tick or its fields not found (Tick {}, m_bPausedByFocusLoss {}, bPlayersOnly {}): "
                  "the game pauses when its window loses focus, as always",
            tick != nullptr ? "found" : "missing", gPausedByFocusLoss.Get() != nullptr ? "found" : "missing",
            gPlayersOnly.Get() != nullptr ? "found" : "missing");
#else
        log::Warn("focus pause: BioWorldInfo.Tick or its fields not found: the game pauses when its window loses focus, as always");
#endif
        return false;
    }
    engine::process_event::AddPostHandler(tick, &OnWorldTick);
    return true;
}

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
std::string StatusJson() {
    ue3::Object* const world = gWorld != nullptr && ue3::runtime::IsAlive(gWorld) ? gWorld : nullptr;
    auto flag = [&](ue3::FieldRef& field) {
        std::optional<bool> const v = world != nullptr ? field.ReadBool(world) : std::nullopt;
        return v ? (*v ? "true" : "false") : "null";
    };
    std::string hasFocus = "null";
    if (ue3::Function* const f = world != nullptr ? gHasFocus.Get() : nullptr) {
        ue3::Params parms(ue3::runtime::Get(), f);
        if (parms.Valid() && ue3::runtime::Call(world, f, parms)) {
            std::optional<bool> const v = parms.ReturnBool();
            hasFocus = v ? (*v ? "true" : "false") : "null";
        }
    }
    return std::format("{{\"pauseUnfocused\": {}, \"keepsPause\": {}, \"undone\": {}, \"ticks\": {}, \"pausedTicks\": {}, "
                       "\"inFront\": {}, \"hasFocus\": {}, \"pausedByFocusLoss\": {}, \"playersOnly\": {}, \"allowBrowserWheel\": {}, "
                       "\"away\": {}}}",
        hand_calibration::GetGame().pauseUnfocused ? "true" : "false", KeepsPause() ? "true" : "false", gUndone, gTicks, gPausedTicks,
        GameInFront() ? "true" : "false", hasFocus, flag(gPausedByFocusLoss), flag(gPlayersOnly), flag(gAllowBrowserWheel),
        gAwayWindow != nullptr ? "true" : "false");
}

std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string sub, value;
    words >> sub >> value;
    if (sub == "away") {
        double const seconds = ini::Number(value).value_or(8.0);
        return StartAway(seconds > 0.0 ? seconds : 8.0);
    }
    if (sub == "lose") {
        if (!gToldLost.empty()) {
            return "focus: already told lost";
        }
        double const seconds = std::clamp(ini::Number(value).value_or(8.0), 1.0, 60.0);
        TellFocus(false);
        gLostUntilMs = GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000.0);
        return std::format("focus: the game's windows told they lost the focus for {:.0f} s", seconds);
    }
    if (sub == "back") {
        EndAway("`mevr focus back`");
        if (!gToldLost.empty()) {
            TellFocus(true);
        }
        return "focus: " + StatusJson();
    }
    if (sub == "pause") {
        if (value == "keep") {
            gKeepOverride = true;
        } else if (value == "undo") {
            gKeepOverride = false;
        } else if (value == "auto") {
            gKeepOverride.reset();
        } else {
            return "usage: mevr focus pause keep|undo|auto";
        }
        log::Info("focus pause: `mevr focus pause {}`: the game's own pause without focus is {} this session", value,
            KeepsPause() ? "kept" : "undone");
        return "focus: " + StatusJson();
    }
    if (!sub.empty()) {
        return "usage: mevr focus [lose <seconds> | away <seconds> | back | pause keep|undo|auto]";
    }
    return "focus: " + StatusJson();
}

void Shutdown() {
    EndAway("the mod unloads");
    if (!gToldLost.empty()) {
        TellFocus(true);
    }
    if (gAwayClassRegistered) {
        UnregisterClassW(kAwayClass, GetModuleHandleW(nullptr));
        gAwayClassRegistered = false;
    }
    gUndone = 0;
    gLogged = false;
    gKeepOverride.reset();
    gTicks = 0;
    gPausedTicks = 0;
    gWorld = nullptr;
    gWorldTick.Reset();
    gPausedByFocusLoss.Reset();
    gPlayersOnly.Reset();
    gHasFocus.Reset();
    gAllowBrowserWheel.Reset();
}
#else
std::string StatusJson() {
    return std::format("{{\"pauseUnfocused\": {}, \"undone\": {}}}", hand_calibration::GetGame().pauseUnfocused ? "true" : "false", gUndone);
}

void Shutdown() {
    gUndone = 0;
    gLogged = false;
    gWorldTick.Reset();
    gPausedByFocusLoss.Reset();
    gPlayersOnly.Reset();
}
#endif

#else

bool TryStartup() {
    return false;
}

std::string StatusJson() {
    return "null";
}

void Shutdown() {}

#endif

} // namespace mevr::game::focus_pause
