// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include "core/vr/ArmOverlay.hpp"

#include <cstdint>
#include <vector>

// The power wheel at the hand (research/55, the user's concept of 2026-11-04, concept/power-wheel.png): tiles in a ring
// around the palm, the selected one pulled out, a gap where the forearm comes in. This is the game-independent part:
// where the tiles go, their outline, and which one a hand's offset from the centre picks. The look is
// plugin/PowerWheelDraw's. Unit-tested in tests/Main.cpp (TestPowerWheel).
//
// Conventions: the wheel's plane with x right and y up, angles in degrees counter-clockwise from +x (90 is up), lengths
// in whatever unit the caller uses (canvas pixels for the drawing, metres for the hand).
namespace mevr::vr::power_wheel {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

// The concept's six tiles sit at 184, 139, 90, 37, -7 and -69 degrees around a left palm: an arc of 253 degrees,
// evenly spaced to within its perspective, with the empty part toward the bottom left, where the forearm comes in.
struct LayoutSettings {
    float gapCentreDeg = -122.5f;  // the middle of the empty part (toward the forearm)
    float gapDeg = 107.0f;         // from the last tile's centre to the first's, across the gap
    float minStepDeg = 34.0f;      // more entries close the gap before the tiles come closer than this
    float maxStepDeg = 52.0f;      // fewer entries keep this spacing, centred opposite the gap
};
// The spacing between neighbouring tiles for `count` entries.
float StepDeg(int count, LayoutSettings const& settings = {});
// Each entry's centre angle, in (-180, 180], entry 0 at the arc's counter-clockwise end, then clockwise.
std::vector<float> Angles(int count, LayoutSettings const& settings = {});

// A tile: its outer edge an arc, its sides along radii, its inner edge straight (the concept's: the spoke meets it in its
// middle) or an arc, its corners cut.
struct TileSettings {
    float innerRadius = 222.0f;  // the inner edge's distance from the centre (at its middle)
    float outerRadius = 410.0f;
    float halfWidthDeg = 22.0f;
    float outerChamfer = 30.0f;  // the outer corners' cut, along each edge
    float innerChamfer = 12.0f;  // the inner corners'
    bool straightInner = true;
    int arcSegments = 24;        // points along each edge (the cuts' corners are added)
};
// The tile's half-width for `count` entries: the settings' own, narrowed so neighbours keep a gap of `spacingDeg`.
float HalfWidthDeg(int count, TileSettings const& tile, LayoutSettings const& layout = {}, float spacingDeg = 5.0f);

// The tile's boundary as matching points along its outer and inner edge, from its clockwise side to its
// counter-clockwise side: a strip whose quads fill it (each inner point under its outer point), and whose outline is
// the outer points, then the inner points backwards.
struct Strip {
    std::vector<Vec2> outer;
    std::vector<Vec2> inner;
};
Strip TileStrip(float angleDeg, TileSettings const& tile);
std::vector<Vec2> Outline(Strip const& strip);
// The same tile scaled about its own middle (the selected tile grows) and moved out along its angle.
Strip Transformed(Strip const& strip, float angleDeg, float middleRadius, float scale, float pushOut);

// Which entry a hand picks from its offset from the wheel's centre (in the wheel's plane): the one whose angle is
// nearest the offset's direction, once the offset leaves the dead zone. Inside the dead zone the current pick stays
// (it's the way back to the centre, not a choice). A pick changes only when another entry is nearer by `keepDeg`, so
// a hand on the border between two doesn't flicker. Directions in the gap go to the nearer end. -1: nothing picked.
struct PickSettings {
    float deadZone = 0.025f;  // the offset's length below which nothing changes (the caller's unit: metres)
    float keepDeg = 6.0f;
};
int Pick(Vec2 offset, std::vector<float> const& angles, int current, PickSettings const& settings = {});

// The signed difference a - b in degrees, in (-180, 180].
float AngleDiff(float a, float b);

// ---- In the game (game/PowerWheel in the mod, plugin/PowerWheel in the host) ----------------------------------------

// [PowerWheel] in LE1MEVR.ini.
struct Settings {
    bool on = true;            // X opens the wheel on foot (and never throws a grenade then)
    float widthM = 0.42f;      // the wheel's width in the room
    float towardM = 0.04f;     // its centre this far from the palm toward the eyes
    float deadZoneM = 0.025f;  // the hand's travel from where it opened before it picks
    float keepDeg = 6.0f;      // a pick changes only when another tile is nearer by this
    float stickPick = 0.5f;    // the left stick pushed past this picks by its direction
    float tapS = 0.30f;        // X let go sooner than this keeps the wheel open (a tap; a pinch or X again then equips)
    bool emblem = true;        // our N7 mark on the palm (0: none)
    bool upperCase = false;    // the names in capitals (the concept's); 0: title case (the game's)
    int hintOpenings = 3;      // the hint card shows beside the wheel the first this many openings each session
    int coachTimes = 3;        // the how-to-cast card after the first this many equips of each power each session (0: never)
    float haptic = 0.35f;      // 0..1: a tick on the left hand when the pick changes, a pulse when a power is equipped
    bool omniTool = true;      // Shepard's forearm wears the game's omni-tool gauntlet while it's open (the user, 2026-11-04)
};

// The player's mappable powers by their 2DA label (BIOG_2DA_Talents_X.Powers_Powers, research/55 section 3): the name
// the wheel shows, the discipline (0 biotic, 1 tech, 2 combat) and the icon (plugin/PowerIcons' Icon, the same order).
// How the power aims (its 2DA AimType): none (it acts on the caster or the squad), an actor (selected target), or a
// place (camera trace: where it lands, an actor there or not).
enum class Aim : std::uint8_t { None, Target, Place };
struct PowerInfo {
    char const* label;
    char const* name;
    std::uint8_t discipline;
    std::int32_t icon;
    Aim aim;
};
// The kind of an ME2 power its table doesn't name, from the game's own EBioPowerType (SFXPower.PowerType; lane BETA6,
// research/le2-tutorial-gates.md "Lane BETA6"): BIO_POWER_TYPE_PARTY (3) is cast on the caster and the squad (First Aid, the
// ammo powers: the push casts it with no target and no place, as the game's AI does, SFXAI_Henchman.InstantUsePower; as a place
// power a push with nothing under the ray refused it, and one with an enemy sought would have aimed the medi-gel at the enemy),
// everything else at a target or a place (the table's default for an unknown power since lane AU2).
inline constexpr std::uint8_t kLe2PowerTypeParty = 3;
constexpr Aim Le2AimOfPowerType(std::uint8_t powerType) { return powerType == kLe2PowerTypeParty ? Aim::None : Aim::Place; }
// Null: not one of the player's mappable powers (melee, healing, NPC powers...).
PowerInfo const* FindPower(char const* label);
// LE2's base power name. The game-side adapter keeps the actual evolved power's identity for dispatch.
PowerInfo const* FindLe2Power(char const* label);
// The wheel's last tile, "No power" (the user, 2026-11-09: "we don't have an option for it to return to neutral"): equipping
// it puts the engine's None into the mapped power, so nothing is aimed, locked or gestured until a power is chosen again
// (the game itself does nothing for an unmapped power, research/55 section 1). Its label is the engine's "None"; FindPower
// doesn't know it. Its icon is plugin/PowerIcons' NoPower.
inline constexpr std::int32_t kNoPowerIcon = 20;
// The squad power wheel's weapons (core/vr/SquadPowerWheel, 2026-12-03): plugin/PowerIcons' Pistol, Shotgun, AssaultRifle,
// SniperRifle and Smg, in the game's weapon type order (0 pistol .. 4 the sequels' SMG), right after NoPower.
inline constexpr std::int32_t kWeaponIconBase = 21;
inline constexpr int kWeaponIcons = 5;
constexpr std::int32_t WeaponIcon(int type) {
    return kWeaponIconBase + (type >= 0 && type < kWeaponIcons ? type : 2);
}
// The game's own icon (the owner, 2026-12-01: "using the games own icons would be best"): an icon at or past kGameIconBase is a
// frame of the game's own power icons with ours behind it, GameIcon(frame, ours) (LE1: GUI_SF_InGameGui.PC_MainWheel's sprite
// IconFiller, frame BioPower.GetPowerIcon - 1; LE2: GUI_SF_ME2_PowerWheel.ME2_PowerWheel's icon sprite, frame SFXPower.Icon - 1;
// LE3: GUI_SF_PowerIcons.PowerIcons', frame SFXPowerCustomActionBase.Icon - 1),
// which the host draws from the player's own game-art cache (game/GameArt), ours (plugin/PowerIcons' Icon `ours`) while the cache
// is missing or where the game's frame draws nothing (ME2's frames 67-73 are empty in its own movie).
inline constexpr std::int32_t kGameIconBase = 1000;
inline constexpr std::int32_t kGameIconStride = 100;  // ours (below 100) in the low digits
constexpr std::int32_t GameIcon(std::int32_t frame, std::int32_t ours) {
    return kGameIconBase + frame * kGameIconStride + (ours >= 0 && ours < kGameIconStride ? ours : 0);
}
constexpr bool IsGameIcon(std::int32_t icon) { return icon >= kGameIconBase; }
constexpr std::int32_t GameIconFrame(std::int32_t icon) { return IsGameIcon(icon) ? (icon - kGameIconBase) / kGameIconStride : -1; }
constexpr std::int32_t GameIconOurs(std::int32_t icon) { return IsGameIcon(icon) ? (icon - kGameIconBase) % kGameIconStride : icon; }
PowerInfo const& NoPower();
bool IsNoPower(char const* label);

// The weapon a gun power works with, the game's EBioItemWeaponRangedType (0 pistol, 1 shotgun, 2 assault rifle, 3 sniper
// rifle; game/Weapon's RangedType): Marksman the pistol, Overkill the assault rifle, Carnage the shotgun, Assassination the
// sniper rifle (research/55 section 10). -1: any weapon, or not a gun power.
int RequiredWeapon(char const* label);
// "the pistol", "the shotgun", "the assault rifle", "the sniper rifle"; "a weapon" for anything else.
char const* WeaponName(int rangedType);

// What the host draws, as the mod sends it each tick while the wheel is open (HostServices v28, setPowerWheel). Twelve since
// 2026-11-09 (No power took a tile; a Sentinel has ten powers): the View grew, host and mod deploy together.
inline constexpr int kMaxEntries = 12;
// Pages contain real powers, then No power, then (only for overflow) More powers.
// View stays unchanged; navigation is handled before any native equip/dispatch.
struct Page {
    int index = 0, pages = 1, first = 0, count = 0;
    int more = -1;  // local tile index, -1 for the unchanged single-page layout
};
Page PowerPage(int powerCount, int requestedPage);
inline constexpr int kLabelBytes = 32;
inline constexpr int kCoachGestures = 9;  // vr::biotics::kGestures (game/PowerWheel checks they agree)
struct ViewEntry {
    char label[kLabelBytes] = {};  // UTF-8, as shown
    std::int32_t icon = 0;         // plugin/PowerIcons' Icon, or the game's own (GameIcon(its frame, ours))
    std::uint8_t discipline = 0;   // 0 biotic, 1 tech, 2 combat
    std::uint8_t enabled = 1;      // 0: the game won't cast it now (drawn dim)
    std::uint8_t padding[2] = {};
    float cooldown = 0.0f;         // the part of its cooldown still to run, 0..1
};
enum class SelfLook : std::uint8_t { Hidden, Faint, Near, InRange };
enum class Confirmation : std::uint8_t { None, Success, Refused };
struct SelfView {
    SelfLook look = SelfLook::Hidden;
    Confirmation confirmation = Confirmation::None;
    float progress = 0.0f;
    float confirmationFor = 0.0f;
    XrVector3f target{};
    XrVector3f hand{};
    char name[kLabelBytes] = {};
    char reason[64] = {};
};
struct View {
    std::uint32_t size = sizeof(View);  // the mod's sizeof(View): the host draws only a matching one
    std::uint32_t serial = 0;           // + 1 at each opening
    std::uint8_t open = 0;
    std::uint8_t emblem = 1;
    std::uint8_t upperCase = 0;
    std::uint8_t hint = 0;              // show the hint card beside it
    std::int32_t count = 0;
    ViewEntry entries[kMaxEntries] = {};
    std::int32_t selected = -1;
    float selectedFor = 1.0f;           // seconds since the pick changed
    float openFor = 1.0f;               // seconds since it opened (its unfolding)
    XrPosef pose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};  // the wheel's centre in tracking space, +Z toward the eyes
    float widthM = 0.42f;
    Vec2 hand;                          // the palm's offset from the centre in the wheel's plane, metres, y up
    // Where the light comes from (the user, 2026-11-06: "actually connect to the omni-tool"): the omni-tool's display as
    // Shepard's hand shows it (game/OmniTool DisplayWorld), in the left grip's frame (metres), so the host puts it on the
    // grip it has that frame (ToFrame/FromFrame). 0: no display on the arm; the host uses the left grip itself.
    XrVector3f source{};
    std::uint8_t sourceValid = 0;
    // After an equip, with the wheel closed: how to cast what was equipped, on a card where the wheel was (Coach; 0 none), the
    // power's name, and the seconds since the equip. The mod sends it each tick while the card is up.
    std::uint8_t coach = 0;
    std::uint8_t coachTrigger = 0;      // Coach::Biotics: the motions need the left trigger held ([PowerWheel] bioticTrigger)
    std::uint8_t coachTech = 0;         // Coach::Biotics: the Tech tile's card (research/88 section 15; was padding: same size)
    float coachFor = 0.0f;
    char coachName[kLabelBytes] = {};
    SelfView self;
    // Coach::Biotics (research/88): each gesture's power on this save, "" for none, in vr::biotics' order (lift, push, pull,
    // shield, slam, then the fist layer's lift, push, pull, slam). Grew 2026-11-23 (twice): host and mod deploy together.
    char coachBiotics[kCoachGestures][kLabelBytes] = {};
    // The arm's cooldown overlay (core/vr/ArmOverlay, research/88 section 16): the badges on the left arm while it's looked at,
    // sent every tick. Grew 2026-12-01: host and mod deploy together.
    arm_overlay::View arm;
};
// Any thread: the host keeps the latest; Latest says closed when it's older than `maxAgeMs` (the mod stopped sending).
void Publish(View const& view);
View Latest(std::uint64_t maxAgeMs = 250);

// The wheel's pose when it opens: its centre `towardM` from the palm toward the eye, facing the eye, upright (no roll).
XrPosef Place(XrVector3f palm, XrVector3f eye, float towardM);
// A point's offset from the wheel's centre in its plane (x right, y up as the eye sees it), in the pose's units.
Vec2 InPlane(XrPosef const& wheel, XrVector3f point);
// A point in a pose's frame, and back (the omni-tool's display rides on the left grip).
XrVector3f ToFrame(XrPosef const& frame, XrVector3f point);
XrVector3f FromFrame(XrPosef const& frame, XrVector3f local);
// Where the eye sees `source` on the wheel: the line from `eye` through it meets the wheel's plane there (an offset from the
// centre in the plane, as InPlane). Straight along the wheel's normal when that line runs within 5 degrees of the plane or
// meets it behind the eye.
Vec2 SeenInPlane(XrPosef const& wheel, XrVector3f eye, XrVector3f source);

// The left hand's controls through one opening (pure: tested offline). X held opens the wheel; the left hand's travel
// toward a tile, or the left stick's direction, picks it; letting go of X equips the pick. X tapped (let go within tapS)
// keeps it open: then a pinch of the left trigger or a squeeze of the left grip equips the pick, and X again equips it
// (or, with nothing picked, closes). Leaving the allowed state (a menu, the Mako, the hand lost) closes it unequipped.
struct MachineInput {
    double time = 0.0;        // seconds, any steady clock
    bool allowed = false;     // it may open or stay open now
    bool button = false;      // X held
    float stickX = 0.0f;      // the left stick (+ right, + forward)
    float stickY = 0.0f;
    float trigger = 0.0f;     // the left trigger, 0..1
    float grip = 0.0f;        // the left grip, 0..1
    bool handValid = false;
    Vec2 hand;                // the palm's offset from the wheel's centre in its plane (metres)
    int moreIndex = -1;       // optional navigation tile: never returned as Equipped
};
enum class Event : std::uint8_t { None, Opened, Equipped, Cancelled, PageChanged };
struct Machine {
    bool open = false;
    bool toggled = false;     // opened by a tap: stays open until a pinch, a squeeze or X again
    double openedAt = 0.0;
    int selected = -1;
    double selectedAt = 0.0;
    bool stickPicked = false; // the current pick came from the stick...
    Vec2 stickHand;           // ...with the hand here: it picks again only once it moves on from there
    bool buttonWas = false;
    bool triggerDown = false; // latched with hysteresis
    bool gripDown = false;
    bool triggerArmed = false;  // let go since it opened: the next press is a confirm
    bool gripArmed = false;
    std::uint32_t serial = 0;
    int equipped = -1;        // the entry the last Equipped event chose
};
Event Step(Machine& machine, MachineInput const& input, std::vector<float> const& angles, Settings const& settings);
char const* Name(Event event);

// ---- The lock and the push (research/55 section 4) -------------------------------------------------------------------

// [PowerWheel] lock* and push* keys: the equipped power aimed with the left hand, cast with a push of it.
struct LockSettings {
    bool on = true;             // the lock and the push (0: the right stick click's tap only, the game's own aim)
    float acquireDeg = 9.0f;    // a hostile within this of the left hand's ray is locked...
    float keepDeg = 16.0f;      // ...and kept until it leaves this
    float rangeM = 35.0f;
    float graceS = 0.35f;       // the line of sight may be blocked this long before the lock lets go
    // Round cover (research/86 section 10.10, [PowerWheel] lockCoverS): with the bolt's arc on, a locked enemy that goes behind
    // cover stays locked this long (the longer of the two counts), so the push still has it to curve round to. 0: graceS only.
    float coverS = 0.0f;
    float reachM = 0.20f;       // the hand this far ahead of the eyes (the arm raised) before anything is locked
    float pushSpeedMS = 1.6f;   // the left hand's speed along its ray that casts...
    float pushTravelM = 0.10f;  // ...over at least this travel
    float cooldownS = 0.6f;     // between pushes
    // The automatic resolver: nothing within acquireDeg of the hand, the best visible hostile within autoHandDeg of the
    // hand's ray or autoGazeDeg of the eyes' forward is locked (hand and gaze agreeing win); a hostile then pointed at
    // takes over. Kept while within those plus kAutoKeepMarginDeg.
    bool autoLock = true;
    float autoHandDeg = 30.0f;
    float autoGazeDeg = 20.0f;
    // The gun's target (the owner, 2026-11-25: "firing at a nearby enemy but the biotic aim is still at the far away one";
    // [PowerWheel] lockGunDeg, 0: off): nothing pointed at by the left hand, the hostile within gunDeg of the held gun's barrel
    // (seen from its muzzle) is the target, before the automatic resolver and the seek's search.
    float gunDeg = 5.0f;
};
inline constexpr float kAutoKeepMarginDeg = 6.0f;
inline constexpr float kGunKeepMarginDeg = 3.0f;  // a gun target is kept within gunDeg + this...
inline constexpr double kGunHoldS = 1.0;          // ...or this long after the gun last was (lowered to cast, it stays)
// The near weight (2026-11-25): in the automatic resolver and the seek, each metre counts this many degrees, so a near enemy
// a little off the line beats a far one on it (0.1 and 0.05 until then: 10 m was worth half a degree; 71% of the owner's
// locks were automatic, their median 16.5 m away with waves 12 m out).
inline constexpr float kAutoNearDegPerM = 1.0f;   // added to the hand's and the gaze's angles together
inline constexpr float kSeekNearDegPerM = 0.6f;   // added to the one angle the seek uses

// A hostile as the lock sees it this tick.
struct LockCandidate {
    std::uint64_t id = 0;
    float angleDeg = 180.0f;  // from the hand's ray
    float gazeDeg = 180.0f;   // from the eyes' forward, as seen from the eyes
    float distanceM = 0.0f;
    bool visible = false;     // nothing between the hand and it
    float gunDeg = 180.0f;    // from the held gun's barrel, seen from its muzzle (180: no gun in hand)
};
struct LockState {
    std::uint64_t target = 0;  // 0: none
    double since = 0.0;        // when it locked
    double blockedSince = -1.0;  // the line of sight blocked since (negative: clear)
    bool automatic = false;    // resolved automatically (nothing was pointed at)
    bool gun = false;          // the gun's target (nothing pointed at, the gun aimed at it)
    double gunSeen = -1e9;     // when the gun last aimed at it
};
// One step, in this order (the owner, 2026-11-25): pointed at by the left hand; else the gun's target; else the automatic
// resolver. The current target is kept while it stays in its cone (pointed: keepDeg of the hand; the gun's: gunDeg +
// kGunKeepMarginDeg of the gun, or kGunHoldS since it was; automatic: autoHandDeg of the hand or autoGazeDeg of the gaze,
// plus kAutoKeepMarginDeg) and range, and its line of sight hasn't been blocked for graceS (or coverS, the longer); a gun's
// or an automatic one gives way to any other hostile pointed at (within acquireDeg), an automatic one to the gun's target, a
// gun's to another the gun now aims at. Else the best visible hostile within acquireDeg of the hand is taken (the smallest
// angle, a nearer one winning a near tie: 0.05 degree per metre); else the visible one nearest the gun's barrel within gunDeg;
// else, with autoLock, the best visible one within autoHandDeg of the hand or autoGazeDeg of the gaze (the least hand + gaze
// angle, kAutoNearDegPerM per metre). The same hostile taken again keeps its `since`. Returns the target (0: none).
std::uint64_t UpdateLock(LockState& state, std::vector<LockCandidate> const& candidates, double time, LockSettings const& settings);

// ---- Enemy first (research/86 section 10.11; the owner, 2026-11-24: "the most consistency between the games and high confidence
// for the player") ----------------------------------------------------------------------------------------------------------
// One rule for every aimed power on every game, and the marker shows its answer before the push: the locked hostile; else the one
// the push seeks (the hostile nearest the hand's ray within seekDeg, in sight or behind cover, that a way round reaches); else, for
// a power that can land on a spot, where the hand's ray meets the level; else nothing (the push is refused). A place power aimed
// near an enemy goes to the enemy: to put one on empty ground, point away from enemies (the marker says which before the push).
enum class AimPick : std::uint8_t { None, Locked, Sought, Place };
AimPick PickAim(Aim aim, bool locked, bool sought, bool place);
char const* Name(AimPick pick);

// The order the seek tries hostiles in: first those within gunDeg of the held gun's barrel (0: none), nearest the barrel first
// (the gun's target, in sight or behind cover); then those within seekDeg (of the hand's ray; with `gazeToo` the smaller of
// that and the gaze's angle) and rangeM, in sight or not, the least angle + kSeekNearDegPerM per metre first. The one the
// marker showed last (`shown`, 0: none) goes first among those while it stays within seekDeg + kSeekKeepMarginDeg and no other
// beats it by kSeekSwitchDeg, so the marker doesn't flick between two hostiles the hand points between.
inline constexpr float kSeekKeepMarginDeg = 5.0f;
inline constexpr float kSeekSwitchDeg = 4.0f;
std::vector<std::uint64_t> SeekOrder(std::vector<LockCandidate> const& candidates, std::uint64_t shown, float seekDeg, float rangeM,
    bool gazeToo, float gunDeg = 0.0f);

// The push that casts: the left hand moved along its own ray at pushSpeedMS or more over the last 0.12 s, at least
// pushTravelM of it. Once fired, it re-arms when the hand slows below 40% of that speed, and fires no sooner than
// cooldownS after the last.
struct Push {
    double times[16] = {};
    XrVector3f hands[16] = {};
    int count = 0;
    bool armed = true;
    double lastFire = -1e9;
    bool held = false;     // fast enough, but not allowed to cast yet (the arm still in): kept armed, the push goes on
    int heldMissed = 0;    // pushes that slowed down while held (ended without the arm out): one more each
    // How far the push is on its way to firing, 0..1 (the lesser of its speed and its travel over their thresholds; 0 while it
    // isn't armed, the hand still, or it moves back): the biotics' wind-up (core/vr/BioticGestures, research/88 section 13).
    float progress = 0.0f;
};
// `canFire` false (the arm not yet raised): a push fast enough is HELD, not spent, so a push that starts with the hand at the
// chest casts the moment the arm is out (the owner's QA, 2026-11-07: "I would start with my arm tucked closer to my chest and
// try to push out, but this didn't register": the push fired its 10 cm at the chest and was spent before the arm was raised).
bool StepPush(Push& push, double time, XrVector3f hand, XrVector3f forward, LockSettings const& settings, bool canFire = true);

// The lock's marker, as the mod sends it each tick (HostServices v29, setPowerLock); the host draws it at the target.
struct LockView {
    std::uint32_t size = sizeof(LockView);  // the mod's sizeof(LockView): the host draws only a matching one
    std::uint8_t active = 0;      // draw it
    std::uint8_t ready = 0;       // the power can be cast now (else cooling down or blocked: drawn dim)
    std::uint8_t discipline = 0;
    std::uint8_t casts = 0;       // + 1 at each cast (a flash)
    std::uint8_t onActor = 1;     // on a hostile, locked or the one the push would seek (else where a place power would land)
    std::uint8_t hidden = 0;      // that hostile is behind cover from the hand: the push curves round to it (a look of its own)
    std::uint8_t padding[2] = {};
    std::int32_t icon = 0;
    XrVector3f target{};          // the locked hostile's chest, tracking space
    float sizeDeg = 6.0f;         // its angular size
    float lockedFor = 0.0f;       // seconds since it locked (the brackets close in)
    float cooldown = 0.0f;        // the power's cooldown still to run, 0..1
};
void PublishLock(LockView const& view);
LockView LatestLock(std::uint64_t maxAgeMs = 250);

// ---- Self-cast gestures (research/55 section 10, 2026-11-05) ---------------------------------------------------------
// The powers that aim at nothing are cast by a gesture of their own, not the push: the open left hand alone (the right may
// hold the gun; the left trigger and grip stay the squad's), no buttons:
//   Chest  the palm on the chest, held (Barrier, Shield Boost, Immunity, Adrenaline Burst: a shield or a buff on yourself);
//   Gun    the palm slapped onto the top of the gun in the right hand (Marksman, Overkill, Carnage, Assassination: the gun's modes);
//   Raise  the hand raised above the head, held (Unity: a rally to the squad);
//   ChestPress  the hand held to the chest and the left trigger pressed (First Aid: the owner, 2026-12-02, "hold it to our chest
//          and then click like the trigger or grip button"; the trigger is claimed from the game while it's equipped, so the
//          game's own shortcut on it doesn't cast it anywhere else: game/PowerWheel).
enum class SelfGesture : std::uint8_t { None, Chest, Gun, Raise, ChestPress };
SelfGesture SelfGestureFor(char const* label);  // by the 2DA label; None for a power that aims
// The sequels' rule for a power the table above doesn't name (the owner, 2026-12-02: only the biotic and tech attacks are pushed;
// ammo is slapped onto the gun, First Aid held to the chest): the table first, then any "...Ammo" the gun, then a power that aims
// at nothing (ME2's PowerType 3, the party's) the chest; None for a power that aims.
SelfGesture SelfGestureByRule(char const* label, bool aimsAtNothing);
char const* Name(SelfGesture gesture);
enum class SelfRefusal : std::uint8_t { None, DrawWeapon, WrongWeapon, CoolingDown, Unavailable };
// `rightWeapon`: the gun in hand is the one the power works with (RequiredWeapon, and the game's IsRequiredWeaponEquipped).
SelfRefusal RefusalFor(SelfGesture gesture, bool gunDrawn, bool rightWeapon, bool available, float cooldown);

struct SelfCastSettings {
    float chestBelowM = 0.28f;   // the chest point: below the eyes
    float chestAheadM = 0.14f;   // ...and ahead of them, along the head's flat forward
    float chestRadiusM = 0.13f;
    float raiseAboveM = 0.08f;   // the hand this far above the eyes
    float dwellS = 0.35f;        // held this long (chest, raise; the gun's slow touch)
    float gunUpM = 0.04f;        // above the drawn bore, from the model's grip to its muzzle
    float gunRadiusM = 0.085f;
    float slapSpeedMS = 0.6f;    // a slap: entering the gun's zone this fast casts at once
};
struct SelfZone {
    XrVector3f start{};
    XrVector3f end{};
    float radiusM = 0.0f;
};
SelfZone GunZone(XrVector3f grip, XrVector3f muzzle, XrVector3f up, SelfCastSettings const& settings = {});
XrVector3f ClosestPoint(SelfZone const& zone, XrVector3f hand);
struct SelfCastInput {
    double time = 0.0;
    bool tracked = false;   // the left hand
    bool open = false;      // no grip, no trigger
    XrVector3f hand{};      // the left hand (tracking space)
    XrPosef head{};
    bool gunValid = false;  // the right hand holds a drawn gun
    bool gunDrawn = false;  // game says drawn, even if its geometry is temporarily unavailable
    SelfZone gunZone{};    // the drawn gun, in tracking metres
    bool gunProbe = false; // tracked right hand held up: a holstered attempt can be refused
    XrPosef gun{};          // only the missing-weapon probe uses the controller pose
    // The power can be cast now: the game says it's available (with the gun in hand: Overkill only on an assault rifle) and
    // it isn't cooling down. Not ready: no target, no tick, no ring (the user, 2026-11-09: Overkill's target showed on every
    // gun, cooling down or not); only a deliberate attempt is answered (a slap onto the gun, the chest's or the raise's full
    // dwell), with the refusal saying why.
    bool ready = true;
    // The left hand holds the gun (the support grip on the foregrip): the gun's target is hidden (the user, 2026-11-09: "only show
    // it when my left hand isn't holding the weapon"). The hand is closed then, so it never casts either.
    bool holding = false;
    // ChestPress: the left trigger was pressed this tick (its rising edge, claimed from the game). `open` then ignores the trigger
    // (the grip still closes the hand).
    bool pressed = false;
};
SelfZone ZoneFor(SelfGesture gesture, SelfCastInput const& input, SelfCastSettings const& settings = {});
SelfLook LookFor(SelfGesture gesture, SelfCastInput const& input, SelfZone const& zone);
struct GestureAttempt {
    float closestM = 1e9f; // distance to the axis/centre, metres
    float entrySpeedMS = 0.0f;
    bool open = false;
    bool gunDrawn = false;
};
struct SelfCastState {
    bool inZone = false;
    double since = 0.0;     // in the zone since
    bool spent = false;     // cast in this stay: leave the zone to re-arm
    bool hasLast = false;
    XrVector3f last{};
    double lastTime = 0.0;
    bool reaching = false;
    bool reported = false;
    bool closedInStay = false;  // closed in the zone during this stay: leave it to re-arm
    GestureAttempt attempt;
};
struct SelfCastStep {
    bool entered = false;   // came into the zone (a tick)
    bool cast = false;
    float progress = 0.0f;  // 0..1 of the dwell
    float entrySpeedMS = 0.0f;
    bool weaponMissing = false;
    bool missed = false;
    bool pressedAway = false;  // ChestPress: the trigger pressed with the tracked hand off the chest (answered: "hold it to your chest")
    GestureAttempt attempt;
};
SelfCastStep StepSelfCast(SelfCastState& state, SelfGesture gesture, SelfCastInput const& input, SelfCastSettings const& settings);
// The look after this tick's StepSelfCast: LookFor, hidden too while the hand that closed in the zone is still there (let go of
// the foregrip or a grenade, it can't cast until it leaves and comes back, so nothing invites it).
SelfLook LookAfterStep(SelfGesture gesture, SelfCastInput const& input, SelfZone const& zone, SelfCastState const& state);

inline constexpr float kConfirmationS = 1.0f;
inline constexpr float kConfirmationFlashS = 0.28f;
struct ConfirmationState {
    Confirmation kind = Confirmation::None;
    double since = 0.0;
    bool secondBeat = false;
};
struct ConfirmationStep {
    bool visible = false;
    bool beat = false;
    float age = 0.0f;
    float seconds = 0.0f;
    float strength = 0.0f; // multiplier of the user's haptic setting
};
void BeginConfirmation(ConfirmationState& state, Confirmation kind, double time);
ConfirmationStep StepConfirmation(ConfirmationState& state, double time);

// ---- How to cast what was just equipped (the coach card) ------------------------------------------------------------
// The user, 2026-11-06: "we may need instructions to show the gestures and how to actually use the powers". After an equip
// the wheel's place shows a card: the power's name, its gesture drawn and moving, two lines on how to cast it; gone at the
// cast or after kCoachS, for the first Settings::coachTimes equips of each power in a session.
//   Target   raise the left hand at an enemy (it locks on), push the open hand toward it
//   Place    point the left hand at an enemy or a spot (it lands where the hand's ray does), push toward it
//   Forward  push the open left hand forward (a power that aims at nothing, when its gesture is off)
//   Chest, Gun, Raise   the self-cast gestures above
//   Biotics  the Biotics tile (research/88): every gesture with its power, each drawn in turn; gone at the first cast too
//   ChestPress  the hand to the chest, then the left trigger (after Biotics: the host clamps to the last it knows)
enum class Coach : std::uint8_t { None, Target, Place, Forward, Chest, Gun, Raise, Biotics, ChestPress };
// The gesture when the power has one (and the gestures are on), else by how it aims.
Coach CoachFor(Aim aim, SelfGesture gesture);
struct CoachText {
    char const* line1;
    char const* line2;
};
CoachText CoachLines(Coach coach);
inline constexpr char kControlsCoach[] = "X: power wheel. Grenades: either hand at your left chest, grip, throw.";
// The sequels have no physical grenade (game/Throwables is ME1's): the card names the wheel alone there.
inline constexpr char kControlsCoachSequel[] = "X: power wheel.";
char const* Name(Coach coach);
inline constexpr float kCoachS = 8.0f;
inline constexpr float kBioticsCoachS = 8.0f;  // the Biotics card (20 s until the owner's 2026-12-20 "stays way too long")
inline constexpr float CoachSeconds(Coach coach) {
    return coach == Coach::Biotics ? kBioticsCoachS : kCoachS;
}

}  // namespace mevr::vr::power_wheel
