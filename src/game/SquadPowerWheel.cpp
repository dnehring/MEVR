// SPDX-License-Identifier: MIT
// The squad's power wheel at the right hand (game/SquadPowerWheel.hpp).

#include "game/SquadPowerWheel.hpp"

#include "core/Log.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/MenuPause.hpp"
#include "game/Player.hpp"
#include "game/PowerWheel.hpp"
#include "game/SquadOrders.hpp"
#include "game/SquadPlace.hpp"
#include "game/SquadWeapons.hpp"
#include "game/ViewAnchor.hpp"
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "game/Le2Squad.hpp"
#endif
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <format>
#include <optional>
#include <sstream>
#include <vector>

namespace mevr::game::squad_power_wheel {

namespace spw = vr::squad_power_wheel;
namespace pw = vr::power_wheel;
namespace json = vr::test_request;

namespace {

constexpr int kHand = 1;                // the right hand's haptics
constexpr float kTowardM = 0.04f;       // the wheel's centre from the palm toward the eyes (the power wheel's)
constexpr double kRosterRefreshS = 0.25;
constexpr float kHaptic = 0.35f;        // the power wheel's tick and pulse strength
constexpr double kViewGraceS = 0.75;    // the head-tracked view may be missing this long while it's open (a long frame)

ue3::FieldRef gPlayerInput{"Engine.PlayerController", "PlayerInput", ue3::kEveryGame};
ue3::FunctionRef gIsCombatEnabledFn{"SFXGame.BioPlayerInput.IsCombatEnabled", ue3::kEveryGame};

// One tile: whose it is (the squad's own index, for the order; the pawn, for a weapon's), the squadmate's name and the power, or
// a weapon the squadmate carries (2026-12-03: the weapons' band beyond the powers).
struct Tile {
    int squadIndex = -1;
    ue3::Object* pawn = nullptr;
    std::string member;
    power_wheel::SquadPower power;  // a power's (info null for a weapon)
    int weapon = -1;                // a weapon's type (spw::WeaponLabel), -1 for a power
    bool inHand = false;            // the weapon the squadmate holds now
    bool IsWeapon() const { return weapon >= 0; }
    char const* Name() const { return IsWeapon() ? spw::WeaponLabel(weapon) : power.info != nullptr ? power.info->name : "?"; }
};

spw::Machine gMachine;
std::vector<Tile> gTiles;          // the layout's order: the left side's, then the right side's
spw::Layout gLayout;
std::vector<pw::Vec2> gCentres;    // each tile's centre in the wheel's plane (metres): the hand picks the one it is over
std::array<std::string, spw::kSides> gNames{};
int gSideCounts[spw::kSides] = {0, 0};
double gRosterAt = -1e9;
double gClock = 0.0;
XrPosef gPose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
float gTiltDeg = spw::kMinTiltDeg;    // the wheel leans back at least this (spw::Place; `mevr squadpowers tilt`)
float gWidthM = 0.42f;
double gRefusedAt = -1e9;
double gViewSeenAt = -1e9;         // the head-tracked view last seen (kViewGraceS)
bool gAskOpen = false;
bool gAskClose = false;
bool gPublished = false;           // the last view sent was open (one closed view follows the end)
bool gPaused = false;              // the pause is held for the wheel
pw::Vec2 gHand;                    // this tick's palm offset in the wheel's plane
std::string gWhy = "not started";  // why it can't open now ("ready")
std::string gLast = "none";        // the last opening's outcome

// The console's stand-ins (no tracked controllers): the wheel 0.40 m ahead of the eyes, the hand and stick it's given, A pressed
// for one tick.
struct Simulated {
    bool on = false;       // the last opening was the console's
    pw::Vec2 hand;
    float stickX = 0.0f;
    float stickY = 0.0f;
    int aTicks = 0;        // > 0: A held this many more ticks (the press), then let go
};
Simulated gSim;

unsigned gOpened = 0, gOrdered = 0, gRefusedOrders = 0, gCancelled = 0, gRefusedOpens = 0, gPicks = 0;

bool CombatEnabled(ue3::Object* controller) {
    ue3::Object* const input = controller != nullptr ? gPlayerInput.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    ue3::Function* const fn = gIsCombatEnabledFn.Get();
    if (!ue3::runtime::IsAlive(input) || fn == nullptr) {
        return false;
    }
    ue3::Params parms(ue3::runtime::Get(), fn);
    return ue3::runtime::Call(input, fn, parms) && parms.ReturnBool().value_or(false);
}

bool Living(squad_weapons::MemberView const& member) {
#if defined(MEVR_GAME_LE3)
    return le2_squad::RecipientReady(member.pawn);
#elif defined(MEVR_GAME_LE2)
    return le2_squad::Living(member.pawn);
#else
    return ue3::runtime::IsAlive(member.pawn) && (member.health < 0.0f || member.health > 0.0f);
#endif
}

// The two squadmates' powers, the first down the left side and the second down the right (the squad's order: ME1's d-pad left
// and right, the sequels' first and second henchman); then each one's carried weapons, in the band beyond their powers (the
// layout's order: the powers left then right, the weapons left then right).
void RefreshRoster() {
    gTiles.clear();
    gNames = {};
    gSideCounts[0] = gSideCounts[1] = 0;
    std::array<std::vector<Tile>, spw::kSides> weapons;
    std::array<std::vector<int>, spw::kSides> weaponTypes;
    std::vector<Tile> right;
    int side = 0;
    for (squad_weapons::MemberView const& member : squad_weapons::Members(true)) {
        if (side >= spw::kSides) {
            break;
        }
        if (!Living(member)) {
            continue;
        }
        std::vector<power_wheel::SquadPower> powers = power_wheel::SquadRoster(member.pawn);
        if (static_cast<int>(powers.size()) > spw::kMaxPerSide) {
            powers.resize(static_cast<std::size_t>(spw::kMaxPerSide));
        }
        std::vector<Tile> own;
        std::vector<int> types;
        for (int type = 0; type < spw::kWeaponTypes; ++type) {
            if ((member.carried & (1u << type)) != 0) {
                Tile t;
                t.squadIndex = member.squadIndex;
                t.pawn = member.pawn;
                t.member = member.name;
                t.weapon = type;
                t.inHand = member.current == type;
                own.push_back(std::move(t));
                types.push_back(type);
            }
        }
        if (powers.empty() && own.empty()) {
            continue;
        }
        gNames[static_cast<std::size_t>(side)] = member.name;
        gSideCounts[side] = static_cast<int>(powers.size());
        for (power_wheel::SquadPower& power : powers) {
            Tile t;
            t.squadIndex = member.squadIndex;
            t.pawn = member.pawn;
            t.member = member.name;
            t.power = std::move(power);
            (side == 0 ? gTiles : right).push_back(std::move(t));
        }
        weapons[static_cast<std::size_t>(side)] = std::move(own);
        weaponTypes[static_cast<std::size_t>(side)] = std::move(types);
        ++side;
    }
    gTiles.insert(gTiles.end(), right.begin(), right.end());
    for (std::vector<Tile>& own : weapons) {
        gTiles.insert(gTiles.end(), own.begin(), own.end());
    }
    gLayout = spw::MakeLayout(gSideCounts[0], gSideCounts[1], weaponTypes[0], weaponTypes[1]);
    if (gLayout.angles.size() < gTiles.size()) {
        gTiles.resize(gLayout.angles.size());  // never (a side has at most kMaxWeaponsPerSide types): the layout's count wins
    }
    gWidthM = gLayout.widthM;
    gCentres = spw::Centres(gLayout, gWidthM);
}

// Every squadmate's every power, on the wheel or not and why (power_wheel::SquadRosterDump).
std::string RosterDump() {
    std::string out;
    for (squad_weapons::MemberView const& member : squad_weapons::Members(true)) {
        out += std::format("{}{}{}: {}", out.empty() ? "" : "\n", member.name, Living(member) ? "" : " (down)",
            power_wheel::SquadRosterDump(member.pawn));
    }
    return out.empty() ? std::string("no squadmates") : out;
}

std::string RosterText() {
    std::string out;
    for (std::size_t i = 0; i < gTiles.size(); ++i) {
        Tile const& t = gTiles[i];
        if (t.IsWeapon()) {
            out += std::format("{}{}: {}'s {} (weapon{})", out.empty() ? "" : "; ", i, t.member, t.Name(), t.inHand ? ", in hand" : "");
            continue;
        }
        out += std::format("{}{}: {}'s {} ({}{}{})", out.empty() ? "" : "; ", i, t.member, t.Name(), t.power.label,
            t.power.enabled ? "" : ", unavailable", t.power.cooldown > 0.0f ? std::format(", cooling {:.0f}%", t.power.cooldown * 100.0f) : "");
    }
    return out.empty() ? std::string("nobody with a power or a weapon") : out;
}

void Haptic(Link const& link, float seconds, float amplitude) {
    if (link.haptic != nullptr) {
        link.haptic(kHand, seconds, amplitude);
    }
}

void Publish(Link const& link, bool open) {
    if (link.publish == nullptr) {
        return;
    }
    spw::View view;
    if (open) {
        view.open = 1;
        view.serial = gMachine.serial;
        int const count = std::min<int>(static_cast<int>(gTiles.size()), spw::kMaxEntries);
        view.count = static_cast<std::uint8_t>(count);
        for (int i = 0; i < count; ++i) {
            Tile const& t = gTiles[static_cast<std::size_t>(i)];
            spw::ViewEntry& e = view.entries[i];
            std::snprintf(e.label, sizeof(e.label), "%s", t.IsWeapon() ? spw::WeaponShortLabel(t.weapon) : t.Name());
            e.side = static_cast<std::uint8_t>(gLayout.side[static_cast<std::size_t>(i)]);
            if (t.IsWeapon()) {
                e.kind = 1;
                e.weaponType = static_cast<std::uint8_t>(t.weapon);
                e.inHand = t.inHand ? 1 : 0;
                e.icon = pw::WeaponIcon(t.weapon);  // ours: the host's weapon silhouettes
                e.discipline = 2;
                e.enabled = 1;
            } else {
                e.icon = t.power.icon;  // the game's own where it has one
                e.discipline = t.power.info->discipline;
                e.enabled = t.power.enabled ? 1 : 0;
                e.cooldown = t.power.cooldown;
            }
            e.angleDeg = gLayout.angles[static_cast<std::size_t>(i)];
            e.halfWidthDeg = gLayout.halfWidths[static_cast<std::size_t>(i)];
            e.innerRadius = gLayout.innerRadii[static_cast<std::size_t>(i)];
            e.outerRadius = gLayout.outerRadii[static_cast<std::size_t>(i)];
        }
        for (int s = 0; s < spw::kSides; ++s) {
            std::snprintf(view.names[s], sizeof(view.names[s]), "%s", gNames[static_cast<std::size_t>(s)].c_str());
        }
        view.halfWidthDeg = gLayout.halfWidthDeg;
        view.selected = static_cast<std::int8_t>(gMachine.selected);
        view.selectedFor = static_cast<float>(gClock - gMachine.selectedAt);
        view.openFor = static_cast<float>(gClock - gMachine.openedAt);
        view.refusedFor = static_cast<float>(gClock - gRefusedAt);
        view.pose = gPose;
        view.widthM = gWidthM;
        view.hand = gHand;
        view.scale = gLayout.scale;
    }
    if (open || gPublished) {
        link.publish(&view);
    }
    gPublished = open;
}

// The pause the game's own wheel gave, held while it's open (game/MenuPause).
void HoldPause(bool want, char const* why) {
    if (want == gPaused) {
        return;
    }
    gPaused = want;
    bool const paused = menu_pause::HoldFor(want, why);
    if (want && !paused) {
        log::Info("squad power wheel: the game wasn't paused for it ({}); it stays open with the game running", why);
    }
}

void Closed(Link const& link, char const* why) {
    power_wheel::Lend(std::nullopt);
    HoldPause(false, why);
    gSim.on = false;
    gSim.aTicks = 0;
    gSim.stickX = gSim.stickY = 0.0f;
    Publish(link, false);
}

// A on a lit weapon: the squadmate switched to it by the game's own order (squad_weapons::GiveWeapon: ME1's SquadOrderEquipWeapon,
// the sequels' OrderWeaponSwitch), the game running again first; the wheel closes if the game took it (one order per opening).
void OrderWeapon(Link const& link, Tile const& tile) {
    std::string const what = std::format("the squad's power wheel's {} for {}", tile.Name(), tile.member);
    auto refuse = [&](std::string const& why) {
        ++gRefusedOrders;
        gRefusedAt = gClock;
        gLast = std::format("{}: refused: {}", what, why);
        log::Info("squad power wheel: {}", gLast);
        Haptic(link, 0.12f, kHaptic * 0.5f);
    };
    if (tile.inHand) {
        refuse(std::format("{} already holds it", tile.member));
        return;
    }
    if (!ue3::runtime::IsAlive(tile.pawn)) {
        refuse("the squadmate is gone");
        return;
    }
    HoldPause(false, "the squad's power wheel ordered a weapon");
    bool ok = false;
    std::string const result = squad_weapons::GiveWeapon(tile.pawn, tile.weapon, &ok);
    if (!ok) {
        HoldPause(true, "the squad's power wheel is open");
        refuse(result);
        return;
    }
    ++gOrdered;
    gLast = std::format("{}: {}", what, result);
    log::Info("squad power wheel: ordered {}", gLast);
    Haptic(link, 0.08f, kHaptic * 1.6f);
    spw::Close(gMachine);
    Closed(link, "the squad's power wheel ordered a weapon");
}

// A on the lit tile: the power ordered at what the marker shows; the wheel closes if the game took it.
void Order(Link const& link) {
    Tile const& tile = gTiles[static_cast<std::size_t>(gMachine.selected)];
    if (tile.IsWeapon()) {
        OrderWeapon(link, tile);
        return;
    }
    pw::PowerInfo const& info = *tile.power.info;
    std::string const what = std::format("the squad's power wheel's {} for {}", info.name, tile.member);
    auto refuse = [&](std::string const& why) {
        ++gRefusedOrders;
        gRefusedAt = gClock;
        gLast = std::format("{}: refused: {}", what, why);
        log::Info("squad power wheel: {}", gLast);
        Haptic(link, 0.12f, kHaptic * 0.5f);  // a long soft buzz: no (the power wheel's refusal)
    };
    if (!tile.power.enabled) {
        refuse("the game won't let it be used now");
        return;
    }
    if (tile.power.cooldown > 0.0f) {
        refuse(std::format("cooling down ({:.0f}% to go)", tile.power.cooldown * 100.0f));
        return;
    }
    power_wheel::AimTaken aim;
    if (info.aim != pw::Aim::None) {
        aim = power_wheel::TakeLentAim(what);
        if (aim.pick == pw::AimPick::None) {
            refuse(info.aim == pw::Aim::Target ? "no enemy marked (point the left hand, aim the gun or look at one)"
                                               : "no enemy marked and no spot under the ray");
            return;
        }
    }
    // The game runs again before the order, as the game's own wheel unpaused before ApplyTacticalOrders.
    HoldPause(false, "the squad's power wheel ordered");
    bool ok = false;
    std::string const result = squad_orders::GivePower(tile.squadIndex, tile.power.name, aim.target, aim.at, ok);
    if (!ok) {
        HoldPause(true, "the squad's power wheel is open");
        refuse(result);
        return;
    }
    ++gOrdered;
    gLast = std::format("{} at {} ({}): {}", what,
        aim.target != nullptr ? ue3::runtime::FullName(aim.target) : aim.at ? std::string("a spot") : std::string("nothing (it aims at nothing)"),
        pw::Name(aim.pick), result);
    log::Info("squad power wheel: ordered {}", gLast);
    Haptic(link, 0.08f, kHaptic * 1.6f);  // the power wheel's equip pulse
    spw::Close(gMachine);
    Closed(link, "the squad's power wheel ordered");
}

}  // namespace

void AskOpen() {
    gAskOpen = true;
    gAskClose = false;
}

void AskClose() {
    gAskClose = true;
    gAskOpen = false;
}

bool IsOpen() {
    return gMachine.open;
}

bool Idle() {
    return !gMachine.open && !gAskOpen;
}

void Tick(double deltaSeconds, Link const& link) {
    gClock += std::max(deltaSeconds, 0.0);
    ue3::Object* const controller = ue3::runtime::Up() ? player::Controller() : nullptr;
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    std::optional<std::uint8_t> const mode = controller != nullptr ? player::GameMode(controller) : std::nullopt;
    bool const onFoot = mode && *mode == 0 && pawn != nullptr;
    vr::host_view::State const view = vr::host_view::Latest();
    vr::controllers::State const controllers = vr::controllers::Latest();
    vr::controllers::Hand const& right = controllers.right;
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    bool const asked = gAskOpen;
    bool const console = gSim.on || (asked && !controllers.active);
    bool const tracked = controllers.active && (right.gripValid || right.aimValid);

    if ((asked || gMachine.open) && gClock - gRosterAt >= kRosterRefreshS) {
        gRosterAt = gClock;
        RefreshRoster();
    } else if (asked) {
        RefreshRoster();
    }

    // A moment without the head-tracked view doesn't close it (ME2's Save 4, 2026-12-01: the host's first drawing of the wheel
    // built its fonts and glow in a 272 ms frame, the view went stale and every module stood down for that frame).
    bool const viewOk = view.valid && frame.has_value();
    if (viewOk) {
        gViewSeenAt = gClock;
    }
    bool const viewLost = !viewOk && !(gMachine.open && gClock - gViewSeenAt < kViewGraceS);
    std::string why;
    if (!onFoot) {
        why = mode ? std::format("not on foot (game mode {})", static_cast<int>(*mode)) : std::string("no player");
    } else if (link.menuOpen) {
        why = "our menu or the omni-tool's rail is open";
    } else if (viewLost) {
        why = "no head-tracked world view";
    } else if (!tracked && !console) {
        why = "the right controller isn't tracked";
    } else if (power_wheel::IsOpen()) {
        why = "the power wheel at the left hand is open";
    } else if (squad_weapons::IsOpen()) {
        why = "the squad's weapon wheel is open";
    } else if (squad_place::Holding()) {
        why = "squad placement is under way";
    } else if (asked && !gMachine.open && !CombatEnabled(controller)) {
        // Asked of the game at the opening only: the order's own route asks it again once the game runs.
        why = "powers can't be used here (combat is disabled)";
    }
    bool const allowed = why.empty();
    gWhy = allowed ? (gTiles.empty() ? std::string("no squadmate with a power or a weapon") : std::string("ready")) : why;

    // The palm: the right grip's position (the aim pose's without a grip), tracking space; the console's 0.40 m ahead.
    XrVector3f palm = right.gripValid ? right.grip.position : right.aim.position;
    if (console && frame) {
        engine::Basis const look = engine::OrientationToWorld(*frame, frame->head.orientation);
        double const flat = std::hypot(look.forward.x, look.forward.y);
        double const upm = frame->unitsPerMeter > 0.0 ? frame->unitsPerMeter : engine::kUnitsPerMeter;
        engine::UnrealVector const ahead = flat > 1e-6 ? engine::UnrealVector{look.forward.x / flat, look.forward.y / flat, 0.0}
                                                       : engine::UnrealVector{1.0, 0.0, 0.0};
        palm = engine::ToTracking(*frame, engine::UnrealVector{frame->headWorld.x + ahead.x * 0.40 * upm,
                                              frame->headWorld.y + ahead.y * 0.40 * upm, frame->headWorld.z - 0.15 * upm});
    }

    spw::Input in;
    in.time = gClock;
    in.allowed = allowed;
    in.openAsked = asked;
    in.closeAsked = gAskClose;
    gAskOpen = gAskClose = false;
    if (console) {
        in.handValid = true;
        in.hand = gSim.hand;
        in.stickX = gSim.stickX;
        in.stickY = gSim.stickY;
        in.a = gSim.aTicks > 0;
        if (gSim.aTicks > 0) --gSim.aTicks;
    } else {
        in.handValid = tracked;
        in.hand = gMachine.open ? pw::InPlane(gPose, palm) : pw::Vec2{};
        in.stickX = controllers.active ? right.stickX : 0.0f;
        in.stickY = controllers.active ? right.stickY : 0.0f;
        in.a = controllers.active && right.primary;
    }
    in.stickTiles = gLayout.powers;
    gHand = in.hand;
    bool const wasOpen = gMachine.open;
    spw::Event const event = spw::Step(gMachine, in, gLayout.angles, spw::Settings{}, &gCentres);
    switch (event) {
    case spw::Event::Opened:
        ++gOpened;
        gSim.on = console;
        gPose = spw::Place(palm, frame ? frame->head.position : view.head.position, kTowardM, gTiltDeg);
        gRefusedAt = -1e9;
        HoldPause(true, "the squad's power wheel is open");
        Haptic(link, 0.04f, kHaptic);
        gLast = std::format("#{} opened: {}", gMachine.serial, RosterText());
        {
            XrVector3f const face = pw::FromFrame(gPose, {0.0f, 0.0f, 1.0f});
            float const leans = std::asin(std::clamp(face.y - gPose.position.y, -1.0f, 1.0f)) * 57.29578f;
            log::Info("squad power wheel: #{} opened at the right hand{}, leaning back {:.0f} deg (at least {:.0f}) ({} | {}): {}",
                gMachine.serial, console ? " (the console's)" : "", leans, gTiltDeg, gNames[0].empty() ? "-" : gNames[0],
                gNames[1].empty() ? "-" : gNames[1], RosterText());
        }
        break;
    case spw::Event::Refused:
        ++gRefusedOpens;
        gLast = std::format("the right stick click: not opened ({})", allowed ? std::string(gMachine.why) : why);
        log::Info("squad power wheel: {}", gLast);
        if (allowed && gTiles.empty()) {
            log::Info("squad power wheel: the squad's powers:\n{}", RosterDump());  // why nobody has one on the wheel
        }
        Haptic(link, 0.12f, kHaptic * 0.5f);
        break;
    case spw::Event::Picked:
        ++gPicks;
        Haptic(link, 0.015f, kHaptic);
        break;
    case spw::Event::Unpicked:
        gRefusedAt = gClock;
        log::Info("squad power wheel: A with nothing lit: move the right hand (or the stick) toward a power, or reach out to a weapon");
        Haptic(link, 0.12f, kHaptic * 0.5f);
        break;
    case spw::Event::Order:
        Order(link);
        break;
    case spw::Event::Cancelled:
        ++gCancelled;
        gLast = std::format("#{} closed, nothing ordered ({}{})", gMachine.serial, gMachine.why, allowed ? "" : ": " + why);
        log::Info("squad power wheel: {}", gLast);
        Closed(link, "the squad's power wheel closed");
        break;
    case spw::Event::None:
        break;
    }
    if (!gMachine.open) {
        if (wasOpen && gPublished) {
            Closed(link, "the squad's power wheel closed");
        }
        return;
    }
    // Shepard's targeting for the lit power (its marker), or given back with nothing (or a weapon) lit.
    if (gMachine.selected >= 0 && gMachine.selected < static_cast<int>(gTiles.size()) &&
        !gTiles[static_cast<std::size_t>(gMachine.selected)].IsWeapon()) {
        power_wheel::SquadPower const& power = gTiles[static_cast<std::size_t>(gMachine.selected)].power;
        power_wheel::Lend(power_wheel::Lent{power.info, power.object, power.cooldown, power.enabled});
    } else {
        power_wheel::Lend(std::nullopt);
    }
    Publish(link, true);
}

void AdjustPad(gamepad::Options& options) {
    if (gMachine.open) {
        options.squadPowers = true;  // A orders on it, the right stick picks: neither reaches the game
    }
}

std::string Console(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    auto at = [&](float& x, float& y) { return static_cast<bool>(words >> x >> y); };
    if (verb == "open") {
        gSim = {};
        gSim.on = true;
        AskOpen();
        return "asked open (the console's hand): `mevr squadpowers status` after a tick";
    }
    if (verb == "close") {
        AskClose();
        return "asked closed";
    }
    if (verb == "hand") {
        float x = 0.0f, y = 0.0f;
        if (!at(x, y)) return "usage: mevr squadpowers hand <x> <y> (metres in the wheel's plane, y up)";
        gSim.hand = {x, y};
        return std::format("the console's hand at ({:.3f}, {:.3f}) m", x, y);
    }
    if (verb == "stick") {
        float x = 0.0f, y = 0.0f;
        if (!at(x, y)) return "usage: mevr squadpowers stick <x> <y> (-1..1)";
        gSim.stickX = x;
        gSim.stickY = y;
        return std::format("the console's stick at ({:.2f}, {:.2f})", x, y);
    }
    if (verb == "pick") {
        int n = -1;
        words >> n;
        if (n < 0 || n >= static_cast<int>(gLayout.angles.size())) {
            return std::format("usage: mevr squadpowers pick <0..{}> ({})", static_cast<int>(gLayout.angles.size()) - 1, RosterText());
        }
        gSim.hand = static_cast<std::size_t>(n) < gCentres.size() ? gCentres[static_cast<std::size_t>(n)] : pw::Vec2{};
        int const row = gLayout.row[static_cast<std::size_t>(n)];
        return std::format("the console's hand on tile {} ({}'s {}, {})", n, gTiles[static_cast<std::size_t>(n)].member,
            gTiles[static_cast<std::size_t>(n)].Name(),
            row == 0 ? "the one row" : row == 1 ? "the outer row" : row == 2 ? "the inner row" : "the weapons' band");
    }
    if (verb == "tilt") {
        float deg = -1.0f;
        if (!(words >> deg) || deg < 0.0f || deg > 80.0f) {
            return std::format("usage: mevr squadpowers tilt <0..80> (now {:.0f}: the least the wheel leans back, degrees; 0 faces the eye)", gTiltDeg);
        }
        gTiltDeg = deg;
        return std::format("the wheel leans back at least {:.0f} degrees from its next opening", deg);
    }
    if (verb == "a") {
        gSim.aTicks = 2;
        return "A pressed for the next two ticks";
    }
    if (verb == "roster") {
        RefreshRoster();
        return RosterText() + "\n" + RosterDump();
    }
    return StatusJson();
}

std::string StatusJson() {
    std::string tiles;
    for (std::size_t i = 0; i < gTiles.size(); ++i) {
        Tile const& t = gTiles[i];
        std::string const angle = i < gLayout.angles.size() ? json::JsonNumber(gLayout.angles[i]) : std::string("null");
        if (t.IsWeapon()) {
            tiles += std::format("{}{{\"member\": {}, \"squadIndex\": {}, \"weapon\": {}, \"type\": {}, \"inHand\": {}, \"angle\": {}}}",
                tiles.empty() ? "" : ", ", json::JsonString(t.member), t.squadIndex, json::JsonString(t.Name()), t.weapon,
                t.inHand ? "true" : "false", angle);
            continue;
        }
        tiles += std::format("{}{{\"member\": {}, \"squadIndex\": {}, \"power\": {}, \"label\": {}, \"aim\": {}, \"enabled\": {}, "
                             "\"cooldown\": {}, \"angle\": {}}}",
            tiles.empty() ? "" : ", ", json::JsonString(t.member), t.squadIndex, json::JsonString(t.Name()),
            json::JsonString(t.power.label), static_cast<int>(t.power.info->aim), t.power.enabled ? "true" : "false",
            json::JsonNumber(t.power.cooldown), angle);
    }
    return std::format("{{\"why\": {}, \"open\": {}, \"serial\": {}, \"selected\": {}, \"hand\": [{}, {}], \"widthM\": {}, "
                       "\"paused\": {}, \"tiles\": [{}], \"opened\": {}, \"ordered\": {}, \"refusedOrders\": {}, \"cancelled\": {}, "
                       "\"refusedOpens\": {}, \"picks\": {}, \"last\": {}}}",
        json::JsonString(gWhy), gMachine.open ? "true" : "false", gMachine.serial, gMachine.selected, json::JsonNumber(gHand.x),
        json::JsonNumber(gHand.y), json::JsonNumber(gWidthM), gPaused ? "true" : "false", tiles, gOpened, gOrdered, gRefusedOrders,
        gCancelled, gRefusedOpens, gPicks, json::JsonString(gLast));
}

void LogStats() {
    if (gOpened == 0 && gRefusedOpens == 0) {
        return;
    }
    log::Info("squad power wheel: {}; opened {}, ordered {}, orders refused {}, closed unordered {}, openings refused {}, picks {}; last: {}",
        gWhy, gOpened, gOrdered, gRefusedOrders, gCancelled, gRefusedOpens, gPicks, gLast);
}

void Shutdown(Link const& link) {
    // The pause is game/MenuPause's to give back at unload (its Shutdown knows whether the process is exiting): ours is only let go.
    power_wheel::Lend(std::nullopt);
    gPaused = false;
    if (gMachine.open || gPublished) {
        Publish(link, false);
    }
    gMachine = {};
    gTiles.clear();
    gAskOpen = gAskClose = false;
}

}  // namespace mevr::game::squad_power_wheel
