// SPDX-License-Identifier: MIT
// The power VFX's feed from the game (game/PowerVfx.hpp).
#include "game/PowerVfx.hpp"

#include "core/Log.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/SettingsFile.hpp"
#include "core/vr/VfxBolt.hpp"
#include "core/vr/VfxDash.hpp"
#include "engine/CallFunction.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/ArmIk.hpp"
#include "game/ConsoleRequest.hpp"
#include "game/Player.hpp"
#include "game/ProjectileBus.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Reflect.hpp"
#include "ue3/Memory.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"
#include "core/WriteJournal.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::power_vfx {
namespace {

namespace kit = vr::vfx;

// The charge script's own class (ME2: the level package BioP_Char's SFXGameContent_Powers): its fields are resolved only once a
// cast shows the class is loaded, and again after a load if they failed.
constexpr char kChargeClass[] = "SFXGameContent_Powers.SFXPowerScript_BioticCharge";
constexpr char kChargeName[] = "SFXPowerScript_BioticCharge";

ue3::FunctionRef gStartPhase{"SFXGame.BioPowerScript.StartPhase", ue3::kEveryGame};
// The charge script's own StartPhase: the engine runs a script's override (ProcessEvent and script calls match the function they
// run), so a handler on the base never sees the charge (research/86 9.10). Content: in memory with the level (BioP_Char's powers).
ue3::FunctionRef gChargeStartPhase{"SFXGameContent_Powers.SFXPowerScript_BioticCharge.StartPhase", ue3::kEveryGame};
std::uint32_t gHookEpoch = 0;
ue3::Function* gHookedOverride = nullptr;   // the override the handlers were added for
double gOverrideCheckS = 0.0;
// Test only (`mevr vfx chargedrones on`): ME2's drones refuse the charge (SFXPawn_AssaultDrone's own CanBeBioticCharged; the
// base BioPawn's says yes), and Save 4's level spawns nothing else, so a test's charge at the level's drone gets a yes.
ue3::Function* gHookedDrone = nullptr;   // SFXPawn_AssaultDrone.CanBeBioticCharged, found on the live class
bool gChargeDrones = false;
ue3::FieldRef gCaster{kChargeClass, "Caster", ue3::kEveryGame};
ue3::FieldRef gCachedTarget{kChargeClass, "CachedTarget", ue3::kEveryGame};
ue3::FieldRef gTeleportLocation{kChargeClass, "CachedTeleportLocation", ue3::kEveryGame};
ue3::FieldRef gStartDelay{kChargeClass, "TeleportStartDelay", ue3::kEveryGame};
ue3::FieldRef gTeleportDelay{kChargeClass, "TeleportDelay", ue3::kEveryGame};
ue3::FieldRef gImpactDelay{kChargeClass, "ImpactDelay", ue3::kEveryGame};
ue3::FieldRef gCounterScale{kChargeClass, "CounterTimeScaleValue", ue3::kEveryGame};
ue3::FieldRef gTimeDilation{"Engine.Actor", "CustomTimeDilation", ue3::kEveryGame};
ue3::FieldRef gCylinder{"Engine.Actor", "CollisionComponent", ue3::kEveryGame};
ue3::FieldRef gPawnCylinder{"Engine.Pawn", "CylinderComponent", ue3::kEveryGame};
ue3::FieldRef gCollisionHeight{"Engine.CylinderComponent", "CollisionHeight", ue3::kEveryGame};
ue3::FieldRef gCollisionRadius{"Engine.CylinderComponent", "CollisionRadius", ue3::kEveryGame};
ue3::FieldRef gTargetLocation{"Engine.Actor", "Location", ue3::kEveryGame};
// The test's way to a real cast on a save without the power (`mevr vfx givecharge`): the game's own SFXPowerManager.AddPower, as
// its cheat GivePower does (the shipped build has no cheat manager), then the new power's Rank 1.
ue3::FieldRef gPowerManager{"SFXGame.BioPawn", "PowerManager", ue3::kEveryGame};
ue3::FunctionRef gAddPower{"SFXGame.SFXPowerManager.AddPower", ue3::kEveryGame};
ue3::ClassRef gChargePower{"SFXGameContent_Powers.SFXPower_BioticCharge", ue3::kEveryGame};
ue3::FieldRef gPowerRank{"SFXGame.SFXPower", "Rank", ue3::kEveryGame};
// The power's class isn't in memory until a pawn uses it: loaded as the game's own AddPowerByClassName loads it.
ue3::FunctionRef gLoadSeekFree{"SFXGame.SFXEngine.LoadSeekFreeObject", ue3::kEveryGame};
ue3::ClassRef gClassClass{"Core.Class", ue3::kEveryGame};
ue3::FunctionRef gDynamicLoad{"Core.Object.DynamicLoadObject", ue3::kEveryGame};
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gTimeSeconds{"Engine.WorldInfo", "TimeSeconds", ue3::kEveryGame};

std::optional<double> WorldSeconds(ue3::Object const* actor) {
    ue3::Object* const world = actor != nullptr ? gWorldInfo.Read<ue3::Object*>(actor).value_or(nullptr) : nullptr;
    auto const t = world != nullptr ? gTimeSeconds.Read<float>(world) : std::nullopt;
    return t ? std::optional<double>(static_cast<double>(*t)) : std::nullopt;
}


bool gStarted = false;
bool gWatching = false;   // the StartPhase handler is registered (the game's charge is fed)
bool gOn = false;
bool gBoltFeed = true;    // [Vfx] bolt (on by default since 2026-11-24, the owner), or `mevr vfx bolt feed on|off` (game/PowerVfxBolt.inc)
// [Vfx] boltPowers: the kinds a cast flies a bolt for (the owner, 2026-11-25: the throw kind only; "throw, pull, warp" as before).
unsigned gBoltKinds = kit::bolt::kDefaultBoltKinds;
std::uint64_t gBoltUnlisted = 0;  // casts of a bolt kind boltPowers leaves out

double NowS() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// A charge script's phase began (the handler), for the next tick to confirm.
struct Pending {
    ue3::Kept script;
    double atS = 0.0;
    double worldS = -1.0;   // WorldInfo.TimeSeconds then
    float dilation = -1.0f; // the caster's CustomTimeDilation as the phase's call returned
    bool set = false;
};
Pending gPending;

// The running dash.
struct Dash {
    bool active = false;
    bool test = false;               // `mevr vfx dash`: no script, B straight ahead
    double holdAt = -1.0;            // `mevr vfx dash <m> at <s>`: the kit held at that moment ...
    double holdUntilS = 0.0;         // ... until then (for snapshots)
    ue3::Kept script;
    ue3::Kept caster;
    double startS = 0.0;
    float startDelay = 0.5f, teleportDelay = 0.8667f, impactDelay = 1.1f;
    engine::UnrealVector a{};        // the floor under the caster at the cast (world)
    engine::UnrealVector b{};        // where it lands (world), the last read
    bool haveB = false;
    engine::UnrealVector lastPawn{};
    bool haveLastPawn = false;
    bool jumpLogged = false;
    bool teleport = true;            // the test moves the pawn at TeleportDelay, as the game's charge does
    bool teleported = false;
    double clockS = 0.0;             // the caster's clock since the cast (game time times its dilation)
    engine::UnrealVector testTarget{};   // the test's stand-in for what it hits
    double lastWorldS = -1.0;        // WorldInfo.TimeSeconds at the last tick
    std::uint32_t serial = 0;
    std::uint32_t sent = 0;
    double lastSentS = -1.0;         // the clock in the last event sent (running or paused)
    double lastBuzzS = -1.0;         // the haptics (Buzz): the clock at the last tick, the teleport's kick and the impact's thump
    bool kicked = false;
    bool thumped = false;
};
Dash gDash;
std::uint32_t gSerial = 0;
std::uint64_t gCasts = 0, gConfirmed = 0, gRefused = 0;
std::string gLastRefusal;

// `mevr vfx freeze <s> ...` (test only): the game paused at those moments of every dash (on the dash's own clock, the caster's
// game time), so a script snapshots the same moments of the game's own Charge with the feed off and of the game's and ours
// with it on. Armed, the charge is watched whatever the feed; with the feed off nothing goes to the host.
std::vector<double> gFreezeAt;
std::size_t gFreezeNext = 0;
std::uint64_t gFreezes = 0;
double gLastFreezeS = -1.0;
std::uint32_t gLastFreezeSerial = 0;

bool Armed() {
    return !gFreezeAt.empty();
}

// The game paused now, as the console's `pause` does.
void Freeze(double elapsed) {
    std::string output;
    bool const ran = console_request::RunCommand("pause", &output);
    ++gFreezes;
    gLastFreezeS = elapsed;
    gLastFreezeSerial = gDash.serial;
    log::Info("power vfx: dash {} frozen at {:.3f} s for a snapshot (asked {:.3f}; the console's pause ran {}; the feed {})",
        gDash.serial, elapsed, gFreezeAt[gFreezeNext], ran, gOn ? "on" : "off: the game's own effect alone");
    ++gFreezeNext;
}

// Bones of the drawn first-person arms, by the skeleton's names (found again for another mesh).
struct Bones {
    ue3::Object const* asset = nullptr;
    int head = -1, ls = -1, le = -1, lw = -1, rs = -1, re = -1, rw = -1;
    int lmid = -1, lidx = -1, lpink = -1;   // the left hand's finger roots (the biotic hand's direction and palm; optional)
    bool Found() const { return head >= 0 && ls >= 0 && le >= 0 && lw >= 0 && rs >= 0 && re >= 0 && rw >= 0; }
};
Bones gBones;
bool gToldBones = false;

// The biotic hand this tick (SetBioticHand), published by Tick.
BioticHand gHandIn;
double gHandInAt = -1e9;
bool gHandShown = false;  // the last event sent was visible (one invisible event follows when it stops)
// The melee hand this tick (SetMeleeHand: ME3's fist), published by Tick as the right hand's event.
MeleeHand gMeleeIn;
double gMeleeInAt = -1e9;
bool gMeleeShown = false;

int BoneNamed(engine::skeleton::RefSkeleton const& skeleton, std::string_view name) {
    for (std::size_t i = 0; i < skeleton.names.size(); ++i) {
        if (skeleton.names[i] == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string ClassNameOf(ue3::Object const* object) {
    if (object == nullptr || !ue3::runtime::Up()) {
        return {};
    }
    ue3::Reflection& r = ue3::runtime::Get();
    return r.NameText(reinterpret_cast<ue3::Object const*>(r.ClassOf(object)));
}

void OnStartPhase(ue3::Object* context, ue3::Function*, void*) {
    if (!(gOn || Armed()) || context == nullptr || gDash.active) {
        return;
    }
    std::string const cls = ClassNameOf(context);
    if (cls != kChargeName) {
        // Which powers' phases the hook sees (the first few kinds): the path works whatever Shepard's class.
        static std::string seen[8];
        static int count = 0;
        bool known = false;
        for (int k = 0; k < count; ++k) known |= seen[k] == cls;
        if (!known && count < 8) {
            seen[count++] = cls;
            log::Info("power vfx: a power's phase began ({}): not the Biotic Charge", cls);
        }
        return;
    }
    gPending.script = ue3::Kept(context);
    gPending.atS = NowS();
    gPending.worldS = -1.0;
    gPending.dilation = -1.0f;
    if (ue3::Object* const pawn = player::Pawn(player::Controller())) {
        // The casting phase sets the caster's CustomTimeDilation inside this call; a tick later it read 1.00 on a real cast
        // (research/86 9.10), so it's read here, as the call returns.
        gPending.dilation = gTimeDilation.Read<float>(pawn).value_or(-1.0f);
        log::Info("power vfx: a Biotic Charge phase began (the caster's time dilation {:.2f} as it returned)", gPending.dilation);
        gWorldInfo.Get();  // (resolved here on the game thread)
        if (ue3::Object* const world = gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr)) {
            gPending.worldS = static_cast<double>(gTimeSeconds.Read<float>(world).value_or(-1.0f));
        }
    }
    gPending.set = true;
    ++gCasts;
}

void OnStartPhaseEvent(ue3::Object* context, ue3::Function* function, void* parms, void*) {
    OnStartPhase(context, function, parms);
}

bool OnDroneChargeable(ue3::Object*, ue3::Function*, ue3::Function*, std::uint8_t*, void* result) {
    if (!gChargeDrones) {
        return false;   // the game's own answer
    }
    if (result != nullptr) {
        *static_cast<std::uint32_t*>(result) = 1;
    }
    return true;
}

void SyncHookEpoch() {
    std::uint32_t const epoch = ue3::detail::HandleEpoch();
    if (gHookEpoch != epoch) {
        gHookEpoch = epoch;
        gHookedOverride = nullptr;
        gHookedDrone = nullptr;
    }
}

// The charge's test at a drone (game thread; the answer table has room for a late add).
bool HookDroneTest() {
    SyncHookEpoch();
    // The drone's class is the level's: the reflection index misses it when its area streamed in without the object count
    // changing (slots reused), so the live class objects are scanned (a test's path only).
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const classClass = gClassClass.Get();
    ue3::Function* fn = nullptr;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n && classClass != nullptr && fn == nullptr; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.ClassOf(o) == classClass && r.IsAlive(o) && r.NameText(o) == "SFXPawn_AssaultDrone") {
            fn = r.FindFunction(reinterpret_cast<ue3::Struct const*>(o), "CanBeBioticCharged");
        }
    }
    if (fn == nullptr) {
        return false;
    }
    if (fn != gHookedDrone) {
        engine::call_function::AddAnswerHandler(fn, &OnDroneChargeable);
        gHookedDrone = fn;
        log::Info("power vfx: the drones' CanBeBioticCharged answered yes while `chargedrones` is on (test only)");
    }
    return true;
}

// The handlers on the charge's own StartPhase, once its class is in memory (game thread: at startup, then every 2 s from the tick
// and at once from the console while the feed or a freeze wants the charge; the tables have room, so a late add moves nothing).
// A level that loads the class again gets the new function its own handlers (the old entry matches nothing, or a function the
// handler's class check refuses).
void HookOverride() {
    if (!gStarted || !ue3::runtime::Up()) {
        return;
    }
    SyncHookEpoch();
    gChargeStartPhase.Reset();
    ue3::Function* const fn = gChargeStartPhase.Get();
    if (fn == nullptr || fn == gHookedOverride) {
        return;
    }
    engine::call_function::AddPostHandler(fn, &OnStartPhase);
    engine::process_event::AddPostHandler(fn, &OnStartPhaseEvent);
    gHookedOverride = fn;
    log::Info("power vfx: watching {} (the charge's own phases)", gChargeStartPhase.Path());
}

// A charge field, resolved again after a failure (the class may have been loaded since).
template <typename T>
std::optional<T> Read(ue3::FieldRef& field, ue3::Object const* object) {
    if (field.Get() == nullptr) {
        field.Reset();
    }
    return field.Read<T>(object);
}

ue3::Object* ReadObject(ue3::FieldRef& field, ue3::Object const* object) {
    auto const v = Read<ue3::Object*>(field, object);
    return v ? *v : nullptr;
}

std::optional<float> HalfHeight(ue3::Object const* pawn) {
    ue3::Object* cylinder = nullptr;
    if (auto const c = gPawnCylinder.Read<ue3::Object*>(pawn)) {
        cylinder = *c;
    }
    if (cylinder == nullptr) {
        if (auto const c = gCylinder.Read<ue3::Object*>(pawn)) {
            cylinder = *c;
        }
    }
    return cylinder != nullptr ? gCollisionHeight.Read<float>(cylinder) : std::nullopt;
}

engine::UnrealVector ToUnreal(ue3::Vector v) {
    return {static_cast<double>(v.x), static_cast<double>(v.y), static_cast<double>(v.z)};
}

// The floor under an actor centred at `centre` with half height `half`.
engine::UnrealVector Floor(engine::UnrealVector centre, float half) {
    centre.z -= static_cast<double>(half);
    return centre;
}

void Refuse(std::string why) {
    ++gRefused;
    if (why != gLastRefusal) {
        log::Info("power vfx: a Biotic Charge phase began but no dash is drawn: {}", why);
        gLastRefusal = std::move(why);
    }
}

// The pending phase, a tick later: a cast of the player's?
void Confirm(ue3::Object* pawn) {
    gPending.set = false;
    ue3::Object* const script = gPending.script.Live();
    if (script == nullptr || pawn == nullptr) {
        Refuse("the script or the player's pawn is gone");
        return;
    }
    ue3::Object* const caster = ReadObject(gCaster, script);
    if (caster != pawn) {
        Refuse(gCaster.Get() == nullptr ? "the charge script's Caster field isn't readable" : "the caster isn't the player");
        return;
    }
    float const counter = Read<float>(gCounterScale, script).value_or(5.0f);
    float const dilation = std::max(gPending.dilation, gTimeDilation.Read<float>(pawn).value_or(1.0f));
    if (counter > 1.0f && dilation < 0.5f * (1.0f + counter)) {
        Refuse(std::format("the pawn isn't charging (its time dilation {:.2f}, the charge's {:.2f}: a phase other than casting, or a "
                           "refused cast)", dilation, counter));
        return;
    }
    auto const location = player::Location(pawn);
    auto const half = HalfHeight(pawn);
    if (!location || !half) {
        Refuse("the pawn's place or height isn't readable");
        return;
    }
    gDash = {};
    gDash.active = true;
    gDash.script = ue3::Kept(script);
    gDash.caster = ue3::Kept(pawn);
    gDash.startS = gPending.atS;
    gDash.startDelay = Read<float>(gStartDelay, script).value_or(0.5f);
    gDash.teleportDelay = Read<float>(gTeleportDelay, script).value_or(0.8667f);
    gDash.impactDelay = Read<float>(gImpactDelay, script).value_or(1.1f);
    gDash.a = Floor(ToUnreal(*location), *half);
    // The caster's clock from the StartPhase (a tick ago) on: the world's time since, at the charge's dilation.
    if (auto const world = WorldSeconds(pawn); world && gPending.worldS >= 0.0) {
        gDash.lastWorldS = *world;
        gDash.clockS = std::clamp(*world - gPending.worldS, 0.0, 0.25) * static_cast<double>(dilation);
    }
    gDash.lastPawn = ToUnreal(*location);
    gDash.haveLastPawn = true;
    gDash.serial = ++gSerial;
    gFreezeNext = 0;
    ++gConfirmed;
    ue3::Object* const target = ReadObject(gCachedTarget, script);
    log::Info("power vfx: Biotic Charge {} at ({:.0f}, {:.0f}, {:.0f}) toward {} (delays {:.3f} / {:.3f}, impact {:.3f} s)", gDash.serial,
        gDash.a.x, gDash.a.y, gDash.a.z, ue3::runtime::FullName(target), gDash.startDelay, gDash.teleportDelay, gDash.impactDelay);
}

// Where the dash lands: the script's CachedTeleportLocation (the pawn's centre there) over the floor, else short of the target.
void UpdateB(ue3::Object* script, ue3::Object* pawn) {
    auto const half = HalfHeight(pawn);
    if (!half) {
        return;
    }
    if (auto const* v = gTeleportLocation.Get() != nullptr ? gTeleportLocation.In<ue3::Vector>(script) : nullptr) {
        if (v->x != 0.0f || v->y != 0.0f || v->z != 0.0f) {
            gDash.b = Floor(ToUnreal(*v), *half);
            gDash.haveB = true;
            return;
        }
    } else {
        gTeleportLocation.Reset();
    }
    ue3::Object* const target = ReadObject(gCachedTarget, script);
    auto const at = target != nullptr ? player::Location(target) : std::nullopt;
    auto const targetHalf = target != nullptr ? HalfHeight(target) : std::nullopt;
    if (!at) {
        return;
    }
    engine::UnrealVector t = ToUnreal(*at);
    double dx = t.x - gDash.a.x, dy = t.y - gDash.a.y;
    double const len = std::hypot(dx, dy);
    if (len < 1.0) {
        return;
    }
    dx /= len;
    dy /= len;
    double const back = 120.0 + 40.0;   // the script's own: the larger collision radius plus 120 units (about)
    gDash.b = {t.x - dx * back, t.y - dy * back, t.z - static_cast<double>(targetHalf.value_or(*half))};
    gDash.haveB = true;
}

bool FillBody(kit::DashEvent& e, engine::TrackingFrame const& frame) {
    if (!arm_ik::FirstPerson()) {
        return false;
    }
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    ue3::Object* const mesh = pawn != nullptr ? player::Mesh(pawn) : nullptr;
    ue3::Object const* const asset = mesh != nullptr ? player::SkeletalMesh(mesh) : nullptr;
    if (asset == nullptr) {
        return false;
    }
    if (asset != gBones.asset) {
        gBones = {};
        gBones.asset = asset;
        if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
            gBones.head = BoneNamed(*skeleton, "Head");
            gBones.ls = BoneNamed(*skeleton, "LeftShoulder");
            gBones.le = BoneNamed(*skeleton, "LeftElbow");
            gBones.lw = BoneNamed(*skeleton, "LeftWrist");
            gBones.rs = BoneNamed(*skeleton, "RightShoulder");
            gBones.re = BoneNamed(*skeleton, "RightElbow");
            gBones.rw = BoneNamed(*skeleton, "RightWrist");
            gBones.lmid = BoneNamed(*skeleton, "LeftMiddleFinger");
            gBones.lidx = BoneNamed(*skeleton, "LeftIndexFinger");
            gBones.lpink = BoneNamed(*skeleton, "LeftPinkFinger");
        }
        if (!gBones.Found() && !gToldBones) {
            gToldBones = true;
            log::Info("power vfx: the arms' bones aren't all found (Head {}, LeftShoulder {}, LeftElbow {}, LeftWrist {}, RightShoulder {}, "
                      "RightElbow {}, RightWrist {}): the dash rises from a column under the eyes", gBones.head, gBones.ls, gBones.le,
                gBones.lw, gBones.rs, gBones.re, gBones.rw);
        }
    }
    if (!gBones.Found()) {
        return false;
    }
    namespace sk = engine::skeleton;
    int const index[7] = {gBones.head, gBones.ls, gBones.le, gBones.lw, gBones.rs, gBones.re, gBones.rw};
    XrVector3f* const out[7] = {&e.head, &e.leftShoulder, &e.leftElbow, &e.leftWrist, &e.rightShoulder, &e.rightElbow, &e.rightWrist};
    for (int k = 0; k < 7; ++k) {
        auto const w = sk::BoneLocation(mesh, index[k], sk::Space::World);
        if (!w) {
            return false;
        }
        *out[k] = engine::ToTracking(frame, *w);
    }
    return true;
}

// What the charge hits (its centre): the script's CachedTarget, the test's stand-in.
std::optional<engine::UnrealVector> Target(ue3::Object*) {
    if (gDash.test) {
        return gDash.testTarget;
    }
    ue3::Object* const script = gDash.script.Live();
    ue3::Object* const target = script != nullptr ? ReadObject(gCachedTarget, script) : nullptr;
    auto const at = target != nullptr ? player::Location(target) : std::nullopt;
    return at ? std::optional<engine::UnrealVector>(ToUnreal(*at)) : std::nullopt;
}

void Send(Link const& link, kit::DashEvent const& e) {
    if (link.publish != nullptr) {
        link.publish(&e);
        ++gDash.sent;
    }
}

// The hands feel the charge (research/86 9.11): a hum building while it charges, a surge through the view's sweep, a kick at the
// teleport, a thump at the impact. Only while the dash's clock runs (a pause hums nothing); never for a held test moment.
void Buzz(Link const& link, double elapsed) {
    if (link.haptic == nullptr || gDash.holdAt >= 0.0) {
        return;
    }
    bool const moving = elapsed > gDash.lastBuzzS;
    gDash.lastBuzzS = std::max(gDash.lastBuzzS, elapsed);
    double const sweepStart = static_cast<double>(gDash.teleportDelay - kit::move::Timing{}.sweepS);
    float amplitude = 0.0f, seconds = 0.04f;
    if (!gDash.kicked && elapsed >= static_cast<double>(gDash.teleportDelay)) {
        gDash.kicked = true;
        amplitude = 1.0f, seconds = 0.07f;
    } else if (!gDash.thumped && elapsed >= static_cast<double>(gDash.impactDelay)) {
        gDash.thumped = true;
        amplitude = 1.0f, seconds = 0.14f;
    } else if (moving && elapsed < sweepStart) {
        amplitude = 0.10f + 0.25f * static_cast<float>(std::clamp(elapsed / std::max(0.01, sweepStart), 0.0, 1.0));
    } else if (moving && elapsed < static_cast<double>(gDash.teleportDelay)) {
        amplitude = 0.75f;
    }
    if (amplitude > 0.0f) {
        link.haptic(0, seconds, amplitude);
        link.haptic(1, seconds, amplitude);
    }
}

void End(Link const& link, char const* why) {
    if (!gDash.active) {
        return;
    }
    log::Info("power vfx: dash {} ended ({}, {:.2f} s, {} events sent)", gDash.serial, why, NowS() - gDash.startS, gDash.sent);
    kit::DashEvent e;
    e.serial = gDash.serial;
    e.active = 0;
    Send(link, e);
    gDash.active = false;
}

// The test's teleport: the pawn's centre put over B (B is the floor), with the game's own Actor.SetLocation.
void TeleportTest(ue3::Object* pawn) {
    auto const half = HalfHeight(pawn);
    ue3::Function* const fn = gSetLocation.Get();
    if (!half || fn == nullptr || !ue3::runtime::Up()) {
        log::Info("power vfx: test dash {}: no teleport (the pawn's height or Actor.SetLocation unreadable)", gDash.serial);
        return;
    }
    ue3::Vector const to{static_cast<float>(gDash.b.x), static_cast<float>(gDash.b.y), static_cast<float>(gDash.b.z) + *half + 2.0f};
    ue3::Params parms(ue3::runtime::Get(), fn);
    parms.Set("NewLocation", to);
    bool const called = ue3::runtime::Call(pawn, fn, parms);
    write_journal::Wrote("PowerVfx.TeleportTest", pawn, 0);
    log::Info("power vfx: test dash {}: the pawn moved to B at {:.3f} s (SetLocation called {}, returned {})", gDash.serial,
        NowS() - gDash.startS, called, parms.ReturnBool().value_or(false));
}

void LoadSettings() {
    static bool loaded = false;
    if (loaded) {
        return;
    }
    loaded = true;
    std::wstring const path = engine::SettingsFile().wstring();
    gOn = vr::settings_file::Int(L"Vfx", L"dash", 1, path.c_str()) != 0;  // on by default since 2026-12-03 (the owner; research/86 9.7)
    gBoltFeed = vr::settings_file::Int(L"Vfx", L"bolt", 1, path.c_str()) != 0;  // on by default (the owner, 2026-11-24; research/86 10.7)
    wchar_t kinds[128] = {};
    vr::settings_file::String(L"Vfx", L"boltPowers", L"throw", kinds, 128, path.c_str());
    std::string list;
    for (wchar_t const* c = kinds; *c != 0; ++c) list += *c < 128 ? static_cast<char>(*c) : ' ';
    gBoltKinds = kit::bolt::KindsFromList(list);
    std::string named;
    for (kit::bolt::Kind const k : {kit::bolt::Kind::Throw, kit::bolt::Kind::Pull, kit::bolt::Kind::Warp}) {
        if (kit::bolt::Flies(gBoltKinds, k)) named += (named.empty() ? "" : ", ") + std::string(kit::bolt::Name(k));
    }
    log::Info("power vfx: [Vfx] dash = {}, bolt = {}, boltPowers = {}", gOn ? 1 : 0, gBoltFeed ? 1 : 0, named.empty() ? "none" : named);
}

// The left hand's grip pose's axes (OpenXR's grip: +X out of the left palm, -Z along the controller toward the fingers).
XrVector3f RotateBy(XrQuaternionf q, XrVector3f v) {
    XrVector3f const u{q.x, q.y, q.z};
    auto cross = [](XrVector3f a, XrVector3f b) { return XrVector3f{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
    XrVector3f const t = cross(u, v);
    XrVector3f const t2{t.x * 2.0f, t.y * 2.0f, t.z * 2.0f};
    XrVector3f const c = cross(u, t2);
    return {v.x + q.w * t2.x + c.x, v.y + q.w * t2.y + c.y, v.z + q.w * t2.z + c.z};
}

// The drawn left hand (first person): its wrist and elbow (1), and with the finger roots the hand's own direction and palm (2).
// 0: not drawn (no first-person arms), `fingers` and `palm` untouched.
int DrawnLeftHand(engine::TrackingFrame const& frame, XrVector3f& wrist, XrVector3f& elbow, XrVector3f& fingers, XrVector3f& palm) {
    kit::DashEvent body;
    if (!FillBody(body, frame)) {
        return 0;
    }
    wrist = body.leftWrist;
    elbow = body.leftElbow;
    // The drawn hand's own direction and palm (the game's hand model sits 90 degrees off the controller's grip): from the
    // wrist to the middle finger's root, the palm's normal across the index and the pinky.
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    ue3::Object* const mesh = pawn != nullptr ? player::Mesh(pawn) : nullptr;
    if (mesh == nullptr || gBones.lmid < 0 || gBones.lidx < 0 || gBones.lpink < 0) {
        return 1;
    }
    namespace sk = engine::skeleton;
    auto const mid = sk::BoneLocation(mesh, gBones.lmid, sk::Space::World);
    auto const idx = sk::BoneLocation(mesh, gBones.lidx, sk::Space::World);
    auto const pink = sk::BoneLocation(mesh, gBones.lpink, sk::Space::World);
    if (!mid || !idx || !pink) {
        return 1;
    }
    XrVector3f const m = engine::ToTracking(frame, *mid);
    XrVector3f const i = engine::ToTracking(frame, *idx);
    XrVector3f const p = engine::ToTracking(frame, *pink);
    XrVector3f const f{m.x - wrist.x, m.y - wrist.y, m.z - wrist.z};
    XrVector3f const across{i.x - p.x, i.y - p.y, i.z - p.z};
    XrVector3f const n{f.y * across.z - f.z * across.y, f.z * across.x - f.x * across.z, f.x * across.y - f.y * across.x};
    float const fl = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
    float const nl = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (fl <= 0.02f || nl <= 1e-4f) {
        return 1;
    }
    fingers = {f.x / fl, f.y / fl, f.z / fl};
    palm = {n.x / nl, n.y / nl, n.z / nl};
    return 2;
}

// The left arm where it's drawn: the drawn arm's wrist and elbow (first person), with the drawn hand's own direction and palm
// when its finger roots are there; else the controller's grip as the wrist, the elbow 0.28 m back along it. The bones' count.
int ArmFrame(XrPosef const& grip, XrVector3f& wrist, XrVector3f& elbow, XrVector3f& fingers, XrVector3f& palm) {
    palm = RotateBy(grip.orientation, {1.0f, 0.0f, 0.0f});
    fingers = RotateBy(grip.orientation, {0.0f, 0.0f, -1.0f});
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    int const bones = frame ? DrawnLeftHand(*frame, wrist, elbow, fingers, palm) : 0;
    if (bones == 0) {
        XrVector3f const p = grip.position;
        wrist = {p.x - fingers.x * 0.05f, p.y - fingers.y * 0.05f, p.z - fingers.z * 0.05f};
        elbow = {wrist.x - fingers.x * 0.28f, wrist.y - fingers.y * 0.28f, wrist.z - fingers.z * 0.28f};
    }
    return bones;
}

// The biotic hand's event: the look from game/PowerWheel, the hand where it's drawn (the arm's bones, else the controller).
void PublishHand(Link const& link) {
    if (link.publishHand == nullptr) {
        return;
    }
    bool const fresh = NowS() - gHandInAt < 0.25;
    bool const visible = fresh && gHandIn.gripValid && (gHandIn.glow > 0.0f || gHandIn.flare > 0.0f || gHandIn.ring > 0 || gHandIn.arm > 0.0f);
    if (!visible) {
        if (gHandShown) {
            kit::HandEvent off;
            link.publishHand(&off);
            gHandShown = false;
        }
        return;
    }
    kit::HandEvent h;
    h.visible = 1;
    h.tech = gHandIn.tech ? 1 : 0;
    h.glow = gHandIn.glow;
    h.flare = gHandIn.flare;
    h.arm = std::clamp(gHandIn.arm, 0.0f, 1.0f);
    h.ring = static_cast<std::uint8_t>(std::clamp(gHandIn.ring, 0, kit::kHandRingMax));
    for (int i = 0; i < kit::kHandRingMax; ++i) {
        h.fill[i] = gHandIn.fill[i];
        h.ready[i] = gHandIn.ready[i] ? 1 : 0;
    }
    int const bones = ArmFrame(gHandIn.grip, h.wrist, h.elbow, h.fingers, h.palm);
    h.bones = static_cast<std::uint8_t>(bones);
    link.publishHand(&h);
    gHandShown = true;
}

// The melee hand's event (the right hand: ME3's fist with the weapon away): the drawn right arm's wrist and elbow, the hand's
// direction and palm from the right controller's grip (OpenXR's grip: -X out of the right palm, -Z toward the fingers).
void PublishMeleeHand(Link const& link) {
    if (link.publishHand == nullptr) {
        return;
    }
    bool const fresh = NowS() - gMeleeInAt < 0.25;
    bool const visible = fresh && gMeleeIn.gripValid && (gMeleeIn.glow > 0.0f || gMeleeIn.flare > 0.0f);
    if (!visible) {
        if (gMeleeShown) {
            kit::HandEvent off;
            off.side = 1;
            link.publishHand(&off);
            gMeleeShown = false;
        }
        return;
    }
    kit::HandEvent h;
    h.visible = 1;
    h.side = 1;
    h.look = gMeleeIn.omniBlade ? kit::HandLook::OmniBlade : kit::HandLook::Biotic;
    h.glow = gMeleeIn.glow;
    h.flare = gMeleeIn.flare;
    XrQuaternionf const q = gMeleeIn.grip.orientation;
    h.palm = RotateBy(q, {-1.0f, 0.0f, 0.0f});
    h.fingers = RotateBy(q, {0.0f, 0.0f, -1.0f});
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    kit::DashEvent body;
    if (frame && FillBody(body, *frame)) {
        h.bones = 1;
        h.wrist = body.rightWrist;
        h.elbow = body.rightElbow;
    } else {
        XrVector3f const p = gMeleeIn.grip.position;
        h.wrist = {p.x - h.fingers.x * 0.05f, p.y - h.fingers.y * 0.05f, p.z - h.fingers.z * 0.05f};
        h.elbow = {h.wrist.x - h.fingers.x * 0.28f, h.wrist.y - h.fingers.y * 0.28f, h.wrist.z - h.fingers.z * 0.28f};
    }
    link.publishHand(&h);
    gMeleeShown = true;
}

#include "game/PowerVfxBolt.inc"

}  // namespace

bool TryStartup() {
    if (gStarted) {
        return true;
    }
    LoadSettings();
    if (!ue3::runtime::Up()) {
        return false;
    }
    gStarted = true;
    HookBolts();  // the sequels' projectiles for the bolt (research/86 section 10.7), whatever the charge's state
    ue3::Function* const start = gStartPhase.Get();
    if (start == nullptr) {
        log::Info("power vfx: {} not found: no dash from the game's charge (`mevr vfx dash` still tests the host's layer)", gStartPhase.Path());
        return true;
    }
    // Registered whatever [Vfx] dash says (handlers go in before the hook; `mevr vfx feed on` turns the feed on later): it
    // returns at once while the feed is off, and the hook is only asked for while it's on. StartPhase is an event the power's
    // native code sends (ME2's script never calls it: research/86 9.10), so it comes through ProcessEvent; the script-call
    // handler stays for a script caller.
    engine::call_function::AddPostHandler(start, &OnStartPhase);
    engine::process_event::AddPostHandler(start, &OnStartPhaseEvent);
    gWatching = true;
    HookOverride();
    log::Info("power vfx: {} for the Biotic Charge ([Vfx] dash = {}; research/86 section 9.7)",
        gOn ? std::string("watching ") + gStartPhase.Path() : std::string("not watching yet"), gOn ? 1 : 0);
    return true;
}

bool WatchesGame() {
    return (gWatching && (gOn || Armed())) || (gBoltHooked && gBoltFeed);  // the bolts' spawn and hit come through script calls
}

void SetBioticHand(BioticHand const& hand) {
    gHandIn = hand;
    gHandInAt = NowS();
}

int LeftArm(XrPosef const& grip, XrVector3f& wrist, XrVector3f& elbow, XrVector3f& fingers) {
    XrVector3f palm{};
    return ArmFrame(grip, wrist, elbow, fingers, palm);
}

bool LeftPalm(XrVector3f& palm) {
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    XrVector3f wrist{}, elbow{}, fingers{};
    return frame && DrawnLeftHand(*frame, wrist, elbow, fingers, palm) == 2;
}

void SetMeleeHand(MeleeHand const& hand) {
    gMeleeIn = hand;
    gMeleeInAt = NowS();
}

void Tick(double, Link const& link) {
    PublishHand(link);
    PublishMeleeHand(link);
    TickBolts(link);
    if ((gOn || Armed() || gChargeDrones) && gWatching && NowS() > gOverrideCheckS) {
        gOverrideCheckS = NowS() + 1.0;
        HookOverride();
        if (gChargeDrones) {
            HookDroneTest();
        }
    }
    if (!gDash.active && gPending.set) {
        Confirm(player::Pawn(player::Controller()));
    }
    if (!gDash.active) {
        return;
    }
    double const now = NowS();
    if (gDash.holdAt >= 0.0 && now > gDash.holdUntilS) {
        End(link, "the held test's end");
        return;
    }
    ue3::Object* const pawn = gDash.test ? player::Pawn(player::Controller()) : gDash.caster.Live();
    if (pawn == nullptr) {
        End(link, "the caster is gone");
        return;
    }
    // The caster's clock, as the game runs the charge's timers on it: the world's time (slowed by the charge's slow motion,
    // stopped by a pause) times the caster's own CustomTimeDilation; real time where the world's time can't be read.
    if (gDash.holdAt < 0.0) {
        std::optional<double> const world = WorldSeconds(pawn);
        if (world && gDash.lastWorldS >= 0.0) {
            double const d = std::clamp(*world - gDash.lastWorldS, 0.0, 0.25);
            gDash.clockS += d * static_cast<double>(gTimeDilation.Read<float>(pawn).value_or(1.0f));
        } else if (!world) {
            gDash.clockS = now - gDash.startS;
        }
        if (world) {
            gDash.lastWorldS = *world;
        }
    }
    double const elapsed = gDash.holdAt >= 0.0 ? gDash.holdAt : gDash.clockS;
    if (gDash.holdAt < 0.0 && gFreezeNext < gFreezeAt.size() && elapsed >= gFreezeAt[gFreezeNext]) {
        // Every moment the clock has passed is taken by this one pause (a second `pause` would toggle the game back on).
        Freeze(elapsed);
        while (gFreezeNext < gFreezeAt.size() && elapsed >= gFreezeAt[gFreezeNext]) {
            ++gFreezeNext;
        }
    }
    // The kit's end (Resonance's kEnd after the teleport), and a cast the game let go of.
    double const endS = static_cast<double>(kit::EndGameSeconds({gDash.startDelay, gDash.teleportDelay, gDash.impactDelay})) + 0.05;
    if (elapsed > endS) {
        End(link, "the kit's end");
        return;
    }
    if (gDash.test && !gDash.teleported && elapsed >= static_cast<double>(gDash.teleportDelay) && gDash.teleport) {
        // As the game's charge does at its TeleportDelay: the pawn moved to where the dash lands.
        gDash.teleported = true;
        TeleportTest(pawn);
    }
    if (!gDash.test) {
        ue3::Object* const script = gDash.script.Live();
        if (script == nullptr) {
            End(link, "the charge script is gone");
            return;
        }
        UpdateB(script, pawn);
        // The teleport: the pawn's jump, against the game's TeleportDelay on our clock.
        if (auto const place = player::Location(pawn)) {
            engine::UnrealVector const p = ToUnreal(*place);
            if (gDash.haveLastPawn && !gDash.jumpLogged && std::hypot(p.x - gDash.lastPawn.x, p.y - gDash.lastPawn.y) > 100.0) {
                gDash.jumpLogged = true;
                log::Info("power vfx: dash {}: the pawn moved {:.1f} m at {:.3f} s (TeleportDelay {:.3f}: the kit's clock is {:+.0f} ms off)",
                    gDash.serial, std::hypot(p.x - gDash.lastPawn.x, p.y - gDash.lastPawn.y) / 100.0, elapsed, gDash.teleportDelay,
                    (elapsed - static_cast<double>(gDash.teleportDelay)) * 1000.0);
            }
            gDash.lastPawn = p;
            gDash.haveLastPawn = true;
        }
    }
    if (!gDash.haveB || (!gDash.test && !gOn)) {
        return;   // (watched for `freeze` with the feed off: the game's own effect alone)
    }
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    if (!frame) {
        return;
    }
    kit::DashEvent e;
    e.serial = gDash.serial;
    e.active = 1;
    e.gameSeconds = static_cast<float>(elapsed);
    // Paused (the clock didn't move since the last event): the host holds the moment instead of running it on.
    e.running = gDash.holdAt >= 0.0 || elapsed <= gDash.lastSentS ? 0 : 1;   // (a held test moment never runs on either)
    gDash.lastSentS = std::max(gDash.lastSentS, elapsed);
    e.startDelay = gDash.startDelay;
    e.teleportDelay = gDash.teleportDelay;
    e.impactDelay = gDash.impactDelay;
    if (std::optional<engine::UnrealVector> const target = Target(pawn)) {
        e.target = engine::ToTracking(*frame, *target);
        e.haveTarget = 1;
    }
    e.a = engine::ToTracking(*frame, gDash.a);
    e.b = engine::ToTracking(*frame, gDash.b);
    // The view's sweep to where the pawn lands (research/86 9.11), in world units: none for a test that doesn't move the pawn.
    if (!gDash.test || (gDash.teleport && gDash.holdAt < 0.0)) {
        e.worldMove = {static_cast<float>(gDash.b.x - gDash.a.x), static_cast<float>(gDash.b.y - gDash.a.y),
                       static_cast<float>(gDash.b.z - gDash.a.z)};
    }
    e.bodyValid = FillBody(e, *frame) ? 1 : 0;
    Send(link, e);
    Buzz(link, elapsed);
}

void LogStats() {
    static std::uint64_t loggedCasts = 0, loggedProjectiles = 0, loggedExplodes = 0;
    if (gBoltCasts > 0 && (gBoltCasts != loggedCasts || gBoltProjectiles != loggedProjectiles || gBoltExplodes != loggedExplodes)) {
        loggedCasts = gBoltCasts, loggedProjectiles = gBoltProjectiles, loggedExplodes = gBoltExplodes;  // only when something changed
        log::Info("power vfx: bolts: {} casts noted ({} of no bolt kind, {} of a kind boltPowers leaves out), {} bolts, {} rode the "
                  "game's projectile ({} spawns seen, {} far from the player, {} moved to the palm, {} went off); feed {}; last: {}",
            gBoltCasts, gBoltNoKind, gBoltUnlisted, gBoltStarted, gBoltProjectiles, gBoltSpawns, gBoltSpawnsFar, gBoltMoved, gBoltExplodes,
            gBoltFeed ? "on" : "off", gLastBolt);
    }
    if (gCasts == 0 && !gDash.active) {
        return;
    }
    log::Info("power vfx: {} charge phases seen, {} dashes, {} refused{}", gCasts, gConfirmed, gRefused,
        gDash.active ? std::format(", dash {} running ({} events sent)", gDash.serial, gDash.sent) : std::string());
}

void NoteBoltCast(BoltCast const& cast) {
    LoadSettings();
    ++gBoltCasts;
    kit::bolt::Kind kind = kit::bolt::Kind::Throw;
    float hold = 0.0f;
    if (cast.power == nullptr || !kit::bolt::KindOfPower(cast.power, &kind, &hold)) {
        ++gBoltNoKind;
        return;
    }
    if (!kit::bolt::Flies(gBoltKinds, kind)) {
        ++gBoltUnlisted;  // a bolt kind [Vfx] boltPowers leaves out (the throw kind only by default)
        return;
    }
    if (!gBoltFeed) {
        return;
    }
    BoltRun& run = *NewBoltRun();
    run.kind = kind;
    run.holdS = hold;
    run.power = cast.power;
    run.spawnSeq = gBoltSpawnedSeq;
    if (cast.target != nullptr) {
        run.target = ue3::Kept(cast.target);
    }
    run.at = {cast.at[0], cast.at[1], cast.at[2]};
    run.from = {cast.from[0], cast.from[1], cast.from[2]};
    run.curved = cast.curved;
    run.bend = {cast.bend[0], cast.bend[1], cast.bend[2]};
    run.lastWorldS = WorldSeconds(player::Pawn(player::Controller())).value_or(-1.0);
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    // The sequels fly a projectile of their own (research/86 section 10.2): ours charges in the palm until it is seen, then rides it.
#if defined(MEVR_GAME_LE3)
    run.waitProjectileS = 0.9f;
    run.speedMS = 30.0f;   // ME3's power projectiles (research/86 section 4)
#else
    run.waitProjectileS = 1.0f;
    run.speedMS = 25.0f;   // [verify]
#endif
    run.releaseS = 0.05f;
#else
    // ME1 flies nothing (section 10.2): ours leaves the palm almost at once and arrives as the game releases the power.
    float const release = cast.releaseS > 0.0 ? static_cast<float>(cast.releaseS) : 0.55f;
    run.releaseS = std::clamp(release * 0.25f, 0.08f, 0.15f);
    run.impactS = std::max(release, run.releaseS + 0.1f);
#endif
    gLastBolt = std::format("{} {} ({}) at {}{}", run.serial, run.power, kit::bolt::Name(kind),
        cast.target != nullptr ? ClassNameOf(cast.target) : std::string("a place"), run.curved ? ", round cover" : "");
    log::Info("power vfx: bolt {}: release {:.2f} s, {}", gLastBolt, run.releaseS,
        run.impactS > 0.0f ? std::format("the hit at {:.2f} s (the game's release)", run.impactS)
                           : std::format("riding the game's projectile once seen (else alone at {:.0f} m/s after {:.1f} s)", run.speedMS,
                                 run.waitProjectileS));
}

void NoteBoltRelease() {
    BoltRun* last = nullptr;
    for (BoltRun& run : gBoltRuns) {
        if (run.active && !run.test && (last == nullptr || run.serial > last->serial)) {
            last = &run;
        }
    }
    if (last == nullptr || last->impactS < 0.0f) {
        return;
    }
    float const now = static_cast<float>(last->clockS);
    float const was = last->impactS;
    last->impactS = std::max(now, last->releaseS + 0.05f);
    log::Info("power vfx: bolt {} ({}): the game released the power at {:.2f} s (expected {:.2f}): the bolt arrives now", last->serial,
        last->power, now, was);
}

std::uint64_t PlayerProjectileSpawns() {
    return gPlayerSpawns;
}

bool BoltFeedOn() {
    LoadSettings();
    return gBoltFeed;
}

std::string StatusJson() {
    std::string at;
    for (double const s : gFreezeAt) {
        at += std::format("{}{:.3f}", at.empty() ? "" : ", ", s);
    }
    std::string runs;
    for (BoltRun const& run : gBoltRuns) {
        if (!run.active) continue;
        runs += std::format("{}{{\"serial\": {}, \"power\": \"{}\", \"kind\": \"{}\", \"clock\": {:.3f}, \"release\": {:.3f}, \"impact\": {:.3f}, "
                            "\"projectile\": {}, \"sent\": {}, \"test\": {}}}",
            runs.empty() ? "" : ", ", run.serial, run.power, kit::bolt::Name(run.kind), run.clockS, run.releaseS, run.impactS,
            run.projectileSeen ? (run.projectileGone ? "\"gone\"" : "\"seen\"") : "null", run.sent, run.test ? "true" : "false");
    }
    std::string const bolt = std::format("{{\"feed\": {}, \"casts\": {}, \"noKind\": {}, \"started\": {}, \"projectiles\": {}, \"runs\": [{}], "
                                         "\"last\": \"{}\"}}",
        gBoltFeed ? "true" : "false", gBoltCasts, gBoltNoKind, gBoltStarted, gBoltProjectiles, runs, gLastBolt);
    return std::format("{{\"on\": {}, \"watching\": {}, \"phases\": {}, \"dashes\": {}, \"refused\": {}, \"active\": {}, \"serial\": {}, "
                       "\"test\": {}, \"sent\": {}, \"freezeAt\": [{}], \"freezes\": {}, \"lastFreeze\": {{\"serial\": {}, \"at\": {:.3f}}}, "
                       "\"bolt\": {}}}",
        gOn ? "true" : "false", gWatching ? "true" : "false", gCasts, gConfirmed, gRefused, gDash.active ? "true" : "false",
        gDash.serial, gDash.test ? "true" : "false", gDash.sent, at, gFreezes, gLastFreezeSerial, gLastFreezeS, bolt);
}

std::string Command(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    if (verb == "dash") {
        double metres = 8.0;
        words >> metres;
        if (!(metres > 0.5 && metres < 60.0)) {
            metres = 8.0;
        }
        std::string at;
        double holdAt = -1.0, holdS = 6.0;
        bool stay = false;
        while (words >> at) {
            if (at == "at") {
                words >> holdAt;
                words >> holdS;
                holdS = holdS > 0.5 && holdS < 60.0 ? holdS : 6.0;
            } else if (at == "stay") {
                stay = true;
            }
        }
        ue3::Object* const pawn = player::Pawn(player::Controller());
        auto const location = pawn != nullptr ? player::Location(pawn) : std::nullopt;
        auto const rotation = pawn != nullptr ? player::Rotation(pawn) : std::nullopt;
        auto const half = pawn != nullptr ? HalfHeight(pawn) : std::nullopt;
        if (!location || !rotation || !half) {
            return "power vfx: no player pawn to dash from";
        }
        double const yaw = static_cast<double>(rotation->yaw) * 3.14159265358979 / 32768.0;
        gDash = {};
        gDash.active = true;
        gDash.test = true;
        gDash.startS = NowS();
        gDash.a = Floor(ToUnreal(*location), *half);
        gDash.b = {gDash.a.x + std::cos(yaw) * metres * 100.0, gDash.a.y + std::sin(yaw) * metres * 100.0, gDash.a.z};
        gDash.haveB = true;
        // The game's own rule for when the hit lands (ImpactDelay from 1.1 to 1.8 s over 40 m), and a target 1.6 m past B.
        gDash.impactDelay = static_cast<float>(1.1 + 0.7 * std::clamp(metres / 40.0, 0.0, 1.0));
        gDash.testTarget = {gDash.b.x + std::cos(yaw) * 160.0, gDash.b.y + std::sin(yaw) * 160.0, gDash.b.z + 100.0};
        gDash.serial = ++gSerial;
        gFreezeNext = 0;
        gDash.lastWorldS = WorldSeconds(pawn).value_or(-1.0);
        if (holdAt >= 0.0) {
            gDash.holdAt = holdAt;
            gDash.holdUntilS = gDash.startS + holdS;
        }
        // A held moment never moves the pawn (its frames are a still); a running test moves it at TeleportDelay unless `stay`.
        gDash.teleport = !stay && holdAt < 0.0;
        log::Info("power vfx: test dash {} of {:.1f} m from ({:.0f}, {:.0f}, {:.0f}) (no game power: the host's layer alone){}", gDash.serial,
            metres, gDash.a.x, gDash.a.y, gDash.a.z, holdAt >= 0.0 ? std::format(", held at {:.2f} s for {:.1f} s", holdAt, holdS) : "");
        return std::format("power vfx: test dash {} of {:.1f} m straight ahead{}", gDash.serial, metres,
            holdAt >= 0.0 ? std::format(", held at {:.2f} s", holdAt) : "");
    }
    if (verb == "givecharge") {
        // Test only: ME2's Biotic Charge for this save's Shepard (no Vanguard career here), through the game's own AddPower.
        ue3::Object* const pawn = player::BioPawn(player::Controller());
        ue3::Object* const manager = pawn != nullptr ? gPowerManager.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
        if (gChargePower.Get() == nullptr) {
            gChargePower.Reset();
        }
        ue3::Class* cls = gChargePower.Get();
        // The game's own seek-free loader, as SFXPowerManager.AddPowerByClassName and SFXPawn_Player.PostBeginPlay call it.
        auto const seekFree = [](char const* object) -> ue3::Object* {
            if (gLoadSeekFree.Get() == nullptr || gClassClass.Get() == nullptr || ue3::runtime::GameEngine() == nullptr) {
                return nullptr;
            }
            ue3::Params load(ue3::runtime::Get(), gLoadSeekFree.Get());
            ue3::memory::OwnedString const name(ue3::memory::Widen(object));
            load.Set("ObjectName", name.Get());
            load.Set("ObjectClass", reinterpret_cast<ue3::Object*>(gClassClass.Get()));
            ue3::runtime::Call(ue3::runtime::GameEngine(), gLoadSeekFree.Get(), load);
            ue3::Object* const got = load.Return<ue3::Object*>().value_or(nullptr);
            log::Info("power vfx: SFXEngine.LoadSeekFreeObject({}): {}", object, ue3::runtime::FullName(got));
            return got;
        };
        if (cls == nullptr) {
            cls = reinterpret_cast<ue3::Class*>(seekFree("SFXGameContent_Powers.SFXPower_BioticCharge"));
        }
        if (cls == nullptr && seekFree("SFXGamePawns.SFXCharacterClass_Vanguard") != nullptr) {
            // The Vanguard's class by BIOEngine.ini's [SFXGame.SFXEngine] DynamicLoadMapping: its package, SFXCharacterClass_Vanguard,
            // holds the Charge (the class's MappedPowers). Nothing holds a seek-free object, so the next collection frees it: the
            // power class is taken now (the power holds it after AddPower).
            gChargePower.Reset();
            cls = gChargePower.Get();
            ue3::Reflection& r = ue3::runtime::Get();
            ue3::Class* const classClass = gClassClass.Get();
            ue3::Class* const powerBase = r.FindClass("SFXGame.SFXPower");
            std::string powers;
            ue3::Class* named = nullptr;
            for (std::int32_t i = 0, n = r.ObjectCount(); i < n && classClass != nullptr && powerBase != nullptr; ++i) {
                ue3::Object* const o = r.ObjectAt(i);
                if (o == nullptr || !r.IsAlive(o) || r.ClassOf(o) != classClass) {
                    continue;
                }
                auto* const c = reinterpret_cast<ue3::Class*>(o);
                if (!r.IsChildOf(reinterpret_cast<ue3::Struct const*>(c), reinterpret_cast<ue3::Struct const*>(powerBase))) {
                    continue;
                }
                std::string const name = r.FullName(o);
                if (r.NameText(o) == "SFXPower_BioticCharge") {
                    named = c;   // the base power (its ranks' evolutions are _Radius, Area Charge, and _Slam, Heavy Charge)
                }
                if (name.find("Vanguard") != std::string::npos || name.find("Charge") != std::string::npos ||
                    name.find("Shockwave") != std::string::npos || name.find("Pull") != std::string::npos) {
                    powers += (powers.empty() ? "" : ", ") + name;
                }
            }
            log::Info("power vfx: with the Vanguard's package loaded, its powers' classes: {}", powers.empty() ? "none" : powers);
            if (cls == nullptr) {
                cls = named;
            }
        }
        if (cls == nullptr && gDynamicLoad.Get() != nullptr && gClassClass.Get() != nullptr && ue3::runtime::GameEngine() != nullptr) {
            // The class ships in the Vanguard's own package (SFXCharacterClass_Vanguard.pcc), which a Soldier's career never loads.
            ue3::Params load(ue3::runtime::Get(), gDynamicLoad.Get());
            ue3::memory::OwnedString const name(ue3::memory::Widen("SFXCharacterClass_Vanguard.SFXGameContent_Powers.SFXPower_BioticCharge"));
            load.Set("ObjectName", name.Get());
            load.Set("ObjectClass", reinterpret_cast<ue3::Object*>(gClassClass.Get()));
            load.SetBool("MayFail", true);
            ue3::runtime::Call(ue3::runtime::GameEngine(), gDynamicLoad.Get(), load);
            cls = reinterpret_cast<ue3::Class*>(load.Return<ue3::Object*>().value_or(nullptr));
            log::Info("power vfx: DynamicLoadObject of the Charge's class from the Vanguard's package: {}",
                ue3::runtime::FullName(reinterpret_cast<ue3::Object*>(cls)));
        }
        if (cls == nullptr) {
            // A seek-free package's forced exports are their own top-level packages once it's loaded
            // (SFXGameContent_Powers.SFXPower_BioticCharge, not inside SFXCharacterClass_Vanguard): looked for again.
            gChargePower.Reset();
            cls = gChargePower.Get();
            log::Info("power vfx: the Charge's class after the loads: {}", ue3::runtime::FullName(reinterpret_cast<ue3::Object*>(cls)));
        }
        ue3::Function* const fn = gAddPower.Get();
        if (manager == nullptr || cls == nullptr || fn == nullptr) {
            return std::format("power vfx: can't give the Charge (power manager {}, class {}, AddPower {})", manager != nullptr,
                cls != nullptr, fn != nullptr);
        }
        ue3::Params parms(ue3::runtime::Get(), fn);
        parms.Set("PowerClass", reinterpret_cast<ue3::Object*>(cls));
        bool const called = ue3::runtime::Call(manager, fn, parms);
        ue3::Object* const power = parms.Return<ue3::Object*>().value_or(nullptr);
        if (power != nullptr) {
            if (float* const rank = gPowerRank.In<float>(power)) {
                *rank = 1.0f;
                write_journal::Wrote("PowerVfx.GiveChargeRank", rank, sizeof(float));
            }
        }
        log::Info("power vfx: the Biotic Charge given for a test (AddPower called {}, the power {})", called, ue3::runtime::FullName(power));
        return std::format("power vfx: AddPower called {}: {}", called, power != nullptr ? ue3::runtime::FullName(power)
                                                                                       : std::string("no new power (already had it?)"));
    }
    if (verb == "feed") {
        std::string state;
        words >> state;
        if (state == "on" || state == "off") {
            gOn = state == "on";
            if (!gOn) {
                gPending.set = false;
            } else if (gWatching) {
                HookOverride();
            }
        }
        return std::format("power vfx: the game's charge {} ({})", gOn ? "feeds the host's dash" : "isn't fed (the game's own effects only)",
            gWatching ? "the StartPhase handler is in" : "no StartPhase handler: the function wasn't found");
    }
    if (verb == "bolt") {
        std::string what;
        words >> what;
        if (what == "feed") {
            std::string value;
            words >> value;
            LoadSettings();
            gBoltFeed = value != "off";
            return std::format("power vfx: the bolt feed {} (casts of Throw, Pull, Warp, Lift, Lash, Flare and Singularity)",
                gBoltFeed ? "on" : "off");
        }
        kit::bolt::Kind kind = kit::bolt::Kind::Throw;
        float hold = 0.0f;
        if (!kit::bolt::KindOfPower(what, &kind, &hold)) {
            return "power vfx: mevr vfx bolt <throw|pull|warp> [metres] [at <seconds> [holdS]] | feed on|off";
        }
        double metres = 8.0;
        std::string word;
        double holdAt = -1.0, holdS = 6.0;
        while (words >> word) {
            if (word == "at") {
                words >> holdAt;
                words >> holdS;
                holdS = holdS > 0.5 && holdS < 60.0 ? holdS : 6.0;
            } else {
                double const m = std::atof(word.c_str());
                metres = m > 0.5 && m < 60.0 ? m : metres;
            }
        }
        std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
        ue3::Object* const pawn = player::Pawn(player::Controller());
        if (!frame || pawn == nullptr) {
            return "power vfx: no view or player pawn to cast a bolt from";
        }
        // From the left palm (the replayed or tracked hand; else 0.45 m ahead, 0.20 m left, 0.15 m down of the eyes) to a point
        // `metres` ahead along the view's flat facing, 0.45 m under the eyes.
        XrPosef const head = frame->head;
        XrVector3f const fwd = RotateBy(head.orientation, {0.0f, 0.0f, -1.0f});
        float const flat = std::sqrt(fwd.x * fwd.x + fwd.z * fwd.z);
        XrVector3f const ahead = flat > 1e-3f ? XrVector3f{fwd.x / flat, 0.0f, fwd.z / flat} : XrVector3f{0.0f, 0.0f, -1.0f};
        XrVector3f const right{-ahead.z, 0.0f, ahead.x};
        XrVector3f const from{head.position.x + ahead.x * 0.45f - right.x * 0.20f, head.position.y - 0.15f,
                              head.position.z + ahead.z * 0.45f - right.z * 0.20f};
        XrVector3f const to{head.position.x + ahead.x * static_cast<float>(metres), head.position.y - 0.45f,
                            head.position.z + ahead.z * static_cast<float>(metres)};
        LoadSettings();
        BoltRun& run = *NewBoltRun();
        run.test = true;
        run.kind = kind;
        run.holdS = hold;
        run.power = std::string("test ") + kit::bolt::Name(kind);
        run.from = engine::ToWorld(*frame, from);
        run.at = engine::ToWorld(*frame, to);
        run.lastWorldS = WorldSeconds(pawn).value_or(-1.0);
        run.releaseS = 0.30f;
        run.speedMS = 40.0f;
        if (holdAt >= 0.0) {
            run.holdAt = holdAt;
            run.holdUntilS = NowS() + holdS;
        }
        run.spawnSeq = gBoltSpawnedSeq;
        gLastBolt = std::format("{} {} (a test, {:.1f} m)", run.serial, run.power, metres);
        return std::format("power vfx: bolt {} ({}) from the palm to {:.1f} m ahead{}{}", run.serial, kit::bolt::Name(kind), metres,
            holdAt >= 0.0 ? std::format(", held at {:.2f} s for {:.0f} s", holdAt, holdS) : std::string(),
            gBoltFeed ? "" : " (the feed of real casts is off: `mevr vfx bolt feed on`)");
    }
    if (verb == "freeze") {
        std::vector<double> at;
        std::string word;
        while (words >> word) {
            if (word == "off") {
                at.clear();
                break;
            }
            double s = -1.0;
            std::istringstream(word) >> s;
            if (s >= 0.0 && s < 10.0) {
                at.push_back(s);
            }
        }
        std::sort(at.begin(), at.end());
        gFreezeAt = std::move(at);
        gFreezeNext = gFreezeAt.size();   // from the next dash on
        if (gWatching) {
            HookOverride();
        }
        log::Info("power vfx: freeze {}", Armed() ? std::format("at {} moments of every dash", gFreezeAt.size()) : std::string("off"));
        return "power vfx: " + StatusJson();
    }
    if (verb == "chargedrones") {
        std::string state;
        words >> state;
        gChargeDrones = state == "on";
        bool const hooked = !gChargeDrones || HookDroneTest();   // else from the tick, once a drone's class is loaded
        log::Info("power vfx: drones {} (test only)", gChargeDrones ? "can be charged" : "refuse the charge, as the game has them");
        return std::format("power vfx: drones {}{}", gChargeDrones ? "can be charged (test only)" : "refuse the charge (the game's own answer)",
            hooked ? "" : " once SFXPawn_AssaultDrone's class is loaded (a drone spawned)");
    }
    if (verb == "off") {
        gDash.startS = -1e9;  // the next tick ends it
        return "power vfx: the running dash ends";
    }
    return "power vfx: " + StatusJson() +
           "\nmevr vfx dash [metres] [at <seconds> [holdS]] [stay] | bolt <throw|pull|warp> [metres] [at <s> [holdS]] | bolt feed on|off | "
           "feed on|off | freeze <s> ... | freeze off | givecharge | "
           "chargedrones on|off | off | status";
}

void Shutdown(Link const& link) {
    End(link, "shutdown");
    for (BoltRun& run : gBoltRuns) {
        EndBolt(link, run, "shutdown");
    }
    gHookEpoch = 0;
    gHookedOverride = nullptr;
    gHookedDrone = nullptr;
}

} // namespace mevr::game::power_vfx
