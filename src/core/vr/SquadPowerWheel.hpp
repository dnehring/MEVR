// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/PowerWheel.hpp"

#include <openxr/openxr.h>

#include <cstdint>
#include <vector>

// The squad's power wheel at the right hand (the owner, 2026-12-01: "emulate how we do our own power selection wheel and then map
// that to the right analog stick ... now we'll have a left side and a right side, where on the left side, we move our hand
// physically to our squad power that we want to have them engage, and then that brings up the auto-targeting system. And then
// when we click A to target, it then closes the squad menu on the right hand"). It replaces the game's own power wheel on the
// right stick click: the click opens it at the right palm, fixed in the room, facing the eyes, the game paused as the game's
// wheel paused it; the first squadmate's powers down its left side, the second's down its right (one squadmate: round the whole
// wheel); the right hand's travel toward a tile, or the right stick's direction, picks it; Shepard's targeting (game/PowerWheel's
// lock, seek and place, the owner's answer of the same day: "the same as shepards targetting") marks where it would go; A orders
// that power and closes the wheel (one order per opening, the owner's choice); the click again, or leaving the state that allows
// it, closes it with nothing ordered. The look is the power wheel's (the omni-tool's projection), drawn by the host.
//
// Game-independent rules here (unit-tested, tests/SquadPowerWheelTests.cpp); game/SquadPowerWheel runs it in each game, and the
// host draws its View (plugin/PowerWheel, on the canvas squad placement's wheel uses: the two are never up together).
namespace mevr::vr::squad_power_wheel {

namespace pw = power_wheel;

inline constexpr int kSides = 2;
inline constexpr int kMaxPerSide = 8;
inline constexpr int kMaxEntries = kSides * kMaxPerSide;

// ---- Where the tiles go ------------------------------------------------------------------------------------------------
// Conventions as power_wheel's: the wheel's plane with x right and y up, angles in degrees counter-clockwise from +x.
// The gaps close as the fuller side fills (a crowded side's tiles keep more of their width): the roomy ones up to roomyPerSide
// tiles, the crowded ones from crowdedPerSide, in between in proportion.
struct LayoutSettings {
    float topGapDeg = 24.0f;          // between the two sides at the top
    float bottomGapDeg = 64.0f;       // between them at the bottom, where the forearm comes in (and the omni-tool's light)
    float crowdedTopGapDeg = 12.0f;
    float crowdedBottomGapDeg = 16.0f;
    int roomyPerSide = 4;
    int crowdedPerSide = 7;
    float maxStepDeg = 44.0f;         // fewer tiles keep this spacing, centred on their side
    float spacingDeg = 4.0f;          // the gap between neighbouring tiles
    float oneSideGapDeg = 70.0f;      // one squadmate: their powers round the whole wheel, this gap at the bottom
};
struct Layout {
    std::vector<float> angles;      // each entry's centre: the left side's, top to bottom, then the right side's, top to bottom
    std::vector<int> side;          // each entry's side: 0 left (the first squadmate), 1 right (the second)
    std::vector<float> halfWidths;  // each entry's half-width: its side's own (a side with fewer tiles keeps them wider)
    float halfWidthDeg = 22.0f;     // the narrowest
    float topGapDeg = 0.0f;         // the gaps this layout left (two sides only)
    float bottomGapDeg = 0.0f;
};
// `left`, `right`: the entries on each side (clamped to 0..kMaxPerSide). One side empty: the other's go round the wheel, as the
// power wheel lays its tiles out, the gap at the bottom.
Layout MakeLayout(int left, int right, pw::TileSettings const& tile = {}, LayoutSettings const& settings = {});
// The wheel's width in the room: the power wheel's 0.42 m up to four tiles a side, then 0.045 m wider for each more on the fuller
// side (0.60 m at kMaxPerSide), so a crowded side's tiles keep some of their width.
float WidthFor(int left, int right);

// ---- One opening --------------------------------------------------------------------------------------------------------
struct Settings {
    float deadZoneM = 0.025f;  // the right hand's travel from the wheel's centre before it picks (power_wheel's)
    float keepDeg = 6.0f;      // a pick changes only when another tile is nearer by this
    float stickPick = 0.5f;    // the right stick pushed past this picks by its direction
};
struct Input {
    double time = 0.0;
    bool allowed = false;    // it may open or stay open (on foot in VR, a squadmate with powers, nothing else has the hands)
    bool openAsked = false;  // the right stick click asked it open this step
    bool closeAsked = false; // the click asked it closed (pressed again while it's open)
    bool a = false;          // A held
    bool handValid = false;
    pw::Vec2 hand;           // the right palm's offset from the wheel's centre in its plane (metres)
    float stickX = 0.0f;     // the right stick (+ right, + forward)
    float stickY = 0.0f;
};
enum class Event : std::uint8_t {
    None,
    Opened,
    Refused,    // asked open where it isn't allowed (the reason: Machine::why)
    Picked,     // the lit tile changed (a tick)
    Order,      // A with a tile lit: the caller orders that power and, if it went out, calls Close
    Unpicked,   // A with nothing lit (a buzz)
    Cancelled,  // closed with nothing ordered (Machine::why)
};
char const* Name(Event event);
struct Machine {
    bool open = false;
    double openedAt = 0.0;
    int selected = -1;
    double selectedAt = 0.0;
    bool aWas = false;
    bool aArmed = false;       // A let go since it opened: the next press is this wheel's (a press held from before isn't)
    bool stickPicked = false;  // the current pick came from the stick...
    pw::Vec2 stickHand;        // ...with the hand here: the hand picks again only once it moves on from there
    std::uint32_t serial = 0;  // + 1 at each opening
    char const* why = "";      // the last Refused's or Cancelled's reason
};
// One step: at most one event. `angles` is this step's layout (the roster may change while it's open: a pick past its end goes).
Event Step(Machine& machine, Input const& input, std::vector<float> const& angles, Settings const& settings);
// After an Order went out: closed, nothing lit.
void Close(Machine& machine);

// ---- What the host draws ---------------------------------------------------------------------------------------------------
inline constexpr int kNameBytes = 24;
struct ViewEntry {
    char label[pw::kLabelBytes] = {};  // UTF-8, as shown
    std::int32_t icon = 0;             // plugin/PowerIcons' Icon
    std::uint8_t discipline = 0;       // 0 biotic, 1 tech, 2 combat
    std::uint8_t enabled = 1;          // 0: the game won't cast it now (drawn dim)
    std::uint8_t side = 0;             // 0 left, 1 right
    std::uint8_t padding = 0;
    float cooldown = 0.0f;             // the part of its cooldown still to run, 0..1
    float angleDeg = 0.0f;             // its centre (Layout::angles)
    float halfWidthDeg = 22.0f;        // its half-width (Layout::halfWidths)
};
struct View {
    std::uint32_t size = sizeof(View);  // the mod's sizeof(View): the host draws only a matching one
    std::uint32_t serial = 0;           // + 1 at each opening
    std::uint8_t open = 0;
    std::uint8_t count = 0;
    std::int8_t selected = -1;
    std::uint8_t padding = 0;
    ViewEntry entries[kMaxEntries] = {};
    char names[kSides][kNameBytes] = {};  // each side's squadmate, "" for none
    float halfWidthDeg = 22.0f;
    float selectedFor = 1.0f;   // seconds since the pick changed
    float openFor = 1.0f;       // seconds since it opened (its unfolding)
    float refusedFor = 10.0f;   // seconds since an order was refused (the lit tile flashes red)
    XrPosef pose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};  // the wheel's centre in tracking space, +Z toward the eyes
    float widthM = 0.42f;
    pw::Vec2 hand;              // the palm's offset from the centre in the wheel's plane, metres, y up
};
// Any thread: the host keeps the latest; Latest says closed when it's older than `maxAgeMs` (the mod stopped sending).
void Publish(View const& view);
View Latest(std::uint64_t maxAgeMs = 250);

}  // namespace mevr::vr::squad_power_wheel
