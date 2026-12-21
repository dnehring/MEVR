// SPDX-License-Identifier: MIT
// What each row of our main menu drives (plugin/MainMenuSettings.hpp, research/28 section 4).

#include "plugin/MainMenuSettings.hpp"
#include "core/vr/MakoSeat.hpp"

// One menu for both games (docs/le2-continuation-plan.md M4.1, research/le2-menus.md): LE1's host has Halcyon's LE1 renderer
// (its VrConfig, profiles and render size) and the LE1 host's modules the rows drive (the colour, the voice, OpenAL Soft, the
// frame probe, MEVR Setup's requests); ME2's host has Halcyon's ME2 renderer, whose rows go through plugin/Renderer.hpp's
// MenuRows, and none of those modules yet: their rows stand down there (the document greys them out with `le2`).
#if defined(MEVR_WITH_HALCYON)
#define MEVR_MENU_LE1 1
#include "halcyon/le1/d3d_capture.h"
#include "halcyon/le1/mevr_bridge.h"
#include "halcyon/le1/vr_config.h"
#include "halcyon/le1/vr_menu.h"
#include "halcyon/le1/xr_session.h"
#include "plugin/MevrMenu.hpp"
#include "plugin/OpenAlSoft.hpp"
#include "plugin/PerfProbe.hpp"
#include "plugin/ReportRequest.hpp"
#include "plugin/SteamVrSmoothingRequest.hpp"
#include "plugin/Voice.hpp"
#else
#include "core/vr/RenderTarget.hpp"  // the sequels' render target from the headset (FirstStartEyeSize, SetResolution)
#include "halcyon/MevrSeams.h"
#include "plugin/ArmSample.hpp"
#include "plugin/HudPanel.hpp"
#include "plugin/MenusLe2.hpp"
#endif
// The colour correction (plugin/Colour, research/27): in both hosts (ME2's eye copy since fc24c20d, research/le2-picture.md).
#include "plugin/Colour.hpp"
// Report a problem and the crash offer (research/33 section 8): in every host; MEVR Setup's copy in that game's ASI folder
// writes the zip for the game it sits in (docs/trilogy-plan.md T52).
#include "plugin/ReportRequest.hpp"

#include "core/I18n.hpp"
#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/CalibrationFile.hpp"
#include "core/vr/CheekyNeuralRendering.hpp"
#include "plugin/NeuralRenderingOpenXR.hpp"
#include "core/vr/CineScreen.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/ConversationWorld.hpp"
#include "core/vr/GunHold.hpp"
#include "core/vr/ManualCalibration.hpp"
#include "core/vr/HeldVisibility.hpp"  // the sequels' Draw burst limit (MenuChoice, the budgets)
#include "core/vr/PerformanceModes.hpp"
#include "core/vr/WorldUi.hpp"
#include "plugin/Calibration.hpp"
#include "plugin/HeadsetTour.hpp"
#include "plugin/MainMenu.hpp"  // the top bar's Leave: the mod's word (research/28 "Leave")
#include "plugin/Renderer.hpp"
#include "plugin/TestLoop.hpp"
#include "plugin/Voice.hpp"

#include "mevr/BuildInfo.hpp"  // MEVR_GIT_COMMIT, About (generated: tools/cmake/BuildInfo.cmake)
#include "mevr/Version.hpp"    // MEVR_VERSION, About (generated from CMake's project(VERSION))
#include "core/vr/SettingsFile.hpp"
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
#include "plugin/DepthCapture.hpp"
#endif
#if defined(MEVR_STEREO_NGX)
#include "core/d3d11/StereoDlss.hpp"
#include "plugin/DepthLayer.hpp"
#endif
#include "plugin/SetupRequest.hpp"
#include "engine/SettingsFile.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <map>
#include <optional>
#include <vector>

namespace mevr::host::main_menu {
namespace {

namespace ms = vr::menu_settings;
using mevr::i18n::Tr;   // core/I18n: the selected language (docs/systems/localization.md)
using mevr::i18n::TrF;
#if !defined(MEVR_MENU_LE1)
namespace rt = vr::render_target;
#endif
namespace cv = vr::colour;

constexpr std::uint64_t kSliderRestMs = 300;    // a slider's value is written once it has rested this long
constexpr std::uint64_t kColourRestMs = 400;
constexpr std::uint64_t kResolutionRestMs = 600;  // the render resolution slider: one write once the drag has settled
constexpr std::uint64_t kHalcyonRestMs = 2000;  // Halcyon's profile saved this long after the last change
constexpr std::uint64_t kResetArmMs = 4000;
constexpr float kCineDepthFull = 0.010f;          // [Cinematics] depth at the menu's 100% (core/vr/CineScreen's default; 150% is
                                                   // the first default, 1.5%, which the owner found cross-eyed)
constexpr float kCineWheelWidthM = 0.40f;         // [Cinematics] wheelWidthM at the menu's 100% (game/ConversationWorld's default)
constexpr std::uint64_t kMeasureTimeoutMs = 30000;

std::uint64_t Now() {
    return GetTickCount64();
}

// The weapon sight picture's default barrel pitch for these controllers (research/126; the mod's
// body_calibration::FixedPitch less the Gun angle): the controller type's, else the runtime's aim pose less a margin.
float DefaultGunPitch(std::string const& key) {
    namespace gh = vr::gun_hold;
    std::optional<float> aimPitch;
    vr::controllers::State const controllers = vr::controllers::Latest();
    if (controllers.active && controllers.right.gripValid && controllers.right.aimValid) {
        aimPitch = gh::AimPosePitch(controllers.right.grip.orientation, controllers.right.aim.orientation);
    }
    return gh::DefaultPitch(key, aimPitch);
}

namespace nr = vr::cheeky_nr;

// The standalone DLL owns the attachment and the OpenXR layer. Use its public exports once loaded.
struct CheekyHost {
    using Snapshot = bool (*)(char*, std::uint32_t);
    using Command = bool (*)(const char*);
    Snapshot snapshot = nullptr;
    Command command = nullptr;

    explicit CheekyHost(HMODULE module)
        : snapshot(reinterpret_cast<Snapshot>(GetProcAddress(module, "CheekyHost_Snapshot"))),
          command(reinterpret_cast<Command>(GetProcAddress(module, "CheekyHost_Command"))) {}

};

nr::State ReadNeuralRendering() {
    namespace xr = mevr::host::neural_xr;
    CheekyHost::Snapshot snapshot = nullptr;
    if (xr::ready.load(std::memory_order_acquire)) {
        snapshot = xr::snapshot;
    } else if (auto const module = GetModuleHandleW(xr::kHost)) {
        CheekyHost const host(module);
        if (host.command) snapshot = host.snapshot;
    }
    if (!snapshot) {
        return {false, false, false, xr::startupFailed.load(std::memory_order_acquire)
            ? "Neural Rendering could not start. Check the MEVR log or run Repair in Setup."
            : "Install DLSS 5 Neural Rendering in MEVR Setup, then enter VR."};
    }
    std::array<char, 32768> bytes{};
    if (!snapshot(bytes.data(), static_cast<std::uint32_t>(bytes.size()))) return {};
    auto const end = std::find(bytes.begin(), bytes.end(), '\0');
    return nr::ReadSnapshot(std::string_view(bytes.data(), static_cast<std::size_t>(end - bytes.begin())));
}

bool ApplyNeuralRendering(char const* command) {
    namespace xr = mevr::host::neural_xr;
    if (xr::ready.load(std::memory_order_acquire)) return xr::command(xr::attachment, command);
    if (auto const module = GetModuleHandleW(xr::kHost)) {
        CheekyHost const host(module);
        return host.command && host.command(command);
    }
    return false;
}

std::wstring Wide(std::string_view text) {
    std::wstring out;
    for (char const c : text) {
        out.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string Narrow(std::wstring_view text) {
    std::string out;
    for (wchar_t const c : text) {
        out.push_back(c < 128 ? static_cast<char>(c) : '?');
    }
    return out;
}

std::map<std::string, std::string> ReadSection(std::wstring const& path, wchar_t const* section) {
    std::vector<wchar_t> buffer(16384);
    DWORD const n = mevr::vr::settings_file::Section(section, buffer.data(), static_cast<DWORD>(buffer.size()), path.c_str());
    std::string text;
    text.reserve(n);
    for (DWORD i = 0; i < n; ++i) {
        wchar_t const c = buffer[i];
        text.push_back(c == L'\0' ? '\n' : (c < 128 ? static_cast<char>(c) : '?'));
    }
    return ms::ParseSection(text);
}

std::string Lower(std::string_view text) {
    std::string out;
    for (char const c : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::optional<float> Number(std::optional<std::string> const& text) {
    if (!text) {
        return std::nullopt;
    }
    std::optional<double> const v = ini::Number(*text);  // locale-independent
    return v ? std::optional<float>(static_cast<float>(*v)) : std::nullopt;
}

// A key's name on this keyboard layout (GetKeyNameText): the menu key is \ in our deploy, which is ^ on a German one.
std::string KeyName(int vk) {
    if (vk <= 0) {
        return "(none)";
    }
    UINT const scan = MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
    LONG param = static_cast<LONG>(scan << 16);
    switch (vk) {
    case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DIVIDE: case VK_NUMLOCK:
        param |= 1 << 24;  // extended keys
        break;
    default: break;
    }
    wchar_t name[64]{};
    int const n = scan != 0 ? GetKeyNameTextW(param, name, 64) : 0;
    if (n <= 0) {
        return std::format("key {}", vk);
    }
    char utf8[192]{};
    int const bytes = WideCharToMultiByte(CP_UTF8, 0, name, n, utf8, static_cast<int>(sizeof utf8) - 1, nullptr, nullptr);
    return bytes > 0 ? std::string(utf8, static_cast<std::size_t>(bytes)) : std::format("key {}", vk);
}

std::string Fixed(std::string const& text, int decimals) {
    std::optional<float> const v = Number(text);
    return v ? std::format("{:.{}f}", *v, decimals) : std::string("\xE2\x80\x93");
}

// The settings file's sections as they are now, with the edits not yet written on top.
struct Ini {
    std::map<std::string, std::map<std::string, std::string>, mevr::ini::CaseLess> sections;
    ms::PendingWrites const* pending = nullptr;

    std::optional<std::string> Get(char const* section, char const* key) const {
        if (pending != nullptr) {
            if (auto v = pending->Overlay(section, key)) {
                return v;
            }
        }
        auto const s = sections.find(section);
        if (s == sections.end()) {
            return std::nullopt;
        }
        auto const k = s->second.find(Lower(key));
        return k != s->second.end() ? std::optional<std::string>(k->second) : std::nullopt;
    }
    float Num(char const* section, char const* key, float fallback) const {
        return Number(Get(section, key)).value_or(fallback);
    }
    std::string Text(char const* section, char const* key, char const* fallback) const {
        return Get(section, key).value_or(fallback);
    }
};

// [Performance] earlyFrameWait as plugin/QuestPacing reads it: "1" early, "0" late, anything else auto.
char const* FrameWaitChoice(std::string const& value) {
    return value == "1" ? "1" : value == "0" ? "0" : "auto";
}

#if defined(MEVR_MENU_LE1)
char const* ModeChoice(MELEVR::Config::VrConfig const& c) {
    return c.sfr2Enabled ? "stereo" : c.dibrEnabled ? "dibr" : c.aerEnabled ? "aer" : "mono";
}

// A game UI movie's size and place in Halcyon's config (its HUD tab's transform; Advanced > Game UI), the set the renderer
// uses now (xr_session's useDibrUi / useStereoUi choice: DIBR's own, the old side-by-side stereo's own, else the normal one),
// with Halcyon's tuned values for it.
struct UiMovie {
    float* scaleX;
    float* scaleY;
    float* offsetX;
    float* offsetY;
    float defScaleX, defScaleY, defOffsetX, defOffsetY;
};

UiMovie Movie(MELEVR::Config::VrConfig& c, bool designer) {
    static MELEVR::Config::VrConfig const d{};
    if (designer) {  // one set for every mode
        return {&c.designerUiScaleX, &c.designerUiScaleY, &c.designerUiOffsetX, &c.designerUiOffsetY, d.designerUiScaleX,
            d.designerUiScaleY, d.designerUiOffsetX, d.designerUiOffsetY};
    }
    if (c.dibrEnabled) {
        return {&c.convoScaleXDibr, &c.convoScaleYDibr, &c.convoOffsetXDibr, &c.convoOffsetYDibr, d.convoScaleXDibr, d.convoScaleYDibr,
            d.convoOffsetXDibr, d.convoOffsetYDibr};
    }
    if (c.stereoEnabled) {
        return {&c.convoScaleXStereo, &c.convoScaleYStereo, &c.convoOffsetXStereo, &c.convoOffsetYStereo, d.convoScaleXStereo,
            d.convoScaleYStereo, d.convoOffsetXStereo, d.convoOffsetYStereo};
    }
    return {&c.convoScaleX, &c.convoScaleY, &c.convoOffsetX, &c.convoOffsetY, d.convoScaleX, d.convoScaleY, d.convoOffsetX, d.convoOffsetY};
}

// The rows: size as a percentage of the tuned size, a nudge from the tuned place in the movie's pixels (up is +: Flash's y
// grows downward).
void ReadMovie(menu::Values& v, MELEVR::Config::VrConfig& c, bool designer, char const* prefix) {
    UiMovie const m = Movie(c, designer);
    v.numbers[std::string(prefix) + "_size"] = m.defScaleX > 0.0f ? std::round(*m.scaleX / m.defScaleX * 100.0f) : 100.0f;
    v.numbers[std::string(prefix) + "_x"] = std::round(*m.offsetX - m.defOffsetX);
    v.numbers[std::string(prefix) + "_y"] = std::round(m.defOffsetY - *m.offsetY);
}

void WriteSize(UiMovie const& m, float percent) {
    float const scaleX = m.defScaleX * percent / 100.0f;
    // Both axes together, keeping the shape the movie has (a different height set in the classic menu stays in proportion).
    float const ratio = *m.scaleX > 1e-4f ? *m.scaleY / *m.scaleX : (m.defScaleX > 1e-4f ? m.defScaleY / m.defScaleX : 1.0f);
    *m.scaleX = scaleX;
    *m.scaleY = scaleX * ratio;
}
#endif

} // namespace

Settings::Settings() {
    ReadMenuSection();
}

std::filesystem::path Settings::File() const {
    return std::filesystem::path(mevr::host::SettingsPath());
}

std::filesystem::path Settings::Assets() const {
    std::error_code ec;
    if (!assets_.empty() && std::filesystem::exists(std::filesystem::path(assets_) / L"main.rml", ec)) {
        return assets_;
    }
    return mevr::engine::AsiDir() / L"menu";
}

std::filesystem::path Settings::Fonts() const {
    return mevr::engine::AsiDir() / L"fonts";
}

// The catalogs (assets/menu/lang, deployed with the menu to ASI\menu\lang): in the menu's documents folder, so [Menu] assets
// pointing at a checkout's assets\menu reads its catalogs too.
std::filesystem::path Settings::LanguageDir() const {
    return Assets() / L"lang";
}

namespace {

// Windows' display language as a locale name ("it-IT"): the fallback when the game's command line names no language.
std::string WindowsUiLocale() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
    if (LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0) <= 0) {
        return {};
    }
    std::string out;
    for (wchar_t const* c = name; *c != 0; ++c) {
        out += *c < 128 ? static_cast<char>(*c) : '?';
    }
    return out;
}

} // namespace

// [Menu] language: "auto" (the game's language from its command line, else Windows') or a code. A change selects its
// catalog; the menu then reloads its document (TakeLanguageChanged) so the .rml's text is looked up again.
void Settings::ApplyLanguage() {
    std::string const code = i18n::Resolve(languageSetting_, GetCommandLineW(), WindowsUiLocale());
    if (code == language_) {
        return;
    }
    auto const catalog = i18n::SelectFrom(LanguageDir(), code);
    if (code != "en" && (!catalog || catalog->Size() == 0)) {
        log::Warn("main menu: language {}: no catalog in {} (English shown)", code, ini::Utf8(LanguageDir()));
    } else {
        log::Info("main menu: language {} ({}{} entries, {} unreadable lines)", code, languageSetting_ == "auto" ? "auto, " : "",
            catalog ? catalog->Size() : 0, catalog ? catalog->Errors() : 0);
    }
    languageChanged_ = !language_.empty();
    language_ = code;
}

void Settings::ReadMenuSection() {
    std::wstring const& path = mevr::host::SettingsPath();
    if (path.empty()) {
        ApplyLanguage();
        return;
    }
    nextMenuReadMs_ = Now() + 1000;
    auto const menu = ReadSection(path, L"Menu");
    if (menu.find("pause") == menu.end()) {
        // The section the player may edit by hand: its keys written once, each on its own (never the whole file).
        bool ok = mevr::vr::settings_file::Write(L"Menu", L"pause", L"1", path.c_str()) != 0;
        ok = mevr::vr::settings_file::Write(L"Menu", L"distanceM", L"1.30", path.c_str()) != 0 && ok;
        ok = mevr::vr::settings_file::Write(L"Menu", L"widthM", L"1.45", path.c_str()) != 0 && ok;
        ok = mevr::vr::settings_file::Write(L"Menu", L"assets", L"", path.c_str()) != 0 && ok;
        Wrote(ok, "[Menu]'s defaults");
    }
    Ini ini;
    ini.sections["Menu"] = menu;
    ini.pending = &pending_;
    pause_ = ini.Num("Menu", "pause", 1.0f) != 0.0f;
    distance_ = std::clamp(ini.Num("Menu", "distanceM", 1.3f), 0.6f, 3.0f);
    width_ = std::clamp(ini.Num("Menu", "widthM", 1.45f), 0.6f, 3.0f);
    assets_ = Wide(ini.Text("Menu", "assets", ""));
    std::string const language = Lower(mevr::ini::Trim(ini.Text("Menu", "language", "auto")));
    languageSetting_ = i18n::Known(language) ? language : "auto";
    ApplyLanguage();
}

void Settings::Read(menu::Values& v) {
    calibration::Summary const cal = calibration::GetSummary();
    std::wstring const& path = mevr::host::SettingsPath();
    Ini ini;
    ini.pending = &pending_;
    if (!path.empty()) {
        // The whole file, as this game sees it (its [<section>.<GAME>] keys on top), as the mod reads it. Until 2026-11-24 this
        // was a list of sections, and a row whose section wasn't on it snapped back to its default after a write while the
        // setting itself took effect: the Hacking row (WorldUi, f1f8d8b), then Thespian mode's switch.
        for (auto const& [section, keys] : vr::settings_file::Load(std::filesystem::path(path)).file) {
            auto& into = ini.sections[section];
            for (auto const& [key, value] : keys) {
                into[Lower(key)] = value;
            }
        }
    }
    auto flag = [&](char const* key, bool value) { v.numbers[key] = value ? 1.0f : 0.0f; };
    if (v.Text("section") == "display") {
        auto const neural = ReadNeuralRendering();
        flag("neural_ready", neural.ready);
        flag("neural_tuning_available", neural.tuningAvailable);
        v.texts["neural_mode"] = neural.enabled ? (neural.universal ? "on" : "other") : "off";
        v.texts["neural_status"] = neuralStatus_.empty() ? neural.status : neuralStatus_;
        if (neural.tuningAvailable) {
            for (std::size_t i = 0; i < std::size(nr::kControls); ++i) {
                auto const& control = nr::kControls[i];
                if (pendingNeural_.Overlay("DLSS-NR", control.runtime)) continue;
                if (control.field.type == ms::Type::Choice) {
                    v.texts[control.field.key] = std::to_string(static_cast<int>(neural.tuning[i]));
                } else {
                    v.numbers[control.field.key] = neural.tuning[i];
                }
            }
        }
    }
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    // The hybrid stereo (research/78): ME2's and ME3's renderers (plugin/AlternateEyeController).
    auto const& afwSession = depth_layer::CurrentSettings();
    auto const afwMode = std::atoi(ini.Text("Stereo", "alternateFrameWarp", "0").c_str());
    auto const nextAfw = afwMode >= 1 && afwMode <= 5 ? afwMode : 0;
    // The button writes 5, the moving hybrid (research/78 "A moving head": 4 never warps on a tracked headset); 4 reads as it.
    auto const afwLabel = [](int mode) {
        return mode == 4 || mode == 5 ? Tr("Experimental Hybrid Stereo") : mode ? Tr("AFW developer mode") : Tr("Off");
    };
    std::string afwConflict;
#if defined(MEVR_STEREO_NGX)
    auto const nextDlss = dlss::Available() ? std::atoi(ini.Text("Stereo", "dlssSr", "0").c_str()) : 0;
    // research/78 "AFW with DLSS": the hybrid reconstructs its whole eye with DLSS's full eye; fixed foveation stays apart.
    if (nextDlss == 2) afwConflict = Tr("Set DLSS Super Resolution to Full eye or Off to enable Hybrid Stereo.");
#endif
    if (afwConflict.empty() && (ini.Num("Stereo", "submitDepth", 0) || ini.Num("Stereo", "temporalJitter", 0)))
        afwConflict = Tr("Turn off experimental depth submission and temporal jitter in settings.ini to enable Hybrid Stereo.");
    flag("afw_available", true);
    flag("afw_pending", afwSession.loaded && nextAfw != afwSession.alternateFrameWarp);
    flag("afw_blocked", !afwConflict.empty());
    v.texts["afw_mode"] = std::to_string(nextAfw);
    v.texts["afw_conflict"] = afwConflict;
    bool afwDlss = false;
#if defined(MEVR_STEREO_NGX)
    afwDlss = afwSession.alternateFrameWarp && afwSession.dlssDrivesGuides && depth_layer::AlternateEyeSrWanted();
#endif
    v.texts["afw_session"] = !afwSession.loaded ? Tr("Applies at game startup.")
        : afwDlss ? Tr("This session: Hybrid Stereo with DLSS Super Resolution.")
        : afwSession.alternateFrameWarp && (afwSession.on || afwSession.temporalJitter) ? Tr("This session: using rendered stereo.")
        : TrF("This session: {0}", afwLabel(afwSession.alternateFrameWarp));
    v.texts["afw_next"] = TrF("After restart, Hybrid Stereo: {0}", nextAfw == 4 || nextAfw == 5 ? Tr("On") : afwLabel(nextAfw));
#endif
#if defined(MEVR_STEREO_NGX)
    auto readDlss = [&](bool ready, int width, int height, int liveW, int liveH) {
        flag("dlss_available", dlss::Available());   // the plugin installed (MEVR Setup's DLSS option): else no DLSS rows
        flag("dlss_ready", ready);
        flag("dlss_foveated", dlss::FixedFoveaSupported());
        v.texts["dlss_mode"] = ini.Text("Stereo", "dlssSr", "0");
        // DLAA left the menu (the owner, 2026-12-09; research/78 "Exhausting DLSS"): a saved DLAA shows as Quality, which
        // turning DLSS on or picking writes. Balanced and DLAA stay file-only tiers.
        v.texts["dlss_quality"] = ini.Text("Stereo", "dlssSrQuality", "0");
        if (v.texts["dlss_quality"] == "3") v.texts["dlss_quality"] = "0";
        auto const session = depth_layer::SessionDlssStatus();
        int const nextMode = std::atoi(v.texts["dlss_mode"].c_str());
        int const nextQuality = std::atoi(v.texts["dlss_quality"].c_str());
        auto const describe = [](int mode, int quality) -> std::string {
            if (!mode) return Tr("Off");
            std::string const tiers[] = {Tr("Quality"), Tr("Performance"), Tr("Ultra Performance"), "DLAA", Tr("Balanced"), Tr("Ultra Quality")};
            return std::format("{} / {}", mode == 2 ? Tr("Fixed foveated") : Tr("Full eye"), tiers[std::clamp(quality, 0, 5)]);
        };
        bool const differentSize = liveW && liveH && (liveW != width || liveH != height);
        int const baseW = std::atoi(ini.Text("Stereo", "dlssBaseWidth", "0").c_str());
        int const baseH = std::atoi(ini.Text("Stereo", "dlssBaseHeight", "0").c_str());
        bool const hasBase = baseW > 0 && baseH > 0;
        bool const differentBase = hasBase && (static_cast<unsigned>(baseW) != session.baseWidth ||
                                              static_cast<unsigned>(baseH) != session.baseHeight);
        bool const pending = nextMode != session.mode || (nextMode && (nextQuality != session.quality || differentSize || differentBase));
        flag("dlss_pending", pending);
        v.texts["dlss_session"] = session.failed ? Tr("This session: DLSS failed. Using the spatial renderer.")
            : !session.mode ? Tr("This session: Off")
            : session.producedEyes ? TrF("Last DLSS gameplay output: {0}", describe(session.mode, session.quality))
            : TrF("This session: {0} selected. Waiting for a reconstructed gameplay frame.", describe(session.mode, session.quality));
        v.texts["dlss_next"] = TrF("After restart: {0} at {1}", describe(nextMode, nextQuality), ms::SizeText(width, height));
        ms::Size const base{baseW, baseH};
        v.texts["dlss_base"] = nextMode && hasBase ? TrF("Full-resolution target {0} per eye", ms::SizeText(base.width, base.height)) : "";
    };
#endif
    // The top bar's Leave (ME2 and ME3, research/28 "Leave"): only while the mod says the level's way out would act here.
    flag("can_leave", (GameMenuOffers() & vr::game_menu::kOfferLeave) != 0);
    // A renderer without ME1's 3D cinema screen offers only the flat screen (renderer::Caps::cineScreen; every game's has it).
    flag("cine_flat_only", !mevr::host::renderer::Capabilities().cineScreen);

    // Comfort.
#if defined(MEVR_MENU_LE1)
    MELEVR::Config::VrConfig const& c = MELEVR::Config::Get();
    bool const followsHead = c.moveFollowsHead;
    bool const cineConvo = c.cineVrConvo;
    bool const cineCut = c.cineVrCutscene;
#else
    // ME2's MoveFollowsHead stays on. The cinema screen is selected through our INI.
    bool const followsHead = true;
    flag("le2", true); // shared sequel limitations; le3 below distinguishes native capabilities
#if defined(MEVR_WITH_HALCYON_LE3)
    flag("le3", true);
    v.texts["game_title"] = "Mass Effect 3";
#else
    v.texts["game_title"] = "Mass Effect 2";
#endif
#endif
    // [Comfort] (research/31; the mod reads it: game/comfort). Smooth is the game's own turn ("turn = game"); the
    // file-only "turn = smooth" (the mod's steady turn) shows as Smooth too.
    v.texts["turn"] = ms::TurnChoice(ini.Text("Comfort", "turn", "game"));
    v.texts["snap"] = ms::SnapChoice(ini.Num("Comfort", "snapDeg", 45.0f));
    flag("vignette", ini.Num("Comfort", "vignette", 0.0f) != 0.0f);
    v.numbers["vignette_strength"] = std::clamp(std::round(ini.Num("Comfort", "vignetteStrength", 0.6f) * 100.0f), 10.0f, 100.0f);
    v.texts["vignette_when"] = Lower(ini.Text("Comfort", "vignetteWhen", "turn")) == "move" ? "move" : "turn";
    // "body": Halcyon's moveFollowsHead off (the stick walks where Shepard faces). Not offered since 2026-11-04 (the owner: it
    // brings back Halcyon's "look left, move right" bug), so a file with it off shows no chip until Where I look is picked.
    v.texts["walk"] = Lower(ini.Text("Comfort", "walk", "head")) == "hand" ? "hand" : followsHead ? "head" : "body";
    flag("crouch", ini.Num("Hands", "physicalCrouch", 1.0f) != 0.0f);
    {
        float const shake = ini.Num("Comfort", "screenShake", 0.0f);  // game/CameraShake (research/71)
        v.texts["screen_shake"] = shake <= 0.0f ? "off" : shake >= 1.0f ? "full" : "low";
    }
    flag("view_shake", ini.Num("Comfort", "viewShake", 0.0f) != 0.0f);
    // Movement is always life-size (the owner, 2026-11-06: Halcyon's lean gain is 2 whatever a profile says, vr_config's
    // [MEVR] seam); no row for it.
    flag("pause", ini.Num("Menu", "pause", 1.0f) != 0.0f);
    v.texts["language"] = languageSetting_;
    // Conversations and cutscenes (research/52), each on its own row: flat with Halcyon's VR conversations (cutscenes) off, on the
    // 3D cinema screen with [Cinematics] conversations (cutscenes) on, else in VR.
    mevr::vr::cine_screen::Settings const cineDefaults;
#if defined(MEVR_MENU_LE1)
    auto const cineChoice = [&](bool inVr, char const* key, bool fallback) {
        return !inVr ? std::string("flat") : ini.Num("Cinematics", key, fallback ? 1.0f : 0.0f) != 0.0f ? std::string("screen")
                                                                                                       : std::string("vr");
    };
    v.texts["cine_convo"] = cineChoice(cineConvo, "conversations", cineDefaults.conversations);
    // Conversations have a fourth way, first person in the world (research/59): `conversations = world`.
    if (cineConvo && mevr::vr::conversation_world::ParseMode(ini.Text("Cinematics", "conversations", "").c_str(),
                             mevr::vr::conversation_world::Mode::Vr) == mevr::vr::conversation_world::Mode::World) {
        v.texts["cine_convo"] = "world";
    }
    v.texts["cine_cut"] = cineChoice(cineCut, "cutscenes", cineDefaults.cutscenes);
#else
    namespace cw = mevr::vr::conversation_world;
    auto const convo = cw::ParseMode(ini.Text("Cinematics", "conversations", "").c_str(),
        cineDefaults.conversations ? cw::Mode::Screen : cw::Mode::Vr);
    // First person in the world (the sequels' game/SequelConversationWorld, T49): ME1's word, `conversations = world`.
    v.texts["cine_convo"] = convo == cw::Mode::World ? "world" : convo == cw::Mode::Vr ? "flat" : "screen";
    v.texts["cine_cut"] = ini.Num("Cinematics", "cutscenes", cineDefaults.cutscenes ? 1.0f : 0.0f) != 0.0f ? "screen" : "flat";
#endif
    v.numbers["cine_width"] = std::clamp(ini.Num("Cinematics", "widthM", 2.9f), 1.5f, 8.0f);
    v.numbers["cine_distance"] = std::clamp(ini.Num("Cinematics", "distanceM", 3.5f), 1.0f, 6.0f);
    v.numbers["cine_depth"] = std::clamp(std::round(ini.Num("Cinematics", "depth", kCineDepthFull) / kCineDepthFull * 100.0f), 0.0f, 150.0f);
    // The first-person dialogue wheel's width, of game/ConversationWorld's 0.40 m (kCineWheelWidthM).
    v.numbers["cine_wheel_size"] = std::clamp(std::round(ini.Num("Cinematics", "wheelWidthM", kCineWheelWidthM) / kCineWheelWidthM * 100.0f),
        40.0f, 150.0f);
    flag("cine_ui_screen_depth", mevr::vr::cine_screen::ResolveUiForwardM(ini.Num("Cinematics", "uiForwardM", cineDefaults.uiForwardM),
        ini.Num("Cinematics", "uiAtScreenDepth", -1.0f)) == 0.0f);
    {
        // The omni-tool's screens (research/53 section 6, research/57): projected from the wrist unless [WorldUi] wrist is none.
        std::string const wrist = Lower(ini.Text("WorldUi", "wrist", "all"));
        v.texts["wrist_screen"] = wrist.empty() || wrist == "none" ? "room" : "wrist";
        v.numbers["wrist_width"] =
            std::clamp(ini.Num("WorldUi", "wristMenuWidthM", vr::world_ui::Settings{}.wristMenuWidthM), 0.4f, 1.0f);
    }
    // The game's screens in the room (research/53) and the galaxy map's hologram (research/51): the mod's defaults are on.
    flag("world_ui", ini.Num("WorldUi", "on", 1.0f) != 0.0f);
    flag("galaxy_holo", ini.Num("Galaxy", "hologram", 1.0f) != 0.0f);
    // Controls.
    flag("grip_holds", ini.Num("Holsters", "gripHolds", 1.0f) != 0.0f);
    flag("holsters", ini.Num("Holsters", "enabled", 1.0f) != 0.0f);
    v.numbers["holster_buzz"] = std::round(std::clamp(ini.Num("Holsters", "hapticAmplitude", 0.5f), 0.0f, 1.0f) * 100.0f);
    {
        std::string const lt = Lower(ini.Text("Controls", "leftTrigger", "lb"));
        v.texts["left_trigger"] = lt == "lt" ? "lt" : lt == "lb" ? "lb" : "none";
    }
    {
        // One row for both: on when both are; set apart in the file, the row says so.
        bool const grenades = ini.Num("Throwables", "enabled", 1.0f) != 0.0f;
        bool const melee = ini.Num("Throwables", "melee", 1.0f) != 0.0f;
        flag("throwables", grenades && melee);
        v.texts["throwables_note"] = grenades == melee ? std::string()
                                   : grenades           ? Tr("Grenades on, melee off (set in the file): switching sets both")
                                                        : Tr("Melee on, grenades off (set in the file): switching sets both");
    }
    v.numbers["recoil_buzz"] = std::round(std::clamp(ini.Num("Hands", "recoilHaptic", 0.5f), 0.0f, 1.0f) * 100.0f);
    flag("aim_assist", ini.Num("Hands", "aimAssist", 0.0f) != 0.0f);
    // The weapon drawn, like exploring (research/38): the mod reads exploreStance and drawRate, the host constantEye.
    flag("explore_stance", ini.Num("Hands", "exploreStance", 0.0f) != 0.0f);
    flag("constant_eye", ini.Num("Hands", "constantEye", 1.0f) != 0.0f);
    {
        // The sequels' first-person eye, the headset A/B (plugin/HalcyonSequelBridge, research/38): 0 today's, 1 between, 2 ME1's.
        float const step = ini.Num("Hands", "eyeTest", 0.0f);
        v.texts["eye_test"] = step >= 1.5f ? "me1" : step >= 0.5f ? "between" : "today";
    }
    v.numbers["draw_rate"] = std::clamp(ini.Num("Hands", "drawRate", 6.0f), 1.0f, 10.0f);
    flag("gun_kick", ini.Num("Hands", "gunKick", 1.0f) != 0.0f);  // the mod reads it (game/gun_kick, research/24 section 8)
    // Features on by default with no row until 2026-11-04 (the release checklist's file-only list): the mod's defaults are on.
    flag("fingers", ini.Num("Hands", "fingers", 1.0f) != 0.0f);
    flag("vent", ini.Num("Vent", "enabled", 1.0f) != 0.0f);
    flag("biotic_god", ini.Num("BioticGod", "on", 0.0f) != 0.0f);  // the mod re-reads it each second (game/BioticGod, research/120)
    flag("mako_controls", ini.Num("Mako", "controls", 1.0f) != 0.0f);
    // The Hammerhead drives from the game's chase camera by default (the owner, 2026-11-28: "vehicles may need to default to
    // 3rd person driving (mako excluded)"; its cockpit not yet tried in a headset): the cockpit is this row's choice.
    flag("hh_cockpit", ini.Num("Experimental", "HammerheadFirstPerson", 0.f) != 0.f);
    flag("hh_display", ini.Num("Experimental", "HammerheadOpticMode", 1.f) != 0.f);
    flag("hh_hotas", ini.Num("Experimental", "HammerheadPhysicalHOTAS", 1.f) != 0.f);
    v.numbers["hh_eye"] = std::clamp(ini.Num("Hammerhead", "eyeTrimM", 0.f), -.5f, .5f);
    auto response = [&](char const* key, float fallback) {
        return ini.Num("Hammerhead", key, ini.Num("Mako", key, fallback));
    };
    v.numbers["hh_grab"] = std::clamp(100.f * response("grabRadiusM", .10f), 2.f, 100.f);
    v.numbers["hh_travel"] = std::clamp(100.f * response("throttleTravelM", .055f), 3.f, 60.f);
    v.numbers["hh_tilt"] = std::clamp(response("stickTiltDeg", 20.f), 5.f, 60.f);
    v.numbers["hh_dead"] = std::clamp(response("stickDeadZoneDeg", 4.f), 0.f, 30.f);
    flag("cockpit", ini.Num("Cockpit", "enabled", 1.0f) != 0.0f);
    // Hair and body physics (game/Hair re-reads [Hair] every second; its defaults: on, jiggle, clubJiggle 2, clubSize 1).
    flag("hair_physics", ini.Num("Hair", "on", 1.0f) != 0.0f);
    flag("body_jiggle", ini.Num("Hair", "jiggle", 1.0f) != 0.0f);
    flag("club_boost", ini.Num("Hair", "clubJiggle", 2.0f) > 1.0f || ini.Num("Hair", "clubSize", 1.0f) != 0.0f);
    bool const bottomAvailable = vr::mako_seat::BottomAvailable(mevr::engine::AsiDir());
    auto const seat = vr::mako_seat::Parse(ini.Text("Cockpit", "seatPosition", ""))
        .value_or(vr::mako_seat::FromScript(ini.Text("Cockpit", "script", vr::mako_seat::kTopScript)));
    flag("mako_bottom_available", bottomAvailable);
    v.texts["mako_seat"] = bottomAvailable && seat == vr::mako_seat::Position::Bottom ? "bottom" : "top";
    {
        // The controller guide: what each button does with these settings (core/vr/MenuSettings GuideTexts).
        ms::GuideInput g;
        g.seated = cal.seated;
        g.leftTrigger = v.Text("left_trigger");
        g.squad = ini.Num("Squad", "enabled", 1.0f) != 0.0f;
        g.holsters = v.Flag("holsters");
        g.gripHolds = v.Flag("grip_holds");
        g.powerWheel = Lower(ini.Text("Holsters", "powerWheel", "r3"));
        g.grenades = ini.Num("Throwables", "enabled", 1.0f) != 0.0f;
        g.melee = ini.Num("Throwables", "melee", 1.0f) != 0.0f;
        g.grenadeHands = Lower(ini.Text("Throwables", "hands", "both"));
        g.grenadeButton = ini.Num("Throwables", "grenadeButton", 0.0f) != 0.0f;
        g.meleeButton = ini.Num("Throwables", "meleeButton", 0.0f) != 0.0f;
        g.meleeFist = ini.Num("Throwables", "meleeFist", 1.0f) != 0.0f;
        g.vent = v.Flag("vent");
        g.turn = v.Text("turn");
        g.walk = v.Text("walk");
        g.physicalCrouch = v.Flag("crouch");
        g.handWheel = ini.Num("PowerWheel", "on", 1.0f) != 0.0f;  // the mod's defaults (game/PowerWheel)
        g.castLock = ini.Num("PowerWheel", "lock", 1.0f) != 0.0f;
        g.selfGestures = ini.Num("PowerWheel", "selfGestures", 1.0f) != 0.0f;
        g.biotics = ini.Num("PowerWheel", "biotics", 1.0f) != 0.0f;  // research/88
        g.bioticTrigger = ini.Num("PowerWheel", "bioticTrigger", 1.0f) != 0.0f;
        g.tech = ini.Num("PowerWheel", "tech", 1.0f) != 0.0f;  // research/88 section 15
#if !defined(MEVR_MENU_LE1)
        g.le2 = true;
        // The double A at a low wall or ledge (game/Traversal's defaults: on, committing; research/81 section 9.5).
        g.doubleTapA = ini.Num("Traversal", "enabled", 1.0f) != 0.0f && ini.Num("Traversal", "commit", 1.0f) != 0.0f;
#endif
        for (auto const& [key, text] : ms::GuideTexts(g)) {
            v.texts[key] = text;
        }
    }
    // Body.
    // The row is the trim around the hand model's 90 degrees (ms::kHandPitchDefault), the file the whole angle.
    v.numbers["trim_pitch"] = ini.Num("Hands", "handPitch", ms::kHandPitchDefault) - ms::kHandPitchDefault;
    v.numbers["trim_yaw"] = ini.Num("Hands", "handYaw", 0.0f);
    v.numbers["trim_roll"] = ini.Num("Hands", "handRoll", 0.0f);
    v.texts["play_position"] = cal.seated ? "seated" : "standing";
    flag("position_known", !cal.key.empty());
    flag("cal_running", cal.running);
    flag("manual_ready", !cal.key.empty() && !cal.running);
    std::string const manualSection = vr::manual_calibration::Section(cal.key);
    if (!cal.key.empty()) {
        ini.sections[manualSection] = calibration::SharedSection(manualSection);  // the three games' one file (research/25 section 17)
    }
    for (auto const& f : vr::manual_calibration::kFields) {
        v.numbers[f.menu] = cal.key.empty() ? 0.0f
            : vr::manual_calibration::Bounded(ini.Num(manualSection.c_str(), f.ini, 0.0f), f.limit);
    }
    {
        // The weapon sight picture (research/126): [Controls] sightPicture, auto until chosen (the fixed grip until these
        // controllers have a calibrated pistol stance), and the fixed grip's Gun angle, kept per controller type with the
        // manual offsets ([ManualCalibration.<key>] gunPitchDeg).
        namespace gh = vr::gun_hold;
        bool const pistolStance = cal.calibrated && !cal.pistolTrim.empty() && ini.Num("Calibration", "use", 1.0f) != 0.0f;
        bool const fixedGrip =
            gh::UseFixed(gh::ParseSightPicture(ini.Text("Controls", "sightPicture", "auto")), pistolStance, !cal.key.empty());
        v.texts["sight_picture"] = fixedGrip ? "fixed" : "calibrated";
        flag("gun_angle_ready", !cal.key.empty() && !cal.running);
        float const angle = cal.key.empty() ? 0.0f : gh::BoundedAngle(ini.Num(manualSection.c_str(), "gunPitchDeg", 0.0f));
        v.numbers["gun_angle"] = angle;
        float const pitch = gh::Pitch(DefaultGunPitch(cal.key), angle);
        v.texts["gun_angle_note"] = cal.key.empty()
            ? Tr("The controllers aren't known yet.")
            : TrF("The barrel points {0:.0f}\xC2\xB0 below your controller's handle; every gun the same.", pitch);
        auto const trim = vr::calibration::ParseRotation(cal.pistolTrim);
        flag("gun_from_pistol_ok", trim.has_value() && !cal.key.empty() && !cal.running);
        v.texts["gun_from_pistol_note"] = trim
            ? TrF("Your calibrated pistol hold points the barrel {0:.0f}\xC2\xB0 below the handle.", gh::PitchOf(*trim))
            : Tr("Calibrate once (the pistol step) to copy its angle.");
    }
    flag("calibrated", cal.calibrated);
    std::string const controllers = ms::ControllersLabel(cal.device);
    v.texts["cal_status"] = cal.running      ? TrF("Calibrating now (step: {0})", cal.step)
                          : cal.calibrated   ? TrF("Calibrated {0} \xC2\xB7 {1}", cal.when, controllers)
                          : controllers.empty() ? Tr("The controllers aren't known yet: calibrate once they're tracked")
                                                : TrF("Not calibrated for {0} yet: the guns use the fixed grip", controllers);
    v.texts["cal_action"] = cal.calibrated ? Tr("Calibrate again") : Tr("Start calibration");
    v.texts["t_stand"] = Fixed(cal.standEyeM, 2);
    v.texts["t_crouch"] = cal.seated ? Tr("Off") : Fixed(cal.crouchEyeM, 2);
    v.texts["t_arm"] = Fixed(ini.Text("Arms", "armLengthM", ""), 2);
    v.texts["t_eye"] = cal.eye == "left" ? Tr("Left") : cal.eye == "right" ? Tr("Right") : "\xE2\x80\x93";
    v.texts["t_pistol"] = Fixed(cal.pistolSpreadDeg, 1);
    v.texts["t_rifle"] = Fixed(cal.rifleSpreadDeg, 1);
    v.texts["measure_msg"] = measureMsg_;
#if defined(MEVR_MENU_LE1)
    std::string const align = MELEVR::MevrBridge::CameraAlignResult();
    v.texts["align_msg"] = MELEVR::MevrBridge::CameraAlignBusy() ? Tr("Armed: stand naturally and pull the left trigger") : align;
#endif
    // Display: the colour correction, both games (ME2's [Colour] keys in ASI\LE2MEVR.ini, the same profiles and defaults).
    colour::MenuState const colour = colour::GetMenuState();
    v.texts["profile"] = cv::Name(colour.chosen);
    std::string const headset = ms::HeadsetLabel(colour.runtime, colour.system);
    switch (colour.chosen) {
    case cv::Profile::Auto:
        v.texts["profile_info"] = colour.effective == cv::Profile::Quest
            ? TrF("Detected {0}: its profile deepens the mid-tones and lifts saturation, offsetting the flat look of the "
                  "streamed picture.", headset.empty() ? Tr("a streamed Quest") : headset)
            : TrF("Detected {0}: no correction, the game's colours exactly as rendered.",
                  headset.empty() ? Tr("no headset yet") : headset);
        break;
    case cv::Profile::Neutral: v.texts["profile_info"] = Tr("No correction: the game's colours exactly as rendered. Right for OLED headsets such as PS VR2."); break;
    case cv::Profile::Vivid: v.texts["profile_info"] = Tr("Stronger contrast and colour than the headset profile."); break;
    case cv::Profile::Quest: v.texts["profile_info"] = Tr("The streamed-Quest profile (chosen in the settings file)."); break;
    case cv::Profile::Custom: v.texts["profile_info"] = Tr("Your own values, saved for this headset. Moving a slider makes them yours."); break;
    }
    if (colour.compareInFile) {
        v.texts["profile_info"] += " " + Tr("([Colour] compare = 1 in the file: shown uncorrected.)");
    }
    cv::Settings const shown = colourDirty_ ? colour_ : colour.settings;
    if (!colourDirty_) {
        colour_ = colour.settings;
    }
    v.numbers["c_brightness"] = ms::ColourPercent(shown.brightness);
    v.numbers["c_contrast"] = ms::ColourPercent(shown.contrast);
    v.numbers["c_saturation"] = ms::ColourPercent(shown.saturation);
    v.numbers["c_midtones"] = shown.gamma;
    v.numbers["c_black"] = shown.black;
#if defined(MEVR_MENU_LE1)
    flag("steamvr_runtime", Lower(colour.runtime).find("steamvr") != std::string::npos);
    v.texts["steamvr_smoothing"] = Lower(ini.Text("Display", "steamvrSmoothing", "steamvr")) == "off" ? "off" : "steamvr";
    v.texts["steamvr_smoothing_note"] = steamvr_smoothing::StatusText();
    // The render target: the headset's own eye size (and 0.85 / 0.75 of it) once VR has started, or Halcyon's ladder.
    MELEVR::XrSession::ResolutionStats resolution{};
    MELEVR::XrSession::GetResolutionStats(&resolution);
    int const recommendedW = static_cast<int>(resolution.recommendedEyeWidth);
    int const recommendedH = static_cast<int>(resolution.recommendedEyeHeight);
#if defined(MEVR_STEREO_NGX)
    readDlss(c.sfr2Enabled && c.applyModeResolution && !noSave_ && recommendedW > 0 && recommendedH > 0,
        c.sfr2ResX, c.sfr2ResY, static_cast<int>(resolution.renderWidth), static_cast<int>(resolution.renderHeight));
#endif
    v.texts["quality"] = ms::ResolutionChoice(c.sfr2ResX, c.sfr2ResY, recommendedW, recommendedH);
    v.texts["quality_text"] = ms::SizeText(c.sfr2ResX, c.sfr2ResY);
    v.numbers["res_scale"] = ms::HeadsetPercent(v.texts["quality"], c.sfr2ResX, recommendedW);
    if (resPending_ > 0.0f) {
        // The slider moved and hasn't rested yet (Flush applies it): show where it is, not the file.
        std::string const key = ms::HeadsetKey(resPending_);
        ms::Size const size = ms::HeadsetSize(key, recommendedW, recommendedH);
        v.texts["quality"] = key;
        v.numbers["res_scale"] = resPending_;
        if (size.width > 0) v.texts["quality_text"] = ms::SizeText(size.width, size.height);
    }
    v.texts["quality_note"] = noSave_ ? "not saved: the VR settings were reset this session (Advanced > Profiles > Save keeps it)"
                                      : "applies after a restart";
    flag("headset_known", recommendedW > 0 && recommendedH > 0);
    v.texts["headset_text"] = ms::HeadsetSizesText(recommendedW, recommendedH);
    v.texts["upscale"] = ms::UpscaleChoice(ini.Text("Upscale", "method", "fsr"));
    flag("steady_cine", c.cineFpsCap);
    // The Performance row (research/60): which mode the files are now, what it trades, what waits for a restart; and the
    // bundled levers one by one (Advanced > Performance).
    {
        namespace pm = vr::perf_modes;
        pm::Levers const levers = pm::Current(
            [&](std::string_view section, std::string_view key) { return ini.Get(std::string(section).c_str(), std::string(key).c_str()); },
            v.texts["quality"]);
        v.texts["perf_mode"] = pm::ModeFor(levers);
        v.texts["perf_desc"] = pm::Description(levers);
        bool const live = resolution.renderWidth > 0 && resolution.renderHeight > 0;
        bool const pendingSize = live && (static_cast<int>(resolution.renderWidth) != c.sfr2ResX ||
                                             static_cast<int>(resolution.renderHeight) != c.sfr2ResY);
        v.texts["perf_note"] = pm::RestartNote(pendingSize);
        v.texts["cull_px"] = pm::CullChoice(levers.minScreenRadiusPx);
        v.numbers["grass"] = std::clamp(pm::FoliagePercent(levers.foliage), 25.0f, 100.0f);
        flag("dyn_shadows", levers.dynamicShadows);
        flag("ambient_occl", levers.ambientOcclusion);
        v.numbers["fsr_sharpness"] = std::clamp(std::round(ini.Num("Upscale", "sharpness", 0.5f) * 100.0f), 0.0f, 100.0f);
        flag("fsr_denoise", ini.Num("Upscale", "denoise", 0.0f) != 0.0f);
        // The One-Draw experiments, read as plugin/RenderLevers reads them (otherEyeWedge 0/1/2, default 2; oneDrawWindow 0/1).
        float const wedge = ini.Num("Performance", "otherEyeWedge", 2.0f);
        v.texts["eye_edge"] = wedge <= 0.0f ? "0" : (wedge >= 2.0f ? "2" : "1");
        v.texts["view_shape"] = ini.Num("Performance", "oneDrawWindow", 0.0f) != 0.0f ? "shared" : "own";
        v.texts["frame_wait"] = FrameWaitChoice(ini.Text("Performance", "earlyFrameWait", "auto"));
        v.texts["held_vis"] = "off";  // the sequels' row: ME1 has no held visibility (greyed)
    }
    // HUD and sights.
    v.numbers["hud_distance"] = c.hudPanelDistanceM;
    v.numbers["hud_size"] = std::round(c.hudPanelWidthM / 1.3f * 100.0f);
    v.numbers["panel_below"] = c.hudPanelDropM;
    v.numbers["panel_follow"] = c.hudPanelFollowDeg;
    flag("reticle", c.handReticle);
#else
    // The sequels: the render size follows the headset as ME1's (the renderer's RenderW/RenderH, renderer::RenderTarget, at
    // the game's own shape; the owner, 2026-11-18) and ME1's upscale runs on them (research/27 section 9), so those two rows
    // work, and the Performance modes over the levers the sequels have (research/60 "The sequels' modes": the size, FSR, the grass and
    // ambient occlusion; no cull, no dynamic shadows: vr::perf_modes::kSequelLevers). The other rows of the group (SteamVR's
    // smoothing request, Halcyon LE1's cutscene cap) stay greyed. The HUD panel's values are ME1's defaults (renderer::Hud()).
    {
        namespace pm = vr::perf_modes;
        renderer::RenderTarget const target = renderer::GetRenderTarget();
#if defined(MEVR_STEREO_NGX)
        readDlss(target.settable && target.dlssStereo && target.recommendedWidth > 0 && target.recommendedHeight > 0,
            target.width, target.height, target.liveWidth, target.liveHeight);
#endif
        rt::Shape const shape{target.multiple, target.minAspect};
        // The slider's size: the target, or with DLSS on the full-size target DLSS scales from (dlssBase).
        int sliderH = target.height;
        v.texts["quality"] = rt::ResolutionChoice(shape, target.width, target.height, target.recommendedWidth,
            target.recommendedHeight);
#if defined(MEVR_STEREO_NGX)
        if (v.Text("dlss_mode") != "0" && !v.Text("dlss_base").empty()) {
            sliderH = std::atoi(ini.Text("Stereo", "dlssBaseHeight", "0").c_str());
            v.texts["quality"] = rt::ResolutionChoice(shape,
                std::atoi(ini.Text("Stereo", "dlssBaseWidth", "0").c_str()), sliderH,
                target.recommendedWidth, target.recommendedHeight);
        }
#endif
        // By height: ME2 widens a narrow eye to 16:9 (rt::Shape minAspect), so its width says less of the step.
        v.numbers["res_scale"] = ms::HeadsetPercent(v.texts["quality"], sliderH, target.recommendedHeight);
        v.texts["quality_text"] = target.width > 0 && target.height > 0 ? ms::SizeText(target.width, target.height)
                                                                       : std::string("the game's own size");
        if (resPending_ > 0.0f) {
            // The slider moved and hasn't rested yet (Flush applies it): show where it is, not the file.
            std::string const key = ms::HeadsetKey(resPending_);
            ms::Size const size = rt::HeadsetSize(shape, key, target.recommendedWidth, target.recommendedHeight);
            v.texts["quality"] = key;
            v.numbers["res_scale"] = resPending_;
            if (size.width > 0) v.texts["quality_text"] = ms::SizeText(size.width, size.height);
        }
        bool const pendingSize = target.liveWidth > 0 && (target.liveWidth != target.width || target.liveHeight != target.height);
        v.texts["quality_note"] = pendingSize ? std::format("applies after a restart (now rendering {})",
                                                    ms::SizeText(target.liveWidth, target.liveHeight))
                                              : std::string("applies after a restart");
        flag("headset_known", target.recommendedWidth > 0 && target.recommendedHeight > 0);
        v.texts["headset_text"] = rt::HeadsetSizesText(shape, target.recommendedWidth, target.recommendedHeight);
        pm::Levers const levers = pm::Current(
            [&](std::string_view section, std::string_view key) { return ini.Get(std::string(section).c_str(), std::string(key).c_str()); },
            v.texts["quality"]);
        v.texts["perf_mode"] = pm::ModeFor(levers, pm::kSequelLevers);
        v.texts["perf_desc"] = pm::Description(levers, pm::kSequelLevers);
        v.texts["perf_note"] = pm::RestartNote(pendingSize);
        v.numbers["grass"] = std::clamp(pm::FoliagePercent(levers.foliage), 25.0f, 100.0f);
        flag("ambient_occl", levers.ambientOcclusion);
        v.numbers["fsr_sharpness"] = std::clamp(std::round(ini.Num("Upscale", "sharpness", 0.5f) * 100.0f), 0.0f, 100.0f);
        flag("fsr_denoise", ini.Num("Upscale", "denoise", 0.0f) != 0.0f);
        // Draw burst limit: held visibility's three keys as plugin/RenderLevers reads them (heldVisibility's default is 2 on
        // both sequels: RenderLeversTable's kLayout, checked in tests/RenderLeversTableTests.cpp).
        namespace hv = vr::held_visibility;
        v.texts["held_vis"] = hv::MenuChoice(static_cast<int>(ini.Num("Performance", "heldVisibility", 2.0f)),
            static_cast<int>(ini.Num("Performance", "heldVisibilityFloor", static_cast<float>(hv::Rules{}.newFloor))),
            static_cast<int>(ini.Num("Performance", "heldVisibilitySharePct", static_cast<float>(hv::kStandardSharePct))));
    }
    v.texts["upscale"] = ms::UpscaleChoice(ini.Text("Upscale", "method", "fsr"));
    v.texts["eye_edge"] = "2";  // ME1's One-Draw rows, greyed on the sequels
    v.texts["view_shape"] = "own";
    v.texts["frame_wait"] = FrameWaitChoice(ini.Text("Performance", "earlyFrameWait", "auto"));
    renderer::HudSettings const hud = renderer::Hud();
    v.numbers["hud_distance"] = hud.hudPanelDistanceM;
    v.numbers["hud_size"] = std::round(hud.hudPanelWidthM / 1.3f * 100.0f);
    v.numbers["panel_below"] = hud.hudPanelDropM;
    v.numbers["panel_follow"] = hud.hudPanelFollowDeg;
    flag("reticle", hud.handReticle);
#endif
    flag("wrist_status", ini.Num("Hud", "wristStatus", 1.0f) != 0.0f);
    flag("gun_status", ini.Num("Hud", "gunStatus", 1.0f) != 0.0f);
    flag("interact_label", ini.Num("Interact", "label", 1.0f) != 0.0f);
    v.numbers["interact_label_size"] = std::clamp(std::round(ini.Num("Interact", "labelHeightDeg", 6.0f) / 6.0f * 100.0f), 30.0f, 150.0f);
    // The streamer view (research/49, 2026-12-12): the eye-view mirror's switch, 16:9 framing, and stabilization.
    flag("streamer", ini.Num("Spectator", "enabled", 0.0f) != 0.0f);
    {
        std::string const view = Lower(ini.Text("Spectator", "view", "full"));
        v.texts["streamer_view"] = (view == "wide" || view == "tight") ? view : std::string("full");
        std::string const stab = Lower(ini.Text("Spectator", "stabilize", "gentle"));
        v.texts["streamer_stab"] = (stab == "off" || stab == "0") ? std::string("off")
                                 : (stab == "strong" || stab == "2") ? std::string("strong")
                                                                     : std::string("gentle");
    }
    v.texts["sight_pistol"] = ms::SightKind(ini.Text("Sights", "pistol", "dot"), "dot");
    v.texts["sight_shotgun"] = ms::SightKind(ini.Text("Sights", "shotgun", "dot"), "dot");
    v.texts["sight_rifle"] = ms::SightKind(ini.Text("Sights", "assaultRifle", "dot"), "dot");
    v.texts["sight_sniper"] = ms::SightKind(ini.Text("Sights", "sniperRifle", "scope auto"), "scope");
    flag("sight_assist", ini.Num("Sights", "assist", 1.0f) != 0.0f);
    flag("sight_converge", ini.Num("Sights", "converge", 1.0f) != 0.0f);
    flag("scope_grade", ini.Num("Sights", "scopeCapturePost", 1.0f) != 0.0f);
    // Advanced: Halcyon's.
#if defined(MEVR_MENU_LE1)
    flag("recenter_key", c.recenterKeyEnabled);
    v.texts["recenter_key_desc"] = std::format("{} on the keyboard recenters, with the game window in front (the right stick's "
                                               "double-click works either way)", KeyName(c.recenterKey));
    v.texts["classic_desc"] = TrF("The original MELE-VR settings menu, with expert settings these pages don't have (also: "
                                  "Ctrl + {0})", KeyName(c.menuKey));
    v.texts["menu_key"] = KeyName(c.menuKey);
    v.numbers["look_speed"] = c.lookSensitivity;
    v.numbers["look_smooth"] = c.headLookSmoothing;
    flag("flat_menus", c.menuFlat);
    flag("flat_galaxy", c.galaxyFlat);
    flag("fp_on", c.fpEnabled);
    flag("fp_hide_head", c.fpHideHead);
    // What's in effect: Halcyon applies the distance and the offset only while their switches are on.
    v.numbers["fp_back"] = c.screenDistanceEnabled ? c.flatScreenDistance : 0.0f;
    v.numbers["fp_right"] = c.cameraOffsetEnabled ? c.cameraOffsetRight : 0.0f;
    v.numbers["fp_up"] = c.cameraOffsetEnabled ? c.cameraOffsetUp : 0.0f;
    flag("lean", c.leanEnabled);
    v.numbers["flat_size"] = c.menuMonoQuadWidth;
    flag("fov_fill", c.vrFovFillEnabled);
    v.texts["vr_mode"] = ModeChoice(c);
    v.texts["mode_note"] = modeNote_;
    flag("life_size", c.sfr2Metric);
    v.numbers["extra_depth"] = c.sfr2MetricDepth;
    flag("eye_frustum", c.sfr2MetricEyeFrustum);
    v.numbers["eye_distance"] = 2.0f * c.sfr2HalfEyeUU;  // both eyes apart, in game centimetres at life size (100 units/m)
    v.numbers["convergence"] = c.sfr2Convergence;
    flag("swap_eyes", c.sfr2SwapEyes);
    flag("quest_fov", c.questFovMatch);
    flag("dof", !c.disableDof);
    v.texts["mirror"] = ms::MirrorChoice(c.mirrorPresentEvery);
    // Advanced > Game UI (Halcyon's HUD tab's movie transforms; the combat HUD's isn't there: the HUD panel shows that movie
    // at its authored layout, research/15).
    flag("g_convo", c.convoEnabled);
    ReadMovie(v, MELEVR::Config::Get(), false, "convo");  // read only
    flag("g_designer", c.designerUiEnabled);
    ReadMovie(v, MELEVR::Config::Get(), true, "designer");
    v.texts["prof_active"] = std::to_string(MELEVR::Config::ActiveProfileIndex());
    for (int i = 0; i < 4; ++i) {
        v.texts[std::format("prof{}_name", i)] = MELEVR::Config::ProfileName(i);
    }
    v.texts["prof_msg"] = profMsg_;
#else
    // ME2 (Halcyon ME2's MELE2VR.ini, through plugin/Renderer.hpp's MenuRows): its head-look smoothing, its flat screen's
    // width, depth of field and the desktop mirror. Its keyboard recenter is off (R is ME2's reload: ApplyMevrBaseline).
    renderer::MenuRows const rows = renderer::GetMenuRows();
    flag("recenter_key", false);
    v.texts["recenter_key_desc"] = Tr("Use Recenter at the top of this menu or the controller recenter shortcut.");
    v.texts["classic_desc"] = TrF("The renderer settings menu, with expert settings these pages don't have (also: "
                                  "Ctrl + {0})", KeyName(renderer::OwnMenuKey()));
    v.texts["menu_key"] = KeyName(renderer::OwnMenuKey());
    v.numbers["look_smooth"] = rows.lookSmoothing;
    v.numbers["flat_size"] = rows.flatScreenWidthM;
    v.texts["mirror"] = ms::MirrorChoice(rows.mirrorPresentEvery == 0 ? 8 : rows.mirrorPresentEvery);
#endif
    flag("recording", testloop::GetStatus().recording);
    flag("reset_armed", resetArmedMs_ != 0);
    v.texts["diag_msg"] = diagMsg_;
#if defined(MEVR_MENU_LE1)
    perf::Status const p = perf::GetStatus();
    v.texts["perf_msg"] = p.pending ? TrF("Measuring: {0:.0f} s of 20", p.seconds) : perfMsg_;
    v.texts["content_installed"] = setup_request::InstalledPacksText();
    v.texts["content_msg"] = contentMsg_;
#endif
    v.texts["character_textures_msg"] = characterTexturesMsg_;
    // Report a problem (research/33 section 8): the last request's outcome, and the offer after a crash.
    std::string const reportStatus = report_request::StatusText();
    v.texts["report_msg"] = reportStatus.empty() ? reportMsg_ : reportStatus;
    flag("crash_offer", report_request::CrashOffer());
    // The top bar's Report a bug (research/100): the description as the recognizer hears it, and the saved report's outcome.
    voice::Dictation const bug = voice::GetDictation();
    flag("bug_voice", bug.available);
    flag("bug_listening", bug.listening);
    flag("bug_finishing", bug.finishing);
    v.texts["bug_text"] = bug.text;
    v.numbers["bug_level"] = bug.listening ? std::clamp(std::sqrt(voice::Level()) * 100.0f, 0.0f, 100.0f) : 0.0f;
    v.texts["bug_msg"] = bugAsked_ && !reportStatus.empty() ? reportStatus : bugMsg_;
    if (Now() >= nextRelayReadMs_) {  // the settings file, at most every 2 s
        nextRelayReadMs_ = Now() + 2000;
        localReports_ = report_request::LocalReports();
        canSend_ = localReports_ || !report_request::RelayUrl().empty();
        sendAccepted_ = report_request::SendAccepted();
    }
    flag("bug_can_send", canSend_);
    flag("bug_accepted", sendAccepted_ || localReports_);  // development mode sends nothing: no consent
    flag("bug_local", localReports_);
    flag("bug_send_armed", sendArmed_);
    ReadTour(v);
    if (bug.listening && v.Text("section") != "report") {
        voice::SetDictation(false);  // the page was left while listening
    }
    // The top bar.
    v.texts["chip_headset"] = headset.empty() ? Tr("Headset not started") : headset;
    v.texts["chip_controllers"] = controllers.empty() ? Tr("No controllers yet") : controllers;
    v.texts["chip_calibrated"] = cal.calibrated ? Tr("Calibrated") : Tr("Not calibrated");
    v.texts["save_msg"] = saveFailed_ ? Tr("Can't save settings: the game's ASI folder is read-only") : "";
    // A newer release than this build, as MEVR Setup's last check found it (the game itself never goes online).
    v.texts["update_msg"] = setup_request::UpdateNoticeText(MEVR_VERSION);
    // Diagnostics > About: what a report needs (the log's attach line says the same).
#if defined(MEVR_MONOLITHIC)
    v.texts["about_build"] = ms::AboutBuild(MEVR_VERSION, MEVR_GIT_COMMIT, false);
#else
    v.texts["about_build"] = ms::AboutBuild(MEVR_VERSION, MEVR_GIT_COMMIT, true);
#endif
    ReadVoice(v, ini.Num("Voice", "enabled", 1.0f) != 0.0f, ini.Text("Voice", "model", "tiny"), ini.Num("Voice", "earCueStrength", 0.4f));
    // Thespian mode (research/70): the mod reads [Thespian] every second.
    v.numbers["thespian_on"] = ini.Num("Thespian", "on", 0.0f) != 0.0f ? 1.0f : 0.0f;
    {
        std::string const strictness = mevr::ini::Lower(mevr::ini::Trim(ini.Text("Thespian", "strictness", "performer")));
        v.texts["thespian_strictness"] = strictness == "relaxed" || strictness == "method" ? strictness : std::string("performer");
#if !defined(MEVR_MENU_LE1)
        v.texts["thespian_hand"] = "voice";  // LE2 keeps native Shepard playback until a verified Wwise adapter exists.
#else
        v.texts["thespian_hand"] = mevr::ini::Lower(mevr::ini::Trim(ini.Text("Thespian", "handPick", "voice"))) == "silent" ? "silent" : "voice";
#endif
    }
    // Sound (research/69 A3): [Audio] spatial and gainDb are read once when the game starts (plugin/OpenAlSoft), so the note says
    // whether the file's choice is what plays now; overheard and gun are the mod's and live (game/SoundPlace).
    {
        std::string const spatial = ms::AudioSpatialChoice(ini.Text("Audio", "spatial", "hrtf"));
        float const gain = ini.Num("Audio", "gainDb", ms::kAudioGainDefaultDb);
        v.texts["audio_spatial"] = spatial;
        v.numbers["audio_gain"] = std::clamp(std::round(gain), ms::kAudioGainMinDb, ms::kAudioGainMaxDb);
#if defined(MEVR_MENU_LE1)
        v.texts["audio_now"] = openal_soft::Describe();
        v.texts["audio_note"] = ms::AudioNote(spatial, gain, openal_soft::Running(), openal_soft::RunningGainDb(), openal_soft::Installed());
#else
        v.texts["audio_now"] = v.texts["game_title"] + " native audio (Wwise)";
#endif
        auto const on = [&](char const* key) {
            std::string const text = Lower(ini.Text("Audio", key, "1"));
            return !(text == "0" || text == "off" || text == "false" || text == "no" || text == "game");
        };
        flag("audio_overheard", on("overheard"));
        flag("audio_gun", on("gun"));
    }
    if (!v.Flag("dlss_pending") && !v.Flag("afw_pending")) dlssConfirmRestart_ = false;
    flag("dlss_confirm_restart", dlssConfirmRestart_);
    v.texts["dlss_restart_note"] = dlssRestartMsg_;
}

// The Voice page (research/54 "The menu's Voice page"): the recognizer's state from the host (plugin/Voice), the microphones it
// lists, and [Voice]'s keys. The level bar is MainMenu's (every frame while the page is open).
void Settings::ReadVoice(menu::Values& v, bool enabled, std::string const& model, float earCue) {
    std::uint64_t const now = Now();
    bool const onPage = v.Text("section") == "voice";
    if (onPage && now >= nextDeviceListMs_) {
        nextDeviceListMs_ = now + 3000;  // a headset plugged in while the page is open shows up
        voice::ListDevices();
    }
    voice::MenuView const view = voice::Menu();
    v.numbers["voice_on"] = enabled ? 1.0f : 0.0f;
    v.texts["voice_model"] = ms::VoiceModelChoice(model);
    v.numbers["ear_cue"] = std::clamp(std::round(earCue * 100.0f), 0.0f, 100.0f);
    ms::VoiceStatusInput status;
    status.enabled = enabled;
    status.restarting = view.restarting;
    status.status = view.state.status;
    status.device = view.state.device;
    status.model = view.state.model;
    status.error = view.state.error;
    status.listening = view.state.listening != 0;
    v.texts["voice_status"] = ms::VoiceStatusText(status);
    v.numbers["voice_ready"] = !view.restarting && enabled && view.state.status == 2 ? 1.0f : 0.0f;
    // The device: the one just picked until the restart has read it, else what the recognizer runs with.
    std::string const device = now - micPickedMs_ < 3000 ? micPicked_ : view.device;
    int const count = std::min(static_cast<int>(view.devices.size()), ms::kMicSlots);
    v.numbers["mic_count"] = static_cast<float>(count);
    for (int i = 0; i < ms::kMicSlots; ++i) {
        v.texts[std::format("mic{}", i)] = i < count ? view.devices[static_cast<std::size_t>(i)] : std::string();
    }
    int const index = ms::MicIndex(view.devices, device);
    v.texts["mic"] = index == -1 ? "default" : index >= 0 && index < count ? std::to_string(index) : "missing";
    v.texts["mic_missing"] = index == -2 && view.listed ? device : std::string();
    v.texts["mic_default"] = view.defaultDevice >= 0 && view.defaultDevice < static_cast<int>(view.devices.size())
                                 ? TrF("Windows' default communications microphone: {0}", view.devices[static_cast<std::size_t>(view.defaultDevice)])
                                 : Tr("Windows' default communications microphone");
    v.texts["mic_note"] = view.listed ? (view.devices.empty() ? Tr("No microphone found: is the headset connected?") : std::string())
                                      : view.listNote.empty() ? Tr("Listing the microphones\xE2\x80\xA6") : view.listNote;
    v.numbers["voice_key_wait"] = keyWaitMs_ != 0 ? 1.0f : 0.0f;
    v.texts["voice_key"] = keyWaitMs_ != 0 ? Tr("Press a key\xE2\x80\xA6") : view.key != 0 ? KeyName(view.key) : Tr("None");
}

void Settings::WriteVoiceDevice(std::string const& name) {
    std::wstring const& path = mevr::host::SettingsPath();
    if (path.empty()) {
        return;
    }
    // The name as UTF-16 (Put's narrow path would turn a device's "ö" into '?'): plugin/Voice reads it back the same way.
    std::wstring wide;
    if (!name.empty()) {
        int const n = MultiByteToWideChar(CP_UTF8, 0, name.data(), static_cast<int>(name.size()), nullptr, 0);
        wide.resize(static_cast<std::size_t>(std::max(n, 0)));
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, name.data(), static_cast<int>(name.size()), wide.data(), n);
    }
    bool const ok = mevr::vr::settings_file::Write(L"Voice", L"device", wide.c_str(), path.c_str()) != 0;
    Wrote(ok, "[Voice] device");
    log::Info("main menu: [Voice] device = {}{}", name.empty() ? "(the default communications device)" : name, ok ? "" : " (NOT saved)");
    micPicked_ = name;
    micPickedMs_ = Now();
}


void Settings::Wrote(bool ok, std::string_view what) {
    DWORD const error = ok ? 0 : GetLastError();
    if (ok == !saveFailed_) {
        return;
    }
    saveFailed_ = !ok;
    if (ok) {
        log::Info("main menu: the settings file is writable again ({})", what);
    } else {
        log::Warn("main menu: can't write {} to {} (error {}): the file or its folder is read-only, or another program holds "
                  "it; the menu's changes apply for this session only", what, ini::Utf8(File()), error);
    }
}

void Settings::Put(char const* section, char const* key, std::string const& value, bool now) {
    pending_.Put(section, key, value, Now() + (now ? 0 : kSliderRestMs));
    if (now) {
        Flush(false);
    }
}

void Settings::Flush(bool all) {
    namespace sf = vr::settings_file;
    std::wstring const& path = mevr::host::SettingsPath();
    std::uint64_t const now = Now();
    if (auto const neural = pendingNeural_.TakeDue(now, all); !neural.empty()) {
        neuralStatus_.clear();
        if (!ApplyNeuralRendering(nr::SetCommand(now, neural).c_str())) {
            neuralStatus_ = Tr("Cheeky rejected the change. Check its DLSS-NR diagnostics.");
        }
    }
    // The settings' edits go in one write: the three games' settings.ini (research/25 section 20), a per-game key to this
    // game's [<section>.<GAME>], every other key to [<section>] and so to the three games.
    std::vector<sf::Edit> edits;
    std::vector<std::string> said;
    bool const shared = sf::IsSharedPath(std::filesystem::path(path));
    for (ms::PendingWrites::Edit const& edit : pending_.TakeDue(now, all)) {
        if (vr::calibration_file::Shared(edit.section, edit.key)) {
            // The player's calibration (the play position, the manual offsets): the three games' one file, research/25 section 17.
            bool const ok = calibration::WriteShared(edit.section, edit.key, edit.value);
            log::Info("main menu: [{}] {} = {} in {}{}", edit.section, edit.key, edit.value, vr::calibration_file::kFileName,
                ok ? "" : " (NOT saved)");
            continue;
        }
        if (path.empty()) {
            continue;
        }
        edits.push_back({Wide(edit.section), Wide(edit.key), Wide(edit.value)});
        char const* const own = shared ? sf::PerGame(edit.section, edit.key, edit.value) : nullptr;
        said.push_back(std::format("[{}] {} = {}{}", edit.section, edit.key, edit.value,
            !shared ? "" : own != nullptr ? std::format(" (" MEVR_GAME_NAME_A "'s own: {})", own) : std::string(" (the three games')")));
    }
    if (!edits.empty()) {
        std::string const error = sf::Apply(std::filesystem::path(path), edits);
        bool const ok = error.empty();
        Wrote(ok, said.size() == 1 ? said.front() : std::format("{} settings", said.size()));
        for (std::string const& line : said) {
            log::Info("main menu: {}{}", line, ok ? "" : " (NOT saved: " + error + ")");
        }
    }
    if (colourDirty_ && (all || now - colourChangedMs_ >= kColourRestMs)) {
        colourDirty_ = false;
        colour::SetCustom(colour_, true);
    }
    if (halcyonDirty_ && (all || now - halcyonChangedMs_ >= kHalcyonRestMs)) {
        SaveHalcyon(all ? "the menu closed" : "settled");
    }
    if (resPending_ > 0.0f && (all || now - resChangedMs_ >= kResolutionRestMs)) {
        std::string const key = ms::HeadsetKey(resPending_);
        resPending_ = 0.0f;  // first: SetResolution may flush again
        SetResolution(key);
    }
}

void Settings::ResolutionMoved(float percent) {
    // The Render resolution slider: applied once it rests (SetResolution writes the renderer's size and GamerSettings.ini, and
    // the target counts only from the next launch), not at every step a drag passes.
    resPending_ = std::clamp(percent, static_cast<float>(ms::kHeadsetPercentMin), static_cast<float>(ms::kHeadsetPercentMax));
    resChangedMs_ = Now();
}

void Settings::HalcyonChanged(bool saveNow) {
    halcyonDirty_ = true;
    halcyonChangedMs_ = Now();
    if (saveNow) {
        SaveHalcyon("a setting its own menu saves at once");
    }
}

void Settings::SaveHalcyon(char const* why) {
    halcyonDirty_ = false;
    if (noSave_) {
        log::Info("main menu: renderer settings not saved ({}): they were reset this session", why);
        return;
    }
#if defined(MEVR_MENU_LE1)
    int const active = MELEVR::Config::ActiveProfileIndex();
    MELEVR::Config::SaveProfile(active);  // Halcyon's own profile save: the live config into the active slot
    log::Info("main menu: renderer settings saved to profile {} ({})", MELEVR::Config::ProfileName(active), why);
#else
    renderer::SaveOwnSettings(why);  // ME2: SaveValues, MELE2VR.ini (its menu saves the same way when it closes)
#endif
}

#if !defined(MEVR_MENU_LE1)
#if defined(MEVR_STEREO_NGX)
namespace {
constexpr std::string_view kDlssSizes[] = {"dlss-quality", "dlss-performance", "dlss-ultra", "dlss-dlaa", "dlss-balanced",
                                           "dlss-ultraquality"};
}

bool Settings::SetDlssResolution(std::string_view preset, std::string_view choice) {
    namespace sf = vr::settings_file;
    auto const& path = mevr::host::SettingsPath();
    auto const target = renderer::GetRenderTarget();
    rt::Shape const shape{target.multiple, target.minAspect};
    int const mode = dlss::Available() ? static_cast<int>(sf::Int(L"Stereo", L"dlssSr", 0, path.c_str())) : 0;
    ms::Size const saved{
        static_cast<int>(sf::Int(L"Stereo", L"dlssBaseWidth", 0, path.c_str())),
        static_cast<int>(sf::Int(L"Stereo", L"dlssBaseHeight", 0, path.c_str()))};
    if (preset.empty()) {
        return !mode || !saved.width || !saved.height || renderer::SetRenderTarget(saved.width, saved.height);
    }
    ms::Size base = target.width > 0 && target.height > 0 ? ms::Size{target.width, target.height}
                                                         : ms::Size{target.liveWidth, target.liveHeight};
    if (!choice.empty()) {
        base = rt::HeadsetSize(shape, choice, target.recommendedWidth, target.recommendedHeight);
    } else if (mode) {
        // Old presets did not store a baseline. Recover the old full-size target instead of treating a reduced input as full.
        if (saved.width > 0 && saved.height > 0) {
            base = saved;
        } else if (sf::Int(L"Stereo", L"dlssSrQuality", 0, path.c_str()) != 3) {
            base = rt::DlssOutputSize(shape, target.recommendedWidth, target.recommendedHeight);
        }
    }
    ms::Size const input = rt::DlssInputSize(shape, preset, base);
    if (!input.width || !input.height ||
        (input != ms::Size{target.width, target.height} && !renderer::SetRenderTarget(input.width, input.height))) return false;
    Put("Stereo", "dlssBaseWidth", std::to_string(base.width), false);
    Put("Stereo", "dlssBaseHeight", std::to_string(base.height), false);
    return true;
}
#endif

bool Settings::SetResolution(std::string const& choice) {
    // A headset chip at the game's own shape (core/vr/RenderTarget Shape): the renderer's RenderW/RenderH and
    // GamerSettings.ini for the next launch (renderer::SetRenderTarget). The sequels have no ladder.
    renderer::RenderTarget const target = renderer::GetRenderTarget();
    if (!target.settable) {
        log::Info("main menu: render resolution {}: this renderer's size isn't ours to set", choice);
        return false;
    }
#if defined(MEVR_STEREO_NGX)
    namespace sf = vr::settings_file;
    auto const& path = mevr::host::SettingsPath();
    if (dlss::Available() && sf::Int(L"Stereo", L"dlssSr", 0, path.c_str())) {
        unsigned const tier = sf::Int(L"Stereo", L"dlssSrQuality", 0, path.c_str());
        bool const sized = SetDlssResolution(kDlssSizes[std::min(tier, 5u)], choice);
        if (sized) Flush(true);
        return sized;
    }
#endif
    ms::Size const size = rt::HeadsetSize({target.multiple, target.minAspect}, choice, target.recommendedWidth,
        target.recommendedHeight);
    if (size.width <= 0) {
        log::Warn("main menu: render resolution {}: no size for it (the headset's isn't known before VR starts)", choice);
        return false;
    }
    if (size.width == target.width && size.height == target.height) {
        return true;
    }
    bool const ok = renderer::SetRenderTarget(size.width, size.height);
    log::Info("main menu: render resolution {} ({}x{}, was {}x{}): {}", choice, size.width, size.height, target.width,
        target.height, ok ? "applies after a restart" : "not written (see the renderer's log)");
    return ok;
}
#else
bool Settings::SetResolution(std::string const& choice) {
    // A headset chip (the runtime's recommended eye size, or 0.85 / 0.75 of it) or a ladder tier (Halcyon's near-square
    // height). Either way written as tools/vr-game-settings.ps1 writes a target: sfr2ResX/Y and the watchdog's
    // expectedResX/Y in MELEVR.ini (the active profile), GamerSettings.ini's ResX/ResY for the next launch.
    MELEVR::Config::VrConfig& c = MELEVR::Config::Get();
    MELEVR::XrSession::ResolutionStats resolution{};
    MELEVR::XrSession::GetResolutionStats(&resolution);
    ms::Size size = ms::HeadsetSize(choice, static_cast<int>(resolution.recommendedEyeWidth),
        static_cast<int>(resolution.recommendedEyeHeight));
    if (size.width == 0) {
        int const width = ms::QualityWidth(choice);
        if (width > 0) {
            size = {width, MELEVR::Config::EyeHeightForWidth(width)};
        }
    }
    if (size.width <= 0) {
        log::Warn("main menu: render resolution {}: no size for it (the headset's isn't known before VR starts)", choice);
        return false;
    }
    if (c.sfr2ResX == size.width && c.sfr2ResY == size.height && c.expectedResX == size.width && c.expectedResY == size.height) {
        return true;  // the target already (a mode picked with the size it has): no profile save, no GamerSettings.ini write
    }
    c.sfr2ResX = size.width;
    c.sfr2ResY = size.height;
    c.expectedResX = size.width;
    c.expectedResY = size.height;
    HalcyonChanged(true);  // as Halcyon's slider: saved, and GamerSettings.ini written for the next launch
    int wx = 0, wy = 0;
    if (!noSave_) {  // after a Reset the profile isn't saved: GamerSettings.ini stays with it (Profiles > Save writes both)
        MELEVR::Config::ApplyResolutionForCurrentMode(&wx, &wy);
    }
    log::Info("main menu: render resolution {} ({}x{}), GamerSettings.ini {}", choice, c.sfr2ResX, c.sfr2ResY,
        wx > 0 ? std::format("set to {}x{}", wx, wy) : std::string("unchanged (auto-set per mode is off)"));
    return true;
}
#endif

void Settings::ClearCullTenths() {
    // plugin/RenderLevers reads minScreenRadiusTenths before minScreenRadiusPx: a file that has it would keep its cull whatever
    // the row or a mode writes. Emptied (an empty value is the default, so minScreenRadiusPx counts), never added.
    std::wstring const& path = mevr::host::SettingsPath();
    if (path.empty()) {
        return;
    }
    wchar_t buffer[32]{};
    if (mevr::vr::settings_file::String(L"Performance", L"minScreenRadiusTenths", L"", buffer, 32, path.c_str()) > 0) {
        Put("Performance", "minScreenRadiusTenths", "", true);
    }
}

void Settings::Write(std::string const& key, menu::Values const& v, bool final) {
    for (auto const& f : vr::manual_calibration::kFields) {
        if (key != f.menu) continue;
        auto const cal = calibration::GetSummary();
        if (!cal.key.empty() && !cal.running) {
            auto const section = vr::manual_calibration::Section(cal.key);
            Put(section.c_str(), f.ini, std::format("{:.3f}", vr::manual_calibration::Bounded(v.Number(key), f.limit)), final);
        }
        return;
    }
    auto onOff = [&](char const* k) { return std::string(v.Flag(k) ? "1" : "0"); };
    auto fixed = [&](float value, int decimals) { return std::format("{:.{}f}", value, decimals); };
#if defined(MEVR_MENU_LE1)
    MELEVR::Config::VrConfig& c = MELEVR::Config::Get();
#endif
    // ---- Our settings file ----
    if (key.starts_with("neural_") && key != "neural_mode") {
        if (!v.Flag("neural_tuning_available")) return;
        for (auto const& control : nr::kControls) {
            if (key != control.field.key) continue;
            if (auto value = nr::SettingValue(control, v.Number(key), v.Text(key))) {
                pendingNeural_.Put("DLSS-NR", control.runtime, std::move(*value), Now() + (final ? 0 : kSliderRestMs));
                if (final) Flush(false);
            }
            break;
        }
        return;
    }
    // The chain below is two: as one (128 links) it went past MSVC's 128 nested blocks in ME1's DLSS build (C1061,
    // 2026-12-08). The first half ends at "draw_rate" and returns once it has handled the key.
    bool handled = true;
    if (key == "neural_mode") {
        auto const& mode = v.Text(key);
        if (mode != "off" && mode != "on") return;
        neuralStatus_.clear();
        if (!ReadNeuralRendering().ready) return;
        auto const command = nr::SetCommand(Now(), mode == "on");
        if (!ApplyNeuralRendering(command.c_str())) {
            neuralStatus_ = Tr("Cheeky rejected the change. Check its DLSS-NR diagnostics.");
        }
    } else if (key == "cine_convo" || key == "cine_cut") {
        // One context each: Halcyon's VR conversations (cutscenes) off for the flat screen, else [Cinematics] picks the 3D
        // screen or the director's camera in VR.
        bool const convo = key == "cine_convo";
        std::string const view = v.Text(key);
#if defined(MEVR_MENU_LE1)
        (convo ? c.cineVrConvo : c.cineVrCutscene) = view != "flat";
        HalcyonChanged(false);
        if (view != "flat") {
            Put("Cinematics", convo ? "conversations" : "cutscenes", view == "world" && convo ? "world" : view == "screen" ? "1" : "0", true);
        }
#else
        if (view == "screen" || view == "flat" || (convo && view == "world")) {
            Put("Cinematics", convo ? "conversations" : "cutscenes", view == "world" ? "world" : view == "screen" ? "1" : "0", true);
        }
#endif
    } else if (key == "cine_width") {
        Put("Cinematics", "widthM", fixed(v.Number("cine_width"), 2), final);
    } else if (key == "cine_distance") {
        Put("Cinematics", "distanceM", fixed(v.Number("cine_distance"), 2), final);
    } else if (key == "cine_depth") {
        Put("Cinematics", "depth", fixed(v.Number("cine_depth") / 100.0f * kCineDepthFull, 4), final);
    } else if (key == "cine_wheel_size") {
        Put("Cinematics", "wheelWidthM", fixed(kCineWheelWidthM * v.Number("cine_wheel_size") / 100.0f, 3), final);  // the mod re-reads it within a second
    } else if (key == "cine_ui_screen_depth") {
        Put("Cinematics", "uiAtScreenDepth", v.Flag("cine_ui_screen_depth") ? "1" : "0", true);
    } else if (key == "wrist_screen") {
        Put("WorldUi", "wrist", v.Text("wrist_screen") == "room" ? std::string("none")
            : vr::world_ui::ScreenList(vr::world_ui::Settings{}.wristScreens), true);  // the omni-tool's screens (research/57)
    } else if (key == "wrist_width") {
        Put("WorldUi", "wristMenuWidthM", fixed(v.Number("wrist_width"), 2), final);  // their size on the wrist (research/57)
    } else if (key == "world_ui") {
        Put("WorldUi", "on", onOff("world_ui"), true);
    } else if (key == "galaxy_holo") {
        Put("Galaxy", "hologram", onOff("galaxy_holo"), true);
    } else if (key == "voice_on") {
        // Voice (research/54 "The menu's Voice page"): the recognizer restarts with the file's [Voice] (plugin/Voice).
        Put("Voice", "enabled", onOff("voice_on"), true);
        voice::Restart(v.Flag("voice_on") ? "the menu: voice orders on" : "the menu: voice orders off");
    } else if (key == "voice_model") {
        std::string const model = ms::VoiceModelChoice(v.Text("voice_model"));
        Put("Voice", "model", model, true);
        voice::Restart("the menu: the " + model + " model");
    } else if (key == "mic") {
        std::string const pick = v.Text("mic");
        voice::MenuView const view = voice::Menu();
        if (pick == "default") {
            WriteVoiceDevice({});
        } else if (pick != "missing") {
            int const i = std::atoi(pick.c_str());
            if (i < 0 || i >= static_cast<int>(view.devices.size())) {
                return;
            }
            WriteVoiceDevice(view.devices[static_cast<std::size_t>(i)]);  // the whole name: a part of it that is unique
        } else {
            return;
        }
        voice::Restart(pick == "default" ? std::string("the menu: the default microphone")
                                         : "the menu: microphone " + view.devices[static_cast<std::size_t>(std::atoi(pick.c_str()))]);
    } else if (key == "ear_cue") {
        Put("Voice", "earCueStrength", fixed(v.Number("ear_cue") / 100.0f, 2), final);  // the mod re-reads it

    } else if (key == "thespian_on") {
        Put("Thespian", "on", onOff("thespian_on"), true);  // the mod re-reads [Thespian] every second
    } else if (key == "thespian_strictness") {
        Put("Thespian", "strictness", v.Text("thespian_strictness"), true);
    } else if (key == "thespian_hand") {
#if defined(MEVR_MENU_LE1)
        Put("Thespian", "handPick", v.Text("thespian_hand"), true);
#endif
    } else if (key == "audio_spatial") {
        // The host reads it once when the game starts (plugin/OpenAlSoft): the row's note says so.
        Put("Audio", "spatial", ms::AudioSpatialChoice(v.Text("audio_spatial")), true);
    } else if (key == "audio_gain") {
        Put("Audio", "gainDb", fixed(std::round(v.Number("audio_gain")), 0), final);
    } else if (key == "audio_overheard") {
        Put("Audio", "overheard", onOff("audio_overheard"), true);  // the mod re-reads it (game/SoundPlace)
    } else if (key == "audio_gun") {
        Put("Audio", "gun", onOff("audio_gun"), true);
    } else if (key == "fingers") {
        Put("Hands", "fingers", onOff("fingers"), true);
    } else if (key == "vent") {
        Put("Vent", "enabled", onOff("vent"), true);
    } else if (key == "biotic_god") {
        Put("BioticGod", "on", onOff("biotic_god"), true);
    } else if (key == "mako_controls") {
        Put("Mako", "controls", onOff("mako_controls"), true);
    } else if (key == "hh_cockpit") {
        Put("Experimental", "HammerheadFirstPerson", onOff("hh_cockpit"), true);
    } else if (key == "hh_display") {
        Put("Experimental", "HammerheadOpticMode", onOff("hh_display"), true);
    } else if (key == "hh_hotas") {
        Put("Experimental", "HammerheadPhysicalHOTAS", onOff("hh_hotas"), true);
    } else if (key == "hh_eye") {
        Put("Hammerhead", "eyeTrimM", fixed(v.Number("hh_eye"), 2), final);
    } else if (key == "hh_grab" || key == "hh_travel") {
        bool const grab = key == "hh_grab";
        Put("Hammerhead", grab ? "grabRadiusM" : "throttleTravelM", fixed(v.Number(grab ? "hh_grab" : "hh_travel") / 100.f, 3), final);
    } else if (key == "hh_tilt" || key == "hh_dead") {
        bool const tilt = key == "hh_tilt";
        Put("Hammerhead", tilt ? "stickTiltDeg" : "stickDeadZoneDeg", fixed(v.Number(tilt ? "hh_tilt" : "hh_dead"), 0), final);
    } else if (key == "cockpit") {
        Put("Cockpit", "enabled", onOff("cockpit"), true);
    } else if (key == "hair_physics") {
        Put("Hair", "on", onOff("hair_physics"), true);
    } else if (key == "body_jiggle") {
        Put("Hair", "jiggle", onOff("body_jiggle"), true);
    } else if (key == "club_boost") {
        // Off: the clubs' women move and look as everyone else (twice the jiggle and the dancers' shapes, on).
        bool const on = v.Flag("club_boost");
        Put("Hair", "clubJiggle", on ? "2" : "1", true);
        Put("Hair", "clubSize", on ? "1" : "0", true);
    } else if (key == "mako_seat") {
        bool const bottom = v.Text("mako_seat") == "bottom" && vr::mako_seat::BottomAvailable(mevr::engine::AsiDir());
        Put("Cockpit", "seatPosition", bottom ? "bottom" : "top", true);
    } else if (key == "wrist_status") {
        Put("Hud", "wristStatus", onOff("wrist_status"), true);
    } else if (key == "gun_status") {
        Put("Hud", "gunStatus", onOff("gun_status"), true);
    } else if (key == "interact_label") {
        Put("Interact", "label", onOff("interact_label"), true);
    } else if (key == "interact_label_size") {
        Put("Interact", "labelHeightDeg", fixed(6.0f * v.Number("interact_label_size") / 100.0f, 2), final);
    } else if (key == "streamer") {
        Put("Spectator", "enabled", onOff("streamer"), true);  // the mod re-reads the file within a second
    } else if (key == "streamer_view") {
        std::string const view = v.Text("streamer_view");
        Put("Spectator", "view", view == "wide" || view == "tight" ? view : std::string("full"), true);
    } else if (key == "streamer_stab") {
        std::string const stab = v.Text("streamer_stab");
        Put("Spectator", "stabilize", stab == "off" || stab == "strong" ? stab : std::string("gentle"), true);
    } else if (key == "scope_grade") {
        Put("Sights", "scopeCapturePost", onOff("scope_grade"), true);  // the mod applies it to the next scope capture it makes
    } else if (key == "language") {
        std::string const code = v.Text("language");
        languageSetting_ = i18n::Known(code) ? code : "auto";
        Put("Menu", "language", languageSetting_, true);
        ApplyLanguage();
    } else if (key == "turn") {
        Put("Comfort", "turn", v.Text("turn") == "snap" ? "snap" : "game", true);
    } else if (key == "snap") {
        Put("Comfort", "snapDeg", v.Text("snap"), true);
    } else if (key == "vignette") {
        Put("Comfort", "vignette", onOff("vignette"), true);
    } else if (key == "vignette_strength") {
        Put("Comfort", "vignetteStrength", fixed(v.Number("vignette_strength") / 100.0f, 2), final);
    } else if (key == "vignette_when") {
        Put("Comfort", "vignetteWhen", v.Text("vignette_when") == "move" ? "move" : "turn", true);
    } else if (key == "play_position") {
        auto const cal = calibration::GetSummary();
        if (!cal.key.empty()) {
            std::string const section = "Calibration." + cal.key;
            Put(section.c_str(), "position", v.Text("play_position") == "seated" ? "seated" : "standing", true);
        }
    } else if (key == "crouch") {
        Put("Hands", "physicalCrouch", onOff("crouch"), true);
    } else if (key == "screen_shake") {
        std::string const shake = v.Text("screen_shake");
        Put("Comfort", "screenShake", shake == "full" ? "1" : shake == "low" ? "0.3" : "0", true);
    } else if (key == "view_shake") {
        Put("Comfort", "viewShake", onOff("view_shake"), true);
    } else if (key == "pause") {
        Put("Menu", "pause", onOff("pause"), true);
        pause_ = v.Flag("pause");
    } else if (key == "grip_holds") {
        Put("Holsters", "gripHolds", onOff("grip_holds"), true);
    } else if (key == "holsters") {
        Put("Holsters", "enabled", onOff("holsters"), true);
    } else if (key == "holster_buzz") {
        Put("Holsters", "hapticAmplitude", fixed(v.Number("holster_buzz") / 100.0f, 2), final);
    } else if (key == "left_trigger") {
        Put("Controls", "leftTrigger", v.Text("left_trigger"), true);
    } else if (key == "throwables") {
        Put("Throwables", "enabled", onOff("throwables"), true);
        Put("Throwables", "melee", onOff("throwables"), true);
    } else if (key == "recoil_buzz") {
        Put("Hands", "recoilHaptic", fixed(v.Number("recoil_buzz") / 100.0f, 2), final);
    } else if (key == "aim_assist") {
        Put("Hands", "aimAssist", onOff("aim_assist"), true);
    } else if (key == "explore_stance") {
        Put("Hands", "exploreStance", onOff("explore_stance"), true);
    } else if (key == "constant_eye") {
        Put("Hands", "constantEye", onOff("constant_eye"), true);
    } else if (key == "eye_test") {
        std::string const step = v.Text("eye_test");
        Put("Hands", "eyeTest", step == "me1" ? "2" : step == "between" ? "1" : "0", true);
    } else {
        handled = false;
    }
    if (handled) {
        return;
    }
    if (key == "draw_rate") {
        Put("Hands", "drawRate", fixed(v.Number("draw_rate"), 1), final);
    } else if (key == "gun_kick") {
        Put("Hands", "gunKick", onOff("gun_kick"), true);
    } else if (key == "sight_picture") {
        // A choice made is written as made (research/126): auto stays only until the player picks.
        Put("Controls", "sightPicture", v.Text("sight_picture") == "calibrated" ? "calibrated" : "fixed", true);
    } else if (key == "gun_angle") {
        auto const cal = calibration::GetSummary();
        if (!cal.key.empty() && !cal.running) {
            Put(vr::manual_calibration::Section(cal.key).c_str(), "gunPitchDeg",
                std::format("{:.0f}", vr::gun_hold::BoundedAngle(v.Number("gun_angle"))), final);
        }
    } else if (key == "trim_pitch" || key == "trim_yaw" || key == "trim_roll") {
        char const* name = key == "trim_pitch" ? "handPitch" : key == "trim_yaw" ? "handYaw" : "handRoll";
        float const value = key == "trim_pitch" ? v.Number(key) + ms::kHandPitchDefault : v.Number(key);
        Put("Hands", name, fixed(value, 1), final);
    } else if (key == "sight_pistol") {
        Put("Sights", "pistol", ms::SightValue(v.Text(key), ""), true);
    } else if (key == "sight_shotgun") {
        Put("Sights", "shotgun", ms::SightValue(v.Text(key), ""), true);  // no scope chip: the shotgun's model has none
    } else if (key == "sight_rifle") {
        // A red dot by default (research/21 section 15). A scope is the assault rifle's own (its model has one: section 14),
        // 1.5x unless it had another zoom.
        std::wstring const& path = mevr::host::SettingsPath();
        wchar_t previous[64]{};
        mevr::vr::settings_file::String(L"Sights", L"assaultRifle", L"dot", previous, 64, path.c_str());
        Put("Sights", "assaultRifle", ms::SightValue(v.Text(key), Narrow(previous), 1.5f), true);
    } else if (key == "sight_sniper") {
        std::wstring const& path = mevr::host::SettingsPath();
        wchar_t previous[64]{};
        mevr::vr::settings_file::String(L"Sights", L"sniperRifle", L"scope auto", previous, 64, path.c_str());
        Put("Sights", "sniperRifle", ms::SightValue(v.Text(key), Narrow(previous), 0.0f), true);
#if defined(MEVR_MENU_LE1)
    } else if (key == "steamvr_smoothing") {
        if (Lower(colour::GetMenuState().runtime).find("steamvr") == std::string::npos) return;
        bool const off = v.Text(key) == "off";
        Put("Display", "steamvrSmoothing", off ? "off" : "steamvr", true);
        steamvr_smoothing::Request(off);
#endif
    } else if (key == "upscale") {
        Put("Upscale", "method", v.Text("upscale") == "fsr" ? "fsr" : "off", true);  // plugin/Upscale re-reads it within a second
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
    } else if (key == "afw_mode") {
        std::string const mode = v.Text(key);
        if (mode != "0" && (mode != "5" || v.Flag("afw_blocked"))) return;
        dlssConfirmRestart_ = false;
        dlssRestartMsg_.clear();
        Put("Stereo", "alternateFrameWarp", mode, true);
#endif
#if defined(MEVR_STEREO_NGX)
    } else if (key == "dlss_mode" || key == "dlss_quality") {
        dlssConfirmRestart_ = false;
        dlssRestartMsg_.clear();
        std::string const mode = v.Text("dlss_mode");
        std::string const tier = v.Text("dlss_quality");
        if (mode != "0" && mode != "1" && !(mode == "2" && v.Flag("dlss_foveated"))) return;
#if defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3)
        if (mode == "2" && v.Text("afw_mode") != "0") return;   // the hybrid takes DLSS's full eye only (research/78)
#endif
        constexpr char const* stereo = "Stereo";
        if (mode != "0") {
            // Ultra Quality (5), Quality, Performance, Ultra Performance; no DLAA (research/78).
            if (tier.size() != 1 || (tier[0] != '5' && (tier[0] < '0' || tier[0] > '2')) || !v.Flag("dlss_ready")) return;
#if defined(MEVR_MENU_LE1)
            static constexpr char const* sizes[] = {"dlss-quality", "dlss-performance", "dlss-ultra", "dlss-dlaa",
                                                    "dlss-balanced", "dlss-ultraquality"};
            if (!SetResolution(sizes[tier[0] - '0'])) return;
#else
            if (!SetDlssResolution(kDlssSizes[tier[0] - '0'])) return;
#endif
        } else if (key == "dlss_mode") {
#if !defined(MEVR_MENU_LE1)
            if (!SetDlssResolution({})) return;
#endif
            // An earlier diagnostic install also enabled standalone projection jitter and guides.
            // Clear those when returning to the spatial eye copy. SR enables both itself on startup.
            Put(stereo, "temporalJitter", "0", false);
            Put(stereo, "temporalGuides", "0", false);
        }
        Put(stereo, key == "dlss_mode" ? "dlssSr" : "dlssSrQuality", key == "dlss_mode" ? mode : tier, false);
        // The tier the size was set for, with the mode: a saved DLAA shows as Quality and is sized as Quality above.
        if (key == "dlss_mode" && mode != "0") Put(stereo, "dlssSrQuality", tier, false);
        Flush(true);
#endif
    } else if (key == "fsr_sharpness") {
        Put("Upscale", "sharpness", fixed(v.Number("fsr_sharpness") / 100.0f, 2), final);
    } else if (key == "fsr_denoise") {
        Put("Upscale", "denoise", onOff("fsr_denoise"), true);  // plugin/Upscale re-reads it within a second
#if defined(MEVR_MENU_LE1)
    } else if (key == "cull_px") {
        Put("Performance", "minScreenRadiusPx", v.Text("cull_px"), true);  // plugin/RenderLevers re-reads it within a second
        ClearCullTenths();
    } else if (key == "eye_edge") {
        Put("Performance", "otherEyeWedge", v.Text("eye_edge"), true);  // plugin/RenderLevers re-reads it within a second
    } else if (key == "view_shape") {
        Put("Performance", "oneDrawWindow", v.Text("view_shape") == "shared" ? "1" : "0", true);
#endif
    } else if (key == "frame_wait") {
        Put("Performance", "earlyFrameWait", v.Text("frame_wait"), true);  // plugin/QuestPacing re-reads it within a second
#if !defined(MEVR_MENU_LE1)
    } else if (key == "held_vis") {
        // Draw burst limit (research/125 sections 7f-7g): plugin/RenderLevers re-reads the three keys within a second, and
        // [Performance] is each game's own, so ME2's pick stays ME2's.
        namespace hv = vr::held_visibility;
        std::string const choice = v.Text("held_vis");
        bool const strict = choice == "strict";
        Put("Performance", "heldVisibility", choice == "off" ? "0" : "2", true);
        Put("Performance", "heldVisibilityFloor", std::format("{}", strict ? hv::kStrictFloor : hv::Rules{}.newFloor), true);
        Put("Performance", "heldVisibilitySharePct", std::format("{}", strict ? hv::kStrictSharePct : hv::kStandardSharePct),
            true);
#endif
    } else if (key == "grass") {
        // game/SystemSettings applies the section by `scale set` within a second of the file's change.
        Put("SystemSettings", "FoliageDrawRadiusMultiplier", fixed(vr::perf_modes::FoliageFromPercent(v.Number("grass")), 2), final);
#if defined(MEVR_MENU_LE1)
    } else if (key == "dyn_shadows") {
        Put("SystemSettings", "DynamicShadows", v.Flag("dyn_shadows") ? "True" : "False", true);
#endif
    } else if (key == "ambient_occl") {
        Put("SystemSettings", "AmbientOcclusion", v.Flag("ambient_occl") ? "True" : "False", true);
    } else if (key == "sight_assist") {
        Put("Sights", "assist", onOff("sight_assist"), true);
    } else if (key == "sight_converge") {
        Put("Sights", "converge", onOff("sight_converge"), true);
    }
    // ---- Colour (both games) ----
    else if (key == "profile") {
        cv::Profile const p = cv::ParseProfile(v.Text("profile")).value_or(cv::Profile::Auto);
        colourDirty_ = false;
        colour::SelectProfile(p);
    } else if (key == "c_brightness" || key == "c_contrast" || key == "c_saturation" || key == "c_midtones" || key == "c_black") {
        colour_.brightness = ms::ColourFromPercent(v.Number("c_brightness"));
        colour_.contrast = ms::ColourFromPercent(v.Number("c_contrast"));
        colour_.saturation = ms::ColourFromPercent(v.Number("c_saturation"));
        colour_.gamma = v.Number("c_midtones");
        colour_.black = v.Number("c_black");
        colour::SetCustom(colour_, false);  // live; written once the slider rests
        colourDirty_ = true;
        colourChangedMs_ = Now();
    }
#if !defined(MEVR_MENU_LE1)
    // ---- ME2's renderer (plugin/Renderer.hpp's MenuRows: Halcyon ME2's MELE2VR.ini, saved when the menu closes) ----
    else if (key == "walk") {
        Put("Comfort", "walk", v.Text("walk") == "hand" ? "hand" : "head", true);
    } else if (key == "look_smooth" || key == "flat_size" || key == "mirror") {
        renderer::MenuRows rows = renderer::GetMenuRows();
        if (key == "look_smooth") {
            rows.lookSmoothing = v.Number(key);
        } else if (key == "flat_size") {
            rows.flatScreenWidthM = v.Number(key);
        } else {
            rows.mirrorPresentEvery = ms::MirrorPresentEvery(v.Text(key));
        }
        renderer::SetMenuRows(rows);
        HalcyonChanged(false);  // saved 2 s after the last change, and when the menu closes
    } else if (key == "hud_distance" || key == "hud_size" || key == "panel_below" || key == "panel_follow" || key == "reticle") {
        renderer::HudSettings hud = renderer::Hud();
        if (key == "hud_distance") {
            hud.hudPanelDistanceM = v.Number(key);
            Put("Hud", "hudPanelDistanceM", fixed(hud.hudPanelDistanceM, 2), final);
        } else if (key == "hud_size") {
            hud.hudPanelWidthM = 1.3f * v.Number(key) / 100.0f;
            Put("Hud", "hudPanelWidthM", fixed(hud.hudPanelWidthM, 3), final);
        } else if (key == "panel_below") {
            hud.hudPanelDropM = v.Number(key);
            Put("Hud", "hudPanelDropM", fixed(hud.hudPanelDropM, 2), final);
        } else if (key == "panel_follow") {
            hud.hudPanelFollowDeg = v.Number(key);
            Put("Hud", "hudPanelFollowDeg", fixed(hud.hudPanelFollowDeg, 0), final);
        } else {
            hud.handReticle = v.Flag(key);
            Put("Hud", "handReticle", hud.handReticle ? "1" : "0", true);
        }
        renderer::SetHud(hud);
    } else if (key == "res_scale") {
        ResolutionMoved(v.Number(key));
    } else if (key == "perf_mode") {
        // A mode's bundle over the sequels' levers (research/60 "The sequels' modes"): the live ones key by key (never the cull or the
        // dynamic shadows: vr::perf_modes::kSequelLevers), then its render size as the row above sets one.
        namespace pm = vr::perf_modes;
        if (pm::Mode const* mode = pm::Find(v.Text("perf_mode"))) {
            for (pm::Edit const& edit : pm::Edits(mode->levers, pm::kSequelLevers)) {
                Put(edit.section.c_str(), edit.key.c_str(), edit.value, true);
            }
            resPending_ = 0.0f;  // the mode's size wins over a slider move that hasn't rested yet
            bool const sized = SetResolution(mode->levers.resolution);
            std::string const against = pm::Differences(mode->levers, pm::Find(pm::kDefault)->levers, pm::kSequelLevers);
            log::Info("main menu: performance mode {}{}{}", mode->key, against.empty() ? std::string() : ": " + against + " (against Balanced)",
                sized ? "" : "; the render resolution waits until the headset's size is known");
        }
    } else {
        log::Warn("main menu: no {} setting behind '{}' yet (its row is greyed out)", renderer::Capabilities().name, key);
    }
#else
    // ---- Halcyon's config ----
    else if (key == "walk") {
        // Where I look: Halcyon's moveFollowsHead (as before). Left hand: [Comfort] walk = hand, the mod's flag and the
        // host's stick turn (research/31); moveFollowsHead stays as it is (the host takes Halcyon's turn off first).
        // Shepard's body: moveFollowsHead off (Halcyon's own), [Comfort] walk = head; no longer a chip (2026-11-04), so picking
        // Where I look turns moveFollowsHead back on.
        std::string const walk = v.Text("walk");
        bool const hand = walk == "hand";
        bool const body = walk == "body";
        Put("Comfort", "walk", hand ? "hand" : "head", true);
        if (!hand && c.moveFollowsHead == body) {
            c.moveFollowsHead = !body;
            HalcyonChanged(false);
        }
    } else if (key == "res_scale") {
        ResolutionMoved(v.Number(key));
    } else if (key == "perf_mode") {
        // A mode's bundle (research/60): its live levers key by key, then its render resolution as the row above sets one. The
        // Custom chip only shows; it sets nothing.
        namespace pm = vr::perf_modes;
        if (pm::Mode const* mode = pm::Find(v.Text("perf_mode"))) {
            for (pm::Edit const& edit : pm::Edits(mode->levers)) {
                Put(edit.section.c_str(), edit.key.c_str(), edit.value, true);
            }
            ClearCullTenths();
            resPending_ = 0.0f;  // the mode's size wins over a slider move that hasn't rested yet
            bool const sized = SetResolution(mode->levers.resolution);
            std::string const against = pm::Differences(mode->levers, pm::Find(pm::kDefault)->levers);
            log::Info("main menu: performance mode {}{}{}", mode->key, against.empty() ? std::string() : ": " + against + " (against Balanced)",
                sized ? "" : "; the render resolution waits until the headset's size is known");
        }
    } else if (key == "steady_cine") {
        c.cineFpsCap = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "hud_distance") {
        c.hudPanelDistanceM = v.Number(key);
        HalcyonChanged(false);
    } else if (key == "hud_size") {
        c.hudPanelWidthM = 1.3f * v.Number(key) / 100.0f;
        HalcyonChanged(false);
    } else if (key == "reticle") {
        c.handReticle = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "recenter_key") {
        c.recenterKeyEnabled = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "look_speed") {
        c.lookSensitivity = v.Number(key);
        HalcyonChanged(false);
    } else if (key == "look_smooth") {
        c.headLookSmoothing = v.Number(key);
        HalcyonChanged(false);
    } else if (key == "flat_menus") {
        c.menuFlat = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "flat_galaxy") {
        c.galaxyFlat = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "fp_on") {
        c.fpEnabled = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "fp_hide_head") {
        c.fpHideHead = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "fp_back") {
        c.flatScreenDistance = v.Number(key);
        c.screenDistanceEnabled = true;
        HalcyonChanged(false);
    } else if (key == "fp_right" || key == "fp_up") {
        (key == "fp_right" ? c.cameraOffsetRight : c.cameraOffsetUp) = v.Number(key);
        c.cameraOffsetEnabled = true;
        HalcyonChanged(false);
    } else if (key == "lean") {
        c.leanEnabled = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "flat_size") {
        float const w = v.Number(key);
        c.menuMonoQuadWidth = c.galaxyMonoQuadWidth = c.convoMonoQuadWidth = c.cutsceneMonoQuadWidth = c.movieMonoQuadWidth = w;
        HalcyonChanged(false);
    } else if (key == "fov_fill") {
        c.vrFovFillEnabled = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "vr_mode") {
        std::string const mode = v.Text(key);
        // As Halcyon's mode radio: the modes are exclusive, the old side-by-side stereo is never on, the choice is saved,
        // and the resolution the mode needs is written to GamerSettings.ini for the next launch.
        c.sfr2Enabled = mode == "stereo";
        c.aerEnabled = false;
        c.dibrEnabled = mode == "dibr";
        c.stereoEnabled = false;
        HalcyonChanged(true);
        int wx = 0, wy = 0;
        if (!noSave_) {  // as the resolution: GamerSettings.ini only with the profile
            MELEVR::Config::ApplyResolutionForCurrentMode(&wx, &wy);
        }
        modeNote_ = noSave_ ? Tr("Not saved: the VR settings were reset this session (Advanced > Profiles > Save keeps it).")
                  : wx > 0 ? TrF("Resolution set to {0} \xC3\x97 {1}: restart the game to apply this mode.", wx, wy)
                           : Tr("Restart the game to apply this mode.");
        log::Info("main menu: VR mode {} ({})", mode, modeNote_);
    } else if (key == "life_size") {
        c.sfr2Metric = v.Flag(key);  // life-size stereo (research/30)
        HalcyonChanged(false);
        log::Info("main menu: life-size stereo {}", c.sfr2Metric ? "on" : "off");
    } else if (key == "extra_depth") {
        c.sfr2MetricDepth = v.Number(key);
        HalcyonChanged(false);
    } else if (key == "eye_frustum") {
        c.sfr2MetricEyeFrustum = v.Flag(key);  // mode 2 (each eye's own frustum) or mode 1 (the symmetric window)
        HalcyonChanged(false);
        log::Info("main menu: each eye's own field of view {}", c.sfr2MetricEyeFrustum ? "on" : "off");
    } else if (key == "eye_distance") {
        c.sfr2HalfEyeUU = v.Number(key) * 0.5f;  // the row shows both eyes apart
        HalcyonChanged(false);
    } else if (key == "convergence") {
        c.sfr2Convergence = v.Number(key);
        HalcyonChanged(false);
    } else if (key == "swap_eyes") {
        c.sfr2SwapEyes = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "quest_fov") {
        c.questFovMatch = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "dof") {
        c.disableDof = !v.Flag(key);
        MELEVR::D3DCapture::EnsureDepthOfFieldSetting(c.disableDof);  // GamerSettings.ini, for the next launch
        HalcyonChanged(true);
    } else if (key == "mirror") {
        c.mirrorPresentEvery = ms::MirrorPresentEvery(v.Text(key));
        HalcyonChanged(false);
    } else if (key == "panel_below") {
        c.hudPanelDropM = v.Number(key);
        HalcyonChanged(false);
    } else if (key == "panel_follow") {
        c.hudPanelFollowDeg = v.Number(key);
        HalcyonChanged(false);
    } else if (key == "g_convo") {
        c.convoEnabled = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "g_designer") {
        c.designerUiEnabled = v.Flag(key);
        HalcyonChanged(false);
    } else if (key == "convo_size" || key == "designer_size") {
        WriteSize(Movie(c, key == "designer_size"), v.Number(key));
        HalcyonChanged(false);
    } else if (key == "convo_x" || key == "designer_x") {
        UiMovie const m = Movie(c, key == "designer_x");
        *m.offsetX = m.defOffsetX + v.Number(key);
        HalcyonChanged(false);
    } else if (key == "convo_y" || key == "designer_y") {
        UiMovie const m = Movie(c, key == "designer_y");
        *m.offsetY = m.defOffsetY - v.Number(key);  // up is +; Flash's y grows downward
        HalcyonChanged(false);
    } else {
        log::Warn("main menu: no setting behind '{}'", key);
    }
#endif
}

// The headset tour (research/113): the stop tools/headset-tour.ps1 shows while one runs (plugin/HeadsetTour), for the Tour section
// and the report page's tour line.
void Settings::ReadTour(menu::Values& v) {
    namespace ht = vr::headset_tour;
    headset_tour::View const tour = headset_tour::Current();
    if (tour.on && tour.stop.seq != tourSeenSeq_) {
        tourSeenSeq_ = tour.stop.seq;
        tourMsg_.clear();  // a new stop (or the same one played again)
    }
    if (tourReport_ && (!tour.on || tour.stop.seq != tourReportSeq_ || tour.stop.id != tourReportId_)) {
        tourReport_ = false;  // the stop moved on, or the tour ended, before the report was saved
    }
    v.numbers["tour_on"] = tour.on ? 1.0f : 0.0f;
    v.numbers["tour_answered"] = tour.answered ? 1.0f : 0.0f;
    v.numbers["tour_report"] = tourReport_ ? 1.0f : 0.0f;
    if (tour.on) {
        v.texts["tour_progress"] = ht::Progress(tour.stop);
        v.texts["tour_title"] = tour.stop.title.empty() ? tour.stop.key : tour.stop.title;
        v.texts["tour_game"] = ht::GameTitle(tour.stop.game) + (tour.stop.kind.empty() ? std::string() : " \xC2\xB7 " + tour.stop.kind);
        v.texts["tour_check"] = tour.stop.check;
        v.texts["tour_how"] = tour.stop.how;
        v.texts["tour_state"] = ht::StateText(tour.stop);
        v.texts["tour_tag"] = ht::ReportTag(tour.stop);
    }
    v.texts["tour_msg"] = tourMsg_;
}

void Settings::Command(std::string const& name, std::string const& argument, menu::Values& v) {
    log::Info("main menu: {}{}{}", name, argument.empty() ? "" : " ", argument);
    if (name == "manual_reset") {
        auto const cal = calibration::GetSummary();
        if (!cal.key.empty() && !cal.running) {
            auto const section = vr::manual_calibration::Section(cal.key);
            for (auto const& f : vr::manual_calibration::kFields) {
                v.numbers[f.menu] = 0.0f;
                Put(section.c_str(), f.ini, "0", true);
            }
        }
    } else if (name == "manual_baseline") {
        auto const cal = calibration::GetSummary();
        if (!cal.key.empty() && !cal.running) {
            auto const section = vr::manual_calibration::Section(cal.key);
            std::size_t const first = v.Text("manual_hand") == "left" ? 1u : 7u;
            for (std::size_t i = first; i < first + 6; ++i) {
                auto const& f = vr::manual_calibration::kFields[i];
                v.numbers[f.menu] = 0;
                Put(section.c_str(), f.ini, "0", true);
            }
            calibration::InvalidateManualAdjustments();
            v.texts["manual_live_note"] = Tr("This hand's manual overrides are zero. Guided calibration and runtime poses remain in use.");
        }
    } else if (name == "gun_from_pistol") {
        // "Use my pistol calibration" (research/126 Q2): the Gun angle that gives the fixed grip the calibrated pistol hold's
        // pitch (its sideways turn left out: every gun straight ahead of the handle).
        auto const cal = calibration::GetSummary();
        auto const trim = vr::calibration::ParseRotation(cal.pistolTrim);
        if (!cal.key.empty() && !cal.running && trim) {
            float const angle = vr::gun_hold::AngleFor(DefaultGunPitch(cal.key), *trim);
            v.numbers["gun_angle"] = angle;
            Put(vr::manual_calibration::Section(cal.key).c_str(), "gunPitchDeg", std::format("{:.0f}", angle), true);
            log::Info("main menu: the Gun angle is {:+.0f} from the calibrated pistol hold ({:.1f} degrees below the grip) for [{}]",
                angle, vr::gun_hold::PitchOf(*trim), cal.key);
        }
    } else if (name == "manual_live") {
        if (v.Flag("manual_ready")) after_ = After::LiveAdjust;
    } else if (name == "dlss_restart" && (v.Flag("dlss_pending") || v.Flag("afw_pending"))) {
        if (dlssConfirmRestart_) {
            Flush(true);
            dlssRestartMsg_ = saveFailed_ ? Tr("Couldn't save the settings. Check write access before restarting.")
                                         : setup_request::RestartGame(renderer::GameWindow());
        }
        dlssConfirmRestart_ = !dlssConfirmRestart_;
    } else if (name == "dlss_cancel_restart") {
        dlssConfirmRestart_ = false;
#if defined(MEVR_MENU_LE1)
    } else if (name == "steamvr_smoothing") {
        // Clicking a selected chip retries a failed request or restores a choice changed in SteamVR's dashboard.
        if ((argument == "steamvr" || argument == "off") &&
            Lower(colour::GetMenuState().runtime).find("steamvr") != std::string::npos) {
            v.texts["steamvr_smoothing"] = argument;
            Write("steamvr_smoothing", v, true);
        }
    } else if (name == "voice_key_set") {
        // The hook sees keydown before it swallows it; GetAsyncKeyState cannot capture with the menu open.
        keyWaitMs_ = Now();
        MELEVR::Menu::BeginKeyCapture();
    } else if (name == "voice_key_clear") {
        keyWaitMs_ = 0;
        MELEVR::Menu::CancelKeyCapture();
        Put("Voice", "key", "0", true);
        voice::SetKey(0);
#endif
    } else if (name == "voice_restart") {
        voice::Restart("the menu's Restart");
    } else if (name == "resume") {
        after_ = After::Close;
    } else if (name == "tour") {
        // The Tour section's Looks right, Play again, Next and End tour (research/113): the answer for the driver, the menu closed.
        if (auto const answer = vr::headset_tour::AnswerFromName(argument); answer && *answer != vr::headset_tour::Answer::Problem) {
            tourReport_ = false;
            if (headset_tour::Answer(*answer, false, tourMsg_)) {
                after_ = After::Close;
            }
        }
    } else if (name == "tour_problem") {
        // Problem: the report page, armed with the stop's tag; its Send or Save answers the stop (bug_save / bug_send below).
        headset_tour::View const tour = headset_tour::Current();
        if (tour.on && !tour.answered) {
            tourReport_ = true;
            tourReportSeq_ = tour.stop.seq;
            tourReportId_ = tour.stop.id;
            v.texts["section"] = "report";
        }
    } else if (name == "tour_problem_only") {
        // The report page's "Only mark it": the problem recorded without a report.
        tourReport_ = false;
        if (headset_tour::Answer(vr::headset_tour::Answer::Problem, false, tourMsg_)) {
            after_ = After::Close;
        }
    } else if (name == "game_menu") {
        after_ = After::GameStart;
    } else if (name == "game_back") {
        // No button sends it since 2026-11-28 (the owner: "Holster should come off all 3"; a let-go at the holster is the way);
        // the request behind it (game/GameMenuRequest's Holster) stays for `mevr omni holster`.
        after_ = After::GameBack;
    } else if (name == "game_leave") {
        after_ = After::GameLeave;
    } else if (name == "calibrate") {
        after_ = After::Calibrate;
    } else if (name == "recenter") {
        renderer::RequestRecenter();
    } else if (name == "align") {
        after_ = After::Align;
    } else if (name == "measure") {
        measure_ = Measure::WaitRelease;  // the click itself may be a trigger pull
        measureSinceMs_ = Now();
        measureMsg_ = Tr("Hold both arms straight out to the sides (a T) and pull either trigger.");
    } else if (name == "classic") {
        after_ = After::Classic;
    } else if (name == "snapshot") {
        after_ = After::Snapshot;
    } else if (name == "record") {
        testloop::RequestRecording(testloop::GetStatus().recording ? 0 : 1);
    } else if (name == "report") {
        // MEVR Setup writes the zip in its own process, now (plugin/ReportRequest): the menu stays open.
        report_request::Request(v.Flag("report_snapshot"), v.Flag("report_perf"), reportMsg_);
    } else if (name == "crash_dismiss") {
        report_request::DismissCrash();
    } else if (name == "bug_speak") {
        voice::SetDictation(!voice::GetDictation().listening);
    } else if (name == "bug_clear") {
        voice::ClearDictation();
        bugMsg_.clear();
        bugAsked_ = false;
    } else if (name == "bug_send" && !sendAccepted_ && !localReports_ && !sendArmed_) {
        sendArmed_ = true;  // the first Send shows what is sent; a second one sends (research/101 "Consent")
    } else if (name == "bug_save" || name == "bug_send") {
        bool const send = name == "bug_send" && canSend_;
        bool const local = send && localReports_;
        if (send && !local && !sendAccepted_) {
            report_request::AcceptSend();
            sendAccepted_ = true;
        }
        sendArmed_ = false;
        voice::SetDictation(false);
        report_request::BugReport report;
        report.description = voice::GetDictation().text;  // what was heard by now; the last partial counts
        report.snapshot = v.Flag("bug_snapshot");
        report.recent = v.Flag("bug_recent");
        // The headset tour's Problem (research/113): the report carries the stop's tag, so the driver finds its folder.
        headset_tour::View const tour = tourReport_ ? headset_tour::Current() : headset_tour::View{};
        bool const tagged = tour.on && tour.stop.seq == tourReportSeq_ && tour.stop.id == tourReportId_;
        if (tagged) {
            report.description = vr::headset_tour::TaggedDescription(tour.stop, report.description);
        }
        if (local) {
            report.local = true;
            report.issueAfterGame = false;
        } else if (send) {
            report.send = true;
            report.relay = report_request::RelayUrl();
            report.install = report_request::InstallId();
        }
        report_request::Request(report, bugMsg_);
        voice::ClearDictation();  // the next report starts with a fresh description
        bugAsked_ = true;
        if (tagged) {
            // The menu stays open while the report is written (its snapshot is of the paused game); the driver closes it
            // once the report is in reports\inbox.
            tourReport_ = false;
            headset_tour::Answer(vr::headset_tour::Answer::Problem, true, tourMsg_);
        }
        log::Info("main menu: report a bug: {} ({} characters described, snapshot {}, recent movements {})", send ? "sent" : "saved",
            report.description.size(), report.snapshot, report.recent);
    } else if (name == "bug_send_cancel") {
        sendArmed_ = false;
    } else if (name == "place_hud") {
#if defined(MEVR_MENU_LE1)
        MELEVR::MevrBridge::RequestHudPanelReplace();
#else
        hud_panel::Recentered();
#endif
        profMsg_.clear();
    } else if (name == "perf") {
        after_ = After::Perf;
#if defined(MEVR_MENU_LE1)
    } else if (name == "ui_reset") {
        // Advanced > Game UI's Standard: the movie back to Halcyon's tuned size and place (as its HUD tab's Reset buttons).
        UiMovie const m = Movie(MELEVR::Config::Get(), argument == "designer");
        *m.scaleX = m.defScaleX;
        *m.scaleY = m.defScaleY;
        *m.offsetX = m.defOffsetX;
        *m.offsetY = m.defOffsetY;
        HalcyonChanged(false);
        log::Info("main menu: the {} back to its standard size and place", argument == "designer" ? "mission overlays" : "conversation wheel");
    } else if (name == "prof_load" || name == "prof_save") {
        int const slot = std::atoi(argument.c_str());
        if (slot >= 0 && slot < MELEVR::Config::ProfileCount()) {
            if (name == "prof_load") {
                Flush(true);
                MELEVR::Config::LoadProfile(slot);  // Halcyon's own: applies the slot and remembers it as active
                halcyonDirty_ = false;
                noSave_ = false;
                profMsg_ = TrF("Loaded {0}.", MELEVR::Config::ProfileName(slot));
            } else {
                MELEVR::Config::SaveProfile(slot);
                halcyonDirty_ = false;
                if (slot == MELEVR::Config::ActiveProfileIndex()) {
                    noSave_ = false;  // saved by hand: the session's settings are the profile's now
                    int wx = 0, wy = 0;
                    MELEVR::Config::ApplyResolutionForCurrentMode(&wx, &wy);  // GamerSettings.ini follows the saved target
                }
                profMsg_ = TrF("Saved into {0}.", MELEVR::Config::ProfileName(slot));
            }
            log::Info("main menu: {}", profMsg_);
        }
    } else if (name == "content_request") {
        setup_request::Request(contentMsg_);  // MEVR Setup opens on Optional content after the game exits (research/33)
    } else if (name == "character_textures_request") {
        setup_request::Request(characterTexturesMsg_, true);
    } else if (name == "reset") {
        if (resetArmedMs_ == 0) {
            resetArmedMs_ = Now();
            diagMsg_ = Tr("Press Confirm to put the VR view, stereo and HUD settings back to standard for this session.");
        } else {
            // Halcyon's defaults, live, but what our deploy and the player chose stays: the menu key, no head aim, the
            // render resolution, the first-run notice. Not saved over the profile (Profiles > Save keeps it).
            MELEVR::Config::VrConfig const before = MELEVR::Config::Get();
            MELEVR::Config::ResetDefaults();
            MELEVR::Config::VrConfig& c = MELEVR::Config::Get();
            c.menuKey = before.menuKey;
            c.combatHeadAim = before.combatHeadAim;
            c.makoHeadAim = before.makoHeadAim;
            c.sfr2ResX = before.sfr2ResX;
            c.sfr2ResY = before.sfr2ResY;
            c.expectedResX = before.expectedResX;
            c.expectedResY = before.expectedResY;
            c.firstRunDone = before.firstRunDone;
            c.hdrPaperWhiteNits = before.hdrPaperWhiteNits;
            // The first-person view's place is the calibration's line-up (Body & calibration), not a view setting.
            c.cameraOffsetEnabled = before.cameraOffsetEnabled;
            c.cameraOffsetRight = before.cameraOffsetRight;
            c.cameraOffsetUp = before.cameraOffsetUp;
            c.screenDistanceEnabled = before.screenDistanceEnabled;
            c.flatScreenDistance = before.flatScreenDistance;
            c.mirrorPresentEvery = 2;  // the shipped "every 2nd" (ini::HalcyonReleaseIni), not upstream's
            // Halcyon's code defaults are upstream's renderer (life-size stereo off, stick pitch on): back to ours.
            MELEVR::MevrBridge::ModernBaseline(c, "reset");
            resetArmedMs_ = 0;
            noSave_ = true;
            halcyonDirty_ = false;
            diagMsg_ = Tr("Reset for this session. Not saved: Profiles > Save keeps it; otherwise your profile comes back next launch.");
            log::Info("main menu: renderer settings reset to Halcyon's defaults for this session (menu key, head aim, resolution kept)");
        }
#else
    } else {
        log::Info("main menu: '{}' isn't on " MEVR_GAME_NAME_A " yet (its row is greyed out)", name);
#endif
    }
    (void)v;
}

void Settings::Tick(vr::controllers::State const& live, bool headValid, XrVector3f const& head) {
    std::uint64_t const now = Now();
    Flush(false);
    if (now >= nextMenuReadMs_) {
        ReadMenuSection();
    }
    if (resetArmedMs_ != 0 && now - resetArmedMs_ > kResetArmMs) {
        resetArmedMs_ = 0;
        diagMsg_.clear();
    }
    if (measure_ != Measure::Idle) {
        bool const anyTrigger = live.left.trigger > 0.6f || live.right.trigger > 0.6f;
        bool const noTrigger = live.left.trigger < 0.4f && live.right.trigger < 0.4f;
        if (now - measureSinceMs_ > kMeasureTimeoutMs) {
            measure_ = Measure::Idle;
            measureMsg_ = Tr("Timed out: no trigger pull within 30 seconds.");
        } else if (measure_ == Measure::WaitRelease && noTrigger) {
            measure_ = Measure::WaitPull;
        } else if (measure_ == Measure::WaitPull && anyTrigger && live.active && live.left.gripValid && live.right.gripValid) {
#if defined(MEVR_MENU_LE1)
            MELEVR::MevrBridge::TakeArmSample(live.left.grip.position, live.right.grip.position, headValid ? &head : nullptr,
                "the main menu");
#else
            arm_sample::Write(live.left.grip.position, live.right.grip.position, headValid ? &head : nullptr, "the main menu");
#endif
            XrVector3f const d{live.right.grip.position.x - live.left.grip.position.x, live.right.grip.position.y - live.left.grip.position.y,
                live.right.grip.position.z - live.left.grip.position.z};
            measureMsg_ = TrF("Measured: {0:.2f} m between the controllers. The arm length updates in a few seconds.",
                std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z));
            measure_ = Measure::Idle;
        }
    }
#if defined(MEVR_MENU_LE1)
    if (keyWaitMs_ != 0) {
        if (now - keyWaitMs_ > 10000) {
            keyWaitMs_ = 0;
            MELEVR::Menu::CancelKeyCapture();
        } else {
            int const key = ms::VoiceKeyFromPress(MELEVR::Menu::TakeCapturedKey(), MELEVR::Config::Get().menuKey);
            if (key != 0) {
                keyWaitMs_ = 0;
                MELEVR::Menu::CancelKeyCapture();
                Put("Voice", "key", std::to_string(key), true);
                voice::SetKey(key);
                log::Info("main menu: the voice orders' hold-to-talk key is {} ({})", KeyName(key), key);
            }
        }
    }
    perf::Status const p = perf::GetStatus();
    if (!p.pending && !p.lastCapture.empty()) {
        perfMsg_ = Tr("Saved in AppData\\Local\\MEVR\\perf. Switch on \"With the latest frame timing\" to put it in a report.");
    }
#endif
}

bool Settings::CancelPending() {
    bool cancelled = false;
    if (resetArmedMs_ != 0) {
        resetArmedMs_ = 0;
        diagMsg_.clear();
        cancelled = true;
    }
    if (measure_ != Measure::Idle) {
        measure_ = Measure::Idle;
        measureMsg_ = Tr("Measurement cancelled.");
        cancelled = true;
    }
    if (keyWaitMs_ != 0) {
        keyWaitMs_ = 0;
#if defined(MEVR_MENU_LE1)
        MELEVR::Menu::CancelKeyCapture();
#endif
        cancelled = true;
    }
    return cancelled;
}

void Settings::Closed() {
    measure_ = Measure::Idle;
    neuralStatus_.clear();
    keyWaitMs_ = 0;
    voice::SetDictation(false);  // a report's description never runs on into the game (its lines would be taken from the orders)
#if defined(MEVR_MENU_LE1)
    MELEVR::Menu::CancelKeyCapture();
#endif
    resetArmedMs_ = 0;
    dlssConfirmRestart_ = false;
    dlssRestartMsg_.clear();
    diagMsg_.clear();
    Flush(true);
}

After Settings::TakeAfter() {
    After const a = after_;
    after_ = After::Nothing;
    return a;
}

#if !defined(MEVR_MENU_LE1)
void FirstStartEyeSize() {
    // ME2 and ME3 follow the headset as ME1 does (the owner, 2026-11-18: "Follows headset like me1"): at the first VR start
    // the renderer's fixed size (ME2 4096x2304, ME3 3072x2216 as installed) becomes 0.85 of the headset's eye size at the
    // game's shape, FSR scaling it up to the eye, for the next launch; once ([Display] eyeSizeSet, ME1's key). No setup's
    // choice to wait for: MEVR Setup leaves a sequel's size to its renderer (install::GameSpec::stereoTarget).
    static bool done = false;
    if (done) {
        return;
    }
    renderer::RenderTarget const target = renderer::GetRenderTarget();
    if (!target.settable) {
        done = true;
        return;
    }
    if (target.recommendedWidth <= 0 || target.recommendedHeight <= 0) {
        return;  // VR hasn't started yet: the runtime's recommendation comes with the session
    }
    done = true;
    std::wstring const& path = mevr::host::SettingsPath();
    bool const already = mevr::vr::settings_file::Int(L"Display", L"eyeSizeSet", 0, path.c_str()) != 0;
    if (already) {
        return;
    }
    ms::Size const size = rt::FirstStartSize({target.multiple, target.minAspect}, already,
        {target.width, target.height}, target.recommendedWidth, target.recommendedHeight);
    if (size.width > 0) {
        bool const ok = renderer::SetRenderTarget(size.width, size.height);
        log::Info("first VR start: the render resolution is now 0.85 of your headset's eye size ({}x{}), {}x{} at this game's "
                  "shape (sides in multiples of {}{}), which FSR scales up to it; was {}x{}{}: it applies from the next launch "
                  "([Display] eyeSizeSet = 1)",
            target.recommendedWidth, target.recommendedHeight, size.width, size.height, target.multiple,
            target.minAspect > 0.0f ? std::format(", at least {:.2f}:1 wide", target.minAspect) : std::string(),
            target.width, target.height, ok ? "" : " (NOT written: see the renderer's log)");
        if (!ok) {
            return;  // the next launch tries again
        }
    } else {
        log::Info("first VR start: the render resolution {}x{} is already 0.85 of your headset's eye size ([Display] eyeSizeSet = 1)",
            target.width, target.height);
    }
    if (mevr::vr::settings_file::Write(L"Display", L"eyeSizeSet", L"1", path.c_str()) == 0) {
        log::Warn("first VR start: couldn't write [Display] eyeSizeSet to {}: the next VR start checks again", ini::Utf8(std::filesystem::path(path)));
    }
}
#else
void FirstStartEyeSize() {
    static bool done = false;
    if (done) {
        return;
    }
    MELEVR::XrSession::ResolutionStats resolution{};
    MELEVR::XrSession::GetResolutionStats(&resolution);
    int const recommendedW = static_cast<int>(resolution.recommendedEyeWidth);
    int const recommendedH = static_cast<int>(resolution.recommendedEyeHeight);
    if (recommendedW <= 0 || recommendedH <= 0) {
        return;  // VR hasn't started yet: the runtime's recommendation comes with the session
    }
    done = true;
    std::wstring const& path = mevr::host::SettingsPath();
    bool const already = mevr::vr::settings_file::Int(L"Display", L"eyeSizeSet", 0, path.c_str()) != 0;
    bool const wanted = setup_request::EyeSizeAtFirstStart();
    if (!wanted || already) {
        return;  // a developer deploy, a size the player chose in the setup, or done before
    }
    MELEVR::Config::VrConfig& c = MELEVR::Config::Get();
    int const oldW = c.sfr2ResX;
    int const oldH = c.sfr2ResY;
    ms::Size const size = ms::FirstStartSize(wanted, already, {oldW, oldH}, recommendedW, recommendedH);
    if (size.width > 0) {
        c.sfr2ResX = size.width;
        c.sfr2ResY = size.height;
        c.expectedResX = size.width;
        c.expectedResY = size.height;
        int const active = MELEVR::Config::ActiveProfileIndex();
        MELEVR::Config::SaveProfile(active);
        int wx = 0, wy = 0;
        MELEVR::Config::ApplyResolutionForCurrentMode(&wx, &wy);
        log::Info("first VR start: the render resolution is now 0.85 of your headset's eye size, {}x{}, which FSR scales up to it "
                  "(MEVR Setup's stand-in was {}x{}); "
                  "profile {} saved, GamerSettings.ini {}: it applies from the next launch ([Display] eyeSizeSet = 1)",
            size.width, size.height, oldW, oldH, MELEVR::Config::ProfileName(active),
            wx > 0 ? std::format("set to {}x{}", wx, wy) : std::string("unchanged (auto-set per mode is off)"));
    } else {
        log::Info("first VR start: the render resolution {}x{} is already 0.85 of your headset's eye size ([Display] eyeSizeSet = 1)", oldW, oldH);
    }
    if (mevr::vr::settings_file::Write(L"Display", L"eyeSizeSet", L"1", path.c_str()) == 0) {
        log::Warn("first VR start: couldn't write [Display] eyeSizeSet to {}: the next VR start checks again", ini::Utf8(std::filesystem::path(path)));
    }
}
#endif

} // namespace mevr::host::main_menu
