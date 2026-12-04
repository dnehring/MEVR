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
// it, closes it with nothing ordered. The look is the power wheel's (the omni-tool's projection), drawn by the host. Each
// squadmate's weapons sit in a band of their own beyond their powers (2026-12-03): the hand reaching out to one and A switches
// the squadmate to it. The light comes from an omni-tool watch the host draws on the right wrist (the owner, 2026-12-03: "needs
// to look like it's coming from an omni wrist watch to have the same UX").
//
// Game-independent rules here (unit-tested, tests/SquadPowerWheelTests.cpp); game/SquadPowerWheel runs it in each game, and the
// host draws its View (plugin/PowerWheel, on the canvas squad placement's wheel uses: the two are never up together).
namespace mevr::vr::squad_power_wheel {

namespace pw = power_wheel;

inline constexpr int kSides = 2;
inline constexpr int kMaxPerSide = 8;
// The squadmates' weapons on the same wheel (the owner, 2026-12-03: "add the weapons selection to the squad power wheel ... give
// it a bit of space so that it doesn't look too compact and for it to be visually a little different"): each side's carried
// weapons in a band of their own beyond its powers (the game's weapon types: 0 pistol, 1 shotgun, 2 assault rifle, 3 sniper
// rifle, the sequels' 4 SMG).
inline constexpr int kWeaponTypes = 5;
inline constexpr int kMaxWeaponsPerSide = kWeaponTypes;
inline constexpr int kMaxEntries = kSides * (kMaxPerSide + kMaxWeaponsPerSide);
// "Pistol", "Shotgun", "Assault Rifle", "Sniper Rifle", "SMG"; "Weapon" for anything else.
char const* WeaponLabel(int type);
// The tile's name, short enough for the band's depth: "Pistol", "Shotgun", "Assault", "Sniper", "SMG".
char const* WeaponShortLabel(int type);
inline constexpr float kCanvasPx = 1024.0f;  // the wheel's canvas width (plugin/PowerWheelDraw's kCanvas): pixels to metres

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
    // Two rows (the owner, 2026-12-01: "when it gets too narrow maybe we consider 2 rows"): a side whose tiles would be narrower
    // than this half-width in one row takes two staggered rows, in the band from twoRowInnerPx to the tile's outer radius (canvas
    // pixels), rowGapPx between them.
    float twoRowsBelowHalfDeg = 12.0f;
    float twoRowInnerPx = 150.0f;
    float rowGapPx = 12.0f;
    // The weapons' band (only when a side has weapons): the powers' rings shrink to weaponsScale of their canvas pixels and the
    // wheel widens by as much (the powers keep their size in the room), and the weapons go in a band weaponGapPx beyond the
    // powers' outer edge (past where a lit power grows to), weaponDepthPx deep: smaller tiles, centred on their side.
    float weaponsScale = 0.80f;
    float weaponGapPx = 40.0f;
    float weaponDepthPx = 84.0f;
    float weaponMaxHalfDeg = 13.0f;
    float weaponSpacingDeg = 3.0f;
};
struct Layout {
    std::vector<float> angles;      // each entry's centre: the left side's, top to bottom, then the right side's, top to bottom
    std::vector<int> side;          // each entry's side: 0 left (the first squadmate), 1 right (the second)
    std::vector<float> halfWidths;  // each entry's half-width: its side's own (a side with fewer tiles keeps them wider)
    std::vector<float> innerRadii;  // each entry's ring, canvas pixels: the tile's own in one row, a row's in two
    std::vector<float> outerRadii;
    std::vector<int> row;           // 0 one row; two rows: 1 the outer, 2 the inner (alternating along the side); 3 a weapon
    std::vector<int> weapon;        // each entry's weapon type, -1 for a power (the powers first, then the weapons: left, right)
    int powers = 0;                 // the powers' entries (the first ones): the stick picks among these
    float scale = 1.0f;             // the powers' rings' share of their usual canvas pixels (weaponsScale with weapons)
    bool twoRows = false;           // either side in two rows
    float halfWidthDeg = 22.0f;     // the narrowest
    float topGapDeg = 0.0f;         // the gaps this layout left (two sides only)
    float bottomGapDeg = 0.0f;
    float widthM = 0.42f;           // the wheel's width in the room (WidthFor the fuller row)
};
// `left`, `right`: the entries on each side (clamped to 0..kMaxPerSide). One side empty: the other's go round the wheel, as the
// power wheel lays its tiles out, the gap at the bottom.
Layout MakeLayout(int left, int right, pw::TileSettings const& tile = {}, LayoutSettings const& settings = {});
// With each side's weapons (`leftWeapons`, `rightWeapons`: their types, at most kMaxWeaponsPerSide each) in the band beyond the
// powers: their entries follow the powers' (the left side's top to bottom, then the right side's), the powers' rings scaled by
// weaponsScale and the wheel as much wider. No weapons: MakeLayout(left, right) exactly. One side's powers round the whole wheel
// (one squadmate): its weapons centred at the top.
Layout MakeLayout(int left, int right, std::vector<int> const& leftWeapons, std::vector<int> const& rightWeapons,
    pw::TileSettings const& tile = {}, LayoutSettings const& settings = {});
// The wheel's width in the room: the power wheel's 0.42 m up to four tiles a row, then 0.045 m wider for each more on the fuller
// side's row (0.60 m at kMaxPerSide), so a crowded row's tiles keep some of their width.
float WidthFor(int left, int right);
// Each entry's centre in the wheel's plane (x right, y up), metres, on a wheel `widthM` wide.
std::vector<pw::Vec2> Centres(Layout const& layout, float widthM);
// The tile the hand is over: the centre nearest the hand once it is past the dead zone (inside it the current pick stays), the
// current one kept unless another is nearer by keepM. With every centre at one radius it picks as power_wheel::Pick does.
int PickNearest(pw::Vec2 hand, std::vector<pw::Vec2> const& centres, int current, float deadZoneM, float keepM);

// ---- One opening --------------------------------------------------------------------------------------------------------
struct Settings {
    float deadZoneM = 0.025f;  // the right hand's travel from the wheel's centre before it picks (power_wheel's)
    float keepDeg = 6.0f;      // a pick changes only when another tile is nearer by this (the stick's direction)...
    float keepM = 0.012f;      // ...or by this (the hand over the tiles' centres)
    float stickPick = 0.5f;    // the right stick pushed past this picks by its direction
    // The stick's push depth reaches the weapons' band (the owner, 2026-12-03: "the weapons could also be selected via right
    // analog stick ... so we don't have to physically move our hands all the way over"): part way picks a power, pushed to the
    // rim (past stickRim) and held there stickRimHoldS it reaches out into the weapons beyond, by direction. The hold keeps a
    // thumb that slams to the rim on the powers for a moment, so a quick flick still picks a power. Once out there it stays out
    // until the stick comes back in (the owner, 2026-12-04: "if we let go of the right analog stick it will default back ... we
    // should require them to move the analog stick 'in' to reset it to allow power selection"): it steers among the weapons
    // while pushed past stickRim - stickRimRelease, holds the weapon lit on its way in (a let-go stick springs back through the
    // powers' depth), and only inside stickCentre goes back to the powers, the weapon still lit for A.
    float stickRim = 0.92f;
    float stickRimRelease = 0.10f;
    float stickRimHoldS = 0.25f;
    float stickCentre = 0.25f;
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
    int stickTiles = -1;     // part way the stick picks among the first this many entries (Layout::powers), at the rim among
                             // the rest (the weapons); -1: every one by direction, no rim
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
    double stickRimSince = -1.0;  // the stick has been at the rim since (-1: not at the rim)
    bool stickOuter = false;      // the stick reaches the weapons' band (Settings::stickRim)
    std::uint32_t serial = 0;  // + 1 at each opening
    char const* why = "";      // the last Refused's or Cancelled's reason
};
// One step: at most one event. `angles` is this step's layout (the roster may change while it's open: a pick past its end goes);
// `centres` (Centres, the same count) has the hand pick the tile it is over, needed for two rows; without it, by direction.
Event Step(Machine& machine, Input const& input, std::vector<float> const& angles, Settings const& settings,
    std::vector<pw::Vec2> const* centres = nullptr);
// After an Order went out: closed, nothing lit.
void Close(Machine& machine);

// Where the wheel stands when it opens: power_wheel::Place's (its centre towardM from the palm toward the eye, upright, facing
// the eye), leaned back so its face looks up at the eye at least minTiltDeg above level (the owner, 2026-12-04: "the angle
// ... is pretty flat, it should be ... slight tilted [as the left hand's is] so the left and right hand movement feels more
// natural"). The left hand opens its wheel low (52-62 degrees in the owner's ME2 session of 2026-12-03); the right hand opens
// this one from the gun's height, where facing the eye stood it nearly upright.
inline constexpr float kMinTiltDeg = 45.0f;
XrPosef Place(XrVector3f palm, XrVector3f eye, float towardM, float minTiltDeg = kMinTiltDeg);

// ---- What the host draws ---------------------------------------------------------------------------------------------------
inline constexpr int kNameBytes = 24;
struct ViewEntry {
    char label[pw::kLabelBytes] = {};  // UTF-8, as shown
    std::int32_t icon = 0;             // plugin/PowerIcons' Icon
    std::uint8_t discipline = 0;       // 0 biotic, 1 tech, 2 combat
    std::uint8_t enabled = 1;          // 0: the game won't cast it now (drawn dim)
    std::uint8_t side = 0;             // 0 left, 1 right
    std::uint8_t kind = 0;             // 0 a power, 1 a weapon (drawn in the weapons' own look)
    std::uint8_t weaponType = 0;       // a weapon's type (WeaponLabel)
    std::uint8_t inHand = 0;           // a weapon the squadmate holds now
    std::uint8_t padding[2] = {};
    float cooldown = 0.0f;             // the part of its cooldown still to run, 0..1
    float angleDeg = 0.0f;             // its centre (Layout::angles)
    float halfWidthDeg = 22.0f;        // its half-width (Layout::halfWidths)
    float innerRadius = 222.0f;        // its ring, canvas pixels (Layout::innerRadii, outerRadii)
    float outerRadius = 410.0f;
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
    float scale = 1.0f;         // Layout::scale: the powers' text and light at this share of their canvas pixels
};
// Any thread: the host keeps the latest; Latest says closed when it's older than `maxAgeMs` (the mod stopped sending).
void Publish(View const& view);
View Latest(std::uint64_t maxAgeMs = 250);

}  // namespace mevr::vr::squad_power_wheel
