// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The main menu's settings, apart from RmlUi and the game (research/28): every value a row shows or edits (the
// schema the data model binds), how a slider's value reads, and the small conversions between what a row shows
// and what a setting stores (the render resolution ladder, the gun sights, the desktop mirror, the colour
// sliders). Plus the menu's queue of settings-file edits: a value is written key by key (never the whole file),
// a slider's only once it has rested for a moment. Unit-tested in tests/Main.cpp.
namespace mevr::vr::menu_settings {

// LE3 foundation settings whose actual native/presentation adapters are not implemented yet.
bool UnavailableInLe3Presentation(std::string_view key);

// `[Hands] handPitch` when the file has none: the game's hand model sits 90 degrees off the OpenXR grip pose (on every
// controller tried since 2026-10-08: Touch, PS VR2 Sense), so 90 is where hands look right (the owner, 2026-11-05: the
// dev settings are the defaults). The menu's hand-angle row shows and sets the trim around it (its -30..30).
inline constexpr float kHandPitchDefault = 90.0f;

enum class Type {
    Flag,    // 0 / 1, a toggle
    Number,  // a slider (with a "<key>_text" companion: the value as the row reads it)
    Choice,  // a short string, one of a row's chips
    Text,    // a string the menu only shows
};

// How a number reads next to its slider.
enum class Format {
    None,
    SignedPercent,   // "+12%"
    Percent,         // "60%"
    SignedDegrees,   // "+4°"
    Degrees,         // "35°"
    DegreesOrNever,  // "35°", 0: "Never"
    DegreesPerSec,   // "120°/s"
    Fixed1,          // "3.4"
    Fixed2,          // "0.92"
    Fixed3,          // "0.012"
    SignedFixed3,    // "-0.010"
    Times1,          // "2.0×"
    Times2,          // "1.00×"
    Meters1,         // "1.6 m"
    Meters2,         // "1.20 m"
    SignedMeters2,   // "+0.12 m"
    Signed0,         // "+40" (a nudge from the standard place, 0 reads plain)
    Centimeters1,    // "6.8 cm"
    SignedCentimeters1, // "+0.5 cm", input in meters
    SignedDecibels,  // "+3 dB" (0 reads plain)
};
std::string FormatValue(Format format, float value);

struct Field {
    char const* key;
    Type type;
    float number = 0.0f;           // the default (Flag, Number)
    char const* text = "";         // the default (Choice, Text)
    float min = 0.0f;              // Number
    float max = 1.0f;
    Format format = Format::None;
    bool local = false;            // the menu's own state (the open section...), never written to a setting
};

// Every value the menu binds, in no particular order. Keys are unique, lower case, [a-z0-9_].
std::vector<Field> const& Schema();
Field const* Find(std::string_view key);

// A number into its field's range (non-finite: the default).
float Clamp(Field const& field, float value);

// ---- Render resolution (Stereo 2's near-square target; MELE-VR.bat's ladder) ----------------------------------
struct QualityTier {
    char const* key;    // "low", "performance", "balanced", "sharp", "max"
    int width;          // the target's width; the height is EyeHeight(width)
};
std::vector<QualityTier> const& QualityTiers();
// The tier nearest to `width`.
char const* QualityFor(int width);
int QualityWidth(std::string_view key);  // 0 if unknown
// Halcyon's near-square height (vr_config.h EyeHeightForWidth: width / 0.964, rounded, even).
int EyeHeight(int width);
// "3072 × 3188".
std::string QualityText(int width);
// "2824 × 2880": a size as the rows show it.
std::string SizeText(int width, int height);

// ---- Headset-sized targets (the runtime's recommended eye size; research/32) ----------------------------------
// The Render resolution slider (the owner, 2026-12-06: a slider in place of the three chips, so Custom means something):
// a percentage of the headset's own eye size (xrEnumerateViewConfigurationViews' recommendedImageRect, exactly at 100%),
// 50% to 120% in steps of 5, each side rounded to even (the FSR 1 upscale scales a smaller one up to the eye). Its key is
// "headset" at 100% and "headset<percent>" otherwise ("headset85", "headset75": the Balanced and Performance modes' sizes,
// the former chips' keys).
inline constexpr int kHeadsetPercentMin = 50;
inline constexpr int kHeadsetPercentMax = 120;
inline constexpr int kHeadsetPercentStep = 5;
struct HeadsetChoice {
    std::string key;    // "headset", "headset85", ...
    float scale;        // 1, 0.85, ...
};
// Every slider step, 100% first (it wins a tie).
std::vector<HeadsetChoice> const& HeadsetChoices();
// A key's scale (1 for "headset", 0.85 for "headset85", any whole percent in the slider's range); 0 for any other key.
float HeadsetScale(std::string_view key);
// The key of a slider value (snapped to its step and range).
std::string HeadsetKey(float percent);
// The slider's value for a target: its key's percent when it is one, else the step nearest the target's side against the
// same side of the recommendation (a size no step makes: an older chip, a ladder tier, a hand-written file; ME1 compares
// widths, the sequels heights); 100 before the headset's size is known.
float HeadsetPercent(std::string_view key, int side, int recommendedSide);
struct Size {
    int width = 0;
    int height = 0;
    bool operator==(Size const&) const = default;
};
// The nearest even number (at least 2).
int RoundEven(float value);
// What a headset key means for this recommendation; {0, 0} for an unknown key or no recommendation yet.
Size HeadsetSize(std::string_view key, int recommendedWidth, int recommendedHeight);
// The key the current target (Halcyon's sfr2ResX/Y) is: a slider step's when the target is exactly its size (the steps
// win a tie with the ladder), a ladder tier when the width is the tier's, otherwise "" (a size the file holds that no step
// makes: the Performance row reads Custom).
std::string ResolutionChoice(int resX, int resY, int recommendedWidth, int recommendedHeight);
// The row's description: "100% is your headset's own eye size, 2824 × 2880", or a note that the size is known once VR
// starts.
std::string HeadsetSizesText(int recommendedWidth, int recommendedHeight);
// For Automatic, MEVR Setup leaves a low render size as a stand-in before the first VR start, when
// it can't learn the headset's own eye size (`wanted`, its manifest's eyeSizeAtFirstStart). Once the runtime recommends
// a size, the target becomes 0.85 of it (the "x 0.85" chip; FSR, on by default, scales it up to the eye; since 2026-11-05,
// before that the size exactly), once (`alreadySet`: done before). {0, 0}: nothing to do (not wanted, done, no
// recommendation yet, or the target is that size already).
Size FirstStartSize(bool wanted, bool alreadySet, Size current, int recommendedWidth, int recommendedHeight);

// ---- Eye upscale ([Upscale] method = off | fsr, plugin/Upscale, research/32) -----------------------------------
// The chip a method shows: "fsr" for anything core/vr/Upscale reads as FSR 1 ("fsr", "fsr1", "easu", "on", "1"),
// else "off".
std::string UpscaleChoice(std::string_view method);

// ---- Gun sights ([Sights] pistol, shotgun, assaultRifle, sniperRifle: none | dot | holo | scope <zoom>) ----------
// The chip a value shows: "dot", "holo", "none" or "scope" (unknown text: the default kind given).
std::string SightKind(std::string_view value, std::string_view fallback);
// What a chip writes: "scope" keeps the zoom it had, "auto" included (`zoom` if none: 0 = "scope auto", the held weapon's
// own, for the sniper rifle; 1.5 for the assault rifle).
std::string SightValue(std::string_view kind, std::string_view previous, float zoom = 4.0f);

// ---- Desktop mirror (Halcyon's mirrorPresentEvery: present the flat mirror every Nth frame) ---------------------
std::string MirrorChoice(int presentEvery);   // 1: "every", 2: "smooth", else "normal"
int MirrorPresentEvery(std::string_view choice);

// ---- Comfort ([Comfort], core/vr/Comfort, research/31) -----------------------------------------------------------
// The snap angle's chip: "30", "45" or "60", whichever is nearest to the file's snapDeg.
std::string SnapChoice(float degrees);
// The turn style's chip: "snap" for snap, "smooth" for smooth and for the file-only "game".
std::string TurnChoice(std::string_view value);

// ---- Colour (core/vr/Colour Settings <-> the menu's sliders) --------------------------------------------------
// Brightness, contrast and saturation read as a signed percentage of the identity (1.08 -> +8); mid-tones and
// the black level as they are.
float ColourPercent(float value);
float ColourFromPercent(float percent);

// ---- The top bar's chips --------------------------------------------------------------------------------------
// "PlayStation VR2 · SteamVR" from xrGetInstanceProperties' runtime name and xrGetSystemProperties' system name
// (SteamVR's "SteamVR/OpenXR : <tracking system>" names the headset by its driver); "" when VR hasn't started.
std::string HeadsetLabel(std::string_view runtimeName, std::string_view systemName);
// The calibration's controller label without the system it adds in brackets ("Sense Controller (...)").
std::string ControllersLabel(std::string_view calibrationLabel);

// ---- The controller guide (the Controller guide page) ---------------------------------------------------------
// What each button and the grenade gesture do on foot, from the settings that change them (CLAUDE.md's LE1 bullets,
// game/GamepadMapping, research/19 section 6's bindings). Every field is what the file holds (or the menu's chip).
struct GuideInput {
    bool seated = false;                 // [Calibration.<key>] position (L3 only; physical crouch disabled)
    std::string leftTrigger = "lb";      // [Controls] leftTrigger: lb | lt | none
    bool squad = true;                   // [Squad] enabled: the left trigger's pull is the squad's weapon wheel (ME1)
    bool holsters = true;                // [Holsters] enabled
    bool gripHolds = true;               // [Holsters] gripHolds
    std::string powerWheel = "r3";       // [Holsters] powerWheel (with gripHolds): r3 | y | x | b | none
    bool grenades = true;                // [Throwables] enabled
    bool melee = true;                   // [Throwables] melee
    std::string grenadeHands = "both";   // [Throwables] hands: both | right | left
    bool grenadeButton = false;          // [Throwables] grenadeButton (game X only when handWheel is off)
    bool meleeButton = false;            // [Throwables] meleeButton (B; off by default since 2026-11-05: the gesture only)
    bool meleeFist = true;               // [Throwables] meleeFist (the right fist punches with the weapon away)
    bool vent = true;                    // [Vent] enabled
    std::string turn = "smooth";         // the Turn style chip: smooth | snap
    std::string walk = "head";           // the Walk toward chip: head | hand | body
    bool physicalCrouch = true;          // [Hands] physicalCrouch
    bool handWheel = true;               // [PowerWheel] on: X opens the power wheel at the left hand (research/55)
    bool castLock = true;                // [PowerWheel] lock: raise the left hand at an enemy, push to cast
    bool selfGestures = true;            // [PowerWheel] selfGestures: powers on yourself by a gesture of the open left hand
    bool biotics = true;                 // [PowerWheel] biotics: the wheel's Biotics tile, biotics by gesture (research/88)
    bool bioticTrigger = true;           // [PowerWheel] bioticTrigger: the motions with the left trigger held
    bool tech = true;                    // [PowerWheel] tech: the wheel's Tech tile, the same motions for tech (research/88 s. 15)
    bool le2 = false;
    bool doubleTapA = false;             // the sequels' double A at a low wall or ledge ([Traversal] enabled and commit; research/81 9.5)
};
// The page's texts, as (key, text): "guide_<id>" (the short label on the controller drawing) and "guide_<id>_how" (the
// line in the list under it) for the ids lt, lgrip, lstick, x, y, menu, rt, rgrip, rstick, a, b; "guide_grenade",
// "guide_melee" (the gestures); "guide_pick", "guide_cast", "guide_self" (the powers: pick one, cast it, the self-cast gestures);
// "guide_biotics" (the Biotics tile's gestures, research/88).
std::vector<std::pair<std::string, std::string>> GuideTexts(GuideInput const& input);
// ---- About ----------------------------------------------------------------------------------------------------
// The build line a report needs, from the generated headers' MEVR_VERSION and MEVR_GIT_COMMIT:
// "MEVR 0.1.0 · commit 1a0622c1f2", and " · development build" for a hot-reload (not a players') build.
std::string AboutBuild(std::string_view version, std::string_view commit, bool development);

// ---- Voice (the Voice page: [Voice] in <GAME>MEVR.ini, the host's plugin/Voice; research/54 "The menu's Voice page") ----------
// The microphone rows: at most this many capture devices get a row (the rest are named by [Voice] device by hand).
inline constexpr int kMicSlots = 8;
// The recognizer size's chip: "tiny", "small" or "medium" (anything else: plugin/Voice reads it as tiny).
std::string VoiceModelChoice(std::string_view value);
// Which device [Voice] device picks, as the DLL does (the first whose name holds it, case-insensitive; ASCII case only):
// -1 for an empty setting (the default communications device), -2 when no listed name holds it, else its place.
int MicIndex(std::vector<std::string> const& names, std::string_view setting);
// The level bar's fill, 0..100: the RMS (0..1) in decibels from -60 to 0 dBFS (speech at arm's length reads 40-70).
float VoiceMeterPercent(float rms);
// The bar shown: up at once, down at `fallPerS` percent a second (a meter's ballistics; `dtS` since the last call).
float VoiceMeterStep(float shown, float target, float dtS, float fallPerS = 90.0f);
// Loud enough to count as "heard you" (-40 dBFS, about a quiet word at the headset's microphone).
inline constexpr float kVoiceHeardPercent = 33.0f;
// The status line under the level bar.
struct VoiceStatusInput {
    bool enabled = true;
    bool restarting = false;
    int status = 0;            // vr::voice::Status: 0 off, 1 loading, 2 ready, 3 failed
    std::string device;        // the capture device it opened
    std::string model;         // the DLL's name for the models ("tiny streaming")
    std::string error;         // why it's off or failed
    bool listening = false;
};
std::string VoiceStatusText(VoiceStatusInput const& in);
// The hold-to-talk key's value from a key the player pressed (`vk`): 0 for keys that can't be one (the mouse buttons, Escape,
// the menu's own key `menuKey`, the test loop's End and Home), else vk.
int VoiceKeyFromPress(int vk, int menuKey);

// ---- Sound (the Sound page: [Audio] in <GAME>MEVR.ini; the host's plugin/OpenAlSoft, the mod's game/SoundPlace) ----------
// The 3D sound row's chip, as plugin/OpenAlSoft reads [Audio] spatial: "game" for game, off, 0 or creative; "soft" for soft,
// pan or speakers; anything else (hrtf by default) "hrtf".
std::string AudioSpatialChoice(std::string_view value);
// The menu's range for [Audio] gainDb (the host takes -12..12), and what the file's value shows as.
inline constexpr float kAudioGainMinDb = 0.0f;
inline constexpr float kAudioGainMaxDb = 9.0f;
inline constexpr float kAudioGainDefaultDb = 3.0f;
// The row's note: whether what the file asks for is what plays now (both are read once when the game starts). `running` is
// the chip of what plays ("game" also when OpenAL Soft was asked for but could not be used), `runningGainDb` the level it plays
// at (ignored when the game's own OpenAL plays: it has none of ours); `softInstalled`: ASI\audio\soft_oal.dll was there at
// the start (without it the first two chips can't apply).
std::string AudioNote(std::string_view chosen, float chosenGainDb, std::string_view running, float runningGainDb, bool softInstalled);

// ---- Settings-file edits -------------------------------------------------------------------------------------
// Edits on their way to an ini file: one per (section, key), the latest value wins, each written when it's due
// (a slider's 300 ms after it last moved; a toggle at once). Until then a re-read of the file shows the pending
// value instead of the stale one (Overlay), so a slider being dragged never jumps back.
class PendingWrites {
public:
    struct Edit {
        std::string section;
        std::string key;
        std::string value;
        std::uint64_t dueMs = 0;
    };
    void Put(std::string section, std::string key, std::string value, std::uint64_t dueMs);
    // The edits due at `nowMs` (all with `all`), removed from the queue, oldest first.
    std::vector<Edit> TakeDue(std::uint64_t nowMs, bool all = false);
    std::optional<std::string> Overlay(std::string_view section, std::string_view key) const;
    bool Empty() const { return edits_.empty(); }
    std::size_t Size() const { return edits_.size(); }

private:
    std::vector<Edit> edits_;
};

// Parses GetPrivateProfileSection's output (key=value lines, ';' comments) into lower-cased keys and trimmed values.
std::map<std::string, std::string> ParseSection(std::string_view lines);

} // namespace mevr::vr::menu_settings
