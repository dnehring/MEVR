// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/PowerWheel.hpp"

#include "imgui.h"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// The power wheel's look (research/55), modelled on the user's concept of 2026-11-04 (concept/power-wheel.png, local):
// glass tiles in a ring around the palm, each with its power's icon over its name; the chosen one
// orange, grown and pulled out, a double chevron beyond it and an orange beam from the palm to it; blue spokes to the
// others ending in a node on each tile's straight inner edge; a blue band and an orange dashed ring between the tiles;
// on the palm an orange ring around our N7 mark (or nothing) with thin rings and tick marks around it. The tiles' outer
// corners are cut, a second outline runs inside each border, a faint dot grid fills them. A hint panel (an orange
// framed card with a hand and three lines) explains it the first time. ImGui draw lists only; the glow is
// plugin/Glow's, applied to the canvas afterwards. Drawn the same way by the host and by tools/power-wheel-preview.
namespace mevr::host::power_wheel_draw {

inline constexpr unsigned kCanvas = 1024;      // the wheel's canvas (square)
inline constexpr float kCentreX = 512.0f;      // the wheel's centre on it: a little low, as the chosen tile grows and its
inline constexpr float kCentreY = 540.0f;      // chevron sits above it
inline constexpr unsigned kHintWidth = 920;    // the hint card's canvas
inline constexpr unsigned kHintHeight = 210;

struct Fonts {
    ImFont* label = nullptr;  // the tiles' names (the game's Biomass from the game-art cache, else Rajdhani Bold)
    bool gameFont = false;    // label is the game's Biomass (set in capitals, a little smaller)
    ImFont* title = nullptr;  // the hint's title (Titillium Web SemiBold)
    ImFont* body = nullptr;   // the hint's text (Titillium Web Regular)
};
// Looks for Rajdhani-Bold.ttf, TitilliumWeb-SemiBold.ttf and TitilliumWeb-Regular.ttf in `folders` (SIL OFL,
// third_party/fonts, deployed to ASI\fonts), then Windows' Bahnschrift and Segoe UI. `chosen` names what was loaded.
Fonts LoadFonts(ImGuiIO& io, std::vector<std::filesystem::path> const& folders, std::string& chosen);

enum class Discipline { Biotic, Tech, Combat };

struct Entry {
    std::string label;          // as shown (upper case is applied when drawn)
    ImTextureID icon = 0;       // power_icons::Picture as a texture; 0: none
    Discipline discipline = Discipline::Biotic;
    float cooldown = 0.0f;      // the part of its cooldown still to run, 0..1 (0: ready)
    bool enabled = true;        // false: the game won't cast it now (shown dim)
    // The squad's wheel's weapons (2026-12-03): a smaller tile in the weapons' own look (dark glass, steel lines, corner ticks,
    // the name under the gun), no light cone; the one the squadmate holds marked in the omni-tool's orange.
    bool weapon = false;
    bool inHand = false;
};

// What sits on the palm inside the orange ring: our N7 mark, or nothing (the user, 2026-11-04: the concept's glyph was generic).
enum class Emblem { N7, None };

struct WheelView {
    std::vector<Entry> entries;
    int selected = -1;
    float selectedFor = 1.0f;     // seconds since the selection changed (its tile grows into place)
    float open = 1.0f;            // 0..1: the wheel unfolding from the palm
    float time = 0.0f;            // seconds (pulses)
    Emblem emblem = Emblem::N7;
    bool upperCase = false;       // the concept's capitals; false: the game's title case
    vr::power_wheel::Vec2 hand;   // the palm's offset from the wheel's centre, canvas pixels, y up (the emblem sits there)
    // Where the light comes from: the omni-tool's display as the eye sees it on the wheel, canvas pixels from the wheel's
    // centre, y up (it moves with the hand); none: the wheel's gap, where the forearm comes in.
    std::optional<vr::power_wheel::Vec2> source;
    vr::power_wheel::LayoutSettings layout;
    vr::power_wheel::TileSettings tile;
    // The squad's power wheel at the right hand (core/vr/SquadPowerWheel): each entry's own centre (empty, or a count that
    // doesn't match: the layout's), every tile's half-width (0: the layout's) or each entry's own (halfWidths, when it matches the
    // count; the icon then fits the tile's width), each side's squadmate at the top corners ("" for none), and the seconds since
    // an order was refused (the chosen tile's outline flashes red for half a second).
    std::vector<float> angles;
    float halfWidthDeg = 0.0f;
    std::vector<float> halfWidths;
    // Each entry's ring (canvas pixels; two rows on a crowded side: core/vr/SquadPowerWheel's Layout), when it matches the count:
    // the icon and the name then fit a row's depth.
    std::vector<float> innerRadii;
    std::vector<float> outerRadii;
    std::array<std::string, 2> sideNames{};
    float refusedFor = 10.0f;
    // The squad's wheel with weapons: the powers' rings drawn at this share of their usual pixels (the quad as much wider), so
    // their text, the light's source and the names are drawn as much smaller: the same size in the room.
    float scale = 1.0f;
};
void DrawWheel(ImDrawList* dl, Fonts const& fonts, WheelView const& view);

// The omni-tool watch on the right wrist while the squad's wheel is up (the owner, 2026-12-03: the light "needs to look like it's
// coming from an omni wrist watch to have the same UX"; "borrow the design language from the Omni tool and just do like almost the
// wrist segment"): the squad wheel's light source as the omni-tool gauntlet's wrist segment, drawn from ME1's own gauntlet, on a
// small square canvas the host lays on Shepard's drawn right forearm (plugin/PowerWheel): gold hard-light slabs along the arm,
// the upright oval ring across the wrist with its panelled band, circuit cells and sparks inside, a hot core the light leaves
// from, and a flare at each new pick, as the left hand's omni-tool display projects the power wheel.
inline constexpr unsigned kWatchCanvas = 256;
inline constexpr float kWatchWidthM = 0.075f;  // its width in the room (the slabs' ends included)
struct WatchView {
    float open = 1.0f;          // 0..1: powering up as the wheel opens
    float time = 0.0f;          // seconds (the turning rings, the breathing core)
    float sincePick = 10.0f;    // seconds since the lit tile changed (a flare)
    bool chosen = false;        // a tile is lit: the core takes the chosen colour's tint
};
void DrawWatch(ImDrawList* dl, WatchView const& view);

struct HintView {
    std::string title = "Powers";
    std::vector<std::string> lines = {"Move your left hand toward a power to pick it,", "then let go of X to equip it.",
        "A card then shows how to cast it."};
    float open = 1.0f;
};
void DrawHint(ImDrawList* dl, Fonts const& fonts, HintView const& view);

// The how-to-cast card after an equip (research/55 "How to cast it, on a card"), on the hint card's canvas: the power's
// name, its gesture drawn and looping (core/vr/PowerWheel's Coach), the two lines of CoachLines.
struct CoachView {
    vr::power_wheel::Coach coach = vr::power_wheel::Coach::Target;
    std::string name = "Throw";
    float time = 0.0f;  // seconds since the equip (the loop, the fades)
    float open = 1.0f;  // 0..1
    // Coach::Biotics (research/88): each gesture's power, "" for none (lift, push, pull, shield, slam); the motions need the
    // left trigger held. The card draws each assigned gesture in turn and lists them all.
    std::array<std::string, vr::power_wheel::kCoachGestures> biotics{};
    bool trigger = true;
    bool tech = false;  // the Tech tile's card (research/88 section 15): "TECH", the shield row "ARMOR"
};
void DrawCoach(ImDrawList* dl, Fonts const& fonts, CoachView const& view);

// The arm's cooldown overlay (the owner's concept art, 2026-12-01; research/88 section 16): a canvas facing the eyes over the
// left arm, each gesture's power a badge drawn where its place on the arm is seen (plugin/PowerWheel projects it): a dark pill
// with the power's icon, the seconds still to run (READY when none) and an arc at its end filling as it recharges, in the
// biotics' violet or, for the Tech tile, the omni-tool's orange.
inline constexpr unsigned kArmWidth = 1536;      // the canvas
inline constexpr unsigned kArmHeight = 1024;
inline constexpr float kArmWidthM = 0.60f;       // its width in the room (the arm at 0.3-0.6 m from the eyes fits in it)
inline constexpr float kArmBadgeWM = 0.090f;     // a badge's size in the room
inline constexpr float kArmBadgeHM = 0.032f;
struct ArmBadge {
    ImVec2 at{};                // its centre on the canvas, pixels
    ImTextureID icon = 0;
    std::string timer;          // core/vr/ArmOverlay SecondsText
    float cooldown = 0.0f;      // still to run, 0..1
    bool enabled = true;
};
struct ArmView {
    std::vector<ArmBadge> badges;
    bool tech = false;
    float alpha = 1.0f;
    float time = 0.0f;          // seconds (the ready badges breathe)
    float pxPerM = static_cast<float>(kArmWidth) / kArmWidthM;
};
void DrawArm(ImDrawList* dl, Fonts const& fonts, ArmView const& view);

// The lock's marker (research/55 section 4), on a square canvas the host puts at the locked hostile, facing the eyes: four
// corner brackets closing in as it locks, a diamond at its chest, the equipped power's icon in a cut-corner box below
// and right, and a ring whose orange part grows as the power's cooldown runs out. Ready: orange (the game's chosen
// colour); cooling down or blocked: the blue of the other tiles. A hostile behind cover from the hand (the push curves round to
// it; research/86 section 10.11): the brackets broken into two short pieces each, a hollow ring at its chest and an arc over
// the box, so a hidden target never looks like one in sight. Where a place power would land (no hostile): a dashed ring with a
// cross. A cast flashes an expanding ring.
inline constexpr unsigned kLockCanvas = 256;
inline constexpr float kLockBox = 0.50f;  // the brackets' box, closed, as a part of the canvas (the quad's angular size is that box's)
struct LockDrawView {
    bool ready = true;
    bool onActor = true;
    bool hidden = false;      // the hostile is behind cover from the hand
    float lockedFor = 1.0f;   // seconds since it locked
    float cooldown = 0.0f;    // still to run, 0..1
    float sinceCast = -1.0f;  // seconds since the last cast (negative: none to show)
    float time = 0.0f;
    ImTextureID icon = 0;
};
void DrawLock(ImDrawList* dl, LockDrawView const& view);
// Reuses the lock canvas at the gesture's zone and the hint canvas by the left hand.
void DrawSelfTarget(ImDrawList* dl, vr::power_wheel::SelfView const& view);
void DrawConfirmation(ImDrawList* dl, Fonts const& fonts, vr::power_wheel::SelfView const& view);

}  // namespace mevr::host::power_wheel_draw
