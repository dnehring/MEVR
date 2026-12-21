// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/Colour.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/MenuSettings.hpp"
#include "plugin/menu/MenuModel.hpp"

#include <openxr/openxr.h>

#include <cstdint>
#include <filesystem>
#include <string>

// What each row of our main menu drives (research/28), behind the data model (plugin/menu/MenuModel):
//   - our settings: the three games' %LOCALAPPDATA%\MEVR\settings.ini (research/25 section 20; this game's old
//     <GAME>MEVR.ini only while that can't be read), which the mod re-reads within a second ([Hands], [Holsters],
//     [Controls], [Throwables], [Sights], [Comfort], [Cinematics], [WorldUi], [Galaxy], [Hud], [Interact], [Vent],
//     [Mako], [Cockpit], [Upscale], and the menu's own [Menu]; Settings::Read's list names every section a row reads,
//     or the row snaps back to its default after a write): a row's change goes to [<section>] and so to the three
//     games, a per-game key's (core/vr/SettingsKeys PerGame: the performance levers, the first-start marker...) to this
//     game's [<section>.<GAME>]; the due edits in one write (core/vr/SettingsFile Apply: a copy moved over the file), a
//     slider's value 300 ms after it last moved, never the whole file;
//   - Halcyon's: its live config (MELEVR::Config::Get()), as its own menu edits it, saved into the active profile
//     with its own SaveProfile when the menu closes (or right away where its menu saves right away: the VR mode, the
//     resolution, depth of field). Never a reset written over a profile: the menu's Reset is for this session only;
//   - the colour (plugin/Colour), the calibration's status and results (plugin/Calibration), the test loop and the
//     frame probe (Diagnostics).
// Present thread.
namespace mevr::host::main_menu {

// What a command asks of the menu itself.
enum class After {
    Nothing,
    Close,          // Resume
    GameStart,      // close, then the mod opens the game's pause menu (ShowMenuGui; HostServices v19, game/GameMenuRequest)
    GameBack,       // close, then the mod holsters a drawn weapon (SFXGameModeDefault.TryHolster, on foot)
    GameLeave,      // close, then the mod calls the level's way out (LeaveWorld; ME2 and ME3, only where it acts)
    Calibrate,      // close, then start the guided calibration
    LiveAdjust,     // compact live panel; selected hand stays visible
    Classic,        // close, then open Halcyon's menu
    Align,          // close, then arm the camera alignment (left trigger)
    Snapshot,       // close, then take a snapshot a second later
    Perf,           // close, then measure frame timing
};

class Settings final : public menu::Backend {
public:
    Settings();

    void Read(menu::Values& values) override;
    void Write(std::string const& key, menu::Values const& values, bool final) override;
    void Command(std::string const& name, std::string const& argument, menu::Values& values) override;

    // Each frame while open: due edits written, the arm measurement, timeouts.
    void Tick(vr::controllers::State const& live, bool headValid, XrVector3f const& head);
    // The menu closed: everything pending written, Halcyon's profile saved if it changed.
    void Closed();
    // B: an armed Reset or a waiting arm measurement is called off. False if there was neither.
    bool CancelPending();
    After TakeAfter();

    // [Menu] in the settings file.
    bool PauseWanted() const { return pause_; }
    float DistanceM() const { return distance_; }
    float WidthM() const { return width_; }
    std::filesystem::path Assets() const;   // the folder with main.rml: [Menu] assets, else ASI\menu
    std::filesystem::path Fonts() const;    // ASI\fonts
    std::filesystem::path File() const;     // the settings file in use (the three games' settings.ini)
    std::filesystem::path LanguageDir() const;  // the .po catalogs (core/I18n): Assets()\lang
    // The language changed since the last call: the menu reloads its document so the .rml's text is looked up again.
    bool TakeLanguageChanged() { bool const changed = languageChanged_; languageChanged_ = false; return changed; }

    // The colour the Display page's adjusted strip shows (the live values, while a slider moves).
    vr::colour::Settings PreviewColour() const { return colour_; }
    // The Display page is open (holding A there compares).
    bool OnDisplayPage(menu::Values const& values) const { return values.Text("section") == "display"; }

private:
    void ReadMenuSection();
    void ApplyLanguage();
    void Put(char const* section, char const* key, std::string const& value, bool now);
    void Flush(bool all);
    void HalcyonChanged(bool saveNow);
    void SaveHalcyon(char const* why);
    // The render target from a Render resolution chip or a ladder tier (Display, Advanced > Performance, a performance mode):
    // Halcyon's profile and GamerSettings.ini for the next launch. False if the chip has no size yet (the headset's unknown).
    bool SetResolution(std::string const& choice);
#if defined(MEVR_STEREO_NGX) && (defined(MEVR_WITH_HALCYON_LE2) || defined(MEVR_WITH_HALCYON_LE3))
    bool SetDlssResolution(std::string_view preset, std::string_view choice = {});
#endif
    // An old file's [Performance] minScreenRadiusTenths emptied, so the cull a row or a mode writes counts.
    void ClearCullTenths();

    vr::menu_settings::PendingWrites pending_;
    vr::menu_settings::PendingWrites pendingNeural_;
    bool halcyonDirty_ = false;
    std::uint64_t halcyonChangedMs_ = 0;
    bool noSave_ = false;          // Reset ran: this session's renderer settings aren't saved over the profile
    bool colourDirty_ = false;
    std::uint64_t colourChangedMs_ = 0;
    // The Render resolution slider's value while it moves (0: none waiting); Flush applies it once it rests.
    void ResolutionMoved(float percent);
    float resPending_ = 0.0f;
    std::uint64_t resChangedMs_ = 0;
    vr::colour::Settings colour_;
    After after_ = After::Nothing;
    // [Menu]
    bool pause_ = true;
    float distance_ = 1.3f;
    float width_ = 1.45f;
    std::wstring assets_;
    std::string languageSetting_ = "auto";  // [Menu] language: "auto" or a code (core/I18n Languages)
    std::string language_;                  // the code selected (empty: none yet)
    bool languageChanged_ = false;
    std::uint64_t nextMenuReadMs_ = 0;
    // The arm measurement: arms out to the sides, a trigger pull.
    enum class Measure { Idle, WaitRelease, WaitPull } measure_ = Measure::Idle;
    std::uint64_t measureSinceMs_ = 0;
    std::string measureMsg_;
    std::uint64_t resetArmedMs_ = 0;
    std::string diagMsg_;
    std::string profMsg_;
    std::string modeNote_;
    std::string perfMsg_;
    std::string contentMsg_;
    std::string characterTexturesMsg_;
    std::string dlssRestartMsg_;
    std::string neuralStatus_;
    bool dlssConfirmRestart_ = false;
    std::string reportMsg_;
    std::string bugMsg_;        // Report a bug (research/100): set by Save; the request's outcome follows it
    bool bugAsked_ = false;
    bool canSend_ = false;       // the report relay is set (research/101)
    bool sendAccepted_ = false;  // [Report] sendAccepted
    bool sendArmed_ = false;     // the consent line shows
    bool localReports_ = false;  // development mode: Send keeps it on this PC for the agents
    std::uint64_t nextRelayReadMs_ = 0;
    // The headset tour (research/113): Problem armed the report page for this stop; the next Send or Save carries its tag.
    bool tourReport_ = false;
    std::int64_t tourReportSeq_ = -1;
    std::string tourReportId_;
    std::string tourMsg_;
    std::int64_t tourSeenSeq_ = -1;  // the stop tourMsg_ is about
    void ReadTour(menu::Values& v);
    bool wasAligning_ = false;
    // A write of the settings file failed (a read-only ASI folder or file): the menu's status line says so.
    bool saveFailed_ = false;
    void Wrote(bool ok, std::string_view what);
    // The Voice page (research/54 "The menu's Voice page").
    void ReadVoice(menu::Values& v, bool enabled, std::string const& model, float earCue);
    void WriteVoiceDevice(std::string const& name);
    std::uint64_t nextDeviceListMs_ = 0;
    std::string micPicked_;            // the microphone just picked, shown until the restart has read it
    std::uint64_t micPickedMs_ = 0;
    std::uint64_t keyWaitMs_ = 0;      // waiting for the hold-to-talk key since (0: not)
};

// When MEVR Setup chooses Automatic (manifest's eyeSizeAtFirstStart), set the render target to 85% of the runtime's
// recommended eye size in the active profile and GamerSettings.ini for the next launch. [Display] eyeSizeSet in
// LE1MEVR.ini records completion. Called on Present until the runtime reports a size.
void FirstStartEyeSize();

} // namespace mevr::host::main_menu
