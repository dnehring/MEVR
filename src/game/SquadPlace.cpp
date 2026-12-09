// SPDX-License-Identifier: MIT
// Squad placement by an arc (game/SquadPlace.hpp).

#include "game/SquadPlace.hpp"

#include "core/Log.hpp"
#include "core/vr/Calibration.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/SquadContext.hpp"
#include "core/vr/SquadMenu.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/BodyCalibration.hpp"
#include "game/GamepadMapping.hpp"
#include "game/HandCalibration.hpp"
#include "game/Player.hpp"
#include "game/Le2Squad.hpp"
#include "game/Melee.hpp"
#include "game/PowerWheel.hpp"
#include "game/SquadContext.hpp"
#include "game/SquadOrders.hpp"
#include "game/SquadPowerWheel.hpp"
#include "game/SquadWeapons.hpp"
#include "game/Weapon.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <cmath>
#include <format>
#include <numbers>
#include <optional>
#include <sstream>
#include <vector>

namespace mevr::game::squad_place {

namespace sc = vr::squad_context;
namespace sp = vr::squad_place;
namespace pw = vr::power_wheel;
namespace json = vr::test_request;

namespace {

constexpr int kHand = 0;             // the placing hand: the left (Y), the owner 2026-11-29; the haptic's too
constexpr double kChestUnits = 50.0; // a squadmate's chest above their location (as game/SquadOrders)
constexpr int kDrawPoints = 24;
constexpr double kPlausibleUnits = 10.0;

ue3::FunctionRef gTraceFn{"Engine.Actor.Trace", ue3::kEveryGame};
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
ue3::FunctionRef gLe2Follow{"SFXGame.BioPlayerController.HenchmanOrderFollow", ue3::kEveryGame};
ue3::FunctionRef gLe2Hold{"SFXGame.BioPlayerController.HenchmanOrderHoldPosition", ue3::kEveryGame};
ue3::FunctionRef gLe2CanFight{"SFXGame.BioPlayerInput.IsCombatEnabled", ue3::kEveryGame};
ue3::FunctionRef gLe2IsDead{"Engine.Pawn.IsDead", ue3::kEveryGame};
ue3::FieldRef gLe2Input{"Engine.PlayerController", "PlayerInput", ue3::kEveryGame};
std::array<ue3::Object*, vr::squad_menu::kMaxMembers> gLe2Recipients{};

bool Le2CanOrder(ue3::Object* controller) {
    auto* const input = gLe2Input.Read<ue3::Object*>(controller).value_or(nullptr);
    auto* const canFight = gLe2CanFight.Get();
    if (!ue3::runtime::IsAlive(input) || canFight == nullptr || gLe2Follow.Get() == nullptr || gLe2Hold.Get() == nullptr ||
        gLe2IsDead.Get() == nullptr || gTraceFn.Get() == nullptr) return false;
    ue3::Params args(ue3::runtime::Get(), canFight);
    return ue3::runtime::Call(input, canFight, args) && args.ReturnBool().value_or(false);
}

bool Le2Living(squad_weapons::MemberView const& member) {
#if defined(MEVR_GAME_LE3)
    return le2_squad::RecipientReady(member.pawn);
#else
    auto* const isDead = gLe2IsDead.Get();
    if (isDead == nullptr || !ue3::runtime::IsAlive(member.pawn)) return false;
    ue3::Params args(ue3::runtime::Get(), isDead);
    return ue3::runtime::Call(member.pawn, isDead, args) && !args.ReturnBool().value_or(true);
#endif
}

#else
// The squadmate's own AI walked to the point (2026-11-05): the HOLD formation's hold position keeps them where they stand and
// QuickCommandMoveTo picks its point from the camera's view, so neither brings them to the ring.
ue3::FieldRef gPawnController{"Engine.Pawn", "Controller"};
ue3::FunctionRef gPushMoveFn{"SFXGame.BioAiController.PushMoveToPoint"};
constexpr float kPointToleranceUnits = 60.0f;
#endif

sp::Machine gMachine;
double gUpm = engine::kUnitsPerMeter;
bool gStoodDown = false;  // the last tick stood down because B is the game's own button (logged on each change)
bool gOwnsY = false;      // Y is placement's this tick (AdjustPad: the host keeps a new Y press from the game)
bool gPublished = false;  // the last view sent was active (one inactive view follows the end)

// The console's stand-in for B (no tracked controllers): held with the arc from the head at a pitch.
struct Simulated {
    bool held = false;
    bool releasing = false;  // let go: the next tick still aims from the head, so the release is judged where it was held
    float pitchDeg = -10.0f;
    float yawDeg = 0.0f;  // relative to where the head looks
    sp::Vec2 hand;        // `hand x y`: the simulated hand's offset in the squad wheel's plane (metres)
    bool two = false;     // `two on`: the wheel as with two squadmates whatever the party (a stand-in second; for looking only)
    std::vector<bool> script;  // `double`: B down, up, down, up, one tick each
};
Simulated gSim;

// This tick's arc.
struct Arc {
    bool valid = false;
    sp::Vec3 originM{};
    sp::Vec3 direction{};
    sp::Landing landing = sp::Landing::None;
    float untilS = 0.0f;          // where the flight ends (the landing, or the last segment)
    engine::UnrealVector point{}; // the landing (game units)
    sp::Vec3 normal{0.0f, 0.0f, 1.0f};
    float fromPlayerM = 0.0f;
    int traces = 0;
    bool dropped = false;            // met a wall or a ceiling and dropped to the floor at its foot
    engine::UnrealVector dropFrom{}; // where it met it (game units)
};
Arc gArc;
bool gCalibratedAim = false;
sp::Vec3 gLastDirection{};  // the last traced arc's launch direction (the log lines' pitch)
double LaunchPitchDeg() { return std::asin(std::clamp(static_cast<double>(gLastDirection.z), -1.0, 1.0)) * 180.0 / std::numbers::pi; }  // the arc leaves along the calibrated pointing line (logged when it changes)
double gClock = 0.0;
double gSecondPulseAt = -1.0;  // the second squadmate's tile: a second pulse this long after the first
// The squad wheel at the right hand: where it stands (tracking space, power_wheel::Place's way), when it opened, when its lit
// tile changed.
XrPosef gWheelPose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
double gWheelOpenedAt = 0.0;
double gLitAt = 0.0;
constexpr float kWheelWidthM = 0.30f;
constexpr float kWheelTowardM = 0.04f;

unsigned gStarted = 0, gGiven = 0, gCancelled = 0, gTraces = 0, gTicksTraced = 0, gSelections = 0, gRegroups = 0;
std::string gLast;
// The last hold's point (game units) and who it was for (-1: the squad): the status measures each squadmate against it.
std::optional<engine::UnrealVector> gGivenPoint;
int gGivenMember = -1;

sp::ArcSettings ArcSettingsFrom(hand_calibration::SquadOrders const& s) {
    sp::ArcSettings a;
    a.speedMS = static_cast<float>(s.placeSpeedMS);
    a.rangeM = static_cast<float>(s.placeRangeM);
    return a;
}

engine::UnrealVector Units(sp::Vec3 const& v, double upm) { return {v.x * upm, v.y * upm, v.z * upm}; }
sp::Vec3 Metres(engine::UnrealVector const& v, double upm) {
    return {static_cast<float>(v.x / upm), static_cast<float>(v.y / upm), static_cast<float>(v.z / upm)};
}

// Actor.Trace on the pawn, level geometry only (bTraceActors false: pawns and movable things don't stop the arc).
ue3::Object* TraceOnce(ue3::Object* pawn, ue3::Function* fn, engine::UnrealVector const& start, engine::UnrealVector const& end,
    engine::UnrealVector& hit, sp::Vec3& normal) {
    ue3::Params parms(ue3::runtime::Get(), fn);
    parms.Set("TraceEnd", ue3::Vector{static_cast<float>(end.x), static_cast<float>(end.y), static_cast<float>(end.z)});
    parms.Set("TraceStart", ue3::Vector{static_cast<float>(start.x), static_cast<float>(start.y), static_cast<float>(start.z)});
    parms.SetBool("bTraceActors", false);
    ue3::runtime::Call(pawn, fn, parms);
    ue3::Vector const at = parms.Get<ue3::Vector>("HitLocation").value_or(ue3::Vector{});
    ue3::Vector const n = parms.Get<ue3::Vector>("HitNormal").value_or(ue3::Vector{});
    hit = {at.x, at.y, at.z};
    normal = {n.x, n.y, n.z};
    return parms.Return<ue3::Object*>().value_or(nullptr);
}

// The flight traced segment by segment until the first hit.
Arc TraceArc(ue3::Object* pawn, sp::Vec3 const& originM, sp::Vec3 const& direction, sp::ArcSettings const& settings, double upm) {
    Arc arc;
    arc.valid = true;
    arc.originM = originM;
    arc.direction = direction;
    std::vector<sp::Vec3> const segments = sp::ArcSegments(originM, direction, settings);
    arc.untilS = settings.stepS * static_cast<float>(segments.size() - 1);
    ue3::Function* const fn = gTraceFn.Get();
    if (fn == nullptr || pawn == nullptr) return arc;
    for (std::size_t i = 0; i + 1 < segments.size(); ++i) {
        engine::UnrealVector const a = Units(segments[i], upm);
        engine::UnrealVector const b = Units(segments[i + 1], upm);
        engine::UnrealVector hit{};
        sp::Vec3 normal{};
        ++arc.traces;
        if (TraceOnce(pawn, fn, a, b, hit, normal) == nullptr) continue;
        double const sx = b.x - a.x, sy = b.y - a.y, sz = b.z - a.z;
        double const length = std::sqrt(sx * sx + sy * sy + sz * sz);
        double const along = length > 0.0 ? ((hit.x - a.x) * sx + (hit.y - a.y) * sy + (hit.z - a.z) * sz) / length : 0.0;
        double const fraction = length > 0.0 ? std::clamp(along / length, 0.0, 1.0) : 0.0;
        engine::UnrealVector const onLine{a.x + sx * fraction, a.y + sy * fraction, a.z + sz * fraction};
        double const off = std::sqrt((hit.x - onLine.x) * (hit.x - onLine.x) + (hit.y - onLine.y) * (hit.y - onLine.y) +
                                     (hit.z - onLine.z) * (hit.z - onLine.z));
        bool const zero = hit.x == 0.0 && hit.y == 0.0 && hit.z == 0.0;
        arc.point = (!zero && off < kPlausibleUnits) ? hit : b;  // the hit point didn't come back: the segment's end
        arc.untilS = settings.stepS * (static_cast<float>(i) + static_cast<float>(fraction));
        arc.normal = normal;
        arc.landing = sp::IsFloor(normal, settings) ? sp::Landing::Floor : sp::Landing::Wall;
        break;
    }
    if (arc.landing == sp::Landing::Wall) {
        // A wall, a step's riser or a ceiling: the throw drops to the floor at its foot (sp::DropStart).
        if (std::optional<sp::Vec3> const start = sp::DropStart(Metres(arc.point, upm), arc.normal)) {
            engine::UnrealVector const a = Units(*start, upm);
            engine::UnrealVector const b{a.x, a.y, a.z - sp::kDropM * upm};
            engine::UnrealVector hit{};
            sp::Vec3 normal{};
            ++arc.traces;
            if (TraceOnce(pawn, fn, a, b, hit, normal) != nullptr && sp::IsFloor(normal, settings) &&
                !(hit.x == 0.0 && hit.y == 0.0 && hit.z == 0.0)) {
                arc.dropFrom = arc.point;
                arc.dropped = true;
                arc.point = hit;
                arc.normal = normal;
                arc.landing = sp::Landing::Floor;
            }
        }
    }
    if (arc.landing == sp::Landing::Floor) {
        if (std::optional<ue3::Vector> const me = player::Location(pawn)) {
            double const dx = arc.point.x - me->x, dy = arc.point.y - me->y;
            arc.fromPlayerM = static_cast<float>(std::sqrt(dx * dx + dy * dy) / upm);
        }
    }
    return arc;
}

// Each recipient's AI pushed toward the point; the outcome in words.
#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
std::string WalkThere(int member, engine::UnrealVector const& point) {
    ue3::Function* const fn = gPushMoveFn.Get();
    if (fn == nullptr) return "no PushMoveToPoint";
    std::string out;
    int index = 0;
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
        if (member < 0 || member == index) {
            ue3::Object* const* const controller = m.pawn != nullptr ? gPawnController.In<ue3::Object*>(m.pawn) : nullptr;
            ue3::Object* const ai = controller != nullptr ? *controller : nullptr;
            bool called = false;
            if (ai != nullptr && ue3::runtime::Get().FindFunction(ue3::runtime::Get().ClassOf(ai), "PushMoveToPoint") == fn) {
                ue3::Params parms(ue3::runtime::Get(), fn);
                parms.Set("vLoc", ue3::Vector{static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)});
                parms.Set("PointTolerance", kPointToleranceUnits);
                parms.SetBool("bWalking", false);
                parms.SetBool("bRequiresPrecisionMovement", false);
                called = ue3::runtime::Call(ai, fn, parms);
            }
            out += std::format("{}{}: {}", out.empty() ? "" : ", ", m.name, ai == nullptr ? "no AI" : called ? "walking" : "not a BioAiController");
        }
        ++index;
    }
    return out;
}
#endif

// "ASHLEY" -> "Ashley": the selector's tiles in the game's own capitalisation of names.
std::string TitleCase(std::string const& name) {
    std::string out = name;
    bool first = true;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z' && !first) c = static_cast<char>(c - 'A' + 'a');
        first = c == ' ' || c == '-';
    }
    return out;
}

void PublishView(Link const& link, engine::TrackingFrame const* frame, sp::ArcSettings const& settings, bool follow,
    std::vector<squad_weapons::MemberView> const& members, sp::Vec2 const& hand) {
    if (link.publish == nullptr) return;
    sp::View view;
    if (frame != nullptr && gMachine.Holding() && (gArc.valid || gMachine.Picking())) {
        view.active = 1;
        view.landing = static_cast<std::uint8_t>(gArc.landing);
        view.follow = follow ? 1 : 0;
        view.member = gMachine.Member();
        view.heldS = gMachine.HeldS();
        int const tiles = sp::TileCount(gMachine.Members());
        view.tiles = static_cast<std::uint8_t>(tiles);
        view.tile = static_cast<std::int8_t>(gMachine.Tile());
        for (int t = 0; t < tiles && t < 3; ++t) {
            int const m = sp::MemberOfTile(t, gMachine.Members());
            std::string const name = m >= 0 && m < static_cast<int>(members.size()) ? TitleCase(members[static_cast<std::size_t>(m)].name)
                                     : m >= 0 ? std::string("Stand-in")
                                              : std::string("Squad");
            std::snprintf(view.names[t], sizeof(view.names[t]), "%s", name.c_str());
        }
        if (tiles == 0) {  // one squadmate: the ring names them
            std::string const name = members.empty() ? std::string("Squad") : TitleCase(members.front().name);
            std::snprintf(view.names[0], sizeof(view.names[0]), "%s", name.c_str());
            view.tile = 0;
        }
        bool const picking = gMachine.Picking();
        view.wheel = picking ? 1 : 0;
        view.wheelPose = gWheelPose;
        view.wheelWidthM = kWheelWidthM;
        view.hand = hand;
        view.openFor = static_cast<float>(gClock - gWheelOpenedAt);
        view.litFor = static_cast<float>(gClock - gLitAt);
        std::vector<sp::Vec3> const points =
            gArc.valid ? sp::ArcSamples(gArc.originM, gArc.direction, gArc.untilS, kDrawPoints, settings) : std::vector<sp::Vec3>{};
        int count = picking ? 0 : std::min<int>(static_cast<int>(points.size()), sp::kMaxPoints);
        for (int i = 0; i < count; ++i) view.points[i] = engine::ToTracking(*frame, Units(points[static_cast<std::size_t>(i)], gUpm));
        if (count > 0 && gArc.dropped && count < sp::kMaxPoints) {
            view.points[count++] = engine::ToTracking(*frame, gArc.point);  // the drop down the wall to the floor
        }
        view.count = static_cast<std::uint8_t>(count);
        if (count == 0) {
            // the squad wheel: no arc yet
        } else if (gArc.landing == sp::Landing::None) {
            view.landingPoint = view.points[count - 1];
        } else {
            view.landingPoint = engine::ToTracking(*frame, gArc.point);
            XrVector3f const n = engine::DirectionToTracking(*frame, {gArc.normal.x, gArc.normal.y, gArc.normal.z});
            if (n.x != 0.0f || n.y != 0.0f || n.z != 0.0f) view.landingNormal = n;
        }
        link.publish(&view);
        gPublished = true;
    } else if (gPublished) {
        link.publish(&view);  // active 0: gone at once
        gPublished = false;
    }
}

}  // namespace

void Tick(double deltaSeconds, Link const& link) {
    hand_calibration::SquadOrders const s = hand_calibration::GetSquadOrders();
    sp::ArcSettings const arcSettings = ArcSettingsFrom(s);
    vr::controllers::State const controllers = vr::controllers::Latest();
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    ue3::Object* const controller = s.enabled && s.place && link.publish != nullptr && ue3::runtime::Up() ? player::Controller() : nullptr;
#else
    ue3::Object* const controller = ue3::runtime::Ready() ? player::Controller() : nullptr;
#endif
    std::optional<std::uint8_t> const mode = controller != nullptr ? player::GameMode(controller) : std::nullopt;
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    if (frame && frame->unitsPerMeter > 0.0) gUpm = frame->unitsPerMeter;
    bool const onFoot = mode && *mode == 0 && pawn != nullptr;
    gClock += deltaSeconds;
    bool const tracked = controllers.active && controllers.left.aimValid;
    bool const scripted = !gSim.script.empty();
    bool const simulated = gSim.held || gSim.releasing || scripted;
    // Placement is Y's, thrown from the left hand (the owner, 2026-11-29: B and Y swapped; B is the reload on ME2 and ME3, the
    // medi-gel on ME1). Y is kept from the game on foot while placement owns it (AdjustPad: Options::modOwnsY), so no game
    // button stands it down any more.
    bool const melee = false;
    if (melee != gStoodDown && s.enabled && s.place) {
        log::Info("{}", melee ? "squad place: off while B reaches the game as its own button (its melee): [Throwables] meleeButton = 1 "
                                "or enabled = 0, or a host without the pad flag"
                              : "squad place: B is kept from the game again: placement is back");
    }
    gStoodDown = melee;
    gSim.releasing = false;
    bool button = gSim.held || (tracked && controllers.left.secondary);  // Y
    if (scripted) {
        button = gSim.script.front();
        gSim.script.erase(gSim.script.begin());
    }
    // The left hand where the squad wheel reads it: the grip (the palm), else the aim pose; tracking space.
    XrVector3f const palm = controllers.left.gripValid ? controllers.left.grip.position : controllers.left.aim.position;
    auto members = squad_weapons::Members();
    bool usable = s.enabled && s.place && !melee && !link.menuOpen && onFoot && frame.has_value() && (tracked || simulated) &&
        !squad_weapons::IsOpen() && !power_wheel::IsOpen() && !squad_power_wheel::IsOpen();
    // Y is placement's on foot in the head-tracked world (kept from the game: ME1's medi-gel moves to B, the sequels' quick
    // power 3 is gone), whether or not this press can place.
    gOwnsY = s.enabled && s.place && onFoot && frame.has_value() && tracked && !link.menuOpen;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (usable) {
        usable = Le2CanOrder(controller);
        if (usable) std::erase_if(members, [](auto const& member) { return !Le2Living(member); });
        decltype(gLe2Recipients) recipients{};
        for (std::size_t i = 0; i < members.size() && i < recipients.size(); ++i) recipients[i] = members[i].pawn;
        if (gMachine.Holding() && recipients != gLe2Recipients) usable = false;
        gLe2Recipients = std::move(recipients);
    }
#endif
    usable = usable && !members.empty();

    gArc = {};
    if (usable && (button || gMachine.Holding())) {
        sp::Vec3 originM{};
        sp::Vec3 direction{};
        if (simulated) {
            // From the head, its yaw plus the console's, at the console's pitch.
            engine::UnrealVector const head = frame->headWorld;
            engine::Basis const look = engine::OrientationToWorld(*frame, frame->head.orientation);
            double const yaw = std::atan2(look.forward.y, look.forward.x) + gSim.yawDeg * std::numbers::pi / 180.0;
            double const pitch = gSim.pitchDeg * std::numbers::pi / 180.0;
            // 0.35 m ahead (flat) and 0.3 m below the eyes: where a hand holding the arc out would be.
            originM = Metres(head, gUpm);
            originM.x += static_cast<float>(std::cos(yaw) * 0.35);
            originM.y += static_cast<float>(std::sin(yaw) * 0.35);
            originM.z -= 0.3f;
            direction = {static_cast<float>(std::cos(pitch) * std::cos(yaw)), static_cast<float>(std::cos(pitch) * std::sin(yaw)),
                static_cast<float>(std::sin(pitch))};
        } else {
            // Where the left hand points: the guided calibration's pistol line mirrored to the left grip (the hand's own
            // pointing, per controller type), else the runtime's aim pose (a fixed guess per runtime: on the owner's PS VR2
            // 10 degrees over and 19 to the side of where he points, so every level throw met a building; 2026-12-08).
            XrPosef aimPose = controllers.left.aim;
            std::optional<vr::calibration::Stance> const stance =
                controllers.left.gripValid ? body_calibration::CalibratedStanceFor(static_cast<int>(weapon::RangedType::Pistol))
                                           : std::nullopt;  // the measured pointing, whatever the guns' sight picture (research/126 Q5)
            if (stance) {
                vr::calibration::Line const line = vr::calibration::PointingLine(controllers.left.grip, *stance, true);
                aimPose.position = line.point;
                if (std::optional<XrQuaternionf> const look = vr::calibration::LookRotation(line.direction)) aimPose.orientation = *look;
            }
            if (stance.has_value() != gCalibratedAim) {
                gCalibratedAim = stance.has_value();
                log::Info("squad place: the arc leaves along {}", gCalibratedAim ? "the left hand's calibrated pointing line (the pistol stance, mirrored)"
                                                                                : "the runtime's left aim pose (no calibration for this controller)");
            }
            originM = Metres(engine::ToWorld(*frame, aimPose.position), gUpm);
            engine::Basis const aim = engine::OrientationToWorld(*frame, aimPose.orientation);
            direction = {static_cast<float>(aim.forward.x), static_cast<float>(aim.forward.y), static_cast<float>(aim.forward.z)};
        }
        if (!gMachine.Picking()) {  // no arc while the squad wheel is up
            gArc = TraceArc(pawn, originM, direction, arcSettings, gUpm);
            gLastDirection = direction;
            gTraces += static_cast<unsigned>(gArc.traces);
            ++gTicksTraced;
        }
    }
    sp::Vec2 hand;
    bool handValid = false;
    if (gMachine.Picking()) {
        if (simulated) {
            hand = gSim.hand;
            handValid = true;
        } else if (tracked) {
            pw::Vec2 const at = pw::InPlane(gWheelPose, palm);
            hand = {at.x, at.y};
            handValid = true;
        }
    }
    sp::Settings settings;
    settings.enabled = s.enabled && s.place;
    settings.minHoldS = static_cast<float>(s.placeMinHoldS);
    settings.followWithinM = static_cast<float>(s.followWithinM);
    sp::Input in;
    in.dt = static_cast<float>(deltaSeconds);
    in.usable = usable;
    in.button = button;
    in.members = gSim.two ? std::max(static_cast<int>(members.size()), 2) : static_cast<int>(members.size());
    in.handValid = handValid;
    in.hand = hand;
    in.landing = gArc.landing;
    in.landingFromPlayerM = gArc.fromPlayerM;
    sp::Step const step = gMachine.Advance(in, settings);
    auto const whoName = [&](int member) {
        return member >= 0 && member < static_cast<int>(members.size()) ? members[static_cast<std::size_t>(member)].name
                                                                          : std::string("the squad");
    };
    if (step.started) {
        ++gStarted;
        if (link.haptic != nullptr) link.haptic(kHand, 0.04f, 0.4f);
        if (gMachine.Picking() && frame) {
            // The squad wheel where the hand is, facing the eyes, upright (the power wheel's placement at the left palm).
            XrVector3f const at = simulated ? engine::ToTracking(*frame, frame->headWorld) : palm;
            XrVector3f start = at;
            if (simulated) {  // the console's hand for the wheel: 0.40 m ahead of the eyes, 0.15 m below (in view for snapshots)
                engine::Basis const look = engine::OrientationToWorld(*frame, frame->head.orientation);
                double const flat = std::hypot(look.forward.x, look.forward.y);
                engine::UnrealVector const ahead = flat > 1e-6 ? engine::UnrealVector{look.forward.x / flat, look.forward.y / flat, 0.0}
                                                               : engine::UnrealVector{1.0, 0.0, 0.0};
                engine::UnrealVector const w{frame->headWorld.x + ahead.x * 0.40 * gUpm, frame->headWorld.y + ahead.y * 0.40 * gUpm,
                    frame->headWorld.z - 0.15 * gUpm};
                start = engine::ToTracking(*frame, w);
            }
            gWheelPose = pw::Place(start, frame->head.position, kWheelTowardM);
            gWheelOpenedAt = gClock;
            gLitAt = gClock;
            log::Info("squad place: the squad wheel at the left hand: move it toward a squadmate (left, right) or up for the squad");
        } else {
            log::Info("squad place: aiming a place for {}", whoName(step.member));
        }
    }
    if (step.highlightChanged) {
        gLitAt = gClock;
        if (link.haptic != nullptr) link.haptic(kHand, 0.02f, 0.3f);
    }
    // Who's picked, felt without looking: one pulse for the left squadmate, two for the right, a longer one for the squad.
    if (step.picked) {
        ++gSelections;
        int const member = gMachine.Member();
        if (link.haptic != nullptr) {
            if (member == sp::kSquadTile) {
                link.haptic(kHand, 0.09f, 0.45f);
            } else {
                link.haptic(kHand, 0.03f, 0.6f);
                if (member == 1) gSecondPulseAt = gClock + 0.09;
            }
        }
        log::Info("squad place: {} picked on the squad wheel: now aim the arc", whoName(member));
    }
    if (gSecondPulseAt >= 0.0 && gClock >= gSecondPulseAt) {
        gSecondPulseAt = -1.0;
        if (link.haptic != nullptr) link.haptic(kHand, 0.03f, 0.6f);
    }
    if (step.regroup) {
        ++gRegroups;
        // Every game through the one dispatcher (game/SquadOrders; the sequels' HenchmanOrderFollow in its adapter).
        sc::Action action;
        action.who.kind = sc::Who::All;
        action.order = sc::Order::Follow;
        std::string const outcome = squad_orders::Give(action);
        gLast = std::format("Y double-tapped: the squad back to Shepard: {}", outcome);
        log::Info("squad place: {}", gLast);
        if (link.haptic != nullptr) link.haptic(kHand, 0.12f, 0.8f);
    }
    if (step.landingChanged && link.haptic != nullptr) {
        link.haptic(kHand, 0.02f, gArc.landing == sp::Landing::Floor ? 0.3f : 0.15f);
    }
    if (step.cancelled) {
        ++gCancelled;
        gLast = std::format("called off for {}: {} (launched {:+.0f} degrees{})", whoName(step.member), step.why, LaunchPitchDeg(),
            gCalibratedAim ? ", calibrated" : ", the runtime's aim");
        if (gArc.landing != sp::Landing::None) {
            // Where the arc stopped (the 2026-12-08 report: every throw "no floor", no arc seen): its flight time, the hit's
            // distance from the hand, the normal, and the hand's height over Shepard's location.
            double const dx = gArc.point.x / gUpm - gArc.originM.x, dy = gArc.point.y / gUpm - gArc.originM.y,
                         dz = gArc.point.z / gUpm - gArc.originM.z;
            std::optional<ue3::Vector> const me = pawn != nullptr ? player::Location(pawn) : std::nullopt;
            gLast += std::format(" (stopped at {:.2f} s, {:.2f} m from the hand, normal ({:.2f}, {:.2f}, {:.2f}), the hand {:.2f} m over "
                                 "Shepard's location)",
                gArc.untilS, std::sqrt(dx * dx + dy * dy + dz * dz), gArc.normal.x, gArc.normal.y, gArc.normal.z,
                me ? gArc.originM.z - me->z / gUpm : 0.0);
        }
        log::Info("squad place: {}", gLast);
        if (link.haptic != nullptr && std::string_view(step.why) != "a blip") link.haptic(kHand, 0.05f, 0.6f);
    }
    if (step.given) {
        ++gGiven;
        // Every game through the one dispatcher, as the grip's and the voice's orders (the ME2 and ME3 audits' PWR-30): a hold
        // kept until called back is a standing order there, counted and answered; the sequels' adapter places the game's move
        // marker and calls HenchmanOrderHoldPosition (game/SquadOrders' Le2Order).
        sc::Action action;
        action.who.kind = sc::Who::All;
        if (step.member >= 0 && step.member < static_cast<int>(members.size())) {
            action.who = {sc::Who::Member, squad_context::LetterOf(members[static_cast<std::size_t>(step.member)].classId)};
        }
        std::string outcome;
        if (step.order == sp::Order::Follow) {
            action.order = sc::Order::Follow;
            outcome = squad_orders::Give(action);
        } else {
            // A hold at the point, kept until they're called back: the game's own HOLD formation puts each one exactly there
            // (SetMemberHoldPosition, read by the henchman AI's GetFollowTargets), where QuickCommandMoveTo picks its own point
            // along the camera's view (2026-11-05: a point 5 m off sent Ashley 30 m ahead, whatever Rotation said).
            action.order = sc::Order::Hold;
            outcome = squad_orders::GiveAt(action, gArc.point, true);
#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
            outcome += "; " + WalkThere(step.member, gArc.point);  // ME1: the AI walks there (the sequels' hold walks to its marker)
#endif
        }
        gGivenPoint = step.order == sp::Order::Follow ? std::nullopt : std::optional(gArc.point);
        gGivenMember = step.member;
        gLast = std::format("{} for {}, {:.1f} m from Shepard at ({:.0f}, {:.0f}, {:.0f}) (launched {:+.0f} degrees{}{}): {}",
            sp::Name(step.order), whoName(step.member), gArc.fromPlayerM, gArc.point.x, gArc.point.y, gArc.point.z, LaunchPitchDeg(),
            gCalibratedAim ? ", calibrated" : ", the runtime's aim", gArc.dropped ? ", dropped at a wall" : "", outcome);
        log::Info("squad place: {}", gLast);
        if (link.haptic != nullptr) link.haptic(kHand, 0.08f, 0.8f);
    }
    bool const follow = gArc.landing == sp::Landing::Floor && gArc.fromPlayerM <= settings.followWithinM;
    PublishView(link, frame ? &*frame : nullptr, arcSettings, follow, members, hand);
    (void)palm;
}

std::string Console(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    if (verb == "aim") {
        std::string pitch, yaw;
        words >> pitch >> yaw;
        float value = 0.0f;
        if (!pitch.empty() && std::from_chars(pitch.data(), pitch.data() + pitch.size(), value).ec == std::errc{}) gSim.pitchDeg = value;
        if (!yaw.empty() && std::from_chars(yaw.data(), yaw.data() + yaw.size(), value).ec == std::errc{}) gSim.yawDeg = value;
        gSim.held = true;
        gSim.hand = {};
        return std::format("B held from the head at pitch {:.0f} deg, yaw {:.0f} deg from the look; `mevr place release` lets go "
                           "(last arc: {}, {:.1f} m from Shepard)", gSim.pitchDeg, gSim.yawDeg, sp::Name(gArc.landing), gArc.fromPlayerM);
    }
    if (verb == "two") {
        std::string on;
        words >> on;
        gSim.two = on != "off";
        return std::format("the squad wheel {} a stand-in second squadmate (for looking at it with one; an order to the stand-in "
                           "goes to nobody)", gSim.two ? "now shows" : "no longer shows");
    }
    if (verb == "hand") {
        std::string x, y;
        words >> x >> y;
        float fx = 0.0f, fy = 0.0f;
        if (std::from_chars(x.data(), x.data() + x.size(), fx).ec != std::errc{} || std::from_chars(y.data(), y.data() + y.size(), fy).ec != std::errc{}) {
            return std::string("usage: mevr place hand <x> <y> (metres in the squad wheel's plane, x right, y up)");
        }
        gSim.hand = {fx, fy};
        return std::format("the console's hand at ({:.3f}, {:.3f}) m in the squad wheel (lit tile {}, {})", fx, fy, gMachine.Tile(),
            gMachine.Picking() ? "picking" : "picked");
    }
    if (verb == "double") {
        gSim.held = false;
        gSim.script = {true, false, true, false};
        return std::string("B double-tapped (four ticks): the squad comes back to Shepard (see the log's `squad place:` line)");
    }
    if (verb == "release") {
        gSim.releasing = gSim.held;
        gSim.held = false;
        return std::string("B let go: the order follows on the next tick (see the log's `squad place:` line)");
    }
    if (verb.empty() || verb == "status") return StatusJson();
    return std::string("usage: mevr place [aim <pitchDeg> [yawDeg] | hand <x> <y> | two on|off | release | double | status]");
}

bool Holding() {
    return gMachine.Holding();
}

void AdjustPad(gamepad::Options& options) {
    if (gMachine.Holding()) {
        options.squadPlace = true;  // the right stick held still while Y places: no turn, no camera
    }
    options.modOwnsY = gOwnsY;  // Y on foot is placement's, kept from the game
#if defined(MEVR_GAME_LE1)
    options.bAsGameY = gOwnsY;  // ME1's medi-gel (its Y, UseFirstAid) moves to B (the owner, 2026-11-29)
#endif
}

std::string StatusJson() {
    // Where each squadmate stands, and how far from the last hold's point (the ring), metres: the placement's measure.
    std::string squad;
    ue3::Object* const controller = ue3::runtime::Up() ? player::Controller() : nullptr;
    ue3::Object* const shepard = controller != nullptr ? player::BioPawn(controller) : nullptr;
    std::optional<ue3::Vector> const me = shepard != nullptr ? player::Location(shepard) : std::nullopt;
    std::vector<squad_weapons::MemberView> const members = controller != nullptr ? squad_weapons::Members() : std::vector<squad_weapons::MemberView>{};
    int index = 0;
    for (squad_weapons::MemberView const& m : members) {
        std::optional<ue3::Vector> const at = ue3::runtime::IsAlive(m.pawn) ? player::Location(m.pawn) : std::nullopt;
        auto const flat = [&](double x, double y) { return at ? std::hypot(at->x - x, at->y - y) / gUpm : -1.0; };
        squad += std::format("{}{{\"name\": {}, \"at\": [{:.0f}, {:.0f}, {:.0f}], \"fromPointM\": {:.2f}, \"fromShepardM\": {:.2f}, "
                             "\"wasSent\": {}, \"ai\": {}}}",
            squad.empty() ? "" : ", ", json::JsonString(m.name), at ? at->x : 0.0f, at ? at->y : 0.0f, at ? at->z : 0.0f,
            gGivenPoint ? flat(gGivenPoint->x, gGivenPoint->y) : -1.0, me ? flat(me->x, me->y) : -1.0,
            gGivenPoint && (gGivenMember < 0 || gGivenMember == index) ? "true" : "false",
#if defined(MEVR_GAME_LE2)
            json::JsonString(le2_squad::OrderState(m.pawn)));
#else
            json::JsonString(""));
#endif
        ++index;
    }
    return std::format(
        "{{\"holding\": {}, \"member\": {}, \"tile\": {}, \"members\": {}, \"heldS\": {:.2f}, \"landing\": {}, \"fromPlayerM\": {:.2f}, "
        "\"point\": [{:.0f}, {:.0f}, {:.0f}], \"traces\": {}, \"simulated\": {}, \"started\": {}, \"given\": {}, \"cancelled\": {}, "
        "\"selections\": {}, \"regroups\": {}, \"last\": {}, \"givenPoint\": {}, \"squad\": [{}]}}",
        gMachine.Holding() ? "true" : "false", gMachine.Member(), gMachine.Tile(), gMachine.Members(), gMachine.HeldS(),
        json::JsonString(sp::Name(gArc.landing)), gArc.fromPlayerM, gArc.point.x, gArc.point.y, gArc.point.z, gArc.traces,
        gSim.held ? "true" : "false", gStarted, gGiven, gCancelled, gSelections, gRegroups, json::JsonString(gLast),
        gGivenPoint ? std::format("[{:.0f}, {:.0f}, {:.0f}]", gGivenPoint->x, gGivenPoint->y, gGivenPoint->z) : std::string("null"), squad);
}

void LogStats() {
    if (gStarted == 0 && gRegroups == 0) return;
    log::Info("squad place: {} aimed, {} given, {} called off, {} selector steps, {} double-tap regroups; {:.1f} traces a tick while "
              "aiming", gStarted, gGiven, gCancelled, gSelections, gRegroups, gTicksTraced > 0 ? static_cast<double>(gTraces) / gTicksTraced : 0.0);
}

void Shutdown() {
    gMachine.Reset();
    gSim = {};
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    gLe2Recipients = {};
#endif
    gArc = {};
    gGivenPoint.reset();
    gGivenMember = -1;
    gPublished = false;
}

}  // namespace mevr::game::squad_place
