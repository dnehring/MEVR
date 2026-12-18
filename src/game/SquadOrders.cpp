// SPDX-License-Identifier: MIT
#include "game/SquadOrders.hpp"
#include "game/BodyCalibration.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/SquadGesture.hpp"
#include "core/vr/SquadParser.hpp"
#include "core/vr/SquadStanding.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/Engine.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/HandCalibration.hpp"
#include "game/OneCallWrites.hpp"
#include "game/Player.hpp"
#include "game/Le2Squad.hpp"
#include "game/PowerWheel.hpp"
#include "game/SupportGrip.hpp"
#include "game/SquadAck.hpp"
#include "game/SquadContext.hpp"
#include "game/SquadWeapons.hpp"
#include "game/Throwables.hpp"
#include "game/Vent.hpp"
#include "game/ViewAnchor.hpp"
#include "game/Voice.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

namespace mevr::game::squad_orders {

namespace sc = vr::squad_context;
namespace sg = vr::squad_gesture;
namespace sp = vr::squad_parser;
namespace ss = vr::squad_standing;
namespace json = vr::test_request;

namespace {

bool LayerReady() {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return ue3::runtime::Up();
#else
    return ue3::runtime::Ready();
#endif
}

constexpr double kTraceRangeM = 100.0;
constexpr double kChestUnits = 50.0;
constexpr std::size_t kHistory = 3;

ue3::FieldRef gRotation{"Engine.Actor", "Rotation"};
ue3::FunctionRef gMoveToFn{"SFXGame.BioPlayerController.QuickCommandMoveTo"};
ue3::FunctionRef gAttackFn{"SFXGame.BioPlayerController.QuickCommandAttackTarget"};
ue3::FunctionRef gFollowFn{"SFXGame.BioPlayerController.QuickCommandFollowPlayer"};
ue3::FunctionRef gTraceFn{"Engine.Actor.Trace", ue3::kEveryGame};
// The game's own hold (research/54 "A real hold"): the member's hold position and its formation on the player's squad.
ue3::FieldRef gBehavior{"SFXGame.BioPawn", "m_oBehavior"};
ue3::FieldRef gSquadOf{"SFXGame.BioEpicPawnBehavior", "Squad"};
ue3::FunctionRef gSetFormationFn{"SFXGame.BioBaseSquad.SetSquadFollowFormation"};
ue3::FunctionRef gSetHoldPositionFn{"SFXGame.BioBaseSquad.SetMemberHoldPosition"};
ue3::FunctionRef gGetFormationFn{"SFXGame.BioBaseSquad.GetMemberFormation"};
// Power orders (research/54's table, both [verify]): the game's tactical order (recorded, applied by ApplyTacticalOrders after
// m_fTacticalDelayTime) or the member's AI told directly.
ue3::FunctionRef gOrderPowerFn{"SFXGame.BioPlayerController.SquadOrderUsePower"};
ue3::FunctionRef gApplyTacticalFn{"SFXGame.BioPlayerController.ApplyTacticalOrders"};
ue3::FunctionRef gAiUsePowerFn{"SFXGame.BioAiController.AddUsePower"};
ue3::FunctionRef gPushMoveFn{"SFXGame.BioAiController.PushMoveToPoint"};  // the walk to a point (game/SquadPlace's finding)
ue3::FieldRef gPawnController{"Engine.Pawn", "Controller"};
constexpr float kPointToleranceUnits = 60.0f;
// The level's cover for a retreat (research/54 "Retreat to cover"): CoverLink slots, each at the link's place plus its offset
// in the link's axes.
ue3::ClassRef gCoverLink{"Engine.CoverLink", ue3::kEveryGame};
ue3::FieldRef gCoverSlots{"Engine.CoverLink", "Slots", ue3::kEveryGame};
ue3::FieldRef gCoverSlotOffset{gCoverSlots, "LocationOffset"};
ue3::FieldRef gCoverDisabled{"Engine.CoverLink", "bDisabled", ue3::kEveryGame};
constexpr std::uint8_t kFormationFollow = 1;  // BioBaseSquad.EFollowFormation
constexpr std::uint8_t kFormationHold = 2;

std::vector<sc::Command> gHistory;
std::vector<ss::Standing> gStandings;  // at most one per squadmate
void const* gWorld = nullptr;  // the world the standings and the history were given in
bool gMenuOpen = false;
bool gToldNoFunctions = false;
double gClock = 0.0;
double gUpm = engine::kUnitsPerMeter;
std::string gLast;  // the last order's outcome
unsigned gReasserted = 0, gEnded = 0;

// This tick's pointer: the left aim ray and what it ends on (the voice orders' "there"; the left-grip gesture orders that
// also used it are gone since 2026-11-18, the owner: the squad moves only by squad placement's B arc).
struct Pointer {
    bool valid = false;
    engine::UnrealVector origin{};
    engine::UnrealVector direction{};
    sg::Hit hit = sg::Hit::None;
    int group = 0;
    float distanceM = 0.0f;
    engine::UnrealVector point{};  // Ground: where
    int member = -1;               // the squadmate the ray points at (the party's order)
    bool traced = false;
};
Pointer gPointer;

engine::UnrealVector Add(engine::UnrealVector const& a, engine::UnrealVector const& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
engine::UnrealVector Sub(engine::UnrealVector const& a, engine::UnrealVector const& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
engine::UnrealVector Times(engine::UnrealVector const& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double Dot(engine::UnrealVector const& a, engine::UnrealVector const& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double Len(engine::UnrealVector const& a) { return std::sqrt(Dot(a, a)); }
sc::Vec3 Metres(engine::UnrealVector const& v, double upm) {
    return {static_cast<float>(v.x / upm), static_cast<float>(v.y / upm), static_cast<float>(v.z / upm)};
}
engine::UnrealVector Units(sc::Vec3 const& v, double upm) { return {v.x * upm, v.y * upm, v.z * upm}; }

// Actor.Trace on the player's pawn, through ProcessEvent: the actor hit and, if the out parameter came back, where.
ue3::Object* TraceOnce(ue3::Object* pawn, ue3::Function* fn, engine::UnrealVector const& start, engine::UnrealVector const& end,
    engine::UnrealVector* hit) {
    ue3::Params parms(ue3::runtime::Get(), fn);
    parms.Set("TraceEnd", ue3::Vector{static_cast<float>(end.x), static_cast<float>(end.y), static_cast<float>(end.z)});
    parms.Set("TraceStart", ue3::Vector{static_cast<float>(start.x), static_cast<float>(start.y), static_cast<float>(start.z)});
    parms.SetBool("bTraceActors", true);
    ue3::runtime::Call(pawn, fn, parms);
    if (hit != nullptr) {
        ue3::Vector const at = parms.Get<ue3::Vector>("HitLocation").value_or(ue3::Vector{});
        *hit = {at.x, at.y, at.z};
    }
    return parms.Return<ue3::Object*>().value_or(nullptr);
}

// Where the ray meets the world within kTraceRangeM (bisecting when the hit point doesn't come back, as game/sights does).
std::optional<engine::UnrealVector> TraceRay(ue3::Object* pawn, engine::UnrealVector const& origin, engine::UnrealVector const& direction,
    double upm) {
    ue3::Function* const fn = gTraceFn.Get();
    if (pawn == nullptr || fn == nullptr) return std::nullopt;
    double const range = kTraceRangeM * upm;
    engine::UnrealVector at{};
    ue3::Object* actor = TraceOnce(pawn, fn, origin, Add(origin, Times(direction, range)), &at);
    if (actor == nullptr) return std::nullopt;
    double const along = Dot(Sub(at, origin), direction);
    bool const plausible = (at.x != 0.0 || at.y != 0.0 || at.z != 0.0) && along >= 0.0 && along <= range + 1.0 &&
        Len(Sub(at, Add(origin, Times(direction, along)))) < 10.0;
    if (plausible) return at;
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 10; ++i) {
        double const mid = 0.5 * (lo + hi);
        if (TraceOnce(pawn, fn, origin, Add(origin, Times(direction, range * mid)), nullptr) != nullptr) hi = mid; else lo = mid;
    }
    return Add(origin, Times(direction, range * hi));
}

void ReadPointer(engine::TrackingFrame const& frame, vr::controllers::State const& c, hand_calibration::SquadOrders const& s, bool trace,
    ue3::Object* pawn) {
    gPointer = {};
    if (!c.active || !c.left.aimValid) return;
    gPointer.valid = true;
    // Where the left hand points, the same on every controller (body_calibration::PointingPose; 2026-12-08).
    XrPosef const pointing = body_calibration::PointingPose(c.left, true).pose;
    gPointer.origin = engine::ToWorld(frame, pointing.position);
    gPointer.direction = engine::OrientationToWorld(frame, pointing.orientation).forward;
    double const upm = frame.unitsPerMeter > 0.0 ? frame.unitsPerMeter : engine::kUnitsPerMeter;
    sc::Ray const ray{Metres(gPointer.origin, upm),
        {static_cast<float>(gPointer.direction.x), static_cast<float>(gPointer.direction.y), static_cast<float>(gPointer.direction.z)}};
    // A squadmate: the nearest to the ray within memberConeDeg.
    float best = static_cast<float>(s.memberConeDeg);
    int index = 0;
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
        if (auto const at = player::Location(m.pawn)) {
            float const angle = sc::AngleTo(ray, Metres({at->x, at->y, at->z + kChestUnits}, upm));
            if (angle < best) {
                best = angle;
                gPointer.member = index;
            }
        }
        ++index;
    }
    // An enemy: the nearest to the ray within enemyConeDeg, its group.
    sc::Scene const& scene = squad_context::Scene();
    best = static_cast<float>(s.enemyConeDeg);
    for (sc::Group const& g : squad_context::Groups()) {
        for (sc::PawnId id : g.members) {
            for (sc::Hostile const& h : scene.hostiles) {
                if (h.id != id) continue;
                float const angle = sc::AngleTo(ray, h.position);
                if (angle < best) {
                    best = angle;
                    gPointer.group = g.id;
                }
            }
        }
    }
    if (gPointer.group != 0) {
        gPointer.hit = sg::Hit::Enemy;
        return;
    }
    if (gPointer.member >= 0) {
        gPointer.hit = sg::Hit::Squadmate;
        return;
    }
    if (!trace) return;
    gPointer.traced = true;
    if (auto const point = TraceRay(pawn, gPointer.origin, gPointer.direction, upm)) {
        gPointer.hit = sg::Hit::Ground;
        gPointer.point = *point;
        std::optional<ue3::Vector> const me = player::Location(pawn);
        engine::UnrealVector const from = me ? engine::UnrealVector{me->x, me->y, me->z} : gPointer.origin;
        gPointer.distanceM = static_cast<float>(Len(Sub(*point, from)) / upm);
    }
}

// ---- The game's calls -------------------------------------------------------------------------------------------------

struct Recipient {
    int index = -1;  // the squad's own index
    char letter = 0;
    std::string name;
    ue3::Object* pawn = nullptr;
};

// Everyone present, or the one with the letter.
std::vector<Recipient> Recipients(bool all, char who) {
    std::vector<Recipient> out;
    for (squad_weapons::MemberView const& m : squad_weapons::Members(true)) {
        char const letter = squad_context::LetterOf(m.classId);
        if (all || letter == who) out.push_back({m.squadIndex, letter, m.name, m.pawn});
    }
    return out;
}

ue3::Object* NearestOfGroup(int groupId) {
    sc::Group const* const g = sc::Find(squad_context::Groups(), groupId);
    if (g == nullptr) return nullptr;
    sc::Scene const& scene = squad_context::Scene();
    ue3::Object* best = nullptr;
    float bestDistance = 1e9f;
    for (sc::PawnId id : g->members) {
        for (sc::Hostile const& h : scene.hostiles) {
            if (h.id != id) continue;
            float const d = sc::Distance(scene.player, h.position);
            auto* const object = reinterpret_cast<ue3::Object*>(static_cast<std::uintptr_t>(id));
            if (d < bestDistance && ue3::runtime::IsAlive(object)) {
                bestDistance = d;
                best = object;
            }
        }
    }
    return best;
}

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
ue3::Object* Le2Member(int index) {
    for (auto const& m : squad_weapons::Members(true)) if (m.squadIndex == index && le2_squad::RecipientReady(m.pawn)) return m.pawn;
    return nullptr;
}
std::string Le2Order(ue3::Object* controller, int index, ue3::FunctionRef& ref,
    ue3::Object* target = nullptr, std::optional<engine::UnrealVector> point = std::nullopt) {
    auto* pawn = Le2Member(index); auto* fn = ref.Get();
    if (!le2_squad::CanOrder() || pawn == nullptr || fn == nullptr) return "refused: mode or native recipient unavailable";
    ue3::Params args(ue3::runtime::Get(), fn);
    if (!args.Set("oHenchman", pawn) || !le2_squad::BindInputMethod(args)) return "refused: recipient parameter unavailable";
    if (&ref == &le2_squad::orderAttack) {
        if (!le2_squad::Hostile(target) || !args.Set("oTargetActor", target)) return "refused: target unavailable";
    }
    ue3::Vector const at = point ? ue3::Vector{static_cast<float>(point->x), static_cast<float>(point->y), static_cast<float>(point->z)}
                                 : ue3::Vector{};
    if (point && !args.Set("vLocation", at))
        return "refused: position parameter unavailable";
    // The hold order's AI walks to the squadmate's move marker: the game's own move order places it first.
    bool const marker = point && le2_squad::PlaceMoveIndicator(controller, pawn, at);
    if (!ue3::runtime::Call(controller, fn, args)) return "native order not called";
    return point && !marker ? "native order dispatched, the move marker refused (AI outcome pending)" : "native order dispatched (AI outcome pending)";
}
#endif

bool Functions(ue3::Object*& controller) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    controller = player::Controller();
    return !gMenuOpen && !squad_weapons::IsOpen() && le2_squad::CanOrder() && le2_squad::orderAttack.Get() != nullptr &&
        le2_squad::orderFollow.Get() != nullptr && le2_squad::orderHold.Get() != nullptr;
#else

    controller = player::Controller();
    if (controller == nullptr || !player::IsBioPlayerController(controller)) return false;
    if (gMoveToFn.Get() == nullptr || gAttackFn.Get() == nullptr || gFollowFn.Get() == nullptr) {
        if (!gToldNoFunctions) {
            gToldNoFunctions = true;
            log::Warn("squad orders: the QuickCommand natives weren't found on BioPlayerController: no orders");
        }
        return false;
    }
    return true;
#endif
}

std::string CallResult(ue3::Params const& parms, bool called) {
    return called ? (parms.ReturnBool().value_or(false) ? "true" : "false") : "not called";
}

std::string CallFollow(ue3::Object* controller, int index) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return Le2Order(controller, index, le2_squad::orderFollow);
#else

    ue3::Params parms(ue3::runtime::Get(), gFollowFn.Get());
    parms.Set("iSquadMember", static_cast<std::int32_t>(index));
    return CallResult(parms, ue3::runtime::Call(controller, gFollowFn.Get(), parms));
#endif
}

std::string CallAttack(ue3::Object* controller, int index, ue3::Object* target) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return Le2Order(controller, index, le2_squad::orderAttack, target);
#else

    ue3::Params parms(ue3::runtime::Get(), gAttackFn.Get());
    parms.Set("iSquadMember", static_cast<std::int32_t>(index));
    parms.Set("pTarget", target);
    return CallResult(parms, ue3::runtime::Call(controller, gAttackFn.Get(), parms));
#endif
}

// The move: the controller's Rotation turned toward the point for the call (the native drops the point along the controller's
// facing: research/54's trace), and put back.
std::string CallMove(ue3::Object* controller, int index, engine::UnrealVector const& point) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return Le2Order(controller, index, le2_squad::orderHold, nullptr, point);
#else

    ue3::Rotator* const rotation = gRotation.In<ue3::Rotator>(controller);
    if (rotation == nullptr) return "no Rotation to turn";
    std::optional<ue3::Vector> const from = player::Location(controller);
    engine::UnrealVector const origin = from ? engine::UnrealVector{from->x, from->y, from->z} : gPointer.origin;
    engine::UnrealRotation const toward = engine::ToRotation(Sub(point, origin));
    ue3::Function* const moveFn = gMoveToFn.Get();
    ue3::Params parms(ue3::runtime::Get(), moveFn);
    parms.Set("iSquadMember", static_cast<std::int32_t>(index));
    one_call::Writes writes;
    writes.AddInt(&rotation->pitch, toward.pitch);
    writes.AddInt(&rotation->yaw, toward.yaw);
    write_journal::Wrote("SquadOrders.Rotation (toward the point)", rotation, sizeof(*rotation));
    struct MoveCall {
        ue3::Object* controller;
        ue3::Function* fn;
        ue3::Params* parms;
        bool called;
    } ctx{controller, moveFn, &parms, false};
    one_call::Call(writes, [](void* raw) {
        auto* const c = static_cast<MoveCall*>(raw);
        c->called = ue3::runtime::Call(c->controller, c->fn, *c->parms);
    }, &ctx);
    write_journal::Wrote("SquadOrders.Rotation (restored)", rotation, sizeof(*rotation));
    return CallResult(parms, ctx.called);
#endif
}

// The walk to a point: the squadmate's own AI pushed toward it (BioAiController.PushMoveToPoint), the way game/SquadPlace found
// works in VR (2026-11-05: QuickCommandMoveTo ignores the point there and sends them 30 m along the head's facing, whatever
// the controller's Rotation says; the HOLD formation keeps them where they stand). With the HOLD formation set at the point
// first, they walk there and hold it (0.6 m from the ring in the placement's check).
std::string PushMove(ue3::Object* pawn, engine::UnrealVector const& point) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    (void)pawn; (void)point;
    return "native henchman hold order supplies movement";
#else

    ue3::Function* const fn = gPushMoveFn.Get();
    if (fn == nullptr) return "no PushMoveToPoint";
    auto const ai = gPawnController.Read<ue3::Object*>(pawn);
    if (!ai || *ai == nullptr) return "no AI controller on the squadmate";
    ue3::Reflection& r = ue3::runtime::Get();
    if (r.FindFunction(r.ClassOf(*ai), "PushMoveToPoint") != fn) return "the squadmate's controller has no PushMoveToPoint";
    ue3::Params parms(r, fn);
    parms.Set("vLoc", ue3::Vector{static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)});
    parms.Set("PointTolerance", kPointToleranceUnits);
    bool const called = ue3::runtime::Call(*ai, fn, parms);
    return std::format("PushMoveToPoint {}", called ? "called" : "not called");
#endif
}

// A squad power order. tactical: SquadOrderUsePower(nmPower, pPawn) records it on the player controller and ApplyTacticalOrders
// applies it (the weapon order's path, research/19); ai: the member's own controller takes AddUsePower(nmPower, oTarget,
// bOrderedByPlayer, fTimeOut, vTarget). The target: the group's nearest living member, or none (a self-buff, a place power
// at the target's feet).
std::string CallUsePower(ue3::Object* controller, Recipient const& rc, ue3::Name power, ue3::Object* target, std::string const& route,
    std::optional<engine::UnrealVector> point) {
#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
    (void)point;
#endif
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    (void)route; // the sequels take their own game's henchman order below, not ME1's BioAiController.AddUsePower.
    if (!le2_squad::CanOrder() || !le2_squad::RecipientReady(rc.pawn)) return "refused: mode or recipient unavailable";
    auto powers = le2_squad::Powers(rc.pawn);
    auto found = std::find_if(powers.begin(), powers.end(), [&](auto const& p) { return p.name.Key() == power.Key(); });
    if (found == powers.end() || !found->enabled || found->cooldown > 0.0f) return "refused: power absent, disabled or cooling down";
#if defined(MEVR_GAME_LE3)
    if (target != nullptr && (!le2_squad::Living(target) || !le3_powers::ValidTarget(found->object, target))) return "refused: native power target unavailable";
#else
    if (target != nullptr && !le2_squad::Hostile(target)) return "refused: target unavailable";
#endif
#if defined(MEVR_GAME_LE2)
    // ME2: the henchman's own power order (le2_squad::henchmanUsePower), as its attack, follow and hold orders, then the
    // henchman's OnPowerOrdered: what the game's own power wheel calls when a squadmate's power is picked on it (lane BETA6,
    // research/le2-tutorial-gates.md "Lane BETA6"). Not SquadOrderUsePower then ApplyTacticalOrders (until 2026-11-27): the
    // native queued nothing on the henchman's AI and the other is the player's tactical order (it draws Shepard's weapon while
    // he explores and casts the player's own order).
    auto* henchmanOrder = le2_squad::henchmanUsePower.Get();
    if (henchmanOrder == nullptr) return "refused: native henchman power order unavailable";
    auto const targetAt = target != nullptr ? player::Location(target) : std::optional<ue3::Vector>{};
    ue3::Vector const toward = targetAt.value_or(
        point ? ue3::Vector{static_cast<float>(point->x), static_cast<float>(point->y), static_cast<float>(point->z)} : ue3::Vector{});
    ue3::Params henchmanArgs(ue3::runtime::Get(), henchmanOrder);
    if (!henchmanArgs.Set("oHenchman", rc.pawn) || !henchmanArgs.Set("oTargetActor", target) ||
        !henchmanArgs.Set("vTargetLocation", toward) || !henchmanArgs.Set("nmPower", power) || !henchmanArgs.Set("nQueue", std::int32_t{0})) {
        return "refused: henchman power order parameters unavailable";
    }
    int const queuedBefore = le2_squad::QueuedOrders(rc.pawn);
    if (!ue3::runtime::Call(controller, henchmanOrder, henchmanArgs)) return "native henchman power order not called";
    int const queuedAfter = le2_squad::QueuedOrders(rc.pawn);
    if (queuedAfter <= queuedBefore) {
        return std::format("HenchmanOrderUsePower called, but the AI's queue didn't grow ({} -> {}): refused by AddOrder", queuedBefore, queuedAfter);
    }
    bool told = false;
    if (auto* ordered = ue3::runtime::Get().FindFunction(ue3::runtime::Get().ClassOf(rc.pawn), "OnPowerOrdered");
        ordered != nullptr && le2_squad::powerOrdered.Get() != nullptr) {
        ue3::Params event(ue3::runtime::Get(), ordered);
        told = event.Set("nmPower", power) && event.Set("oTargetActor", target) && ue3::runtime::Call(rc.pawn, ordered, event);
    }
    return std::format("HenchmanOrderUsePower queued it on the AI ({} order(s) now), OnPowerOrdered {} (cast outcome pending)",
        queuedAfter, told ? "sent" : "not sent");
#else  // LE3
    auto* order = le2_squad::orderPower.Get();
    if (order == nullptr) return "refused: native power order function unavailable";
    ue3::Params args(ue3::runtime::Get(), order);
    // Native target selection establishes m_bPlayerOrderedPowerUse before the AI evaluates
    // CanUsePower. Calling that override early can incorrectly reject ordered ammo buffs.
    if (point && target == nullptr) {
        auto const origin = player::Location(rc.pawn);
        double const dx = origin ? point->x - origin->x : 0, dy = origin ? point->y - origin->y : 0, dz = origin ? point->z - origin->z : 0;
        if (!origin || !le3_powers::LocationInRange(found->object, std::sqrt(dx * dx + dy * dy + dz * dz))) return "refused: location outside native power range";
        if (!le3_powers::LocationSelectionAllows(controller, found->object)) return "refused: native selected target would override the requested location";
    }
    auto const location = target != nullptr ? player::Location(target) : std::optional<ue3::Vector>{};
    auto const at = location.value_or(point ? ue3::Vector{static_cast<float>(point->x), static_cast<float>(point->y), static_cast<float>(point->z)} : ue3::Vector{});
    bool const valid = args.Set("nmPower", power) && args.Set("pPawn", rc.pawn) && args.Set("nQueue", std::int32_t{0}) &&
        args.SetBool("bShowIndicator", true) && args.Set("pDesiredSelectionTarget", target) && le2_squad::BindInputMethod(args) &&
        args.Set("pDesiredTarget", target) && args.Set("vDesiredTargetLocation", at);
    if (!valid || !ue3::runtime::Call(controller, order, args)) return "native power order not called";
    // LE3 ApplyTacticalOrders consumes the PLAYER's pending order, not this henchman's.
    return args.ReturnBool().value_or(false) ? "native power order accepted (cast outcome pending)" : "native power order refused";
#endif
#else

    if (route == "ai") {
        ue3::Function* const fn = gAiUsePowerFn.Get();
        if (fn == nullptr) return "BioAiController.AddUsePower wasn't found";
        auto const ai = gPawnController.Read<ue3::Object*>(rc.pawn);
        if (!ai || *ai == nullptr) return "no AI controller on the squadmate";
        ue3::Params parms(ue3::runtime::Get(), fn);
        parms.Set("nmPower", power);
        parms.Set("oTarget", target);
        parms.SetBool("bOrderedByPlayer", true);
        parms.Set("fTimeOut", 10.0f);
        if (target != nullptr) {
            if (std::optional<ue3::Vector> const at = player::Location(target)) parms.Set("vTarget", *at);
        }
        bool const called = ue3::runtime::Call(*ai, fn, parms);
        return std::format("AddUsePower {}", called ? "called" : "not called");
    }
    ue3::Function* const order = gOrderPowerFn.Get();
    ue3::Function* const apply = gApplyTacticalFn.Get();
    if (order == nullptr || apply == nullptr) return "SquadOrderUsePower or ApplyTacticalOrders wasn't found";
    ue3::Params parms(ue3::runtime::Get(), order);
    parms.Set("nmPower", power);
    parms.Set("pPawn", rc.pawn);
    bool const ordered = ue3::runtime::Call(controller, order, parms);
    ue3::Params none(ue3::runtime::Get(), apply);
    bool const applied = ordered && ue3::runtime::Call(controller, apply, none);
    return std::format("SquadOrderUsePower {}, ApplyTacticalOrders {}", ordered ? "called" : "not called", applied ? "called" : "not called");
#endif
}

// The player's BioBaseSquad (through Shepard's behaviour), or null.
ue3::Object* Squad() {
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    if (pawn == nullptr) return nullptr;
    auto const behavior = gBehavior.Read<ue3::Object*>(pawn);
    if (!behavior || *behavior == nullptr) return nullptr;
    auto const squad = gSquadOf.Read<ue3::Object*>(*behavior);
    return squad ? *squad : nullptr;
}

// The game's own hold: the member's hold position, then the HOLD formation for that member (the route the Follow native
// takes for FOLLOW, which fires the squad's acknowledgement). The formation read back says whether the game took it.
std::string CallHold(int index, engine::UnrealVector const& point) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return Le2Order(player::Controller(), index, le2_squad::orderHold, nullptr, point);
#else

    ue3::Object* const squad = Squad();
    if (squad == nullptr) return "no squad";
    ue3::Function* const setPosition = gSetHoldPositionFn.Get();
    ue3::Function* const setFormation = gSetFormationFn.Get();
    ue3::Function* const getFormation = gGetFormationFn.Get();
    if (setPosition == nullptr || setFormation == nullptr) return "the squad's hold functions weren't found";
    // The formation first: setting HOLD takes the member's place as its hold position (2026-11-05: a hold point set before it
    // was lost and the squadmate held where she stood), so the point goes in after it.
    ue3::Params formation(ue3::runtime::Get(), setFormation);
    formation.Set("eFormation", kFormationHold);
    formation.SetBool("bForceFormation", true);
    formation.Set("iSquadMember", static_cast<std::int32_t>(index));
    bool const formed = ue3::runtime::Call(squad, setFormation, formation);
    ue3::Params position(ue3::runtime::Get(), setPosition);
    position.Set("nIndex", static_cast<std::int32_t>(index));
    position.Set("vPosition", ue3::Vector{static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)});
    bool const placed = ue3::runtime::Call(squad, setPosition, position);
    std::string now = "?";
    if (getFormation != nullptr) {
        ue3::Params read(ue3::runtime::Get(), getFormation);
        read.Set("nIndex", static_cast<std::int32_t>(index));
        if (ue3::runtime::Call(squad, getFormation, read)) {
            std::uint8_t const f = read.Return<std::uint8_t>().value_or(0);
            now = f == kFormationHold ? "HOLD" : f == kFormationFollow ? "FOLLOW" : std::format("{}", f);
        }
    }
    return std::format("hold position {}, formation {} (now {})", placed ? "set" : "not set", formed ? "set" : "not set", now);
#endif
}

// The cover slots within radiusM of a point (metres): a walk over the live objects, so only when a retreat is possible.
std::vector<sc::Vec3> CoverNear(sc::Vec3 const& at, float radiusM) {
    std::vector<sc::Vec3> out;
    ue3::Reflection& r = ue3::runtime::Get();
    std::int32_t const n = r.ObjectCount();
    for (std::int32_t i = 0; i < n && out.size() < 64; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !ue3::IsA(o, gCoverLink) || gCoverDisabled.ReadBool(o).value_or(false)) continue;
        std::optional<ue3::Vector> const loc = player::Location(o);
        std::optional<ue3::Rotator> const rot = player::Rotation(o);
        if (!loc || !rot) continue;
        sc::Vec3 const link = Metres({loc->x, loc->y, loc->z}, gUpm);
        if (sc::Distance(link, at) > radiusM + 10.0f) continue;
        engine::Basis const axes = engine::ToBasis(engine::UnrealRotation{rot->pitch, rot->yaw, rot->roll});
        auto const slots = gCoverSlots.ElementsOf(o);
        if (!slots) continue;
        for (std::int32_t k = 0; k < slots->count && k < 32; ++k) {
            ue3::Vector const offset = gCoverSlotOffset.Read<ue3::Vector>(slots->At(k)).value_or(ue3::Vector{});
            engine::UnrealVector const world = Add({loc->x, loc->y, loc->z}, engine::Apply(axes, {offset.x, offset.y, offset.z}));
            sc::Vec3 const point = Metres(world, gUpm);
            if (sc::Distance(point, at) <= radiusM) out.push_back(point);
        }
    }
    return out;
}

// ---- Standing orders --------------------------------------------------------------------------------------------------

ss::Settings StandingSettings(hand_calibration::SquadOrders const& s) {
    ss::Settings out;
    out.reassertS = static_cast<float>(s.reassertS);
    out.holdRadiusM = static_cast<float>(s.holdRadiusM);
    out.calmS = static_cast<float>(s.calmS);
    out.retreatHealth = static_cast<float>(s.retreatHealth);
    out.overwhelmCount = s.overwhelmCount;
    out.retreatToCover = s.retreatToCover;
    out.retreatCooldownS = static_cast<float>(s.retreatCooldownS);
    out.retreat.retreatM = static_cast<float>(s.retreatM);
    out.retreat.coverSearchM = static_cast<float>(s.coverSearchM);
    return out;
}

void DropStanding(char who, char const* why) {
    for (auto it = gStandings.begin(); it != gStandings.end();) {
        if (it->intent.who == who) {
            log::Info("squad orders: {}'s standing {} order ends: {}", who, ss::Name(it->intent.kind), why);
            it = gStandings.erase(it);
        } else {
            ++it;
        }
    }
}

void KeepStanding(ss::Intent const& intent) {
    DropStanding(intent.who, "replaced");
    ss::Standing standing;
    standing.intent = intent;
    standing.sinceIssueS = 0.0;  // the order was just given
    gStandings.push_back(standing);
    log::Info("squad orders: {} keeps a standing {} order {}{}{}", intent.who, ss::Name(intent.kind), ss::Name(intent.until),
        intent.returnAfter ? ", then comes back" : ", and stays", intent.mayRetreat ? "" : ", no matter what");
}

std::string IssueText(ss::Issue const& issue) {
    switch (issue.kind) {
    case ss::Issue::MoveTo: return "move";
    case ss::Issue::Follow: return "follow";
    case ss::Issue::Attack: return std::format("attack E{}", issue.group);
    case ss::Issue::Retreat: return std::format("retreat to {} ({:.1f}, {:.1f})", issue.cover ? "cover" : "open ground", issue.point.x, issue.point.y);
    case ss::Issue::None: break;
    }
    return "nothing";
}

void TickStandings(double dt, hand_calibration::SquadOrders const& s) {
    if (gStandings.empty()) return;
    if (!s.standing) {
        gStandings.clear();
        return;
    }
    ue3::Object* controller = nullptr;
    bool const callable = Functions(controller);
    sc::Scene const& scene = squad_context::Scene();
    std::vector<sc::Group> const& groups = squad_context::Groups();
    ss::Settings const settings = StandingSettings(s);
    std::vector<Recipient> const members = Recipients(true, 0);
    for (ss::Standing& st : gStandings) {
        Recipient const* who = nullptr;
        for (Recipient const& r : members) {
            if (r.letter == st.intent.who) who = &r;
        }
        ss::Observation seen;
        seen.dt = dt;
        if (who == nullptr) {
            seen.alive = false;
        } else {
            std::optional<ue3::Vector> const at = player::Location(who->pawn);
            seen.position = at ? Metres({at->x, at->y, at->z}, gUpm) : sc::Vec3{};
            for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
                if (m.pawn == who->pawn) {
                    seen.alive = m.health != 0.0f;
                    seen.health = m.health < 0.0f ? 1.0f : std::clamp(m.health > 1.0f ? m.health / 100.0f : m.health, 0.0f, 1.0f);
                }
            }
        }
        for (sc::Hostile const& h : scene.hostiles) {
            if (h.health <= 0.0f) continue;
            if (sc::Distance(h.position, st.intent.point) <= settings.calmRadiusM) ++seen.hostilesNearPoint;
            if (who != nullptr && sc::Distance(h.position, seen.position) <= settings.overwhelmRadiusM) ++seen.hostilesNearMember;
        }
        seen.groupAlive = sc::Find(groups, st.intent.group) != nullptr;
        seen.combat = scene.combat;
        seen.shepard = scene.player;
        if (who != nullptr) {
            for (sc::Hostile const& h : scene.hostiles) {
                if (h.health > 0.0f && sc::Distance(h.position, seen.position) <= settings.calmRadiusM) seen.threats.push_back(h.position);
            }
            bool const mayRetreatNow = st.intent.mayRetreat && settings.retreatToCover && st.sinceRetreatS >= settings.retreatCooldownS &&
                (seen.health < settings.retreatHealth || seen.hostilesNearMember >= settings.overwhelmCount);
            if (mayRetreatNow) seen.cover = CoverNear(seen.position, settings.retreat.retreatM + settings.retreat.coverSearchM + 2.0f);
        }
        ss::Issue const issue = st.Advance(seen, settings);
        if (issue.kind == ss::Issue::None && !st.Done()) continue;
        std::string result = "no squadmate";
        if (who != nullptr && callable && issue.kind != ss::Issue::None) {
            switch (issue.kind) {
            case ss::Issue::MoveTo:
                // A drifted hold under the HOLD formation: its hold position again, never QuickCommandMoveTo, whose point comes
                // from the camera's view in VR (2026-11-05: it dragged a held squadmate 30 m ahead every reassertS).
                // The hold position alone never walks them (the placement's finding), so their AI is pushed to the point too.
                if (s.holdFormation && st.intent.kind == ss::Kind::HoldAt) {
                    result = CallHold(who->index, Units(issue.point, gUpm)) + "; " + PushMove(who->pawn, Units(issue.point, gUpm));
                } else {
                    result = CallMove(controller, who->index, Units(issue.point, gUpm));
                }
                break;
            case ss::Issue::Follow: result = CallFollow(controller, who->index); break;
            case ss::Issue::Retreat: {
                engine::UnrealVector const where = Units(issue.point, gUpm);
                result = s.holdFormation ? CallHold(who->index, where) + "; " + PushMove(who->pawn, where) : CallMove(controller, who->index, where);
                break;
            }
            case ss::Issue::Attack: {
                ue3::Object* const target = NearestOfGroup(issue.group);
                result = target != nullptr ? CallAttack(controller, who->index, target) : "no living member of the group";
                break;
            }
            case ss::Issue::None: break;
            }
        }
        if (st.Done()) {
            ++gEnded;
            log::Info("squad orders: {}'s standing {} order ends ({}){}", st.intent.who, ss::Name(st.intent.kind), issue.why,
                issue.kind != ss::Issue::None ? std::format(": {} -> {}", IssueText(issue), result) : std::string());
        } else {
            ++gReasserted;
            log::Info("squad orders: {}'s standing {} order: {} ({}) -> {}", st.intent.who, ss::Name(st.intent.kind), IssueText(issue), issue.why, result);
        }
    }
    gStandings.erase(std::remove_if(gStandings.begin(), gStandings.end(), [](ss::Standing const& st) { return st.Done(); }), gStandings.end());
}

// ---- Dispatch -------------------------------------------------------------------------------------------------------------

std::string Dispatch(sc::Resolved const& given, sc::Action const& action, std::optional<engine::UnrealVector> point, sp::StandingHint const& hint) {
    sc::Resolved r = given;
    // A move to cover is a hold at its far side (research/54 "Landmarks"): the slot farthest from the nearest group.
    std::string coverNote;
    if (r.landmark != 0) {
        if (sc::Landmark const* const l = sc::Find(squad_context::Landmarks(), r.landmark)) {
            point = Units(sc::LandmarkPoint(*l, squad_context::Groups(), squad_context::Scene()), gUpm);
            if (r.order == sc::Order::Move) r.order = sc::Order::Hold;
            coverNote = std::format("cover L{} ({}, {} slots)", l->id, l->type, l->slots.size());
        } else {
            return std::format("refused: cover L{} is gone", r.landmark);
        }
    }
    ue3::Object* controller = nullptr;
    if (!Functions(controller)) return controller == nullptr ? "no player controller" : "the game's order functions weren't found";
    hand_calibration::SquadOrders const s = hand_calibration::GetSquadOrders();
    std::vector<Recipient> const to = Recipients(r.all, r.who);
    if (to.empty()) return "nobody to order";
    std::string names;
    for (Recipient const& rc : to) names += std::format("{}{} (squad index {})", names.empty() ? "" : ", ", rc.name, rc.index);
    std::string returns;
    auto const note = [&](std::string const& result) { returns += std::format("{}{}", returns.empty() ? "" : "/", result); };
    if (!coverNote.empty()) note(coverNote);
    auto const until = [&](ss::Until byDefault) {
        switch (hint.until) {
        case sp::StandingHint::Until::Calm: return ss::Until::Calm;
        case sp::StandingHint::Until::GroupGone: return ss::Until::GroupGone;
        case sp::StandingHint::Until::Relieved: return ss::Until::Relieved;
        case sp::StandingHint::Until::Default: break;
        }
        return byDefault;
    };
    // "Go left", "move up", "cover the right": a point that way from the player's feet (an attack that way was resolved to a group).
    if (!point && action.target.kind == sc::Target::Direction && (r.order == sc::Order::Move || r.order == sc::Order::Hold)) {
        constexpr float kDirectionM = 8.0f;
        point = Units(sc::DirectionPoint(squad_context::Scene(), static_cast<sc::Sector>(action.target.index), kDirectionM), gUpm);
    }
    // The squad's answer (game/SquadAck): expected after each order, the game's line or ours.
    auto const expect = [&](Recipient const& rc, sc::Order order) { squad_ack::Expect(rc.pawn, rc.letter, rc.name, order, gClock); };
    std::string what;
    // "Sniper, those on the bridge", "shoot him with your sniper": the weapon named with an order is equipped first, through
    // the squad menu's switch (until 2026-11-09 only an equip alone read the weapon, and the order went out with the gun in hand).
    if (r.weapon >= 0 && r.order != sc::Order::None) {
        for (Recipient const& rc : to) note(std::format("equip {}: {}", sc::WeaponCode(r.weapon), squad_weapons::GiveWeapon(rc.pawn, r.weapon)));
    }
    switch (r.order) {
    case sc::Order::Follow:
    case sc::Order::Regroup:
        for (Recipient const& rc : to) {
            DropStanding(rc.letter, "called back");
            note(CallFollow(controller, rc.index));
            expect(rc, sc::Order::Follow);
        }
        what = std::format("follow: native follow order for {} -> {}", names, returns);
        break;
    case sc::Order::Hold: {
        // Hold a place: move there and keep it; hold here: keep where they stand (the standing brings them back when they drift).
        if (!point && r.group != 0) {
            if (sc::Group const* const g = sc::Find(squad_context::Groups(), r.group)) point = Units(g->centre, gUpm);
        }
        for (Recipient const& rc : to) {
            engine::UnrealVector where = point.value_or(engine::UnrealVector{});
            std::optional<ue3::Vector> const at = player::Location(rc.pawn);
            if (!point) {
                if (!at) {
                    note("no position");
                    continue;
                }
                where = {at->x, at->y, at->z};
            }
            bool const distant = point && at && Len(Sub(where, {at->x, at->y, at->z})) / gUpm > s.holdRadiusM;  // not `far`: a Windows.h macro
            // The HOLD formation walks them to its point by itself (the henchman AI's GetFollowTargets reads it); a
            // QuickCommandMoveTo first would send them along the camera's view instead, overriding it (2026-11-05, game/SquadPlace).
            if (distant && !s.holdFormation) note(CallMove(controller, rc.index, where));
            if (s.holdFormation) {
                note(CallHold(rc.index, where));
                if (distant) note(PushMove(rc.pawn, where));  // the hold position alone never walks them there (2026-11-05)
            } else if (!distant) {
                note("holds here");
            }
            expect(rc, sc::Order::Hold);
            if (s.standing) {
                ss::Intent intent;
                intent.who = rc.letter;
                intent.kind = ss::Kind::HoldAt;
                intent.point = Metres(where, gUpm);
                intent.until = until(ss::Until::Calm);
                intent.returnAfter = !hint.stay;
                intent.mayRetreat = !hint.noRetreat;
                KeepStanding(intent);
            }
        }
        what = std::format("hold {}: {} for {} -> {}", point ? std::format("at ({:.0f}, {:.0f}, {:.0f})", point->x, point->y, point->z) : std::string("here"),
            s.holdFormation ? "the game's HOLD formation" : "a move, re-asserted", names, returns);
        break;
    }
    case sc::Order::Attack: {
        ue3::Object* const target = NearestOfGroup(r.group);
        if (target == nullptr) return std::format("attack: no living member of E{} to target", r.group);
        for (Recipient const& rc : to) {
            note(CallAttack(controller, rc.index, target));
            expect(rc, sc::Order::Attack);
            if (s.standing) {
                ss::Intent intent;
                intent.who = rc.letter;
                intent.kind = ss::Kind::AttackGroup;
                intent.group = r.group;
                intent.until = until(ss::Until::GroupGone);
                intent.returnAfter = hint.comeBack;
                intent.mayRetreat = !hint.noRetreat;
                KeepStanding(intent);
            }
        }
        what = std::format("attack E{} ({}): native attack order for {} -> {}", r.group, ue3::runtime::FullName(target), names, returns);
        break;
    }
    case sc::Order::Move: {
        if (!point && r.group != 0) {
            if (sc::Group const* const g = sc::Find(squad_context::Groups(), r.group)) point = Units(g->centre, gUpm);
        }
        if (!point) return "move: no point to move to";
        for (Recipient const& rc : to) {
            if (s.holdFormation) {
                // The placement's way (2026-11-05): the HOLD formation at the point, then the AI walked there; they hold it until
                // it's calm (the standing orders' return), or until relieved / "stay there". QuickCommandMoveTo ignores the point in VR.
                note(CallHold(rc.index, *point));
                note(PushMove(rc.pawn, *point));
            } else {
                note(CallMove(controller, rc.index, *point));
            }
            expect(rc, sc::Order::Move);
            // A move is a hold at the point (with the formation it must be: nothing else releases HOLD); "and stay" / "until ..."
            // keeps them there after it's calm. Without the formation, only those hints make a hold of it.
            bool const keep = s.standing && (s.holdFormation || hint.stay || hint.until != sp::StandingHint::Until::Default || hint.noRetreat);
            if (keep) {
                ss::Intent intent;
                intent.who = rc.letter;
                intent.kind = ss::Kind::HoldAt;
                intent.point = Metres(*point, gUpm);
                intent.until = until(ss::Until::Calm);
                intent.returnAfter = !hint.stay;
                intent.mayRetreat = !hint.noRetreat;
                KeepStanding(intent);
            } else {
                DropStanding(rc.letter, "moved elsewhere");
            }
        }
        what = std::format("move to ({:.0f}, {:.0f}, {:.0f}): {} for {} -> {}", point->x, point->y, point->z,
            s.holdFormation ? "the HOLD formation there and PushMoveToPoint" : "QuickCommandMoveTo", names, returns);
        break;
    }
    case sc::Order::Use: {
        std::optional<ue3::Name> const power = squad_context::PowerName(r.power);
        if (!power) return std::format("use {}: the game's name for the power isn't known yet", r.power);
        ue3::Object* target = r.group != 0 ? NearestOfGroup(r.group) : nullptr;
        if (r.group != 0 && target == nullptr) return std::format("use {}: no living member of E{} to target", r.power, r.group);
        if (r.ally != 0) {
            for (auto const& member : squad_weapons::Members(true)) {
                if (squad_context::LetterOf(member.classId) == r.ally) target = member.pawn;
            }
            if (!target) return "refused: ally left the current squad";
        }
        if (r.locationPower && target == nullptr && !point) return "refused: power location was not observed";
        if (!r.locationPower || r.selfPower || target != nullptr) point.reset();
        for (Recipient const& rc : to) {
            note(CallUsePower(controller, rc, *power, target, s.powerRoute, point));
            expect(rc, sc::Order::Use);
        }
        what = std::format("use {} ({}){}: the {} route for {} -> {}", r.power, ue3::runtime::NameText(*power),
            target != nullptr ? std::format(" on E{} ({})", r.group, ue3::runtime::FullName(target)) : std::string(), s.powerRoute, names, returns);
        break;
    }
    case sc::Order::None:
        if (r.weapon < 0) return "nothing to dispatch";
        for (Recipient const& rc : to) note(squad_weapons::GiveWeapon(rc.pawn, r.weapon));
        what = std::format("equip {}: the squad menu's switch for {} -> {}", sc::WeaponCode(r.weapon), names, returns);
        break;
    case sc::Order::Cancel:
    case sc::Order::Repeat:
        return "nothing to dispatch";
    }
    sc::Command record;
    record.who = r.all ? 0 : r.who;
    record.action = action;
    record.group = r.group;
    record.time = gClock;
    gHistory.push_back(record);
    if (gHistory.size() > kHistory) gHistory.erase(gHistory.begin());
    return what;
}

std::string GiveResolved(sc::Action const& action, std::optional<engine::UnrealVector> point, sp::StandingHint const& hint) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (gMenuOpen || squad_weapons::IsOpen() || engine::World() != gWorld || !le2_squad::CanOrder()) return "refused: squad orders unavailable in this mode or menu";
#endif
    sc::Resolved const r = sc::Validate(action, squad_context::Scene(), squad_context::Groups(), squad_context::Landmarks(), {}, gHistory);
    std::string outcome;
    if (!r.ok) {
        outcome = std::format("refused: {}", r.problem);
    } else if (r.notReady) {
        outcome = std::format("not ready: {} in {:.0f} s", r.power, r.readyInS);
    } else {
        outcome = Dispatch(r, action, point, hint);
    }
    gLast = std::format("{} -> {}", sc::Line(action), outcome);
    log::Info("squad orders: {}", gLast);
    return outcome;
}

}  // namespace

void SetMenuOpen(bool open) { gMenuOpen = open; }

void Tick(double deltaSeconds, Link const& link) {
    gMenuOpen = link.menuOpen;
    gClock += deltaSeconds;
    hand_calibration::SquadOrders const s = hand_calibration::GetSquadOrders();
    vr::controllers::State const controllers = vr::controllers::Latest();
    ue3::Object* const controller = LayerReady() ? player::Controller() : nullptr;
    std::optional<std::uint8_t> const mode = controller != nullptr ? player::GameMode(controller) : std::nullopt;
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    bool const onFoot = mode && *mode == 0 && pawn != nullptr;
    if (frame && frame->unitsPerMeter > 0.0) gUpm = frame->unitsPerMeter;
    if (frame && onFoot) {
        ReadPointer(*frame, controllers, s, false, pawn);
    } else {
        gPointer = {};
    }
    // Standing orders and the order history belong to the level they were given in: a new world (a level change, a load)
    // drops them, or a hold was re-issued at the old level's coordinates for up to maxAgeS (Codex review 2026-11-06,
    // gameM#4). Null while a level loads: only a different live world counts.
    if (void const* const world = engine::World(); world != nullptr && world != gWorld) {
        if (gWorld != nullptr && (!gStandings.empty() || !gHistory.empty())) {
            log::Info("squad orders: a new world: {} standing orders and {} remembered orders dropped", gStandings.size(), gHistory.size());
        }
        gStandings.clear();
        gHistory.clear();
        gWorld = world;
    }
    if (s.enabled && onFoot && !link.menuOpen && !squad_weapons::IsOpen()) {
        TickStandings(deltaSeconds, s);
    }
    if (ue3::runtime::Up()) {  // every game: the sequels hear the AI's vocalization (game/SquadAck)
        squad_ack::Settings ack;
        ack.fallback = s.ackFallback;
        ack.fallbackS = s.ackFallbackS;
        ack.moveSet = s.ackMoveSet;
        ack.holdSet = s.ackHoldSet;
        ack.attackSet = s.ackAttackSet;
        squad_ack::Tick(gClock, ack);
    }
}

std::string Give(sc::Action const& action) {
    return GiveResolved(action, std::nullopt, {});
}

std::string GivePower(int squadIndex, ue3::Name power, ue3::Object* target, std::optional<engine::UnrealVector> point, bool& ok) {
    ok = false;
    ue3::Object* controller = nullptr;
    if (!LayerReady() || !Functions(controller) || controller == nullptr) {
        return "refused: the squad's order functions aren't reachable now";
    }
    Recipient rc;
    for (squad_weapons::MemberView const& m : squad_weapons::Members(true)) {
        if (m.squadIndex == squadIndex) {
            rc = {m.squadIndex, squad_context::LetterOf(m.classId), m.name, m.pawn};
        }
    }
    if (rc.pawn == nullptr) {
        return std::format("refused: no squadmate {} in the squad now", squadIndex);
    }
    if (target != nullptr) {
        point.reset();  // an enemy: the order's own target (a place power aimed at an enemy goes to the enemy)
    }
    hand_calibration::SquadOrders const s = hand_calibration::GetSquadOrders();
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    std::string const route = "native";
#else
    // ME1: the tactical order takes no target (ApplyTacticalOrders picks its own), so a chosen enemy goes to the member's AI.
    std::string const route = target != nullptr ? std::string("ai") : s.powerRoute;
#endif
    std::string const result = CallUsePower(controller, rc, power, target, route, point);
    ok = result.find("refused") == std::string::npos && result.find("not called") == std::string::npos &&
         result.find("wasn't found") == std::string::npos && result.find("unavailable") == std::string::npos &&
         result.find("no AI controller") == std::string::npos;
    gLast = std::format("{}'s {}{} by the squad's power wheel ({} route) -> {}", rc.name, ue3::runtime::NameText(power),
        target != nullptr ? std::format(" at {}", ue3::runtime::FullName(target))
        : point          ? std::format(" at ({:.0f}, {:.0f}, {:.0f})", point->x, point->y, point->z)
                         : std::string(),
        route, result);
    log::Info("squad orders: {}", gLast);
    return result;
}

std::string GiveAt(sc::Action const& action, engine::UnrealVector const& point, bool untilCalledBack) {
    sp::StandingHint hint;
    if (untilCalledBack) {
        hint.until = sp::StandingHint::Until::Relieved;
        hint.stay = true;
    }
    return GiveResolved(action, point, hint);
}

std::string Say(std::string_view transcript, double secondsAgo) {
    hand_calibration::SquadOrders const s = hand_calibration::GetSquadOrders();
    sc::Scene const& scene = squad_context::Scene();
    std::vector<sc::Group> const& groups = squad_context::Groups();
    sp::Settings ps;
    std::vector<sc::Landmark> const& landmarks = squad_context::Landmarks();
    sp::Parsed const parsed = sp::Parse(transcript, scene, groups, landmarks, squad_context::Roster(), ps);
    std::string lines;
    for (sp::Clause const& c : parsed.clauses) {
        lines += std::format("{}{} ({:.2f}{}{})", lines.empty() ? "" : "; ", sc::Line(c.action), c.confidence,
            c.unresolved.empty() ? "" : ", unresolved: ", c.unresolved);
    }
    log::Info("squad orders: say \"{}\" -> {}{}{}{}", transcript, parsed.empty ? "nothing that looks like an order" : lines,
        parsed.correction ? "; a correction" : "", parsed.cancel ? "; a cancel" : "", parsed.notes.empty() ? "" : "; " + parsed.notes);
    if (parsed.empty) {
        return "nothing that looks like an order";
    }
    if (parsed.confidence < s.minConfidence) {
        std::string why;
        for (sp::Clause const& c : parsed.clauses) {
            if (!c.unresolved.empty()) why += (why.empty() ? "" : "; ") + c.unresolved;
        }
        return std::format("not sure ({:.2f} < {:.2f}): {}; parsed {}", parsed.confidence, s.minConfidence, why.empty() ? "-" : why, lines);
    }
    // The deictics, from where the head and the hands pointed `secondsAgo`; a place for a move or a hold from the left hand's ray now.
    std::vector<sc::Deictic> deictics;
    std::optional<engine::UnrealVector> place;
    for (sp::DeicticWord const& d : parsed.deictics) {
        deictics.push_back({d.index, d.word, squad_context::ResolveAgo(secondsAgo)});
        if (d.place && !place && gPointer.valid) {
            place = TraceRay(player::BioPawn(player::Controller()), gPointer.origin, gPointer.direction, gUpm);
        }
    }
    std::string outcomes;
    for (sp::Clause const& c : parsed.clauses) {
        std::string outcome;
        if (c.action.order == sc::Order::Cancel) {
            for (Recipient const& rc : Recipients(true, 0)) DropStanding(rc.letter, "belayed");
            outcome = "belayed: the standing orders are dropped (the game's own order can't be undone; a follow calls them back)";
        } else {
            sc::Action action = c.action;
            std::optional<engine::UnrealVector> point;
            std::string supporting;
            if (c.supportOf != 0) {
                // Support X: what X is attacking (her standing, else her last order), else where X is.
                for (ss::Standing const& st : gStandings) {
                    if (st.intent.who != c.supportOf) continue;
                    if (st.intent.kind == ss::Kind::AttackGroup && sc::Find(groups, st.intent.group) != nullptr) {
                        action.target = {sc::Target::Group, st.intent.group};
                        supporting = std::format("{}'s target E{}", c.supportOf, st.intent.group);
                    } else {
                        action.order = sc::Order::Move;
                        action.target = {};
                        point = Units(st.intent.point, gUpm);
                        supporting = std::format("{}'s held point", c.supportOf);
                    }
                }
                if (supporting.empty()) {
                    for (auto it = gHistory.rbegin(); it != gHistory.rend() && supporting.empty(); ++it) {
                        if (it->who == c.supportOf && it->group != 0 && sc::Find(groups, it->group) != nullptr) {
                            action.target = {sc::Target::Group, it->group};
                            supporting = std::format("{}'s last target E{}", c.supportOf, it->group);
                        }
                    }
                }
                if (supporting.empty()) {
                    for (Recipient const& rc : Recipients(true, 0)) {
                        if (rc.letter != c.supportOf) continue;
                        if (std::optional<ue3::Vector> const at = player::Location(rc.pawn)) {
                            action.order = sc::Order::Move;
                            action.target = {};
                            point = engine::UnrealVector{at->x, at->y, at->z};
                            supporting = std::format("{}'s side", c.supportOf);
                        }
                    }
                }
                if (supporting.empty()) supporting = std::format("{} isn't here: the gun's target", c.supportOf);
            }
            sc::Resolved const r = sc::Validate(action, scene, groups, landmarks, deictics, gHistory);
            if (r.ok && (r.order == sc::Order::Move || r.order == sc::Order::Hold || r.locationPower) && action.target.kind == sc::Target::Pointed && r.landmark == 0) {
                point = place;  // "over there": the floor the left hand's ray hits (a pointed group's or cover's place comes from the resolution)
            }
            outcome = !r.ok ? std::format("refused: {}", r.problem)
                : r.notReady ? std::format("not ready: {} in {:.0f} s", r.power, r.readyInS)
                             : Dispatch(r, action, point, c.standing);
            if (!supporting.empty()) outcome = std::format("supporting {}: {}", supporting, outcome);
            gLast = std::format("{} -> {}", sc::Line(action), outcome);
            log::Info("squad orders: {}", gLast);
        }
        outcomes += std::format("{}{}: {}", outcomes.empty() ? "" : "\n", sc::Line(c.action), outcome);
    }
    return outcomes;
}

std::string StatusJson() {
    std::string standings;
    for (ss::Standing const& st : gStandings) {
        standings += std::format("{}{{\"who\": \"{}\", \"kind\": \"{}\", \"until\": \"{}\", \"phase\": \"{}\", \"ageS\": {}, \"group\": {}, \"returnAfter\": {}, "
                                 "\"mayRetreat\": {}}}",
            standings.empty() ? "" : ", ", st.intent.who, ss::Name(st.intent.kind), ss::Name(st.intent.until), ss::Name(st.phase),
            json::JsonNumber(st.ageS), st.intent.group, st.intent.returnAfter ? "true" : "false", st.intent.mayRetreat ? "true" : "false");
    }
    return std::format("{{\"pointer\": {{\"valid\": {}, \"hit\": {}, \"group\": {}, \"distanceM\": {}, "
                       "\"member\": {}, \"traced\": {}}}, \"last\": {}, \"history\": {}, "
                       "\"standings\": [{}], \"reasserted\": {}, \"ended\": {}}}",
        gPointer.valid ? "true" : "false", json::JsonString(sg::Name(gPointer.hit)), gPointer.group, json::JsonNumber(gPointer.distanceM),
        gPointer.member, gPointer.traced ? "true" : "false", json::JsonString(gLast), gHistory.size(), standings, gReasserted, gEnded);
}

void LogStats() {
    std::string standings;
    for (ss::Standing const& st : gStandings) {
        standings += std::format("{}{} {} {} ({:.0f} s)", standings.empty() ? "" : ", ", st.intent.who, ss::Name(st.intent.kind), ss::Name(st.intent.until), st.ageS);
    }
    log::Info("squad orders: {} standing re-orders, {} ended{}{}", gReasserted, gEnded,
        standings.empty() ? std::string() : std::format("; standing: {}", standings), gLast.empty() ? std::string() : std::format("; last: {}", gLast));
}

void Shutdown() {
    gPointer = {};
    gHistory.clear();
    gStandings.clear();
}

}  // namespace mevr::game::squad_orders
