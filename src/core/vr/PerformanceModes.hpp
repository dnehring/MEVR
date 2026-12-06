// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The Display page's Performance row (research/60): three modes, each a bundle of the real levers that decide LE1's frame
// time in VR, measured at Eden Prime's heaviest cells on the fake headset. Balanced is the shipped defaults (the owner's
// tuned settings); Performance goes lighter, Quality heavier. A setting changed by hand that no mode has shows "Custom".
// Game-independent: the menu (plugin/MainMenuSettings) reads the files and writes what a mode sets; unit-tested in
// tests/PerformanceModesTests.cpp. ME2 and ME3 (research/60 "The sequels' modes", docs/trilogy-plan.md T17) have the same modes over
// the levers they really have (kSequelLevers): every function takes the game's lever set, ME1's by default.
namespace mevr::vr::perf_modes {

// What a mode sets. Every one is a key in ASI\LE1MEVR.ini read live within a second (plugin/RenderLevers' [Performance],
// plugin/Upscale's [Upscale], game/SystemSettings' [SystemSettings] through `scale set`), except the render resolution:
// Halcyon's target (MELEVR.ini sfr2ResX/Y, GamerSettings.ini ResX/ResY), which a restart applies.
struct Levers {
    std::string resolution = "headset85";  // a Render resolution chip: "headset", "headset85", "headset75"
    bool fsr = true;                        // [Upscale] method = fsr (acts only while the target is below the eye)
    int minScreenRadiusPx = 4;             // [Performance] minScreenRadiusPx (research/35 attempt 45; 4 since 2026-12-06)
    float foliage = 0.5f;                   // [SystemSettings] FoliageDrawRadiusMultiplier (research/35 attempt 24)
    bool dynamicShadows = false;            // [SystemSettings] DynamicShadows
    bool ambientOcclusion = true;           // [SystemSettings] AmbientOcclusion
};

struct Mode {
    char const* key;          // "quality", "balanced", "performance"
    char const* name;         // the chip
    char const* description;  // what it trades, one line
    Levers levers;
    char const* descriptionNoCull;  // the same for a game without the cull lever (the sequels)
};

// Which of the levers a game has. A lever a game lacks is never compared, named or written: its value in a mode is ignored.
struct LeverSet {
    bool cull = true;            // [Performance] minScreenRadiusPx (plugin/RenderLevers' visible-instance group)
    bool dynamicShadows = true;  // [SystemSettings] DynamicShadows as a choice
};
// ME1: all six.
inline constexpr LeverSet kMe1Levers{true, true};
// ME2 and ME3 (research/60 "The sequels' modes"): the render size (their headset chips, core/vr/RenderTarget), [Upscale] method (the
// shared eye pipeline, plugin/EyeCopy), the grass and ambient occlusion (game/SystemSettings' `scale set`, keys both exes
// know). No small-object culling: their RenderLevers' visible-instance group stays off (umbraInstanceVerified,
// plugin/RenderLeversTable.hpp: no measured gain there). No dynamic shadows: off for good on the sequels (the owner,
// 2026-11-17; engine::adapter::kVrDynamicShadows), never a mode's to turn on.
inline constexpr LeverSet kSequelLevers{false, false};

// Quality, Balanced, Performance, in that order.
std::vector<Mode> const& Modes();
Mode const* Find(std::string_view key);
// The shipped defaults' mode.
inline constexpr char const* kDefault = "balanced";

// The levers as the files hold them now. `get(section, key)` is the file's value with any pending menu edit on top
// (nullopt: no such key); `resolution` is the Render resolution chip the current target shows (core/vr/MenuSettings
// ResolutionChoice: "" for a size no chip makes). A missing key is what its module does without one: minScreenRadiusPx
// 4, FSR on, the grass at 0.5, dynamic shadows off (game/SystemSettings' built-in values), ambient occlusion the game's
// own (on). The FSR sharpness is no mode's: a matter of taste, not of frame time.
using Getter = std::function<std::optional<std::string>(std::string_view section, std::string_view key)>;
Levers Current(Getter const& get, std::string resolution);

// The mode these levers are exactly (floats to the menu's resolution), or "custom".
std::string ModeFor(Levers const& levers, LeverSet const& set = kMe1Levers);
bool Same(Levers const& a, Levers const& b, LeverSet const& set = kMe1Levers);

// What differs from `mode`, as the Custom line reads it: "render size Headset × 0.75, grass at 75%" ("" when nothing does).
std::string Differences(Levers const& levers, Levers const& mode, LeverSet const& set = kMe1Levers);
// The mode with the fewest levers different from these (a tie: Balanced, the standard, else the earlier one).
Mode const& Nearest(Levers const& levers, LeverSet const& set = kMe1Levers);
// The Performance row's line: the mode's description, or for Custom "Your own mix: Balanced with grass at 75%".
std::string Description(Levers const& levers, LeverSet const& set = kMe1Levers);

// The settings-file edits a mode makes, (section, key, value), in a fixed order. The resolution is not among them: the
// caller sets the target as the Render resolution row does.
struct Edit {
    std::string section;
    std::string key;
    std::string value;
};
std::vector<Edit> Edits(Levers const& levers, LeverSet const& set = kMe1Levers);

// The row's note: which part waits for a restart. `pendingResolution`: the target the files hold differs from the size
// the game renders now.
std::string RestartNote(bool pendingResolution);

// The Advanced > Performance rows' values: the cull's chip ("0", "4", "8", "16", "24", "32": the nearest) and the grass
// distance as a percentage of the game's own (0.5 -> 50).
std::string CullChoice(int px);
float FoliagePercent(float multiplier);
float FoliageFromPercent(float percent);

} // namespace mevr::vr::perf_modes
