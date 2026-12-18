// SPDX-License-Identifier: MIT
#include "game/SystemSettings.hpp"

#include "core/Exe.hpp"
#include "core/Log.hpp"
#include "engine/Addresses.hpp"
#include "engine/Engine.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/SettingsFile.hpp"
#include "game/ConsoleRequest.hpp"
#include "game/HeadTracking.hpp"
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "game/WorldDrawn.hpp"
#endif

#include <Windows.h>

#include <cstring>
#include <format>
#include <iterator>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace mevr::game::system_settings {
namespace {

namespace fs = std::filesystem;

constexpr float kPollSeconds = 1.0f;

struct Setting {
    std::string key;
    std::string value;
};

float gSincePoll = 0.0f;
bool gApplied = false;
fs::file_time_type gStamp{};
bool gHaveStamp = false;
bool gToldOff = false;
void const* gAppliedWorld = nullptr;  // the world the settings last went to: a new level gets them again
// The level's settle applies (2026-11-04, docs/release-checklist.md section 1): from a fresh launch the apply at the
// world change (the save's load) came during the load and the level rendered with the blur anyway (gotchas/motion-blur-
// in-stereo, 2026-11-02), while the same two lines by hand later turned it off. So each level gets them again once it has
// been the current world for 3 s and for 15 s, by when it renders. These are blur recovery attempts;
// the healthy native guard replaces them. Reapplying every boolean stalls the host for about 153 ms
// in title captures (research/67), even when all saved graphics values are unchanged.
constexpr float kSettleApplyAt[] = {3.0f, 15.0f};
void const* gSeenWorld = nullptr;
float gSinceWorldChange = 0.0f;
int gSettleApplies = 0;  // of kSettleApplyAt, done in this level
// Back to gameplay after a cinematic (2026-11-06, the owner in the PS VR2 on Eden Prime: "the exact same behavior", the
// assets flickering): the blur was off by hand at 10:12:58, a cutscene (10:13:10) and a conversation (10:16:11) played,
// and it was back by 10:18 with no level change, so nothing re-applied it. Every return to gameplay (modes 0-4) from any
// other mode applies the settings again, unless the host's native blur guard is healthy (research/62).
bool gLeftGameplay = false;
int gLeftMode = -1;  // the last mode outside gameplay, for the log
// The shadows alone again after such a return while the blur guard is healthy (2026-11-18, the owner: on ME2 "shadows in
// general seem to be running ... I get the different image in both left and right eye", and on ME1 "the cinematics
// re-enable it"; "for all three games, we need to just have shadows permanently disabled"). The guard (lane AU6, the same
// morning on ME2) keeps the blur off natively, so the menu-return reapply was skipped whole, and with it the shadows a
// cinematic had turned back on. Only the shadow keys go again (4 commands, not every boolean's ~153 ms: research/67).
bool gShadowsPending = false;
// The shadows' return (2026-11-25, the owner: CPU hiccups at the transitions between flat screens and the world): those 4
// commands stalled the game thread 110-580 ms at every return to gameplay (17 returns in 12 minutes of the owner's session),
// shadows on or not. ME1's live switches (engine/Addresses.hpp kDynamicShadowsSetting, kLightEnvironmentShadowsSetting: what
// BioGamerProfile.ApplyGraphicsOptions writes the profile's shadow option into) are read first, and the keys go only if one
// is on. Unknown (a sequel, an address the exe gate didn't find, an unreadable page): the commands as before.
struct LiveShadows {
    bool dynamic = false;
    bool character = false;
};
std::optional<LiveShadows> ReadLiveShadows();
std::optional<LiveShadows> (*gLiveShadows)() = &ReadLiveShadows;  // the tests put theirs here
int gShadowsSkipped = 0;   // returns whose shadows were still off (logged at the first and every 10th)
bool gGuardPolicyKnown = false;
bool gMotionBlurProtected = false;
bool gGuardFallbackPending = false;
// What the last apply knew of the second eye (the host's word, HostServices v43): the character shadows' entry follows
// it, so a changed answer applies again (a [Performance] sharePass edit reaches the host's poll and ours in either order).
bool gReplayKnown = false;
bool gSecondEyeIsReplay = false;

// A host older than v43 says nothing: the rule from before the service, the file's [Performance] sharePass (empty = 5,
// RenderLevers' default), on the game whose older hosts had the replay (engine::adapter::kOlderHostReplaysSecondEye).
bool ReplayByFile(fs::path const& path) {
    if (!engine::adapter::kOlderHostReplaysSecondEye) {
        return false;
    }
    wchar_t text[32] = {};
    vr::settings_file::String(L"Performance", L"sharePass", L"", text, 32, path.wstring().c_str());
    int const sharePass = text[0] == L'\0' ? 5 : _wtoi(text);   // empty is the default (RenderLevers' rule), not 0
    return sharePass == 2 || sharePass == 3 || sharePass == 5;
}

#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
bool ReadUbool(void const* address, bool* out) {
    __try {
        *out = *static_cast<std::uint32_t const volatile*>(address) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#endif

std::optional<LiveShadows> ReadLiveShadows() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    // The three games' switches (engine/Addresses.hpp; ME2's and ME3's since 2026-11-29, research/62 "The shadows at their
    // source"). One without a table entry of its own (ME2's DynamicShadows) is trusted through LightEnvironmentShadows':
    // the same settings object, its fields 4 bytes apart.
    std::uint32_t const rvas[2] = {engine::addresses::kDynamicShadowsSetting, engine::addresses::kLightEnvironmentShadowsSetting};
    bool values[2] = {};
    for (int i = 0; i < 2; ++i) {
        exe::Result const* checked = exe::Find(rvas[i]);
        if (checked == nullptr) checked = exe::Find(engine::addresses::kLightEnvironmentShadowsSetting);
        void const* const address = checked != nullptr && exe::AtItsRva(checked->status) ? exe::Resolve(rvas[i]) : nullptr;
        if (address == nullptr || !ReadUbool(address, &values[i])) {
            return std::nullopt;
        }
    }
    return LiveShadows{values[0], values[1]};
#else
    return std::nullopt;
#endif
}

fs::path FilePath() {
    return engine::SettingsFile();  // the settings in use (the three games' settings.ini), the host's file too
}

std::string Narrow(std::wstring_view wide) {
    std::string out;
    for (wchar_t const c : wide) {
        out.push_back(c < 128 ? static_cast<char>(c) : '?');
    }
    return out;
}

std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.pop_back();
    }
    size_t const start = s.find_first_not_of(" \t");
    return start == std::string::npos ? std::string() : s.substr(start);
}

bool SameKey(std::string const& a, std::string const& b) {
    return _stricmp(a.c_str(), b.c_str()) == 0;
}

// A boolean's opposite, or empty for a number. The values are sent through the opposite first: `scale set MotionBlur
// False` with False already stored changed nothing in the renderer, while True then False turned the blur off (the
// "assets shift in different directions" flicker of 2026-10-27, measured 2026-10-28: a surface smeared along its own
// screen velocity on some frames; look-flips over a 4 s pan 40-57 before, 1-3 after; research/35).
std::string Opposite(std::string const& value) {
    if (SameKey(value, "False")) {
        return "True";
    }
    if (SameKey(value, "True")) {
        return "False";
    }
    return {};
}

// The player's own value of a key: GamerSettings.ini's [SystemSettings] (<game>\BioGame\Config, four folders up from
// <game>\Binaries\Win64\ASI\<GAME>MEVR.ini). Empty if the file or the key isn't there.
std::string GamersValue(fs::path const& settingsFile, wchar_t const* key) {
    // The three games' settings.ini lives in %LOCALAPPDATA%\MEVR: the walk starts at this game's old file then.
    fs::path const asiFile = vr::settings_file::IsSharedPath(settingsFile) ? engine::GameSettingsFile() : settingsFile;
    fs::path const gamer = asiFile.parent_path().parent_path().parent_path().parent_path() /
                           L"BioGame" / L"Config" / L"GamerSettings.ini";
    wchar_t text[32] = {};
    GetPrivateProfileStringW(L"SystemSettings", key, L"", text, 32, gamer.wstring().c_str());
    return Trim(Narrow(text));
}

// The built-in values, then the file's section over them (a key the file sets replaces the built-in one; apply = 0
// returns nothing). DynamicShadows is the game's (engine::adapter::kVrDynamicShadows): off on every game.
std::vector<Setting> Wanted(fs::path const& path, bool secondEyeIsReplay) {
    std::vector<Setting> wanted{
        {"DynamicShadows", engine::adapter::kVrDynamicShadows ? "True" : "False"},
        {"MotionBlur", "False"},
        {"FoliageDrawRadiusMultiplier", "0.5"},
    };
    // Character shadows (the light environments' modulated shadows) while the second eye is a replay of the first's draws
    // (the host's word, HostServices v43: [Performance] sharePass 2, 3 or 5 where the game has the lever): their
    // projection rebuilds each pixel's place from a matrix the engine builds from the first eye's view, so the right eye
    // drew them where the left eye sees them (the owner's headset, 2026-11-11 and 2026-11-13; the replay's correction,
    // research/37, doesn't reach them yet). Off by default until it does (the owner, 2026-11-13); `[SystemSettings]
    // LightEnvironmentShadows = True` brings them back. A game whose second eye is a render of its own keeps the game's
    // shadows (ME2, measured 2026-11-16: under the feet in both eyes alike, research/sequel-render-levers.md): there the
    // player's own value (GamerSettings.ini's) is put back, since the game wrote our earlier False into BIOEngine.ini's
    // [SystemSettings], which wins over GamerSettings' at the next launch (research/35), so leaving the key alone would
    // leave the workaround in force for good. No value of the player's: the key isn't touched.
    // Every game keeps them off whatever the second eye is (engine::adapter::kVrCharacterShadowsOff: the owner, 2026-11-17,
    // the shadows differed between the eyes on ME2; ME1 too since 2026-11-18, "shadows permanently disabled"), so the
    // player's-own branch below is for a game that ever sets it false again.
    if (secondEyeIsReplay || engine::adapter::kVrCharacterShadowsOff) {
        wanted.push_back({"LightEnvironmentShadows", "False"});
    } else if (std::string const own = GamersValue(path, L"LightEnvironmentShadows"); SameKey(own, "True") || SameKey(own, "False")) {
        wanted.push_back({"LightEnvironmentShadows", SameKey(own, "True") ? "True" : "False"});
    }
    std::vector<wchar_t> buffer(32768);
    DWORD const n = vr::settings_file::Section(L"SystemSettings", buffer.data(), static_cast<DWORD>(buffer.size()),
                                              path.wstring().c_str());
    for (wchar_t const* line = buffer.data(); n > 0 && *line != L'\0'; line += wcslen(line) + 1) {
        std::string const text = Narrow(line);
        size_t const eq = text.find('=');
        if (eq == std::string::npos || text[0] == ';' || text[0] == '#') {
            continue;
        }
        std::string const key = Trim(text.substr(0, eq));
        std::string const value = Trim(text.substr(eq + 1));
        if (key.empty()) {
            continue;
        }
        if (SameKey(key, "apply")) {
            if (value == "0" || SameKey(value, "false") || SameKey(value, "off")) {
                return {};
            }
            continue;
        }
        bool replaced = false;
        for (Setting& s : wanted) {
            if (SameKey(s.key, key)) {
                s.value = value;
                replaced = true;
            }
        }
        if (!replaced) {
            wanted.push_back({key, value});
        }
    }
    return wanted;
}

void ObserveMode(std::optional<unsigned char> mode) {
    // Out of gameplay: a conversation, a cinematic, a screen, a movie, a map (ME1's and ME2's modes past 4; ME3's gameplay runs
    // to 6: its Atlas and injured Shepard), through each game's table.
    if (mode && !engine::adapter::IsHudGameplayMode(*mode)) {
        gLeftGameplay = true;  // read every tick: a short cinematic between two polls still counts
        gLeftMode = *mode;
    }
}

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
// The sequels: whether the world is drawn just now (game/WorldDrawn, set by Tick each poll; the tests set it). No scale set
// while it isn't: ME3's cab ride loads in game mode 0 behind its loading picture, and a scale set as that load began hung it for
// good (2026-11-20, gotchas/me2-scale-set-during-load).
bool gWorldDrawn = true;
bool gToldWaiting = false;
#endif

// The poll is separated from engine reads so regression tests exercise the real command path.
void Poll(float elapsed, std::optional<unsigned char> mode, bool motionBlurProtected,
          fs::path const& path, void const* world, std::optional<bool> hostSecondEyeIsReplay = std::nullopt) {
    bool const secondEyeIsReplay = hostSecondEyeIsReplay ? *hostSecondEyeIsReplay : ReplayByFile(path);
    bool const replayChanged = !engine::adapter::kVrCharacterShadowsOff && gApplied && gReplayKnown &&
        secondEyeIsReplay != gSecondEyeIsReplay;  // a game whose character shadows are always off: nothing changes
    if (!gGuardPolicyKnown || gMotionBlurProtected != motionBlurProtected) {
        gGuardFallbackPending = gGuardFallbackPending || (gMotionBlurProtected && !motionBlurProtected);
        gGuardPolicyKnown = true;
        gMotionBlurProtected = motionBlurProtected;
        log::Info("system settings: menu-return reapply {}", motionBlurProtected
            ? "disabled: native motion-blur guard healthy"
            : "enabled: native motion-blur protection unavailable");
    }
    std::error_code ec;
    fs::file_time_type const stamp = fs::last_write_time(path, ec);
    bool const changed = !ec && (!gHaveStamp || stamp != gStamp);
    // A new level (the save loaded after the title's menu world, a map change) renders with the blur again: apply again.
    bool const newLevel = gApplied && world != nullptr && world != gAppliedWorld;
    if (world != gSeenWorld) {
        gSeenWorld = world;
        gSinceWorldChange = 0.0f;
        gSettleApplies = 0;
    } else {
#if defined(MEVR_GAME_LE2)
        if (gWorldDrawn && mode && engine::adapter::IsHudGameplayMode(*mode)) {
            gSinceWorldChange += elapsed;
        }
#elif defined(MEVR_GAME_LE3)
        if (gWorldDrawn) {
            gSinceWorldChange += elapsed;
        }
#else
        gSinceWorldChange += elapsed;
#endif
    }
    bool settleDue = gApplied && world != nullptr && gSettleApplies < static_cast<int>(std::size(kSettleApplyAt)) &&
                     gSinceWorldChange >= kSettleApplyAt[gSettleApplies];
    if (settleDue && motionBlurProtected) {
        // Consume passed deadlines so a later guard loss uses the immediate fallback/retry below,
        // rather than replaying old settling passes on successive polls. Real edits and loads still apply.
        do { ++gSettleApplies; }
        while (gSettleApplies < static_cast<int>(std::size(kSettleApplyAt)) &&
               gSinceWorldChange >= kSettleApplyAt[gSettleApplies]);
        settleDue = false;
        log::Info("system settings: skipped settling reapply at {:.0f} s: native motion-blur guard healthy", gSinceWorldChange);
    }
    bool const returned = gApplied && gLeftGameplay && mode && engine::adapter::IsHudGameplayMode(*mode);
    bool const backToGameplay = returned && !motionBlurProtected;
    if (returned) {
        gLeftGameplay = false;
        if (motionBlurProtected) {
            gShadowsPending = true;
            log::Info("system settings: skipped menu-return reapply after mode {}: native motion-blur guard healthy (the shadows "
                      "alone again)", gLeftMode);
        }
    }
    bool shadowsNow = gShadowsPending && gApplied;
#if defined(MEVR_GAME_LE2)
    // ME2: no scale set within a level's first 3 s of gameplay (the fault below); the shadows wait for it.
    if (gSinceWorldChange < kSettleApplyAt[0] || !mode || !engine::adapter::IsHudGameplayMode(*mode)) {
        shadowsNow = false;
    }
#endif
    if (gApplied && !changed && !newLevel && !settleDue && !backToGameplay && !gGuardFallbackPending && !replayChanged &&
        !shadowsNow) {
        return;
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    // Whatever is due (a new level, a return to gameplay, the shadows, an edit, the first apply) waits for the world to be drawn,
    // tried again every poll, never dropped.
    if (!gWorldDrawn) {
        if (backToGameplay) gLeftGameplay = true;  // the return to gameplay waits too
        if (!gToldWaiting) {
            gToldWaiting = true;
            log::Info("system settings: a scale set waits: the world isn't drawn just now (a loading screen; game/WorldDrawn)");
        }
        return;
    }
    if (gToldWaiting) {
        gToldWaiting = false;
        log::Info("system settings: the world is drawn again: the waiting scale set goes now");
    }
#endif
#if defined(MEVR_GAME_LE2)
    // ME2: a scale set while a level loads (any key, even the value it already had, directly or through its opposite)
    // with the game's depth of field on faulted the render thread in the level's first gameplay frame under Halcyon's
    // renderer, 9 of 9 runs; the same settings 3 s into gameplay didn't (research/le2-renderer-integration.md "Defaults
    // from ME1"). A new level's settings wait until it has been in gameplay for the first settle time; the retry is
    // every poll, since newLevel stays true until they go.
    if (newLevel && (gSinceWorldChange < kSettleApplyAt[0] || !mode || !engine::adapter::IsHudGameplayMode(*mode))) {
        return;
    }
#endif
    std::vector<Setting> const wanted = Wanted(path, secondEyeIsReplay);
    static std::vector<Setting> applied;  // what the game last got: a rewrite of the file with the same values is nothing
    auto const same = [&] {
        if (wanted.size() != applied.size()) {
            return false;
        }
        for (size_t i = 0; i < wanted.size(); ++i) {
            if (!SameKey(wanted[i].key, applied[i].key) || wanted[i].value != applied[i].value) {
                return false;
            }
        }
        return true;
    };
    if (gApplied && same() && !newLevel && !settleDue && !backToGameplay && !gGuardFallbackPending) {
        if (shadowsNow) {
            // The game's live switches already as wanted: nothing to send (the 4 commands cost 110-580 ms, above).
            if (std::optional<LiveShadows> const live = gLiveShadows != nullptr ? gLiveShadows() : std::nullopt) {
                bool asWanted = true;
                for (Setting const& s : wanted) {
                    bool const wantOn = SameKey(s.value, "True");
                    if (SameKey(s.key, "DynamicShadows")) {
                        asWanted = asWanted && live->dynamic == wantOn;
                    } else if (SameKey(s.key, "LightEnvironmentShadows")) {
                        asWanted = asWanted && live->character == wantOn;
                    }
                }
                if (asWanted) {
                    gShadowsPending = false;
                    if (++gShadowsSkipped == 1 || gShadowsSkipped % 10 == 0) {
                        log::Info("system settings: back to gameplay after mode {}: the shadows are still as wanted (the game's "
                                  "own switches: dynamic {}, character {}), nothing sent ({} such returns)", gLeftMode,
                                  live->dynamic ? "on" : "off", live->character ? "on" : "off", gShadowsSkipped);
                    }
                    gStamp = stamp;
                    gHaveStamp = !ec;
                    gReplayKnown = true;
                    gSecondEyeIsReplay = secondEyeIsReplay;
                    return;
                }
                log::Info("system settings: back to gameplay after mode {}: the game turned shadows back on (dynamic {}, "
                          "character {})", gLeftMode, live->dynamic ? "on" : "off", live->character ? "on" : "off");
            }
            // Only the shadow keys, as the full apply would send them (through the opposite, the wanted value last).
            std::string text;
            for (Setting const& s : wanted) {
                if (!SameKey(s.key, "DynamicShadows") && !SameKey(s.key, "LightEnvironmentShadows")) {
                    continue;
                }
                std::string const opposite = Opposite(s.value);
                std::string ignored;
                bool const oppSent = !opposite.empty() && console_request::RunCommand("scale set " + s.key + " " + opposite, &ignored);
                if ((!opposite.empty() && !oppSent) || !console_request::RunCommand("scale set " + s.key + " " + s.value, &ignored)) {
                    if (oppSent) {
                        log::Warn("system settings: {} opposite applied but wanted '{}' failed; retrying next poll", s.key, s.value);
                    }
                    gShadowsPending = true;
                    return;  // no local player yet: next second
                }
                text += (text.empty() ? "" : ", ") + s.key + " " + s.value;
            }
            gShadowsPending = false;
            if (!text.empty()) {
                log::Info("system settings: scale set {} (back to gameplay after mode {}: the shadows alone again, through their "
                          "opposite first)", text, gLeftMode);
            }
        }
        gStamp = stamp;
        gHaveStamp = !ec;
        gReplayKnown = true;
        gSecondEyeIsReplay = secondEyeIsReplay;
        return;
    }
    if (wanted.empty()) {
        if (!gToldOff) {
            gToldOff = true;
            log::Info("system settings: [SystemSettings] apply = 0: the engine's own values stay");
        }
        applied.clear();
        gApplied = true;
        gAppliedWorld = world;
        gStamp = stamp;
        gHaveStamp = !ec;
        gReplayKnown = true;
        gSecondEyeIsReplay = secondEyeIsReplay;
        gGuardFallbackPending = false;  // explicit apply=0 remains authoritative
        gShadowsPending = false;
        return;
    }
    std::string appliedText;
    for (Setting const& s : wanted) {
        std::string const opposite = Opposite(s.value);
        bool oppSent = false;
        if (!opposite.empty()) {
            std::string ignored;
            oppSent = console_request::RunCommand("scale set " + s.key + " " + opposite, &ignored);
            if (!oppSent) {
                if (backToGameplay) gGuardFallbackPending = true;
                return;  // no local player yet: next second
            }
        }
        std::string output;
        if (!console_request::RunCommand("scale set " + s.key + " " + s.value, &output)) {
            if (oppSent) {
                log::Warn("system settings: {} opposite applied but wanted '{}' failed; retrying next poll", s.key, s.value);
            }
            gGuardFallbackPending = true;
            return;  // no local player yet: next second
        }
        appliedText += (appliedText.empty() ? "" : ", ") + s.key + " " + s.value + (output.empty() ? "" : " (" + Trim(output) + ")");
    }
    log::Info("system settings: scale set {} (booleans through their opposite first){}", appliedText,
              gGuardFallbackPending ? " (native motion-blur protection lost: fallback applied)"
              : newLevel            ? " (a new level: applied again)"
              : changed && gApplied ? " (the file's values changed)"
              : replayChanged       ? (secondEyeIsReplay ? " (the second eye became a replay of the first: character shadows off)"
                                                         : " (the second eye is no longer a replay: character shadows back to the player's own setting)")
              : settleDue           ? std::format(" (the level has rendered {:.0f} s: applied again)", gSinceWorldChange)
              : backToGameplay      ? std::format(" (back to gameplay after mode {}: applied again)", gLeftMode)
                                    : " (BIOEngine.ini's [SystemSettings] wins over GamerSettings' and the game rewrites it)");
    if (settleDue && !newLevel) {
        ++gSettleApplies;
    }
    applied = wanted;
    gApplied = true;
    gAppliedWorld = world;
    gReplayKnown = true;
    gSecondEyeIsReplay = secondEyeIsReplay;
    gToldOff = false;
    gStamp = stamp;
    gHaveStamp = !ec;
    gGuardFallbackPending = false;
    gShadowsPending = false;  // the full apply sent them
}

} // namespace

void Tick(float deltaSeconds, bool motionBlurProtected, std::optional<bool> secondEyeIsReplay) {
    auto const mode = head_tracking::GameMode();
    ObserveMode(mode);
    gSincePoll += deltaSeconds;
    if (gSincePoll < kPollSeconds) return;
    float const elapsed = gSincePoll;
    gSincePoll = 0.0f;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    gWorldDrawn = world_drawn::Now();
#endif
    Poll(elapsed, mode, motionBlurProtected, FilePath(), engine::World(), secondEyeIsReplay);
}

} // namespace mevr::game::system_settings
