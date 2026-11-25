// SPDX-License-Identifier: MIT
// ME3 only (the class exists there alone): ME1 and ME2 compile nothing of it, and nothing of theirs calls it.
#include "game/MountedGun.hpp"

#if defined(MEVR_GAME_LE3)

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/Comfort.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/GunSeat.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/HeadTracking.hpp"
#include "game/Player.hpp"
#include "game/ViewAnchor.hpp"
#include "core/vr/SettingsFile.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <format>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::mounted_gun {
namespace {

namespace gs = vr::gun_seat;

constexpr ULONGLONG kAimFreshMs = 500;  // an aim older than this aims nothing (the mod stopped ticking)

// Our reflection layer (ue3/, research/34); every row is in engine/ReflectCheck (LE3 CheckLe3MountedGun). The class exists only
// on ME3: elsewhere the lookups fail once and the module stands down.
ue3::ClassRef gMountedGun{"SFXGame.SFXVehicle_MountedGun", ue3::kEveryGame};
ue3::FieldRef gDriver{"Engine.Vehicle", "Driver", ue3::kEveryGame};
ue3::FieldRef gAllowedToLeave{"SFXGame.SFXVehicle_MountedGun", "bAllowedToLeave", ue3::kEveryGame};
ue3::FieldRef gForceTightAim{"SFXGame.SFXVehicle_MountedGun", "bForceTightAim", ue3::kEveryGame};
ue3::FieldRef gGunControl{"SFXGame.SFXVehicle_MountedGun", "oSkelControlGun", ue3::kEveryGame};
ue3::FieldRef gShieldControl{"SFXGame.SFXVehicle_MountedGun", "oSkelControlShield", ue3::kEveryGame};
ue3::FieldRef gLookAtTarget{"Engine.SkelControlLookAt", "TargetLocation", ue3::kEveryGame};
ue3::FieldRef gBase{"Engine.Actor", "Base", ue3::kEveryGame};
ue3::FieldRef gHidden{"Engine.Actor", "bHidden", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gStreamingLevels{"Engine.WorldInfo", "StreamingLevels", ue3::kEveryGame};
ue3::FieldRef gLevelPackage{"Engine.LevelStreaming", "PackageName", ue3::kEveryGame};
ue3::FieldRef gLevelLoaded{"Engine.LevelStreaming", "LoadedLevel", ue3::kEveryGame};
ue3::FieldRef gLevelShouldLoad{"Engine.LevelStreaming", "bShouldBeLoaded", ue3::kEveryGame};
ue3::FieldRef gLevelShouldShow{"Engine.LevelStreaming", "bShouldBeVisible", ue3::kEveryGame};
ue3::FieldRef gLevelVisible{"Engine.LevelStreaming", "bIsVisible", ue3::kEveryGame};
ue3::FieldRef gFire{"Engine.Controller", "bFire", ue3::kEveryGame};
ue3::FunctionRef gGunTick{"SFXGame.SFXVehicle_MountedGun.Tick", ue3::kEveryGame};
ue3::FunctionRef gUsed{"SFXGame.SFXVehicle_MountedGun.Used", ue3::kEveryGame};
ue3::FunctionRef gTryToDrive{"SFXGame.SFXVehicle_MountedGun.TryToDrive", ue3::kEveryGame};
ue3::FunctionRef gDriverLeave{"SFXGame.SFXVehicle_MountedGun.DriverLeave", ue3::kEveryGame};
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};
ue3::FunctionRef gTrace{"Engine.Actor.Trace", ue3::kEveryGame};

struct Settings {
    bool handAim = false;      // [MountedGun] handAim: the prototype (research/90 question 1, not chosen yet)
    bool vignette = false;     // [MountedGun] vignette: the comfort vignette for a moving base (question 3)
    float aimRangeM = 200.0f;  // [MountedGun] aimRangeM: the aim ray's trace
    float moveSpeed = 150.0f;  // [MountedGun] moveSpeed / turnRate: the vignette's thresholds (the Mako's)
    float turnRate = 20.0f;
};
Settings gSettings;
std::optional<bool> gHandOverride;      // `mevr mountgun hand on|off` (this session)
std::optional<bool> gVignetteOverride;  // `mevr mountgun vignette on|off`
ULONGLONG gSettingsMs = 0;
std::string gSettingsText;

// A console test aim (`mevr mountgun aim <yaw> <pitch>`): the gun's facing turned by these, from the camera, as if the hand
// pointed there; the fake headset has no tracked controller.
struct TestAim {
    bool on = false;
    double yawDeg = 0.0;
    double pitchDeg = 0.0;
};
TestAim gTestAim;
ULONGLONG gFireUntil = 0;  // `mevr mountgun fire <s>`: Controller.bFire held until then
bool gFireHeld = false;

// The seat this tick.
bool gSeated = false;
ue3::Kept gGun;
std::string gGunName;
bool gMovingBase = false;
std::string gBaseName;
gs::Aimer gAimer = gs::Aimer::NotSeated;
gs::Aimer gLoggedAimer = gs::Aimer::NotSeated;
bool gAimerLogged = false;

struct Aim {
    bool valid = false;
    ULONGLONG atMs = 0;
    engine::UnrealVector origin;
    engine::UnrealVector direction;
    engine::UnrealVector target;
    bool hit = false;
    std::string what;
    bool trackValid = false;
    XrVector3f trackOrigin{};
    XrVector3f trackDirection{};
    bool test = false;
};
Aim gAim;

vr::comfort::VehicleMotion gMotion;
Motion gMotionNow;
vr::comfort::VehicleMotionResult gMotionResult;
bool gHavePrevious = false;
gs::Vec gPrevious;

bool gHandlerInstalled = false;
bool gLoggedNoTick = false;

// Since the heartbeat.
struct Counts {
    unsigned seatedTicks = 0;
    unsigned aims = 0;
    unsigned hits = 0;
    unsigned shots = 0;
    unsigned gunWrites = 0;
    unsigned movingTicks = 0;
    unsigned turningTicks = 0;
} gCounts;
unsigned long long gShotsTotal = 0;
unsigned long long gSeatsTotal = 0;

engine::UnrealVector ToUnreal(ue3::Vector const& v) {
    return {v.x, v.y, v.z};
}
gs::Vec ToVec(engine::UnrealVector const& v) {
    return {v.x, v.y, v.z};
}
engine::UnrealVector Along(engine::UnrealVector const& from, engine::UnrealVector const& direction, double units) {
    return {from.x + direction.x * units, from.y + direction.y * units, from.z + direction.z * units};
}

void RefreshSettings() {
    ULONGLONG const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 1000) {
        return;
    }
    gSettingsMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    Settings s;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "handAim")) s.handAim = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "vignette")) s.vignette = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "aimRangeM")) s.aimRangeM = static_cast<float>(std::clamp(*v, 10.0, 1000.0));
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "moveSpeed")) s.moveSpeed = static_cast<float>(std::clamp(*v, 10.0, 5000.0));
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "turnRate")) s.turnRate = static_cast<float>(std::clamp(*v, 1.0, 720.0));
    if (gHandOverride) s.handAim = *gHandOverride;
    if (gVignetteOverride) s.vignette = *gVignetteOverride;
    std::string const text = std::format("handAim {} (the right controller aims a mounted gun: a prototype, off by default), vignette {} "
                                         "(a moving gun's comfort vignette), aimRangeM {:.0f}, moveSpeed {:.0f}, turnRate {:.0f}",
        s.handAim ? 1 : 0, s.vignette ? 1 : 0, s.aimRangeM, s.moveSpeed, s.turnRate);
    if (text != gSettingsText) {
        gSettingsText = text;
        log::Info("mounted gun: [MountedGun] {}", text);
    }
    gSettings = s;
}

bool IsGun(ue3::Object* object) {
    return object != nullptr && ue3::runtime::IsAlive(object) && ue3::IsA(object, gMountedGun);
}

// Every live mounted gun placed in a level (not the class defaults nor a prefab's archetype, BioSeq_GthN7a.TurretCameraPossession),
// in the object table's order: `mevr mountgun list`'s numbers.
std::vector<ue3::Object*> Guns() {
    std::vector<ue3::Object*> out;
    ue3::Class* const cls = gMountedGun.Get();
    if (cls == nullptr) {
        return out;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.IsAlive(o) && r.IsA(o, cls) && r.FullName(o).find(".TheWorld.") != std::string::npos) {
            out.push_back(o);
        }
    }
    return out;
}

void LogAimer(gs::Aimer aimer) {
    gAimer = aimer;
    if (gAimerLogged && aimer == gLoggedAimer) {
        return;
    }
    gAimerLogged = true;
    gLoggedAimer = aimer;
    log::Info("mounted gun: {}", gs::Describe(aimer));
}

// Actor.Trace on the gun (which it ignores), with actors; a hit on the driver (Shepard, standing at the gun) is passed through
// once. The hit point, else the ray's end.
void TraceAim(ue3::Object* gun, ue3::Object* driver, Aim& aim, double rangeUnits) {
    aim.target = Along(aim.origin, aim.direction, rangeUnits);
    aim.hit = false;
    aim.what.clear();
    ue3::Function* const trace = gTrace.Get();
    if (trace == nullptr) {
        return;
    }
    engine::UnrealVector start = aim.origin;
    for (int pass = 0; pass < 2; ++pass) {
        ue3::Params parms(ue3::runtime::Get(), trace);
        parms.Set("TraceEnd", ue3::Vector{static_cast<float>(aim.target.x), static_cast<float>(aim.target.y), static_cast<float>(aim.target.z)});
        parms.Set("TraceStart", ue3::Vector{static_cast<float>(start.x), static_cast<float>(start.y), static_cast<float>(start.z)});
        parms.SetBool("bTraceActors", true);
        ue3::runtime::Call(gun, trace, parms);
        ue3::Object* const actor = parms.Return<ue3::Object*>().value_or(nullptr);
        if (actor == nullptr) {
            return;
        }
        ue3::Vector const at = parms.Get<ue3::Vector>("HitLocation").value_or(ue3::Vector{});
        if (actor == driver && pass == 0) {
            start = Along(ToUnreal(at), aim.direction, 5.0);
            continue;
        }
        aim.target = ToUnreal(at);
        aim.hit = true;
        aim.what = ue3::runtime::FullName(actor);
        ++gCounts.hits;
        return;
    }
}

// The gun's own Tick (script: the look-at target from the camera and Controller.Rotation, then the fire): afterwards, while the
// hand aims, both look-at controls take the hand's aim point instead, so the model points where the shots go.
void OnGunTick(ue3::Object* context, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    if (!gSeated || gAimer != gs::Aimer::Hand || !gAim.valid || GetTickCount64() - gAim.atMs > kAimFreshMs) {
        return;
    }
    if (context == nullptr || context != gGun.Live()) {
        return;  // another gun (an AI's) or a gun freed since
    }
    ue3::Vector const target{static_cast<float>(gAim.target.x), static_cast<float>(gAim.target.y), static_cast<float>(gAim.target.z)};
    for (ue3::FieldRef* field : {&gGunControl, &gShieldControl}) {
        ue3::Object* const control = field->Read<ue3::Object*>(context).value_or(nullptr);
        if (control == nullptr || !ue3::runtime::IsAlive(control)) {
            continue;
        }
        if (ue3::Vector* const at = gLookAtTarget.In<ue3::Vector>(control)) {
            *at = target;
            write_journal::Wrote("MountedGun.lookAtTarget", at);
            ++gCounts.gunWrites;
        }
    }
}

// The aim ray of this tick: the right controller's (or the console's test aim from the camera), in the world and in tracking
// space; false when there is none.
bool BuildAim(ue3::Object* controller, ue3::Object* gun, Aim& aim, std::optional<engine::TrackingFrame> const& frame) {
    aim = Aim{};
    if (gTestAim.on) {
        auto const camera = player::CameraPov(player::Camera(controller));
        auto const facing = player::Rotation(gun);
        if (!camera || camera->location == nullptr || !facing) {
            return false;
        }
        constexpr double kUnitsPerDegree = 65536.0 / 360.0;
        engine::UnrealRotation const rotation{static_cast<int>(std::lround(gTestAim.pitchDeg * kUnitsPerDegree)),
            facing->yaw + static_cast<int>(std::lround(gTestAim.yawDeg * kUnitsPerDegree)), 0};
        aim.origin = ToUnreal(*camera->location);
        aim.direction = engine::ToBasis(rotation).forward;
        aim.test = true;
    } else {
        vr::controllers::State const controllers = vr::controllers::Latest();
        if (!frame || !controllers.active || !controllers.right.aimValid) {
            return false;
        }
        aim.origin = engine::ToWorld(*frame, controllers.right.aim.position);
        aim.direction = engine::OrientationToWorld(*frame, controllers.right.aim.orientation).forward;
        aim.trackValid = true;
        aim.trackOrigin = controllers.right.aim.position;
        aim.trackDirection = engine::DirectionToTracking(*frame, aim.direction);
    }
    if (frame && !aim.trackValid) {
        aim.trackValid = true;
        aim.trackOrigin = engine::ToTracking(*frame, aim.origin);
        aim.trackDirection = engine::DirectionToTracking(*frame, aim.direction);
    }
    return true;
}

void NoteSeat(ue3::Object* gun, ue3::Object* controller) {
    ue3::Object* const base = gBase.Read<ue3::Object*>(gun).value_or(nullptr);
    gMovingBase = false;  // set once the gun is measured moving (a hard-attached gun on a matinee or a stunt actor)
    gBaseName = base != nullptr ? ue3::runtime::FullName(base) : std::string("none");
    ue3::Object* const driver = gDriver.Read<ue3::Object*>(gun).value_or(nullptr);
    auto const at = player::Location(gun);
    log::Info("mounted gun: the player mans {} (base {}{}, allowed to leave {}, forced tight aim {}, driver {}, at {:.0f} {:.0f} {:.0f}; "
              "game mode {}, the controller's pawn is the gun, Shepard its driver)",
        gGunName, gBaseName, "", gAllowedToLeave.ReadBool(gun).value_or(true) ? 1 : 0,
        gForceTightAim.ReadBool(gun).value_or(false) ? 1 : 0, ue3::runtime::FullName(driver), at ? at->x : 0.0f, at ? at->y : 0.0f,
        at ? at->z : 0.0f, head_tracking::GameMode().value_or(255));
    (void)controller;
}

void StepFire(ue3::Object* controller) {
    ULONGLONG const now = GetTickCount64();
    bool const want = gFireUntil != 0 && now < gFireUntil && gSeated;
    if (want == gFireHeld) {
        return;
    }
    if (std::uint8_t* const fire = gFire.In<std::uint8_t>(controller)) {
        *fire = want ? 1 : 0;
        write_journal::Wrote("MountedGun.bFire", fire);
    }
    gFireHeld = want;
    if (!want) {
        gFireUntil = 0;
    }
}

} // namespace

bool TryStartup() {
    if (!ue3::runtime::Up()) {
        return false;
    }
    if (gHandlerInstalled) {
        return true;
    }
    if (ue3::Function* const tick = gGunTick.Get()) {
        engine::process_event::AddPostHandler(tick, &OnGunTick);
        gHandlerInstalled = true;
    } else if (!gLoggedNoTick) {
        gLoggedNoTick = true;
        log::Info("mounted gun: SFXVehicle_MountedGun.Tick not found (not ME3): no mounted guns in this game");
    }
    return true;
}

void Tick(double deltaSeconds, Link const& link) {
    if (!ue3::runtime::Up()) {
        return;
    }
    RefreshSettings();
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    auto const mode = head_tracking::GameMode();
    bool const seated = mode && engine::adapter::GameMode(*mode) == engine::adapter::Mode::Vehicle && IsGun(pawn);
    if (seated != gSeated || (seated && pawn != gGun.Raw())) {
        if (seated) {
            gGun = ue3::Kept(pawn);
            gGunName = ue3::runtime::FullName(pawn);
            ++gSeatsTotal;
            NoteSeat(pawn, controller);
        } else {
            log::Info("mounted gun: the player left {} (game mode {})", gGunName, mode.value_or(255));
            gGun = ue3::Kept();
        }
        gSeated = seated;
        gMotion.Reset();
        gHavePrevious = false;
        gAim = Aim{};
    }
    if (controller != nullptr) {
        StepFire(controller);
    }
    if (!seated) {
        gMotionNow = Motion{};
        LogAimer(gs::Aimer::NotSeated);
        return;
    }
    ++gCounts.seatedTicks;

    // The base's motion: the gun's positions (a hard-attached gun's Velocity stays 0) and facing.
    if (auto const at = player::Location(pawn)) {
        gs::Vec const now{at->x, at->y, at->z};
        std::optional<gs::Vec> velocity = gHavePrevious ? gs::VelocityFrom(gPrevious, now, deltaSeconds) : std::nullopt;
        gPrevious = now;
        gHavePrevious = true;
        vr::comfort::VehicleThresholds thresholds;
        thresholds.moveSpeed = gSettings.moveSpeed;
        thresholds.turnRate = gSettings.turnRate;
        int const yaw = player::Rotation(pawn).value_or(ue3::Rotator{}).yaw;
        gs::Vec const v = velocity.value_or(gs::Vec{});
        gMotionResult = gMotion.Step(static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z), yaw, deltaSeconds,
            vr::comfort::SanitizeVehicle(thresholds));
    }
    gMotionNow.seated = true;
    gMotionNow.wanted = gSettings.vignette;
    gMotionNow.moving = gMotionResult.moving;
    gMotionNow.turning = gMotionResult.turning;
    gMotionNow.view = view_anchor::SeatView().has_value();
    if (!gMovingBase && gMotionResult.speed > 30.0) {
        gMovingBase = true;
        log::Info("mounted gun: {} moves with its base {} ({:.0f} u/s): a ride", gGunName, gBaseName, gMotionResult.speed);
    }
    gCounts.movingTicks += gMotionResult.moving ? 1u : 0u;
    gCounts.turningTicks += gMotionResult.turning ? 1u : 0u;

    // Who aims.
    // ME3's renderer calls only game mode 0 a world view; the seat maps the host's latest view on the gun camera itself.
    std::optional<engine::TrackingFrame> const frame = view_anchor::SeatView();
    vr::controllers::State const controllers = vr::controllers::Latest();
    gs::AimInputs in;
    in.seated = true;
    in.handAim = gSettings.handAim || gTestAim.on;
    in.headTrackedView = frame.has_value() || gTestAim.on;
    in.mainMenuOpen = link.mainMenuOpen;
    in.controllerTracked = gTestAim.on || (controllers.active && controllers.right.aimValid);
    in.anchor = gTestAim.on || frame.has_value();
    gs::Aimer const aimer = gs::Decide(in);
    LogAimer(aimer);
    if (aimer != gs::Aimer::Hand) {
        gAim = Aim{};
        return;
    }
    Aim aim;
    if (!BuildAim(controller, pawn, aim, frame)) {
        gAim = Aim{};
        return;
    }
    TraceAim(pawn, gDriver.Read<ue3::Object*>(pawn).value_or(nullptr), aim, static_cast<double>(gSettings.aimRangeM) * engine::kUnitsPerMeter);
    aim.valid = true;
    aim.atMs = GetTickCount64();
    gAim = aim;
    ++gCounts.aims;
}

bool Seated() {
    return gSeated;
}

Motion CurrentMotion() {
    return gMotionNow;
}

bool ShotRotation(ue3::Rotator const& game, ue3::Rotator& out) {
    if (!gSeated || gAimer != gs::Aimer::Hand || !gAim.valid || GetTickCount64() - gAim.atMs > kAimFreshMs) {
        return false;
    }
    // The shot starts where the weapon's CalcWeaponFire puts it: the camera (the vehicle's start trace) moved along the
    // camera's forward onto the plane through the gun's location.
    ue3::Object* const controller = player::Controller();
    ue3::Object* const gun = gGun.Live();
    auto const camera = player::CameraPov(player::Camera(controller));
    auto const at = gun != nullptr ? player::Location(gun) : std::nullopt;
    if (!camera || camera->location == nullptr || camera->rotation == nullptr || !at) {
        return false;
    }
    engine::UnrealVector const forward = engine::ToBasis(engine::UnrealRotation{camera->rotation->pitch, camera->rotation->yaw, 0}).forward;
    gs::Vec const start = gs::ProjectedStart(ToVec(ToUnreal(*camera->location)), ToVec(forward), ToVec(ToUnreal(*at)));
    auto const rotation = gs::Toward(start, ToVec(gAim.target), game.pitch, game.yaw);
    if (!rotation) {
        return false;
    }
    out.pitch = rotation->pitch;
    out.yaw = rotation->yaw;
    out.roll = 0;
    ++gCounts.shots;
    if (++gShotsTotal <= 3) {
        log::Info("mounted gun: shot {} aimed by the {}: game pitch {} yaw {} -> pitch {} yaw {}, toward {} {:.1f} m out", gShotsTotal,
            gAim.test ? "console's test aim" : "right controller", game.pitch, game.yaw, out.pitch, out.yaw,
            gAim.hit ? gAim.what : std::string("the ray's end"),
            std::hypot(gAim.target.x - start.x, gAim.target.y - start.y, gAim.target.z - start.z) / engine::kUnitsPerMeter);
    }
    return true;
}

std::optional<vr::aim_ray::Ray> AimRay() {
    if (!gSeated || gAimer != gs::Aimer::Hand || !gAim.valid || !gAim.trackValid || GetTickCount64() - gAim.atMs > kAimFreshMs) {
        return std::nullopt;
    }
    vr::aim_ray::Ray ray;
    ray.valid = true;
    ray.origin = gAim.trackOrigin;
    ray.direction = gAim.trackDirection;
    return ray;
}

std::string StatusJson() {
    return std::format("{{\"seated\":{},\"gun\":\"{}\",\"movingBase\":{},\"base\":\"{}\",\"aimer\":\"{}\",\"handAim\":{},\"vignette\":{},"
                       "\"testAim\":{},\"aim\":{{\"valid\":{},\"hit\":{},\"what\":\"{}\",\"target\":[{:.0f},{:.0f},{:.0f}]}},"
                       "\"motion\":{{\"speed\":{:.1f},\"yawRate\":{:.1f},\"moving\":{},\"turning\":{}}},\"shots\":{},\"seats\":{}}}",
        gSeated ? "true" : "false", gGunName, gMovingBase ? "true" : "false", gBaseName, gs::Describe(gAimer), gSettings.handAim ? "true" : "false",
        gSettings.vignette ? "true" : "false", gTestAim.on ? "true" : "false", gAim.valid ? "true" : "false", gAim.hit ? "true" : "false", gAim.what,
        gAim.target.x, gAim.target.y, gAim.target.z, gMotionResult.speed, gMotionResult.yawRate, gMotionResult.moving ? "true" : "false",
        gMotionResult.turning ? "true" : "false", gShotsTotal, gSeatsTotal);
}

void LogStats() {
    if (gCounts.seatedTicks == 0) {
        return;
    }
    log::Info("    mounted gun: {} ticks manning {}{}; {}; aims {} (hits {}), shots redirected {}, gun model aimed {} times; base moving {} "
              "ticks, turning {} (speed {:.0f} u/s, yaw rate {:.1f} deg/s)",
        gCounts.seatedTicks, gGunName, gMovingBase ? " (a moving base)" : "", gs::Describe(gAimer), gCounts.aims, gCounts.hits, gCounts.shots,
        gCounts.gunWrites, gCounts.movingTicks, gCounts.turningTicks, gMotionResult.speed, gMotionResult.yawRate);
    gCounts = Counts{};
}

void Shutdown() {
    if (gFireHeld) {
        if (ue3::Object* const controller = player::Controller()) {
            if (std::uint8_t* const fire = gFire.In<std::uint8_t>(controller)) {
                *fire = 0;
                write_journal::Wrote("MountedGun.bFire", fire);
            }
        }
    }
    gFireHeld = false;
    gFireUntil = 0;
    gSeated = false;
    gGun = ue3::Kept();
    gAim = Aim{};
    gMotion.Reset();
    gMotionNow = Motion{};
    gHandlerInstalled = false;  // engine::process_event's handlers are cleared with the mod
    gTestAim = TestAim{};
}

// ---- The console (research/le3-mounted-guns.md "Reaching a gun") ---------------------------------------------------------

namespace {

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

ue3::Object* GunAt(std::istringstream& words, std::string& error) {
    std::vector<ue3::Object*> const guns = Guns();
    int index = 0;
    std::string word;
    if (words >> word) {
        if (auto const n = ini::Number(word)) index = static_cast<int>(*n);
    }
    if (index < 0 || index >= static_cast<int>(guns.size())) {
        error = std::format("no mounted gun {} among {} (mevr mountgun list; mevr mountgun stream <package> loads a level's)", index, guns.size());
        return nullptr;
    }
    return guns[static_cast<std::size_t>(index)];
}

std::string List() {
    std::vector<ue3::Object*> const guns = Guns();
    std::string out = std::format("{} mounted guns{}", guns.size(), gMountedGun.Get() == nullptr ? " (SFXVehicle_MountedGun not found: not ME3)" : "");
    for (std::size_t i = 0; i < guns.size(); ++i) {
        ue3::Object* const g = guns[i];
        auto const at = player::Location(g);
        auto const rot = player::Rotation(g);
        ue3::Object* const base = gBase.Read<ue3::Object*>(g).value_or(nullptr);
        out += std::format("\n[{}] {} at {:.0f} {:.0f} {:.0f} yaw {}; hidden {}, allowed to leave {}, driver {}, base {}", i, ue3::runtime::FullName(g),
            at ? at->x : 0.0f, at ? at->y : 0.0f, at ? at->z : 0.0f, rot ? rot->yaw : 0, gHidden.ReadBool(g).value_or(false) ? 1 : 0,
            gAllowedToLeave.ReadBool(g).value_or(true) ? 1 : 0, ue3::runtime::FullName(gDriver.Read<ue3::Object*>(g).value_or(nullptr)),
            ue3::runtime::FullName(base));
    }
    return out;
}

// `stream <package> [off]`: the streaming level's bShouldBeLoaded and bShouldBeVisible, as a level's SeqAct_LevelStreaming sets
// them; the engine's streaming loads it within seconds. ME3 has no streaming volume to touch for most chunks.
std::string Stream(std::string const& package, bool on) {
    ue3::Object* const pawn = player::Pawn(player::Controller());
    ue3::Object* const world = pawn != nullptr ? gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    auto const levels = world != nullptr ? gStreamingLevels.ElementsOf(world) : std::nullopt;
    if (!levels || package.empty()) {
        return "usage: mevr mountgun stream <package> [off] (no world or streaming levels, or no package named)";
    }
    std::string names;
    for (std::int32_t i = 0; i < levels->count; ++i) {
        ue3::Object* const level = *static_cast<ue3::Object**>(levels->At(i));
        auto const name = level != nullptr ? gLevelPackage.Read<ue3::Name>(level) : std::nullopt;
        if (!name) {
            continue;
        }
        std::string const text = ue3::runtime::NameText(*name);
        if (Lower(text) != Lower(package)) {
            names += (names.empty() ? "" : " ") + text;
            continue;
        }
        bool const wrote = gLevelShouldLoad.WriteBool(level, on) && gLevelShouldShow.WriteBool(level, on);
        if (ue3::PropertyInfo const* const info = gLevelShouldLoad.Get()) {
            write_journal::Wrote("MountedGun.streamLoad", static_cast<std::uint8_t*>(static_cast<void*>(level)) + info->offset, 4);
        }
        if (ue3::PropertyInfo const* const info = gLevelShouldShow.Get()) {
            write_journal::Wrote("MountedGun.streamShow", static_cast<std::uint8_t*>(static_cast<void*>(level)) + info->offset, 4);
        }
        return std::format("{}: bShouldBeLoaded and bShouldBeVisible {} ({}); loaded now {}, visible now {}", text, on ? 1 : 0,
            wrote ? "written" : "NOT written", gLevelLoaded.Read<ue3::Object*>(level).value_or(nullptr) != nullptr ? 1 : 0,
            gLevelVisible.ReadBool(level).value_or(false) ? 1 : 0);
    }
    return std::format("no streaming level {}; the world's: {}", package, names);
}

std::string Place(ue3::Object* gun) {
    ue3::Object* const pawn = player::Pawn(player::Controller());
    ue3::Function* const setLocation = gSetLocation.Get();
    auto const at = player::Location(gun);
    auto const rot = player::Rotation(gun);
    if (pawn == nullptr || setLocation == nullptr || !at || !rot) {
        return "mevr mountgun place: no pawn, gun place or Actor.SetLocation";
    }
    // 1.2 m behind the gun (its facing is where it points) and half a metre up: Shepard lands on its platform.
    engine::UnrealVector const back = engine::ToBasis(engine::UnrealRotation{0, rot->yaw, 0}).forward;
    ue3::Vector const to{static_cast<float>(at->x - back.x * 120.0), static_cast<float>(at->y - back.y * 120.0), at->z + 50.0f};
    ue3::Params parms(ue3::runtime::Get(), setLocation);
    parms.Set("NewLocation", to);
    bool const called = ue3::runtime::Call(pawn, setLocation, parms);
    return std::format("Shepard put at {:.0f} {:.0f} {:.0f} behind {}: called {}, returned {}", to.x, to.y, to.z, ue3::runtime::FullName(gun), called,
        parms.ReturnBool().value_or(false));
}

std::string CallOnGun(ue3::Object* gun, ue3::FunctionRef& ref, char const* param, char const* what) {
    ue3::Object* const pawn = player::Pawn(player::Controller());
    ue3::Function* const fn = ref.Get();
    if (pawn == nullptr || fn == nullptr) {
        return std::format("mevr mountgun: no pawn or {}", ref.Path());
    }
    ue3::Params parms(ue3::runtime::Get(), fn);
    parms.Set(param, pawn);
    bool const called = ue3::runtime::Call(gun, fn, parms);
    return std::format("{}.{}(the player's pawn {}): called {}{}", ue3::runtime::FullName(gun), what, ue3::runtime::FullName(pawn), called,
        parms.ReturnSpec() != nullptr ? std::format(", returned {}", parms.ReturnBool().value_or(false)) : std::string());
}

} // namespace

std::string Command(std::string const& rest) {
    std::istringstream words(rest);
    std::string verb;
    words >> verb;
    if (verb.empty() || verb == "status") {
        return "mevr mountgun: " + StatusJson();
    }
    if (verb == "list") {
        return List();
    }
    if (verb == "stream") {
        std::string package, value;
        words >> package >> value;
        return Stream(package, !(value == "off" || value == "0"));
    }
    if (verb == "place" || verb == "enter" || verb == "drive") {
        std::string error;
        ue3::Object* const gun = GunAt(words, error);
        if (gun == nullptr) {
            return error;
        }
        if (verb == "place") return Place(gun);
        if (verb == "enter") return CallOnGun(gun, gUsed, "User", "Used");  // the game's own use: custom action 13, then DriverEnter
        return CallOnGun(gun, gTryToDrive, "P", "TryToDrive");               // straight in, no enter animation
    }
    if (verb == "exit") {
        ue3::Object* const gun = gGun.Live();
        ue3::Function* const fn = gDriverLeave.Get();
        if (gun == nullptr || fn == nullptr) {
            return "mevr mountgun exit: the player mans no gun";
        }
        ue3::Params parms(ue3::runtime::Get(), fn);
        parms.SetBool("bForceLeave", true);
        bool const called = ue3::runtime::Call(gun, fn, parms);
        return std::format("{}.DriverLeave(true): called {}, returned {}", ue3::runtime::FullName(gun), called, parms.ReturnBool().value_or(false));
    }
    if (verb == "aim") {
        std::string first;
        words >> first;
        if (first == "off") {
            gTestAim = TestAim{};
            return "mevr mountgun aim: off (the hand, or the game, aims again)";
        }
        auto const yaw = ini::Number(first);
        std::string second;
        words >> second;
        auto const pitch = ini::Number(second);
        if (!yaw) {
            return "usage: mevr mountgun aim <yawDeg> [pitchDeg] | aim off";
        }
        gTestAim = TestAim{true, *yaw, pitch.value_or(0.0)};
        return std::format("mevr mountgun aim: {:.1f} deg right of the gun's facing, {:.1f} up, from the camera (as if the hand pointed there)",
            gTestAim.yawDeg, gTestAim.pitchDeg);
    }
    if (verb == "fire") {
        std::string word;
        words >> word;
        double const seconds = std::clamp(ini::Number(word).value_or(1.0), 0.0, 30.0);
        gFireUntil = seconds > 0.0 ? GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000.0) : 0;
        return std::format("mevr mountgun fire: Controller.bFire held {:.1f} s while manning a gun", seconds);
    }
    if (verb == "hand" || verb == "vignette") {
        std::string value;
        words >> value;
        std::optional<bool>& override = verb == "hand" ? gHandOverride : gVignetteOverride;
        if (value == "on") override = true;
        else if (value == "off") override = false;
        else override.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("mevr mountgun {}: {}", verb, verb == "hand" ? (gSettings.handAim ? "on" : "off") : (gSettings.vignette ? "on" : "off"));
    }
    return "usage: mevr mountgun [status | list | stream <package> [off] | place [n] | enter [n] | drive [n] | exit | aim <yawDeg> [pitchDeg] | "
           "aim off | fire <seconds> | hand on|off|auto | vignette on|off|auto]";
}

} // namespace mevr::game::mounted_gun

#endif // MEVR_GAME_LE3
