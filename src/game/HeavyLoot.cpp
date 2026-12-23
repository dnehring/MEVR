// SPDX-License-Identifier: MIT
#include "game/HeavyLoot.hpp"

#if defined(MEVR_GAME_LE3)
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/HeavyLoot.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/CallFunction.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/HandCalibration.hpp"
#include "game/Player.hpp"
#include "game/TargetLaser.hpp"
#include "game/ViewAnchor.hpp"
#include "game/WorldTrace.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <vector>
#endif

namespace mevr::game::heavy_loot {

#if defined(MEVR_GAME_LE3)
namespace {

namespace hl = ik::heavy_loot;
using engine::UnrealVector;

// How the game's script does it (SFXGame.pcc, read offline 2026-12-03 with conversation-scan; docs/systems/weapons.md):
// SFXHeavyWeapon.PutDownWeapon throws the weapon away when it is empty, when gameconfig.DropHeavyWeaponOnHolster, or in single
// player when bTossOnWeaponSwitch; otherwise it does nothing, so a kept heavy weapon is switched off with the game's
// immediate switch (SFXInventoryManager.SetWeaponImmediately: the old weapon Inactive, detached, to its attach slot).
// BioPawn.TossWeapon(Weap, ForceVelocity) -> SFXWeapon.DropFrom spawns the SFXDroppedPickup (its Inventory the weapon) and calls
// its SetPickupMesh; the player then has no weapon, and RemoveFromInventory's ClientSwitchToBestWeapon draws another.
ue3::ClassRef gHeavyClass{"SFXGame.SFXHeavyWeapon", ue3::kEveryGame};
ue3::ClassRef gDroppedPickupClass{"SFXGame.SFXDroppedPickup", ue3::kEveryGame};
ue3::ClassRef gWeaponFactoryClass{"SFXGame.SFXWeaponFactory", ue3::kEveryGame};
ue3::FunctionRef gPutDownFn{"SFXGame.SFXHeavyWeapon.PutDownWeapon", ue3::kEveryGame};
ue3::FunctionRef gSwitchWeaponFn{"SFXGame.BioPlayerController.SwitchWeapon", ue3::kEveryGame};
ue3::FieldRef gSwitchWeaponWpn{gSwitchWeaponFn, "oWpn"};
ue3::FieldRef gInvManager{"Engine.Pawn", "InvManager", ue3::kEveryGame};
ue3::FieldRef gPendingWeapon{"Engine.InventoryManager", "PendingWeapon", ue3::kEveryGame};
ue3::FieldRef gOwner{"Engine.Actor", "Owner", ue3::kEveryGame};
ue3::FieldRef gLocation{"Engine.Actor", "Location", ue3::kEveryGame};
ue3::FieldRef gVelocity{"Engine.Actor", "Velocity", ue3::kEveryGame};
ue3::FieldRef gLifeSpan{"Engine.Actor", "LifeSpan", ue3::kEveryGame};
ue3::FieldRef gPhysics{"Engine.Actor", "Physics", ue3::kEveryGame};
ue3::FieldRef gPickupInventory{"Engine.DroppedPickup", "Inventory", ue3::kEveryGame};
ue3::FieldRef gPickupInventoryClass{"Engine.DroppedPickup", "InventoryClass", ue3::kEveryGame};
ue3::FieldRef gFactoryWeaponClass{"SFXGame.SFXWeaponFactory", "WeaponClass", ue3::kEveryGame};
ue3::FieldRef gPlayerSelection{"SFXGame.BioPlayerController", "m_oPlayerSelection", ue3::kEveryGame};
ue3::FieldRef gSelectionTarget{"SFXGame.BioPlayerSelection", "m_oCurrentSelectionTarget", ue3::kEveryGame};
ue3::FunctionRef gSetWeaponImmediatelyFn{"SFXGame.BioPawn.SetWeaponImmediately", ue3::kEveryGame};
ue3::FunctionRef gTossWeaponFn{"SFXGame.BioPawn.TossWeapon", ue3::kEveryGame};
ue3::FunctionRef gUpdateLoadoutFn{"SFXGame.SFXPawn_Player.UpdatePlayerLoadoutInfo", ue3::kEveryGame};
ue3::FunctionRef gOutOfAmmoFn{"SFXGame.SFXWeapon.OutOfAmmo", ue3::kEveryGame};
ue3::FunctionRef gTryUseFn{"SFXGame.BioPlayerController.TryUse", ue3::kEveryGame};
ue3::FunctionRef gSetLocationFn{"Engine.Actor.SetLocation", ue3::kEveryGame};
ue3::FunctionRef gSetPhysicsFn{"Engine.Actor.SetPhysics", ue3::kEveryGame};
// The pickup's SetPickupMesh: DroppedPickup's, and SFXDroppedPickup's if it overrides it (the call lands on the one it has).
ue3::FunctionRef gSetPickupMeshFn{"Engine.DroppedPickup.SetPickupMesh", ue3::kEveryGame};
ue3::FunctionRef gSetPickupMeshSfxFn{"SFXGame.SFXDroppedPickup.SetPickupMesh", ue3::kEveryGame};

constexpr std::uint8_t kPhysFalling = 2;
constexpr double kHandMaxSpeed = 5.0;       // m/s: a let-go is a drop or a toss, never a throw across the room
constexpr double kReachM = 0.55;            // the hand's reach to a weapon in the world (its pickup's centre)
constexpr double kAfterDropS = 2.0;         // the game's own draw after the toss is put away this long after it
constexpr double kStartBackOffUnits = 8.0;  // a drop that would start in a wall starts this far before it, toward the eyes
constexpr std::size_t kMaxWatched = 8;
constexpr int kMaxRescues = 2;

bool gReady = false;     // every handle resolved and the handlers registered
bool gSettingOn = true;  // [Holsters] heavyLoot as last read
ue3::Function* gSwitchWeapon = nullptr;
ue3::Kept gPawn;
ue3::Kept gEmpty;  // the heavy weapon in hand while it is out of ammo (the game throws that one away)

// A switch off the heavy weapon the game asked for, made next tick by the immediate switch.
struct Swap {
    bool active = false;
    ue3::Kept target;  // empty: to no weapon (on the back)
    bool toNone = false;
    std::string from;
};
Swap gSwap;

// The drop under way: SetPickupMesh's handler finds its pickup during TossWeapon.
struct Drop {
    bool active = false;
    ue3::Object* weapon = nullptr;
    ue3::Object* pickup = nullptr;
};
Drop gDrop;
std::vector<ue3::Kept> gSeen;  // heavy weapons' pickups the game made by itself (a swap at a pick up), to watch

struct Watched {
    ue3::Kept pickup;
    std::string name;
    double floorZ = 0.0;
    double age = 0.0;
    bool settled = false;
    int rescues = 0;
};
std::vector<Watched> gWatched;

hl::LetGo gLetGo;
hl::HandVelocity gHandVelocity;
double gAfterDrop = -1.0;
unsigned gStows = 0, gDrops = 0, gPickups = 0, gRefusals = 0, gKeeps = 0, gRescues = 0, gAutoPutAways = 0;
bool gToldWaitTrigger = false;
bool gToldOff = false;
bool gToldLaser = false;

ue3::Vector F(UnrealVector const& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}
UnrealVector U(ue3::Vector const& v) {
    return {v.x, v.y, v.z};
}
std::string V(UnrealVector const& v) {
    return std::format("({:.0f}, {:.0f}, {:.0f})", v.x, v.y, v.z);
}
double Dist(UnrealVector const& a, UnrealVector const& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

bool IsHeavyClass(ue3::Object* cls) {
    ue3::Class* const heavy = gHeavyClass.Get();
    return cls != nullptr && heavy != nullptr &&
           ue3::runtime::Get().IsChildOf(reinterpret_cast<ue3::Struct const*>(cls), heavy);
}

// A heavy weapon lying in the world: one the game dropped (SFXDroppedPickup) or one the level placed (SFXWeaponFactory).
bool IsHeavyPickup(ue3::Object* actor) {
    if (!ue3::runtime::IsAlive(actor)) {
        return false;
    }
    if (ue3::IsA(actor, gDroppedPickupClass)) {
        return IsHeavyClass(gPickupInventoryClass.Read<ue3::Object*>(actor).value_or(nullptr));
    }
    if (ue3::IsA(actor, gWeaponFactoryClass)) {
        return IsHeavyClass(gFactoryWeaponClass.Read<ue3::Object*>(actor).value_or(nullptr));
    }
    return false;
}

bool CallBool(ue3::Object* object, ue3::FunctionRef& ref) {
    ue3::Function* const f = ref.Get();
    if (f == nullptr || !ue3::runtime::IsAlive(object)) {
        return false;
    }
    ue3::Params parms(ue3::runtime::Get(), f);
    ue3::runtime::Call(object, f, parms);
    return parms.ReturnBool().value_or(false);
}

bool SetWeaponImmediately(ue3::Object* pawn, ue3::Object* weapon) {
    ue3::Function* const f = gSetWeaponImmediatelyFn.Get();
    ue3::Params parms(ue3::runtime::Get(), f);
    parms.Set("Wpn", weapon);
    ue3::runtime::Call(pawn, f, parms);
    return parms.ReturnBool().value_or(false);
}

bool SetLocation(ue3::Object* actor, UnrealVector const& at) {
    ue3::Function* const f = gSetLocationFn.Get();
    ue3::Params parms(ue3::runtime::Get(), f);
    parms.Set("NewLocation", F(at));
    ue3::runtime::Call(actor, f, parms);
    return parms.ReturnBool().value_or(false);
}

void SetPhysics(ue3::Object* actor, std::uint8_t physics) {
    ue3::Function* const f = gSetPhysicsFn.Get();
    ue3::Params parms(ue3::runtime::Get(), f);
    parms.Set("newPhysics", physics);
    ue3::runtime::Call(actor, f, parms);
}

void WriteVelocity(ue3::Object* actor, UnrealVector const& velocity, char const* tag) {
    if (ue3::Vector* const v = gVelocity.In<ue3::Vector>(actor)) {
        *v = F(velocity);
        write_journal::Wrote(tag, v);
    }
}

// The game's lifespans off: the pickup's (DroppedWeaponLifespan) and its weapon's, which DropFrom also sets; a weapon that
// expired would leave a pickup that gives nothing.
void KeepAlive(ue3::Object* pickup) {
    for (ue3::Object* const actor : {pickup, gPickupInventory.Read<ue3::Object*>(pickup).value_or(nullptr)}) {
        if (float* const life = ue3::runtime::IsAlive(actor) ? gLifeSpan.In<float>(actor) : nullptr; life != nullptr && *life != 0.0f) {
            *life = 0.0f;
            write_journal::Wrote("HeavyLoot.lifeSpan", life);
        }
    }
}

double FloorUnder(ue3::Object* pawn, UnrealVector const& at) {
    if (std::optional<double> const z = world_trace::FloorZ(pawn, F(at), 10.0, 400.0)) {
        return *z;
    }
    std::optional<ue3::Vector> const p = player::Location(pawn);
    double const half = player::CollisionHalfHeight(pawn).value_or(90.0);
    return p ? p->z - half : at.z;
}

void Watch(ue3::Object* pickup, double floorZ) {
    for (Watched const& w : gWatched) {
        if (w.pickup.Live() == pickup) {
            return;
        }
    }
    if (gWatched.size() >= kMaxWatched) {
        log::Info("heavy loot: {} heavy weapons in the world already: the oldest one ({}) is no longer watched", kMaxWatched,
            gWatched.front().name);
        gWatched.erase(gWatched.begin());
    }
    gWatched.push_back({ue3::Kept{pickup}, ue3::runtime::FullName(gPickupInventory.Read<ue3::Object*>(pickup).value_or(nullptr)),
        floorZ, 0.0, false, 0});
    KeepAlive(pickup);
}

// Put down again in front of the player, on the floor there, falling the last few centimetres.
void Rescue(ue3::Object* pawn, Watched& w, ue3::Object* pickup, std::string_view why) {
    std::optional<ue3::Vector> const p = player::Location(pawn);
    std::optional<ue3::Vector> const at = gLocation.Read<ue3::Vector>(pickup);
    if (!p || !at) {
        return;
    }
    double dx = at->x - p->x;
    double dy = at->y - p->y;
    double const d = std::sqrt(dx * dx + dy * dy);
    if (d < 1.0) {
        dx = 1.0, dy = 0.0;
    } else {
        dx /= d, dy /= d;
    }
    UnrealVector spot{p->x + dx * 0.5 * engine::kUnitsPerMeter, p->y + dy * 0.5 * engine::kUnitsPerMeter, p->z};
    spot.z = FloorUnder(pawn, spot) + 0.25 * engine::kUnitsPerMeter;
    bool const moved = SetLocation(pickup, spot);
    WriteVelocity(pickup, {}, "HeavyLoot.rescueVelocity");
    SetPhysics(pickup, kPhysFalling);
    ++w.rescues;
    ++gRescues;
    w.age = 0.0;
    w.settled = false;
    w.floorZ = spot.z - 0.25 * engine::kUnitsPerMeter;
    log::Info("heavy loot: the dropped {} ({}, at {}): set down again in front of you at {}{}", w.name, why, V(U(*at)), V(spot),
        moved ? "" : " (SetLocation refused: left where it was)");
}

void StepWatched(ue3::Object* pawn, double deltaSeconds) {
    for (ue3::Kept const& seen : gSeen) {
        if (ue3::Object* const pickup = seen.Live()) {
            ue3::Object* const weapon = gPickupInventory.Read<ue3::Object*>(pickup).value_or(nullptr);
            if (CallBool(weapon, gOutOfAmmoFn)) {
                log::Info("heavy loot: the game threw away an empty {}: left to the game", ue3::runtime::FullName(weapon));
                continue;
            }
            std::optional<ue3::Vector> const at = gLocation.Read<ue3::Vector>(pickup);
            log::Info("heavy loot: the game threw {} to the ground (a pick up's swap): it stays, and it is watched",
                ue3::runtime::FullName(weapon));
            Watch(pickup, FloorUnder(pawn, at ? U(*at) : UnrealVector{}));
        }
    }
    gSeen.clear();
    for (auto it = gWatched.begin(); it != gWatched.end();) {
        ue3::Object* const pickup = it->pickup.Live();
        if (pickup == nullptr) {
            log::Info("heavy loot: the {} is no longer on the ground (picked up, or the level went)", it->name);
            it = gWatched.erase(it);
            continue;
        }
        KeepAlive(pickup);
        it->age += std::max(deltaSeconds, 0.0);
        if (!it->settled) {
            std::optional<ue3::Vector> const at = gLocation.Read<ue3::Vector>(pickup);
            hl::SettleInput in;
            in.ageS = it->age;
            in.falling = gPhysics.Read<std::uint8_t>(pickup).value_or(kPhysFalling) == kPhysFalling;
            in.z = at ? at->z : it->floorZ;
            in.floorZ = it->floorZ;
            in.unitsPerMeter = engine::kUnitsPerMeter;
            hl::SettleStep const s = hl::Settle(in);
            if (s.verdict == hl::Verdict::Settled) {
                it->settled = true;
                log::Info("heavy loot: the dropped {} came to rest at {} ({:.0f} cm over the floor it fell from), {:.1f} s after it "
                          "left the hand", it->name, at ? V(U(*at)) : std::string("?"), at ? at->z - it->floorZ : 0.0, it->age);
            } else if (s.verdict == hl::Verdict::Rescue) {
                if (it->rescues < kMaxRescues) {
                    Rescue(pawn, *it, pickup, s.reason);
                } else {
                    it->settled = true;
                    log::Warn("heavy loot: the dropped {}: {} again after {} tries: left where it is ({})", it->name, s.reason,
                        kMaxRescues, at ? V(U(*at)) : std::string("?"));
                }
            }
        }
        ++it;
    }
}

// The game's SetPickupMesh, after it ran: the drop's pickup, or one the game made with a heavy weapon by itself.
void OnSetPickupMesh(ue3::Object* context, ue3::Function* /*function*/, void* /*result*/) {
    if (!gReady || !ue3::IsA(context, gDroppedPickupClass)) {
        return;
    }
    ue3::Object* const inventory = gPickupInventory.Read<ue3::Object*>(context).value_or(nullptr);
    if (gDrop.active && inventory == gDrop.weapon) {
        gDrop.pickup = context;
        return;
    }
    if (gSettingOn && inventory != nullptr && ue3::IsA(inventory, gHeavyClass) && gSeen.size() < kMaxWatched) {
        gSeen.emplace_back(context);
    }
}

// SFXHeavyWeapon.PutDownWeapon on the player's heavy weapon. True skips it (the game's toss).
bool OnPutDownWeapon(ue3::Object* context, ue3::Function* /*function*/, ue3::Function* caller, std::uint8_t* callerLocals,
    void* /*result*/) {
    ue3::Object* const pawn = gPawn.Live();
    if (!gReady || pawn == nullptr || gOwner.Read<ue3::Object*>(context).value_or(nullptr) != pawn) {
        return false;
    }
    ue3::Object* target = nullptr;
    bool const fromSwitch = caller != nullptr && caller == gSwitchWeapon && callerLocals != nullptr;
    if (fromSwitch) {
        target = gSwitchWeaponWpn.Read<ue3::Object*>(callerLocals).value_or(nullptr);
    } else if (ue3::Object* const inventory = gInvManager.Read<ue3::Object*>(pawn).value_or(nullptr)) {
        target = gPendingWeapon.Read<ue3::Object*>(inventory).value_or(nullptr);
    }
    // BioPlayerController.SwitchWeapon puts the heavy weapon in hand down after the switch: when the switch was TO it (drawn from
    // an empty hand, it is in hand already), that would throw away the weapon just drawn. Never, setting or not.
    if (target == context) {
        return true;
    }
    if (!gSettingOn || gEmpty.Live() == context) {
        return false;  // the game's own rule (or an empty one: thrown away)
    }
    gSwap.active = true;
    gSwap.target = ue3::Kept{target};
    gSwap.toNone = target == nullptr;
    gSwap.from = caller != nullptr ? ue3::runtime::FullName(caller) : std::string("the game");
    return true;
}

void ApplySwap(ue3::Object* pawn) {
    if (!gSwap.active) {
        return;
    }
    Swap const swap = gSwap;
    gSwap = {};
    ue3::Object* const target = swap.target.Live();
    if (!swap.toNone && target == nullptr) {
        log::Info("heavy loot: the switch {} asked for went with its weapon: nothing done", swap.from);
        return;
    }
    ++gKeeps;
    bool const ok = SetWeaponImmediately(pawn, target);
    log::Info("heavy loot: kept the heavy weapon: {} asked to switch {} (the game would throw it away): the immediate switch "
              "(SetWeaponImmediately) {}", swap.from, target != nullptr ? "to " + ue3::runtime::FullName(target) : std::string("to no weapon"),
        ok ? "made it" : "said no");
}

void DoStow(Input const& in, Step& step) {
    bool const ok = SetWeaponImmediately(in.pawn, nullptr);
    ++gStows;
    step.stowed = true;
    log::Info("heavy loot: let go at the back: the {} goes on your back (SetWeaponImmediately(None) {}); both hands draw it again",
        ue3::runtime::FullName(in.heavyHeld), ok ? "done" : "said no");
}

void DoDrop(Input const& in, Step& step) {
    auto const frame = view_anchor::Current();
    if (!frame) {
        log::Info("heavy loot: let go away from the back, but there's no view anchor: on the back instead");
        DoStow(in, step);
        return;
    }
    UnrealVector const hand = engine::ToWorld(*frame, in.grip);
    UnrealVector const eye = frame->headWorld;
    UnrealVector start = hand;
    std::string startWhy = "at the hand";
    if (std::optional<world_trace::Hit> const hit = world_trace::Along(in.pawn, F(eye), F(hand))) {
        double const d = Dist(eye, U(hit->location));
        double const back = d > kStartBackOffUnits ? kStartBackOffUnits / d : 1.0;
        start = {hit->location.x + (eye.x - hit->location.x) * back, hit->location.y + (eye.y - hit->location.y) * back,
            hit->location.z + (eye.z - hit->location.z) * back};
        startWhy = std::format("before {} between the eyes and the hand", ue3::runtime::FullName(hit->actor));
    }
    ik::Vec3 v = hl::CapSpeed(gHandVelocity.Velocity().value_or(ik::Vec3{}), kHandMaxSpeed);
    XrVector3f const tip{in.grip.x + static_cast<float>(v.x), in.grip.y + static_cast<float>(v.y), in.grip.z + static_cast<float>(v.z)};
    UnrealVector const tipWorld = engine::ToWorld(*frame, tip);
    UnrealVector velocity{tipWorld.x - hand.x, tipWorld.y - hand.y, tipWorld.z - hand.z};
    if (Dist(velocity, {}) < 1.0) {
        velocity = {0.0, 0.0, -1.0};  // a zero ForceVelocity would be the game's own toss (forward and up)
    }
    double const floorZ = FloorUnder(in.pawn, start);
    ue3::Object* const weapon = in.heavyHeld;
    std::string const name = ue3::runtime::FullName(weapon);
    gDrop = {true, weapon, nullptr};
    {
        ue3::Function* const f = gTossWeaponFn.Get();
        ue3::Params parms(ue3::runtime::Get(), f);
        parms.Set("Weap", weapon);
        parms.Set("ForceVelocity", F(velocity));
        ue3::runtime::Call(in.pawn, f, parms);
    }
    ue3::Object* const pickup = ue3::runtime::IsAlive(gDrop.pickup) ? gDrop.pickup : nullptr;
    gDrop = {};
    if (ue3::Function* const f = gUpdateLoadoutFn.Get()) {
        ue3::Params parms(ue3::runtime::Get(), f);
        ue3::runtime::Call(in.pawn, f, parms);  // the loadout without it (as the game's own toss does)
    }
    ++gDrops;
    step.dropped = true;
    gAfterDrop = kAfterDropS;
    if (pickup == nullptr) {
        log::Warn("heavy loot: let go of the {}: the game made no pickup for it (TossWeapon: CanThrow false, or the spawn failed)",
            name);
        return;
    }
    bool const moved = SetLocation(pickup, start);
    WriteVelocity(pickup, velocity, "HeavyLoot.dropVelocity");
    Watch(pickup, floorZ);
    log::Info("heavy loot: let go of the {} away from the back: it falls from {} ({}{}), at {:.1f} m/s, the floor {:.0f} cm under it",
        name, V(start), startWhy, moved ? "" : "; SetLocation refused: where the game put it", ik::Length(v), start.z - floorZ);
}

// The game draws another weapon after the toss (RemoveFromInventory's ClientSwitchToBestWeapon): only holsters draw.
void StepAfterDrop(Input const& in) {
    if (gAfterDrop < 0.0) {
        return;
    }
    gAfterDrop -= std::max(in.deltaSeconds, 0.0);
    if (in.held != nullptr && in.heavyHeld == nullptr && !in.gripDown) {
        ++gAutoPutAways;
        log::Info("heavy loot: the game drew the {} after the drop: put away (only holsters draw)", ue3::runtime::FullName(in.held));
        SetWeaponImmediately(in.pawn, nullptr);
        gAfterDrop = -1.0;
    }
}

// A new squeeze at a heavy weapon lying in the world: the game's own use of it.
void StepPickUp(Input const& in, Step& step) {
    if (!in.newSqueeze || !in.handTracked || in.controller == nullptr) {
        return;
    }
    auto const frame = view_anchor::Current();
    if (!frame) {
        return;
    }
    UnrealVector const hand = engine::ToWorld(*frame, in.grip);
    double const reach = kReachM * (frame->unitsPerMeter > 0.0 ? frame->unitsPerMeter : engine::kUnitsPerMeter);
    std::vector<ue3::Object*> candidates;
    for (Watched const& w : gWatched) {
        if (ue3::Object* const p = w.pickup.Live()) {
            candidates.push_back(p);
        }
    }
    if (ue3::Object* const selection = gPlayerSelection.Read<ue3::Object*>(in.controller).value_or(nullptr)) {
        ue3::Object* const target = gSelectionTarget.Read<ue3::Object*>(selection).value_or(nullptr);
        if (IsHeavyPickup(target) && std::find(candidates.begin(), candidates.end(), target) == candidates.end()) {
            candidates.push_back(target);
        }
    }
    ue3::Object* best = nullptr;
    double bestD = reach;
    for (ue3::Object* const c : candidates) {
        if (std::optional<ue3::Vector> const at = gLocation.Read<ue3::Vector>(c)) {
            double const d = Dist(hand, U(*at));
            if (d <= bestD) {
                best = c;
                bestD = d;
            }
        }
    }
    if (best == nullptr) {
        return;
    }
    step.claims = true;
    ue3::Function* const f = gTryUseFn.Get();
    ue3::Params parms(ue3::runtime::Get(), f);
    parms.Set("Selection", best);
    std::string const name = ue3::runtime::FullName(best);
    ue3::runtime::Call(in.controller, f, parms);
    if (parms.ReturnBool().value_or(false)) {
        ++gPickups;
        step.pickedUp = true;
        log::Info("heavy loot: picked up {} with the hand ({:.0f} cm from it): the game's own use (TryUse)", name, bestD);
    } else {
        ++gRefusals;
        step.refused = true;
        log::Info("heavy loot: squeezed at {} ({:.0f} cm): the game won't give it (TryUse said no: too far from the body, or "
                  "busy)", name, bestD);
    }
}

}  // namespace

bool TryStartup() {
    if (gReady) {
        return true;  // the handlers are in already
    }
    gSwitchWeapon = gSwitchWeaponFn.Get();
    ue3::Function* const putDown = gPutDownFn.Get();
    ue3::Function* const mesh = gSetPickupMeshFn.Get();
    ue3::Function* const meshSfx = gSetPickupMeshSfxFn.Get();
    ue3::FunctionRef* const functions[] = {&gSwitchWeaponFn, &gSetWeaponImmediatelyFn, &gTossWeaponFn, &gUpdateLoadoutFn,
        &gOutOfAmmoFn, &gTryUseFn, &gSetLocationFn, &gSetPhysicsFn};
    std::string missing;
    for (ue3::FunctionRef* const f : functions) {
        if (f->Get() == nullptr) {
            missing += std::format(" {}", f->Path());
        }
    }
    ue3::FieldRef* const fields[] = {&gSwitchWeaponWpn, &gInvManager, &gPendingWeapon, &gOwner, &gLocation, &gVelocity, &gLifeSpan,
        &gPhysics, &gPickupInventory, &gPickupInventoryClass, &gFactoryWeaponClass, &gPlayerSelection, &gSelectionTarget};
    for (ue3::FieldRef* const f : fields) {
        if (f->Get() == nullptr) {
            missing += std::format(" field {}", f->Name());
        }
    }
    if (gHeavyClass.Get() == nullptr || gDroppedPickupClass.Get() == nullptr || gWeaponFactoryClass.Get() == nullptr) {
        missing += " a class (SFXHeavyWeapon, SFXDroppedPickup or SFXWeaponFactory)";
    }
    ue3::Reflection& reflection = ue3::runtime::Get();
    bool const answerable = putDown != nullptr && reflection.Parameters(putDown).empty() && reflection.ParmsSize(putDown) == 0;
    if (!answerable) {
        missing += putDown == nullptr ? " SFXHeavyWeapon.PutDownWeapon" : " (SFXHeavyWeapon.PutDownWeapon has parameters)";
    }
    if (mesh == nullptr && meshSfx == nullptr) {
        missing += " DroppedPickup.SetPickupMesh";
    }
    if (!missing.empty()) {
        gReady = false;
        log::Warn("heavy loot: off, not found:{} (ME3's heavy weapon keeps the game's own rule: thrown away at a switch)", missing);
        return false;
    }
    engine::call_function::AddAnswerHandler(putDown, &OnPutDownWeapon);
    for (ue3::Function* const f : {mesh, meshSfx}) {
        if (f != nullptr) {
            engine::call_function::AddPostHandler(f, &OnSetPickupMesh);
        }
    }
    gReady = true;
    log::Info("heavy loot: ready ([Holsters] heavyLoot): the game's PutDownWeapon on your heavy weapon is answered (kept, the "
              "immediate switch instead), a let-go at the back puts it there, anywhere else it falls from the hand (TossWeapon) "
              "and stays; a squeeze at one in the world picks it up (TryUse)");
    return true;
}

bool Keeps() {
    return gReady && hand_calibration::GetHolsters().heavyLoot;
}

Step Tick(Input const& in) {
    Step step;
    gSettingOn = hand_calibration::GetHolsters().heavyLoot;
    if (!gReady || in.pawn == nullptr) {
        return step;
    }
    if (gPawn.Live() != in.pawn) {
        gPawn = ue3::Kept{in.pawn};
        gLetGo.Reset();
        gHandVelocity.Reset();
        gSwap = {};
        gAfterDrop = -1.0;
    }
    gEmpty = ue3::Kept{in.heavyHeld != nullptr && CallBool(in.heavyHeld, gOutOfAmmoFn) ? in.heavyHeld : nullptr};
    ApplySwap(in.pawn);
    if (!gSettingOn) {
        if (!gToldOff) {
            gToldOff = true;
            log::Info("heavy loot: off ([Holsters] heavyLoot = 0): a heavy weapon is thrown away at a switch, as the game does");
        }
        gLetGo.Reset();
        return step;
    }
    gToldOff = false;
    StepWatched(in.pawn, in.deltaSeconds);
    StepAfterDrop(in);
    if (in.handTracked) {
        gHandVelocity.Add(in.deltaSeconds, ik::Vec3{in.grip.x, in.grip.y, in.grip.z});
    } else {
        gHandVelocity.Reset();
    }
    if (in.enabled) {
        hl::LetGoInput li;
        // The mission's targeting laser stays in the hand (game/TargetLaser: the game never lets it be put down either).
        bool const laser = in.heavyHeld != nullptr && target_laser::Is(in.heavyHeld);
        if (laser && !gToldLaser) {
            log::Info("heavy loot: the targeting laser is in the hand: a let-go leaves it there (the mission needs it)");
        }
        gToldLaser = laser;
        li.heavyHeld = in.heavyHeld != nullptr && gEmpty.Live() == nullptr && !laser;
        li.gripDown = in.gripDown;
        li.trigger = in.trigger;
        li.inBack = in.inBack;
        hl::LetGoStep const s = gLetGo.Update(li);
        if (s.waitsForTrigger && !gToldWaitTrigger) {
            gToldWaitTrigger = true;
            log::Info("heavy loot: let go of the heavy weapon while firing: it {} once the trigger is let go",
                s.inBack ? "goes on your back" : "falls");
        } else if (!s.waitsForTrigger) {
            gToldWaitTrigger = false;
        }
        if (s.action == hl::LetGoAction::Stow) {
            DoStow(in, step);
        } else if (s.action == hl::LetGoAction::Drop) {
            DoDrop(in, step);
        }
        // With a heavy weapon already in hand the game swaps them (GiveWeaponToPlayer throws the one in hand down).
        StepPickUp(in, step);
    } else {
        gLetGo.Reset();
    }
    return step;
}

void Inactive() {
    gLetGo.Reset();
    gHandVelocity.Reset();
    gToldWaitTrigger = false;
}

std::string StatusJson() {
    namespace json = vr::test_request;
    std::string watched;
    for (Watched const& w : gWatched) {
        ue3::Object* const p = w.pickup.Live();
        std::optional<ue3::Vector> const at = p != nullptr ? gLocation.Read<ue3::Vector>(p) : std::nullopt;
        watched += std::format("{}{{\"weapon\": \"{}\", \"settled\": {}, \"rescues\": {}, \"overFloorCm\": {}}}", watched.empty() ? "" : ", ",
            w.name, w.settled ? "true" : "false", w.rescues, json::JsonNumber(at ? at->z - w.floorZ : 0.0));
    }
    return std::format("{{\"ready\": {}, \"on\": {}, \"stows\": {}, \"drops\": {}, \"pickups\": {}, \"refusals\": {}, \"keeps\": {}, "
                       "\"rescues\": {}, \"autoPutAways\": {}, \"watched\": [{}]}}",
        gReady ? "true" : "false", gSettingOn ? "true" : "false", gStows, gDrops, gPickups, gRefusals, gKeeps, gRescues,
        gAutoPutAways, watched);
}

#else  // ME1 and ME2: their heavy weapons (ME2's) are part of the loadout; nothing to do.

bool TryStartup() {
    return false;
}
bool Keeps() {
    return false;
}
Step Tick(Input const& /*input*/) {
    return {};
}
void Inactive() {}
std::string StatusJson() {
    return "null";
}

#endif

} // namespace mevr::game::heavy_loot
