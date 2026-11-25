// SPDX-License-Identifier: MIT
// ME3 only (the class exists there alone): ME1 and ME2 compile nothing of it, and nothing of theirs calls it.
#include "game/MountedGun.hpp"

#if defined(MEVR_GAME_LE3)

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/Comfort.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/GunGrips.hpp"
#include "core/vr/GunSeat.hpp"
#include "core/vr/HostView.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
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
namespace gg = vr::gun_grips;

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
// First person at the gun and its grips (research/le3-mounted-guns.md section 8).
ue3::FieldRef gYawClamp{"SFXGame.SFXVehicle_MountedGun", "YawClamp", ue3::kEveryGame};          // degrees each side; 0 all round
ue3::FieldRef gMaxPitchAngle{"SFXGame.SFXVehicle_MountedGun", "MaxPitchAngle", ue3::kEveryGame};  // config
ue3::FieldRef gCylinder{"Engine.Pawn", "CylinderComponent", ue3::kEveryGame};
ue3::FieldRef gCollisionHeight{"Engine.CylinderComponent", "CollisionHeight", ue3::kEveryGame};
ue3::FieldRef gAnimations{"Engine.SkeletalMeshComponent", "Animations", ue3::kEveryGame};
ue3::ClassRef gAnimTree{"Engine.AnimTree", ue3::kEveryGame};
ue3::FieldRef gSkelControlLists{"Engine.AnimTree", "SkelControlLists", ue3::kEveryGame};
ue3::FieldRef gListBone{gSkelControlLists, "BoneName"};
ue3::FieldRef gListHead{gSkelControlLists, "ControlHead"};
ue3::FieldRef gNextControl{"Engine.SkelControlBase", "NextControl", ue3::kEveryGame};
ue3::FieldRef gAllComponents{"Engine.Actor", "AllComponents", ue3::kEveryGame};
ue3::ClassRef gMeshComponent{"Engine.MeshComponent", ue3::kEveryGame};
ue3::FieldRef gHiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
ue3::FunctionRef gPrimitiveSetHidden{"Engine.PrimitiveComponent.SetHidden", ue3::kEveryGame};
ue3::FunctionRef gUpdateCamera{"Engine.Camera.UpdateCamera", ue3::kEveryGame};

struct Settings {
    bool handAim = false;      // [MountedGun] handAim: the prototype (research/90 question 1, not chosen yet)
    bool vignette = false;     // [MountedGun] vignette: the comfort vignette for a moving base (question 3)
    float aimRangeM = 200.0f;  // [MountedGun] aimRangeM: the aim ray's trace
    float moveSpeed = 150.0f;  // [MountedGun] moveSpeed / turnRate: the vignette's thresholds (the Mako's)
    float turnRate = 20.0f;
    // First person at the gun, the grips (the owner's direction, 2026-11-25: on by default).
    bool firstPerson = true;   // [MountedGun] firstPerson: the view at the gunner's eyes; 0: the game's third-person gun camera
    bool grips = true;         // [MountedGun] grips: the hands on the grips swing it (needs firstPerson); 0: handAim or the stick
    bool hideBody = true;      // [MountedGun] hideBody: Shepard's meshes hidden in first person (research/76: no authored Shepard)
    float grabRadiusM = 0.14f; // [MountedGun] grabRadiusM, slewDegS, eitherHandFires (0: only the right hand's trigger)
    float slewDegS = 240.0f;
    bool eitherHandFires = true;
    float kickDeg = 0.8f;      // [MountedGun] kickDeg: each shot tips the model's muzzle up this much (0: none), fading in 0.1 s
    bool haptics = true;       // [MountedGun] haptics: a tick at a handle, a click on the grab, a pulse per shot
};
Settings gSettings;
std::optional<bool> gHandOverride;      // `mevr mountgun hand on|off` (this session)
std::optional<bool> gVignetteOverride;  // `mevr mountgun vignette on|off`
std::optional<bool> gFpOverride;        // `mevr mountgun fp on|off`
std::optional<bool> gGripsOverride;     // `mevr mountgun grips on|off`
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
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "firstPerson")) s.firstPerson = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "grips")) s.grips = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "hideBody")) s.hideBody = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "grabRadiusM")) s.grabRadiusM = static_cast<float>(std::clamp(*v, 0.03, 0.5));
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "slewDegS")) s.slewDegS = static_cast<float>(std::clamp(*v, 10.0, 2000.0));
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "eitherHandFires")) s.eitherHandFires = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "kickDeg")) s.kickDeg = static_cast<float>(std::clamp(*v, 0.0, 5.0));
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "haptics")) s.haptics = *v != 0.0;
    if (gHandOverride) s.handAim = *gHandOverride;
    if (gVignetteOverride) s.vignette = *gVignetteOverride;
    if (gFpOverride) s.firstPerson = *gFpOverride;
    if (gGripsOverride) s.grips = *gGripsOverride;
    std::string const text = std::format("firstPerson {} (the view at the gun's grips), grips {} (the hands on them swing it; grab within "
                                         "{:.2f} m, slew {:.0f} deg/s, {} fires), hideBody {}, kickDeg {:.1f}, haptics {}; handAim {} (the right "
                                         "controller's ray aims it, without the grips: a prototype, off by default), vignette {} (a moving "
                                         "gun's comfort vignette), aimRangeM {:.0f}, moveSpeed {:.0f}, turnRate {:.0f}",
        s.firstPerson ? 1 : 0, s.grips ? 1 : 0, s.grabRadiusM, s.slewDegS, s.eitherHandFires ? "either holding hand's trigger" : "the right trigger",
        s.hideBody ? 1 : 0, s.kickDeg, s.haptics ? 1 : 0, s.handAim ? 1 : 0, s.vignette ? 1 : 0, s.aimRangeM, s.moveSpeed, s.turnRate);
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

// Grips or the hand aim the gun this tick (the shots, the model, the ring).
bool Aiming() {
    return gAimer == gs::Aimer::Hand || gAimer == gs::Aimer::Grips;
}
// The model's look-at point: the aim's, its muzzle tipped up by the shots' kick (grips only; the shots keep the aim).
engine::UnrealVector KickedTarget();

// The gun's own Tick (script: the look-at target from the camera and Controller.Rotation, then the fire): afterwards, while the
// hand aims, both look-at controls take the hand's aim point instead, so the model points where the shots go.
void OnGunTick(ue3::Object* context, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    if (!gSeated || !Aiming() || !gAim.valid || GetTickCount64() - gAim.atMs > kAimFreshMs) {
        return;
    }
    if (context == nullptr || context != gGun.Live()) {
        return;  // another gun (an AI's) or a gun freed since
    }
    engine::UnrealVector const point = KickedTarget();
    ue3::Vector const target{static_cast<float>(point.x), static_cast<float>(point.y), static_cast<float>(point.z)};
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

// ---- First person at the gun and its grips (research/le3-mounted-guns.md section 8) ------------------------------------------

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegPerUnit = 360.0 / 65536.0;
constexpr double kSettleMinS = 1.2;     // the enter animation's hands are on the grips by then
constexpr double kSettleMaxS = 3.0;     // taken as it stands (or the defaults) after this long
constexpr double kStillS = 0.25;        // the authored wrists still this long: settled
constexpr double kStillUnits = 1.0;     // per tick
constexpr double kGripAlongForearmM = 0.06;  // a controller's grip sits ahead of the wrist bone, in the palm
constexpr double kEyeBehindGripsM = 0.35;    // the gunner's eyes behind the grips' midpoint, along the barrel (the Rannoch
                                             // tower gun's authored Shepard: his eyes 35 cm behind its grip sockets)
constexpr double kGripsOverFloorM = 1.38;    // the grips over the gunner's floor where his own floor can't be read (the same gun)
constexpr double kDriverNearM = 1.2;         // Shepard's cylinder is the gunner's floor only this near the eyes (flat)

struct SeatState {
    enum class Phase { None, Settling, Placed } phase = Phase::None;
    double settleS = 0.0;
    double stillS = 0.0;
    bool havePrev = false;
    std::array<gg::Vec, 2> prevWrist{};
    ue3::Kept gunMesh;
    int pivotBone = -1;
    std::string pivotName;
    std::array<gg::Vec, 2> handles{};  // in the gun's aim frame about the pivot
    bool fromPose = false;             // the handles and the eyes from the authored pose (else the defaults)
    gg::Seat seat;
    gg::Vec eye;
    double floorZ = 0.0;
    double eyeHeightM = 0.0;
    std::string eyeHeightFrom;
    std::string handlesFrom;           // where each grip was taken from (the log, the status)
    bool haveRecenters = false;
    std::uint32_t recenters = 0;
    std::uint32_t placements = 0;
};
SeatState gSeat;
gg::Grips gGrips;
gg::Output gGripOut;
bool gFp = false;          // the view at the gun this tick
bool gGripFire = false;    // a holding hand's trigger pulled
unsigned long long gShotsSeen = 0;
double gKickDeg = 0.0;
std::vector<ue3::Kept> gHiddenParts;  // Shepard's meshes hidden by us (shown again through Live())
ue3::Kept gHiddenDriver;
unsigned gPovWrites = 0;
std::string gBonesText;    // `mevr mountgun bones`
void (*gHaptic)(int, float, float) = nullptr;

struct GripCounts {
    unsigned grabs = 0;
    unsigned releases = 0;
    unsigned heldTicks = 0;
    unsigned fireTicks = 0;
    double yawMin = 1e9, yawMax = -1e9, pitchMin = 1e9, pitchMax = -1e9;
} gGripCounts;

gg::Vec V(engine::UnrealVector const& v) {
    return {v.x, v.y, v.z};
}
gg::Vec V(ue3::Vector const& v) {
    return {v.x, v.y, v.z};
}
engine::UnrealVector U(gg::Vec const& v) {
    return {v.x, v.y, v.z};
}

std::string Lowered(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

int BoneNamed(engine::skeleton::RefSkeleton const& skeleton, std::initializer_list<char const*> names) {
    for (char const* want : names) {
        for (std::size_t i = 0; i < skeleton.names.size(); ++i) {
            if (Lowered(skeleton.names[i]) == want) return static_cast<int>(i);
        }
    }
    return -1;
}

std::optional<gg::Vec> BoneWorld(ue3::Object* mesh, int bone) {
    if (mesh == nullptr || bone < 0) return std::nullopt;
    auto const at = engine::skeleton::BoneLocation(mesh, bone, engine::skeleton::Space::World);
    return at ? std::optional<gg::Vec>(V(*at)) : std::nullopt;
}

// A socket of the gun's mesh in the world (Socket_LHand, Socket_RHand: the gun's own grips), from its bone's pose.
std::optional<gg::Vec> SocketWorld(ue3::Object* mesh, char const* name) {
    if (mesh == nullptr) return std::nullopt;
    for (auto const& socket : engine::skeleton::Sockets(mesh)) {
        ue3::Name n;
        std::memcpy(&n, &socket.name, sizeof n);
        if (Lowered(ue3::runtime::NameText(n)) != Lowered(name)) continue;
        std::span<engine::skeleton::BoneAtom> const pose = engine::skeleton::SpaceBases(mesh);
        int const bone = socket.socket.bone;
        if (bone < 0 || bone >= static_cast<int>(pose.size())) return std::nullopt;
        ik::Transform const b = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(bone)]);
        ik::Vec3 const component = b.translation + ik::Rotate(b.rotation, socket.socket.relative.translation);
        ik::Vec3 const world = ik::TransformPoint(engine::skeleton::LocalToWorld(mesh), component);
        return gg::Vec{world.x, world.y, world.z};
    }
    return std::nullopt;
}

// The bone oSkelControlGun turns (the gun mesh's AnimTree: the SkelControlLists entry whose chain holds it): the pivot.
int FindPivotBone(ue3::Object* gun, ue3::Object* mesh, std::string& name) {
    ue3::Object* const control = gGunControl.Read<ue3::Object*>(gun).value_or(nullptr);
    ue3::Object* const tree = mesh != nullptr ? gAnimations.Read<ue3::Object*>(mesh).value_or(nullptr) : nullptr;
    if (control == nullptr || tree == nullptr || !ue3::IsA(tree, gAnimTree)) return -1;
    auto const lists = gSkelControlLists.ElementsOf(tree);
    if (!lists) return -1;
    for (std::int32_t i = 0; i < lists->count; ++i) {
        int depth = 0;
        for (ue3::Object* c = gListHead.Read<ue3::Object*>(lists->At(i)).value_or(nullptr); c != nullptr && depth < 32;
             c = gNextControl.Read<ue3::Object*>(c).value_or(nullptr), ++depth) {
            if (c != control) continue;
            auto const bone = gListBone.Read<ue3::Name>(lists->At(i));
            if (!bone) return -1;
            name = ue3::runtime::NameText(*bone);
            return engine::skeleton::FindBone(mesh, bone->Key());
        }
    }
    return -1;
}

// The gun's aim now as the game's script left it (oSkelControlGun's target from the pivot): world yaw and pitch, degrees.
std::pair<double, double> GameAim(ue3::Object* gun, gg::Vec const& pivot, double gunYawDeg) {
    ue3::Object* const control = gGunControl.Read<ue3::Object*>(gun).value_or(nullptr);
    auto const target = control != nullptr ? gLookAtTarget.Read<ue3::Vector>(control) : std::nullopt;
    if (!target) return {gunYawDeg, 0.0};
    double const dx = target->x - pivot.x, dy = target->y - pivot.y, dz = target->z - pivot.z;
    double const flat = std::hypot(dx, dy);
    if (flat < 1.0) return {gunYawDeg, 0.0};
    return {std::atan2(dy, dx) * 180.0 / kPi, std::atan2(dz, flat) * 180.0 / kPi};
}

void Haptic(int hand, float seconds, float amplitude) {
    if (gHaptic != nullptr && gSettings.haptics) gHaptic(hand, seconds, amplitude);
}

// Shepard's meshes (the driver's AllComponents that are meshes) hidden while the view stands at the gun, shown again after: the
// authored seated/standing pose never on the body the player sees (CLAUDE.md, research/76).
void SetBodyHidden(ue3::Object* driver, bool hidden) {
    ue3::Function* const fn = gPrimitiveSetHidden.Get();
    if (!hidden) {
        unsigned shown = 0;
        for (ue3::Kept const& kept : gHiddenParts) {
            if (ue3::Object* const part = kept.Live(); part != nullptr && fn != nullptr) {
                ue3::Params p(ue3::runtime::Get(), fn);
                if (p.Valid() && p.SetBool("NewHidden", false) && ue3::runtime::Call(part, fn, p)) ++shown;
            }
        }
        if (!gHiddenParts.empty()) log::Info("mounted gun: Shepard's meshes shown again ({} of {})", shown, gHiddenParts.size());
        gHiddenParts.clear();
        gHiddenDriver = ue3::Kept();
        return;
    }
    if (driver == nullptr || fn == nullptr || gHiddenDriver.Raw() == driver) return;
    SetBodyHidden(nullptr, false);
    auto const components = gAllComponents.ElementsOf(driver);
    if (!components) return;
    for (std::int32_t i = 0; i < components->count; ++i) {
        ue3::Object* const part = *static_cast<ue3::Object**>(components->At(i));
        if (part == nullptr || !ue3::runtime::IsAlive(part) || !ue3::IsA(part, gMeshComponent)) continue;
        if (gHiddenGame.ReadBool(part).value_or(true)) continue;  // already hidden: not ours to show again
        ue3::Params p(ue3::runtime::Get(), fn);
        if (p.Valid() && p.SetBool("NewHidden", true) && ue3::runtime::Call(part, fn, p)) gHiddenParts.emplace_back(part);
    }
    gHiddenDriver = ue3::Kept(driver);
    log::Info("mounted gun: Shepard's {} meshes hidden while the view stands at the gun ([MountedGun] hideBody)", gHiddenParts.size());
}

// The seat from the authored pose (once settled) or the defaults: the pivot, the handles in the gun's aim frame, the gunner's
// eyes and floor; then the camera placed so the head lands there (gg::PlaceSeat).
bool PlaceSeat(ue3::Object* gun, ue3::Object* driver, Link const& link, char const* why) {
    ue3::Object* const gunMesh = player::Mesh(gun);
    auto const gunAt = player::Location(gun);
    auto const gunRot = player::Rotation(gun);
    vr::host_view::State const view = vr::host_view::Latest(1000);
    if (gunMesh == nullptr || !gunAt || !gunRot || view.sequence == 0 || GetTickCount64() - view.timeMs > 500) {
        return false;
    }
    double const upm = view.unitsPerMeter > 1.0 ? view.unitsPerMeter : engine::kUnitsPerMeter;
    double const gunYaw = gunRot->yaw * kDegPerUnit;
    if (gSeat.gunMesh.Raw() != gunMesh) {
        gSeat.gunMesh = ue3::Kept(gunMesh);
        gSeat.pivotBone = FindPivotBone(gun, gunMesh, gSeat.pivotName);
        std::string names;
        if (auto const skeleton = engine::skeleton::ReadRefSkeleton(gunMesh)) {
            for (std::size_t i = 0; i < skeleton->names.size(); ++i) names += (i == 0 ? "" : " ") + skeleton->names[i];
        }
        std::string sockets;
        for (auto const& socket : engine::skeleton::Sockets(gunMesh)) {
            ue3::Name name;
            std::memcpy(&name, &socket.name, sizeof name);
            sockets += (sockets.empty() ? "" : " ") + ue3::runtime::NameText(name);
        }
        gBonesText = std::format("gun mesh {}: bones [{}]; sockets [{}]; the look-at control turns {} (bone {})", ue3::runtime::FullName(gunMesh),
            names, sockets, gSeat.pivotName.empty() ? std::string("?") : gSeat.pivotName, gSeat.pivotBone);
        log::Info("mounted gun: {}", gBonesText);
    }
    gg::Vec pivot = V(*gunAt);
    if (auto const p = BoneWorld(gunMesh, gSeat.pivotBone)) pivot = *p;
    auto const [gameYaw, aimPitch] = GameAim(gun, pivot, gunYaw);
    std::array<std::optional<gg::Vec>, 2> gripWorld{};  // each grip in the world, where one was found

    // The authored pose: Shepard's head and wrists (where a gunner's eyes and hands are on this gun).
    ue3::Object* const body = driver != nullptr ? player::Mesh(driver) : nullptr;
    std::optional<engine::skeleton::RefSkeleton> const skeleton = body != nullptr ? engine::skeleton::ReadRefSkeleton(body) : std::nullopt;
    int head = -1;
    int wrist[2] = {-1, -1};
    if (skeleton) {
        head = BoneNamed(*skeleton, {"head"});
        wrist[gg::kLeft] = BoneNamed(*skeleton, {"leftwrist", "l_wrist", "l_hand", "lefthand"});
        wrist[gg::kRight] = BoneNamed(*skeleton, {"rightwrist", "r_wrist", "r_hand", "righthand"});
    }
    auto const headAt = BoneWorld(body, head);
    gSeat.fromPose = headAt.has_value();
    gSeat.handlesFrom.clear();
    for (int side : {gg::kLeft, gg::kRight}) {
        // The gun's own grip sockets first; else the authored wrists (moved into the palm); else the defaults.
        if (auto const socket = SocketWorld(gunMesh, side == gg::kLeft ? "Socket_LHand" : "Socket_RHand")) {
            gripWorld[static_cast<std::size_t>(side)] = *socket;
            if (auto const w = BoneWorld(body, wrist[side])) {
                gSeat.handlesFrom += std::format("{}{} socket, {:.1f} cm from the authored wrist", gSeat.handlesFrom.empty() ? "" : "; ",
                    side == gg::kLeft ? "Socket_LHand" : "Socket_RHand", std::hypot(w->x - socket->x, w->y - socket->y, w->z - socket->z) / upm * 100.0);
            } else {
                gSeat.handlesFrom += std::format("{}{} socket", gSeat.handlesFrom.empty() ? "" : "; ", side == gg::kLeft ? "Socket_LHand" : "Socket_RHand");
            }
            continue;
        }
        auto const at = BoneWorld(body, wrist[side]);
        if (at && skeleton) {
            gSeat.handlesFrom += std::format("{}the authored {} wrist", gSeat.handlesFrom.empty() ? "" : "; ", side == gg::kLeft ? "left" : "right");
            gg::Vec grip = *at;
            int const parent = wrist[side] < static_cast<int>(skeleton->parents.size()) ? skeleton->parents[static_cast<std::size_t>(wrist[side])] : -1;
            if (auto const fore = BoneWorld(body, parent)) {
                double const dx = at->x - fore->x, dy = at->y - fore->y, dz = at->z - fore->z;
                double const len = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (len > 1.0) {
                    double const k = kGripAlongForearmM * upm / len;
                    grip = {at->x + dx * k, at->y + dy * k, at->z + dz * k};
                }
            }
            gripWorld[static_cast<std::size_t>(side)] = grip;
        } else {
            gSeat.fromPose = false;
            gSeat.handlesFrom += std::format("{}the default {} grip", gSeat.handlesFrom.empty() ? "" : "; ", side == gg::kLeft ? "left" : "right");
            gSeat.handles[static_cast<std::size_t>(side)] = {-0.60 * upm, (side == gg::kLeft ? -0.22 : 0.22) * upm, -0.12 * upm};
        }
    }
    // The barrel's yaw now: from the grips' midpoint through the pivot (the grips stand behind the turn centre on every gun seen),
    // not the game's look-at target, which a level's possession can leave stale (the Rannoch chase's gun: its grips came out
    // beside the pivot in that frame). The pitch is the look-at's.
    double aimYaw = gameYaw;
    if (gripWorld[0] && gripWorld[1]) {
        double const mx = (gripWorld[0]->x + gripWorld[1]->x) * 0.5, my = (gripWorld[0]->y + gripWorld[1]->y) * 0.5;
        if (std::hypot(pivot.x - mx, pivot.y - my) > 5.0) aimYaw = std::atan2(pivot.y - my, pivot.x - mx) * 180.0 / kPi;
    }
    for (int side : {gg::kLeft, gg::kRight}) {
        if (auto const& w = gripWorld[static_cast<std::size_t>(side)]) {
            gSeat.handles[static_cast<std::size_t>(side)] = gg::ToLocal(pivot, aimYaw, aimPitch, *w);
        }
    }
    // The gun turned to its centre facing, level, as the seat is taken: the grips then stand in front of the player whatever
    // the game's camera aimed at (on the Rannoch shuttle its tight-aim camera had the barrel 100 degrees off, into the cabin).
    double const gameAimYaw = gameYaw;
    double const gameAimPitch = aimPitch;
    gg::Vec const l0 = gg::ToWorld(pivot, gunYaw, 0.0, gSeat.handles[0]);
    gg::Vec const r0 = gg::ToWorld(pivot, gunYaw, 0.0, gSeat.handles[1]);
    // The gunner's eyes: behind the grips along the barrel, facing it. Not his authored head: on the Rannoch shuttle's gun the
    // driver stood 10 m from the gun when it was manned (research/le3-mounted-guns.md section 8); the head is only compared.
    gg::Vec const grips{(l0.x + r0.x) * 0.5, (l0.y + r0.y) * 0.5, (l0.z + r0.z) * 0.5};
    double const fx = std::cos(gunYaw * kPi / 180.0), fy = std::sin(gunYaw * kPi / 180.0);
    gg::Vec const eye{grips.x - fx * kEyeBehindGripsM * upm, grips.y - fy * kEyeBehindGripsM * upm, grips.z};
    std::string const headNote = headAt ? std::format("; his authored head {:.0f} cm from there (flat)",
                                              std::hypot(headAt->x - eye.x, headAt->y - eye.y) / upm * 100.0)
                                        : std::string();
    // The floor under the gunner: Shepard's cylinder (based on the gun's Socket_Synch) when he stands there, else from the grips.
    auto const driverAt = driver != nullptr ? player::Location(driver) : std::nullopt;
    ue3::Object* const cylinder = driver != nullptr ? gCylinder.Read<ue3::Object*>(driver).value_or(nullptr) : nullptr;
    auto const height = cylinder != nullptr ? gCollisionHeight.Read<float>(cylinder) : std::nullopt;
    double floorZ = grips.z - kGripsOverFloorM * upm;
    std::string floorFrom = std::format("the grips less {:.2f} m", kGripsOverFloorM);
    if (driverAt && height && *height > 10.0f && *height < 300.0f) {
        double const z = driverAt->z - *height;
        double const flat = std::hypot(driverAt->x - eye.x, driverAt->y - eye.y) / upm;
        double const gripsOver = (grips.z - z) / upm;
        if (flat < kDriverNearM && gripsOver > 0.8 && gripsOver < 1.8) {
            floorZ = z;
            floorFrom = std::format("Shepard's cylinder (the grips {:.2f} m over it)", gripsOver);
        } else {
            floorFrom += std::format(" (Shepard stands {:.1f} m away, his floor {:.2f} m under the grips)", flat, gripsOver);
        }
    }
    double eyeHeightM = 1.65;
    std::string heightFrom = "a default 1.65 m (no floor sample)";
    if (link.floor && link.floor->valid && link.floor->eyeHeight > 0.8f && link.floor->eyeHeight < 2.3f) {
        eyeHeightM = link.floor->eyeHeight;
        heightFrom = std::format("the headset ({})", vr::floor::Name(link.floor->source));
    }
    // The head's turn and translation in the renderer's view now (the head look and lean it builds on the camera).
    engine::TrackingFrame const frame = engine::FromCameraView({}, {}, {view.lookPitch, view.lookYaw, 0},
        {view.offsetForward, view.offsetRight, view.offsetUp}, view.head, upm);
    engine::UnrealVector const headForward = engine::OrientationToWorld(frame, view.head.orientation).forward;
    gg::SeatInput in;
    in.eye = eye;
    in.floorZ = floorZ;
    in.eyeHeightM = eyeHeightM;
    in.unitsPerMeter = upm;
    in.headYawDeg = std::atan2(headForward.y, headForward.x) * 180.0 / kPi;
    in.headOffset = {view.offsetForward, view.offsetRight, view.offsetUp};
    in.gunYawDeg = gunYaw;
    in.gunLocation = pivot;  // the seat kept about the gun's turn centre: a banking base barely moves it there
    in.faceYawDeg = gunYaw;  // the view faces the gun's centre
    gSeat.seat = gg::PlaceSeat(in);
    gSeat.eye = eye;
    gSeat.floorZ = floorZ;
    gSeat.eyeHeightM = eyeHeightM;
    gSeat.eyeHeightFrom = heightFrom;
    if (link.floor) {
        gSeat.haveRecenters = true;
        gSeat.recenters = link.floor->recenters;
    }
    gSeat.phase = SeatState::Phase::Placed;
    ++gSeat.placements;
    gGrips.Reset();
    gGrips.Seed(0.0, 0.0);
    gg::Vec const l = l0;
    gg::Vec const r = r0;
    log::Info("mounted gun: first person at {} ({}): the gunner's eyes at {:.0f} {:.0f}, {:.0f} cm behind the grips{}, {:.2f} m over the floor ({}; the floor "
              "from {}); the head turned {:.0f} deg in the view, the view faces the barrel's {:.0f} (the gun's facing {:.0f}); the pivot {} at {:.0f} {:.0f} {:.0f}, the "
              "grips {} at ({:.0f} {:.0f} {:.0f}) and ({:.0f} {:.0f} {:.0f}), {:.0f} and {:.0f} cm from the pivot; the game's aim was yaw {:+.1f} "
              "pitch {:+.1f}, the barrel {:+.1f} (from the grips) from the gun's facing (the gun turned to its facing)",
        gGunName, why, eye.x, eye.y, kEyeBehindGripsM * 100.0, headNote, eyeHeightM, heightFrom, floorFrom, in.headYawDeg,
        gunYaw, gunYaw, gSeat.pivotName.empty() ? std::string("(the gun's origin)") : gSeat.pivotName, pivot.x, pivot.y, pivot.z,
        "(" + gSeat.handlesFrom + ")", l.x, l.y, l.z, r.x, r.y, r.z,
        std::hypot(gSeat.handles[0].x, gSeat.handles[0].y, gSeat.handles[0].z), std::hypot(gSeat.handles[1].x, gSeat.handles[1].y, gSeat.handles[1].z),
        gg::Wrap(gameAimYaw - gunYaw), gameAimPitch, gg::Wrap(aimYaw - gunYaw));
    return true;
}

// The enter animation settles: the authored wrists still for kStillS after kSettleMinS (or kSettleMaxS).
void StepSettle(ue3::Object* gun, ue3::Object* driver, Link const& link, double dt) {
    gSeat.settleS += dt;
    ue3::Object* const body = driver != nullptr ? player::Mesh(driver) : nullptr;
    auto const skeleton = body != nullptr ? engine::skeleton::ReadRefSkeleton(body) : std::nullopt;
    bool still = false;
    if (skeleton) {
        int const w0 = BoneNamed(*skeleton, {"leftwrist", "l_wrist", "l_hand", "lefthand"});
        int const w1 = BoneNamed(*skeleton, {"rightwrist", "r_wrist", "r_hand", "righthand"});
        auto const a = BoneWorld(body, w0);
        auto const b = BoneWorld(body, w1);
        if (a && b) {
            double move = 1e9;
            if (gSeat.havePrev) {
                move = std::max(std::hypot(a->x - gSeat.prevWrist[0].x, a->y - gSeat.prevWrist[0].y, a->z - gSeat.prevWrist[0].z),
                    std::hypot(b->x - gSeat.prevWrist[1].x, b->y - gSeat.prevWrist[1].y, b->z - gSeat.prevWrist[1].z));
            }
            gSeat.prevWrist = {*a, *b};
            gSeat.havePrev = true;
            gSeat.stillS = move < kStillUnits ? gSeat.stillS + dt : 0.0;
            still = gSeat.stillS >= kStillS;
        }
    }
    if ((gSeat.settleS >= kSettleMinS && still) || gSeat.settleS >= kSettleMaxS) {
        PlaceSeat(gun, driver, link, still ? "the enter animation settled" : "the enter animation's time");
    }
}

// The camera update (post): the view at the gun. CameraCache.POV is what the renderer builds both eyes on (the head look and
// lean on top), what GetPlayerViewPoint answers (the shot's start) and what view_anchor maps the hands through.
void OnUpdateCamera(ue3::Object* camera, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    if (!gFp || player::CameraOwner(camera) != player::Controller()) return;
    ue3::Object* const gun = gGun.Live();
    auto const rot = gun != nullptr ? player::Rotation(gun) : std::nullopt;
    std::optional<gg::Vec> pivot = BoneWorld(gSeat.gunMesh.Live(), gSeat.pivotBone);
    if (!pivot && gun != nullptr) {
        if (auto const at = player::Location(gun)) pivot = V(*at);  // no pivot bone found: the gun's origin, as the seat was placed
    }
    auto const pov = player::CameraPov(camera);
    if (!pivot || !rot || !pov || pov->location == nullptr || pov->rotation == nullptr) return;
    gg::Camera const cam = gg::SeatCamera(gSeat.seat, *pivot, rot->yaw * kDegPerUnit);
    *pov->location = {static_cast<float>(cam.location.x), static_cast<float>(cam.location.y), static_cast<float>(cam.location.z)};
    *pov->rotation = {0, static_cast<std::int32_t>(std::lround(cam.yawDeg / kDegPerUnit)), 0};
    write_journal::Wrote("MountedGun.povLocation", pov->location, sizeof(ue3::Vector));
    write_journal::Wrote("MountedGun.povRotation", pov->rotation, sizeof(ue3::Rotator));
    ++gPovWrites;
}

// The grips this tick: the hands (in the world through the seat's view) on the handles, the gun's aim, the barrel's ray.
void StepGrips(ue3::Object* gun, Link const& link, double dt, std::optional<engine::TrackingFrame> const& frame) {
    ue3::Object* const gunMesh = gSeat.gunMesh.Live();
    auto const gunAt = player::Location(gun);
    auto const gunRot = player::Rotation(gun);
    if (!gunAt || !gunRot) return;
    double const gunYaw = gunRot->yaw * kDegPerUnit;
    gg::Vec pivot = V(*gunAt);
    if (auto const p = BoneWorld(gunMesh, gSeat.pivotBone)) pivot = *p;
    gg::Settings settings;
    settings.grabRadiusM = gSettings.grabRadiusM;
    settings.slewDegS = gSettings.slewDegS;
    settings.eitherHandFires = gSettings.eitherHandFires;
    settings.yawClampDeg = std::max(0.0f, gYawClamp.Read<float>(gun).value_or(0.0f));
    float const maxPitch = gMaxPitchAngle.Read<float>(gun).value_or(0.0f);
    if (maxPitch > 1.0f && maxPitch < 89.0f) settings.pitchUpDeg = settings.pitchDownDeg = maxPitch;
    gg::Input in;
    in.deltaSeconds = dt;
    in.active = !link.mainMenuOpen;  // a frame lost for a moment (a hitch) is the hands untracked: the grip's grace, not a let-go
    in.unitsPerMeter = frame ? frame->unitsPerMeter : engine::kUnitsPerMeter;
    in.pivot = pivot;
    in.baseYawDeg = gunYaw;
    in.handles = gSeat.handles;
    vr::controllers::State const controllers = vr::controllers::Latest();
    if (frame && controllers.active) {
        vr::controllers::Hand const* const hands[2] = {&controllers.left, &controllers.right};
        for (int side : {gg::kLeft, gg::kRight}) {
            vr::controllers::Hand const& h = *hands[side];
            gg::Hand& hand = in.hands[static_cast<std::size_t>(side)];
            hand.tracked = h.gripValid;
            hand.grip = V(engine::ToWorld(*frame, h.grip.position));
            hand.squeeze = h.squeeze;
            hand.trigger = h.trigger;
        }
    }
    gg::Output const out = gGrips.Step(in, settings);
    gGripOut = out;
    char const* const sideNames[2] = {"left", "right"};
    for (int side : {gg::kLeft, gg::kRight}) {
        switch (out.events[static_cast<std::size_t>(side)]) {
        case gg::Event::Near: Haptic(side, 0.015f, 0.15f); break;
        case gg::Event::Grabbed:
            Haptic(side, 0.05f, 0.6f);
            ++gGripCounts.grabs;
            log::Info("mounted gun: the {} hand took the {} grip (the gun at yaw {:+.1f} pitch {:+.1f})", sideNames[side],
                sideNames[out.holds[static_cast<std::size_t>(side)] == gg::kLeft ? 0 : 1], out.yawDeg, out.pitchDeg);
            break;
        case gg::Event::Released:
            Haptic(side, 0.02f, 0.25f);
            ++gGripCounts.releases;
            log::Info("mounted gun: the {} hand let go (the gun stays at yaw {:+.1f} pitch {:+.1f})", sideNames[side], out.yawDeg, out.pitchDeg);
            break;
        case gg::Event::None: break;
        }
    }
    if (out.held) {
        ++gGripCounts.heldTicks;
        gGripCounts.yawMin = std::min(gGripCounts.yawMin, out.yawDeg);
        gGripCounts.yawMax = std::max(gGripCounts.yawMax, out.yawDeg);
        gGripCounts.pitchMin = std::min(gGripCounts.pitchMin, out.pitchDeg);
        gGripCounts.pitchMax = std::max(gGripCounts.pitchMax, out.pitchDeg);
    }
    gGripFire = out.fire;
    gGripCounts.fireTicks += out.fire ? 1u : 0u;
    // Each shot (game/hand_aim's GetAdjustedAimFor asked ShotRotation): a pulse in the holding hands and a kick of the model.
    if (gShotsTotal != gShotsSeen) {
        gShotsSeen = gShotsTotal;
        gKickDeg = std::min(4.0, gKickDeg + gSettings.kickDeg);
        for (int side : {gg::kLeft, gg::kRight}) {
            if (out.holds[static_cast<std::size_t>(side)] >= 0) Haptic(side, 0.04f, 0.55f);
        }
    }
    gKickDeg *= std::exp(-dt / 0.08);
    // The barrel's aim: traced from the pivot, the shots' and the model's point.
    Aim aim;
    aim.origin = U(pivot);
    aim.direction = U(gg::Forward(gunYaw + out.yawDeg, out.pitchDeg));
    if (frame) {
        aim.trackValid = true;
        aim.trackOrigin = engine::ToTracking(*frame, aim.origin);
        aim.trackDirection = engine::DirectionToTracking(*frame, aim.direction);
    }
    TraceAim(gun, gDriver.Read<ue3::Object*>(gun).value_or(nullptr), aim, static_cast<double>(gSettings.aimRangeM) * engine::kUnitsPerMeter);
    aim.valid = true;
    aim.atMs = GetTickCount64();
    gAim = aim;
    ++gCounts.aims;
}

engine::UnrealVector KickedTarget() {
    if (gAimer != gs::Aimer::Grips || gKickDeg < 0.01) {
        return gAim.target;
    }
    double const dx = gAim.target.x - gAim.origin.x, dy = gAim.target.y - gAim.origin.y, dz = gAim.target.z - gAim.origin.z;
    double const distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    double const flat = std::hypot(dx, dy);
    if (distance < 1.0 || flat < 1.0) {
        return gAim.target;
    }
    gg::Vec const at = gg::ToWorld(V(gAim.origin), std::atan2(dy, dx) * 180.0 / kPi, std::atan2(dz, flat) * 180.0 / kPi + gKickDeg,
        {distance, 0.0, 0.0});
    return U(at);
}

void StepFire(ue3::Object* controller) {
    ULONGLONG const now = GetTickCount64();
    bool const test = gFireUntil != 0 && now < gFireUntil;
    if (!test) gFireUntil = 0;
    // The console's test fire, or a holding hand's trigger on the grips (the pad's own RT reaches the game as always).
    bool const want = gSeated && (test || gGripFire);
    if (want == gFireHeld) {
        return;
    }
    if (std::uint8_t* const fire = gFire.In<std::uint8_t>(controller)) {
        *fire = want ? 1 : 0;
        write_journal::Wrote("MountedGun.bFire", fire);
    }
    gFireHeld = want;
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
        if (ue3::Function* const update = gUpdateCamera.Get()) {
            engine::process_event::AddPostHandler(update, &OnUpdateCamera);  // the view at the gun (inert unless seated in first person)
        }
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
    gHaptic = link.haptic;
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
            log::Info("mounted gun: the player left {} (game mode {}){}", gGunName, mode.value_or(255),
                gSeat.placements > 0 ? std::format("; first person there: {} camera writes, {} grabs", gPovWrites, gGripCounts.grabs) : std::string());
            gGun = ue3::Kept();
        }
        gSeated = seated;
        gMotion.Reset();
        gHavePrevious = false;
        gAim = Aim{};
        gSeat = SeatState{};
        gSeat.phase = seated ? SeatState::Phase::Settling : SeatState::Phase::None;
        gGrips.Reset();
        gGripOut = gg::Output{};
        gGripFire = false;
        gKickDeg = 0.0;
        gShotsSeen = gShotsTotal;
    }
    // First person at the gun: the seat taken once the enter animation settled, placed again after a recenter.
    ue3::Object* const driver = seated ? gDriver.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    if (seated && gSettings.firstPerson) {
        if (gSeat.phase == SeatState::Phase::Settling) {
            StepSettle(pawn, driver, link, deltaSeconds);
        } else if (gSeat.phase == SeatState::Phase::Placed && link.floor && gSeat.haveRecenters && link.floor->recenters != gSeat.recenters) {
            PlaceSeat(pawn, driver, link, "a recenter");
        }
    }
    bool const fp = seated && gSettings.firstPerson && gSeat.phase == SeatState::Phase::Placed;
    if (fp != gFp) {
        log::Info("mounted gun: {}", fp ? "the view stands at the gun (first person)" : "the view is the game's gun camera again");
    }
    gFp = fp;
    SetBodyHidden(driver, fp && gSettings.hideBody);
    if (!(seated && gSettings.grips && fp)) {
        gGripFire = false;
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
    in.grips = gFp && gSettings.grips && !gTestAim.on;  // the console's test aim stands in for a ray (handAim's test)
    in.handAim = gSettings.handAim || gTestAim.on;
    in.headTrackedView = frame.has_value() || gTestAim.on;
    in.mainMenuOpen = link.mainMenuOpen;
    in.controllerTracked = gTestAim.on || (controllers.active && controllers.right.aimValid);
    in.anchor = gTestAim.on || frame.has_value();
    gs::Aimer const aimer = gs::Decide(in);
    LogAimer(aimer);
    if (aimer == gs::Aimer::Grips) {
        StepGrips(pawn, link, deltaSeconds, frame);
        return;
    }
    gGripOut = gg::Output{};
    gGripFire = false;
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

bool FirstPerson() {
    return gFp;
}

Motion CurrentMotion() {
    return gMotionNow;
}

bool ShotRotation(ue3::Rotator const& game, ue3::Rotator& out) {
    if (!gSeated || !Aiming() || !gAim.valid || GetTickCount64() - gAim.atMs > kAimFreshMs) {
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
            gAimer == gs::Aimer::Grips ? "grips (the barrel)" : gAim.test ? "console's test aim" : "right controller", game.pitch, game.yaw, out.pitch, out.yaw,
            gAim.hit ? gAim.what : std::string("the ray's end"),
            std::hypot(gAim.target.x - start.x, gAim.target.y - start.y, gAim.target.z - start.z) / engine::kUnitsPerMeter);
    }
    return true;
}

std::optional<vr::aim_ray::Ray> AimRay() {
    if (!gSeated || !Aiming() || !gAim.valid || !gAim.trackValid || GetTickCount64() - gAim.atMs > kAimFreshMs) {
        return std::nullopt;
    }
    vr::aim_ray::Ray ray;
    ray.valid = true;
    ray.origin = gAim.trackOrigin;
    ray.direction = gAim.trackDirection;
    return ray;
}

std::string FirstPersonJson();

std::string StatusJson() {
    std::string base = std::format("{{\"seated\":{},\"gun\":\"{}\",\"movingBase\":{},\"base\":\"{}\",\"aimer\":\"{}\",\"handAim\":{},\"vignette\":{},"
                       "\"testAim\":{},\"aim\":{{\"valid\":{},\"hit\":{},\"what\":\"{}\",\"target\":[{:.0f},{:.0f},{:.0f}]}},"
                       "\"motion\":{{\"speed\":{:.1f},\"yawRate\":{:.1f},\"moving\":{},\"turning\":{}}},\"shots\":{},\"seats\":{}}}",
        gSeated ? "true" : "false", gGunName, gMovingBase ? "true" : "false", gBaseName, gs::Describe(gAimer), gSettings.handAim ? "true" : "false",
        gSettings.vignette ? "true" : "false", gTestAim.on ? "true" : "false", gAim.valid ? "true" : "false", gAim.hit ? "true" : "false", gAim.what,
        gAim.target.x, gAim.target.y, gAim.target.z, gMotionResult.speed, gMotionResult.yawRate, gMotionResult.moving ? "true" : "false",
        gMotionResult.turning ? "true" : "false", gShotsTotal, gSeatsTotal);
    base.pop_back();  // the closing brace: the first person's block goes in
    return base + "," + FirstPersonJson() + "}";
}

// The first person at the gun for the status and snapshots: the seat, the handles in the world and in tracking space (what a
// replay's `rat@`/`lat@` puts the hands at: tools/make-walk-recording.py), the grips' state.
std::string FirstPersonJson() {
    std::string handles;
    std::string tracking;
    std::optional<engine::TrackingFrame> const frame = view_anchor::SeatView();
    for (int h = 0; h < 2; ++h) {
        gg::Vec const w = gGripOut.handleWorld[static_cast<std::size_t>(h)];
        handles += std::format("{}[{:.1f},{:.1f},{:.1f}]", h == 0 ? "" : ",", w.x, w.y, w.z);
        if (frame) {
            XrVector3f const t = engine::ToTracking(*frame, U(w));
            tracking += std::format("{}[{:.3f},{:.3f},{:.3f}]", h == 0 ? "" : ",", t.x, t.y, t.z);
        }
    }
    char const* const phase = gSeat.phase == SeatState::Phase::Placed ? "placed" : gSeat.phase == SeatState::Phase::Settling ? "settling" : "none";
    return std::format("\"firstPerson\":{{\"on\":{},\"setting\":{},\"grips\":{},\"hideBody\":{},\"phase\":\"{}\",\"fromPose\":{},"
                       "\"pivot\":\"{}\",\"handlesFrom\":\"{}\",\"eye\":[{:.1f},{:.1f},{:.1f}],\"floorZ\":{:.1f},\"eyeHeightM\":{:.3f},\"eyeHeightFrom\":\"{}\","
                       "\"cameraWrites\":{},\"bodyHidden\":{},\"handlesLocal\":[[{:.1f},{:.1f},{:.1f}],[{:.1f},{:.1f},{:.1f}]],"
                       "\"handlesWorld\":[{}],\"handlesTracking\":[{}],\"yaw\":{:.2f},\"pitch\":{:.2f},\"targetYaw\":{:.2f},"
                       "\"targetPitch\":{:.2f},\"holds\":[{},{}],\"near\":[{},{}],\"fire\":{},\"kickDeg\":{:.2f},\"grabs\":{},\"releases\":{}}}",
        gFp ? "true" : "false", gSettings.firstPerson ? "true" : "false", gSettings.grips ? "true" : "false", gSettings.hideBody ? "true" : "false",
        phase, gSeat.fromPose ? "true" : "false", gSeat.pivotName, gSeat.handlesFrom, gSeat.eye.x, gSeat.eye.y, gSeat.eye.z, gSeat.floorZ, gSeat.eyeHeightM,
        gSeat.eyeHeightFrom, gPovWrites, gHiddenParts.size(), gSeat.handles[0].x, gSeat.handles[0].y, gSeat.handles[0].z, gSeat.handles[1].x,
        gSeat.handles[1].y, gSeat.handles[1].z, handles, tracking, gGripOut.yawDeg, gGripOut.pitchDeg, gGripOut.targetYawDeg,
        gGripOut.targetPitchDeg, gGripOut.holds[0], gGripOut.holds[1], gGripOut.atHandle[0] ? "true" : "false", gGripOut.atHandle[1] ? "true" : "false",
        gGripOut.fire ? "true" : "false", gKickDeg, gGripCounts.grabs, gGripCounts.releases);
}

void LogStats() {
    if (gCounts.seatedTicks == 0) {
        return;
    }
    log::Info("    mounted gun: {} ticks manning {}{}; {}; aims {} (hits {}), shots redirected {}, gun model aimed {} times; base moving {} "
              "ticks, turning {} (speed {:.0f} u/s, yaw rate {:.1f} deg/s)",
        gCounts.seatedTicks, gGunName, gMovingBase ? " (a moving base)" : "", gs::Describe(gAimer), gCounts.aims, gCounts.hits, gCounts.shots,
        gCounts.gunWrites, gCounts.movingTicks, gCounts.turningTicks, gMotionResult.speed, gMotionResult.yawRate);
    if (gFp) {
        log::Info("    mounted gun: first person: {} camera writes; the grips held {} ticks (yaw {:+.1f}..{:+.1f}, pitch {:+.1f}..{:+.1f}), {} "
                  "grabs, {} let-gos, the trigger on a grip {} ticks; Shepard's meshes hidden {}",
            gPovWrites, gGripCounts.heldTicks, gGripCounts.heldTicks ? gGripCounts.yawMin : 0.0, gGripCounts.heldTicks ? gGripCounts.yawMax : 0.0,
            gGripCounts.heldTicks ? gGripCounts.pitchMin : 0.0, gGripCounts.heldTicks ? gGripCounts.pitchMax : 0.0, gGripCounts.grabs,
            gGripCounts.releases, gGripCounts.fireTicks, gHiddenParts.size());
    }
    gGripCounts.heldTicks = gGripCounts.fireTicks = 0;
    gGripCounts.yawMin = gGripCounts.pitchMin = 1e9;
    gGripCounts.yawMax = gGripCounts.pitchMax = -1e9;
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
    SetBodyHidden(nullptr, false);  // Shepard shown again (the mod goes; the game's camera is its own again with the handler gone)
    gFp = false;
    gSeat = SeatState{};
    gGrips.Reset();
    gGripOut = gg::Output{};
    gGripFire = false;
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
    if (verb == "fp" || verb == "grips") {
        std::string value;
        words >> value;
        std::optional<bool>& override = verb == "fp" ? gFpOverride : gGripsOverride;
        if (value == "on") override = true;
        else if (value == "off") override = false;
        else override.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("mevr mountgun {}: {}", verb, verb == "fp" ? (gSettings.firstPerson ? "on" : "off") : (gSettings.grips ? "on" : "off"));
    }
    if (verb == "seat") {
        if (!gSeated) return "mevr mountgun seat: the player mans no gun";
        gSeat.phase = SeatState::Phase::Settling;
        gSeat.settleS = kSettleMaxS;  // placed on the next tick from the pose as it stands
        return "mevr mountgun seat: the seat is taken again on the next tick";
    }
    if (verb == "swing") {
        std::string a, b;
        words >> a >> b;
        auto const yaw = ini::Number(a);
        if (!yaw) return "usage: mevr mountgun swing <yawDeg> [pitchDeg] (the gun's aim from its facing, as if the hands had swung it)";
        gGrips.Seed(*yaw, ini::Number(b).value_or(0.0));
        return std::format("mevr mountgun swing: the gun's aim set to yaw {:+.1f} pitch {:+.1f} from its facing", gGrips.Yaw(), gGrips.Pitch());
    }
    if (verb == "bones") {
        return gBonesText.empty() ? std::string("mevr mountgun bones: no seat taken yet") : gBonesText;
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
           "aim off | fire <seconds> | hand on|off|auto | vignette on|off|auto | fp on|off|auto | grips on|off|auto | seat | swing <yawDeg> "
           "[pitchDeg] | bones]";
}

} // namespace mevr::game::mounted_gun

#endif // MEVR_GAME_LE3
