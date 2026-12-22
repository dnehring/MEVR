// SPDX-License-Identifier: MIT
// The power wheel at the left hand (game/PowerWheel.hpp, research/55).

#include "game/PowerWheel.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/ArmOverlay.hpp"
#include "core/vr/BioticGestures.hpp"
#include "core/vr/BioticHaptics.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/FootControls.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/ProcessEvent.hpp"
#include "core/vr/VfxDash.hpp"
#include "engine/SettingsFile.hpp"
#include "game/ArmFxProbe.hpp"
#include "game/BioticCharge.hpp"
#include "game/BodyCalibration.hpp"
#include "game/ConsoleRequest.hpp"
#include "game/HeadTracking.hpp"
#include "game/Le3Powers.hpp"
#include "game/OmniTool.hpp"
#include "game/PowerArc.hpp"
#include "game/PowerVfx.hpp"
#include "game/SequelCooldowns.hpp"
#include "game/SequelPowers.hpp"
#include "game/Player.hpp"
#include "game/SquadPowerWheel.hpp"
#include "game/SquadWeapons.hpp"
#include "game/SupportGrip.hpp"
#include "game/Throwables.hpp"
#include "game/Vent.hpp"
#include "game/Voice.hpp"
#include "game/Sights.hpp"
#include "game/Weapon.hpp"
#include "game/ViewAnchor.hpp"
#include "engine/XrToUnreal.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <map>
#include <string_view>
#include <optional>
#include <sstream>
#include <vector>

namespace mevr::game::power_wheel {
namespace {

namespace pw = vr::power_wheel;
namespace json = vr::test_request;

ue3::FieldRef gBehavior{"SFXGame.BioPawn", "m_oBehavior", ue3::kEveryGame};
ue3::FieldRef gPowers{"SFXGame.BioEpicPawnBehavior", "m_powers"};
ue3::FieldRef gPowerName{"SFXGame.BioPower", "m_nmPower"};
ue3::FieldRef gCooldownRemaining{"SFXGame.BioPower", "m_fCooldownRemaining"};
ue3::FieldRef gTotalCooldown{"SFXGame.BioPower", "m_fTotalCooldownTime"};
ue3::FieldRef gEnabledCount{"SFXGame.BioPower", "m_nEnabled"};
ue3::FieldRef gSuppressed{"SFXGame.BioPower", "m_nSuppressedCount"};
ue3::FieldRef gPlayerInput{"Engine.PlayerController", "PlayerInput", ue3::kEveryGame};
ue3::FieldRef gMappedPower{"SFXGame.BioPlayerInput", "MappedPower"};
ue3::FunctionRef gIsEnabledFn{"SFXGame.BioPower.IsEnabled"};
// The power's own icon (EPowerIcons: its frame in the game's wheel is this - 1; vr::power_wheel::GameIcon).
ue3::FunctionRef gPowerIconFn{"SFXGame.BioPower.GetPowerIcon"};
ue3::FunctionRef gIsCombatEnabledFn{"SFXGame.BioPlayerInput.IsCombatEnabled", ue3::kEveryGame};
ue3::FunctionRef gIsRequiredWeaponFn{"SFXGame.BioPower.IsRequiredWeaponEquipped"};
// `mevr powerwheel cast` (tests): SFXGameModeDefault.TryUseMappedPower, what the game's RB tap does (the right stick click's
// tap until 2026-11-05).
ue3::FieldRef gGameModeManager{"SFXGame.BioPlayerController", engine::adapter::kGameModeManager};
ue3::FieldRef gGameModes{"SFXGame.SFXGameModeManager", "GameModes"};
ue3::ClassRef gGameModeDefault{"SFXGame.SFXGameModeDefault"};
ue3::FunctionRef gTryUseMappedPowerFn{"SFXGame.SFXGameModeDefault.TryUseMappedPower"};
bool gShowUnlearned = false;  // `mevr powerwheel unlearned on` (tests): untrained powers on the wheel too, dim

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
// The sequels' roster is read through game/SequelPowers.hpp (one walk and one set of handles for the wheel and the squad).
ue3::FieldRef& gPowerManager = sequel_powers::manager;
ue3::FieldRef& gManagedPowers = sequel_powers::powers;
#endif

#if defined(MEVR_GAME_LE2)
ue3::FieldRef& gLe2PowerName = sequel_powers::name;
ue3::FieldRef& gLe2BaseName = sequel_powers::baseName;
ue3::FieldRef& gLe2Visible = sequel_powers::visible;
ue3::FunctionRef& gLe2IsEnabled = sequel_powers::isEnabled;
ue3::FunctionRef gLe2BlockingAction{"SFXGame.BioPawn.IsPerformingBlockingAction", ue3::kEveryGame};
ue3::ClassRef gLe2HeavyWeapon{"SFXGame.SFXHeavyWeapon", ue3::kEveryGame};
// The game's own selection (what its reticle targets): ME2's Biotic Charge takes its target from it, not from ActivatePower's
// oTarget (research/86 9.10), so the lock's target stands in for the push's call.
ue3::FieldRef gLe2Selection{"SFXGame.BioPlayerController", "m_oPlayerSelection", ue3::kEveryGame};
ue3::FieldRef gLe2SelectionTarget{"SFXGame.BioPlayerSelection", "m_oCurrentSelectionTarget", ue3::kEveryGame};
ue3::Name gLe2Selected;  // separate from the native quick slots
ue3::Kept gLe2SelectionPawn;
ue3::Kept gLe2SelectionManager;

bool Le2AmmoWeaponHeld() {
    auto* const weapon = weapon::HeldObject();
    auto const* const heavy = gLe2HeavyWeapon.Get();
    return weapon != nullptr && heavy != nullptr && !ue3::runtime::Get().IsA(weapon, heavy);
}
#endif

#if defined(MEVR_GAME_LE3)
ue3::Name gLe2Selected;  // shared sequel selection state; never writes native quick slots
ue3::Kept gLe2SelectionPawn;
ue3::Kept gLe2SelectionManager;
#endif

// ---- Settings: [PowerWheel] in the mod's settings file, read once a second, its defaults appended when it's missing --
constexpr char kBlock[] =
    "\n"
    "[PowerWheel]\n"
    "; The power wheel at your left hand (research/55): hold X on foot and it opens around your left palm with your powers;\n"
    "; move your left hand toward one (or push the left stick toward it: you don't walk while it's open) and let go of X to\n"
    "; equip it. Tap X instead and it stays open: a pinch of the left trigger, a squeeze of the left grip or X again equips.\n"
    "; Push your left hand to cast a targeted power (lock, below).\n"
#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
    "; While on = 1, X never throws a grenade on foot (the physical throw stays).\n"
#endif
    "; widthM the wheel's width; towardM its centre from your palm toward your eyes; deadZoneM how far\n"
    "; the hand moves before it picks; keepDeg how much nearer another tile must be to take over; stickPick how far the left\n"
    "; stick must be pushed to pick; tapS how short a tap is; emblem 1: our N7 mark on the palm, 0: nothing; upperCase 1: the\n"
    "; names in capitals; hintOpenings: the explanation card shows the first this many openings of each session; haptic\n"
    "; 0..1: a tick when the pick changes, a pulse when a power is equipped (0: none).\n"
    "on = 1\n"
    "widthM = 0.42\n"
    "towardM = 0.04\n"
    "deadZoneM = 0.025\n"
    "keepDeg = 6\n"
    "stickPick = 0.5\n"
    "tapS = 0.30\n"
    "emblem = 1\n"
    "upperCase = 0\n"
    "hintOpenings = 3\n"
    "haptic = 0.35\n"
    "; coach: after you equip a power, a card where the wheel was shows how to cast it (its gesture drawn), until you cast it or\n"
    "; 8 s pass, for the first this many equips of each power each session (0: never).\n"
    "coach = 3\n"
    "; omniTool 1: your left forearm wears Shepard's omni-tool gauntlet (the game's own hologram) while the wheel is open.\n"
    "omniTool = 1\n"
    "; The lock and the push: with the wheel closed, raise your left arm (lockReachM ahead of your eyes) and point your hand: the\n"
    "; enemy nearest its ray (within lockAcquireDeg, kept until lockKeepDeg, in sight, within lockRangeM; lockGraceS of blocked\n"
    "; sight allowed) is locked and marked; push your left hand along its ray (pushSpeedMS fast, pushTravelM far) to cast the\n"
    "; equipped power at it, no sooner than pushCooldownS apart. lock 0: off (then only the game's power wheel casts).\n"
    "lock = 1\n"
    "lockAcquireDeg = 9\n"
    "lockKeepDeg = 16\n"
    "lockRangeM = 35\n"
    "lockGraceS = 0.35\n"
    "lockReachM = 0.20\n"
    "pushSpeedMS = 1.6\n"
    "pushTravelM = 0.10\n"
    "pushCooldownS = 0.6\n"
    "; autoLock 1: nothing pointed at, the enemy within autoLockHandDeg of your hand's line or autoLockGazeDeg of where you look\n"
    "; is locked by itself (the one both agree on best, a nearer one first); pointing at another takes over. lockGunDeg: nothing\n"
    "; pointed at, the enemy your gun aims at (within this of its barrel) comes before that and before the search (0: off).\n"
    "autoLock = 1\n"
    "autoLockHandDeg = 30\n"
    "autoLockGazeDeg = 20\n"
    "lockGunDeg = 5\n"
    "; Round cover (research/86 section 10.10): arc 1: a cast at an enemy behind cover curves round it, over it or in behind it,\n"
    "; the gentlest clear way the level leaves (your bolt on every game; on ME2 and ME3 the game's own projectile too); 0: the\n"
    "; straight line, as the games fly it. arcOver 0: never over the top. arcMaxBendM: the widest swing off the straight line.\n"
    "; lockCoverS: a locked enemy that ducks behind cover stays locked this long. seekDeg: with nothing locked, every aimed power\n"
    "; takes the enemy nearest your hand's line within this many degrees, seen or behind cover, if a way reaches it, before a spot\n"
    "; on the level; the marker shows it before you push (0: off).\n"
    "arc = 1\n"
    "arcOver = 1\n"
    "arcMaxBendM = 9\n"
    "lockCoverS = 3\n"
    "seekDeg = 25\n"
    "; selfGestures 1: the powers that aim at nothing are cast by a gesture of the open left hand, not the push: the palm on\n"
#if defined(MEVR_GAME_LE3)
    "; your chest (native buffs), slapped onto your drawn gun (ammo powers), or raised above your head (Unity).\n"
    "; 0: the push casts them too. The game's own availability, cooldown and resources still apply.\n"
#elif defined(MEVR_GAME_LE2)
    "; your chest (Adrenaline Rush, Barrier) or slapped onto your drawn gun (ammo powers). 0: the push casts them too.\n"
#else
    "; your chest (Barrier, Shield Boost, Immunity, Adrenaline Burst), slapped onto the gun (Marksman, Overkill, Carnage,\n"
    "; Assassination), or raised above your head (Unity). 0: the push casts them too.\n"
#endif
    "selfGestures = 1\n"
    "; biotics 1: the wheel has one Biotics tile in place of the biotic powers below (research/88): with it equipped, each is\n"
    "; cast by a gesture of the left hand, no tile to pick. Hold the left trigger (with your hand off the gun; on the gun's\n"
    "; foregrip it's the weapon wheel's) and: the lift (the hand low, palm up, raised fast), the push (as above), the pull (the\n"
    "; arm out, the hand yanked back toward you), the slam (the hand high, palm down, brought down fast). The shield: the grip\n"
    "; alone squeezed with the hand still on your chest, a moment (bioticShieldHoldS; never with the trigger, nor within\n"
    "; bioticShieldFocusClearS of it: a push or a punch from the chest). The fist layer: the same four motions with the grip closed too\n"
    "; cast a second set (bioticFist*). The lock picks the target as for the push. bioticTrigger 0: the motions without the\n"
    "; trigger. bioticLift, bioticPush, bioticPull, bioticShield, bioticSlam and bioticFistLift, bioticFistPush, bioticFistPull,\n"
    "; bioticFistSlam say which power each casts: auto (this game's own: research/88), none, or a power's label from\n"
    "; `mevr powerwheel roster`. bioticFocusGraceS: a motion still casts when the trigger (or a fist's grip) was let go\n"
    "; partway, at most this long before it's recognized, like a ball thrown (0: hold it through). bioticHaptics 1: the hand\n"
    "; feels each gesture its own way (research/88 section 13): a wind-up as the motion builds, a snap as it casts, a thump as\n"
    "; the power leaves the hand, a click as the trigger takes the focus and a heavier one as the fist closes; 0 the plain ticks.\n"
    "biotics = 1\n"
    "bioticTrigger = 1\n"
    "bioticFocusGraceS = 0.25\n"
    "bioticHaptics = 1\n"
    "bioticLift = auto\n"
    "bioticPush = auto\n"
    "bioticPull = auto\n"
    "bioticShield = auto\n"
    "bioticSlam = auto\n"
    "bioticFistLift = auto\n"
    "bioticFistPush = auto\n"
    "bioticFistPull = auto\n"
    "bioticFistSlam = auto\n"
    "; tech 1: a Tech tile beside it (research/88 section 15): equipped, the same motions cast your tech powers, by what the hand\n"
    "; does: the push zaps (Overload), the punch throws a fireball (Incinerate), the pull drains their shields (Energy Drain), the\n"
    "; yank seizes their systems (AI Hacking, Sabotage), the lift raises a drone from your palm (Combat Drone), the fist lift\n"
    "; freezes them (Cryo Blast), the slam sets something down (Sentry Turret, Decoy, Damping), the grip on your chest is the\n"
    "; armour (Tech Armor, Defense Matrix, Shield Boost). One tile at a time; the motions' thresholds and trigger are the\n"
    "; biotics' above. techLift ... techFistSlam: auto, none, or a power's label, as the biotic keys.\n"
    "tech = 1\n"
    "techLift = auto\n"
    "techPush = auto\n"
    "techPull = auto\n"
    "techShield = auto\n"
    "techSlam = auto\n"
    "techFistLift = auto\n"
    "techFistPush = auto\n"
    "techFistPull = auto\n"
    "techFistSlam = auto\n"
    "; armOverlay 1 (on by default): your left arm with Biotics or Tech equipped. armEmblems: new (a badge per gesture's power in a\n"
    "; line down the arm, on its armour: its icon, the seconds still to run, an arc filling as it recharges; research/106), old\n"
    "; (the first ones, floating over the arm while you look at it), off. armEnergy: new (strands of energy round the arm), old\n"
    "; (the first energy round the arm while you look at it), both, off. The new ones show while the tile is equipped, the old by\n"
    "; looking (armLookDeg: how near the gaze must come to the arm; it stays to 10 more). Where your armour has no shell (ME3 for\n"
    "; now), the old ones stand in.\n"
    "; armGestureMarks 1: beside each badge a faint mark of the motion that casts its power (a chevron the way the hand moves: up\n"
    "; a lift, down a slam, along the forearm a push, back toward you a pull; doubled for a fist; a ring for the shield). 0: none.\n"
    "armOverlay = 1\n"
    "armGestureMarks = 1\n"
    "armEmblems = new\n"
    "armEnergy = new\n"
    "armLookDeg = 22\n"
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    "; individualCooldowns 1: each of your powers recharges on its own, its own length as the game computes it, as in Mass\n"
    "; Effect 1 (research/107): casting one leaves the others ready. 0: the game's shared cooldown (any cast makes every power\n"
    "; wait). Your squad keeps the game's shared cooldown either way. Mass Effect 1 ignores it.\n"
    "individualCooldowns = 1\n"
#endif
#if defined(MEVR_GAME_LE2)
    "; chargeImpactOnArrival 1: Biotic Charge hits as you land (the game's own hit comes 0.2 to 0.9 s later by distance,\n"
    "; when its projectile arrives). 0: the game's timing.\n"
    "chargeImpactOnArrival = 1\n"
#endif
    ;

pw::Settings gSettings;
pw::LockSettings gLockSettings;
float gSeekDeg = 25.0f;             // [PowerWheel] seekDeg: a push with nothing locked seeks within this of the hand's ray (0: off)
int gArcOverride = -1;              // `mevr powerwheel arc on|off|auto` (tests, this session only): -1 the setting
bool gSelfGestures = true;          // [PowerWheel] selfGestures: the self-cast powers by their gestures, not the push
namespace bio = vr::biotics;
bio::Settings gBioSettings;         // [PowerWheel] biotics and the gestures' thresholds (research/88)
namespace bh = vr::biotics::haptics;
bool gBioHapticsOn = true;          // [PowerWheel] bioticHaptics: the hand feels each gesture (research/88 section 13)
std::array<std::string, bio::kGestures> gBioKeys{"auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto"};  // bioticLift ... bioticFistSlam
// Tech by gesture (research/88 section 15): [PowerWheel] tech, techLift ... techFistSlam; the motions are the biotics'.
bool gTechOn = true;
std::array<std::string, bio::kGestures> gTechKeys{"auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto"};
int gTechOverride = -1;  // `mevr powerwheel tech on|off|auto` (tests, this session only)
// The arm's cooldown overlay's settings (research/88 section 16): [PowerWheel] armOverlay, armLookDeg.
namespace arm = vr::arm_overlay;
bool gArmOn = true;  // on by default (the owner, 2026-12-02: "We need to turn them on by default"); off 12-01 to 12-02 after his look
arm::Settings gArmSettings;
// Which arm (core/vr/ArmOverlay Choose; the owner, 2026-12-02: "keep everything about the new design", and both energies to test):
// [PowerWheel] armEmblems, armEnergy; `mevr powerwheel arm emblems|energy <x>` overrides them for the session.
arm::Emblems gArmEmblems = arm::Emblems::New;
arm::Energy gArmEnergy = arm::Energy::New;
std::optional<arm::Emblems> gArmEmblemsOverride;
std::optional<arm::Energy> gArmEnergyOverride;
bool gArmGestureMarks = true;  // [PowerWheel] armGestureMarks (the owner, 2026-12-20: one gesture per power, its mark by the icon)
std::uint8_t gArmShellLayers = 0;  // what game/ArmFxProbe draws this tick (ArmMeters::shellLayers): 0 unless TickBiotics asks
arm::Choice gArmChoice;            // the last tick's
static_assert(bio::kGestures == pw::kCoachGestures, "the how-to card's rows are the gestures");
bool gBioMoveTried = false;         // biotics 0 -> 1 moved once (the owner's default of 2026-11-23)
#if defined(MEVR_GAME_LE3)
constexpr bio::Game kBioGame = bio::Game::LE3;
#elif defined(MEVR_GAME_LE2)
constexpr bio::Game kBioGame = bio::Game::LE2;
#else
constexpr bio::Game kBioGame = bio::Game::LE1;
#endif
std::uint64_t gSettingsAtMs = 0;
int gBioOverride = -1;   // `mevr powerwheel biotics on|off|auto` (tests, this session only): -1 the setting, 0 off, 1 on
std::string gSettingsText;
bool gTriedAppend = false;

std::string Describe(pw::Settings const& s) {
    if (!s.on) {
        return "off ([PowerWheel] on = 0): X throws a grenade the game's way if [Throwables] grenadeButton = 1";
    }
    return std::format("X opens it at the left palm, {:.2f} m wide, {:.2f} m toward the eyes; picks past {:.3f} m of hand travel or "
                       "the stick past {:.2f}, {:.0f} deg to change; a tap under {:.2f} s keeps it open; emblem {}, {} names, hint {} "
                       "openings, haptic {:.2f}; the omni-tool gauntlet {}",
        s.widthM, s.towardM, s.deadZoneM, s.stickPick, s.keepDeg, s.tapS, s.emblem ? "N7" : "none", s.upperCase ? "capital" : "title-case",
        s.hintOpenings, s.haptic, s.omniTool ? "on the forearm while it's open" : "off");
}

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsAtMs != 0 && now - gSettingsAtMs < 1000) {
        return;
    }
    gSettingsAtMs = now;
    std::filesystem::path const path = engine::SettingsFile();
    ini::Loaded const loaded = vr::settings_file::Load(path);
    if (loaded.exists && loaded.file.find("PowerWheel") == loaded.file.end() && !gTriedAppend) {
        gTriedAppend = true;
        // core/vr/SettingsFile Append: in the file's own encoding, one move; a per-game key to this game's section.
        if (std::string const error = vr::settings_file::Append(path, kBlock); error.empty()) {
            log::Info("power wheel: added the [PowerWheel] defaults to {}", ini::Utf8(path));
        } else {
            log::Warn("power wheel: couldn't add the [PowerWheel] defaults to {} ({}); they apply", ini::Utf8(path), error);
        }
    }
    pw::Settings s;
    auto number = [&](char const* key, float& out, float lo, float hi) {
        if (auto const v = ini::GetNumber(loaded.file, "PowerWheel", key)) {
            out = static_cast<float>(std::clamp(*v, static_cast<double>(lo), static_cast<double>(hi)));
        }
    };
    auto flag = [&](char const* key, bool& out) {
        if (auto const v = ini::GetNumber(loaded.file, "PowerWheel", key)) {
            out = *v != 0.0;
        }
    };
    flag("on", s.on);
    number("widthM", s.widthM, 0.2f, 0.8f);
    number("towardM", s.towardM, -0.1f, 0.2f);
    number("deadZoneM", s.deadZoneM, 0.005f, 0.15f);
    number("keepDeg", s.keepDeg, 0.0f, 30.0f);
    number("stickPick", s.stickPick, 0.2f, 0.95f);
    number("tapS", s.tapS, 0.0f, 1.0f);
    flag("emblem", s.emblem);
    flag("upperCase", s.upperCase);
    float hint = static_cast<float>(s.hintOpenings);
    number("hintOpenings", hint, 0.0f, 100.0f);
    s.hintOpenings = static_cast<int>(hint);
    number("haptic", s.haptic, 0.0f, 1.0f);
    float coachTimes = static_cast<float>(s.coachTimes);
    number("coach", coachTimes, 0.0f, 100.0f);
    s.coachTimes = static_cast<int>(coachTimes);
    flag("omniTool", s.omniTool);
    pw::LockSettings l;
    flag("lock", l.on);
    number("lockAcquireDeg", l.acquireDeg, 1.0f, 30.0f);
    number("lockKeepDeg", l.keepDeg, 1.0f, 45.0f);
    l.keepDeg = std::max(l.keepDeg, l.acquireDeg);
    number("lockRangeM", l.rangeM, 2.0f, 100.0f);
    number("lockGraceS", l.graceS, 0.0f, 3.0f);
    number("lockReachM", l.reachM, 0.0f, 0.7f);
    number("pushSpeedMS", l.pushSpeedMS, 0.5f, 6.0f);
    number("pushTravelM", l.pushTravelM, 0.02f, 0.5f);
    number("pushCooldownS", l.cooldownS, 0.1f, 5.0f);
    flag("autoLock", l.autoLock);
    number("autoLockHandDeg", l.autoHandDeg, 0.0f, 60.0f);
    number("autoLockGazeDeg", l.autoGazeDeg, 0.0f, 60.0f);
    number("lockGunDeg", l.gunDeg, 0.0f, 20.0f);
    vr::power_arc::Settings a = power_arc::Current();
    a.on = true;
    a.over = true;
    a.maxBendM = 9.0f;
    flag("arc", a.on);
    flag("arcOver", a.over);
    number("arcMaxBendM", a.maxBendM, 1.0f, 20.0f);
    if (gArcOverride >= 0) {
        a.on = gArcOverride == 1;
    }
    float coverS = 3.0f;
    number("lockCoverS", coverS, 0.0f, 10.0f);
    l.coverS = a.on ? coverS : 0.0f;
    float seekDeg = 25.0f;
    number("seekDeg", seekDeg, 0.0f, 45.0f);
    gSeekDeg = seekDeg;
    power_arc::Configure(a);
    bool selfGestures = true;
    flag("selfGestures", selfGestures);
    gSelfGestures = selfGestures;
    if (loaded.exists && !gBioMoveTried) {
        // The first build wrote biotics = 0 into a new [PowerWheel] block (2026-11-23, an hour before the owner's "on by default").
        gBioMoveTried = true;
        auto const moved = vr::settings_file::MoveDefault(path, "PowerWheel", "biotics", "0", "1", "bioticsOn");
        if (moved.moved && !moved.from.empty()) {
            log::Info("power wheel: [PowerWheel] biotics 0 -> 1 (moved once: biotics by gesture is on by default)");
        }
    }
    bio::Settings b;
    flag("biotics", b.on);
    flag("bioticTrigger", b.requireTrigger);
    number("bioticFocusGraceS", b.focusGraceS, 0.0f, 1.0f);
    number("bioticFocusMinS", b.focusMinS, 0.0f, 0.5f);
    bool bioHaptics = true;
    flag("bioticHaptics", bioHaptics);
    gBioHapticsOn = bioHaptics;
    number("bioticSlamHighM", b.slamHighM, -0.3f, 0.5f);
    number("bioticSlamSpeedMS", b.slamSpeedMS, 0.3f, 6.0f);
    number("bioticSlamTravelM", b.slamTravelM, 0.05f, 0.8f);
    number("bioticLiftUpright", b.liftUpright, 0.0f, 4.0f);
    number("bioticLiftLowM", b.liftLowM, 0.0f, 0.8f);
    number("bioticLiftPalmUp", b.liftPalmUp, 0.0f, 0.95f);
    number("bioticLiftSpeedMS", b.liftSpeedMS, 0.3f, 5.0f);
    number("bioticLiftTravelM", b.liftTravelM, 0.05f, 0.6f);
    number("bioticPullReachM", b.pullReachM, 0.1f, 0.8f);
    number("bioticPullSpeedMS", b.pullSpeedMS, 0.3f, 6.0f);
    number("bioticPullTravelM", b.pullTravelM, 0.05f, 0.6f);
    number("bioticSwitchS", b.switchS, 0.0f, 2.0f);
    number("bioticShieldRadiusM", b.shieldRadiusM, 0.04f, 0.3f);
    number("bioticShieldWindowS", b.shieldWindowS, 0.0f, 2.0f);
    number("bioticShieldHoldS", b.shieldHoldS, 0.0f, 1.0f);
    number("bioticShieldFocusClearS", b.shieldFocusClearS, 0.0f, 2.0f);
    number("bioticShieldStillMS", b.shieldStillMS, 0.1f, 5.0f);
    number("bioticCooldownS", b.cooldownS, 0.1f, 5.0f);
    b.shieldBelowM = pw::SelfCastSettings{}.chestBelowM;  // the self-cast chest's point
    b.shieldAheadM = pw::SelfCastSettings{}.chestAheadM;
    std::array<std::string, bio::kGestures> keys{"auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto"};
    for (int g = 0; g < bio::kGestures; ++g) {
        if (auto const v = ini::Get(loaded.file, "PowerWheel", bio::Key(bio::FromIndex(g))); v && !v->empty()) {
            keys[static_cast<std::size_t>(g)] = *v;
        }
    }
    if (gBioOverride >= 0) {
        b.on = gBioOverride == 1;   // `mevr powerwheel biotics on|off` (tests, this session only)
    }
    bool techOn = true;
    flag("tech", techOn);
    if (gTechOverride >= 0) {
        techOn = gTechOverride == 1;  // `mevr powerwheel tech on|off` (tests, this session only)
    }
    std::array<std::string, bio::kGestures> techKeys{"auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto", "auto"};
    for (int g = 0; g < bio::kGestures; ++g) {
        if (auto const v = ini::Get(loaded.file, "PowerWheel", bio::Key(bio::FromIndex(g), bio::Kind::Tech)); v && !v->empty()) {
            techKeys[static_cast<std::size_t>(g)] = *v;
        }
    }
    gTechOn = techOn;
    gTechKeys = techKeys;
    bool armOn = true;  // on by default: the owner, 2026-12-02 (Biotics and Tech)
    flag("armOverlay", armOn);
    arm::Settings armSettings;
    number("armLookDeg", armSettings.showDeg, 5.0f, 45.0f);
    armSettings.hideDeg = armSettings.showDeg + 10.0f;
    gArmOn = armOn;
    gArmSettings = armSettings;
    bool armGestureMarks = true;
    flag("armGestureMarks", armGestureMarks);
    gArmGestureMarks = armGestureMarks;
    arm::Emblems armEmblems = arm::Emblems::New;  // the new design by default (the owner, 2026-12-02)
    arm::Energy armEnergy = arm::Energy::New;
    if (auto const v = ini::Get(loaded.file, "PowerWheel", "armEmblems"); v && !v->empty() && !arm::ParseEmblems(*v, armEmblems)) {
        log::Warn("power wheel: armEmblems = {} isn't new, old or off: new", *v);
    }
    if (auto const v = ini::Get(loaded.file, "PowerWheel", "armEnergy"); v && !v->empty() && !arm::ParseEnergy(*v, armEnergy)) {
        log::Warn("power wheel: armEnergy = {} isn't new, old, both or off: new", *v);
    }
    gArmEmblems = armEmblems;
    gArmEnergy = armEnergy;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    bool individualCooldowns = true;  // research/107: the owner's decision of 2026-12-02, on by default
    flag("individualCooldowns", individualCooldowns);
    sequel_cooldowns::Configure(individualCooldowns);
#endif
#if defined(MEVR_GAME_LE2)
    bool chargeImpactOnArrival = true;  // the owner, 2026-12-02: the hit where the dash lands, not 0.2-0.9 s later
    flag("chargeImpactOnArrival", chargeImpactOnArrival);
    biotic_charge::Configure(chargeImpactOnArrival);
#endif
    gBioSettings = b;
    gBioKeys = keys;
    gLockSettings = l;
    gSettings = s;
    std::string const lockText = l.on ? std::format("; the lock within {:.0f} deg (kept to {:.0f}), {:.0f} m, the arm {:.2f} m out; a push "
                                                               "of {:.1f} m/s over {:.2f} m casts; automatic lock {}", l.acquireDeg, l.keepDeg, l.rangeM, l.reachM, l.pushSpeedMS, l.pushTravelM,
                                                    l.autoLock ? std::format("within {:.0f} deg of the hand or {:.0f} of the gaze", l.autoHandDeg, l.autoGazeDeg) : std::string("off"))
                                             + (a.on ? std::format("; round cover: the gentlest clear arc{}, swings up to {:.0f} m, a lock kept {:.1f} s behind cover, a push "
                                                                   "with nothing locked seeks within {:.0f} deg, enemy first, shown before the push", a.over ? " (over the top too)" : "", a.maxBendM, l.coverS, gSeekDeg)
                                                     : std::string("; the straight line (arc = 0)"))
                                           : std::string("; no lock or push (lock = 0)");
    std::string bioKeys;
    for (int g = 0; g < bio::kGestures; ++g) {
        bioKeys += std::format("{}{} {}", bioKeys.empty() ? "" : ", ", bio::Name(bio::FromIndex(g)), keys[static_cast<std::size_t>(g)]);
    }
    std::string techText;
    for (int g = 0; g < bio::kGestures; ++g) {
        techText += std::format("{}{} {}", techText.empty() ? "" : ", ", bio::Name(bio::FromIndex(g)), techKeys[static_cast<std::size_t>(g)]);
    }
    std::string const bioText = (b.on ? std::format("; biotics by gesture ({}; {})", bioKeys,
                                            b.requireTrigger ? "the motions with the left trigger held" : "no trigger needed")
                                      : std::string("; no Biotics tile (biotics = 0)")) +
                                (techOn ? std::format("; tech by gesture ({})", techText) : std::string("; no Tech tile (tech = 0)"));
    if (std::string const text = Describe(s) + lockText + bioText; text != gSettingsText) {
        gSettingsText = text;
        log::Info("power wheel: settings: {}", text);
    }
}

// ---- The player's powers -----------------------------------------------------------------------------------------------
struct Power {
    ue3::Object* object = nullptr;  // the BioPower
    ue3::Name name{};
    std::string label;
    pw::PowerInfo const* info = nullptr;
    float cooldown = 0.0f;  // 0..1 of its cooldown still to run
    float cooldownS = 0.0f; // ...in seconds, the game's own count (the arm's badges, core/vr/ArmOverlay)
    bool enabled = true;
    std::optional<bool> gameEnabled;
    std::optional<bool> requiredWeapon;
    std::int32_t enabledCount = 0;  // m_nEnabled
    std::int32_t suppressed = 0;    // m_nSuppressedCount
    std::optional<pw::SelfGesture> nativeGesture;
    std::int32_t gameFrame = -1;  // its frame in the game's own icons (pw::GameIcon), -1 none (ours then)
};

// The icon a power's tile shows: the game's own where it has one (the owner, 2026-12-01), ours behind it (the host draws ours while
// the game's art is missing or its frame is empty), else ours.
std::int32_t IconOf(Power const& p) {
    std::int32_t const ours = p.info != nullptr ? p.info->icon : 0;
    return p.gameFrame >= 0 ? pw::GameIcon(p.gameFrame, ours) : ours;
}

pw::SelfGesture GestureFor(Power const& power) {
    return power.nativeGesture.value_or(pw::SelfGestureFor(power.label.c_str()));
}

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
// The Biotic Charge flies Shepard at an enemy and only at one (ME2's SFXPowerScript_BioticCharge.CanStartPower wants a selection
// target): a target power, so a cast with no enemy is refused as "No target" rather than "started" at a spot where nothing
// happens (the owner's ME2 session, 2026-11-29: a punch after the mechs were down, no Charge phase followed).
bool ChargeLike(std::string_view base) {
    if (auto const underscore = base.rfind('_'); underscore != std::string_view::npos) base.remove_prefix(underscore + 1);
    return base == "BioticCharge";
}
#endif

#if defined(MEVR_GAME_LE3)
// Metadata is attached to actual native instances, never a synthetic roster. Unknown/DLC
// names keep their identity and a generic icon; the native PowerType chooses self vs aimed.
struct Le3Label {
    std::string label;
    std::string name;
    pw::PowerInfo info{};
};
std::map<std::string, Le3Label> gLe3Labels;

// The game's own icon of an ME3 power: SFXPowerCustomActionBase.Icon, the frame + 1 of the icon sprite in the movie its IconResource
// names (GUI_SF_PowerIcons.PowerIcons: 461 frames labelled by power, Pull's Icon 43 the frame labelled Pull, 42; Slam's 46 the one
// labelled Crush). A power whose IconResource is another movie (a few DLC powers) keeps ours. The frame, -1 for ours; read once per
// power name and logged, as on ME2.
std::int32_t GameFrameOf(ue3::Object* object, ue3::Name name, char const* label) {
    static std::vector<std::pair<ue3::Name, std::int32_t>> known;
    for (auto const& [n, frame] : known) {
        if (n == name) return frame;
    }
    constexpr std::int32_t kFrames = 461;  // the sprite's frames in the shipped movie
    auto& r = ue3::runtime::Get();
    auto const value = le3_powers::icon.Read<std::int32_t>(object);
    auto const resource = le3_powers::iconResource.Read<ue3::Object*>(object);
    std::string const movie = resource && *resource != nullptr && r.IsAlive(*resource) ? r.FullName(*resource) : std::string();
    bool const ours = movie.ends_with(" GUI_SF_PowerIcons.PowerIcons");
    std::int32_t const frame = ours && value && *value >= 1 && *value <= kFrames ? *value - 1 : -1;
    log::Info("power wheel: {} ({}): Icon {} in {} -> {}", ue3::runtime::NameText(name), label,
        value ? std::to_string(*value) : std::string("unread"), movie.empty() ? std::string("no movie") : movie,
        frame >= 0 ? std::format("the game's icon, frame {}", frame) : std::string("ours"));
    known.emplace_back(name, frame);
    return frame;
}

std::optional<Power> Le3Power(ue3::Object* object, bool includeUnlearned) {
    auto& r = ue3::runtime::Get();
    if (!r.IsAlive(object)) return std::nullopt;
    bool const revive = ue3::IsA(object, le3_powers::reviveClass);
    // Native Unity may use the flat game's dedicated healing control instead of its wheel.
    // Only a real learned Unity instance is admitted here; we never add a synthetic heal entry.
    if (!revive && !le3_powers::visible.ReadBool(object).value_or(false)) return std::nullopt;
    auto state = le3_powers::State(object);
    auto const type = le3_powers::type.Read<std::uint8_t>(object);
    auto const name = le3_powers::name.Read<ue3::Name>(object);
    if (!state || !type || *type >= 4 || !name || name->Key() == 0) return std::nullopt;
    auto const availability = pw::EvaluateNativePower(*state);
    if (!availability.valid || (!availability.learned && !includeUnlearned)) return std::nullopt;
    auto const label = r.ToString(*name);
    auto const* known = pw::FindLe2Power(label.c_str());  // display text/icons only, not availability or membership
    auto [entry, added] = gLe3Labels.try_emplace(label);
    auto& text = entry->second;
    if (added) {
        text.label = label;
        text.name = known != nullptr ? known->name : label;
        if (label == "GethShieldBoost") text.name = "Defense Matrix";  // ME3's name for ME2's Geth Shield Boost
        if (known == nullptr) {
            // A power the table doesn't name (ME3's own, DLC's): its label split into words ("BioticCharge" showed as one
            // word on Save 31's wheel), as the table's names read.
            text.name.clear();
            for (std::size_t i = 0; i < label.size(); ++i) {
                bool const upper = label[i] >= 'A' && label[i] <= 'Z';
                if (i > 0 && upper && label[i - 1] >= 'a' && label[i - 1] <= 'z') text.name += ' ';
                text.name += label[i];
            }
        }
    }
    bool const ammo = ue3::IsA(object, le3_powers::ammoClass);
    auto gesture = pw::NativeSelfGesture(ammo, revive, *type == 3, ue3::IsA(object, le3_powers::weaponBuffClass));
    if (pw::SelfGestureFor(label.c_str()) == pw::SelfGesture::ChestPress) gesture = pw::SelfGesture::ChestPress;  // First Aid, as on ME2
    bool const self = gesture != pw::SelfGesture::None;  // installed EPowerType: Buff = 3
    text.info = {text.label.c_str(), text.name.c_str(), known != nullptr ? known->discipline : std::uint8_t{2},
        known != nullptr ? known->icon : 0, self ? pw::Aim::None : ChargeLike(text.label) ? pw::Aim::Target : pw::Aim::Place};
    Power power;
    power.object = object;
    power.name = *name;
    power.label = label;
    power.info = &text.info;
    power.enabledCount = availability.learned ? 1 : 0;
    power.gameEnabled = state->enabled;
    // The actual self-power override owns medi-gel/health, weapon and other contextual admission.
    power.enabled = availability.enabled && (!self || le3_powers::CanUse(object, nullptr));
    power.cooldown = availability.cooldown;
    power.cooldownS = std::max(0.0f, state->remaining);
    power.nativeGesture = gesture;
    power.gameFrame = GameFrameOf(object, *name, text.name.c_str());
    return power;
}
#endif

bool CallBool(ue3::Object* object, ue3::FunctionRef& ref) {
    ue3::Function* const function = ref.Get();
    if (object == nullptr || function == nullptr) {
        return false;
    }
    ue3::Params parms(ue3::runtime::Get(), function);
    ue3::runtime::Call(object, function, parms);
    return parms.ReturnBool().value_or(false);
}

#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
// The game's own icon of an ME1 power (BioPower.GetPowerIcon: EPowerIcons, 1 the empty slot .. 34; its frame in the game's wheel
// is one less): the frame, -1 when the function is missing or the value is none of them. Asked once per power (by its name: the
// icon is the power's, not the instance's).
std::int32_t GameFrameOf(ue3::Object* object, ue3::Name name) {
    static std::vector<std::pair<ue3::Name, std::int32_t>> known;
    for (auto const& [n, frame] : known) {
        if (n == name) return frame;
    }
    std::int32_t frame = -1;
    if (ue3::Function* const function = gPowerIconFn.Get(); function != nullptr && object != nullptr) {
        ue3::Params parms(ue3::runtime::Get(), function);
        ue3::runtime::Call(object, function, parms);
        std::int32_t const value = parms.Return<std::int32_t>().value_or(0);
        if (value >= 1 && value <= 34) frame = value - 1;
    }
    known.emplace_back(name, frame);
    return frame;
}
#elif defined(MEVR_GAME_LE2)
// The game's own icon of an ME2 power: SFXPower.Icon, the frame + 1 of its wheel's icon sprite (GUI_SF_ME2_PowerWheel.ME2_PowerWheel,
// 74 frames labelled by power: Pull's Icon 43 is the frame labelled Pull, 42; the evolved instance inherits its base's), the same
// rule as ME1's GetPowerIcon. The frame, -1 when the field is missing or the value is none of them. Read once per power name and
// logged, so a run shows each power's value against its tile.
std::int32_t GameFrameOf(ue3::Object* object, ue3::Name name, char const* label) {
    static std::vector<std::pair<ue3::Name, std::int32_t>> known;
    for (auto const& [n, frame] : known) {
        if (n == name) return frame;
    }
    constexpr std::int32_t kFrames = 74;  // the sprite's frames in the shipped movie
    auto const value = sequel_powers::icon.Read<std::int32_t>(object);
    std::int32_t const frame = value && *value >= 1 && *value <= kFrames ? *value - 1 : -1;
    log::Info("power wheel: {} ({}): SFXPower.Icon {} -> {}", ue3::runtime::NameText(name), label,
        value ? std::to_string(*value) : std::string("unread"),
        frame >= 0 ? std::format("the game's icon, frame {}", frame) : std::string("ours"));
    known.emplace_back(name, frame);
    return frame;
}
#endif

#if defined(MEVR_GAME_LE2)
// A power ME2's table doesn't name (Singularity, Shockwave, Charge, Combat Drone, Unity, the bonus powers...): it keeps its
// tile, as on ME3 (the ME2 audit's PWR-02, lane AU2 2026-11-18: an Adept, Vanguard or Engineer lost class powers from the
// wheel). Its words from its base name, a generic icon, aimed at a place (the push casts it where the ray lands, or at the
// locked enemy the game's own targeting takes), unless the game's own kind says it's a party power (lane BETA6: First Aid was
// a place power, so a push with nothing under the ray was refused and one with an enemy sought aimed the medi-gel at it).
struct Le2Label {
    std::string label;
    std::string name;
    pw::PowerInfo info{};
};
std::map<std::string, Le2Label> gLe2Labels;

pw::PowerInfo const* Le2UnknownPower(std::string const& label, std::optional<std::uint8_t> powerType) {
    auto [entry, added] = gLe2Labels.try_emplace(label);
    Le2Label& text = entry->second;
    if (added) {
        text.label = label;
        // "SFXPower_Shockwave" or "Shockwave": the words of the base name ("CombatDrone" -> "Combat Drone").
        std::string_view words = text.label;
        if (auto const underscore = words.rfind('_'); underscore != std::string_view::npos) words.remove_prefix(underscore + 1);
        for (std::size_t i = 0; i < words.size(); ++i) {
            bool const upper = words[i] >= 'A' && words[i] <= 'Z';
            if (i > 0 && upper && words[i - 1] >= 'a' && words[i - 1] <= 'z') text.name += ' ';
            text.name += words[i];
        }
        pw::Aim aim = powerType ? pw::Le2AimOfPowerType(*powerType) : pw::Aim::Place;
        if (ChargeLike(words)) aim = pw::Aim::Target;
        text.info = {text.label.c_str(), text.name.c_str(), std::uint8_t{2}, 0, aim};
        log::Info("power wheel: ME2's {} isn't in the power table: on the wheel as '{}', {} (the game's PowerType {}), a generic icon",
            label, text.name, aim == pw::Aim::None ? "cast on yourself" : aim == pw::Aim::Target ? "aimed at an enemy only" : "aimed at a place",
            powerType ? std::to_string(*powerType) : std::string("unread"));
    }
    return &text.info;
}

std::optional<Power> Le2Power(ue3::Object* object, bool includeUnlearned) {
    auto& r = ue3::runtime::Get();
    if (!r.IsAlive(object) || !gLe2Visible.ReadBool(object).value_or(false)) return std::nullopt;
    auto const name = gLe2PowerName.Read<ue3::Name>(object).value_or(ue3::Name{});
    if (name.Key() == 0) return std::nullopt;
    auto const base = gLe2BaseName.Read<ue3::Name>(object).value_or(ue3::Name{});
    auto const* info = pw::FindLe2Power(r.ToString(base).c_str());
    if (info == nullptr) info = pw::FindLe2Power(r.ToString(name).c_str());
    if (info == nullptr) info = Le2UnknownPower(r.ToString(base.Key() != 0 ? base : name), sequel_powers::powerType.Read<std::uint8_t>(object));
    bool const learned = sequel_powers::Learned(object);
    if (!learned && !includeUnlearned) return std::nullopt;
    Power p;
    p.object = object;
    p.name = name;
    p.label = info->label;
    p.info = info;
    p.gameFrame = GameFrameOf(object, name, info->name);
    p.enabledCount = learned ? 1 : 0;
    p.gameEnabled = CallBool(object, gLe2IsEnabled);
    // Its gesture by the sequels' rule (the owner, 2026-12-02): an ammo power the gun's slap, a party power the chest, First Aid
    // the chest and the trigger; only what aims is pushed.
    p.nativeGesture = pw::SelfGestureByRule(info->label, info->aim == pw::Aim::None);
    if (p.nativeGesture == pw::SelfGesture::Gun) p.requiredWeapon = Le2AmmoWeaponHeld();
    p.enabled = learned && *p.gameEnabled && p.requiredWeapon.value_or(true);
    // A cooldown the game won't state shows as none (the squad's roster leaves such a power out: Le2Squad.hpp). Recharging on its
    // own (research/107), its total is the one its BioPower stored at the cast, not SFXPower's unadjusted base (section 4.2).
    float const remaining = sequel_powers::Seconds(object, sequel_powers::cooldownRemaining).value_or(0.0f);
    float const total = sequel_powers::TotalSeconds(object, sequel_cooldowns::Individual()).value_or(0.0f);
    p.cooldown = total > 0.01f ? std::clamp(remaining / total, 0.0f, 1.0f) : (remaining > 0.0f ? 1.0f : 0.0f);
    p.cooldownS = std::max(0.0f, remaining);
    return p;
}
#endif

#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
void ReadEnabled(Power& power, ue3::Object* object) {
    power.gameEnabled = gIsEnabledFn.Get() != nullptr ? std::optional<bool>(CallBool(object, gIsEnabledFn)) : std::nullopt;
    power.requiredWeapon = gIsRequiredWeaponFn.Get() != nullptr ? std::optional<bool>(CallBool(object, gIsRequiredWeaponFn)) : std::nullopt;
    power.enabled = power.enabledCount != 0 && power.gameEnabled.value_or(true) && power.requiredWeapon.value_or(true);
}
#endif

std::string EnabledChecks(Power const& power) {
    auto const flag = [](std::optional<bool> value) { return value ? (*value ? "true" : "false") : "function missing"; };
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return std::format("learned {}, IsEnabled {}{}", power.enabledCount > 0, flag(power.gameEnabled),
        power.requiredWeapon ? std::format(", compatible weapon drawn {}", *power.requiredWeapon) : "");
#else
    return std::format("m_nEnabled {}, m_nSuppressedCount {}, IsEnabled {}, IsRequiredWeaponEquipped {}",
        power.enabledCount, power.suppressed, flag(power.gameEnabled), flag(power.requiredWeapon));
#endif
}

// The pawn's mappable powers it has trained (m_nEnabled > 0: 0 for every talent without a rank, measured on a save
// 2026-11-04, research/55 section 6), biotics first, then tech, then combat (each in the game's order). Dim: the game won't
// cast it now (IsEnabled false: suppressed; or its weapon isn't the one held).
std::vector<Power> ReadRoster(ue3::Object* pawn, bool includeUnlearned) {
    std::vector<Power> out;
#if defined(MEVR_GAME_LE3)
    sequel_powers::ForEach(pawn, [&](ue3::Object* object) {
        if (auto power = Le3Power(object, includeUnlearned)) {
            if (std::none_of(out.begin(), out.end(), [&](Power const& p) { return p.name == power->name; }))
                out.push_back(std::move(*power));
        }
    });
#elif defined(MEVR_GAME_LE2)
    sequel_powers::ForEach(pawn, [&](ue3::Object* object) {
        if (auto power = Le2Power(object, includeUnlearned)) {
            if (std::none_of(out.begin(), out.end(), [&](Power const& other) { return other.object == power->object; })) {
                out.push_back(std::move(*power));
            }
        }
    });
#else
    ue3::Object* const behavior = gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr);
    if (behavior == nullptr) {
        return out;
    }
    auto const list = gPowers.ElementsOf(behavior);
    if (!list) {
        return out;
    }
    for (std::int32_t i = 0; i < list->count && i < 64; ++i) {
        void* const slot = list->At(i);
        ue3::Object* const power = slot != nullptr ? *static_cast<ue3::Object**>(slot) : nullptr;
        if (power == nullptr || !ue3::runtime::IsAlive(power)) {
            continue;
        }
        Power p;
        p.object = power;
        p.name = gPowerName.Read<ue3::Name>(power).value_or(ue3::Name{});
        p.label = ue3::runtime::NameText(p.name);
        p.info = pw::FindPower(p.label.c_str());
        if (p.info == nullptr) {
            continue;  // melee, healing, the armour emitter...: not on the wheel
        }
        p.gameFrame = GameFrameOf(power, p.name);
        float const remaining = std::max(0.0f, gCooldownRemaining.Read<float>(power).value_or(0.0f));
        float const total = gTotalCooldown.Read<float>(power).value_or(0.0f);
        p.cooldown = total > 0.01f ? std::clamp(remaining / total, 0.0f, 1.0f) : (remaining > 0.0f ? 1.0f : 0.0f);
        p.cooldownS = std::max(0.0f, remaining);
        p.enabledCount = gEnabledCount.Read<std::int32_t>(power).value_or(-1);
        p.suppressed = gSuppressed.Read<std::int32_t>(power).value_or(-1);
        if (p.enabledCount == 0 && !includeUnlearned) {
            continue;  // not trained
        }
        ReadEnabled(p, power);
        out.push_back(std::move(p));
    }
#endif
    std::stable_sort(out.begin(), out.end(), [](Power const& a, Power const& b) { return a.info->discipline < b.info->discipline; });
    // The last tile: No power (the engine's None in the mapped power), back to neutral.
    if (!out.empty()) {
        Power none;
        none.label = pw::NoPower().label;
        none.info = &pw::NoPower();
        out.push_back(std::move(none));
    }
    return out;
}

ue3::Object* PlayerInput(ue3::Object* controller) {
    return controller != nullptr ? gPlayerInput.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
}

std::string MappedPower(ue3::Object* controller) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    (void)controller;
    return ue3::runtime::NameText(gLe2Selected);
#else
    ue3::Object* const input = PlayerInput(controller);
    auto const name = input != nullptr ? gMappedPower.Read<ue3::Name>(input) : std::nullopt;
    return name ? ue3::runtime::NameText(*name) : std::string();
#endif
}

// ---- Biotics by gesture (research/88): the Biotics tile and its powers ------------------------------------------------------
// With [PowerWheel] biotics = 1 the wheel shows one Biotics tile in place of the biotic powers the four gestures cast (the
// others keep their tiles); equipped, the lift, the push, the pull and the shield cast their powers (TickBiotics). The game's
// own mapped power (ME1) or our selection (the sequels) holds the push's power meanwhile, so the game's own controls and HUD
// show a real power; another power mapped by any route ends the mode.
// Tech by gesture (research/88 section 15, the owner 2026-12-01): a Tech tile beside it, the same motions casting the tech
// powers; one tile is equipped at a time, so everything below serves whichever is (gBioKind).
constexpr char kBioticsLabel[] = "__MEVR_BIOTICS__";
constexpr char kTechLabel[] = "__MEVR_TECH__";
pw::PowerInfo const gBioticsInfo{kBioticsLabel, "Biotics", 0, 1, pw::Aim::Target};
pw::PowerInfo const gTechInfo{kTechLabel, "Tech", 1, 7, pw::Aim::Target};  // Overload's icon, the tech colours
bool gBiotics = false;                  // a gesture tile is equipped: the Biotics tile or the Tech tile (gBioKind)
bio::Kind gBioKind = bio::Kind::Biotics;
std::string gBioMapped;                 // the game's mapped power it set (a different one ends the mode)
ue3::Kept gBioPawn;                      // the pawn it was equipped for (a new one: equipped again)
std::array<std::optional<Power>, bio::kGestures> gBioPowers;  // Lift, Push, Pull, Shield; read every 0.1 s
double gBioReadAt = -1e9;
bio::State gBioState;
bio::LookState gBioLook;       // the hand's glow and the wrist's ring (StepLook; research/88)
// The arm's cooldown overlay (core/vr/ArmOverlay; the owner's concept, 2026-12-01; research/88 section 16): looking at the left
// arm with a gesture tile equipped shows a badge per gesture's power on it and wraps it in the energy. [PowerWheel] armOverlay,
// armLookDeg (gArmOn, gArmSettings above). gArm is what the View carries this tick (hidden unless TickBiotics filled it).
arm::LookState gArmLook;
arm::View gArm;
XrVector3f gArmLastGrip{};
double gArmLastAt = -1.0;
bool gArmShown = false;
std::uint64_t gArmShows = 0;
std::string gArmDiag = R"({"on": false})";  // the last tick's look (status "arm")
bio::Gesture gConsoleBiotic = bio::Gesture::None;  // `mevr powerwheel biotic <gesture>` (tests): that gesture now
std::array<std::uint64_t, bio::kGestures> gBioCasts{}, gBioRefused{};
// The left trigger as the biotic focus (research/88, the owner 2026-11-23): who a pull belongs to is decided as it goes down
// (at 0.5, before the squad's 0.6) and kept until it's let go: the biotics' with Biotics equipped on foot and the left hand
// free; with the hand on the gun's foregrip (or the mode off) the squad's weapon wheel's, as always.
bool gBioTriggerDown = false;
bool gBioTriggerOwned = false;
bool gBioTriggerArmed = false;  // a pull now would be the biotics' (the hand free, Biotics equipped, on foot): no LB or LT yet
// First Aid's chest press (pw::SelfGesture::ChestPress, the owner 2026-12-02): with it equipped and the hand off the foregrip the
// left trigger is the gesture's, not the game's (ME2's LB shortcut casts the mapped power wherever the hand is): armed by TickLock,
// owned from the press to the release, the press handed to TickLock's self-cast step once.
bool gChestTriggerArmed = false;
bool gChestTriggerOwned = false;
bool gChestPressed = false;
double gBioUnfocusedAt = -1e9;     // the last "a motion without the trigger" line
// The biotic hand's haptics (core/vr/BioticHaptics, research/88 section 13).
bh::State gBioFeel;
bool gBioFocusTaken = false;       // the trigger became the focus this tick: its click
bool gBioFistHeld = false;         // the fist closed with the focus (its click once a closing)
bio::Gesture gBioReleaseFor = bio::Gesture::None;  // the last cast's gesture, until the game releases its power
double gBioCastAt = -1e9;
bio::Gesture gBioReleased = bio::Gesture::None;    // ME1: the game released it (BioPawn.ReleasePower): its thump this tick
std::uint64_t gBioSpawnsSeen = 0;  // the sequels: the player's projectiles seen (power_vfx::PlayerProjectileSpawns)
bio::Gesture gBioWound = bio::Gesture::None;       // the wind-up under way, and its peak (a near miss is logged)
float gBioWoundPeak = 0.0f;
double gBioWoundLoggedAt = -1e9;
std::uint64_t gBioGraced = 0, gBioNearMisses = 0;
double gBioShieldDroppedAt = -1e9; // the last "a squeeze on the chest, no shield" line
std::string gBioLast = "none";

std::string JoinCounts(std::array<std::uint64_t, bio::kGestures> const& counts, char const* separator) {
    std::string out;
    for (std::uint64_t const n : counts) out += (out.empty() ? "" : separator) + std::to_string(n);
    return out;
}

// The Biotics tile or the Tech tile.
bool IsBiotics(Power const& power) {
    return power.label == kBioticsLabel || power.label == kTechLabel;
}
bio::Kind TileKind(Power const& power) {
    return power.label == kTechLabel ? bio::Kind::Tech : bio::Kind::Biotics;
}
char const* TileLabel(bio::Kind kind) {
    return kind == bio::Kind::Tech ? kTechLabel : kBioticsLabel;
}
pw::PowerInfo const* TileInfo(bio::Kind kind) {
    return kind == bio::Kind::Tech ? &gTechInfo : &gBioticsInfo;
}
bool KindOn(bio::Kind kind) {
    return kind == bio::Kind::Tech ? gTechOn : gBioSettings.on;
}
std::array<std::string, bio::kGestures> const& KindKeys(bio::Kind kind) {
    return kind == bio::Kind::Tech ? gTechKeys : gBioKeys;
}

// The player's powers the gestures cast for one tile, out of a roster (No power and the tiles left out).
std::array<std::optional<Power>, bio::kGestures> AssignBiotics(std::vector<Power> const& roster, bio::Kind kind = bio::Kind::Biotics) {
    std::vector<std::string> labels;
    std::vector<Power const*> powers;
    for (Power const& p : roster) {
        if (p.info == nullptr || pw::IsNoPower(p.label.c_str()) || IsBiotics(p) || p.enabledCount == 0) continue;
        labels.push_back(p.label);
        powers.push_back(&p);
    }
    bio::Assignment const a = bio::ResolveAll(KindKeys(kind), kBioGame, labels, kind);
    std::array<std::optional<Power>, bio::kGestures> out;
    for (int g = 0; g < bio::kGestures; ++g) {
        int const i = a.index[static_cast<std::size_t>(g)];
        if (i >= 0) out[static_cast<std::size_t>(g)] = *powers[static_cast<std::size_t>(i)];
    }
    return out;
}

std::string DescribeBiotics(std::array<std::optional<Power>, bio::kGestures> const& powers) {
    std::string out;
    for (int g = 0; g < bio::kGestures; ++g) {
        auto const& p = powers[static_cast<std::size_t>(g)];
        out += std::format("{}{} {}", out.empty() ? "" : ", ", bio::Name(bio::FromIndex(g)),
            p ? std::format("{} ({})", p->info->name, p->label) : std::string("nothing"));
    }
    return out;
}

// The wheel's roster with the Biotics tile first and the Tech tile after it, each in place of the powers its gestures cast
// (nothing changes for a tile without one assigned).
void FoldTile(std::vector<Power>& full, bio::Kind kind) {
    if (!KindOn(kind) || full.empty()) return;
    auto const assigned = AssignBiotics(full, kind);
    Power tile;
    tile.info = TileInfo(kind);
    tile.label = TileLabel(kind);
    tile.enabled = false;
    tile.enabledCount = 1;
    tile.cooldown = 1.0f;
    bool any = false;
    for (auto const& a : assigned) {
        if (!a) continue;
        any = true;
        tile.enabled = tile.enabled || a->enabled;
        tile.cooldown = std::min(tile.cooldown, a->cooldown);
    }
    if (!any) return;
    std::vector<Power> out;
    std::size_t tiles = 0;  // after a tile already folded (the Biotics tile before the Tech tile)
    while (tiles < full.size() && IsBiotics(full[tiles])) ++tiles;
    for (std::size_t i = 0; i < tiles; ++i) out.push_back(std::move(full[i]));
    out.push_back(std::move(tile));
    for (std::size_t i = tiles; i < full.size(); ++i) {
        Power& p = full[i];
        bool const taken = std::any_of(assigned.begin(), assigned.end(),
            [&](std::optional<Power> const& a) { return a && a->object == p.object && a->label == p.label; });
        if (!taken) out.push_back(std::move(p));
    }
    full = std::move(out);
}

void FoldBiotics(std::vector<Power>& full) {
    FoldTile(full, bio::Kind::Biotics);
    FoldTile(full, bio::Kind::Tech);
}

// ---- State --------------------------------------------------------------------------------------------------------------
pw::Machine gMachine;
double gClock = 0.0;
std::vector<Power> gRoster;
std::vector<Power> gFullRoster;
pw::Page gPage;
bool gRosterChanged = false;
char gMoreLabel[pw::kLabelBytes] = {};
pw::PowerInfo gMoreInfo{"__MEVR_MORE_POWERS__", gMoreLabel, 2, 0, pw::Aim::None};

void RefreshRoster(ue3::Object* pawn, bool includeUnlearned, bool resetPage) {
    auto full = ReadRoster(pawn, includeUnlearned);
    FoldBiotics(full);
    bool const changed = full.size() != gFullRoster.size() || !std::equal(full.begin(), full.end(), gFullRoster.begin(),
        [](Power const& a, Power const& b) { return a.name == b.name && a.object == b.object && a.label == b.label; });
    gRosterChanged = changed && gMachine.open;
    if (gRosterChanged) {
        // A native roster change must not reinterpret an old highlighted index.
        gMachine.selected = -1;
        gMachine.equipped = -1;
        gMachine.selectedAt = gClock;
        gMachine.triggerArmed = false;
        gMachine.gripArmed = false;
    }
    gFullRoster = std::move(full);
    gPage = pw::PowerPage(gFullRoster.empty() ? 0 : static_cast<int>(gFullRoster.size()) - 1,
        resetPage || changed ? 0 : gPage.index);
    gRoster.clear();
    if (gFullRoster.empty()) return;
    for (int i = 0; i < gPage.count; ++i) gRoster.push_back(gFullRoster[static_cast<std::size_t>(gPage.first + i)]);
    gRoster.push_back(gFullRoster.back());  // No power remains reachable on every page.
    if (gPage.more >= 0) {
        std::snprintf(gMoreLabel, sizeof(gMoreLabel), "More powers %d/%d", gPage.index + 1, gPage.pages);
        Power more;
        more.info = &gMoreInfo;
        more.label = gMoreInfo.label;
        gRoster.push_back(std::move(more));  // navigation only; Machine never emits Equipped for it
    }
}
pw::View gView;
bool gPadOn = false;          // on foot with the wheel on: X is the wheel's
bool gHeldAfter = false;      // a left trigger, grip or X used in it is still held after it closed
std::string gWhy = "not started";
std::string gEquipped;        // the label last equipped
std::string gLastEvent;
int gHintShown = 0;
std::uint64_t gOpened = 0, gEquips = 0, gCancels = 0, gPicks = 0;
// The console's stand-ins (tests without tracked controllers).
bool gConsole = false;        // allowed without controllers or a world view
bool gConsoleHold = false;    // X held
bool gConsoleCancel = false;  // close unequipped on the next tick
std::optional<pw::Vec2> gConsoleHand;
std::uint32_t gSourceLogged = 0;  // the opening whose light's source (the omni-tool's display) was logged
// The how-to-cast card after an equip (research/55 "How to cast it, on a card"): what, since when, the casts by then.
struct CoachState {
    pw::Coach kind = pw::Coach::None;
    std::string name;
    double since = 0.0;
    std::uint64_t casts = 0;
};
CoachState gCoach;
std::map<std::string, int> gCoachShown;  // equips coached, per power label, this session
unsigned gCoachCount = 0;
std::optional<int> gConsolePick;

XrVector3f HeadForwardFlat(XrQuaternionf const& q) {
    XrVector3f f{-2.0f * (q.x * q.z + q.w * q.y), 0.0f, -(1.0f - 2.0f * (q.x * q.x + q.y * q.y))};
    float const l = std::sqrt(f.x * f.x + f.z * f.z);
    return l > 1e-4f ? XrVector3f{f.x / l, 0.0f, f.z / l} : XrVector3f{0.0f, 0.0f, -1.0f};
}

void Equip(ue3::Object* controller, Power const& power) {
    if (IsBiotics(power)) {
        // The Biotics or the Tech tile: the push's power (else the first assigned) goes into the game's mapping, the gestures cast
        // the rest.
        bio::Kind const kind = TileKind(power);
        ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
        auto const assigned = pawn != nullptr ? AssignBiotics(ReadRoster(pawn, false), kind) : decltype(gBioPowers){};
        std::size_t const push = static_cast<std::size_t>(bio::Index(bio::Gesture::Push));
        Power const* main = assigned[push] ? &*assigned[push] : nullptr;
        for (auto const& a : assigned) {
            if (main == nullptr && a) main = &*a;
        }
        auto const& keys = KindKeys(kind);
        if (main == nullptr) {
            log::Warn("power wheel: {} equipped, but no power of the player's is assigned to a gesture ({} ... = {}, {}, {}, {})",
                bio::KindTitle(kind), bio::Key(bio::Gesture::Lift, kind), keys[0], keys[1], keys[2], keys[3]);
            gBiotics = false;
            return;
        }
        Equip(controller, *main);
        gBiotics = true;
        gBioKind = kind;
        gBioMapped = MappedPower(controller);
        gBioPawn = ue3::Kept(pawn);
        gBioPowers = assigned;
        gBioReadAt = gClock;
        gBioState = {};
        gBioLook = {};
        gEquipped = TileLabel(kind);
        log::Info("power wheel: {} equipped: {}; the game's mapped power holds {}", bio::KindTitle(kind), DescribeBiotics(assigned), gBioMapped);
        return;
    }
    gBiotics = false;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    (void)controller;
    std::string const before = MappedPower(controller);
    gLe2Selected = power.name;
#else
    ue3::Object* const input = PlayerInput(controller);
    ue3::Name* const slot = input != nullptr ? gMappedPower.In<ue3::Name>(input) : nullptr;
    if (slot == nullptr) {
        log::Warn("power wheel: {} can't be equipped: no BioPlayerInput.MappedPower to write", power.info->name);
        return;
    }
    std::string const before = ue3::runtime::NameText(*slot);
    *slot = power.name;
    write_journal::Wrote("PowerWheel.mappedPower", slot);
#endif
    gEquipped = power.label;
    if (pw::IsNoPower(power.label.c_str())) {
        log::Info("power wheel: no power equipped (the game's mapped power was {}, now {}): nothing is aimed, locked or gestured "
                  "until a power is chosen", before.empty() ? "none" : before, MappedPower(controller));
        return;
    }
    pw::SelfGesture const gesture = gSelfGestures ? GestureFor(power) : pw::SelfGesture::None;
    log::Info("power wheel: equipped {} ({}): the game's mapped power was {}; {} casts it", power.info->name, power.label,
        before.empty() ? "none" : before, gesture != pw::SelfGesture::None ? pw::Name(gesture) : "a push of the left hand");
}

// ---- The lock and the push (research/55 section 4) ----------------------------------------------------------------------
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gPawnList{"Engine.WorldInfo", "PawnList", ue3::kEveryGame};
ue3::FieldRef gNextPawn{"Engine.Pawn", "NextPawn", ue3::kEveryGame};
ue3::FieldRef gHidden{"Engine.Actor", "bHidden", ue3::kEveryGame};
ue3::FieldRef gBehaviorActive{"SFXGame.BioActorBehavior", "bActive", ue3::kEveryGame};  // the encounter's switch (dormant: false)
ue3::FunctionRef gIsHostileFn{engine::adapter::kIsHostileFunction, ue3::kEveryGame};  // ME3: Engine.Pawn's
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
ue3::FunctionRef gIsDeadFn{"Engine.Pawn.IsDead", ue3::kEveryGame};
#else
ue3::FunctionRef gIsDeadFn{"SFXGame.BioPawn.IsDead"};
#endif
ue3::FunctionRef gFastTraceFn{"Engine.Actor.FastTrace", ue3::kEveryGame};
ue3::FunctionRef gTraceFn{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::FunctionRef gActivatePowerFn{"SFXGame.BioPlayerInput.ActivatePower", ue3::kEveryGame};

constexpr double kChestUnits = 20.0;  // the marker a little above the pawn's centre (its location)

struct Seen {
    ue3::Object* pawn = nullptr;
    engine::UnrealVector at{};
    float angleDeg = 180.0f;  // from the hand's ray
    float gazeDeg = 180.0f;   // from the eyes' forward
    float distanceM = 0.0f;
    bool visible = false;
    float gunDeg = 180.0f;    // from the held gun's barrel, seen from its muzzle (180: no gun in hand)
};
pw::LockState gLock;
pw::Push gPush;
int gPushMissedSeen = 0;      // gPush.heldMissed already logged
float gPushHeldReach = 0.0f;  // the farthest the hand got ahead of the eyes while a push was held
double gRaisedAt = -1e9;      // the arm last raised (the lock's wind-up)
constexpr double kWindUpS = 1.5;  // a lock is kept this long with the arm lowered: point, pull back to the chest, push
std::vector<Seen> gSeen;

// The lock line's why: pointed at, the gun's target, or the automatic resolver's.
char const* LockWhy() {
    return gLock.gun         ? "your gun's target: nothing pointed at"
           : gLock.automatic ? "resolved automatically: nothing pointed at"
                             : "pointed at";
}
std::string GunText(Seen const& seen) {
    return seen.gunDeg < 180.0f ? std::format("{:.1f} from the gun's barrel", seen.gunDeg) : std::string("no gun in hand");
}
ue3::Kept gTarget;
engine::UnrealVector gTargetAt{};
bool gTargetVisible = true;   // the locked hostile in sight of the hand at the last scan (else the marker's look behind cover)
std::optional<engine::UnrealVector> gPlace;  // where a place power would land (no target)
std::uint8_t gCasts = 0;
std::uint64_t gCastCount = 0, gRefused = 0, gLocks = 0, gPushes = 0;
std::string gLastCast = "none";
std::string gLockWhy = "not started";
bool gConsolePush = false;  // `mevr powerwheel push`: a push now
double gPushMarkedUntil = 0.0;  // `mevr powerwheel push marked [s]` (tests): a push once the marker shows a hostile behind cover
bool gAimHead = false;      // `mevr powerwheel aimhead on` (tests): the head's ray stands in for the left hand's
bool gAnyPlace = false;     // `mevr powerwheel anyplace on` (tests, the VFX audit): a target power with no enemy locked flies to the place
double gGripAt = -1e9;      // the left grip last squeezed (a grenade's throw, a squad order: no push for 0.4 s after)
// `mevr powerwheel freeze <s> ...` (test only; the VFX audit, research/86 section 10): the game paused at those moments after
// every cast this module makes (the push, a gesture, a biotic), on the world's clock (WorldInfo.TimeSeconds, which stops while
// paused), so a script snapshots the game's own effect of each power at the same moments; `freeze off`. PowerVfx's `mevr vfx
// freeze` does the same on the Charge's own clock.
ue3::FieldRef gFreezeWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gFreezeTimeSeconds{"Engine.WorldInfo", "TimeSeconds", ue3::kEveryGame};
std::vector<double> gCastFreezeAt;
std::size_t gCastFreezeNext = 0;
double gCastWorldS = -1.0;           // the world's clock at the last cast (-1: none to freeze)
std::uint64_t gCastFreezes = 0;
double gLastCastFreezeS = -1.0;      // the moment of the last freeze, seconds after its cast
std::string gCastFreezePower = "none";
// The last scan's counts (`mevr powerwheel lock`): pawns walked, alive and awake, within range and a cone, hostile.
int gScanPawns = 0, gScanAwake = 0, gScanNear = 0, gScanHostile = 0;
std::string gScanNote;

double Dot3(engine::UnrealVector const& a, engine::UnrealVector const& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
engine::UnrealVector Minus(engine::UnrealVector const& a, engine::UnrealVector const& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
engine::UnrealVector Plus(engine::UnrealVector const& a, engine::UnrealVector const& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
engine::UnrealVector Scaled(engine::UnrealVector const& a, double k) {
    return {a.x * k, a.y * k, a.z * k};
}
ue3::Vector ToVector(engine::UnrealVector const& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}
XrVector3f RotateXr(XrQuaternionf q, XrVector3f v) {
    XrVector3f const u{q.x, q.y, q.z};
    auto cross = [](XrVector3f a, XrVector3f b) { return XrVector3f{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
    XrVector3f const t = cross(u, v);
    XrVector3f const t2{2.0f * t.x, 2.0f * t.y, 2.0f * t.z};
    XrVector3f const c = cross(u, t2);
    return {v.x + q.w * t2.x + c.x, v.y + q.w * t2.y + c.y, v.z + q.w * t2.z + c.z};
}
// The left hand's targeting ray: where it points (body_calibration::PointingPose, the same on every controller; 2026-12-08),
// from the aim pose's position, which the reach and the push's motion are tuned on.
XrPosef LeftTargetingPose(vr::controllers::State const& controllers) {
    XrPosef pose = controllers.left.aim;
    pose.orientation = mevr::game::body_calibration::PointingPose(controllers.left, true).pose.orientation;
    return pose;
}

// The power the game has mapped (the wheel's equip, or the game's own wheel), if it's one of the player's.
std::optional<Power> ReadyPower(ue3::Object* controller, ue3::Object* pawn) {
#if defined(MEVR_GAME_LE3)
    (void)controller;
    if (gLe2Selected.Key() == 0 || pawn != gLe2SelectionPawn.Live() ||
        gPowerManager.Read<ue3::Object*>(pawn).value_or(nullptr) != gLe2SelectionManager.Live()) return std::nullopt;
    auto const roster = ReadRoster(pawn, false);
    for (auto const& power : roster) if (power.name == gLe2Selected) return power;
    return std::nullopt;
#elif defined(MEVR_GAME_LE2)
    (void)controller;
    if (gLe2Selected.Key() == 0 || pawn != gLe2SelectionPawn.Live()) return std::nullopt;
    ue3::Object* const selectionManager = gLe2SelectionManager.Live();
    auto const list = selectionManager != nullptr ? gManagedPowers.ElementsOf(selectionManager) : std::nullopt;
    if (!list) return std::nullopt;
    for (int i = 0; i < list->count && i < 64; ++i) {
        auto* const slot = static_cast<ue3::Object**>(list->At(i));
        auto* const object = slot != nullptr ? *slot : nullptr;
        if (ue3::runtime::IsAlive(object) && gLe2PowerName.Read<ue3::Name>(object) == gLe2Selected) {
            return Le2Power(object, false);
        }
    }
    return std::nullopt;
#else
    std::string const mapped = MappedPower(controller);
    if (mapped.empty() || mapped == "None") {
        return std::nullopt;
    }
    ue3::Object* const behavior = gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr);
    auto const list = behavior != nullptr ? gPowers.ElementsOf(behavior) : std::nullopt;
    if (!list) {
        return std::nullopt;
    }
    for (std::int32_t i = 0; i < list->count && i < 64; ++i) {
        void* const slot = list->At(i);
        ue3::Object* const power = slot != nullptr ? *static_cast<ue3::Object**>(slot) : nullptr;
        if (power == nullptr || !ue3::runtime::IsAlive(power)) {
            continue;
        }
        Power p;
        p.object = power;
        p.name = gPowerName.Read<ue3::Name>(power).value_or(ue3::Name{});
        p.label = ue3::runtime::NameText(p.name);
        if (p.label != mapped) {
            continue;
        }
        p.info = pw::FindPower(p.label.c_str());
        if (p.info == nullptr) {
            return std::nullopt;
        }
        float const remaining = std::max(0.0f, gCooldownRemaining.Read<float>(power).value_or(0.0f));
        float const total = gTotalCooldown.Read<float>(power).value_or(0.0f);
        p.cooldown = total > 0.01f ? std::clamp(remaining / total, 0.0f, 1.0f) : (remaining > 0.0f ? 1.0f : 0.0f);
        p.cooldownS = std::max(0.0f, remaining);
        p.enabledCount = gEnabledCount.Read<std::int32_t>(power).value_or(-1);
        p.suppressed = gSuppressed.Read<std::int32_t>(power).value_or(-1);
        ReadEnabled(p, power);
        return p;
    }
    return std::nullopt;
#endif
}

// The angle between `direction` (a unit vector) and the line from `from` to `point`, degrees.
float AngleTo(engine::UnrealVector const& from, engine::UnrealVector const& direction, engine::UnrealVector const& point) {
    engine::UnrealVector const to = Minus(point, from);
    double const length = std::sqrt(Dot3(to, to));
    if (length < 1.0) {
        return 0.0f;
    }
    return static_cast<float>(std::acos(std::clamp(Dot3(to, direction) / length, -1.0, 1.0)) * 180.0 / 3.14159265358979);
}

// The living hostiles near the hand's ray (within keepDeg) or, with the automatic resolver, within its cones of the hand's
// ray or the eyes' forward, and in range; each with its line of sight from the hand.
void Scan(ue3::Object* pawn, engine::UnrealVector const& origin, engine::UnrealVector const& direction, engine::UnrealVector const& eye,
    engine::UnrealVector const& gaze, double upm, pw::LockSettings const& s, ue3::Object* power) {
#if !defined(MEVR_GAME_LE3)
    (void)power;
#endif
    float const handLimit = std::max(s.keepDeg, s.autoLock ? s.autoHandDeg + pw::kAutoKeepMarginDeg : 0.0f);
    float const gazeLimit = s.autoLock ? s.autoGazeDeg + pw::kAutoKeepMarginDeg : -1.0f;
    // The held gun's barrel (the gun's target goes before the automatic resolver and the seek: the owner, 2026-11-25).
    std::optional<weapon::Muzzle> const gun = s.gunDeg > 0.0f ? weapon::Current() : std::nullopt;
    float const gunLimit = gun ? s.gunDeg + pw::kGunKeepMarginDeg : -1.0f;
    gSeen.clear();
    gScanPawns = gScanAwake = gScanNear = gScanHostile = 0;
    gScanNote = std::format("\n    the ray from ({:.0f}, {:.0f}, {:.0f}) along ({:.2f}, {:.2f}, {:.2f}); the eyes at ({:.0f}, {:.0f}, {:.0f}) looking along "
                            "({:.2f}, {:.2f}, {:.2f})",
        origin.x, origin.y, origin.z, direction.x, direction.y, direction.z, eye.x, eye.y, eye.z, gaze.x, gaze.y, gaze.z);
    ue3::Object* const world = gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr);
    if (world == nullptr || gIsHostileFn.Get() == nullptr) {
        return;
    }
    int guard = 0;
    for (ue3::Object* p = gPawnList.Read<ue3::Object*>(world).value_or(nullptr); p != nullptr && guard < 512;
         p = gNextPawn.Read<ue3::Object*>(p).value_or(nullptr), ++guard) {
        ++gScanPawns;
#if defined(MEVR_GAME_LE3)
        ue3::Object* const behavior = nullptr; // LE3 has no LE1/LE2 m_oBehavior field.
#else
        ue3::Object* const behavior = player::IsBioPawn(p) ? gBehavior.Read<ue3::Object*>(p).value_or(nullptr) : nullptr;
#endif
        if (p == pawn || !player::IsBioPawn(p) || gHidden.ReadBool(p).value_or(false) ||
            (behavior != nullptr && !gBehaviorActive.ReadBool(behavior).value_or(true)) || CallBool(p, gIsDeadFn)) {
            // Dead, or dormant: hidden, or its behaviour switched off (bActive false: a base's crew before its encounter's
            // script runs BioSeqAct_ModifyPropertyPawn's SetActive, measured 2026-11-05). Not the collision: a thrown,
            // ragdolled hostile has none for a moment and would lose the lock.
            continue;
        }
        ++gScanAwake;
        std::optional<ue3::Vector> const at = player::Location(p);
        if (!at) {
            continue;
        }
        engine::UnrealVector const point{at->x, at->y, at->z + kChestUnits};
        engine::UnrealVector const to = Minus(point, origin);
        double const length = std::sqrt(Dot3(to, to));
        if (length < 1.0) {
            continue;
        }
        float const distanceM = static_cast<float>(length / upm);
        float const angle = AngleTo(origin, direction, point);
        float const gazeAngle = AngleTo(eye, gaze, point);
        float const gunAngle = gun ? AngleTo(gun->location, gun->barrel, point) : 180.0f;
        bool const noted = distanceM <= s.rangeM && gScanNote.size() < 6000;
        if (noted) {  // `mevr powerwheel lock`: the awake pawns in range
            gScanNote += std::format("\n    {} at ({:.0f}, {:.0f}, {:.0f}): {:.1f} m, {:.1f} deg from the ray, {:.1f} from the gaze{}",
                ue3::runtime::Get().NameText(p), at->x, at->y, at->z, distanceM, angle, gazeAngle,
                gun ? std::format(", {:.1f} from the gun's barrel", gunAngle) : std::string());
        }
        if (distanceM > s.rangeM || (angle > handLimit && gazeAngle > gazeLimit && gunAngle > gunLimit)) {
            continue;  // the cheap tests first
        }
        ++gScanNear;
#if defined(MEVR_GAME_LE3)
        // Base powers accept hostiles; actual support/DLC overrides may admit a living ally.
        if (!le3_powers::ValidTarget(power, p)) continue;
#else
        ue3::Params hostile(ue3::runtime::Get(), gIsHostileFn.Get());
        hostile.Set("Other", p);
        ue3::runtime::Call(pawn, gIsHostileFn.Get(), hostile);
        if (!hostile.ReturnBool().value_or(false)) {
            continue;
        }
#endif
        ++gScanHostile;
        Seen seen{p, {at->x, at->y, at->z}, angle, gazeAngle, distanceM, true, gunAngle};
        if (ue3::Function* const trace = gFastTraceFn.Get()) {
            ue3::Params parms(ue3::runtime::Get(), trace);
            parms.Set("TraceEnd", ToVector(point));
            parms.Set("TraceStart", ToVector(origin));
            ue3::runtime::Call(pawn, trace, parms);
            seen.visible = parms.ReturnBool().value_or(false);
        }
        if (noted) {
            gScanNote += seen.visible ? ", hostile, in sight of the ray" : ", hostile, behind cover from the ray";
        }
        gSeen.push_back(seen);
    }
}

// Where the ray meets the world within range (a place power's landing point), or nullopt.
std::optional<engine::UnrealVector> Land(ue3::Object* pawn, engine::UnrealVector const& origin, engine::UnrealVector const& direction,
    double range) {
    ue3::Function* const fn = gTraceFn.Get();
    if (pawn == nullptr || fn == nullptr) {
        return std::nullopt;
    }
    ue3::Params parms(ue3::runtime::Get(), fn);
    parms.Set("TraceEnd", ToVector(Plus(origin, Scaled(direction, range))));
    parms.Set("TraceStart", ToVector(origin));
    parms.SetBool("bTraceActors", true);
    ue3::runtime::Call(pawn, fn, parms);
    if (parms.Return<ue3::Object*>().value_or(nullptr) == nullptr) {
        return std::nullopt;
    }
    ue3::Vector const at = parms.Get<ue3::Vector>("HitLocation").value_or(ue3::Vector{});
    engine::UnrealVector const point{at.x, at.y, at.z};
    double const along = Dot3(Minus(point, origin), direction);
    if ((at.x == 0.0f && at.y == 0.0f && at.z == 0.0f) || along < 0.0 || along > range + 1.0) {
        return std::nullopt;
    }
    return point;
}

std::string NameOf(ue3::Object* object) {
    return object != nullptr ? ue3::runtime::Get().NameText(object) : std::string("nothing");
}

// Enemy first (research/86 sections 10.10-10.11, [PowerWheel] seekDeg; the owner, 2026-11-24): with nothing locked, the scanned
// enemy nearest the hand's ray within seekDeg (with `gazeToo`, the biotic gestures, some of which don't point the hand: or the
// gaze), in sight or behind cover, that a way reaches (game/PowerArc: straight, or round its cover), in core SeekOrder's order
// (the one the marker shows first while nothing clearly beats it), three tried at most. The way it found comes with it. Every
// aimed power takes it before a place on the level, on every game.
struct Sought {
    Seen seen;
    power_arc::Plan way;
};
// The hostile the push would seek now: the marker shows it before the push, and the push takes it (game thread).
struct SoughtNow {
    ue3::Object* pawn = nullptr;
    Seen seen;
    power_arc::Plan way;
    double since = 0.0;      // shown since (the brackets close in)
    double searched = -1e9;  // the last search (every kSoughtRefreshS)
};
SoughtNow gSought;
constexpr double kSoughtRefreshS = 0.2;
constexpr double kNoWayRetryS = 1.0;  // a hostile no way reached isn't searched again for the marker this long
std::vector<std::pair<ue3::Object*, double>> gNoWay;
std::uint64_t gSoughtSearches = 0, gSoughtShows = 0, gSoughtTaken = 0;
double gSoughtMsMax = 0.0, gSoughtMsSum = 0.0;
std::string gSoughtLast = "none";

bool NoWayLately(ue3::Object* pawn) {
    for (auto const& [p, at] : gNoWay) {
        if (p == pawn && gClock - at < kNoWayRetryS) {
            return true;
        }
    }
    return false;
}

void NoteNoWay(ue3::Object* pawn) {
    std::erase_if(gNoWay, [&](auto const& e) { return e.first == pawn || gClock - e.second >= kNoWayRetryS; });
    gNoWay.emplace_back(pawn, gClock);
}

// `preview`: the marker's search (quiet; a hostile no way reached lately skipped); else the cast's own (each try logged, its
// line noted for the fixtures: tools/power-arc-cover.ps1).
std::optional<Sought> Seek(ue3::Object* pawn, engine::UnrealVector const& from, engine::UnrealVector const& direction, bool gazeToo,
    bool preview) {
    if (gSeekDeg <= 0.0f || !power_arc::Current().on || pawn == nullptr) {
        return std::nullopt;
    }
    std::vector<pw::LockCandidate> candidates;
    for (Seen const& seen : gSeen) {
        candidates.push_back({reinterpret_cast<std::uint64_t>(seen.pawn), seen.angleDeg, seen.gazeDeg, seen.distanceM, seen.visible, seen.gunDeg});
    }
    // No gun's step for the squad's orders (the owner, 2026-12-01): the gun is in the hand picking the tile.
    float const gunDeg = squad_power_wheel::IsOpen() ? 0.0f : gLockSettings.gunDeg;
    std::vector<std::uint64_t> const order =
        pw::SeekOrder(candidates, reinterpret_cast<std::uint64_t>(gSought.pawn), gSeekDeg, gLockSettings.rangeM, gazeToo, gunDeg);
    double ms = 0.0;
    int tried = 0;
    std::optional<Sought> found;
    for (std::uint64_t const id : order) {
        Seen const* seen = nullptr;
        for (Seen const& s : gSeen) {
            if (reinterpret_cast<std::uint64_t>(s.pawn) == id) {
                seen = &s;
            }
        }
        if (seen == nullptr || (preview && NoWayLately(seen->pawn))) {
            continue;
        }
        if (++tried > 3) {
            break;
        }
        power_arc::Plan way = power_arc::Find(pawn, from, Plus(seen->at, {0.0, 0.0, kChestUnits}), seen->pawn, direction);
        ms += way.ms;
        std::string const where = std::format("{} ({:.1f} m, {:.1f} deg from the hand's ray, {:.1f} from the gaze, {})", NameOf(seen->pawn),
            seen->distanceM, seen->angleDeg, seen->gazeDeg, seen->visible ? "in sight" : "behind cover");
        if (way.found) {
            if (!preview) {
                std::string const line = std::format("nothing locked: the push seeks {}: {}", where, way.Describe());
                log::Info("power wheel: {}", line);
                power_arc::NoteSeek(line);
            }
            found = Sought{*seen, way};
            break;
        }
        NoteNoWay(seen->pawn);
        if (!preview) {
            std::string const line = std::format("nothing locked: {} has no way to it: {}", where, way.Describe());
            log::Info("power wheel: {}", line);
            power_arc::NoteSeek(line);
        }
    }
    if (preview) {
        ++gSoughtSearches;
        gSoughtMsSum += ms;
        gSoughtMsMax = std::max(gSoughtMsMax, ms);
    } else if (order.empty()) {
        power_arc::NoteSeek(std::format("nothing locked: no hostile within {:.0f} deg of the hand's ray{} ({} scanned)", gSeekDeg,
            gazeToo ? " or the gaze" : "", gSeen.size()));
    }
    return found;
}

void ClearSought(char const* why) {
    if (gSought.pawn != nullptr) {
        gSoughtLast = std::format("{} no longer ({})", NameOf(gSought.pawn), why);
        log::Info("power wheel: the push no longer seeks {} ({})", NameOf(gSought.pawn), why);
    }
    gSought.pawn = nullptr;
    gSought.searched = -1e9;
}

// Each tick the lock runs: with nothing locked (`locked` false) and an aimed power, the hostile the push would seek now, kept
// current (its place from this tick's scan, searched again every kSoughtRefreshS; `hold`: the arm pulled back to push, kept as it
// was). The marker shows it; the push and the biotic gestures take it.
void UpdateSought(ue3::Object* pawn, engine::UnrealVector const& from, engine::UnrealVector const& direction, bool gazeToo, bool wanted,
    bool locked, bool hold) {
    if (!wanted || locked) {
        ClearSought(!wanted ? "no aimed power, or not raised" : "an enemy is locked");
        return;
    }
    if (gSought.pawn != nullptr && !ue3::runtime::IsAlive(gSought.pawn)) {
        ClearSought("gone");
    }
    if (hold && gSought.pawn != nullptr) {
        return;
    }
    if (gSought.pawn != nullptr) {
        bool still = false;
        for (Seen const& seen : gSeen) {
            if (seen.pawn == gSought.pawn) {
                gSought.seen = seen;
                still = true;
            }
        }
        if (!still) {
            ClearSought("out of the scan: dead, dormant, out of range or far off the ray");
        }
    }
    if (gClock - gSought.searched < kSoughtRefreshS) {
        return;
    }
    gSought.searched = gClock;
    std::optional<Sought> found = Seek(pawn, from, direction, gazeToo, true);
    if (!found) {
        ClearSought("none within reach of the hand's ray now");
        gSought.searched = gClock;
        return;
    }
    if (found->seen.pawn != gSought.pawn) {
        gSought.since = gClock;
        ++gSoughtShows;
        gSoughtLast = std::format("{} ({:.1f} m, {:.1f} deg from the hand's ray, {}): {}", NameOf(found->seen.pawn), found->seen.distanceM,
            found->seen.angleDeg, found->seen.visible ? "in sight" : "behind cover", found->way.Describe());
        log::Info("power wheel: nothing locked: the push would seek {}", gSoughtLast);
    }
    gSought.pawn = found->seen.pawn;
    gSought.seen = found->seen;
    gSought.way = found->way;
}

// A cast with nothing locked takes the hostile the marker shows (its way planned again from the hand now, else the marker's), else
// what a search finds now; `what` names the cast for the log.
std::optional<Sought> TakeSought(ue3::Object* pawn, engine::UnrealVector const& from, engine::UnrealVector const& direction, bool gazeToo,
    std::string const& what) {
    if (gSought.pawn != nullptr && ue3::runtime::IsAlive(gSought.pawn)) {
        Sought out{gSought.seen, power_arc::Find(pawn, from, Plus(gSought.seen.at, {0.0, 0.0, kChestUnits}), gSought.pawn, direction)};
        bool const fresh = out.way.found;
        if (!fresh) {
            out.way = gSought.way;  // the hand moved off the way the marker's search found: that one still starts near the palm
        }
        ++gSoughtTaken;
        std::string const line = std::format("nothing locked: {} takes {}, shown {:.2f} s ({:.1f} m, {:.1f} deg from the hand's ray, {}): {}{}",
            what, NameOf(out.seen.pawn), gClock - gSought.since, out.seen.distanceM, out.seen.angleDeg,
            out.seen.visible ? "in sight" : "behind cover", out.way.Describe(), fresh ? "" : " (the marker's way: none from the hand now)");
        log::Info("power wheel: {}", line);
        power_arc::NoteSeek(line);
        return out;
    }
    return Seek(pawn, from, direction, gazeToo, false);
}

pw::AimPick gPick = pw::AimPick::None;  // what the marker shows this tick (`mevr powerwheel lock`, the status's lock.pick)

// The marker the host draws (HostServices v29) shows the push's target before the push, by core PickAim: the locked enemy, else
// the one the push would seek, else where a place power would land; a hostile behind cover from the hand has a look of its own
// (the push curves round to it). What it marks is what the push takes.
void FillMarker(pw::LockView& marker, Power const& power, std::uint8_t discipline, ue3::Object* locked, engine::TrackingFrame const& frame) {
    pw::Aim const aim = gAnyPlace && power.info->aim == pw::Aim::Target ? pw::Aim::Place : power.info->aim;  // (tests: anyplace)
    gPick = pw::PickAim(aim, locked != nullptr, gSought.pawn != nullptr, gPlace.has_value());
    if (gPick == pw::AimPick::None) {
        return;
    }
    bool const onActor = gPick != pw::AimPick::Place;
    marker.active = 1;
    marker.ready = power.enabled && power.cooldown <= 0.0f ? 1 : 0;
    marker.discipline = discipline;
    marker.casts = gCasts;
    marker.onActor = onActor ? 1 : 0;
    marker.hidden = !onActor ? 0 : gPick == pw::AimPick::Locked ? (gTargetVisible ? 0 : 1) : (gSought.seen.visible ? 0 : 1);
    marker.icon = IconOf(power);
    engine::UnrealVector const at = gPick == pw::AimPick::Locked   ? Plus(gTargetAt, {0.0, 0.0, kChestUnits})
                                    : gPick == pw::AimPick::Sought ? Plus(gSought.seen.at, {0.0, 0.0, kChestUnits})
                                                                   : *gPlace;
    marker.target = engine::ToTracking(frame, at);
    marker.sizeDeg = onActor ? 6.0f : 4.0f;
    marker.lockedFor = gPick == pw::AimPick::Locked   ? static_cast<float>(gClock - gLock.since)
                       : gPick == pw::AimPick::Sought ? static_cast<float>(gClock - gSought.since)
                                                      : 0.0f;
    marker.cooldown = power.cooldown;
}

std::optional<double> WorldSeconds(ue3::Object const* actor) {
    ue3::Object* const world = actor != nullptr ? gFreezeWorldInfo.Read<ue3::Object*>(actor).value_or(nullptr) : nullptr;
    auto const t = world != nullptr ? gFreezeTimeSeconds.Read<float>(world) : std::nullopt;
    return t ? std::optional<double>(static_cast<double>(*t)) : std::nullopt;
}

// A cast began: the freeze's clock starts (test only).
void NoteCastForFreeze(ue3::Object const* controller, Power const& power) {
    if (gCastFreezeAt.empty()) {
        return;
    }
    if (auto const t = WorldSeconds(controller)) {
        gCastWorldS = *t;
        gCastFreezeNext = 0;
        gCastFreezePower = power.label;
    }
}

// The game paused at the next moment after the last cast (test only), as the console's `pause` does.
void TickCastFreeze(ue3::Object const* controller) {
    if (gCastWorldS < 0.0 || gCastFreezeNext >= gCastFreezeAt.size()) {
        return;
    }
    auto const now = WorldSeconds(controller);
    if (!now) {
        return;
    }
    double const elapsed = *now - gCastWorldS;
    if (elapsed < gCastFreezeAt[gCastFreezeNext]) {
        return;
    }
    std::string output;
    bool const ran = console_request::RunCommand("pause", &output);
    ++gCastFreezes;
    gLastCastFreezeS = elapsed;
    log::Info("power wheel: {}'s cast frozen at {:.3f} s for a snapshot (asked {:.3f}; the console's pause ran {})", gCastFreezePower, elapsed,
        gCastFreezeAt[gCastFreezeNext], ran);
    while (gCastFreezeNext < gCastFreezeAt.size() && elapsed >= gCastFreezeAt[gCastFreezeNext]) {
        ++gCastFreezeNext;
    }
}

// The game's own "cast this at that" (research/55 section 2): SetCurrentPower, AcquireActive(BioActivePower), then the
// running power's SetTargetActor and SetTargetLocation.
bool Cast(ue3::Object* controller, Power const& power, ue3::Object* target, std::optional<engine::UnrealVector> const& at) {
    ue3::Object* const input = PlayerInput(controller);
    ue3::Function* const fn = gActivatePowerFn.Get();
    if (input == nullptr || fn == nullptr) {
        gLastCast = std::string(power.info->name) + ": no BioPlayerInput.ActivatePower";
        return false;
    }
    ue3::Params parms(ue3::runtime::Get(), fn);
#if defined(MEVR_GAME_LE3)
    auto* const pawn = player::BioPawn(controller);
    auto const current = ReadyPower(controller, pawn);
    auto const frame = view_anchor::Current();
    // Each refusal named apart (a report of 2026-12-20 had only "the guard refused" for six Biotic Charges).
    char const* const refused = !current || current->object != power.object ? "not the power the game has ready"
                                : !current->enabled                         ? "the game has it disabled"
                                : current->cooldown > 0.0f                  ? "still cooling down"
                                : !frame                                    ? "no tracking frame"
                                : !CallBool(input, gIsCombatEnabledFn)      ? "combat is off here (IsCombatEnabled)"
                                                                            : nullptr;
    if (refused != nullptr) {
        gLastCast = std::format("{}: {}", power.info->name, refused);
        return false;
    }
    // CanUsePower may read the aim ActivatePower sets rather than its argument (ME3's Biotic Charge does): set it first.
    if (!le3_powers::SetAim(power.object, target, at ? ToVector(*at) : ue3::Vector{})) {
        gLastCast = std::string(power.info->name) + ": its aim fields are unavailable (m_oTargetToAimAt)";
        return false;
    }
    if (!le3_powers::CanUse(power.object, target)) {
        gLastCast = std::format("{}: the game's CanUsePower said no{}", power.info->name,
            ChargeLike(power.label) ? " (the Charge wants a hostile in sight from the camera, with room to land beside it)" : "");
        return false;
    }
    if (target != nullptr && !le3_powers::ValidTarget(power.object, target)) {
        gLastCast = "Native power does not accept this target";
        return false;
    }
    if (target == nullptr && power.info->aim != pw::Aim::None) {
        auto const origin = player::Location(pawn);
        auto const delta = origin && at ? Minus(*at, {origin->x, origin->y, origin->z}) : engine::UnrealVector{};
        // (`mevr powerwheel anyplace on`, the VFX audit: the game's own CanUsePower decides alone)
        if (!origin || !at || (!gAnyPlace && !le3_powers::LocationInRange(power.object, std::sqrt(Dot3(delta, delta))))) {
            gLastCast = "Power location is outside its native range";
            return false;
        }
    }
    auto const rotation = engine::ToRotation(engine::OrientationToWorld(*frame, frame->head.orientation).forward);
    if (!parms.Set("nmPower", power.name) || !parms.Set("oTarget", target) ||
        !parms.Set("vTargetLocation", at ? ToVector(*at) : ue3::Vector{}) ||
        !parms.Set("vOriginalCameraLocation", ToVector(frame->headWorld)) ||
        !parms.Set("rOriginalCameraRotation", ue3::Rotator{rotation.pitch, rotation.yaw, 0})) {
        gLastCast = "LE3 ActivatePower parameter contract unavailable";
        return false;
    }
#elif defined(MEVR_GAME_LE2)
    auto* const pawn = player::BioPawn(controller);
    if (pawn == nullptr || !CallBool(input, gIsCombatEnabledFn) || CallBool(pawn, gLe2BlockingAction) ||
        (target != nullptr && !ue3::runtime::IsAlive(target)) || !parms.Set("nmPower", power.name)) {
        gLastCast = std::string(power.info->name) + ": unavailable in the current game state";
        return false;
    }
    if (auto const view = view_anchor::Current()) {
        auto const rotation = engine::ToRotation(engine::OrientationToWorld(*view, view->head.orientation).forward);
        parms.Set("vOriginalCameraLocation", ToVector(view->headWorld));
        parms.Set("rOriginalCameraRotation", ue3::Rotator{rotation.pitch, rotation.yaw, 0});
    }
#else
    parms.Set("nmPower", power.name);
#endif
    if (target != nullptr) {
        parms.Set("oTarget", target);
    }
    if (at) {
        parms.Set("vTargetLocation", ToVector(*at));
    }
#if defined(MEVR_GAME_LE2)
    // ME2's Biotic Charge admits only the game's own selection target (SFXPowerScript_BioticCharge.CanStartPower reads
    // BioPlayerController.m_oPlayerSelection.m_oCurrentSelectionTarget, inside this call) and refused every hand-locked target
    // the selection hadn't picked: the lock's target is the selection for the call, the game's put back after (it chooses again
    // each tick). Wrapped in a POD __try/__finally so an unwind cannot leave the selection mutated.
    ue3::Object* const selection = target != nullptr ? gLe2Selection.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    ue3::Object** const selected = selection != nullptr ? gLe2SelectionTarget.In<ue3::Object*>(selection) : nullptr;
    ue3::Object* const gameSelected = selected != nullptr ? *selected : nullptr;
    bool const standIn = selected != nullptr && gameSelected != target;
    // The Charge's check may run a tick later; it says why it refused (game/BioticCharge).
    biotic_charge::BeforeCast(controller, target);
    auto const callWithStandIn = [](ue3::Object* inObj, ue3::Function* f, ue3::Params* p, ue3::Object* selObj,
        ue3::Object** selField, ue3::Object* tgt, ue3::Object* prev, bool doStandIn) -> bool {
        if (doStandIn) {
            *selField = tgt;
            write_journal::Wrote("PowerWheel.SelectionTarget", selField, sizeof(*selField));
        }
        bool called = false;
        __try {
            called = ue3::runtime::Call(inObj, f, *p) && p->ReturnBool().value_or(false);
        } __finally {
            if (doStandIn && ue3::runtime::IsAlive(selObj) && *selField == tgt) {
                *selField = (prev == nullptr || ue3::runtime::IsAlive(prev)) ? prev : nullptr;
                write_journal::Wrote("PowerWheel.SelectionTarget", selField, sizeof(*selField));
            }
        }
        return called;
    };
    bool ok = callWithStandIn(input, fn, &parms, selection, selected, target, gameSelected, standIn);
    std::string refusal = "the game refused it";
    // ActivatePower says yes when it took the request; the Charge's own check inside it can still refuse (Shepard's "no target").
    if (auto const verdict = biotic_charge::AfterCast(); ok && verdict && !verdict->empty()) {
        ok = false;
        refusal = "the game refused it: " + *verdict;
    }
#else
    bool ok = ue3::runtime::Call(input, fn, parms) && parms.ReturnBool().value_or(false);
    std::string refusal = "the game refused it";
#endif
    gLastCast = std::format("{} at {}{}: {}", power.info->name, target != nullptr ? NameOf(target) : std::string("no actor"),
        at ? std::format(" ({:.0f}, {:.0f}, {:.0f})", at->x, at->y, at->z) : std::string(),
#if defined(MEVR_GAME_LE3)
        ok ? "native request accepted (execution/release not yet observed)" : refusal);
#else
        ok ? "started" : refusal);
#endif
    if (ok) {
        NoteCastForFreeze(controller, power);
    }
    return ok;
}

void Refuse(Link const& link, std::string const& why) {
    ++gRefused;
    gLastCast = why;
    log::Info("power wheel: cast refused: {}", why);
    if (link.haptic != nullptr && gSettings.haptic > 0.0f) {
        link.haptic(0, 0.12f, gSettings.haptic * 0.5f);  // a long soft buzz: no
    }
}

// ---- The bolt from the hand (research/55 section 9, a prototype) ---------------------------------------------------------
// The player's powers fly nothing (section 8), but the enemies' versions of the same power do, each with its own projectile
// effect (TK_Throw_NPC's ThrowProjectile_VFX, SD_Warp_NPC's WarpProjectile_VFX...). At our push's cast that effect is
// spawned at the left hand (BioVisualEffect.CreateVFXOnPosition on the class's default object) and moved each tick to the
// target at the enemies' projectile speed (1300 units/s), then let go (SetLifeTime) on arrival: only a picture, the game's
// own release still decides the hit. The release's moment (BioPawn.ReleasePower on the player's pawn) is logged against it.
ue3::FieldRef gVfxAppearanceOf{"SFXGame.BioPower", "m_VFXAppearance"};
ue3::FieldRef gVfxProjectileOf{"SFXGame.BioPowerVFXAppearance", "vfxProjectileEffect"};
ue3::ClassRef gPowerClassForBolt{"SFXGame.BioPower"};
ue3::ClassRef gVisualEffectClass{"SFXGame.BioVisualEffect"};
ue3::FunctionRef gCreateVfxOnPositionFn{"SFXGame.BioVisualEffect.CreateVFXOnPosition"};
ue3::FunctionRef gVfxSetLifeTimeFn{"SFXGame.BioVisualEffect.SetLifeTime"};
ue3::FunctionRef gSetLocationFn{"Engine.Actor.SetLocation"};
ue3::FunctionRef gReleasePowerFn{"SFXGame.BioPawn.ReleasePower"};
// The flight takes as long as the game takes to release the power after the cast (learned per power from BioPawn.ReleasePower;
// Throw's measured 0.57 s at first), so the bolt lands as the game's effect does. `bolt speed <units/s>` (tests) flies at a
// fixed speed instead, slow enough to catch it in a snapshot.
constexpr double kDefaultReleaseS = 0.55;
double gBoltTestSpeed = 0.0;  // 0: timed to the release
std::map<std::string, double> gReleaseDelay;  // per power label, seconds from the cast to the release (smoothed)
constexpr std::uint64_t kClassDefaultFlag = 0x200;  // EObjectFlags: RF_ClassDefaultObject

struct Bolt {
    ue3::Object* effect = nullptr;
    std::string power;
    engine::UnrealVector from{};
    engine::UnrealVector to{};
    double startedAt = 0.0;
    double flightS = 0.0;
    bool arrived = false;
    std::string template_;
};
std::optional<Bolt> gBolt;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
bool gBoltOn = false;          // sequels use their native projectiles and effects
#else
bool gBoltOn = true;           // `mevr powerwheel bolt on|off` (a prototype)
#endif
std::string gPushCastPower;    // its power's label
double gPushCastAt = -100.0;
bool gReleasedSinceCast = false;  // BioPawn.ReleasePower seen since our last cast
bool gReleaseByMod = false;       // ...sent by the mod right now (a cast with the weapon away)   // our push's cast (gClock), for the release's timing
std::string gLastBolt = "none";
unsigned gBolts = 0;

ue3::Object* EffectDefaults() {
    static ue3::Kept cached;
    if (ue3::Object* const live = cached.Live()) {
        return live;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gVisualEffectClass.Get();
    for (std::int32_t i = 0, n = cls != nullptr ? r.ObjectCount() : 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.ClassOf(o) == cls && (r.FlagsOf(o) & kClassDefaultFlag) != 0) {
            cached = ue3::Kept(o);
            return o;
        }
    }
    return nullptr;
}

// The fallback where no enemy version is loaded (enemies' effects come with the level): the player's power's own particles, always
// loaded with it: the caster's charge (PlayerCrust: the biotics' Biotics_Charge_001) or else its release (the tech and self-cast
// powers' omni-tool prefabs). Only a template with a prefab (particle systems) can fly; `source` names it.
ue3::FieldRef gBoltPlayerCrust{"SFXGame.BioPowerVFXAppearance", "PlayerCrust"};
ue3::FieldRef gBoltRelease{"SFXGame.BioPowerVFXAppearance", "vfxReleaseEffect"};
ue3::FieldRef gBoltPrefab{"SFXGame.BioVFXTemplate", "oPrefab"};
ue3::Object* FallbackTemplate(ue3::Object* playerPower, std::string& source) {
    ue3::Object* const look = playerPower != nullptr ? gVfxAppearanceOf.Read<ue3::Object*>(playerPower).value_or(nullptr) : nullptr;
    if (look == nullptr) {
        return nullptr;
    }
    auto const withPrefab = [](ue3::Object* templ) {
        return templ != nullptr && gBoltPrefab.Read<ue3::Object*>(templ).value_or(nullptr) != nullptr ? templ : nullptr;
    };
    ue3::Object** const crust = gBoltPlayerCrust.In<ue3::Object*>(look);  // FPowerVFXData: the template first
    if (ue3::Object* const charge = withPrefab(crust != nullptr ? *crust : nullptr)) {
        source = "its own charge (no enemy version loaded)";
        return charge;
    }
    if (ue3::Object* const release = withPrefab(gBoltRelease.Read<ue3::Object*>(look).value_or(nullptr))) {
        source = "its own release effect (no enemy version loaded)";
        return release;
    }
    return nullptr;
}

// The projectile effect for the player's power `label`: its own if it has one, else an enemy version's (TK_Throw ->
// TK_Throw_NPC or TK_Throw_PLC...) among the loaded powers, else FallbackTemplate's. Null: nothing with particles.
ue3::Object* BoltTemplate(ue3::Object* playerPower, std::string const& label, std::string& source) {
    auto projectileOf = [](ue3::Object* power) -> ue3::Object* {
        ue3::Object* const look = power != nullptr ? gVfxAppearanceOf.Read<ue3::Object*>(power).value_or(nullptr) : nullptr;
        return look != nullptr ? gVfxProjectileOf.Read<ue3::Object*>(look).value_or(nullptr) : nullptr;
    };
    if (ue3::Object* const own = projectileOf(playerPower)) {
        source = "its own";
        return own;
    }
    ue3::Object* const fallback = FallbackTemplate(playerPower, source);
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gPowerClassForBolt.Get();
    for (std::int32_t i = 0, n = cls != nullptr ? r.ObjectCount() : 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || o == playerPower || !r.IsAlive(o) || !r.IsA(o, cls)) {
            continue;
        }
        std::string const other = ue3::runtime::NameText(gPowerName.Read<ue3::Name>(o).value_or(ue3::Name{}));
        if (other.size() > label.size() && other.compare(0, label.size(), label) == 0 && other[label.size()] == '_') {
            if (ue3::Object* const templ = projectileOf(o)) {
                source = other + " on " + NameOf(r.OuterOf(o));
                return templ;
            }
        }
    }
    return fallback;  // null if the power has nothing with particles either
}

bool SetActorLocation(ue3::Object* actor, engine::UnrealVector const& where) {
    ue3::Function* const fn = gSetLocationFn.Get();
    if (actor == nullptr || fn == nullptr) {
        return false;
    }
    ue3::Params parms(ue3::runtime::Get(), fn);
    parms.Set("NewLocation", ToVector(where));
    ue3::runtime::Call(actor, fn, parms);  // an opcode native: through runtime::Call (gotchas/process-event-skips-opcode-natives)
    return parms.ReturnBool().value_or(false);
}

void EndBolt(float fadeS) {
    if (gBolt && gBolt->effect != nullptr && ue3::runtime::IsAlive(gBolt->effect) && gVfxSetLifeTimeFn.Get() != nullptr) {
        ue3::Params p(ue3::runtime::Get(), gVfxSetLifeTimeFn.Get());
        p.Set("fLife", fadeS);
        ue3::runtime::Call(gBolt->effect, gVfxSetLifeTimeFn.Get(), p);
    }
    gBolt.reset();
}

void StartBolt(Power const& power, engine::UnrealVector const& from, engine::UnrealVector const& to) {
    gPushCastAt = gClock;
    gPushCastPower = power.label;
    EndBolt(0.2f);
    std::string source;
    ue3::Object* const templ = BoltTemplate(power.object, power.label, source);
    ue3::Object* const defaults = EffectDefaults();
    if (templ == nullptr || defaults == nullptr || gCreateVfxOnPositionFn.Get() == nullptr) {
        gLastBolt = std::format("{}: no bolt ({})", power.label, templ == nullptr ? "no enemy version loaded and no particles of its own"
                                                                                  : "BioVisualEffect not found");
        log::Info("power wheel: {}", gLastBolt);
        return;
    }
    engine::UnrealVector const d = Minus(to, from);
    double const length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    constexpr double kToUnreal = 32768.0 / 3.14159265358979323846;
    ue3::Rotator const facing{static_cast<std::int32_t>(std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y)) * kToUnreal),
        static_cast<std::int32_t>(std::atan2(d.y, d.x) * kToUnreal), 0};
    auto const learned = gReleaseDelay.find(power.label);
    double const flight = gBoltTestSpeed > 0.0 ? std::clamp(length / gBoltTestSpeed, 0.15, 10.0)
                                               : std::clamp(learned != gReleaseDelay.end() ? learned->second : kDefaultReleaseS, 0.15, 3.0);
    ue3::Params p(ue3::runtime::Get(), gCreateVfxOnPositionFn.Get());
    bool const set = p.Set("a_pTemplate", templ) && p.Set("vPosition", ToVector(from)) && p.Set("rOrientation", facing) &&
        p.Set("fLifeTime", static_cast<float>(flight + 2.0)) && p.SetBool("bUseVFXPool", false);
    if (!set || !ue3::runtime::Call(defaults, gCreateVfxOnPositionFn.Get(), p)) {
        gLastBolt = power.label + ": CreateVFXOnPosition failed";
        log::Warn("power wheel: {}", gLastBolt);
        return;
    }
    ue3::Object* const effect = p.Return<ue3::Object*>().value_or(nullptr);
    if (effect == nullptr) {
        gLastBolt = power.label + ": CreateVFXOnPosition gave no effect";
        log::Warn("power wheel: {}", gLastBolt);
        return;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    std::string const full = r.FullName(templ);
    gBolt = Bolt{effect, power.label, from, to, gClock, flight, false, full.substr(full.find(' ') + 1)};
    ++gBolts;
    gLastBolt = std::format("{}: {} from {} ({}), {:.1f} m in {:.2f} s", power.label, gBolt->template_, source, NameOf(effect),
        length / engine::kUnitsPerMeter, flight);
    log::Info("power wheel: bolt {}", gLastBolt);
}

// Each accepted cast of an aimed power: the power VFX's bolt (game/PowerVfx, research/86 section 10.7) on every game, and on ME1
// the prototype's enemy-effect bolt while that feed is off. The release's timing is learned from it either way.
void CastBolt(Power const& power, engine::UnrealVector const& from, engine::UnrealVector const& to, ue3::Object* target,
    power_arc::Plan const* way = nullptr) {
    gPushCastAt = gClock;
    gPushCastPower = power.label;
    power_vfx::BoltCast cast;
    cast.power = power.info != nullptr ? power.info->name : "";
    cast.target = target;
    cast.at[0] = to.x, cast.at[1] = to.y, cast.at[2] = to.z;
    cast.from[0] = from.x, cast.from[1] = from.y, cast.from[2] = from.z;
    auto const learned = gReleaseDelay.find(power.label);
    cast.releaseS = learned != gReleaseDelay.end() ? learned->second : -1.0;
    if (way != nullptr && way->found && way->arc.curved()) {
        cast.curved = true;
        cast.bend[0] = way->arc.control.x, cast.bend[1] = way->arc.control.y, cast.bend[2] = way->arc.control.z;
    }
    power_vfx::NoteBoltCast(cast);
    if (gBoltOn && !power_vfx::BoltFeedOn()) {
        StartBolt(power, from, to);
    }
}

void TickBolt() {
    if (!gBolt) {
        return;
    }
    if (gBolt->effect == nullptr || !ue3::runtime::IsAlive(gBolt->effect)) {
        gBolt.reset();
        return;
    }
    double const t = std::min(1.0, (gClock - gBolt->startedAt) / gBolt->flightS);
    engine::UnrealVector const at = Plus(gBolt->from, Scaled(Minus(gBolt->to, gBolt->from), t));
    SetActorLocation(gBolt->effect, at);
    if (t >= 1.0 && !gBolt->arrived) {
        gBolt->arrived = true;
        log::Info("power wheel: the {} bolt arrived {:.2f} s after the cast", gBolt->power, gClock - gBolt->startedAt);
        EndBolt(0.25f);
    }
}

// BioPawn.ReleasePower (the casting animation's notify, ProcessEvent from native code): when the game's power actually goes off.
[[maybe_unused]] void OnReleasePower(ue3::Object* pawn, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    ue3::Object* const controller = player::Controller();
    if (controller == nullptr || pawn != player::BioPawn(controller) || gClock - gPushCastAt > 6.0) {
        return;
    }
    if (!gPushCastPower.empty()) {
        double& d = gReleaseDelay[gPushCastPower];
        d = d > 0.0 ? 0.5 * d + 0.5 * (gClock - gPushCastAt) : gClock - gPushCastAt;
        gPushCastPower.clear();  // only the first release after a cast
        power_vfx::NoteBoltRelease();  // the power VFX's bolt arrives now (research/86 section 10.7)
        if (gBioReleaseFor != bio::Gesture::None && gClock - gBioCastAt < 3.0) {
            gBioReleased = gBioReleaseFor;  // the biotic hand's release thump (research/88 section 13)
        }
        gBioReleaseFor = bio::Gesture::None;
    }
    gReleasedSinceCast = true;
    log::Info("power wheel: {} released the power {:.2f} s after our cast{}", gReleaseByMod ? "the mod (the weapon is away)" : "the game",
        gClock - gPushCastAt,
        gBolt ? std::format(" (the bolt is {:.0f}% of the way)", 100.0 * std::min(1.0, (gClock - gBolt->startedAt) / gBolt->flightS))
              : std::string());
}

// A cast with the weapon away (measured 2026-11-05, research/55 section 9): the game accepts it and starts the cooldown, but
// its release is the casting animation's notify (BioPawn.ReleasePower), which the weapon-away animation never sends: the power
// was spent for nothing. ME1 itself never casts with the weapon away (the mapped power and the wheel draw it first). So after
// such a cast the mod sends that event itself, at the delay a release takes with the weapon out, unless the game did.
ue3::FunctionRef gInCombatStateFn{"SFXGame.BioPawn.IsInCombatActionState"};
bool gUnarmedRelease = true;   // `mevr powerwheel unarmed on|off` (tests)
double gUnarmedReleaseAt = -1.0;
ue3::Kept gUnarmedPawn;

bool WeaponOut(ue3::Object* pawn) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return pawn != nullptr && weapon::HeldObject() != nullptr;
#else
    ue3::Function* const fn = gInCombatStateFn.Get();
    if (pawn == nullptr || fn == nullptr) {
        return true;  // unknown: leave it to the game
    }
    ue3::Params parms(ue3::runtime::Get(), fn);
    ue3::runtime::Call(pawn, fn, parms);
    return parms.ReturnBool().value_or(true);
#endif
}

// ...and its finish (research/19 section 14, 2026-11-26): a finished BioActivePower stays the behaviour's modal active while
// any of its animation flags (m_bPlayCastingAnimation ... m_bBlendOutPowerAnimations, +0x11C mask 0x3F0) is set: its update
// (vtable slot 0x2E0, exe+0xBF11A0) waits for the casting animation to clear them, at most a fixed 3 s, then clears them
// itself and lets the behaviour drop it. With the weapon away no casting animation plays, so the pawn stayed busy 3.6-3.7 s
// after every such cast (no draw, no switch: the owner's grabs that drew nothing). Once the power is finished the mod clears
// them, as the update does when its 3 s run out.
ue3::FieldRef gModalActiveField{"SFXGame.BioActorBehavior", "m_oCurrentModalActive"};
ue3::ClassRef gActivePowerClass{"SFXGame.BioActivePower"};
ue3::FieldRef gPowerStateField{"SFXGame.BioActivePower", "m_ePowerState"};
ue3::FieldRef gPowerAnimFlags[] = {
    ue3::FieldRef{"SFXGame.BioActivePower", "m_bPlayCastingAnimation"},
    ue3::FieldRef{"SFXGame.BioActivePower", "m_bPlayReleaseAnimation"},
    ue3::FieldRef{"SFXGame.BioActivePower", "m_bPlayUsingAnimation"},
    ue3::FieldRef{"SFXGame.BioActivePower", "m_bCancelAnimations"},
    ue3::FieldRef{"SFXGame.BioActivePower", "m_bBlendInPowerAnimations"},
    ue3::FieldRef{"SFXGame.BioActivePower", "m_bBlendOutPowerAnimations"},
};
constexpr std::uint8_t kPowerFinished = 4;  // EBioPowerState BIO_POWER_FINISHED
constexpr double kUnarmedFinishWatchS = 6.0;
bool gUnarmedFinish = true;          // `mevr powerwheel unarmed finish on|off` (tests: the game's own 3 s wait)
double gUnarmedCastAt = -1.0;
double gUnarmedWatchUntil = -1.0;
unsigned gUnarmedFinishes = 0;       // casts whose finish the mod ended early

void TickUnarmedFinish() {
    if (gUnarmedWatchUntil < 0.0) {
        return;
    }
    if (gClock > gUnarmedWatchUntil) {
        log::Info("power wheel: the weapon-away cast's power never showed as finished within {:.0f} s (left to the game)",
            kUnarmedFinishWatchS);
        gUnarmedWatchUntil = -1.0;
        return;
    }
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    if (pawn == nullptr || pawn != gUnarmedPawn.Live()) {
        gUnarmedWatchUntil = -1.0;
        return;
    }
    if (WeaponOut(pawn)) {
        gUnarmedWatchUntil = -1.0;  // drawn after all: the gun's own animation clears the flags
        return;
    }
    ue3::Object* const behavior = gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr);
    ue3::Object* const active = behavior != nullptr ? gModalActiveField.Read<ue3::Object*>(behavior).value_or(nullptr) : nullptr;
    if (active == nullptr || !ue3::runtime::IsAlive(active) || !ue3::IsA(active, gActivePowerClass)) {
        if (gClock - gUnarmedCastAt > 0.2) {
            gUnarmedWatchUntil = -1.0;  // the power's action is over already
        }
        return;
    }
    if (gPowerStateField.Read<std::uint8_t>(active).value_or(0) != kPowerFinished) {
        return;
    }
    int cleared = 0;
    int unread = 0;
    for (ue3::FieldRef& flag : gPowerAnimFlags) {
        std::optional<bool> const set = flag.ReadBool(active);
        if (!set) {
            ++unread;
        } else if (*set && flag.WriteBool(active, false)) {
            ++cleared;
        }
    }
    gUnarmedWatchUntil = -1.0;
    if (cleared > 0) {
        ++gUnarmedFinishes;
    }
    log::Info("power wheel: the weapon-away cast's power finished {:.2f} s after the cast: {} of its animation flags cleared{} "
              "(no casting animation plays with the weapon away; the game would keep the pawn busy 3 s more)",
        gClock - gUnarmedCastAt, cleared, unread > 0 ? std::format(", {} not found", unread) : std::string());
}

void CallReleasePowerByMod(ue3::Object* pawn, ue3::Function* fn, ue3::Params* parms) {
    gReleaseByMod = true;
    __try {
        ue3::runtime::Call(pawn, fn, *parms);  // the casting animation's notify, as the game sends it
    } __finally {
        gReleaseByMod = false;
    }
}

void TickUnarmedRelease() {
    TickUnarmedFinish();
    if (gUnarmedReleaseAt < 0.0 || gClock < gUnarmedReleaseAt) {
        return;
    }
    gUnarmedReleaseAt = -1.0;
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    if (gReleasedSinceCast || pawn == nullptr || pawn != gUnarmedPawn.Live() || gReleasePowerFn.Get() == nullptr) {
        return;
    }
    ue3::Params parms(ue3::runtime::Get(), gReleasePowerFn.Get());
    CallReleasePowerByMod(pawn, gReleasePowerFn.Get(), &parms);
}

// ---- Self-cast gestures and the omni-tool (research/55 section 10) --------------------------------------------------------
pw::SelfCastSettings gSelfSettings;
pw::SelfCastState gSelfCast;
pw::SelfView gSelfView;
pw::ConfirmationState gConfirmation;
pw::SelfView gConfirmed;
std::string gSelfPower;
pw::SelfGesture gSelfPowerGesture = pw::SelfGesture::None;
float gSelfProgress = 0.0f;         // the gesture's dwell, 0..1 (the hand is in place)
std::string gSelfReadyWhy;          // the gesture target shown or why hidden, as last logged
bool gConsoleSelfCast = false;      // `mevr powerwheel selfcast` (tests)
std::string gLastCastPower;
bool gLastCastUsesOmniTool = false;
bool gOmniAiming = false;           // this tick: a power that uses the omni-tool is being aimed or gestured
std::map<std::string, bool> gUsesOmniTool;
ue3::FieldRef gOmniLook{"SFXGame.BioPower", "m_VFXAppearance"};
ue3::FieldRef gOmniCrust{"SFXGame.BioPowerVFXAppearance", "PlayerCrust"};
ue3::FieldRef gOmniRelease{"SFXGame.BioPowerVFXAppearance", "vfxReleaseEffect"};

// A power that shows the omni-tool: a tech power, or one whose own effects are the omni-tool's (the game's appearance: Shield
// Boost, Unity, Immunity, Adrenaline Burst carry BIOG_V_T_Omni_Tool_Z's prefabs). Left-hand casts wear the gauntlet then.
bool UsesOmniTool(Power const& power) {
    if (auto const known = gUsesOmniTool.find(power.label); known != gUsesOmniTool.end()) {
        return known->second;
    }
    bool uses = power.info != nullptr && power.info->discipline == 1;
    ue3::Object* const look = power.object != nullptr ? gOmniLook.Read<ue3::Object*>(power.object).value_or(nullptr) : nullptr;
    if (!uses && look != nullptr) {
        ue3::Reflection& r = ue3::runtime::Get();
        ue3::Object** const crust = gOmniCrust.In<ue3::Object*>(look);
        for (ue3::Object* const templ : {crust != nullptr ? *crust : nullptr, gOmniRelease.Read<ue3::Object*>(look).value_or(nullptr)}) {
            if (templ != nullptr && r.FullName(templ).find("Omni_Tool") != std::string::npos) {
                uses = true;
            }
        }
    }
    gUsesOmniTool[power.label] = uses;
    return uses;
}

// After a cast of ours (the push or a self-cast gesture): its time for the release, and the release itself with the weapon away.
void AfterCast(Power const& power, ue3::Object* pawn) {
    gPushCastAt = gClock;
    gReleasedSinceCast = false;
    gPushCastPower = power.label;
    gLastCastPower = power.label;
    gLastCastUsesOmniTool = UsesOmniTool(power);
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    (void)pawn;  // the native cast owns release and animation
#else
    if (gUnarmedRelease && !WeaponOut(pawn)) {
        auto const learned = gReleaseDelay.find(power.label);
        gUnarmedReleaseAt = gClock + (learned != gReleaseDelay.end() ? learned->second : kDefaultReleaseS);
        gUnarmedPawn = ue3::Kept(pawn);
        gUnarmedCastAt = gClock;
        gUnarmedWatchUntil = gUnarmedFinish ? gClock + kUnarmedFinishWatchS : -1.0;
    }
#endif
}

// `buzz` false: the cast is counted, its feel is the caller's (the biotics' commit, core/vr/BioticHaptics).
void CastFeedback(Link const& link, bool ok, bool buzz = true) {
    if (ok) {
        ++gCastCount;
        ++gCasts;
        if (buzz && link.haptic != nullptr && gSettings.haptic > 0.0f) {
            link.haptic(0, 0.08f, std::min(1.0f, gSettings.haptic * 2.0f));
        }
    } else if (link.haptic != nullptr && gSettings.haptic > 0.0f) {
        link.haptic(0, 0.12f, gSettings.haptic * 0.5f);
    }
}

void LogGesture(pw::GestureAttempt const& attempt, std::string const& power, pw::SelfGesture gesture, std::string const& outcome) {
    pw::PowerInfo const* const info = pw::FindPower(power.c_str());
    log::Info("power wheel: gesture attempt: {} ({}) closest {:.3f} m, entry {:.2f} m/s, open {}, gun drawn {}: {}",
        info != nullptr ? std::format("{} [{}]", info->name, power) : power,
        pw::Name(gesture), attempt.closestM, attempt.entrySpeedMS, attempt.open, attempt.gunDrawn, outcome);
}

void ConfirmGesture(Link const& link, bool ok, std::string const& reason) {
    pw::BeginConfirmation(gConfirmation, ok ? pw::Confirmation::Success : pw::Confirmation::Refused, gClock);
    gConfirmed = gSelfView;
    gConfirmed.confirmation = gConfirmation.kind;
    std::snprintf(gConfirmed.reason, sizeof(gConfirmed.reason), "%s", reason.c_str());
    pw::ConfirmationStep const beat = pw::StepConfirmation(gConfirmation, gClock);
    if (link.haptic != nullptr && gSettings.haptic > 0.0f) {
        for (int hand : {0, 1}) { // Host/HalcyonBridge: 0 left, 1 right
            link.haptic(hand, beat.seconds, std::min(1.0f, beat.strength * gSettings.haptic));
        }
    }
}

void TickConfirmation(Link const& link, vr::controllers::State const& controllers) {
    pw::ConfirmationStep const confirmation = pw::StepConfirmation(gConfirmation, gClock);
    if (confirmation.visible) {
        gSelfView.confirmation = gConfirmed.confirmation;
        gSelfView.confirmationFor = confirmation.age;
        gSelfView.target = gConfirmed.target;
        gSelfView.hand = controllers.active && controllers.left.gripValid ? controllers.left.grip.position : gConfirmed.hand;
        std::snprintf(gSelfView.name, sizeof(gSelfView.name), "%s", gConfirmed.name);
        std::snprintf(gSelfView.reason, sizeof(gSelfView.reason), "%s", gConfirmed.reason);
    }
    if (confirmation.beat && link.haptic != nullptr && gSettings.haptic > 0.0f) {
        for (int hand : {0, 1}) {
            link.haptic(hand, confirmation.seconds, std::min(1.0f, confirmation.strength * gSettings.haptic));
        }
    }
}

// The biotic hand's haptics on the left controller (core/vr/BioticHaptics), at the [PowerWheel] haptic strength (its cues are
// made for the default 0.35).
void PlayBioFeel(Link const& link, bh::Input const& in) {
    if (!gBioHapticsOn || gSettings.haptic <= 0.0f) {
        return;
    }
    bh::Output const out = bh::Step(gBioFeel, in);
    float const scale = gSettings.haptic / pw::Settings{}.haptic;
    if (out.continuous && link.hapticContinuous != nullptr) {
        float const amplitude = std::clamp(out.amplitude * scale, 0.0f, 1.0f);
        link.hapticContinuous(0, amplitude, out.frequency, amplitude > 0.0f ? 0.15f : 0.0f);  // asked again each tick
    }
    if (out.pulse) {
        float const amplitude = std::clamp(out.beat.amplitude * scale, 0.0f, 1.0f);
        if (link.hapticHz != nullptr) {
            link.hapticHz(0, out.beat.seconds, amplitude, out.beat.frequency);
        } else if (link.haptic != nullptr) {
            link.haptic(0, out.beat.seconds, amplitude);
        }
    }
}

// The Biotics tile's casts (research/88): the lock as the push's, the four gestures of core/vr/BioticGestures, each casting its
// assigned power through the same Cast as the push.
void TickBiotics(Link const& link, vr::host_view::State const& view, vr::controllers::State const& controllers, ue3::Object* controller,
    ue3::Object* pawn, bool onFoot) {
    pw::LockSettings const& s = gLockSettings;
    pw::LockView marker;
    auto publish = [&]() {
        if (link.publishLock != nullptr) {
            link.publishLock(&marker);
        }
    };
    gSeen.clear();
    gPlace.reset();
    gPick = pw::AimPick::None;
    gOmniAiming = false;
    gSelfView = {};
    bool const pushAsked = gConsolePush;
    gConsolePush = false;
    bio::Gesture const asked = gConsoleBiotic;
    gConsoleBiotic = bio::Gesture::None;
    auto still = [&](char const* why) {
        bio::Input lost;
        lost.time = gClock;
        bio::StepGestures(gBioState, lost, gBioSettings);  // no motion carries over the gap
        bh::Input quiet;
        quiet.time = gClock;
        quiet.stop = true;
        PlayBioFeel(link, quiet);
        gLockWhy = why;
        gLock = {};
        gTarget = {};
        ClearSought(why);
        publish();
    };
    if (!KindOn(gBioKind)) {
        gBiotics = false;
        log::Info("power wheel: {} by gesture ended ({} = 0)", bio::KindName(gBioKind), gBioKind == bio::Kind::Tech ? "tech" : "biotics");
        still(gBioKind == bio::Kind::Tech ? "tech off" : "biotics off");
        return;
    }
    if (controller == nullptr || pawn == nullptr) {
        still("no player");
        return;
    }
    std::string const mappedNow = MappedPower(controller);
    if (pawn != gBioPawn.Live() || mappedNow.empty() || mappedNow == "None") {
        // A load, a new pawn or power manager: the tile again for it (the sequels' selection starts empty then).
        Power tile;
        tile.info = TileInfo(gBioKind);
        tile.label = TileLabel(gBioKind);
        Equip(controller, tile);
        if (!gBiotics || gBioMapped.empty() || gBioMapped == "None") {
            gBiotics = false;
            log::Info("power wheel: {} by gesture ended ({})", bio::KindName(gBioKind), gBioMapped.empty() || gBioMapped == "None"
                ? "the game's mapping couldn't hold the push's power" : "the new pawn has none of the powers");
            still("gestures: nothing assigned");
            return;
        }
    }
    if (std::string const mapped = MappedPower(controller); mapped != gBioMapped) {
        // Another power mapped by the game's own wheel (ME1's R3 hold) or by a route of the game's: the player chose it.
        gBiotics = false;
        log::Info("power wheel: {} by gesture ended (the game's mapped power is now {}, was {})", bio::KindName(gBioKind),
            mapped.empty() ? "none" : mapped, gBioMapped);
        still("gestures ended");
        return;
    }
    if (gClock - gBioReadAt >= 0.1) {
        gBioPowers = AssignBiotics(ReadRoster(pawn, false), gBioKind);
        gBioReadAt = gClock;
    }
    // Which arm (core/vr/ArmOverlay Choose; the owner, 2026-12-02): the new design (game/ArmFxProbe draws the shell's emblems and
    // strands) the whole time the tile is equipped and Shepard is on foot with the left hand tracked, whatever the lock is doing
    // (the wheel open, the gun in both hands); none with no tile (this function isn't reached: the arm as it is). The first overlay's
    // badges and energy below, by the gaze, where chosen or where no shell fits what Shepard wears.
    gArmChoice = arm::Choose(gArmEmblemsOverride.value_or(gArmEmblems), gArmEnergyOverride.value_or(gArmEnergy), arm_fx_probe::PlayerArmReady());
    if (gArmOn && onFoot && controllers.active && controllers.left.gripValid) {
        gArmShellLayers = static_cast<std::uint8_t>((gArmChoice.shellEmblems ? vr::vfx::kSkinBands : 0u) |
                                                    (gArmChoice.shellEnergy ? vr::vfx::kSkinSwirl : 0u));
    }
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    bool const hand = controllers.active && controllers.left.aimValid;
    char const* why = nullptr;
    if (!s.on) {
        why = "off (lock = 0)";
    } else if (!onFoot) {
        why = "not on foot";
    } else if (!frame || !view.valid) {
        why = "no head-tracked world view";
    } else if (!hand && !gAimHead) {
        why = "the left controller isn't tracked";
    } else if (gMachine.open || gHeldAfter) {
        why = "the wheel has the left hand";
    } else if (support_grip::Held()) {
        why = "the left hand holds the gun";
    } else if (squad_weapons::IsOpen()) {
        why = "the squad's weapon wheel is open";
    }
    if (why != nullptr) {
        still(why);
        return;
    }
    gLockWhy = gBioKind == bio::Kind::Tech ? "ready (tech by gesture)" : "ready (biotics by gesture)";
    // The power the lock aims for: the push's, else the lift's or the pull's (one that aims).
    Power const* targeted = nullptr;
    for (bio::Gesture const g : {bio::Gesture::Push, bio::Gesture::Lift, bio::Gesture::Pull, bio::Gesture::Slam, bio::Gesture::FistPush,
             bio::Gesture::FistLift, bio::Gesture::FistPull, bio::Gesture::FistSlam}) {
        auto const& p = gBioPowers[static_cast<std::size_t>(bio::Index(g))];
        if (targeted == nullptr && p && p->info->aim != pw::Aim::None) targeted = &*p;
    }
    XrPosef const aim = hand ? LeftTargetingPose(controllers) : view.head;
    XrVector3f const forwardFlat = HeadForwardFlat(view.head.orientation);
    float const reach = (aim.position.x - view.head.position.x) * forwardFlat.x + (aim.position.z - view.head.position.z) * forwardFlat.z;
    bool const raised = !hand || reach >= s.reachM;
    double const upm = frame->unitsPerMeter > 0.0 ? frame->unitsPerMeter : engine::kUnitsPerMeter;
    engine::UnrealVector const origin = engine::ToWorld(*frame, aim.position);
    engine::UnrealVector const direction = engine::OrientationToWorld(*frame, aim.orientation).forward;
    engine::UnrealVector const eye = engine::ToWorld(*frame, view.head.position);
    engine::UnrealVector const gaze = engine::OrientationToWorld(*frame, view.head.orientation).forward;
    // The scan runs with the arm in too: the lift starts low, where only the gaze can resolve the target.
    if (targeted != nullptr) {
        Scan(pawn, origin, direction, eye, gaze, upm, s, targeted->object);
    }
    std::vector<pw::LockCandidate> candidates;
    for (Seen const& seen : gSeen) {
        candidates.push_back({reinterpret_cast<std::uint64_t>(seen.pawn), seen.angleDeg, seen.gazeDeg, seen.distanceM, seen.visible, seen.gunDeg});
    }
    if (raised) {
        gRaisedAt = gClock;
    }
    ue3::Object* const prevTarget = gTarget.Live();
    bool const windUp = hand && !raised && prevTarget != nullptr && gClock - gRaisedAt <= kWindUpS;
    std::uint64_t const id = windUp ? reinterpret_cast<std::uint64_t>(prevTarget) : pw::UpdateLock(gLock, candidates, gClock, s);
    ue3::Object* target = windUp ? prevTarget : nullptr;
    for (Seen const& seen : gSeen) {
        if (reinterpret_cast<std::uint64_t>(seen.pawn) == id) {
            target = seen.pawn;
            gTargetAt = seen.at;
            gTargetVisible = seen.visible;
            if (target != prevTarget) {
                ++gLocks;
                log::Info("power wheel: {} locked on {} ({:.1f} m, {:.1f} deg from the left hand's ray, {:.1f} from the gaze, {}; {})",
                    bio::KindName(gBioKind), NameOf(target), seen.distanceM, seen.angleDeg, seen.gazeDeg, GunText(seen), LockWhy());
                if (link.haptic != nullptr && gSettings.haptic > 0.0f) {
                    link.haptic(0, 0.02f, gSettings.haptic);
                }
            }
        }
    }
    gTarget = ue3::Kept(target);
    ue3::Object* const locked = target;
    // Enemy first (research/86 section 10.11): with nothing locked, the hostile a gesture would seek, kept current for the marker.
    // The gestures that don't point the hand (lift, pull, slam) seek by the gaze too, so all of them do: one target for the marker.
    engine::UnrealVector const boltFrom = Plus(origin, Scaled(direction, 0.06 * upm));
    UpdateSought(pawn, boltFrom, direction, true, targeted != nullptr, locked != nullptr, false);
    auto landing = [&]() {
        // Where a place power lands: along the hand's ray with the arm out, else along the gaze.
        return raised ? Land(pawn, origin, direction, s.rangeM * upm) : Land(pawn, eye, gaze, s.rangeM * upm);
    };
    if (target == nullptr && gSought.pawn == nullptr && targeted != nullptr) {
        gPlace = landing();
    }

    // The push: StepPush as for any equipped power. The grip doesn't stop it here: the core tells the open push from the
    // fist's punch by the grip through the motion, and both need the trigger.
    bool pushed = pushAsked;
    if (hand) {
        XrVector3f const along = RotateXr(controllers.left.aim.orientation, {0.0f, 0.0f, -1.0f});
        pushed = pw::StepPush(gPush, gClock, controllers.left.aim.position, along, s, raised) || pushed;
    }
    bio::Input in;
    in.time = gClock;
    in.tracked = controllers.active && controllers.left.gripValid;
    in.hand = controllers.left.grip;
    in.head = view.head;
    in.grip = controllers.left.squeeze;
    in.focus = gBioTriggerOwned;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    bool const grenade = false;  // the sequels' reserved left chest holds the squeeze for nothing: the shield may take it
#else
    bool const grenade = throwables::ClaimedLeft();  // ME1's grenade at the left chest comes first
#endif
    in.gripFree = !grenade && !vent::ClaimedLeft() && !voice::ClaimedLeft() && !support_grip::Held();
    in.pushFired = pushed;
    in.pushProgress = hand ? gPush.progress : 0.0f;
    in.live = 0;
    for (int g = 0; g < bio::kGestures; ++g) {
        if (gBioPowers[static_cast<std::size_t>(g)]) in.live = static_cast<std::uint16_t>(in.live | (1u << g));
    }
    bio::Step const step = bio::StepGestures(gBioState, in, gBioSettings);
    // A motion with nothing on it is still answered ("Nothing assigned" below) but spent nothing in the detector.
    bio::Gesture const fired = asked != bio::Gesture::None ? asked : step.fired != bio::Gesture::None ? step.fired : step.unassigned;
    if (step.unfocused != bio::Gesture::None && gClock - gBioUnfocusedAt > 2.0) {
        gBioUnfocusedAt = gClock;
        log::Info("power wheel: {}: a {} without the left trigger held: not cast (hold it as the motion begins; let go no "
                  "sooner than {:.2f} s before it's recognized, bioticFocusGraceS; bioticTrigger = 0 casts without)",
            bio::KindName(gBioKind), bio::Name(step.unfocused), gBioSettings.focusGraceS);
    }
    if (step.graced && step.fired != bio::Gesture::None) {
        ++gBioGraced;
        log::Info("power wheel: {}: the {} counted though the {} was let go {:.2f} s before it was recognized (the grace, "
                  "bioticFocusGraceS {:.2f})", bio::KindName(gBioKind), bio::Name(step.fired), bio::IsFist(step.fired) && in.focus ? "fist" : "trigger",
            step.releasedS, gBioSettings.focusGraceS);
    }
    // The hand's feel this tick (research/88 section 13), sent at the end once the cast's outcome is known.
    bh::Input feel;
    feel.time = gClock;
    feel.focusTaken = gBioFocusTaken;
    gBioFocusTaken = false;
    if (bool const fist = in.focus && in.grip > 0.6f && in.gripFree; fist && !gBioFistHeld) {
        feel.fistClosed = true;
        gBioFistHeld = true;
    } else if (gBioFistHeld && (!in.focus || in.grip < 0.3f || !in.gripFree)) {
        gBioFistHeld = false;
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (std::uint64_t const spawns = power_vfx::PlayerProjectileSpawns(); spawns != gBioSpawnsSeen) {
        gBioSpawnsSeen = spawns;  // the game's projectile left the hand
        if (gBioReleaseFor != bio::Gesture::None && gClock - gBioCastAt < 2.0) {
            feel.released = gBioReleaseFor;
        }
        gBioReleaseFor = bio::Gesture::None;
    }
#else
    feel.released = gBioReleased;
    gBioReleased = bio::Gesture::None;
#endif
    if (step.building != bio::Gesture::None) {
        // The wind-up only for a gesture whose power would cast now: assigned, available, ready, with a target where it needs one.
        auto const& slot = gBioPowers[static_cast<std::size_t>(bio::Index(step.building))];
        bool const ready = slot && slot->enabled && slot->cooldown <= 0.0f &&
                           (slot->info->aim != pw::Aim::Target || gTarget.Live() != nullptr || gSought.pawn != nullptr);
        if (ready) {
            feel.building = step.building;
            feel.progress = step.progress;
        }
    }
    // A near miss (wound up past half, then nothing cast) is logged: the thresholds' tuning (research/88 section 13).
    if (feel.building != bio::Gesture::None && (feel.building == gBioWound || gBioWound == bio::Gesture::None)) {
        gBioWound = feel.building;
        gBioWoundPeak = std::max(gBioWoundPeak, feel.progress);
    } else if (gBioWound != bio::Gesture::None) {
        if (fired == bio::Gesture::None && gBioWoundPeak >= 0.5f) {
            ++gBioNearMisses;
            if (gClock - gBioWoundLoggedAt > 1.0) {
                gBioWoundLoggedAt = gClock;
                log::Info("power wheel: {}: a {} wound up to {:.0f}% of its thresholds and stopped: not cast", bio::KindName(gBioKind), bio::Name(gBioWound),
                    gBioWoundPeak * 100.0f);
            }
        }
        gBioWound = feel.building;
        gBioWoundPeak = feel.progress;
    }
    if (step.refused != bio::Gesture::None) {
        log::Info("power wheel: {}: a {} held back (another cast {:.2f} s ago: the cooldown, or the arm's return after a {})",
            bio::KindName(gBioKind), bio::Name(step.refused), gClock - gBioState.lastCast, bio::Name(gBioState.last));
    }
    if (step.shieldDropped != nullptr && gClock - gBioShieldDroppedAt > 1.0) {
        gBioShieldDroppedAt = gClock;
        log::Info("power wheel: {}: a squeeze on the chest, no shield: {}", bio::KindName(gBioKind), step.shieldDropped);
    }
    // The hand's glow and the wrist's ring (the owner, 2026-11-23): with the left trigger as the focus the hand glows, the glow
    // is the timer (an ember cooling, full ready) and a ring round the wrist fills as the powers recharge; a flare and a tick in
    // the left hand the moment they're ready again. Drawn by the host (game/PowerVfx publishes, HostServices v46).
    {
        bio::LookInput look;
        look.time = gClock;
        look.primed = in.tracked && (gBioTriggerOwned || !gBioSettings.requireTrigger);
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        look.shared = !sequel_cooldowns::Individual();   // one cooldown for every power, unless each recharges on its own (research/107)
#endif
        for (int g = 0; g < bio::kGestures; ++g) {
            if (auto const& p = gBioPowers[static_cast<std::size_t>(g)]) {
                look.slots[static_cast<std::size_t>(g)] = {true, p->enabled, std::clamp(p->cooldown, 0.0f, 1.0f)};
            }
        }
        bio::Look const shown = bio::StepLook(gBioLook, look);
        if (shown.readyNow != 0) {
            if (link.haptic != nullptr && gSettings.haptic > 0.0f) {
                link.haptic(0, 0.05f, gSettings.haptic);  // ready again: a tick in the left hand
            }
            std::string names;
            for (int g = 0; g < bio::kGestures; ++g) {
                if (!look.shared && (shown.readyNow & (1u << g)) != 0) {
                    names += (names.empty() ? "" : ", ") + std::string(bio::Name(bio::FromIndex(g)));
                }
            }
            log::Info("power wheel: {} ready again ({})", bio::KindName(gBioKind), look.shared ? std::string("the shared cooldown") : names);
        }
        power_vfx::BioticHand shownHand;
        shownHand.glow = shown.glow;
        shownHand.flare = shown.flare;
        shownHand.ring = shown.ring;
        for (int i = 0; i < bio::kRingMax && i < 9; ++i) {  // power_vfx::BioticHand's nine
            shownHand.fill[i] = shown.fill[static_cast<std::size_t>(i)];
            shownHand.ready[i] = shown.ready[static_cast<std::size_t>(i)];
        }
        shownHand.grip = controllers.left.grip;
        shownHand.gripValid = controllers.active && controllers.left.gripValid;
        shownHand.tech = gBioKind == bio::Kind::Tech;  // the omni-tool's orange, not the biotics' blue
        // The arm's cooldown overlay (research/88 section 16): looking at the left arm brings a badge per gesture's power onto
        // it and wraps it in the energy; the focus (the trigger) brings the energy alone, at the hand's glow.
        shownHand.arm = shown.glow;
        // The first overlay's (the gaze's) only where chosen, or standing in where no shell fits (gArmChoice, set above); the new
        // design's emblems and strands come from game/ArmFxProbe (gArmShellLayers).
        if (gArmOn && in.tracked && (gArmChoice.floatingBadges || gArmChoice.gazeEnergy)) {
            XrVector3f wrist{}, elbow{}, fingers{};
            power_vfx::LeftArm(controllers.left.grip, wrist, elbow, fingers);
            XrVector3f const grip = controllers.left.grip.position;
            float speed = 0.0f;
            if (gArmLastAt >= 0.0 && gClock > gArmLastAt + 1e-4) {
                float const dx = grip.x - gArmLastGrip.x, dy = grip.y - gArmLastGrip.y, dz = grip.z - gArmLastGrip.z;
                speed = std::sqrt(dx * dx + dy * dy + dz * dz) / static_cast<float>(gClock - gArmLastAt);
            }
            gArmLastGrip = grip;
            gArmLastAt = gClock;
            arm::LookInput li;
            li.time = gClock;
            li.allowed = true;
            li.eye = view.head.position;
            li.gaze = RotateXr(view.head.orientation, {0.0f, 0.0f, -1.0f});
            li.elbow = elbow;
            li.wrist = wrist;
            li.fingers = fingers;
            li.handSpeedMS = speed;
            float const alpha = arm::StepLook(gArmLook, li, gArmSettings);
            gArmDiag = std::format(R"({{"on": {}, "alpha": {}, "gazeDeg": {}, "axisDeg": {}, "handSpeed": {}, "shows": {}}})",
                gArmLook.on ? "true" : "false", json::JsonNumber(alpha), json::JsonNumber(arm::GazeDeg(li, gArmSettings)),
                json::JsonNumber(arm::AxisDeg(li)), json::JsonNumber(speed), gArmShows);
            if (gArmLook.on && !gArmShown) {
                ++gArmShows;
                log::Info("power wheel: {} on the arm shown (the gaze {:.1f} deg from the arm, the arm {:.2f} m off)", bio::KindTitle(gBioKind),
                    arm::GazeDeg(li, gArmSettings),
                    std::sqrt((wrist.x - li.eye.x) * (wrist.x - li.eye.x) + (wrist.y - li.eye.y) * (wrist.y - li.eye.y) +
                        (wrist.z - li.eye.z) * (wrist.z - li.eye.z)));
            }
            gArmShown = gArmLook.on;
            if (alpha > 0.0f) {
                int n = 0;
                float ready = 0.0f;
                for (int g = 0; g < bio::kGestures && n < arm::kBadges; ++g) {
                    auto const& p = gBioPowers[static_cast<std::size_t>(g)];
                    if (!p) continue;
                    arm::Badge b;
                    std::snprintf(b.label, sizeof(b.label), "%s", p->info->name);
                    b.icon = IconOf(*p);
                    b.gesture = static_cast<std::uint8_t>(g);
                    b.enabled = p->enabled ? 1 : 0;
                    b.cooldown = std::clamp(p->cooldown, 0.0f, 1.0f);
                    b.seconds = std::max(0.0f, p->cooldownS);
                    ready += 1.0f - b.cooldown;
                    gArm.badges[n++] = b;
                }
                if (gArmChoice.floatingBadges) {
                    gArm.alpha = alpha;
                    gArm.tech = gBioKind == bio::Kind::Tech ? 1 : 0;
                    gArm.elbow = elbow;
                    gArm.wrist = wrist;
                    gArm.fingers = fingers;
                    gArm.count = static_cast<std::uint8_t>(n);
                }
                // Brighter as the powers recharge; at least what the focus gives.
                float const share = n > 0 ? ready / static_cast<float>(n) : 1.0f;
                if (gArmChoice.gazeEnergy) shownHand.arm = std::max(shownHand.arm, alpha * (0.55f + 0.45f * share));
            }
        } else {
            gArmLook = {};
            gArmShown = false;
        }
        power_vfx::SetBioticHand(shownHand);
    }

    // The shield's point on the chest, shown like the chest gesture's while its power is ready, and only while the chest is
    // the shield's (the trigger off): a push or a punch made from the chest gets no target and no tick (the owner, 2026-11-25).
    if (auto const& shield = gBioPowers[static_cast<std::size_t>(bio::Index(bio::Gesture::Shield))]) {
        bool const ready = shield->enabled && shield->cooldown <= 0.0f;
        gSelfView.look = !ready || gBioTriggerOwned    ? pw::SelfLook::Hidden
                         : step.shieldOffered          ? pw::SelfLook::InRange
                         : step.shieldDistanceM < 0.25f ? pw::SelfLook::Near
                         : step.shieldDistanceM < 0.45f ? pw::SelfLook::Faint
                                                        : pw::SelfLook::Hidden;
        gSelfView.target = bio::ShieldCentre(view.head, gBioSettings);
        gSelfView.hand = controllers.left.grip.position;
        std::snprintf(gSelfView.name, sizeof(gSelfView.name), "%s", shield->info->name);
        if (step.shieldEntered && ready && link.haptic != nullptr && gSettings.haptic > 0.0f) {
            link.haptic(0, 0.03f, gSettings.haptic * 0.6f);  // a tick: the hand is on the chest
        }
    }

    if (fired != bio::Gesture::None) {
        std::size_t const g = static_cast<std::size_t>(bio::Index(fired));
        auto const& slot = gBioPowers[g];
        bool const shieldCast = fired == bio::Gesture::Shield;
        // A stray lift, pull or slam never buzzes for nothing; a push, a punch and the shield do.
        bool const loud = fired == bio::Gesture::Push || fired == bio::Gesture::FistPush || shieldCast;
        auto refuse = [&](std::string const& why, std::string const& shown) {
            ++gBioRefused[g];
            gBioLast = std::format("{}: {}", bio::Name(fired), why);
            if (shieldCast) {
                ++gRefused;
                gLastCast = why;
                ConfirmGesture(link, false, shown);
                log::Info("power wheel: {}: shield refused: {}", bio::KindName(gBioKind), why);
            } else if (loud) {
                Refuse(link, why);
            } else {
                log::Info("power wheel: {}: {} not cast: {}", bio::KindName(gBioKind), bio::Name(fired), why);
            }
        };
        if (!slot) {
            refuse(std::format("a {} ({}), but no power of the player's is assigned to it ([PowerWheel] {} = {})", bio::Name(fired),
                       bio::HowTo(fired), bio::Key(fired, gBioKind), KindKeys(gBioKind)[g]),
                "Nothing assigned");
        } else if (!slot->enabled) {
            refuse(std::format("{} ({}) can't be cast now (the game says it's unavailable: {})", slot->info->name, bio::Name(fired),
                       EnabledChecks(*slot)),
                "Not available now");
        } else if (slot->cooldown > 0.0f) {
            refuse(std::format("{} ({}) is still cooling down ({:.0f}% to go)", slot->info->name, bio::Name(fired), slot->cooldown * 100.0f),
                std::format("Cooling down {:.0f}%", slot->cooldown * 100.0f));
        } else {
            ue3::Object* castTarget = nullptr;
            std::optional<engine::UnrealVector> at;
            bool aimed = true;
            std::optional<power_arc::Plan> way;
            if (target == nullptr && slot->info->aim != pw::Aim::None) {
                // Nothing locked: enemy first (research/86 section 10.11), whatever the power's kind: the hostile the marker
                // shows, else what a search finds now; only then a place power's spot.
                if (auto found = TakeSought(pawn, boltFrom, direction, true, std::format("the {}", bio::Name(fired)))) {
                    target = found->seen.pawn;
                    gTargetAt = found->seen.at;
                    way = found->way;
                } else if (slot->info->aim == pw::Aim::Place && !gPlace) {
                    gPlace = landing();
                }
            }
            switch (slot->info->aim) {
            case pw::Aim::Target:
                if (target != nullptr) {
                    castTarget = target;
                    at = Plus(gTargetAt, {0.0, 0.0, kChestUnits});
                } else {
                    aimed = false;
                }
                break;
            case pw::Aim::Place:
                if (target != nullptr) {
                    castTarget = target;
                    at = Plus(gTargetAt, {0.0, 0.0, kChestUnits});
                } else if (gPlace) {
                    at = gPlace;
                } else {
                    aimed = false;
                }
                break;
            case pw::Aim::None:
                break;
            }
            if (aimed && at && !way && slot->info->aim != pw::Aim::None) {
                way = power_arc::Find(pawn, boltFrom, *at, castTarget, direction);
            }
            if (!aimed) {
                refuse(std::format("{} ({}) needs an enemy: none locked, and none within {:.0f} deg of the hand or the gaze that a way "
                                   "reaches", slot->info->name, bio::Name(fired), gSeekDeg),
                    "No target");
            } else {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
                // The sequels cast the selected power (ME3's Cast checks it): this one for the call, the push's put back after.
                ue3::Name const selected = gLe2Selected;
                gLe2Selected = slot->name;
#endif
                bool const ok = Cast(controller, *slot, castTarget, at);
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
                gLe2Selected = selected;
#endif
                gBioLast = std::format("{}: {}", bio::Name(fired), gLastCast);
                log::Info("power wheel: {}: {} ({}): {}", bio::KindName(gBioKind), bio::Name(fired), bio::HowTo(fired), gLastCast);
                if (ok) {
                    ++gBioCasts[g];
                    AfterCast(*slot, pawn);
                    gBioReadAt = -1e9;  // its cooldown at once
                    if (slot->info->aim != pw::Aim::None && at && way) {
                        power_arc::Fly(*way, castTarget, slot->label);
                    }
                    if (slot->info->aim != pw::Aim::None && hand && at) {
                        CastBolt(*slot, boltFrom, *at, castTarget, way ? &*way : nullptr);
                    }
                }
                if (shieldCast) {
                    if (ok) {
                        ++gCastCount;
                        ++gCasts;
                    } else {
                        ++gRefused;
                    }
                    ConfirmGesture(link, ok, ok ? std::string() : std::string("Not available now"));  // the shield's own two beats
                    if (ok) {
                        feel.committed = fired;  // no snap of its own: its hold's hum stops
                    }
                } else {
                    CastFeedback(link, ok, !gBioHapticsOn);
                    if (ok) {
                        feel.committed = fired;  // its snap (core/vr/BioticHaptics)
                        gBioReleaseFor = fired;  // and its thump when the game's power leaves the hand
                        gBioCastAt = gClock;
                    }
                }
            }
        }
    }

    if (fired != bio::Gesture::None) {
        gBioWound = bio::Gesture::None;  // spent: no near miss
        gBioWoundPeak = 0.0f;
    }
    PlayBioFeel(link, feel);

    if (targeted != nullptr) {
        FillMarker(marker, *targeted, 0, locked, *frame);
    }
    publish();
}

// ---- Shepard's targeting lent to the squad's power wheel (game/SquadPowerWheel; the owner, 2026-12-01) ---------------------------
std::optional<Lent> gLent;          // this tick's lent power (Lend); nullopt: Shepard's own
std::string gLentName;              // the lent power's name at the last tick (a change is logged)
bool gLentReady = false;            // the last lent tick could aim (on foot, a head-tracked view)
ue3::Kept gLentPawn;                // ...and its pawn and ray: where TakeLentAim seeks from
engine::UnrealVector gLentFrom{};
engine::UnrealVector gLentDirection{};
bool gLentRaised = false;           // the left hand was raised: its ray, else the head's
std::uint64_t gLentLocks = 0, gLentTaken = 0;

// The lock, the seek and a place power's spot for the lent power, as TickLock runs them for the equipped one, with four
// differences: no push, gesture or biotic casts (A on the squad's wheel orders); the left hand's ray only while the arm is raised,
// else the head's (the hand down at the side would put a place power at Shepard's feet); the seek by the gaze too; and no gun's
// target (the owner, 2026-12-01: the right hand holding the gun is picking the tile, so its barrel points wherever the tile is).
void TickLent(Link const& link, vr::host_view::State const& view, vr::controllers::State const& controllers, ue3::Object* pawn,
    bool onFoot, pw::LockView& marker) {
    pw::LockSettings s = gLockSettings;
    s.gunDeg = 0.0f;
    Lent const lent = *gLent;
    gLentReady = false;
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    char const* const why = !onFoot ? "not on foot" : pawn == nullptr ? "no pawn" : (!frame || !view.valid) ? "no head-tracked world view" : nullptr;
    if (why != nullptr || lent.info == nullptr) {
        gLockWhy = why != nullptr ? why : "lent nothing";
        gLock = {};
        gTarget = {};
        ClearSought(gLockWhy.c_str());
        return;
    }
    gLockWhy = "lent to the squad's power wheel";
    if (gLentName != lent.info->name) {
        gLentName = lent.info->name;
        log::Info("power wheel: Shepard's targeting lent to the squad's {} ({})", gLentName,
            lent.info->aim == pw::Aim::None ? "it aims at nothing" : lent.info->aim == pw::Aim::Target ? "an enemy" : "an enemy or a place");
    }
    bool const hand = controllers.active && controllers.left.aimValid;
    XrVector3f const forwardFlat = HeadForwardFlat(view.head.orientation);
    float const reach = hand ? (controllers.left.aim.position.x - view.head.position.x) * forwardFlat.x +
                                   (controllers.left.aim.position.z - view.head.position.z) * forwardFlat.z
                             : 0.0f;
    gLentRaised = hand && reach >= s.reachM;
    XrPosef const aim = gLentRaised ? LeftTargetingPose(controllers) : view.head;
    double const upm = frame->unitsPerMeter > 0.0 ? frame->unitsPerMeter : engine::kUnitsPerMeter;
    engine::UnrealVector const origin = engine::ToWorld(*frame, aim.position);
    engine::UnrealVector const direction = engine::OrientationToWorld(*frame, aim.orientation).forward;
    engine::UnrealVector const eye = engine::ToWorld(*frame, view.head.position);
    engine::UnrealVector const gaze = engine::OrientationToWorld(*frame, view.head.orientation).forward;
    if (lent.info->aim != pw::Aim::None) {
        Scan(pawn, origin, direction, eye, gaze, upm, s, lent.object);
    }
    std::vector<pw::LockCandidate> candidates;
    for (Seen const& seen : gSeen) {
        candidates.push_back({reinterpret_cast<std::uint64_t>(seen.pawn), seen.angleDeg, seen.gazeDeg, seen.distanceM, seen.visible, seen.gunDeg});
    }
    std::uint64_t const id = lent.info->aim != pw::Aim::None ? pw::UpdateLock(gLock, candidates, gClock, s) : 0;
    ue3::Object* const prevTarget = gTarget.Live();
    ue3::Object* target = nullptr;
    for (Seen const& seen : gSeen) {
        if (reinterpret_cast<std::uint64_t>(seen.pawn) == id) {
            target = seen.pawn;
            gTargetAt = seen.at;
            gTargetVisible = seen.visible;
            if (target != prevTarget) {
                ++gLentLocks;
                log::Info("power wheel: the squad's {} locked on {} ({:.1f} m, {:.1f} deg from the {}'s ray, {:.1f} from the gaze, {}; {})",
                    lent.info->name, NameOf(target), seen.distanceM, seen.angleDeg, gLentRaised ? "left hand" : "head", seen.gazeDeg,
                    GunText(seen), LockWhy());
                if (link.haptic != nullptr && gSettings.haptic > 0.0f) {
                    link.haptic(0, 0.02f, gSettings.haptic);
                }
            }
        }
    }
    gTarget = ue3::Kept(target);
    engine::UnrealVector from = Plus(origin, Scaled(direction, 0.06 * upm));
    UpdateSought(pawn, from, direction, true, lent.info->aim != pw::Aim::None, target != nullptr, false);
    if (target == nullptr && gSought.pawn == nullptr && lent.info->aim == pw::Aim::Place) {
        gPlace = Land(pawn, origin, direction, s.rangeM * upm);
    }
    gLentPawn = ue3::Kept(pawn);
    gLentFrom = from;
    gLentDirection = direction;
    gLentReady = true;
    Power shown;
    shown.object = lent.object;
    shown.info = lent.info;
    shown.label = lent.info->label;
    shown.cooldown = lent.cooldown;
    shown.enabled = lent.enabled;
    FillMarker(marker, shown, lent.info->discipline, target, *frame);
}

void TickLock(Link const& link, vr::host_view::State const& view, vr::controllers::State const& controllers, ue3::Object* controller,
    ue3::Object* pawn, bool onFoot) {
    // First Aid's press: this tick's, spent here whatever happens; the trigger stays the game's unless the step below arms it again.
    bool const chestPressed = std::exchange(gChestPressed, false);
    gChestTriggerArmed = false;
    if (squad_power_wheel::IsOpen()) {
        // The squad's power wheel is open (the game paused under it): Shepard's targeting is its, lent to the lit power, or
        // stood down with nothing lit; nothing of Shepard's is pushed, gestured or cast by biotics meanwhile.
        pw::LockView marker;
        gSeen.clear();
        gPlace.reset();
        gPick = pw::AimPick::None;
        gOmniAiming = false;
        gSelfView = {};
        gSelfCast = {};
        if (gLent) {
            TickLent(link, view, controllers, pawn, onFoot, marker);
        } else {
            gLentReady = false;
            gLockWhy = "the squad's power wheel is open, nothing lit";
            gLock = {};
            gTarget = {};
            ClearSought("the squad's power wheel is open");
        }
        if (link.publishLock != nullptr) {
            link.publishLock(&marker);
        }
        return;
    }
    if (gBiotics) {
        TickBiotics(link, view, controllers, controller, pawn, onFoot);
        return;
    }
    pw::LockSettings const& s = gLockSettings;
    pw::LockView marker;
    auto publish = [&]() {
        if (link.publishLock != nullptr) {
            link.publishLock(&marker);
        }
    };
    gSeen.clear();
    gPlace.reset();
    gPick = pw::AimPick::None;
    gOmniAiming = false;
    gSelfView = {};
    bool const pushAsked = gConsolePush;
    gConsolePush = false;
    std::optional<Power> const ready = s.on && onFoot && controller != nullptr && pawn != nullptr ? ReadyPower(controller, pawn) : std::nullopt;
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    bool const hand = controllers.active && controllers.left.aimValid;
    char const* why = nullptr;
    if (!s.on) {
        why = "off (lock = 0)";
    } else if (!onFoot) {
        why = "not on foot";
    } else if (!ready) {
        why = "no equipped power of the player's (the game's mapped power)";
    } else if (!frame || !view.valid) {
        why = "no head-tracked world view";
    } else if (!hand && !gAimHead) {
        why = "the left controller isn't tracked";
    } else if (gMachine.open || gHeldAfter) {
        why = "the wheel has the left hand";
    } else if (support_grip::Held() && (!gSelfGestures || GestureFor(*ready) == pw::SelfGesture::None)) {
        why = "the left hand holds the gun";
    } else if (squad_weapons::IsOpen()) {
        why = "the squad's weapon wheel is open";
    }
    if (why != nullptr) {
        gConsoleSelfCast = false;
        if (gSelfCast.reaching && !gSelfCast.reported) {
            LogGesture(gSelfCast.attempt, gSelfPower, gSelfPowerGesture, std::format("missed ({})", why));
        }
        gSelfCast = {};
        if (!onFoot || !view.valid || !s.on || gMachine.open) {
            gConfirmation = {};
        }
        gLockWhy = why;
        gLock = {};
        gTarget = {};
        ClearSought(why);
        publish();
        return;
    }
    gLockWhy = "ready";
    pw::SelfGesture const gesture = gSelfGestures ? GestureFor(*ready) : pw::SelfGesture::None;
    if (gSelfPower != ready->label) {
        if (gSelfCast.reaching && !gSelfCast.reported) {
            LogGesture(gSelfCast.attempt, gSelfPower, gSelfPowerGesture, "missed (power changed)");
        }
        gSelfCast = {};
        gConfirmation = {};
        gSelfPower = ready->label;
        gSelfPowerGesture = gesture;
        gSelfReadyWhy.clear();
    }
    XrPosef const aim = hand ? LeftTargetingPose(controllers) : view.head;
    // The arm raised: the hand ahead of the eyes (as seen flat).
    XrVector3f const forwardFlat = HeadForwardFlat(view.head.orientation);
    float const reach = (aim.position.x - view.head.position.x) * forwardFlat.x + (aim.position.z - view.head.position.z) * forwardFlat.z;
    bool const raised = !hand || reach >= s.reachM;
    double const upm = frame->unitsPerMeter > 0.0 ? frame->unitsPerMeter : engine::kUnitsPerMeter;
    engine::UnrealVector const origin = engine::ToWorld(*frame, aim.position);
    engine::UnrealVector const direction = engine::OrientationToWorld(*frame, aim.orientation).forward;
    engine::UnrealVector const eye = engine::ToWorld(*frame, view.head.position);
    engine::UnrealVector const gaze = engine::OrientationToWorld(*frame, view.head.orientation).forward;
    if (ready->info->aim != pw::Aim::None && raised) {
        Scan(pawn, origin, direction, eye, gaze, upm, s, ready->object);
    }
    std::vector<pw::LockCandidate> candidates;
    for (Seen const& seen : gSeen) {
        candidates.push_back({reinterpret_cast<std::uint64_t>(seen.pawn), seen.angleDeg, seen.gazeDeg, seen.distanceM, seen.visible, seen.gunDeg});
    }
    // The wind-up: with the arm lowered (pulled back to push) the lock stays on what was locked for kWindUpS; the scan
    // doesn't run then, so it would let go at once.
    if (raised) {
        gRaisedAt = gClock;
    }
    ue3::Object* const prevTarget = gTarget.Live();
    bool const windUp = hand && !raised && prevTarget != nullptr && gClock - gRaisedAt <= kWindUpS;
    std::uint64_t const id = windUp ? reinterpret_cast<std::uint64_t>(prevTarget) : pw::UpdateLock(gLock, candidates, gClock, s);
    ue3::Object* target = windUp ? prevTarget : nullptr;
    for (Seen const& seen : gSeen) {
        if (reinterpret_cast<std::uint64_t>(seen.pawn) == id) {
            target = seen.pawn;
            gTargetAt = seen.at;
            gTargetVisible = seen.visible;
            if (target != prevTarget) {
                ++gLocks;
                log::Info("power wheel: {} locked on {} ({:.1f} m, {:.1f} deg from the left hand's ray, {:.1f} from the gaze, {}; {})",
                    ready->info->name, NameOf(target), seen.distanceM, seen.angleDeg, seen.gazeDeg, GunText(seen), LockWhy());
                if (link.haptic != nullptr && gSettings.haptic > 0.0f) {
                    link.haptic(0, 0.02f, gSettings.haptic);
                }
            }
        }
    }
    gTarget = ue3::Kept(target);
    ue3::Object* const locked = target;
    // The bolt leaves 6 cm ahead of the hand (the test hand with `aimhead`: held out low and left); its way to the target is planned
    // from there (game/PowerArc: straight, or round cover).
    engine::UnrealVector from = Plus(origin, Scaled(direction, 0.06 * upm));
    if (!hand) {
        XrVector3f const offset = RotateXr(view.head.orientation, {-0.15f, -0.20f, -0.40f});
        from = engine::ToWorld(*frame, XrVector3f{view.head.position.x + offset.x, view.head.position.y + offset.y,
                                                  view.head.position.z + offset.z});
    }
    // Enemy first (research/86 section 10.11): with nothing locked, the hostile the push would seek, kept current for the marker
    // (held as it was through the wind-up, as the lock is).
    bool const holdSought = hand && !raised && gClock - gRaisedAt <= kWindUpS;
    UpdateSought(pawn, from, direction, false, ready->info->aim != pw::Aim::None && (raised || holdSought), locked != nullptr, holdSought);
    bool const canLand = ready->info->aim == pw::Aim::Place || (gAnyPlace && ready->info->aim == pw::Aim::Target);
    if (target == nullptr && gSought.pawn == nullptr && canLand && raised) {
        gPlace = Land(pawn, origin, direction, s.rangeM * upm);
    }

    // The push: an open left hand (no grip: a grenade's throw or a squad order's point isn't a cast), the arm raised.
    bool pushed = pushAsked;
    if (gPushMarkedUntil > 0.0) {
        if (locked == nullptr && gSought.pawn != nullptr && !gSought.seen.visible) {
            pushed = true;
            gPushMarkedUntil = 0.0;
            log::Info("power wheel: push marked: the marker shows {} behind cover ({:.2f} s): pushed", NameOf(gSought.pawn), gClock - gSought.since);
        } else if (gClock > gPushMarkedUntil) {
            gPushMarkedUntil = 0.0;
            log::Info("power wheel: push marked: no hostile behind cover shown in time (locked {}, sought {})", NameOf(locked),
                NameOf(gSought.pawn));
        }
    }
    if (controllers.active && controllers.left.squeeze > 0.5f) {
        gGripAt = gClock;
    }
    if (hand && gClock - gGripAt >= 0.4) {
        // Every sample counts (a push may start low), but only one that ends with the arm raised casts: a fast reach
        // elsewhere (walking, grabbing) is spent silently.
        XrVector3f const along = RotateXr(controllers.left.aim.orientation, {0.0f, 0.0f, -1.0f});
        pushed = pw::StepPush(gPush, gClock, controllers.left.aim.position, along, s, raised) || pushed;
        if (gPush.held) {
            gPushHeldReach = std::max(gPushHeldReach, reach);
        }
        if (gPush.heldMissed != gPushMissedSeen) {
            gPushMissedSeen = gPush.heldMissed;
            log::Info("power wheel: a push of {} ended with the arm in (the hand {:.2f} m ahead of the eyes at most; it casts once "
                      "{:.2f} m ahead): not cast", ready->info->name, gPushHeldReach, s.reachM);
            gPushHeldReach = 0.0f;
        } else if (!gPush.held) {
            gPushHeldReach = 0.0f;
        }
    }
    if (pushed && gesture == pw::SelfGesture::None) {
        ++gPushes;
        if (!ready->enabled) {
            Refuse(link, std::format("{} can't be cast now (the game says it's unavailable: suppressed, or not with the weapon in hand)",
                ready->info->name));
        } else if (ready->cooldown > 0.0f) {
            Refuse(link, std::format("{} is still cooling down ({:.0f}% to go)", ready->info->name, ready->cooldown * 100.0f));
        } else {
            bool ok = false;
            bool tried = true;
            std::optional<power_arc::Plan> way;
            // Nothing locked: enemy first (research/86 section 10.11), whatever the power's kind: the hostile the marker shows,
            // else what a search finds now.
            auto seek = [&]() {
                if (auto found = TakeSought(pawn, from, direction, false, std::format("the push of {}", ready->info->name))) {
                    target = found->seen.pawn;
                    gTargetAt = found->seen.at;
                    way = found->way;
                } else if (canLand && !gPlace && raised) {
                    gPlace = Land(pawn, origin, direction, s.rangeM * upm);
                }
            };
            auto plan = [&](ue3::Object* at, engine::UnrealVector const& to) {
                if (!way) {
                    way = power_arc::Find(pawn, from, to, at, direction);
                }
            };
            switch (ready->info->aim) {
            case pw::Aim::Target:
                if (target == nullptr) {
                    seek();
                }
                if (target != nullptr) {
                    plan(target, Plus(gTargetAt, {0.0, 0.0, kChestUnits}));
                    ok = Cast(controller, *ready, target, Plus(gTargetAt, {0.0, 0.0, kChestUnits}));
                } else if (gAnyPlace && gPlace) {
                    plan(nullptr, *gPlace);
                    ok = Cast(controller, *ready, nullptr, gPlace);   // (tests: `mevr powerwheel anyplace on`)
                } else {
                    tried = false;
                    Refuse(link, std::format("{} needs an enemy: none locked, and none within {:.0f} deg of the hand's ray that a way "
                                             "reaches", ready->info->name, gSeekDeg));
                }
                break;
            case pw::Aim::Place:
                if (target == nullptr) {
                    seek();  // an enemy before the spot the ray meets
                }
                if (target != nullptr) {
                    plan(target, Plus(gTargetAt, {0.0, 0.0, kChestUnits}));
                    ok = Cast(controller, *ready, target, Plus(gTargetAt, {0.0, 0.0, kChestUnits}));
                } else if (gPlace) {
                    plan(nullptr, *gPlace);
                    ok = Cast(controller, *ready, nullptr, gPlace);
                } else {
                    tried = false;
                    Refuse(link, std::format("{}: no enemy locked or within {:.0f} deg of the hand's ray with a way to it, and the ray "
                                             "meets nothing in range", ready->info->name, gSeekDeg));
                }
                break;
            case pw::Aim::None:
                if (gSelfGestures && GestureFor(*ready) != pw::SelfGesture::None) {
                    tried = false;
                    Refuse(link, std::format("{} isn't pushed: {} casts it", ready->info->name,
                        pw::Name(GestureFor(*ready))));
                } else {
                    ok = Cast(controller, *ready, nullptr, std::nullopt);
                }
                break;
            }
            if (tried) {
                log::Info("power wheel: push: {}", gLastCast);
                if (ok) {
                    AfterCast(*ready, pawn);
                }
                if (ok && ready->info->aim != pw::Aim::None && (target != nullptr || gPlace)) {
                    if (way) {
                        power_arc::Fly(*way, target, ready->label);
                    }
                    CastBolt(*ready, from, target != nullptr ? Plus(gTargetAt, {0.0, 0.0, kChestUnits}) : *gPlace, target, way ? &*way : nullptr);
                }
                CastFeedback(link, ok);
            }
        }
    }

    // The self-cast gestures (research/55 section 10): a power that aims at nothing is cast by its own gesture of the open left
    // hand, not the push (the chest, the gun, the raise); `mevr powerwheel selfcast` stands in for it without tracked hands.
    pw::SelfCastInput self;
    self.time = gClock;
    self.tracked = hand && controllers.left.gripValid;
    self.holding = support_grip::Held();  // the left hand on the foregrip: no target on the gun (the user, 2026-11-09)
    // First Aid's chest press pulls the trigger with the hand in place: only the grip closes the hand for it.
    bool const chestPress = gesture == pw::SelfGesture::ChestPress;
    self.open = !self.holding && controllers.left.squeeze < 0.3f && (chestPress || controllers.left.trigger < 0.3f);
    self.pressed = chestPress && chestPressed;
    gChestTriggerArmed = chestPress && !self.holding;  // the next pull is the gesture's (AdjustPad withholds it from the game)
    self.hand = controllers.left.grip.position;
    self.head = view.head;
    self.gunDrawn = WeaponOut(pawn);
    self.gun = controllers.right.aim;
    self.gunProbe = controllers.right.aimValid && self.gun.position.y >= view.head.position.y - 0.45f;
    if (gesture == pw::SelfGesture::Gun && self.gunDrawn) {
        // Use the live, kicked model so both the target and the contact volume stay on the drawn receiver/barrel.
        if (auto const gun = weapon::CurrentAsDrawn()) {
            vr::aim_ray::Ray ray;
            ray.valid = true;
            ray.origin = engine::ToTracking(*frame, gun->location);
            double const back = Dot3(Minus(gun->origin, gun->location), gun->barrel);
            XrVector3f const base = engine::ToTracking(*frame, Plus(gun->location, Scaled(gun->barrel, back)));
            XrVector3f const along = engine::ToTracking(*frame, Plus(gun->location, Scaled(gun->barrel, upm)));
            ray.direction = {along.x - ray.origin.x, along.y - ray.origin.y, along.z - ray.origin.z};
            if (auto const top = sights::GunTop(ray)) {
                self.gunZone = pw::GunZone(base, ray.origin, *top, gSelfSettings);
                self.gunValid = true;
            }
        }
    }
    // Ready: the target shows only for a power that would cast now (the user, 2026-11-09: Overkill's showed on every gun). A gun
    // power needs its own gun in hand (our ranged type, and the game's IsRequiredWeaponEquipped), none cools down.
    int const needs = pw::RequiredWeapon(ready->label.c_str());
    weapon::RangedType const held = weapon::Type();
    bool const rightWeapon = ready->requiredWeapon.value_or(true) &&
                             (needs < 0 || held == weapon::RangedType::Unknown || static_cast<int>(held) == needs);
    self.ready = ready->enabled && rightWeapon && ready->cooldown <= 0.0f;
    if (gesture != pw::SelfGesture::None) {
        std::string const readyWhy = self.ready                                     ? std::string("ready")
                                     : gesture == pw::SelfGesture::Gun && !rightWeapon ? std::format("hidden: it needs {}", pw::WeaponName(needs))
                                     : ready->cooldown > 0.0f                          ? std::string("hidden: cooling down")
                                                                                       : std::string("hidden: the game says unavailable");
        if (readyWhy != gSelfReadyWhy) {
            gSelfReadyWhy = readyWhy;
            log::Info("power wheel: {}'s gesture target {} ({}; the gun in hand: type {})", ready->info->name, readyWhy,
                EnabledChecks(*ready), static_cast<int>(held));
        }
    }
    pw::SelfZone const zone = pw::ZoneFor(gesture, self, gSelfSettings);
    pw::SelfCastStep const selfStep = pw::StepSelfCast(gSelfCast, gesture, self, gSelfSettings);
    // After the step: a hand that closed in the zone (the foregrip let go of) is hidden from until it leaves.
    gSelfView.look = pw::LookAfterStep(gesture, self, zone, gSelfCast);
    // A stable centre while distant, then the point on the capsule nearest the approaching palm.
    XrVector3f const middle{(zone.start.x + zone.end.x) * 0.5f, (zone.start.y + zone.end.y) * 0.5f,
        (zone.start.z + zone.end.z) * 0.5f};
    gSelfView.target = gSelfView.look == pw::SelfLook::Faint ? middle : pw::ClosestPoint(zone, self.hand);
    gSelfView.hand = self.hand;
    std::snprintf(gSelfView.name, sizeof(gSelfView.name), "%s", ready->info->name);
    gSelfProgress = selfStep.progress;
    gSelfView.progress = selfStep.progress;
    if (selfStep.missed) {
        LogGesture(selfStep.attempt, ready->label, gesture, "missed");
    }
    if (selfStep.pressedAway) {
        XrVector3f const off{self.hand.x - zone.start.x, self.hand.y - zone.start.y, self.hand.z - zone.start.z};
        log::Info("power wheel: {}: the left trigger pressed with the hand {:.2f} m from the chest (it casts within {:.2f} m): not cast",
            ready->info->name, std::sqrt(off.x * off.x + off.y * off.y + off.z * off.z), zone.radiusM);
        ConfirmGesture(link, false, "Hold it to your chest");
    }
    if (selfStep.entered && !selfStep.cast && !selfStep.weaponMissing && link.haptic != nullptr && gSettings.haptic > 0.0f) {
        link.haptic(0, 0.03f, gSettings.haptic * 0.6f);  // a tick: the hand is in place
    }
    bool const selfAsked = gConsoleSelfCast;
    gConsoleSelfCast = false;
    if (gesture != pw::SelfGesture::None && (selfStep.cast || selfStep.weaponMissing || selfAsked)) {
        bool ok = false;
        std::string reason;
        pw::SelfRefusal const refusal =
            pw::RefusalFor(gesture, WeaponOut(pawn), rightWeapon, ready->enabled && !selfStep.weaponMissing, ready->cooldown);
        if (refusal == pw::SelfRefusal::DrawWeapon) {
            reason = "Draw your weapon";
        } else if (refusal == pw::SelfRefusal::WrongWeapon) {
            // "Assault rifle only" (WeaponName without its article, capitalised).
            std::string weapon = pw::WeaponName(needs);
            weapon = weapon.substr(weapon.find(' ') + 1);
            weapon[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(weapon[0])));
            reason = needs >= 0 ? weapon + " only" : std::string("Not with this weapon");
        } else if (refusal == pw::SelfRefusal::CoolingDown) {
            reason = std::format("Cooling down {:.0f}%", ready->cooldown * 100.0f);
        } else if (refusal == pw::SelfRefusal::Unavailable) {
            reason = "Not available now";
        } else {
            ok = Cast(controller, *ready, nullptr, std::nullopt);
            if (ok) {
                AfterCast(*ready, pawn);
                ++gCastCount;
                ++gCasts;
            } else {
                reason = "Not available now";
            }
        }
        if (!ok) {
            ++gRefused;
            gLastCast = reason;
        }
        ConfirmGesture(link, ok, reason);
        LogGesture(selfStep.attempt, ready->label, gesture, ok ? "cast" : "refused: " + reason);
    }
    gOmniAiming = UsesOmniTool(*ready) &&
                  (gSelfProgress > 0.0f || (ready->info->aim != pw::Aim::None && raised && (target != nullptr || gSought.pawn != nullptr || gPlace)));

    FillMarker(marker, *ready, ready->info->discipline, locked, *frame);
    publish();
}

// ---- The powers' own visual effects (research/55 section 9) --------------------------------------------------------------
// Every BioPower has a BioPowerVFXAppearance: nine slots (a template and a flag each) for the caster's body, the screen, the
// target and the world, the casting beam, the projectile's attach point, and the projectile's and the release's own effects.
// `mevr powerwheel vfx [all]` lists the player's; `all` adds every other loaded power's projectile and release effects (the
// enemies' versions of the same power, which fly).
ue3::FieldRef gVfxAppearance{"SFXGame.BioPower", "m_VFXAppearance"};
ue3::ClassRef gBioPowerClass{"SFXGame.BioPower"};
struct VfxSlot {
    char const* name;
    ue3::FieldRef field;
};
std::array<VfxSlot, 9> gVfxSlots{{
    {"PlayerCrust", {"SFXGame.BioPowerVFXAppearance", "PlayerCrust"}},
    {"PlayerMaterial", {"SFXGame.BioPowerVFXAppearance", "PlayerMaterial"}},
    {"UsingEffect", {"SFXGame.BioPowerVFXAppearance", "UsingEffect"}},
    {"FramebufferEffect", {"SFXGame.BioPowerVFXAppearance", "FramebufferEffect"}},
    {"TargetCrust", {"SFXGame.BioPowerVFXAppearance", "TargetCrust"}},
    {"TargetMaterial", {"SFXGame.BioPowerVFXAppearance", "TargetMaterial"}},
    {"ImpactVisualEffect", {"SFXGame.BioPowerVFXAppearance", "ImpactVisualEffect"}},
    {"WorldImpactVisualEffect", {"SFXGame.BioPowerVFXAppearance", "WorldImpactVisualEffect"}},
    {"CastingBeam", {"SFXGame.BioPowerVFXAppearance", "CastingBeam"}},
}};
ue3::FieldRef gVfxAttachPoint{"SFXGame.BioPowerVFXAppearance", "nmProjectileAttachPoint"};
ue3::FieldRef gVfxProjectile{"SFXGame.BioPowerVFXAppearance", "vfxProjectileEffect"};
ue3::FieldRef gVfxRelease{"SFXGame.BioPowerVFXAppearance", "vfxReleaseEffect"};
ue3::FieldRef gTemplatePrefab{"SFXGame.BioVFXTemplate", "oPrefab"};
ue3::FieldRef gTemplateLifeTime{"SFXGame.BioVFXTemplate", "fLifeTime"};

// A template as "Package.Name (prefab P, 1.5 s)", or "-".
std::string TemplateText(ue3::Object* templ) {
    if (templ == nullptr) {
        return "-";
    }
    ue3::Reflection& r = ue3::runtime::Get();
    std::string const full = r.FullName(templ);
    std::string const name = full.substr(full.find(' ') + 1);
    ue3::Object* const prefab = gTemplatePrefab.Read<ue3::Object*>(templ).value_or(nullptr);
    return std::format("{} (prefab {}, {:.2f} s)", name, prefab != nullptr ? r.NameText(prefab) : std::string("none"),
        gTemplateLifeTime.Read<float>(templ).value_or(0.0f));
}

std::string PowerLabel(ue3::Object* power) {
    return ue3::runtime::NameText(gPowerName.Read<ue3::Name>(power).value_or(ue3::Name{}));
}

std::string VfxMap(bool all) {
    ue3::Object* const controller = ue3::runtime::Ready() ? player::Controller() : nullptr;
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    ue3::Object* const behavior = pawn != nullptr ? gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    auto const list = behavior != nullptr ? gPowers.ElementsOf(behavior) : std::nullopt;
    if (!list) {
        return "power wheel: vfx: no player pawn with powers";
    }
    std::string out = std::format("power wheel: vfx: the player's {} power(s)", list->count);
    std::vector<ue3::Object*> mine;
    for (std::int32_t i = 0; i < list->count && i < 64; ++i) {
        void* const slot = list->At(i);
        ue3::Object* const power = slot != nullptr ? *static_cast<ue3::Object**>(slot) : nullptr;
        if (power == nullptr || !ue3::runtime::IsAlive(power)) {
            continue;
        }
        mine.push_back(power);
        ue3::Object* const look = gVfxAppearance.Read<ue3::Object*>(power).value_or(nullptr);
        out += std::format("\n  {} ({}): appearance {}", PowerLabel(power), NameOf(power), NameOf(look));
        if (look == nullptr) {
            continue;
        }
        for (VfxSlot& s : gVfxSlots) {
            ue3::Object** const templ = s.field.In<ue3::Object*>(look);  // FPowerVFXData: the template first
            if (templ != nullptr && *templ != nullptr) {
                out += std::format("\n    {}: {}", s.name, TemplateText(*templ));
            }
        }
        out += std::format("\n    attach point: {}; projectile: {}; release: {}",
            ue3::runtime::NameText(gVfxAttachPoint.Read<ue3::Name>(look).value_or(ue3::Name{})),
            TemplateText(gVfxProjectile.Read<ue3::Object*>(look).value_or(nullptr)),
            TemplateText(gVfxRelease.Read<ue3::Object*>(look).value_or(nullptr)));
    }
    if (!all) {
        return out;
    }
    // Every other loaded power with a projectile or release effect: the enemies' (and the squad's) versions.
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = gBioPowerClass.Get();
    int shown = 0;
    out += "\n  other loaded powers with a projectile or release effect:";
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n && cls != nullptr && shown < 60; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls) || std::find(mine.begin(), mine.end(), o) != mine.end()) {
            continue;
        }
        ue3::Object* const look = gVfxAppearance.Read<ue3::Object*>(o).value_or(nullptr);
        ue3::Object* const projectile = look != nullptr ? gVfxProjectile.Read<ue3::Object*>(look).value_or(nullptr) : nullptr;
        ue3::Object* const release = look != nullptr ? gVfxRelease.Read<ue3::Object*>(look).value_or(nullptr) : nullptr;
        if (projectile == nullptr && release == nullptr) {
            continue;
        }
        ++shown;
        out += std::format("\n    {} on {} (appearance {}): projectile {}; release {}", PowerLabel(o), NameOf(r.OuterOf(o)), NameOf(look),
            TemplateText(projectile), TemplateText(release));
    }
    return out;
}

}  // namespace

bool TryStartup() {
#if defined(MEVR_GAME_LE3)
    return le3_powers::powerClass.Get() != nullptr && gActivatePowerFn.Get() != nullptr;
#elif defined(MEVR_GAME_LE2)
    return gLe2IsEnabled.Get() != nullptr && gActivatePowerFn.Get() != nullptr;
#else
    ue3::Function* const release = gReleasePowerFn.Get();
    if (release == nullptr) {
        log::Warn("power wheel: BioPawn.ReleasePower not found: the bolt's timing against the game's release isn't logged");
        return false;
    }
    engine::process_event::AddPostHandler(release, &OnReleasePower);
    return true;
#endif
}

void Tick(double deltaSeconds, Link const& link) {
    gClock += std::max(deltaSeconds, 0.0);
    RefreshSettings();
    gArmShellLayers = 0;  // the new arm: only what TickBiotics asks for this tick (no tile, no arm)
    TickBolt();
    TickUnarmedRelease();
    pw::Settings const& s = gSettings;

    ue3::Object* const controller = ue3::runtime::Up() ? player::Controller() : nullptr;
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    TickCastFreeze(controller);
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    sequel_cooldowns::Tick(pawn);  // ME2: the player's new power instances recharge on their own (research/107)
    biotic_charge::Tick();         // ME2: the Charge's check said, its hit on arrival
    auto* const manager = pawn != nullptr ? gPowerManager.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    if (pawn != gLe2SelectionPawn.Live() || manager != gLe2SelectionManager.Live()) {
        gLe2Selected = {};
        gLe2SelectionPawn = ue3::Kept(pawn);
        gLe2SelectionManager = ue3::Kept(manager);
        gEquipped.clear();
        gCoach = {};
    }
#endif
    auto const mode = head_tracking::GameMode();
    bool const onFoot = mode && *mode == 0 && pawn != nullptr;
    vr::host_view::State const view = vr::host_view::Latest();
    vr::controllers::State const controllers = vr::controllers::Latest();
    vr::controllers::Hand const& left = controllers.left;
    {
        bool const down = controllers.active && (gBioTriggerDown ? left.trigger > 0.3f : left.trigger >= 0.5f);
        // Armed: a pull now would be the biotics' (so the game gets no LB or LT from it even on its first frame: AdjustPad).
        gBioTriggerArmed = gBiotics && KindOn(gBioKind) && gBioSettings.requireTrigger && onFoot && !link.menuOpen && !gMachine.open &&
                           !gHeldAfter && !support_grip::Held() && !squad_weapons::IsOpen() && !squad_power_wheel::IsOpen();
        if (down && !gBioTriggerDown) {
            gChestTriggerOwned = gChestTriggerArmed;
            gChestPressed = gChestTriggerOwned;
            gBioTriggerOwned = gBioTriggerArmed;
            if (gBioTriggerOwned) {
                log::Info("power wheel: biotics: the left trigger is the focus (the hand free; on the foregrip it would be the weapon wheel's)");
                if (gBioHapticsOn) {
                    gBioFocusTaken = true;  // its click (core/vr/BioticHaptics), played by TickBiotics this tick
                } else if (link.haptic != nullptr && s.haptic > 0.0f) {
                    link.haptic(0, 0.015f, s.haptic * 0.5f);
                }
            }
        } else if (!down) {
            gBioTriggerOwned = false;
            gChestTriggerOwned = false;
        }
        gBioTriggerDown = down;
    }
    gPadOn = !link.menuOpen && vr::foot_controls::HandWheelOwnsX(mode ? static_cast<int>(*mode) : -1, s.on,
        link.publish != nullptr, view.valid, pawn != nullptr);

    std::string why;
    if (!s.on) {
        why = "off ([PowerWheel] on = 0)";
    } else if (link.publish == nullptr) {
        why = "the host is older than services v28 (close the game and redeploy the host)";
    } else if (!onFoot) {
        why = mode ? std::format("not on foot (game mode {})", static_cast<int>(*mode)) : std::string("no player");
    } else if (link.menuOpen) {
        why = "the VR settings or omni-tool rail is open";
    } else if (gConsoleCancel) {
        why = "closed from the console";
    } else if (!gConsole && !view.valid) {
        why = "no head-tracked world view (a menu, a flat screen or VR off)";
    } else if (!gConsole && !controllers.active) {
        why = "the controllers aren't active";
    } else if (!gConsole && !left.gripValid) {
        why = "the left controller isn't tracked";
    } else if (squad_weapons::IsOpen()) {
        why = "the squad's weapon wheel is open";
    } else if (squad_power_wheel::IsOpen()) {
        why = "the squad's power wheel is open";
    } else if (!CallBool(PlayerInput(controller), gIsCombatEnabledFn)) {
        why = "powers can't be used here (combat is disabled)";
    }
    bool const allowed = why.empty();
    gConsoleCancel = false;
    gWhy = allowed ? std::string("ready") : why;

    bool const xHeld = (controllers.active && left.primary) || gConsoleHold;
    if (allowed && (gMachine.open || (xHeld && !gMachine.buttonWas))) {
        RefreshRoster(pawn, gShowUnlearned, !gMachine.open);
    }
    std::vector<float> const angles = pw::Angles(static_cast<int>(gRoster.size()));

    pw::MachineInput in;
    in.time = gClock;
    in.allowed = allowed && !gRoster.empty() && !gRosterChanged;
    in.button = xHeld;
    in.moreIndex = gPage.more;
    if (controllers.active) {
        in.stickX = left.stickX;
        in.stickY = left.stickY;
        in.trigger = left.trigger;
        in.grip = left.squeeze;
    }
    if (gMachine.open && left.gripValid && controllers.active) {
        in.handValid = true;
        in.hand = pw::InPlane(gView.pose, left.grip.position);
    }
    if (gConsoleHand) {
        in.handValid = true;
        in.hand = *gConsoleHand;
    }
    int const selectedBefore = gMachine.selected;
    pw::Event const event = pw::Step(gMachine, in, angles, s);
    if (gConsolePick && gMachine.open) {
        int const pick = std::clamp(*gConsolePick, -1, static_cast<int>(gRoster.size()) - 1);
        if (pick != gMachine.selected) {
            gMachine.selected = pick;
            gMachine.selectedAt = gClock;
        }
    }

    switch (event) {
    case pw::Event::PageChanged:
        ++gPage.index;
        RefreshRoster(pawn, gShowUnlearned, false);
        gConsolePick.reset();
        gLastEvent = std::format("page {}/{}", gPage.index + 1, gPage.pages);
        if (link.haptic != nullptr && s.haptic > 0) link.haptic(0, 0.035f, s.haptic);
        break;
    case pw::Event::Opened: {
        ++gOpened;
        gConsolePick.reset();
        XrVector3f eye{0.0f, 1.6f, 0.0f};
        XrVector3f forward{0.0f, 0.0f, -1.0f};
        if (view.valid) {
            eye = view.head.position;
            forward = HeadForwardFlat(view.head.orientation);
        }
        XrVector3f palm{eye.x + forward.x * 0.42f, eye.y - 0.28f, eye.z + forward.z * 0.42f};  // no tracked hand: in front, low
        char const* from = "in front of the head (no tracked left hand)";
        if (left.gripValid && controllers.active) {
            palm = left.grip.position;
            from = "the left palm";
        }
        gView = {};
        gView.pose = pw::Place(palm, eye, s.towardM);
        gView.serial = gMachine.serial;
        ++gHintShown;
        std::string names;
        for (Power const& p : gRoster) {
            if (pw::IsNoPower(p.label.c_str())) {
                names += std::string(names.empty() ? "" : ", ") + p.info->name;
                continue;
            }
            names += (names.empty() ? "" : ", ") + std::string(p.info->name) + (p.enabled ? "" : " (disabled)") +
                     std::format(" [{}]", EnabledChecks(p)) +
                     (p.cooldown > 0.0f ? std::format(" (cooling, {:.0f}% to go)", p.cooldown * 100.0f) : std::string());
        }
        log::Info("power wheel: opened #{} at {} ({:.2f}, {:.2f}, {:.2f}) m, {:.2f} m wide, with {} power(s): {}", gMachine.serial, from,
            gView.pose.position.x, gView.pose.position.y, gView.pose.position.z, s.widthM, gRoster.size(), names);
        if (link.haptic != nullptr && s.haptic > 0.0f) {
            link.haptic(0, 0.02f, s.haptic * 0.6f);
        }
        gLastEvent = "opened";
        break;
    }
    case pw::Event::Equipped:
        ++gEquips;
        if (gMachine.equipped >= 0 && gMachine.equipped < static_cast<int>(gRoster.size())) {
            Power const& equipped = gRoster[static_cast<std::size_t>(gMachine.equipped)];
            Equip(controller, equipped);
            gLastEvent = std::string("equipped ") + equipped.info->name;
            // How to cast it, on a card where the wheel was: the first coachTimes equips of each power this session (not No power).
            pw::Coach const kind = pw::IsNoPower(equipped.info->label) ? pw::Coach::None
                : IsBiotics(equipped) ? (gBiotics ? pw::Coach::Biotics : pw::Coach::None)
                : pw::CoachFor(equipped.info->aim, gSelfGestures ? GestureFor(equipped) : pw::SelfGesture::None);
            int& shown = gCoachShown[equipped.info->label];
            if (s.coachTimes > 0 && shown < s.coachTimes && kind != pw::Coach::None) {
                ++shown;
                ++gCoachCount;
                gCoach = {kind, equipped.info->name, gClock, gCastCount};
                log::Info("power wheel: how to cast {} shown ({}; {} of {} this session)", equipped.info->name, pw::Name(kind), shown,
                    s.coachTimes);
            }
        }
        if (link.haptic != nullptr && s.haptic > 0.0f) {
            link.haptic(0, 0.06f, std::min(1.0f, s.haptic * 1.6f));
        }
        gHeldAfter = true;
        gConsoleHold = false;
        gConsoleHand.reset();
        gConsolePick.reset();
        gConsole = false;
        break;
    case pw::Event::Cancelled:
        ++gCancels;
        log::Info("power wheel: closed without a choice ({})", allowed ? "nothing picked" : gWhy);
        gLastEvent = "cancelled";
        gHeldAfter = true;
        gConsoleHold = false;
        gConsoleHand.reset();
        gConsolePick.reset();
        gConsole = false;
        break;
    case pw::Event::None:
        break;
    }
    if (gMachine.open && gMachine.selected != selectedBefore && gMachine.selected >= 0) {
        ++gPicks;
        if (link.haptic != nullptr && s.haptic > 0.0f) {
            link.haptic(0, 0.015f, s.haptic);
        }
    }
    if (gMachine.open && s.omniTool) {
        omni_tool::Request();  // the forearm wears the game's omni-tool gauntlet while the wheel is open (the world screens tick it)
    }
    if (gHeldAfter && !gMachine.open) {
        bool const still = controllers.active && (left.trigger > 0.2f || left.squeeze > 0.2f || left.primary);
        gHeldAfter = still;
    }

    // The how-to-cast card goes at the cast, after kCoachS, at the next opening, or off foot.
    if (gCoach.kind != pw::Coach::None) {
        // The Biotics/Tech card too goes at the first cast (the owner, 2026-12-20: it stayed far too long, 20 s through casts).
        bool const biotics = gCoach.kind == pw::Coach::Biotics;
        char const* gone = gCastCount > gCoach.casts ? "cast"
                        : gClock - gCoach.since > pw::CoachSeconds(gCoach.kind) ? "time"
                        : biotics && !gBiotics                   ? "the gestures' tile unequipped"
                        : gMachine.open                    ? "the wheel opened"
                        : !onFoot                          ? "not on foot"
                                                           : nullptr;
        if (gone != nullptr) {
            log::Info("power wheel: how to cast {} gone ({}, after {:.1f} s)", gCoach.name, gone, gClock - gCoach.since);
            gCoach = {};
            if (link.publish != nullptr && !gMachine.open) {
                pw::View closed = gView;
                closed.open = 0;
                closed.coach = 0;
                link.publish(&closed);
            }
        }
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    bool const canCast = onFoot && !link.menuOpen && s.on && link.publish != nullptr && CallBool(PlayerInput(controller), gIsCombatEnabledFn);
#else
    bool const canCast = onFoot;
#endif
    gArm = {};  // the arm's overlay: hidden unless the gestures' tick fills it this tick
    TickLock(link, view, controllers, controller, pawn, canCast);
    TickConfirmation(link, controllers);
    gView.self = gSelfView;
    gView.arm = gArm;
    // What the host draws.
    if (link.publish != nullptr) {
        if (gMachine.open) {
            pw::View& v = gView;
            v.open = 1;
            v.serial = gMachine.serial;
            v.count = static_cast<std::int32_t>(std::min<std::size_t>(gRoster.size(), pw::kMaxEntries));
            for (std::int32_t i = 0; i < v.count; ++i) {
                Power const& p = gRoster[static_cast<std::size_t>(i)];
                pw::ViewEntry& e = v.entries[i];
                e = {};
                std::snprintf(e.label, sizeof(e.label), "%s", p.info->name);
                e.icon = IconOf(p);
                e.discipline = p.info->discipline;
                e.enabled = p.enabled ? 1 : 0;
                e.cooldown = p.cooldown;
            }
            v.selected = gMachine.selected;
            v.selectedFor = static_cast<float>(gClock - gMachine.selectedAt);
            v.openFor = static_cast<float>(gClock - gMachine.openedAt);
            v.widthM = s.widthM;
            v.hand = in.handValid ? in.hand : pw::Vec2{};
            // Where the light comes from: the omni-tool's display as Shepard's hand shows it, in the left grip's frame
            // (plugin/PowerWheel puts it on the grip it has that frame, so it moves with the hand at once). None while no display
            // is on the arm, or while it's still far from the hand (its first transforms are the animation's arm).
            v.sourceValid = 0;
            if (controllers.active && left.gripValid) {
                std::optional<ue3::Vector> const display = omni_tool::DisplayWorld();
                std::optional<engine::TrackingFrame> const tracking = display ? view_anchor::Current() : std::nullopt;
                if (display && tracking) {
                    XrVector3f const local =
                        pw::ToFrame(left.grip, engine::ToTracking(*tracking, engine::UnrealVector{display->x, display->y, display->z}));
                    if (std::sqrt(local.x * local.x + local.y * local.y + local.z * local.z) < 0.30f) {
                        v.source = local;
                        v.sourceValid = 1;
                        if (gSourceLogged != gMachine.serial) {
                            gSourceLogged = gMachine.serial;
                            log::Info("power wheel: #{} its light comes from the omni-tool's display, ({:.1f}, {:.1f}, {:.1f}) cm from the "
                                      "left grip in its frame", gMachine.serial, local.x * 100.0f, local.y * 100.0f, local.z * 100.0f);
                        }
                    }
                }
            }
            v.emblem = s.emblem ? 1 : 0;
            v.upperCase = s.upperCase ? 1 : 0;
            v.hint = gHintShown <= s.hintOpenings ? 1 : 0;
            link.publish(&v);
        } else if (gCoach.kind != pw::Coach::None) {
            pw::View coached = gView;
            coached.open = 0;
            coached.coach = static_cast<std::uint8_t>(gCoach.kind);
            coached.coachFor = static_cast<float>(gClock - gCoach.since);
            std::snprintf(coached.coachName, sizeof(coached.coachName), "%s", gCoach.name.c_str());
            if (gCoach.kind == pw::Coach::Biotics) {
                for (int g = 0; g < bio::kGestures; ++g) {
                    auto const& p = gBioPowers[static_cast<std::size_t>(g)];
                    std::snprintf(coached.coachBiotics[g], sizeof(coached.coachBiotics[g]), "%s", p ? p->info->name : "");
                }
                coached.coachTrigger = gBioSettings.requireTrigger ? 1 : 0;
                coached.coachTech = gBioKind == bio::Kind::Tech ? 1 : 0;
            }
            link.publish(&coached);
        } else {
            pw::View closed = gView;
            closed.open = 0;
            closed.coach = 0;
            link.publish(&closed);
        }
    }
    // The omni-tool gauntlet on the forearm for a power that uses it: while it's aimed or gestured, and 2.5 s after its cast.
    if (onFoot && (gOmniAiming || (gLastCastUsesOmniTool && gClock - gPushCastAt < 2.5))) {
        omni_tool::Request();
    }
}

void AdjustPad(gamepad::Options& options) {
    options.handPowerWheel = gPadOn;  // reserved independently of Throwables and of the open-wheel controls
    if (gPadOn) {
        options.grenadeButton = false;  // X is the wheel's on foot (the physical throw stays)
    }
    if (gMachine.open) {
        options.powerWheel = true;  // the left stick, L3, X, the left trigger and grip are its own
    }
    if (gBioTriggerOwned || (gBioTriggerArmed && !gBioTriggerDown)) {
        // The biotics' focus: the game sees neither LB (the weapon wheel's hold, ME1's tap swap, ME2's power shortcut) nor LT
        // from this pull. Withheld before the pull too while the hand is free (armed): the host builds the pad from the flags
        // of the mod's last tick, so a pull claimed only on its first tick reached the game as LB for that frame, which on ME2
        // cast the game's mapped power and spent the shared cooldown under every gesture (research/88 section 11).
        options.leftTriggerShoulder = false;
        options.leftTrigger = false;
    }
    if (gChestTriggerOwned || (gChestTriggerArmed && !gBioTriggerDown)) {
        // First Aid's press: the game sees neither from this pull (withheld before it too, as the biotics' focus above), so its LB
        // shortcut can't cast the mapped First Aid with the hand anywhere but on the chest.
        options.leftTriggerShoulder = false;
        options.leftTrigger = false;
    }
}

bool IsOpen() {
    return gMachine.open;
}

bool OwnsLeftHand() {
    return gMachine.open || gHeldAfter || gBioTriggerOwned || gChestTriggerOwned;
}

std::string Console(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    if (verb == "open") {
        gConsole = true;
        gConsoleHold = true;
        return "power wheel: X held from the console (no controllers needed); `mevr powerwheel hand x y`, `pick n`, `equip`, `close`";
    }
    if (verb == "hand") {
        float x = 0.0f;
        float y = 0.0f;
        words >> x >> y;
        gConsoleHand = pw::Vec2{x, y};
        return std::format("power wheel: the hand {:.3f}, {:.3f} m from the wheel's centre", x, y);
    }
    if (verb == "pick") {
        int n = -1;
        words >> n;
        gConsolePick = n;
        return std::format("power wheel: tile {} picked", n);
    }
    if (verb == "equip") {
        gConsoleHold = false;  // X let go: the pick is equipped (if the wheel was held open longer than a tap)
        return "power wheel: X let go";
    }
    if (verb == "close") {
        gConsoleCancel = true;
        gConsoleHold = false;
        return "power wheel: closing";
    }
    if (verb == "push") {
        std::string word;
        if (words >> word && word == "marked") {
            // (tests: tools/power-arc-cover.ps1) A push on the first tick the marker shows a hostile behind cover with nothing locked,
            // within the seconds given: what the marker showed is what the push takes.
            double seconds = 2.0;
            words >> seconds;
            gPushMarkedUntil = gClock + std::clamp(seconds, 0.1, 30.0);
            return std::format("power wheel: a push once the marker shows a hostile behind cover (within {:.1f} s)", seconds);
        }
        gConsolePush = true;
        return "power wheel: a push on the next tick (casts the equipped power at the lock)";
    }
    if (verb == "freeze") {
        std::vector<double> at;
        std::string word;
        bool off = false;
        while (words >> word) {
            if (word == "off") {
                off = true;
                break;
            }
            if (auto const v = ini::Number(word); v && *v >= 0.0) {
                at.push_back(*v);
            }
        }
        if (off || !at.empty()) {
            std::sort(at.begin(), at.end());
            gCastFreezeAt = off ? std::vector<double>{} : std::move(at);
            gCastWorldS = -1.0;   // from the next cast on
            gCastFreezeNext = 0;
        }
        std::string list;
        for (double const v : gCastFreezeAt) list += std::format(" {:.3f}", v);
        return gCastFreezeAt.empty() ? std::string("power wheel: no freeze after casts")
                                     : std::format("power wheel: the game paused at{} s after every cast ({} freezes so far)", list, gCastFreezes);
    }
    if (verb == "arc") {
        std::string what;
        words >> what;
        if (what == "on" || what == "off" || what == "auto") {
            gArcOverride = what == "auto" ? -1 : what == "on" ? 1 : 0;
            gSettingsAtMs = 0;  // read again on the next tick
            return std::format("power wheel: the way round cover {} (this session)", what == "auto" ? "as the setting says" : what);
        }
        if (what == "force") {
            std::string side;
            float bend = 0.3f;
            words >> side >> bend;
            return power_arc::Force(side, bend);
        }
        if (what == "find") {
            double maxM = 12.0;
            words >> maxM;
            std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
            ue3::Object* const pawn = ue3::runtime::Up() ? player::Pawn(player::Controller()) : nullptr;
            if (!frame || pawn == nullptr) {
                return std::format("power arc: find: no {}", !frame ? "head-tracked view" : "player pawn");
            }
            // From where the bolt leaves: about a palm below and ahead of the eyes.
            engine::UnrealVector const from{frame->headWorld.x, frame->headWorld.y, frame->headWorld.z - 30.0};
            return power_arc::FindBehindCover(pawn, from, std::clamp(maxM, 4.0, 34.0));
        }
        return "power arc: " + power_arc::StatusJson();
    }
    if (verb == "charge") {
        std::string rest;
        std::getline(words, rest);
        return biotic_charge::Command(rest);  // ME2's Biotic Charge: its check's verdicts, `impact on|off`
    }
    if (verb == "arm") {
        // `mevr powerwheel arm [emblems new|old|off|default] [energy new|old|both|off|default]`: which arm, for the session.
        std::string what, value;
        while (words >> what >> value) {
            if (what == "emblems") {
                arm::Emblems e{};
                if (value == "default") gArmEmblemsOverride.reset();
                else if (arm::ParseEmblems(value, e)) gArmEmblemsOverride = e;
                else return "power wheel: arm emblems new|old|off|default";
            } else if (what == "energy") {
                arm::Energy g{};
                if (value == "default") gArmEnergyOverride.reset();
                else if (arm::ParseEnergy(value, g)) gArmEnergyOverride = g;
                else return "power wheel: arm energy new|old|both|off|default";
            } else {
                return "power wheel: arm [emblems new|old|off|default] [energy new|old|both|off|default]";
            }
        }
        return std::format("power wheel: arm {}: emblems {}{}, energy {}{}; drawn: {}{}{}{}; the shell {}; the look {}", gArmOn ? "on" : "off (armOverlay = 0)",
            arm::Name(gArmEmblemsOverride.value_or(gArmEmblems)), gArmEmblemsOverride ? " (this session)" : "",
            arm::Name(gArmEnergyOverride.value_or(gArmEnergy)), gArmEnergyOverride ? " (this session)" : "",
            gArmChoice.shellEmblems ? "the shell's emblems " : "", gArmChoice.shellEnergy ? "the shell's strands " : "",
            gArmChoice.floatingBadges ? "the floating badges " : "", gArmChoice.gazeEnergy ? "the energy by the gaze" : "",
            arm_fx_probe::PlayerArmReady() ? "ready for what Shepard wears" : "missing for what Shepard wears (the old ones stand in)", gArmDiag);
    }
    if (verb == "anyplace") {
        std::string state;
        words >> state;
        gAnyPlace = state != "off";
        return std::format("power wheel: a target power with no enemy locked {} (tests)", gAnyPlace ? "flies to where the ray lands" : "is refused");
    }
    if (verb == "aimhead") {
        std::string state;
        words >> state;
        gAimHead = state != "off";
        return std::format("power wheel: the head's ray {} the left hand's for the lock (tests)", gAimHead ? "stands in for" : "no longer stands in for");
    }
    if (verb == "selfcast") {
        gConsoleSelfCast = true;
        return "power wheel: the equipped self-cast power's gesture on the next tick (tests)";
    }
    if (verb == "unarmed") {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        return "power wheel: this sequel leaves unarmed release and animation to the game";
#else
        std::string state;
        words >> state;
        if (state == "finish") {
            // `mevr powerwheel unarmed finish on|off` (tests): its finished power's animation flags cleared, or the game's 3 s wait.
            std::string which;
            words >> which;
            gUnarmedFinish = which != "off";
            return std::format("power wheel: a weapon-away cast's finished power {} (ended early {} times)",
                gUnarmedFinish ? "has its animation flags cleared at once" : "waits the game's 3 s", gUnarmedFinishes);
        }
        gUnarmedRelease = state != "off";
        return std::format("power wheel: a cast with the weapon away {}", gUnarmedRelease ? "gets the release from the mod" : "is left to the game");
#endif
    }
    if (verb == "bolt") {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        return "power wheel: this sequel uses its native projectiles and effects";
#else
        std::string state;
        words >> state;
        if (state == "speed") {
            words >> gBoltTestSpeed;
        } else if (!state.empty()) {
            gBoltOn = state != "off";
        }
        return std::format("power wheel: the bolt from the hand is {} (a prototype); {} bolts; last: {}", gBoltOn ? "on" : "off", gBolts,
            gLastBolt);
#endif
    }
    if (verb == "vfx") {
        std::string scope;
        words >> scope;
        return VfxMap(scope == "all");
    }
    if (verb == "biotic" || verb == "biotics" || verb == "tech") {
        // `mevr powerwheel biotics` / `tech`: that tile's assignment; `mevr powerwheel biotic <lift|push|pull|shield...>`: that
        // gesture now, for whichever tile is equipped (tests).
        bio::Kind const kind = verb == "tech" ? bio::Kind::Tech : bio::Kind::Biotics;
        std::string which;
        words >> which;
        if (verb != "biotic" && (which == "on" || which == "off" || which == "auto")) {
            // (tests, this session only, never written: the VFX audit casts every biotic power from its own tile)
            (kind == bio::Kind::Tech ? gTechOverride : gBioOverride) = which == "auto" ? -1 : which == "on" ? 1 : 0;
            gSettingsAtMs = 0;  // read again on the next tick
            return std::format("power wheel: {} by gesture {} for this session (tests)", bio::KindName(kind),
                which == "auto" ? "as the setting says" : which);
        }
        if (!which.empty()) {
            for (int g = 0; g < bio::kGestures; ++g) {
                if (which == bio::Name(bio::FromIndex(g))) {
                    gConsoleBiotic = bio::FromIndex(g);
                    return std::format("power wheel: a {} on the next tick{}", which,
                        gBiotics ? std::format(" ({})", bio::KindTitle(gBioKind)) : std::string(" (no gestures' tile is equipped: nothing)"));
                }
            }
            return "power wheel: biotic lift | push | pull | shield | slam | fistlift | fistpush | fistpull | fistslam";
        }
        ue3::Object* const controller = ue3::runtime::Up() ? player::Controller() : nullptr;
        ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
        auto const assigned = pawn != nullptr ? AssignBiotics(ReadRoster(pawn, false), kind) : decltype(gBioPowers){};
        bool const here = gBiotics && gBioKind == kind;
        std::string out = std::format("power wheel: {} by gesture {}, {}; {}; the grace {:.2f} s ({} casts on it), the hand's "
                                      "feel {} ({} wound up past half and not cast)",
            bio::KindName(kind), KindOn(kind) ? "on" : kind == bio::Kind::Tech ? "off (tech = 0)" : "off (biotics = 0)",
            here ? "equipped" : gBiotics ? std::format("not equipped ({} is)", bio::KindTitle(gBioKind)) : std::string("not equipped"),
            DescribeBiotics(assigned), gBioSettings.focusGraceS, gBioGraced, gBioHapticsOn ? "on" : "off (bioticHaptics = 0)",
            gBioNearMisses);
        for (int g = 0; g < bio::kGestures; ++g) {
            bio::Gesture const gesture = bio::FromIndex(g);
            out += std::format("\n  {}: {} ([PowerWheel] {} = {}; auto tries", bio::Name(gesture), bio::HowTo(gesture),
                bio::Key(gesture, kind), KindKeys(kind)[static_cast<std::size_t>(g)]);
            auto const& candidates = bio::AutoCandidates(kBioGame, gesture, kind);
            for (char const* c : candidates) out += std::format(" {}", c);
            out += std::format("{}); cast {}, refused {}", candidates.empty() ? " nothing on this game" : "", gBioCasts[static_cast<std::size_t>(g)],
                gBioRefused[static_cast<std::size_t>(g)]);
        }
        return out + "\n  last: " + gBioLast;
    }
    if (verb == "lock") {
        ue3::Object* const liveTarget = gTarget.Live();
        std::string out = std::format("power wheel: lock {}; target {}{}; place {}; last cast: {}", gLockWhy, NameOf(liveTarget),
            liveTarget == nullptr ? "" : gLock.gun ? " (your gun's target)" : gLock.automatic ? " (automatic)" : "",
            gPlace ? std::format("({:.0f}, {:.0f}, {:.0f})", gPlace->x, gPlace->y, gPlace->z) : std::string("none"), gLastCast);
        out += std::format("\n  the marker shows {}; the push would seek {} (shown {}, taken {}; {} searches, {:.2f} ms each, {:.2f} at most)",
            pw::Name(gPick), gSought.pawn != nullptr ? gSoughtLast : std::string("nothing"), gSoughtShows, gSoughtTaken, gSoughtSearches,
            gSoughtSearches > 0 ? gSoughtMsSum / static_cast<double>(gSoughtSearches) : 0.0, gSoughtMsMax);
        out += std::format("\n  last scan: {} pawns, {} awake, {} near the ray or gaze and in range, {} hostile{}", gScanPawns, gScanAwake,
            gScanNear, gScanHostile, gScanNote);
        for (Seen const& seen : gSeen) {
            out += std::format("\n  {}: {:.1f} m, {:.1f} deg from the hand, {:.1f} from the gaze, {}", NameOf(seen.pawn), seen.distanceM, seen.angleDeg,
                seen.gazeDeg, seen.visible ? "in sight" : "blocked");
        }
        return out;
    }
    if (verb == "unlearned") {
        std::string state;
        words >> state;
        gShowUnlearned = state != "off";
        return std::format("power wheel: untrained powers {} the wheel (tests)", gShowUnlearned ? "on" : "off");
    }
    if (verb == "cast") {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        return "power wheel: use selfcast or push for the equipped power";
#else
        ue3::Object* const controller = ue3::runtime::Ready() ? player::Controller() : nullptr;
        ue3::Object* const manager = controller != nullptr ? gGameModeManager.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
        ue3::TArray<ue3::Object*> const* const modes = manager != nullptr ? gGameModes.In<ue3::TArray<ue3::Object*>>(manager) : nullptr;
        ue3::Object* mode = nullptr;
        for (int i = 0; modes != nullptr && i < modes->Count(); ++i) {
            if (modes->data[i] != nullptr && ue3::IsA(modes->data[i], gGameModeDefault)) {
                mode = modes->data[i];
            }
        }
        ue3::Function* const function = gTryUseMappedPowerFn.Get();
        if (mode == nullptr || function == nullptr) {
            return "power wheel: no SFXGameModeDefault (or its TryUseMappedPower) to cast through";
        }
        ue3::Params parms(ue3::runtime::Get(), function);
        ue3::runtime::Call(mode, function, parms);
        return std::format("power wheel: SFXGameModeDefault.TryUseMappedPower called (the mapped power is {})", MappedPower(controller));
#endif
    }
    if (verb == "roster") {
        ue3::Object* const controller = ue3::runtime::Up() ? player::Controller() : nullptr;
        ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
        if (pawn == nullptr) {
            return "power wheel: no player pawn";
        }
        std::vector<Power> const roster = ReadRoster(pawn, true);
        std::string out = std::format("power wheel: {} power(s); mapped power {}", roster.size(), MappedPower(controller));
        for (Power const& p : roster) {
            if (pw::IsNoPower(p.label.c_str())) {
                out += std::format("\n  {}: the last tile, back to neutral", p.info->name);
                continue;
            }
            out += std::format("\n  {} ({}): {} ({}), {:.0f}% of its cooldown to go", p.info->name,
                p.label, p.enabled ? "enabled" : "disabled", EnabledChecks(p), p.cooldown * 100.0f);
#if defined(MEVR_GAME_LE2)
            // How the push casts it, and the game's own kind behind that (lane BETA6: PowerType 3, PARTY, is cast on yourself).
            out += p.info->aim == pw::Aim::None ? ", cast on yourself" : p.info->aim == pw::Aim::Target ? ", at a target" : ", at a target or a place";
            if (auto const type = sequel_powers::powerType.Read<std::uint8_t>(p.object)) out += std::format(" (PowerType {})", *type);
#endif
        }
        return out;
    }
    return StatusJson();
}

std::string StatusJson() {
    std::string roster;
    for (Power const& p : gRoster) {
        roster += (roster.empty() ? "" : ", ") + json::JsonString(p.info->name);
    }
    // Up(), not Ready(): this runs on every game (the sequels' wheel keeps its own selection; ME1 reads the game's mapped power).
    ue3::Object* const controller = ue3::runtime::Up() ? player::Controller() : nullptr;
    ue3::Object* const liveTarget = gTarget.Live();
    return std::format("{{\"on\": {}, \"why\": {}, \"open\": {}, \"toggled\": {}, \"serial\": {}, \"roster\": [{}], \"selected\": {}, "
                       "\"hand\": [{}, {}], \"pose\": [{}, {}, {}], \"equipped\": {}, \"mappedPower\": {}, \"last\": {}, \"opened\": {}, "
                       "\"equips\": {}, \"cancels\": {}, \"picks\": {}, \"gesture\": {}, \"gestureTarget\": [{}, {}, {}], "
                       "\"lock\": {{\"why\": {}, \"target\": {}, \"automatic\": {}, \"gun\": {}, \"seen\": {}, \"locks\": {}, "
        "\"pushes\": {}, \"casts\": {}, \"refused\": {}, \"lastCast\": {}, \"pick\": {}, \"sought\": {}, \"soughtHidden\": {}, "
        "\"soughtShows\": {}, \"soughtTaken\": {}, \"soughtSearches\": {}, \"soughtMsMax\": {}}}, \"castFreeze\": {{\"moments\": {}, \"freezes\": {}, "
        "\"last\": {}, \"power\": {}}}, \"biotics\": {}, \"lent\": {}, \"arm\": {}}}",
        gSettings.on ? "true" : "false", json::JsonString(gWhy), gMachine.open ? "true" : "false", gMachine.toggled ? "true" : "false",
        gMachine.serial, roster, gMachine.selected, json::JsonNumber(gView.hand.x), json::JsonNumber(gView.hand.y),
        json::JsonNumber(gView.pose.position.x), json::JsonNumber(gView.pose.position.y), json::JsonNumber(gView.pose.position.z),
        json::JsonString(gEquipped), json::JsonString(MappedPower(controller)), json::JsonString(gLastEvent), gOpened, gEquips, gCancels,
        gPicks, json::JsonString(gEquipped.empty() ? "none" : pw::Name(pw::SelfGestureFor(gEquipped.c_str()))),
        json::JsonNumber(gSelfView.target.x), json::JsonNumber(gSelfView.target.y), json::JsonNumber(gSelfView.target.z),
        json::JsonString(gLockWhy), json::JsonString(NameOf(liveTarget)), liveTarget != nullptr && gLock.automatic ? "true" : "false",
        liveTarget != nullptr && gLock.gun ? "true" : "false", gSeen.size(), gLocks, gPushes, gCastCount, gRefused,
        json::JsonString(gLastCast), json::JsonString(pw::Name(gPick)), json::JsonString(NameOf(gSought.pawn)),
        gSought.pawn != nullptr && !gSought.seen.visible ? "true" : "false", gSoughtShows, gSoughtTaken, gSoughtSearches,
        json::JsonNumber(gSoughtMsMax), gCastFreezeAt.size(), gCastFreezes, json::JsonNumber(gLastCastFreezeS),
        json::JsonString(gCastFreezePower),
        std::format("{{\"on\": {}, \"techOn\": {}, \"equipped\": {}, \"tile\": {}, \"focus\": {}, \"powers\": {}, \"casts\": [{}], "
                    "\"refused\": [{}], \"last\": {}}}",
            gBioSettings.on ? "true" : "false", gTechOn ? "true" : "false", gBiotics ? "true" : "false",
            json::JsonString(gBiotics ? bio::KindName(gBioKind) : "none"), gBioTriggerOwned ? "true" : "false",
            json::JsonString(DescribeBiotics(gBioPowers)), JoinCounts(gBioCasts, ", "), JoinCounts(gBioRefused, ", "),
            json::JsonString(gBioLast)),
        // Shepard's targeting lent to the squad's power wheel (game/SquadPowerWheel).
        std::format("{{\"power\": {}, \"ready\": {}, \"ray\": {}, \"locks\": {}, \"taken\": {}}}",
            json::JsonString(gLent && gLent->info != nullptr ? gLent->info->name : "none"), gLentReady ? "true" : "false",
            json::JsonString(gLentRaised ? "left hand" : "head"), gLentLocks, gLentTaken),
        gArmDiag);
}

void LogStats() {
    log::Info("power wheel: {}; opened {}, equipped {}, closed unequipped {}, picks {}; last equipped {}; lock {}: {} locks, {} pushes, "
              "{} casts, {} refused; last: {}", gWhy, gOpened, gEquips, gCancels, gPicks, gEquipped.empty() ? "none" : gEquipped, gLockWhy,
        gLocks, gPushes, gCastCount, gRefused, gLastCast);
    if (gSoughtSearches > 0) {
        log::Info("power wheel: enemy first: {} hostiles shown as the push's with nothing locked, {} taken by a cast; the marker's "
                  "searches {} ({:.2f} ms each, {:.2f} at most); last: {}", gSoughtShows, gSoughtTaken, gSoughtSearches,
            gSoughtMsSum / static_cast<double>(gSoughtSearches), gSoughtMsMax, gSoughtLast);
    }
    if (gBioSettings.on || gTechOn) {
        log::Info("power wheel: gestures ({}{}{}): {} equipped: {}; casts (lift push pull shield slam, fist lift push pull slam) {}, "
                  "refused {}; last: {}",
            gBioSettings.on ? "biotics" : "", gBioSettings.on && gTechOn ? ", " : "", gTechOn ? "tech" : "",
            gBiotics ? bio::KindTitle(gBioKind) : "nothing", DescribeBiotics(gBioPowers), JoinCounts(gBioCasts, " "),
            JoinCounts(gBioRefused, " "), gBioLast);
    }
    if (gArmOn && gArmShows > 0) {
        log::Info("power wheel: the arm's overlay shown {} time(s) (armOverlay; research/88 section 16)", gArmShows);
    }
    biotic_charge::LogStats();
}

void Shutdown(Link const& link) {
    if (link.publishLock != nullptr) {
        pw::LockView none;
        link.publishLock(&none);
    }
    if (link.publish != nullptr && gMachine.open) {
        pw::View closed = gView;
        closed.open = 0;
        link.publish(&closed);
    }
    gMachine = {};
    gBiotics = false;
    gBioPowers = {};
    gBioPawn = {};
    gUnarmedPawn = {};
    gLentPawn = {};
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    gLe2SelectionPawn = {};
    gLe2SelectionManager = {};
#endif
    gRoster.clear();
    gFullRoster.clear();
    gPage = {};
    gRosterChanged = false;
    gSought = {};
    gNoWay.clear();
    gTarget = {};
    gLock = {};
    gLent.reset();
    gLentName.clear();
    gLentReady = false;
    biotic_charge::Shutdown();
}

// ---- The squad's power wheel (game/SquadPowerWheel) ------------------------------------------------------------------------

namespace {
#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
// ME1: a squadmate's power the table doesn't know by its own label may be the player's under a henchman's suffix
// ("..._NPC", "..._Henchman"); else it's left off the squad's wheel (melee, healing, the armour emitter, as on the player's),
// named once in the log so a missing power can be added to the table.
std::vector<std::string> gSquadUnknown;
pw::PowerInfo const* Me1SquadInfo(std::string const& label) {
    if (pw::PowerInfo const* const known = pw::FindPower(label.c_str())) {
        return known;
    }
    // A henchman's own name for a player's power (seen on Ashley at UNC20, 2026-12-01: `mevr squadpowers roster`).
    static constexpr std::pair<std::string_view, char const*> kAliases[] = {{"BW_Carnage_NPC", "BW_CarnageSetup"}};
    for (auto const& [henchman, player] : kAliases) {
        if (label == henchman) {
            return pw::FindPower(player);
        }
    }
    for (std::string_view const suffix : {"_NPC", "_Npc", "_npc", "_Henchman", "_HM"}) {
        if (label.size() > suffix.size() && label.ends_with(suffix)) {
            std::string const base = label.substr(0, label.size() - suffix.size());
            if (pw::PowerInfo const* const known = pw::FindPower(base.c_str())) {
                return known;
            }
        }
    }
    if (std::find(gSquadUnknown.begin(), gSquadUnknown.end(), label) == gSquadUnknown.end()) {
        gSquadUnknown.push_back(label);
        log::Info("power wheel: a squadmate's {} isn't in the power table: not on the squad's wheel", label);
    }
    return nullptr;
}
#endif
}  // namespace

std::vector<SquadPower> SquadRoster(ue3::Object* pawn) {
    std::vector<SquadPower> out;
    if (!ue3::runtime::IsAlive(pawn)) {
        return out;
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    for (Power const& p : ReadRoster(pawn, false)) {
        if (p.info == nullptr || pw::IsNoPower(p.label.c_str())) {
            continue;
        }
#if defined(MEVR_GAME_LE2)
        // The player's roster dims an ammo power for Shepard's held weapon (Le2Power): a squadmate's isn't Shepard's.
        bool const enabled = p.enabledCount > 0 && p.gameEnabled.value_or(true);
#else
        bool const enabled = p.enabled;
#endif
        out.push_back({p.object, p.name, p.label, p.info, p.cooldown, enabled, IconOf(p)});
    }
#else
    ue3::Object* const behavior = gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr);
    auto const list = behavior != nullptr ? gPowers.ElementsOf(behavior) : std::nullopt;
    if (!list) {
        return out;
    }
    for (std::int32_t i = 0; i < list->count && i < 64; ++i) {
        void* const slot = list->At(i);
        ue3::Object* const power = slot != nullptr ? *static_cast<ue3::Object**>(slot) : nullptr;
        if (power == nullptr || !ue3::runtime::IsAlive(power)) {
            continue;
        }
        Power p;
        p.object = power;
        p.name = gPowerName.Read<ue3::Name>(power).value_or(ue3::Name{});
        p.label = ue3::runtime::NameText(p.name);
        p.enabledCount = gEnabledCount.Read<std::int32_t>(power).value_or(-1);
        if (p.label.empty() || p.label == "None" || p.enabledCount == 0) {
            continue;  // not trained
        }
        p.info = Me1SquadInfo(p.label);
        if (p.info == nullptr) {
            continue;
        }
        p.gameFrame = GameFrameOf(power, p.name);
        float const remaining = std::max(0.0f, gCooldownRemaining.Read<float>(power).value_or(0.0f));
        float const total = gTotalCooldown.Read<float>(power).value_or(0.0f);
        p.cooldown = total > 0.01f ? std::clamp(remaining / total, 0.0f, 1.0f) : (remaining > 0.0f ? 1.0f : 0.0f);
        p.cooldownS = std::max(0.0f, remaining);
        p.suppressed = gSuppressed.Read<std::int32_t>(power).value_or(-1);
        ReadEnabled(p, power);
        out.push_back({p.object, p.name, p.label, p.info, p.cooldown, p.enabled, IconOf(p)});
    }
    std::stable_sort(out.begin(), out.end(), [](SquadPower const& a, SquadPower const& b) { return a.info->discipline < b.info->discipline; });
#endif
    return out;
}

std::string SquadRosterDump(ue3::Object* pawn) {
    if (!ue3::runtime::IsAlive(pawn)) {
        return "no pawn";
    }
    std::string out;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    for (Power const& p : ReadRoster(pawn, true)) {
        if (p.info == nullptr || pw::IsNoPower(p.label.c_str())) {
            continue;
        }
        out += std::format("{}{} ({}: learned {}, IsEnabled {}, cooling {:.0f}%)", out.empty() ? "" : "; ", p.info->name, p.label,
            p.enabledCount > 0, p.gameEnabled.value_or(true), p.cooldown * 100.0f);
    }
#else
    ue3::Object* const behavior = gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr);
    auto const list = behavior != nullptr ? gPowers.ElementsOf(behavior) : std::nullopt;
    if (!list) {
        return "no behaviour or no m_powers";
    }
    for (std::int32_t i = 0; i < list->count && i < 64; ++i) {
        void* const slot = list->At(i);
        ue3::Object* const power = slot != nullptr ? *static_cast<ue3::Object**>(slot) : nullptr;
        if (power == nullptr || !ue3::runtime::IsAlive(power)) {
            continue;
        }
        std::string const label = ue3::runtime::NameText(gPowerName.Read<ue3::Name>(power).value_or(ue3::Name{}));
        std::int32_t const rank = gEnabledCount.Read<std::int32_t>(power).value_or(-1);
        pw::PowerInfo const* const info = label.empty() || label == "None" ? nullptr : Me1SquadInfo(label);
        Power p;
        p.enabledCount = rank;
        ReadEnabled(p, power);
        out += std::format("{}{} (m_nEnabled {}, {}, IsEnabled {}): {}", out.empty() ? "" : "; ", label, rank,
            info != nullptr ? std::format("the table's {}", info->name) : std::string("not in the table"), p.gameEnabled.value_or(true),
            info == nullptr ? "off (not in the table)" : rank == 0 ? "off (untrained)" : "on the wheel");
    }
#endif
    return out.empty() ? std::string("no powers") : out;
}

void Lend(std::optional<Lent> const& power) {
    if (!power && gLent) {
        // Given back: Shepard's targeting starts afresh (the squad's target isn't the equipped power's).
        gLock = {};
        gTarget = {};
        ClearSought("the squad's power wheel gave the targeting back");
        gLentName.clear();
        gLentReady = false;
    }
    gLent = power && power->info != nullptr ? power : std::nullopt;
}

AimTaken TakeLentAim(std::string const& what) {
    AimTaken out;
    if (!gLent || !gLentReady || gLent->info == nullptr || gLent->info->aim == pw::Aim::None) {
        return out;
    }
    if (ue3::Object* const liveTarget = gTarget.Live()) {
        out.target = liveTarget;
        out.at = Plus(gTargetAt, {0.0, 0.0, kChestUnits});
        out.pick = pw::AimPick::Locked;
        log::Info("power wheel: {} takes the locked {} ({})", what, NameOf(liveTarget), LockWhy());
    } else if (ue3::Object* const lentPawn = gLentPawn.Live();
               lentPawn != nullptr) {
        if (auto found = TakeSought(lentPawn, gLentFrom, gLentDirection, true, what)) {
            out.target = found->seen.pawn;
            out.at = Plus(found->seen.at, {0.0, 0.0, kChestUnits});
            out.pick = pw::AimPick::Sought;
        } else if (gLent->info->aim == pw::Aim::Place && gPlace) {
            out.at = gPlace;
            out.pick = pw::AimPick::Place;
            log::Info("power wheel: {} takes the spot the {}'s ray meets ({:.0f}, {:.0f}, {:.0f})", what, gLentRaised ? "left hand" : "head",
                gPlace->x, gPlace->y, gPlace->z);
        }
    } else if (gLent->info->aim == pw::Aim::Place && gPlace) {
        out.at = gPlace;
        out.pick = pw::AimPick::Place;
        log::Info("power wheel: {} takes the spot the {}'s ray meets ({:.0f}, {:.0f}, {:.0f})", what, gLentRaised ? "left hand" : "head",
            gPlace->x, gPlace->y, gPlace->z);
    }
    if (out.pick != pw::AimPick::None) {
        ++gLentTaken;
    }
    return out;
}

ArmMeters ArmMetersNow() {
    ArmMeters out;
    if (!gBiotics) return out;
    out.tech = gBioKind == bio::Kind::Tech;
    out.shellLayers = gArmShellLayers;
    // A badge per gesture power on every game (the biotic arm v2's line, research/106): each shows its power's own cooldown as the
    // game reports it; on ME2 and ME3 each recharges on its own since research/107 (game/SequelCooldowns; the owner, 2026-12-02:
    // "fully adopt the idea of individual cooldowns like Mass Effect 1 has"), the one they share with individualCooldowns = 0.
    for (std::size_t g = 0; g < gBioPowers.size(); ++g) {
        auto const& p = gBioPowers[g];
        if (!p || out.count >= 9) continue;
        out.fill[out.count] = 1.0f - std::clamp(p->cooldown, 0.0f, 1.0f);
        out.icon[out.count] = IconOf(*p);
        out.gesture[out.count] = gArmGestureMarks ? static_cast<std::uint8_t>(g + 1) : std::uint8_t{0};
        out.seconds[out.count] = std::max(0.0f, p->cooldownS);
        ++out.count;
    }
    return out;
}

}  // namespace mevr::game::power_wheel
