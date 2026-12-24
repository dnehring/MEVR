// SPDX-License-Identifier: MIT
// ME3 only (the class exists there alone): ME1 and ME2 compile nothing of it, and nothing of theirs calls it.
#include "game/MountedGun.hpp"

#if defined(MEVR_GAME_LE3)

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/BodySlots.hpp"
#include "core/ik/HandleHold.hpp"
#include "core/vr/Comfort.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/GunGrips.hpp"
#include "core/vr/GunSeat.hpp"
#include "core/vr/HostView.hpp"
#include "engine/Engine.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/CallFunction.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/Fingers.hpp"
#include "game/HeadTracking.hpp"
#include "game/Player.hpp"
#include "game/ViewAnchor.hpp"
#include "core/vr/SettingsFile.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <format>
#include <sstream>
#include <string>
#include <utility>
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
ue3::FieldRef gHardAttach{"Engine.Actor", "bHardAttach", ue3::kEveryGame};  // section 15: a gun on a moving base keeps the player
ue3::FieldRef gActorStatic{"Engine.Actor", "bStatic", ue3::kEveryGame};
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
// Walk up and grip (section 12): the hand-back turns the controller and the pawn to the held view's facing.
ue3::FieldRef gActorRotation{"Engine.Actor", "Rotation", ue3::kEveryGame};
ue3::FunctionRef gSetRotation{"Engine.Actor.SetRotation", ue3::kEveryGame};
// The body never leaves (section 13): the driver's AnimTree's 'Driving' blend (SFXVehicle_MountedGun.DriverEnter sets it to 1:
// the authored gunner pose) put back to the on-foot tree, and his base (DriverEnter's SetBase on the gun mesh's Socket_Synch)
// moved to the gun actor itself so the gun's turn doesn't carry him.
ue3::FieldRef gBlendChildren{"Engine.AnimNodeBlendBase", "Children", ue3::kEveryGame};
ue3::FieldRef gBlendChildAnim{gBlendChildren, "Anim"};
ue3::FieldRef gNodeName{"Engine.AnimNode", "NodeName", ue3::kEveryGame};
ue3::ClassRef gAnimNodeBlendBase{"Engine.AnimNodeBlendBase", ue3::kEveryGame};
ue3::ClassRef gAnimNodeBlend{"Engine.AnimNodeBlend", ue3::kEveryGame};
ue3::FieldRef gChild2Weight{"Engine.AnimNodeBlend", "Child2Weight", ue3::kEveryGame};
ue3::FieldRef gChild2WeightTarget{"Engine.AnimNodeBlend", "Child2WeightTarget", ue3::kEveryGame};
ue3::FunctionRef gSetBlendTarget{"Engine.AnimNodeBlend.SetBlendTarget", ue3::kEveryGame};
ue3::FieldRef gBaseSkelComponent{"Engine.Actor", "BaseSkelComponent", ue3::kEveryGame};
ue3::FieldRef gBaseBoneName{"Engine.Actor", "BaseBoneName", ue3::kEveryGame};
ue3::FunctionRef gSetBase{"Engine.Actor.SetBase", ue3::kEveryGame};
// The exit's animation: SFXVehicle_MountedGun.PlaceExitingDriver (inside Vehicle.DriverLeave, every exit, forced or not) starts the
// driver's custom action 14 (SFXCustomAction_ExitMountedGun: a body stance with root motion that carried Shepard 1.75 m in its
// first frame); with the body kept it is ended in the same call (BioPawn.TerminateCurrentCustomAction, its InterruptCustomAction).
ue3::FunctionRef gPlaceExitingDriver{"SFXGame.SFXVehicle_MountedGun.PlaceExitingDriver", ue3::kEveryGame};
ue3::FunctionRef gTerminateCustomAction{"SFXGame.BioPawn.TerminateCurrentCustomAction", ue3::kEveryGame};
ue3::FieldRef gCurrentCustomAction{"SFXGame.BioPawn", "CurrentCustomAction", ue3::kEveryGame};
// `mevr mountgun sockets`: whether the gun's mesh is drawn (its skeleton is only posed while it is).
ue3::FieldRef gMeshLastRender{"Engine.PrimitiveComponent", "LastRenderTime", ue3::kEveryGame};
ue3::FieldRef gWorldTime{"Engine.WorldInfo", "TimeSeconds", ue3::kEveryGame};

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
    // Walk up and grip (section 12; the owner, 2026-11-25: "walk up to the turret and grip it with both hands and can
    // immediately use it"): on foot, both hands squeezed at an unmanned gun's two grips man it at once, the view staying
    // where the head is; both let go for releaseLeaveS leaves it (where the gun allows it), the player on foot where he stands.
    bool grabToMan = true;     // [MountedGun] grabToMan (needs firstPerson and grips)
    bool releaseLeaves = true; // [MountedGun] releaseLeaves: our reading of the direction, the owner to confirm
    float releaseLeaveS = 0.5f;
    // [MountedGun] grabRoute = drive (the default: SFXVehicle_MountedGun.TryToDrive, the last step of A's route: its
    // CanEnterVehicle, then DriverEnter; manned the same tick) | use (Used, A's whole route: the enter action's 0.86 s animation
    // first, unseen in first person, the view held meanwhile).
    bool grabByUse = false;
    // The body never leaves (section 13; the owner, 2026-11-25: "it behaves as if my skeleton never left"): Shepard, the gun's
    // driver, posed as on foot while manned; the let-go shuts the turret down (no exit animation, no held view between).
    bool body = true;          // [MountedGun] body (0: the old rule, hideBody)
    float bodyApartM = 1.0f;   // [MountedGun] bodyApartM: a driver further from the eyes than this isn't posed (a script's possession)
    bool bodyRebase = true;    // [MountedGun] bodyRebase: the driver based on the gun actor, not its turning Socket_Synch
    bool drivingPose = false;  // [MountedGun] drivingPose: 1 keeps the game's 'Driving' blend (the authored gunner pose) under the pipeline
    // The owner's answers (section 14, 2026-11-25). 1: "hands behave like the Mako's controls": a hand on a grip is drawn closed on
    // it (core/ik/HandleHold, the Mako's mechanism), eased in and out over handleBlendS; its axis the grip socket's handleAxis
    // (x, y, z or none: the fist's middle only, the hand turned as the controller). 2: "walk up manually": A never walks Shepard
    // in VR on foot; within useReachM (flat, the eyes to the nearer grip) it mans the gun where he stands, further it is refused.
    bool handsOnHandles = true;  // [MountedGun] handsOnHandles
    float handleBlendS = 0.25f;  // [MountedGun] handleBlendS
    int handleAxis = 0;          // [MountedGun] handleAxis: the grip socket's x, the gun's down: upright handles held as the game's gunner does, thumb up (section 14.3); -1 none
    bool useFromAfar = false;    // [MountedGun] useFromAfar: 1 the game's old walk-to-gun
    float useReachM = 0.9f;      // [MountedGun] useReachM
};
Settings gSettings;
std::optional<bool> gHandlesOverride;   // `mevr mountgun handles on|off`
std::optional<bool> gAfarOverride;      // `mevr mountgun afar on|off`
std::optional<int> gAxisOverride;       // `mevr mountgun handleaxis x|y|z|none`
std::optional<bool> gBodyOverride;      // `mevr mountgun body on|off`
std::optional<bool> gHandOverride;      // `mevr mountgun hand on|off` (this session)
std::optional<bool> gVignetteOverride;  // `mevr mountgun vignette on|off`
std::optional<bool> gFpOverride;        // `mevr mountgun fp on|off`
std::optional<bool> gGripsOverride;     // `mevr mountgun grips on|off`
std::optional<bool> gGrabOverride;      // `mevr mountgun grab on|off`
std::string Lowered(std::string text);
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
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "grabToMan")) s.grabToMan = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "releaseLeaves")) s.releaseLeaves = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "releaseLeaveS")) s.releaseLeaveS = static_cast<float>(std::clamp(*v, 0.1, 5.0));
    if (auto const v = ini::Get(loaded.file, "MountedGun", "grabRoute")) s.grabByUse = Lowered(*v).find("drive") == std::string::npos;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "body")) s.body = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "bodyApartM")) s.bodyApartM = static_cast<float>(std::clamp(*v, 0.2, 5.0));
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "bodyRebase")) s.bodyRebase = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "drivingPose")) s.drivingPose = *v != 0.0;
    if (gBodyOverride) s.body = *gBodyOverride;
    if (gGrabOverride) s.grabToMan = *gGrabOverride;
    if (gHandOverride) s.handAim = *gHandOverride;
    if (gVignetteOverride) s.vignette = *gVignetteOverride;
    if (gFpOverride) s.firstPerson = *gFpOverride;
    if (gGripsOverride) s.grips = *gGripsOverride;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "handsOnHandles")) s.handsOnHandles = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "handleBlendS")) s.handleBlendS = static_cast<float>(std::clamp(*v, 0.0, 2.0));
    if (auto const v = ini::Get(loaded.file, "MountedGun", "handleAxis")) {
        std::string const a = Lowered(*v);
        s.handleAxis = a == "none" || a == "0" ? -1 : a == "x" ? 0 : a == "y" ? 1 : a == "z" ? 2 : s.handleAxis;
    }
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "useFromAfar")) s.useFromAfar = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "MountedGun", "useReachM")) s.useReachM = static_cast<float>(std::clamp(*v, 0.3, 10.0));
    if (gHandlesOverride) s.handsOnHandles = *gHandlesOverride;
    if (gAxisOverride) s.handleAxis = *gAxisOverride;
    if (gAfarOverride) s.useFromAfar = *gAfarOverride;
    std::string const answers = std::format("handsOnHandles {} (each hand on a grip closed on it as on the Mako's controls, eased in {:.2f} s; "
                                            "the grip's axis {}), useFromAfar {} (1: A walks Shepard to the gun; 0: within {:.2f} m of the grips "
                                            "it mans the gun where he stands, further refused); ",
        s.handsOnHandles ? 1 : 0, s.handleBlendS, s.handleAxis < 0 ? std::string("none") : std::format("the socket's {}", "xyz"[s.handleAxis]),
        s.useFromAfar ? 1 : 0, s.useReachM);
    std::string const text = answers + std::format("body {} (Shepard the player's body at the gun as on foot; apart {:.1f} m, rebase {}, the game's "
                                         "driving pose {}), "
                                         "grabToMan {} (both hands squeezed at an unmanned gun's grips on foot man it, the view where the "
                                         "head is; grabRoute {}), releaseLeaves {} (both let go {:.1f} s leaves it); "
                                         "firstPerson {} (the view at the gun's grips), grips {} (the hands on them swing it; grab within "
                                         "{:.2f} m, slew {:.0f} deg/s, {} fires), hideBody {}, kickDeg {:.1f}, haptics {}; handAim {} (the right "
                                         "controller's ray aims it, without the grips: a prototype, off by default), vignette {} (a moving "
                                         "gun's comfort vignette), aimRangeM {:.0f}, moveSpeed {:.0f}, turnRate {:.0f}",
        s.body ? 1 : 0, s.bodyApartM, s.bodyRebase ? 1 : 0, s.drivingPose ? 1 : 0,
        s.grabToMan ? 1 : 0, s.grabByUse ? "use (the gun's Used)" : "drive (TryToDrive)", s.releaseLeaves ? 1 : 0, s.releaseLeaveS,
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

// Section 15 (the owner, 2026-11-25: "for moving shuttle scenes we would expect to not be able to leave"): does this gun keep the
// player? Not allowed to leave, hard-attached to a base that isn't static (a shuttle, a matinee's InterpActor), or measured moving.
gg::Keep KeepOf(ue3::Object* gun) {
    gg::KeepInput in;
    in.allowedToLeave = gAllowedToLeave.ReadBool(gun).value_or(true);
    ue3::Object* const base = gBase.Read<ue3::Object*>(gun).value_or(nullptr);
    in.movableBase = base != nullptr && ue3::runtime::IsAlive(base) && gHardAttach.ReadBool(gun).value_or(false) &&
                     !gActorStatic.ReadBool(base).value_or(true);
    in.measuredMoving = gMovingBase;
    return gg::KeepsPlayer(in);
}

void NoteSeat(ue3::Object* gun, ue3::Object* controller) {
    ue3::Object* const base = gBase.Read<ue3::Object*>(gun).value_or(nullptr);
    gMovingBase = false;  // set once the gun is measured moving (a hard-attached gun on a matinee or a stunt actor)
    gBaseName = base != nullptr ? ue3::runtime::FullName(base) : std::string("none");
    ue3::Object* const driver = gDriver.Read<ue3::Object*>(gun).value_or(nullptr);
    auto const at = player::Location(gun);
    log::Info("mounted gun: the player mans {} (base {}, hard-attached {}, allowed to leave {}: {}, forced tight aim {}, driver {}, at {:.0f} "
              "{:.0f} {:.0f}; game mode {}, the controller's pawn is the gun, Shepard its driver)",
        gGunName, gBaseName, gHardAttach.ReadBool(gun).value_or(false) ? 1 : 0, gAllowedToLeave.ReadBool(gun).value_or(true) ? 1 : 0,
        gg::Describe(KeepOf(gun)),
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
    // Walk up and grip (section 12): the seat is the on-foot view held where the head was at the grab, kept about the gun
    // actor's place (not the pivot bone, which the shield's turn can carry), no settle wait, the hands adopted on the grips.
    bool walkUp = false;
    bool anchorActor = false;
    int yawBone = -1;  // the bone the gun yaws about (oSkelControlShield's: Shield on every gun seen), -1: the pivot
    std::string yawName;
};
SeatState gSeat;
// The walk-up grab's hands, adopted on the grips at the gun's first grip step (section 12).
struct Adopt {
    bool pending = false;
    std::array<int, 2> handleOf{-1, -1};
} gAdopt;
gg::LeaveTimer gLeave;
ULONGLONG gLeaveAskedMs = 0;
bool gShutDown = false;  // the let-go shut the turret down (section 13): its hand-back needs no exit animation's wait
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
Link gLink;  // this tick's (the grab's gun body reads the floor sample)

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

// A socket's place and turn in the world (the turn: its bone's, then the socket's own relative rotation, then the mesh's).
struct SocketPose {
    gg::Vec at;
    ik::Quat rotation;
    int bone = -1;
};
std::optional<SocketPose> SocketFrame(ue3::Object* mesh, char const* name) {
    if (mesh == nullptr) return std::nullopt;
    for (auto const& socket : engine::skeleton::Sockets(mesh)) {
        ue3::Name n;
        std::memcpy(&n, &socket.name, sizeof n);
        if (Lowered(ue3::runtime::NameText(n)) != Lowered(name)) continue;
        std::span<engine::skeleton::BoneAtom> const pose = engine::skeleton::SpaceBases(mesh);
        int const bone = socket.socket.bone;
        if (bone < 0 || bone >= static_cast<int>(pose.size())) return std::nullopt;
        ik::Transform const b = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(bone)]);
        ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
        auto const meshTurn = ik::RotationOf(toWorld, 0.05);
        if (!meshTurn) return std::nullopt;
        ik::Vec3 const world = ik::TransformPoint(toWorld, b.translation + ik::Rotate(b.rotation, socket.socket.relative.translation));
        return SocketPose{{world.x, world.y, world.z}, ik::Normalize(*meshTurn * b.rotation * socket.socket.relative.rotation), bone};
    }
    return std::nullopt;
}
char const* HandleSocket(int handle) {
    return handle == gg::kLeft ? "Socket_LHand" : "Socket_RHand";
}

// The bone oSkelControlGun turns (the gun mesh's AnimTree: the SkelControlLists entry whose chain holds it): the pivot. With
// `field` oSkelControlShield: the bone the gun yaws about (the Gun bone orbits it, section 12).
int FindPivotBone(ue3::Object* gun, ue3::Object* mesh, std::string& name, ue3::FieldRef& field = gGunControl) {
    ue3::Object* const control = field.Read<ue3::Object*>(gun).value_or(nullptr);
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

// The view handed back on foot after a seat (section 12; the hand-back), declared here for the body's step.
gg::HandBack gHandBack;
struct BackState {
    ue3::Kept pawn;
    gg::Camera held;
    gs::Vec prev;
    bool havePrev = false;
    std::string gun;
    ULONGLONG startMs = 0;
    unsigned places = 0;
    double lastOffCm = -1.0;
} gBack;

// ---- The body never leaves (research/le3-mounted-guns.md section 13) ------------------------------------------------------
// While a gun is manned in first person the body pipeline (game/ArmIk through view_anchor's gun body) poses Shepard, the gun's
// driver, as on foot; here only what the game's DriverEnter changed on him is undone for that: his AnimTree's 'Driving' blend
// (the authored gunner pose) back at the on-foot tree, his base (the gun mesh's Socket_Synch) moved to the gun actor itself.

struct BodyState {
    gg::BodyDecision decision;
    bool logged = false;
    gg::BodyWhy loggedWhy = gg::BodyWhy::NotSeated;
    ue3::Kept driver;                // posed this tick
    ue3::Kept mesh;                  // the mesh whose 'Driving' blends are listed
    std::vector<ue3::Kept> driving;
    bool drivingSet = false;         // a 'Driving' blend moved to the on-foot tree by us (put back if we let go while manned)
    unsigned drivingSets = 0;
    ue3::Kept rebasedOn;             // the gun the driver was looked at for a rebase this seat
    double driverFromEyesM = -1.0;
    vr::host_view::State footView;   // the last on-foot host view with the floor locked: the gun body's floor reference
    bool haveFootView = false;
    unsigned long long posedTicks = 0;
    unsigned exitsEnded = 0;
    bool byGrab = false;  // Man() posed him this tick (the gun just manned by the grab; the seat is taken next tick)
};
BodyState gBody;

// Every AnimNodeBlend named `want` (lowercase) in the mesh's AnimTree (the tree walked through AnimNodeBlendBase.Children).
std::vector<ue3::Kept> FindNamedBlends(ue3::Object* mesh, std::string const& want) {
    std::vector<ue3::Kept> out;
    ue3::Object* const tree = mesh != nullptr ? gAnimations.Read<ue3::Object*>(mesh).value_or(nullptr) : nullptr;
    if (tree == nullptr) return out;
    std::vector<ue3::Object*> stack{tree};
    std::vector<ue3::Object*> seen;
    while (!stack.empty() && seen.size() < 2048) {
        ue3::Object* const node = stack.back();
        stack.pop_back();
        if (node == nullptr || !ue3::runtime::IsAlive(node) || std::find(seen.begin(), seen.end(), node) != seen.end()) continue;
        seen.push_back(node);
        if (ue3::IsA(node, gAnimNodeBlend)) {
            if (auto const name = gNodeName.Read<ue3::Name>(node); name && Lowered(ue3::runtime::NameText(*name)) == want) out.emplace_back(node);
        }
        if (!ue3::IsA(node, gAnimNodeBlendBase)) continue;
        auto const children = gBlendChildren.ElementsOf(node);
        if (!children) continue;
        for (std::int32_t i = 0; i < children->count && i < 64; ++i) {
            stack.push_back(gBlendChildAnim.Read<ue3::Object*>(children->At(i)).value_or(nullptr));
        }
    }
    return out;
}

bool SetBlend(ue3::Object* node, float target) {
    ue3::Function* const fn = gSetBlendTarget.Get();
    if (fn == nullptr || node == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.Valid() && p.Set("BlendTarget", target) && p.Set("BlendTime", 0.0f) && ue3::runtime::Call(node, fn, p);
}

// The driver's 'Driving' blend at the on-foot tree (0) whenever the game has it anywhere else (DriverEnter sets it to 1).
void HoldDriving(ue3::Object* driver) {
    if (gSettings.drivingPose) return;
    ue3::Object* const mesh = player::Mesh(driver);
    if (mesh == nullptr) return;
    if (gBody.mesh.Live() != mesh) {
        gBody.mesh = ue3::Kept(mesh);
        gBody.driving = FindNamedBlends(mesh, "driving");
        log::Info("mounted gun: body: {} 'Driving' blend{} in {}'s AnimTree (DriverEnter's authored gunner pose): kept at the on-foot tree",
            gBody.driving.size(), gBody.driving.size() == 1 ? "" : "s", ue3::runtime::FullName(driver));
    }
    for (ue3::Kept const& kept : gBody.driving) {
        ue3::Object* const node = kept.Live();
        if (node == nullptr) continue;
        float const target = gChild2WeightTarget.Read<float>(node).value_or(0.0f);
        float const weight = gChild2Weight.Read<float>(node).value_or(0.0f);
        if (target <= 0.001f && weight <= 0.001f) continue;
        if (SetBlend(node, 0.0f)) {
            gBody.drivingSet = true;
            if (++gBody.drivingSets <= 3) {
                log::Info("mounted gun: body: the 'Driving' blend set back to the on-foot tree (it was at target {:.2f}, weight {:.2f})", target, weight);
            }
        }
    }
}

// The game's 'Driving' blend given back (the body let go while the gun is still manned: [MountedGun] body 0 from the console).
void RestoreDriving() {
    if (!gBody.drivingSet) return;
    gBody.drivingSet = false;
    unsigned restored = 0;
    for (ue3::Kept const& kept : gBody.driving) {
        if (ue3::Object* const node = kept.Live(); node != nullptr && SetBlend(node, 1.0f)) ++restored;
    }
    log::Info("mounted gun: body: the 'Driving' blend given back to the game ({} of {})", restored, gBody.driving.size());
}

// DriverEnter bases the driver on the gun mesh's Socket_Synch: on the gun's turning bone his place and facing would swing with
// the gun. Based on the gun actor itself (Actor.SetBase keeps where he stands; a moving base still carries the gun and him), once
// a seat.
void Rebase(ue3::Object* gun, ue3::Object* driver) {
    if (!gSettings.bodyRebase || gBody.rebasedOn.Live() == gun) return;
    gBody.rebasedOn = ue3::Kept(gun);
    ue3::Object* const base = gBase.Read<ue3::Object*>(driver).value_or(nullptr);
    ue3::Object* const skel = gBaseSkelComponent.Read<ue3::Object*>(driver).value_or(nullptr);
    auto const bone = gBaseBoneName.Read<ue3::Name>(driver);
    std::string const boneText = bone ? ue3::runtime::NameText(*bone) : std::string("?");
    if (base != gun || (skel == nullptr && (!bone || bone->index == 0))) {
        log::Info("mounted gun: body: Shepard is based on {} (bone {}): not rebased", ue3::runtime::FullName(base), boneText);
        return;
    }
    ue3::Function* const fn = gSetBase.Get();
    auto const before = player::Location(driver);
    bool called = false;
    if (fn != nullptr) {
        ue3::Params p(ue3::runtime::Get(), fn);
        called = p.Valid() && p.Set("NewBase", gun) && ue3::runtime::Call(driver, fn, p);
    }
    auto const after = player::Location(driver);
    double const moved = before && after ? std::hypot(after->x - before->x, after->y - before->y, after->z - before->z) : -1.0;
    log::Info("mounted gun: body: Shepard based on {} itself instead of its mesh's {} (SetBase called {}; he moved {:.1f} cm by it): the "
              "gun's turn doesn't carry him", ue3::runtime::FullName(gun), boneText, called ? 1 : 0, moved);
}

// The gun body's floor reference (ArmIk's body scale pivot): the last on-foot view's, floor locked at the driver's own floor.
vr::host_view::State GunFloor(ue3::Object* driver, Link const& link) {
    vr::host_view::State f = gBody.haveFootView ? gBody.footView : vr::host_view::State{};
    f.valid = true;
    f.floorLocked = true;
    ue3::Object* const cylinder = gCylinder.Read<ue3::Object*>(driver).value_or(nullptr);
    auto const height = cylinder != nullptr ? gCollisionHeight.Read<float>(cylinder) : std::nullopt;
    if (auto const at = player::Location(driver); at && height && *height > 10.0f && *height < 300.0f) f.pawnFloorZ = at->z - *height;
    if (!gBody.haveFootView && link.floor && link.floor->valid) f.stageEyeM = link.floor->eyeHeight;
    return f;
}

// This tick: pose the driver (the body pipeline's gun body) or not, and why.
void StepBody(bool seated, bool fp, ue3::Object* gun, ue3::Object* driver, Link const& link) {
    // The grab's tick: Man() posed him already, the seat is taken on the next tick (the game's mode may still read on foot).
    if (std::exchange(gBody.byGrab, false) && !seated && view_anchor::GunBody()) return;
    std::optional<engine::TrackingFrame> const seatFrame = seated ? view_anchor::SeatView() : std::nullopt;
    gg::BodyInput in;
    in.setting = gSettings.body;
    in.seated = seated;
    in.firstPerson = fp;
    in.driver = driver != nullptr && ue3::runtime::IsAlive(driver) && player::IsBioPawn(driver) && player::Mesh(driver) != nullptr;
    in.frame = seatFrame.has_value();
    gBody.driverFromEyesM = -1.0;
    if (in.driver && seatFrame) {
        if (auto const at = player::Location(driver)) {
            gBody.driverFromEyesM = std::hypot(at->x - seatFrame->headWorld.x, at->y - seatFrame->headWorld.y) / engine::kUnitsPerMeter;
            in.driverFromEyesM = gBody.driverFromEyesM;
        }
    }
    gBody.decision = gg::DecideBody(in, gg::BodySettings{gSettings.bodyApartM, gSettings.hideBody});
    if (!gBody.logged || gBody.decision.why != gBody.loggedWhy) {
        if (seated || gBody.logged) {
            log::Info("mounted gun: body: {}{}{}", gg::Describe(gBody.decision.why),
                gBody.driverFromEyesM >= 0.0 ? std::format(" (the driver {:.2f} m from the eyes)", gBody.driverFromEyesM) : std::string(),
                gBody.decision.hidden ? ": hidden ([MountedGun] hideBody)" : "");
        }
        gBody.logged = true;
        gBody.loggedWhy = gBody.decision.why;
    }
    if (gBody.decision.posed) {
        Rebase(gun, driver);
        HoldDriving(driver);
        view_anchor::SetGunBody(true, GunFloor(driver, link));
        gBody.driver = ue3::Kept(driver);
        ++gBody.posedTicks;
        return;
    }
    if (seated && (gBody.decision.why == gg::BodyWhy::Off || gBody.decision.why == gg::BodyWhy::TooFar)) RestoreDriving();
    // After the gun is left, while the hand-back holds the view (the game's camera blending from the gun's to the on-foot one), the
    // body stays posed in the held view's frame: measured, the on-foot path's fresh first-person decision against a camera still
    // on its way drew the body around the animation's head for 3 ticks (52 cm off). Then the on-foot frame is the same view.
    if (!seated && gSettings.body && gHandBack.Active() && view_anchor::GunBody()) {
        if (ue3::Object* const shepard = gBack.pawn.Live()) {
            view_anchor::SetGunBody(true, GunFloor(shepard, link));
            gBody.driver = ue3::Kept(shepard);
            return;
        }
    }
    view_anchor::SetGunBody(false);
    gBody.driver = ue3::Kept();
}

// The manned gun's handles where the gun stands now, for the status and the trace: both are written before this tick's grip step,
// and gGripOut's are then a tick old (on Rannoch's chase about half a metre of travel: research/le3-mounted-guns.md section 17).
gg::Vec HandleNow(int handle) {
    auto const h = static_cast<std::size_t>(handle);
    ue3::Object* const gun = gSeated ? gGun.Live() : nullptr;
    auto const at = gun != nullptr ? player::Location(gun) : std::nullopt;
    auto const rot = gun != nullptr ? player::Rotation(gun) : std::nullopt;
    if (!at || !rot) return gGripOut.handleWorld[h];
    gg::Vec const pivot = BoneWorld(gSeat.gunMesh.Live(), gSeat.pivotBone).value_or(V(*at));
    return gg::ToWorld(pivot, rot->yaw * kDegPerUnit + gGrips.Yaw(), gGrips.Pitch(), gSeat.handles[h]);
}

// `mevr mountgun bodytrace <seconds> [label]` (section 13's measure): one CSV row a mod tick of the body the player sees (the gun's
// driver while posed, else the player's pawn), in the world: the eyes the body is posed for, the pawn, eight bones, the
// controllers' grips and the gun's handles, the 'Driving' blend's weight, the camera. %LOCALAPPDATA%\MEVR\gun-body-<stamp>.csv.
struct BodyTrace {
    std::FILE* file = nullptr;
    std::string path;
    ULONGLONG startMs = 0;
    double seconds = 0.0;
    ue3::Kept mesh;
    std::array<int, 8> bones{};
    std::array<int, 2> middle{-1, -1};  // each hand's middle finger base: the drawn fist's middle (section 14)
    unsigned long long rows = 0;
};
BodyTrace gTraceBody;
constexpr std::array<char const*, 8> kTraceBoneLabels{"head", "neck", "pelvis", "chest", "lwrist", "rwrist", "lankle", "rankle"};

ue3::Object* TraceGunMesh();   // the gun manned, else the one walked up to (section 14's trace)
double HandWeight(int side);    // a hand's weight on the gun's handle (section 14)

void BodyTraceClose(char const* why) {
    if (gTraceBody.file == nullptr) return;
    std::fclose(gTraceBody.file);
    log::Info("mounted gun: body trace {} ({} rows): {}", why, gTraceBody.rows, gTraceBody.path);
    gTraceBody = BodyTrace{};
}

std::string BodyTraceStart(double seconds, std::string label) {
    BodyTraceClose("replaced");
    label.erase(std::remove_if(label.begin(), label.end(), [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '-'; }),
        label.end());
    wchar_t buffer[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) == 0) return "mevr mountgun bodytrace: no LOCALAPPDATA";
    std::wstring const folder = std::wstring(buffer) + L"\\MEVR";
    CreateDirectoryW(folder.c_str(), nullptr);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::wstring const file = folder + std::format(L"\\gun-body-{:04}-{:02}-{:02}_{:02}-{:02}-{:02}{}{}.csv", st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond, label.empty() ? L"" : L"-", std::wstring(label.begin(), label.end()));
    std::FILE* f = nullptr;
    if (_wfopen_s(&f, file.c_str(), L"w") != 0 || f == nullptr) return "mevr mountgun bodytrace: can't write the trace file";
    std::string header = "t,mode,seated,posed,drivingWeight,eyeX,eyeY,eyeZ,pawnX,pawnY,pawnZ,pawnYaw,camX,camY,camZ,camYaw";
    for (char const* b : kTraceBoneLabels) header += std::format(",{0}X,{0}Y,{0}Z", b);
    for (char const* g : {"lgrip", "rgrip", "lhandle", "rhandle"}) header += std::format(",{0}X,{0}Y,{0}Z", g);
    // Section 14: the gun's grip sockets as last drawn, each hand's drawn fist's middle, the hands' weight on the handles.
    for (char const* g : {"lsock", "rsock", "lfist", "rfist"}) header += std::format(",{0}X,{0}Y,{0}Z", g);
    // Drift (section 16): the grips' aim (yaw from the gun's facing, pitch), its target, whether a hand holds it, the gun actor's
    // place and yaw.
    header += ",lweight,rweight,gunYaw,gunPitch,targetYaw,targetPitch,held,gunX,gunY,gunZ,gunActorYaw\n";
    std::fputs(header.c_str(), f);
    gTraceBody.file = f;
    gTraceBody.path = ini::Utf8(std::filesystem::path(file));
    gTraceBody.seconds = seconds;
    gTraceBody.startMs = GetTickCount64();
    log::Info("mounted gun: body trace for {:.0f} s: {}", seconds, gTraceBody.path);
    return std::format("mevr mountgun bodytrace: {:.0f} s to {}", seconds, gTraceBody.path);
}

void BodyTraceTick(ue3::Object* controller) {
    if (gTraceBody.file == nullptr) return;
    double const t = (GetTickCount64() - gTraceBody.startMs) / 1000.0;
    if (t >= gTraceBody.seconds) {
        BodyTraceClose("done");
        return;
    }
    ue3::Object* body = gBody.driver.Live();
    if (body == nullptr) body = player::BioPawn(controller);
    ue3::Object* const mesh = body != nullptr ? player::Mesh(body) : nullptr;
    if (mesh == nullptr) return;
    if (gTraceBody.mesh.Live() != mesh) {
        gTraceBody.mesh = ue3::Kept(mesh);
        gTraceBody.bones.fill(-1);
        if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
            gTraceBody.bones = {BoneNamed(*skeleton, {"head"}), BoneNamed(*skeleton, {"neck", "neck1"}), BoneNamed(*skeleton, {"pelvis", "hips"}),
                BoneNamed(*skeleton, {"spine3", "spine2", "chest", "upperback"}), BoneNamed(*skeleton, {"leftwrist", "l_wrist", "lefthand", "l_hand"}),
                BoneNamed(*skeleton, {"rightwrist", "r_wrist", "righthand", "r_hand"}), BoneNamed(*skeleton, {"leftankle", "l_ankle", "leftfoot", "l_foot"}),
                BoneNamed(*skeleton, {"rightankle", "r_ankle", "rightfoot", "r_foot"})};
            gTraceBody.middle = {BoneNamed(*skeleton, {"leftmiddlefinger"}), BoneNamed(*skeleton, {"rightmiddlefinger"})};
        }
    }
    std::optional<engine::TrackingFrame> const frame = view_anchor::BodyFrame();
    auto const mode = head_tracking::GameMode();
    float drivingWeight = -1.0f;
    for (ue3::Kept const& k : gBody.driving) {
        if (ue3::Object* const node = k.Live()) drivingWeight = std::max(drivingWeight, gChild2Weight.Read<float>(node).value_or(-1.0f));
    }
    auto const at = player::Location(body).value_or(ue3::Vector{});
    auto const rot = player::Rotation(body).value_or(ue3::Rotator{});
    auto const pov = player::CameraPov(player::Camera(controller));
    gg::Vec const eye = frame ? V(frame->headWorld) : gg::Vec{};
    std::string row = std::format("{:.3f},{},{},{},{:.3f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{:.2f},{},{:.2f},{:.2f},{:.2f},{}", t, mode.value_or(255),
        gSeated ? 1 : 0, gBody.decision.posed ? 1 : 0, drivingWeight, eye.x, eye.y, eye.z, at.x, at.y, at.z, rot.yaw,
        pov && pov->location ? pov->location->x : 0.0f, pov && pov->location ? pov->location->y : 0.0f, pov && pov->location ? pov->location->z : 0.0f,
        pov && pov->rotation ? pov->rotation->yaw : 0);
    for (int b : gTraceBody.bones) {
        gg::Vec const w = BoneWorld(mesh, b).value_or(gg::Vec{});
        row += std::format(",{:.2f},{:.2f},{:.2f}", w.x, w.y, w.z);
    }
    vr::controllers::State const controllers = vr::controllers::Latest();
    for (vr::controllers::Hand const* h : {&controllers.left, &controllers.right}) {
        gg::Vec const w = frame && controllers.active && h->gripValid ? V(engine::ToWorld(*frame, h->grip.position)) : gg::Vec{};
        row += std::format(",{:.2f},{:.2f},{:.2f}", w.x, w.y, w.z);
    }
    for (int h = 0; h < 2; ++h) {
        gg::Vec const w = gSeated ? HandleNow(h) : gg::Vec{};
        row += std::format(",{:.2f},{:.2f},{:.2f}", w.x, w.y, w.z);
    }
    ue3::Object* const gunMesh = TraceGunMesh();
    for (int h = 0; h < 2; ++h) {
        gg::Vec const w = gunMesh != nullptr ? SocketWorld(gunMesh, HandleSocket(h)).value_or(gg::Vec{}) : gg::Vec{};
        row += std::format(",{:.2f},{:.2f},{:.2f}", w.x, w.y, w.z);
    }
    // The drawn fist's middle (core/ik/HandleHold's: 0.8 of the way to the middle knuckle, 0.35 of that palmward), from the drawn
    // hand bone, its middle finger and the palm's side game/fingers measured.
    std::span<engine::skeleton::BoneAtom> const pose = engine::skeleton::SpaceBases(mesh);
    ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
    auto const meshTurn = ik::RotationOf(toWorld, 0.05);
    for (int side : {0, 1}) {
        int const hand = gTraceBody.bones[static_cast<std::size_t>(4 + side)];
        int const middle = gTraceBody.middle[static_cast<std::size_t>(side)];
        auto const palm = fingers::PalmNormal(player::SkeletalMesh(mesh), side);
        gg::Vec w{};
        if (meshTurn && palm && hand >= 0 && middle >= 0 && hand < static_cast<int>(pose.size()) && middle < static_cast<int>(pose.size())) {
            ik::Transform const hb = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(hand)]);
            ik::Vec3 const knuckle = ik::Rotate(ik::Conjugate(hb.rotation),
                engine::skeleton::ToTransform(pose[static_cast<std::size_t>(middle)]).translation - hb.translation);
            ik::Vec3 const fist = ik::TransformPoint(toWorld, hb.translation + ik::Rotate(hb.rotation, ik::handle_hold::FistInHand(knuckle, *palm)));
            w = {fist.x, fist.y, fist.z};
        }
        row += std::format(",{:.2f},{:.2f},{:.2f}", w.x, w.y, w.z);
    }
    row += std::format(",{:.3f},{:.3f}", HandWeight(0), HandWeight(1));
    ue3::Object* const tracedGun = gSeated ? gGun.Live() : nullptr;
    auto const gunAt = tracedGun != nullptr ? player::Location(tracedGun) : std::nullopt;
    auto const gunRot = tracedGun != nullptr ? player::Rotation(tracedGun) : std::nullopt;
    row += std::format(",{:.4f},{:.4f},{:.4f},{:.4f},{},{:.2f},{:.2f},{:.2f},{}\n", gSeated ? gGripOut.yawDeg : 0.0,
        gSeated ? gGripOut.pitchDeg : 0.0, gSeated ? gGripOut.targetYawDeg : 0.0, gSeated ? gGripOut.targetPitchDeg : 0.0,
        gSeated && gGripOut.held ? 1 : 0, gunAt ? gunAt->x : 0.0f, gunAt ? gunAt->y : 0.0f, gunAt ? gunAt->z : 0.0f, gunRot ? gunRot->yaw : 0);
    std::fputs(row.c_str(), gTraceBody.file);
    ++gTraceBody.rows;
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
        gSeat.yawBone = FindPivotBone(gun, gunMesh, gSeat.yawName, gShieldControl);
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
        gBonesText = std::format("gun mesh {}: bones [{}]; sockets [{}]; the look-at control turns {} (bone {}), the shield's {} (bone {}: the yaw "
                                 "axis)", ue3::runtime::FullName(gunMesh), names, sockets, gSeat.pivotName.empty() ? std::string("?") : gSeat.pivotName,
            gSeat.pivotBone, gSeat.yawName.empty() ? std::string("?") : gSeat.yawName, gSeat.yawBone);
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
    // The body kept (section 13): the hands are the player's, nothing of the authored pose is read: the seat at once (the gun's own
    // grip sockets place it).
    if (gSettings.body && PlaceSeat(gun, driver, link, "the body kept: no settle wait")) return;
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
// The walk-up hold off the gun's mode (section 12): between the grab and the game's mode 1, and while the view is handed back
// on foot after leaving. Filled by the mod's tick, written by the camera update.
struct HoldWrite {
    bool on = false;
    gg::Camera camera;
};
HoldWrite gHoldWrite;
// The game's own camera at its last update, before any write of ours (the hand-back compares it with the held one).
struct GameCam {
    bool valid = false;
    gg::Camera camera;
    ULONGLONG atMs = 0;
};
GameCam gGameCam;
gg::Camera gLastWritten;  // the last camera written at the gun (the hand-back holds it)
bool gLastWrittenValid = false;

void WritePov(player::Pov const& pov, gg::Camera const& cam) {
    *pov.location = {static_cast<float>(cam.location.x), static_cast<float>(cam.location.y), static_cast<float>(cam.location.z)};
    *pov.rotation = {static_cast<std::int32_t>(std::lround(cam.pitchDeg / kDegPerUnit)), static_cast<std::int32_t>(std::lround(cam.yawDeg / kDegPerUnit)), 0};
    write_journal::Wrote("MountedGun.povLocation", pov.location, sizeof(ue3::Vector));
    write_journal::Wrote("MountedGun.povRotation", pov.rotation, sizeof(ue3::Rotator));
    ++gPovWrites;
}

void OnUpdateCamera(ue3::Object* camera, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    if (!gFp && !gHoldWrite.on) return;
    if (player::CameraOwner(camera) != player::Controller()) return;
    auto const pov = player::CameraPov(camera);
    if (!pov || pov->location == nullptr || pov->rotation == nullptr) return;
    gGameCam.valid = true;
    gGameCam.camera = {V(*pov->location), pov->rotation->yaw * kDegPerUnit, gg::Wrap(pov->rotation->pitch * kDegPerUnit)};
    gGameCam.atMs = GetTickCount64();
    if (!gFp) {
        WritePov(*pov, gHoldWrite.camera);
        return;
    }
    ue3::Object* const gun = gGun.Live();
    auto const rot = gun != nullptr ? player::Rotation(gun) : std::nullopt;
    std::optional<gg::Vec> pivot;
    if (gSeat.anchorActor) {
        if (auto const at = gun != nullptr ? player::Location(gun) : std::nullopt) pivot = V(*at);
    } else {
        pivot = BoneWorld(gSeat.gunMesh.Live(), gSeat.pivotBone);
        if (!pivot && gun != nullptr) {
            if (auto const at = player::Location(gun)) pivot = V(*at);  // no pivot bone found: the gun's origin, as the seat was placed
        }
    }
    if (!pivot || !rot) return;
    gg::Camera const cam = gg::SeatCamera(gSeat.seat, *pivot, rot->yaw * kDegPerUnit);
    WritePov(*pov, cam);
    gLastWritten = cam;
    gLastWrittenValid = true;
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
    if (gSeat.yawBone >= 0 && gSeat.yawBone != gSeat.pivotBone) {
        if (auto const c = BoneWorld(gunMesh, gSeat.yawBone)) {
            in.hasYawCentre = true;
            in.yawCentre = *c;
        }
    }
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
    char const* const sideNames[2] = {"left", "right"};
    // A walk-up grab (section 12): the hands are on the grips already; they hold them from where they are, no squeeze edge.
    if (gAdopt.pending && frame && controllers.active) {
        gAdopt.pending = false;
        int const adopted = gGrips.Adopt(in, gAdopt.handleOf);
        auto const off = [&](int side) {
            int const h = gAdopt.handleOf[static_cast<std::size_t>(side)];
            if (h < 0) return -1.0;
            gg::Vec const g = gg::ToWorld(pivot, gunYaw + gGrips.Yaw(), gGrips.Pitch(), in.handles[static_cast<std::size_t>(h)]);
            gg::Vec const p = in.hands[static_cast<std::size_t>(side)].grip;
            return std::hypot(p.x - g.x, p.y - g.y, p.z - g.z);
        };
        double const dl = off(gg::kLeft), dr = off(gg::kRight);
        log::Info("mounted gun: walked up: {} of 2 hands hold the grips from where they are (the left {:.1f} cm, the right {:.1f} cm from "
                  "its grip in the gun's frame now; the gun at yaw {:+.1f} pitch {:+.1f} from its facing, as it stood)",
            adopted, dl / in.unitsPerMeter * 100.0, dr / in.unitsPerMeter * 100.0, gGrips.Yaw(), gGrips.Pitch());
        gGripCounts.grabs += static_cast<unsigned>(adopted);
    }
    gg::Output const out = gGrips.Step(in, settings);
    gGripOut = out;
    // Letting go to leave ([MountedGun] releaseLeaves): walk-up seats, and with the body kept every first-person seat (the owner's
    // rule, section 13: letting go of both shuts the turret down).
    if (gSeat.walkUp || gSettings.body) {
        gg::LeaveSettings ls;
        ls.releaseLeaves = gSettings.releaseLeaves;
        ls.afterS = gSettings.releaseLeaveS;
        gg::Keep const keep = KeepOf(gun);  // section 15: a moving gun keeps the player; letting go only idles it
        bool const allowed = keep == gg::Keep::Free;
        gg::LeaveStep const step = gLeave.Step(dt, out.held, allowed, ls);
        if (step == gg::LeaveStep::Leave && gSettings.body) {
            // The turret shuts down (section 13): the game's own forced exit, as its ExitVehicle and the stick's (both
            // DriverLeave(true) after their own bAllowedToLeave check, which the LeaveTimer made with `allowed`): no exit animation.
            // The engine's PlaceExitingDriver puts the driver elsewhere: he goes back where he stood just before the call, facing as
            // he did, so the body and the view stay where they are.
            ue3::Object* const shepard = gDriver.Read<ue3::Object*>(gun).value_or(nullptr);
            auto const at = shepard != nullptr ? player::Location(shepard) : std::nullopt;
            auto const facing = shepard != nullptr ? player::Rotation(shepard) : std::nullopt;
            ue3::Function* const fn = gDriverLeave.Get();
            bool called = false, returned = false;
            if (fn != nullptr) {
                ue3::Params parms(ue3::runtime::Get(), fn);
                parms.SetBool("bForceLeave", true);
                called = ue3::runtime::Call(gun, fn, parms);
                returned = parms.ReturnBool().value_or(false);
            }
            gLeaveAskedMs = GetTickCount64();
            double movedCm = -1.0;
            bool back = false;
            if (returned && shepard != nullptr && ue3::runtime::IsAlive(shepard) && at) {
                if (auto const placed = player::Location(shepard)) {
                    movedCm = std::hypot(placed->x - at->x, placed->y - at->y, placed->z - at->z) / engine::kUnitsPerMeter * 100.0;
                }
                if (ue3::Function* const set = gSetLocation.Get()) {
                    ue3::Params p(ue3::runtime::Get(), set);
                    back = p.Set("NewLocation", *at) && ue3::runtime::Call(shepard, set, p) && p.ReturnBool().value_or(false);
                }
                if (ue3::Function* const turn = gSetRotation.Get(); turn != nullptr && facing) {
                    ue3::Params p(ue3::runtime::Get(), turn);
                    if (p.Set("NewRotation", *facing)) ue3::runtime::Call(shepard, turn, p);
                }
                gShutDown = true;
            }
            for (int side : {gg::kLeft, gg::kRight}) Haptic(side, 0.09f, 0.8f);  // the turret's shut-down: one thump in both hands
            log::Info("mounted gun: both hands off the grips {:.1f} s: {} shut down through its own forced exit DriverLeave(true) (bAllowedToLeave "
                      "checked first; called {}, returned {}): the engine had put Shepard {:.1f} cm away, put back where he stood ({})",
                gLeave.ReleasedS(), gGunName, called ? 1 : 0, returned ? 1 : 0, movedCm, back ? "SetLocation took" : "SetLocation refused");
        } else if (step == gg::LeaveStep::Leave) {
            ue3::Function* const fn = gDriverLeave.Get();
            bool called = false, returned = false;
            if (fn != nullptr) {
                ue3::Params parms(ue3::runtime::Get(), fn);
                parms.SetBool("bForceLeave", false);  // the game's own exit (its ExitMountedGun action), as the stick's
                called = ue3::runtime::Call(gun, fn, parms);
                returned = parms.ReturnBool().value_or(false);
            }
            gLeaveAskedMs = GetTickCount64();
            log::Info("mounted gun: both hands off the grips {:.1f} s: leaving {} through its own DriverLeave(false) (called {}, returned {}; "
                      "[MountedGun] releaseLeaves)", gLeave.ReleasedS(), gGunName, called ? 1 : 0, returned ? 1 : 0);
        } else if (step == gg::LeaveStep::LockedIn) {
            log::Info("mounted gun: both hands off the grips: the gun stays manned and idles, no fire, held where it points ({})",
                gSettings.releaseLeaves ? std::string("this gun ") + gg::Describe(keep) : std::string("[MountedGun] releaseLeaves 0"));
        }
    }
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

// ---- Walk up and grip (research/le3-mounted-guns.md section 12) ------------------------------------------------------------

constexpr double kNearGunM = 4.0;          // an unmanned gun this near (flat) to the player's pawn has its grips looked at
constexpr double kNearGunUpM = 2.5;        // ...and within this height
constexpr ULONGLONG kScanMs = 2000;        // the level's guns listed again this often (the object table's walk)
constexpr ULONGLONG kPendingMaxMs = 3000;  // the game's mode 1 by then after a grab, else it is given up
constexpr ULONGLONG kRegrabMs = 1500;      // after a walk-up gun is left, no grab for this long

struct WalkUpState {
    std::vector<ue3::Kept> guns;
    ue3::Kept scannedWorld;
    std::uint64_t scannedLevelsSig = 0;
    std::int32_t scannedObjectCount = 0;
    ULONGLONG scannedMs = 0;
    // This tick's nearest unmanned gun and its grips in the world.
    ue3::Kept nearGun;
    std::string nearName;
    double nearM = 0.0;
    bool nearGrips = false;
    std::array<gg::Vec, 2> grips{};
    std::string loggedNear;
    gg::WalkUp walk;
    gg::WalkUpOutput out;
    bool active = false;
    // The grab, until the game's mode 1 (or given up).
    bool pending = false;
    ULONGLONG grabMs = 0;
    ue3::Kept gun;
    ue3::Kept shepard;
    gg::Seat hold;                    // the held camera in the gun actor's frame
    gg::Vec heldEye;                  // the on-foot eyes at the grab (world)
    engine::TrackingFrame foot{};     // the on-foot frame at the grab: the eyes' check in the gun
    ue3::Kept mesh;
    int pivotBone = -1;
    std::string pivotName;
    int yawBone = -1;
    std::string yawName;
    std::array<gg::Vec, 2> handles{}; // in the gun's aim frame about the pivot
    double seedYaw = 0.0;
    double seedPitch = 0.0;
    std::array<int, 2> handleOf{-1, -1};
    // In the gun: the eyes compared with the on-foot frame's, twice.
    int eyeChecks = 0;
    ULONGLONG seatMs = 0;
    double eyeOffCm = -1.0;
    unsigned grabs = 0;
    ULONGLONG noGrabUntil = 0;
} gWalk;

std::uint64_t GunLevelsSignature(ue3::Object* pawn) {
    ue3::Object* const worldInfo = pawn != nullptr ? gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    if (worldInfo == nullptr || !ue3::runtime::IsAlive(worldInfo)) return 0;
    auto const elems = gStreamingLevels.ElementsOf(worldInfo, 256);
    if (!elems) return 0;
    std::uint64_t h = 14695981039346656037ULL ^ static_cast<std::uint64_t>(elems->count);
    for (std::int32_t i = 0; i < elems->count; ++i) {
        ue3::Object* const ls = *static_cast<ue3::Object* const*>(elems->At(i));
        ue3::Object* const lvl = ls != nullptr && ue3::runtime::IsAlive(ls) ? gLevelLoaded.Read<ue3::Object*>(ls).value_or(nullptr) : nullptr;
        h ^= reinterpret_cast<std::uintptr_t>(lvl);
        h *= 1099511628211ULL;
    }
    return h;
}

// The level's live mounted guns: rescans on world change, streaming-level change, GObjects growth, or a fallback cadence
// so Normandy/Citadel/non-turret maps do not walk all 185k GObjects every 2 s while newly streamed turrets appear immediately.
std::vector<ue3::Object*> CachedGuns(ue3::Object* pawn) {
    ULONGLONG const now = GetTickCount64();
    auto* const worldObj = static_cast<ue3::Object*>(const_cast<void*>(engine::World()));
    std::uint64_t const levelsSig = GunLevelsSignature(pawn);
    std::int32_t const objCount = ue3::runtime::Up() ? ue3::runtime::Get().ObjectCount() : 0;
    ULONGLONG const interval = gWalk.guns.empty() ? 4500ULL : kScanMs;
    bool const worldChanged = worldObj == nullptr || gWalk.scannedWorld.Live() != worldObj;
    bool const levelsChanged = levelsSig != gWalk.scannedLevelsSig;
    bool const objectsGrew = objCount > gWalk.scannedObjectCount + 64;
    if (worldChanged || levelsChanged || objectsGrew || gWalk.scannedMs == 0 || (now >= gWalk.scannedMs && now - gWalk.scannedMs >= interval)) {
        gWalk.scannedWorld = worldObj != nullptr ? ue3::Kept(worldObj) : ue3::Kept();
        gWalk.scannedLevelsSig = levelsSig;
        gWalk.scannedObjectCount = objCount;
        gWalk.scannedMs = now;
        gWalk.guns.clear();
        for (ue3::Object* g : Guns()) gWalk.guns.emplace_back(g);
    }
    std::vector<ue3::Object*> out;
    for (ue3::Kept const& k : gWalk.guns) {
        if (ue3::Object* const g = k.Live()) out.push_back(g);
    }
    return out;
}

// A gun's two grips in the world now (its mesh's Socket_LHand, Socket_RHand).
bool GripsOf(ue3::Object* gun, std::array<gg::Vec, 2>& out) {
    ue3::Object* const mesh = player::Mesh(gun);
    auto const l = SocketWorld(mesh, "Socket_LHand");
    auto const r = SocketWorld(mesh, "Socket_RHand");
    if (!l || !r) return false;
    out = {*l, *r};
    return true;
}

// The nearest unmanned, shown gun within reach of the player's pawn this tick.
void FindNear(ue3::Object* pawn) {
    gWalk.nearGun = ue3::Kept();
    gWalk.nearName.clear();
    gWalk.nearGrips = false;
    auto const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    if (!at) return;
    double best = kNearGunM * engine::kUnitsPerMeter;
    for (ue3::Object* g : CachedGuns(pawn)) {
        if (gDriver.Read<ue3::Object*>(g).value_or(nullptr) != nullptr || gHidden.ReadBool(g).value_or(true)) continue;
        auto const gAt = player::Location(g);
        if (!gAt) continue;
        double const flat = std::hypot(gAt->x - at->x, gAt->y - at->y);
        if (flat > best || std::abs(gAt->z - at->z) > kNearGunUpM * engine::kUnitsPerMeter) continue;
        best = flat;
        gWalk.nearGun = ue3::Kept(g);
        gWalk.nearM = flat / engine::kUnitsPerMeter;
    }
    if (ue3::Object* const g = gWalk.nearGun.Live()) {
        gWalk.nearName = ue3::runtime::FullName(g);
        gWalk.nearGrips = GripsOf(g, gWalk.grips);
    }
    if (gWalk.nearName != gWalk.loggedNear) {
        if (!gWalk.nearName.empty()) {
            log::Info("mounted gun: walking up to {} ({:.1f} m; its grips {}): both hands squeezed at them man it ([MountedGun] grabToMan)",
                gWalk.nearName, gWalk.nearM, gWalk.nearGrips ? "found" : "NOT found (no Socket_LHand/Socket_RHand pose): no grab");
        }
        gWalk.loggedNear = gWalk.nearName;
    }
}

// The view frozen at the grab: the camera that shows the on-foot eyes (with the floor lock's height, which the vehicle's view
// doesn't get) through the renderer's head offsets of that frame, kept in the gun actor's frame. The grips in the gun's aim
// frame (as PlaceSeat derives them), the gun's aim as it stands. Then the game's own route mans it.
int gOurUse = 0;  // > 0 while the mod calls the gun's Used itself (the console's enter, grabRoute = use): the game's route (section 14)

bool CallRuntimeWithOurUse(ue3::Object* gun, ue3::Function* fn, ue3::Params* parms) {
    ++gOurUse;
    bool called = false;
    __try {
        called = ue3::runtime::Call(gun, fn, *parms);
    } __finally {
        --gOurUse;
    }
    return called;
}

void RunWithOurUse(void (*fn)(void*), void* ctx) {
    ++gOurUse;
    __try {
        fn(ctx);
    } __finally {
        --gOurUse;
    }
}

bool Man(ue3::Object* controller, ue3::Object* pawn, ue3::Object* gun, engine::TrackingFrame const& frame, bool byA = false) {
    vr::host_view::State const view = vr::host_view::Latest(1000);
    auto const pov = player::CameraPov(player::Camera(controller));
    auto const gunAt = player::Location(gun);
    auto const gunRot = player::Rotation(gun);
    ue3::Object* const mesh = player::Mesh(gun);
    if (view.sequence == 0 || !pov || pov->location == nullptr || pov->rotation == nullptr || !gunAt || !gunRot || mesh == nullptr) {
        log::Info("mounted gun: the grab on {} refused: no host view, game camera or gun place", ue3::runtime::FullName(gun));
        return false;
    }
    double const gunYaw = gunRot->yaw * kDegPerUnit;
    gWalk.mesh = ue3::Kept(mesh);
    gWalk.pivotBone = FindPivotBone(gun, mesh, gWalk.pivotName);
    gWalk.yawBone = FindPivotBone(gun, mesh, gWalk.yawName, gShieldControl);
    gg::Vec pivot = V(*gunAt);
    if (auto const p = BoneWorld(mesh, gWalk.pivotBone)) pivot = *p;
    auto const [gameYaw, aimPitch] = GameAim(gun, pivot, gunYaw);
    double aimYaw = gameYaw;
    double const mx = (gWalk.grips[0].x + gWalk.grips[1].x) * 0.5, my = (gWalk.grips[0].y + gWalk.grips[1].y) * 0.5;
    if (std::hypot(pivot.x - mx, pivot.y - my) > 5.0) aimYaw = std::atan2(pivot.y - my, pivot.x - mx) * 180.0 / kPi;
    for (int side : {gg::kLeft, gg::kRight}) {
        gWalk.handles[static_cast<std::size_t>(side)] = gg::ToLocal(pivot, aimYaw, aimPitch, gWalk.grips[static_cast<std::size_t>(side)]);
    }
    gWalk.seedYaw = gg::Wrap(aimYaw - gunYaw);
    gWalk.seedPitch = aimPitch;
    gWalk.handleOf = gWalk.walk.Closed();
    // The held camera.
    double const camYaw = pov->rotation->yaw * kDegPerUnit;
    double const camPitch = gg::Wrap(pov->rotation->pitch * kDegPerUnit);
    gWalk.heldEye = V(frame.headWorld);
    gg::Vec const cam = gg::CameraForEye(gWalk.heldEye, camYaw, camPitch, {view.offsetForward, view.offsetRight, view.offsetUp});
    gWalk.hold = gg::HoldSeat(cam, camYaw, camPitch, V(*gunAt), gunYaw);
    gWalk.foot = frame;
    gWalk.gun = ue3::Kept(gun);
    gWalk.shepard = ue3::Kept(pawn);
    gWalk.pending = true;
    gWalk.grabMs = GetTickCount64();
    gWalk.eyeChecks = 0;
    gWalk.eyeOffCm = -1.0;
    ++gWalk.grabs;
    gHoldWrite.on = true;
    gHoldWrite.camera = {cam, camYaw, camPitch};
    // The game's own route: Used (A's: the enter action, then DriverEnter) or TryToDrive (straight in).
    bool const byUse = gSettings.grabByUse && !byA;  // A's manning in reach is the walk-up's: TryToDrive, never A's walk again
    ue3::Function* const fn = byUse ? gUsed.Get() : gTryToDrive.Get();
    auto const shepardBefore = player::Location(pawn);
    bool called = false;
    std::string returned = "none";
    if (fn != nullptr) {
        ue3::Params parms(ue3::runtime::Get(), fn);
        parms.Set(byUse ? "User" : "P", pawn);
        called = CallRuntimeWithOurUse(gun, fn, &parms);
        if (parms.ReturnSpec() != nullptr) returned = parms.ReturnBool().value_or(false) ? "1" : "0";
    }
    log::Info("mounted gun: {} {}: manned through its {} (called {}, returned {}); the view held where "
              "the head is (eyes {:.0f} {:.0f} {:.0f}, the game's camera {:.1f} cm off the camera that keeps them, the floor lock's "
              "correction {:+.1f}), the gun at yaw {:+.1f} pitch {:+.1f} from its facing, the grips {:.0f} and {:.0f} cm from the pivot {}",
        byA ? "A within reach of the grips of" : "both hands closed on the grips of", gWalk.nearName, byUse ? "Used (A's route)" : "TryToDrive",
        called ? 1 : 0, returned, gWalk.heldEye.x, gWalk.heldEye.y,
        gWalk.heldEye.z, std::hypot(cam.x - pov->location->x, cam.y - pov->location->y, cam.z - pov->location->z) / engine::kUnitsPerMeter * 100.0,
        view.floorCorrection, gWalk.seedYaw, gWalk.seedPitch,
        std::hypot(gWalk.handles[0].x, gWalk.handles[0].y, gWalk.handles[0].z) / engine::kUnitsPerMeter * 100.0,
        std::hypot(gWalk.handles[1].x, gWalk.handles[1].y, gWalk.handles[1].z) / engine::kUnitsPerMeter * 100.0,
        gWalk.pivotName.empty() ? std::string("(the gun's origin)") : gWalk.pivotName);
    if (!called) {
        gWalk.pending = false;
        gHoldWrite.on = false;
        return false;
    }
    // The body kept (section 13): DriverEnter ran inside that call (TryToDrive) and set the driver's 'Driving' blend and his base on
    // the gun's Socket_Synch; both undone before the frame is drawn, so the authored gunner pose is never shown, not for a frame.
    if (gSettings.body && gDriver.Read<ue3::Object*>(gun).value_or(nullptr) == pawn) {
        auto const after = player::Location(pawn);
        log::Info("mounted gun: body: DriverEnter left Shepard {:.1f} cm from where he stood",
            shepardBefore && after ? std::hypot(after->x - shepardBefore->x, after->y - shepardBefore->y, after->z - shepardBefore->z) /
                                         engine::kUnitsPerMeter * 100.0 : -1.0);
        Rebase(gun, pawn);
        HoldDriving(pawn);
        // This tick's arm IK (after this module's tick) poses him already: the gun is the controller's pawn now, so without the gun
        // body its PlayerBody() found none and the frame drawn next showed the animation's arms for one tick (65 cm off the hands).
        gBody.driver = ue3::Kept(pawn);
        gBody.decision = gg::BodyDecision{true, false, gg::BodyWhy::Posed};
        gBody.byGrab = true;
        view_anchor::SetGunBody(true, GunFloor(pawn, gLink), frame);
    }
    return true;
}

// On foot: the grab (both hands at the nearest unmanned gun's grips) or, while a grab waits for the game's mode 1, its timeout.
void StepWalkUp(ue3::Object* controller, ue3::Object* pawn, Link const& link, double dt) {
    ULONGLONG const now = GetTickCount64();
    if (gWalk.pending) {
        if (ue3::Object* const gun = gWalk.gun.Live(); gun != nullptr) gHoldWrite.camera = gg::SeatCamera(gWalk.hold, V(player::Location(gun).value_or(ue3::Vector{})), player::Rotation(gun).value_or(ue3::Rotator{}).yaw * kDegPerUnit);
        if (now - gWalk.grabMs > kPendingMaxMs) {
            log::Info("mounted gun: the grab on {} gave no seat within {:.1f} s (the game refused it?): the view is the player's again",
                gWalk.nearName, kPendingMaxMs / 1000.0);
            gWalk.pending = false;
            gHoldWrite.on = false;
            gWalk.walk.Reset();
            gWalk.noGrabUntil = now + kRegrabMs;
        }
        return;
    }
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    vr::controllers::State const controllers = vr::controllers::Latest();
    bool const wanted = gSettings.grabToMan && gSettings.firstPerson && gSettings.grips && !link.mainMenuOpen && frame &&
                        !view_anchor::Held() && controllers.active && now >= gWalk.noGrabUntil;
    FindNear(wanted ? pawn : nullptr);
    gg::WalkUpInput in;
    in.deltaSeconds = dt;
    in.active = wanted && gWalk.nearGrips;
    in.unitsPerMeter = frame ? frame->unitsPerMeter : engine::kUnitsPerMeter;
    in.handles = gWalk.grips;
    in.handleCount = 2;
    if (in.active) {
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
    gWalk.active = in.active;
    gWalk.out = gWalk.walk.Step(in, gg::WalkUpSettings{gSettings.grabRadiusM, std::max(0.30, gSettings.grabRadiusM * 2.0)});
    char const* const sideNames[2] = {"left", "right"};
    for (int side : {gg::kLeft, gg::kRight}) {
        switch (gWalk.out.events[static_cast<std::size_t>(side)]) {
        case gg::Event::Near: Haptic(side, 0.015f, 0.15f); break;
        case gg::Event::Grabbed:
            Haptic(side, 0.05f, 0.6f);
            log::Info("mounted gun: the {} hand closed on {}'s {} grip{}", sideNames[side], gWalk.nearName,
                sideNames[gWalk.out.closed[static_cast<std::size_t>(side)] == gg::kLeft ? 0 : 1],
                gWalk.out.closed[static_cast<std::size_t>(side ^ 1)] >= 0 ? "" : " (the other hand still to close)");
            break;
        case gg::Event::Released: Haptic(side, 0.02f, 0.25f); break;
        case gg::Event::None: break;
        }
    }
    if (gWalk.out.man) {
        if (ue3::Object* const gun = gWalk.nearGun.Live(); gun != nullptr && frame) {
            if (!Man(controller, pawn, gun, *frame)) gWalk.walk.Reset();
        }
    }
}

// The seat of a gun manned by a grab: no placement, no settle; the held view goes on, the hands are adopted on the grips.
void BeginWalkUpSeat(ue3::Object* gun) {
    gSeat.phase = SeatState::Phase::Placed;
    gSeat.walkUp = true;
    gSeat.anchorActor = true;
    gSeat.seat = gWalk.hold;
    gSeat.gunMesh = gWalk.mesh;
    gSeat.pivotBone = gWalk.pivotBone;
    gSeat.pivotName = gWalk.pivotName;
    gSeat.yawBone = gWalk.yawBone;
    gSeat.yawName = gWalk.yawName;
    gSeat.handles = gWalk.handles;
    gSeat.handlesFrom = "Socket_LHand and Socket_RHand at the grab";
    gSeat.fromPose = false;
    gSeat.eye = gWalk.heldEye;
    ++gSeat.placements;
    gGrips.Reset();
    gGrips.Seed(gWalk.seedYaw, gWalk.seedPitch);
    gAdopt.pending = true;
    gAdopt.handleOf = gWalk.handleOf;
    gLeave.Reset();
    gWalk.pending = false;
    gWalk.seatMs = GetTickCount64();
    gHoldWrite.on = false;  // the seat's own write from here (gFp)
    log::Info("mounted gun: {} manned {:.2f} s after the grab: first person where the player stood (no seat placed, no settle wait)",
        ue3::runtime::FullName(gun), (gWalk.seatMs - gWalk.grabMs) / 1000.0);
}

// In the gun: the eyes the renderer shows (the seat's frame) against where the on-foot frame put the same head (section 12's
// measure: the view did not move at the grab), logged 0.5 s and 2 s after the seat.
void CheckWalkUpEyes() {
    if (!gSeat.walkUp || gWalk.eyeChecks >= 2) return;
    ULONGLONG const since = GetTickCount64() - gWalk.seatMs;
    if (since < (gWalk.eyeChecks == 0 ? 500u : 2000u)) return;
    std::optional<engine::TrackingFrame> const seat = view_anchor::SeatView();
    if (!seat) return;
    ++gWalk.eyeChecks;
    engine::UnrealVector const foot = engine::ToWorld(gWalk.foot, seat->head.position);
    double const d = std::hypot(seat->headWorld.x - foot.x, seat->headWorld.y - foot.y, seat->headWorld.z - foot.z);
    gWalk.eyeOffCm = d / engine::kUnitsPerMeter * 100.0;
    log::Info("mounted gun: walked up, {:.1f} s in: the eyes the gun's view shows are {:.1f} cm from where the on-foot view put the same "
              "head (flat {:.1f}, height {:+.1f} cm)",
        since / 1000.0, gWalk.eyeOffCm, std::hypot(seat->headWorld.x - foot.x, seat->headWorld.y - foot.y) / engine::kUnitsPerMeter * 100.0,
        (seat->headWorld.z - foot.z) / engine::kUnitsPerMeter * 100.0);
}

void StartHandBack(ue3::Object* shepard) {
    if (!gLastWrittenValid) return;
    gHandBack.Start();
    gBack = BackState{};
    gBack.pawn = ue3::Kept(shepard);
    gBack.held = gLastWritten;
    gBack.gun = gGunName;
    gBack.startMs = GetTickCount64();
    gHoldWrite.on = true;
    gHoldWrite.camera = gBack.held;
    gWalk.noGrabUntil = GetTickCount64() + kRegrabMs;
    log::Info("mounted gun: left {}{}: the view held where the head is until Shepard stands on foot under it", gGunName,
        gShutDown ? " (shut down by the let-go)" : "");
    gShutDown = false;
}

// After a walk-up gun is left: the held view until the game's own on-foot camera stands where it is (the pawn placed by the
// difference, the controller and the pawn turned by the yaw's), then let go; else eased.
void StepHandBack(ue3::Object* controller, ue3::Object* pawn, bool onFoot, bool scene, double dt) {
    if (!gHandBack.Active()) return;
    gg::HandBackInput in;
    in.deltaSeconds = dt;
    ue3::Object* const shepard = gBack.pawn.Live();
    in.onFoot = onFoot && shepard != nullptr && pawn == shepard;
    in.scene = scene;
    auto const at = shepard != nullptr ? player::Location(shepard) : std::nullopt;
    if (at) {
        gs::Vec const now{at->x, at->y, at->z};
        in.pawnStill = gBack.havePrev && std::hypot(now.x - gBack.prev.x, now.y - gBack.prev.y, now.z - gBack.prev.z) < 1.0;
        gBack.prev = now;
        gBack.havePrev = true;
    }
    in.held = gBack.held.location;
    in.heldYawDeg = gBack.held.yawDeg;
    in.heldPitchDeg = gBack.held.pitchDeg;
    in.gameValid = gGameCam.valid && GetTickCount64() - gGameCam.atMs < 250;
    in.game = gGameCam.camera.location;
    in.gameYawDeg = gGameCam.camera.yawDeg;
    in.gamePitchDeg = gGameCam.camera.pitchDeg;
    if (in.gameValid) gBack.lastOffCm = std::hypot(in.held.x - in.game.x, in.held.y - in.game.y) / engine::kUnitsPerMeter * 100.0;
    // The body kept (section 13): no exit animation to wait out (the game's forced exit plays none, the shut-down put Shepard back).
    gg::HandBackOutput const out = gHandBack.Step(in, gSettings.body ? gg::ShutDownHandBack() : gg::HandBackSettings{});
    if (out.place && shepard != nullptr && at) {
        ++gBack.places;
        bool moved = false;
        if (ue3::Function* const fn = gSetLocation.Get()) {
            ue3::Params parms(ue3::runtime::Get(), fn);
            parms.Set("NewLocation", ue3::Vector{static_cast<float>(at->x + out.moveX), static_cast<float>(at->y + out.moveY), at->z});
            moved = ue3::runtime::Call(shepard, fn, parms) && parms.ReturnBool().value_or(false);
        }
        int const turn = static_cast<int>(std::lround(out.turnDeg / kDegPerUnit));
        if (ue3::Rotator* const rotation = controller != nullptr ? gActorRotation.In<ue3::Rotator>(controller) : nullptr; rotation != nullptr && turn != 0) {
            rotation->yaw += turn;
            write_journal::Wrote("MountedGun.controlRotation", rotation);
        }
        if (ue3::Function* const fn = gSetRotation.Get(); fn != nullptr && turn != 0) {
            if (auto const r = player::Rotation(shepard)) {
                ue3::Params parms(ue3::runtime::Get(), fn);
                parms.Set("NewRotation", ue3::Rotator{r->pitch, r->yaw + turn, r->roll});
                ue3::runtime::Call(shepard, fn, parms);
            }
        }
        log::Info("mounted gun: hand-back: Shepard moved {:.1f} cm (to put the game's camera under the held view; SetLocation {}) and "
                  "turned {:+.1f} deg (try {})",
            std::hypot(out.moveX, out.moveY) / engine::kUnitsPerMeter * 100.0, moved ? "took" : "refused", out.turnDeg, gBack.places);
    }
    if (out.write) {
        gHoldWrite.on = true;
        gHoldWrite.camera = out.camera;
    }
    if (out.done) {
        gHoldWrite.on = false;
        log::Info("mounted gun: hand-back after leaving {}: {} {:.2f} s after the exit (the game's camera {:.1f} cm from the held view at "
                  "the end, {} placements)",
            gBack.gun, out.toScene ? "a scene's camera took over (let go at once)" : out.timedOut ? "timed out" : out.eased ? "eased onto the game's on-foot camera" : "the game's own camera stands where the view was:",
            (GetTickCount64() - gBack.startMs) / 1000.0, gBack.lastOffCm, gBack.places);
    }
}

// SFXVehicle_MountedGun.PlaceExitingDriver (post, CallFunction: Vehicle.DriverLeave calls it from script): it has just started the
// driver's exit animation (custom action 14). With the body kept (the player's gun, his body posed at it) the animation is ended in
// the same call, before a frame of it is drawn or moves him: the player is simply on foot where he stands (section 13).
// ---- The owner's answers (research/le3-mounted-guns.md section 14) -------------------------------------------------------------

// 1. The hands on the handles: each hand that holds a grip (manned: gGripOut's holds, the gun's handles where this tick's turn puts
// them; on foot: the walk-up's closed hand on the live grip socket) is drawn closed on it by game/ArmIk (HeldHandle), eased in and
// out (core/ik/HandleHold's Blend); after the release the last place is kept while the hand eases back to its controller.
struct HandOnHandle {
    ik::handle_hold::Blend blend;
    double weight = 0.0;
    int handle = -1;
    gg::Vec point;
    bool hasAxis = false;
    gg::Vec axis;
    bool holding = false;
    unsigned holds = 0;
};
std::array<HandOnHandle, 2> gHands;

// The grip socket's chosen axis in the world ([MountedGun] handleAxis), if it can be read.
std::optional<gg::Vec> HandleAxisWorld(ue3::Object* gunMesh, int handle) {
    if (gSettings.handleAxis < 0 || handle < 0) return std::nullopt;
    auto const frame = SocketFrame(gunMesh, HandleSocket(handle));
    if (!frame) return std::nullopt;
    ik::Vec3 const unit[3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
    ik::Vec3 const a = ik::Rotate(frame->rotation, unit[std::clamp(gSettings.handleAxis, 0, 2)]);
    return gg::Vec{a.x, a.y, a.z};
}

void StepHands(double dt) {
    char const* const sideNames[2] = {"left", "right"};
    ik::handle_hold::BlendSettings const blend{gSettings.handleBlendS, gSettings.handleBlendS};
    for (int side : {gg::kLeft, gg::kRight}) {
        auto const us = static_cast<std::size_t>(side);
        HandOnHandle& h = gHands[us];
        int handle = -1;
        gg::Vec point;
        ue3::Object* mesh = nullptr;
        if (gSettings.handsOnHandles && gSettings.body) {
            if (gSeated && gFp && gBody.decision.posed && gGripOut.holds[us] >= 0) {
                handle = gGripOut.holds[us];
                point = gGripOut.handleWorld[static_cast<std::size_t>(handle)];
                mesh = gSeat.gunMesh.Live();
            } else if (gSeated && gAdopt.pending && h.holding) {
                handle = h.handle;  // the grab's seat, before its first grip step adopts the hands: as they were
                point = h.point;
                mesh = gSeat.gunMesh.Live();
            } else if (!gSeated && (gWalk.active || gWalk.pending) && gWalk.walk.Closed()[us] >= 0) {
                handle = gWalk.walk.Closed()[us];
                ue3::Object* const gun = gWalk.pending ? gWalk.gun.Live() : gWalk.nearGun.Live();
                mesh = gun != nullptr ? player::Mesh(gun) : nullptr;
                auto const live = mesh != nullptr ? SocketWorld(mesh, HandleSocket(handle)) : std::nullopt;
                if (live) point = *live;
                else handle = -1;
            }
        }
        bool const holding = handle >= 0;
        if (holding) {
            h.point = point;
            auto const axis = HandleAxisWorld(mesh, handle);
            h.hasAxis = axis.has_value();
            if (axis) h.axis = *axis;
        }
        if (holding != h.holding || (holding && handle != h.handle)) {
            if (holding) ++h.holds;
            log::Info("mounted gun: hands: the {} hand {} ({:.0f}% on it)", sideNames[side],
                holding ? std::format("closes on the gun's {} grip: drawn on it as on the Mako's controls, eased in {:.2f} s{}",
                              sideNames[handle == gg::kLeft ? 0 : 1], gSettings.handleBlendS,
                              h.hasAxis ? std::format(", turned onto the socket's {} axis", "xyz"[std::clamp(gSettings.handleAxis, 0, 2)])
                                        : std::string(", turned as the controller"))
                        : std::format("lets go: back to its controller in {:.2f} s", gSettings.handleBlendS),
                h.weight * 100.0);
        }
        h.holding = holding;
        if (holding) h.handle = handle;
        h.weight = h.blend.Step(dt, holding, blend);
    }
}

ue3::Object* TraceGunMesh() {
    ue3::Object* const gun = gSeated ? gGun.Live() : gWalk.nearGun.Live();
    return gun != nullptr ? player::Mesh(gun) : nullptr;
}
double HandWeight(int side) {
    return side == 0 || side == 1 ? gHands[static_cast<std::size_t>(side)].weight : 0.0;
}

// 2. Walk up manually: the game's A on a gun (its Used: custom action 13 walks Shepard to it) never walks him in VR on foot. A
// ProcessEvent post-handler (Used comes from native code): the walk that Used just started is ended as it started (no tick has
// moved him), then within reach the walk-up's manning where he stands (next mod tick: Man(byA)), else the refusal buzz.
ue3::FieldRef gUsedUser{gUsed, "User"};
struct UseRequest {
    bool pending = false;
    ue3::Kept gun;
    ue3::Kept pawn;
    ULONGLONG atMs = 0;
} gUseRequest;
struct UseCounts {
    unsigned game = 0, manned = 0, refused = 0;
    gg::UseStep last = gg::UseStep::Game;
    double lastM = -1.0;
} gUseCounts;

void HandleUse(ue3::Object* context, ue3::Object* user);

// The game's A: BioPlayerController.TryUse -> ActivateUseModule calls Used from script (a CallFunction; measured with mevr calltrace,
// section 14.3), the player's pawn the user.
void OnUsedScript(ue3::Object* context, ue3::Function* /*function*/, void* /*result*/) {
    if (!IsGun(context)) return;
    ue3::Object* const controller = player::Controller();
    HandleUse(context, controller != nullptr ? player::Pawn(controller) : nullptr);
}
// Used from native code (ProcessEvent: the console's `mevr mountgun use`/`enter`, the grab's grabRoute = use).
void OnUsed(ue3::Object* context, ue3::Function* /*function*/, void* parms, void* /*result*/) {
    if (!IsGun(context) || parms == nullptr) return;
    HandleUse(context, gUsedUser.Read<ue3::Object*>(parms).value_or(nullptr));
}

ue3::Object const* gUseHandledGun = nullptr;
ULONGLONG gUseHandledMs = 0;

void HandleUse(ue3::Object* context, ue3::Object* user) {
    ue3::Object* const controller = player::Controller();
    if (user == nullptr || controller == nullptr || user != player::Pawn(controller)) return;  // an AI's or another's use: the game's
    // One call seen by both hooks (a ProcessEvent of a script function can also pass the CallFunction hook): decided once.
    ULONGLONG const nowMs = GetTickCount64();
    if (context == gUseHandledGun && nowMs - gUseHandledMs < 50) return;
    gUseHandledGun = context;
    gUseHandledMs = nowMs;
    auto const mode = head_tracking::GameMode();
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    vr::controllers::State const controllers = vr::controllers::Latest();
    gg::UseInput in;
    in.ours = gOurUse > 0;
    in.vrOnFoot = mode && engine::adapter::GameMode(*mode) == engine::adapter::Mode::OnFoot && frame.has_value() && !view_anchor::Held() &&
                  !gLink.mainMenuOpen && controllers.active;
    in.walkUpOn = gSettings.grabToMan && gSettings.firstPerson && gSettings.grips;
    in.manned = gDriver.Read<ue3::Object*>(context).value_or(nullptr) != nullptr;
    std::array<gg::Vec, 2> grips{};
    if (frame && GripsOf(context, grips)) {
        double best = 1e18;
        for (gg::Vec const& g : grips) best = std::min(best, std::hypot(g.x - frame->headWorld.x, g.y - frame->headWorld.y));
        in.gripsFromEyesM = best / frame->unitsPerMeter;
    }
    gg::UseStep const step = gg::DecideUse(in, gg::UseSettings{gSettings.useFromAfar, gSettings.useReachM});
    gUseCounts.last = step;
    gUseCounts.lastM = in.gripsFromEyesM;
    std::string const gun = ue3::runtime::FullName(context);
    if (step == gg::UseStep::Game) {
        ++gUseCounts.game;
        if (!in.ours) {
            log::Info("mounted gun: A on {}: {} ({})", gun, gg::Describe(step),
                !in.vrOnFoot ? "not VR on foot" : gSettings.useFromAfar ? "[MountedGun] useFromAfar 1" : !in.walkUpOn ? "the walk-up is off"
                : in.manned ? "manned already" : "no grip sockets to man it by");
        }
        return;
    }
    // The walk Used started (custom action 13, SFXCustomAction_EnterMountedGun) ended before any tick: Shepard hasn't moved.
    int const action = gCurrentCustomAction.Read<std::int32_t>(user).value_or(0);
    bool ended = false;
    if (action != 0) {
        if (ue3::Function* const fn = gTerminateCustomAction.Get()) {
            ue3::Params p(ue3::runtime::Get(), fn);
            ended = p.Valid() && ue3::runtime::Call(user, fn, p);
        }
    }
    if (step == gg::UseStep::Refuse) {
        ++gUseCounts.refused;
        ik::body_slots::Buzz const buzz = ik::body_slots::Refused(1.0);
        Haptic(gg::kRight, buzz.seconds, buzz.amplitude);
        log::Info("mounted gun: A from {:.1f} m: walk up to it (the grips are {:.1f} m from the eyes, within {:.2f} m A mans it; the game's "
                  "walk to {} (custom action {}) {})", in.gripsFromEyesM, in.gripsFromEyesM, gSettings.useReachM, gun, action,
            ended ? "ended as it started" : action == 0 ? "not started" : "NOT ended");
        return;
    }
    ++gUseCounts.manned;
    gUseRequest = UseRequest{true, ue3::Kept(context), ue3::Kept(user), GetTickCount64()};
    log::Info("mounted gun: A within {:.2f} m of {}'s grips ({:.2f} m): manned where the player stands, the walk-up's way (the game's walk, "
              "custom action {}, {})", gSettings.useReachM, gun, in.gripsFromEyesM, action, ended ? "ended as it started" : action == 0 ? "not started" : "NOT ended");
}

// The next on-foot tick after an A in reach: the walk-up's manning (the view held where the head is, TryToDrive).
void StepUseRequest(ue3::Object* controller, ue3::Object* pawn) {
    if (!gUseRequest.pending) return;
    UseRequest const r = std::exchange(gUseRequest, UseRequest{});
    ue3::Object* const gun = r.gun.Live();
    if (gun == nullptr || pawn == nullptr || pawn != r.pawn.Live() || GetTickCount64() - r.atMs > 1000 || gWalk.pending) return;
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    if (!frame || !GripsOf(gun, gWalk.grips)) {
        log::Info("mounted gun: A's manning of {} given up (no on-foot view or grips)", ue3::runtime::FullName(gun));
        return;
    }
    gWalk.walk.Reset();  // no hand on a grip: the hands take them when they reach them
    gWalk.nearGun = ue3::Kept(gun);
    gWalk.nearName = ue3::runtime::FullName(gun);
    gWalk.nearGrips = true;
    Man(controller, pawn, gun, *frame, true);
}

void OnPlaceExitingDriver(ue3::Object* context, ue3::Function* /*function*/, void* /*result*/) {
    if (!gSettings.body || context == nullptr || context != gGun.Raw() || !gBody.decision.posed) return;
    ue3::Object* const driver = gDriver.Read<ue3::Object*>(context).value_or(nullptr);
    if (driver == nullptr || driver != gBody.driver.Raw() || !ue3::runtime::IsAlive(driver)) return;
    int const action = gCurrentCustomAction.Read<std::int32_t>(driver).value_or(0);
    bool ended = false;
    if (action != 0) {
        if (ue3::Function* const fn = gTerminateCustomAction.Get()) {
            ue3::Params p(ue3::runtime::Get(), fn);
            ended = p.Valid() && ue3::runtime::Call(driver, fn, p);
        }
    }
    ++gBody.exitsEnded;
    log::Info("mounted gun: body: the exit's animation (custom action {}) ended as it started ({}): no exit animation on the player's body",
        action, ended ? "TerminateCurrentCustomAction" : action == 0 ? "none started" : "NOT ended");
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
        if (ue3::Function* const place = gPlaceExitingDriver.Get()) {
            engine::call_function::AddPostHandler(place, &OnPlaceExitingDriver);  // the exit animation ended with the body kept
        }
        if (ue3::Function* const used = gUsed.Get()) {
            engine::process_event::AddPostHandler(used, &OnUsed);         // A never walks Shepard in VR on foot (section 14): native callers
            engine::call_function::AddPostHandler(used, &OnUsedScript);   // ...and the game's own A (ActivateUseModule, script)
        }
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

static void TickMain(double deltaSeconds, Link const& link) {
    if (!ue3::runtime::Up()) {
        return;
    }
    RefreshSettings();
    gHaptic = link.haptic;
    gLink = link;
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    auto const mode = head_tracking::GameMode();
    bool const seated = mode && engine::adapter::GameMode(*mode) == engine::adapter::Mode::Vehicle && IsGun(pawn);
    bool const onFoot = mode && engine::adapter::GameMode(*mode) == engine::adapter::Mode::OnFoot && pawn != nullptr && !IsGun(pawn);
    bool const scene = mode && (engine::adapter::GameMode(*mode) == engine::adapter::Mode::Conversation ||
                                engine::adapter::GameMode(*mode) == engine::adapter::Mode::Cinematic ||
                                engine::adapter::GameMode(*mode) == engine::adapter::Mode::Movie);
    if (seated != gSeated || (seated && pawn != gGun.Raw())) {
        // The view handed back on foot after a walk-up seat, and with the body kept after any first-person seat (section 13).
        bool const leftWalkUp = gSeated && (gSeat.walkUp || (gSettings.body && gFp));
        ue3::Object* const leftDriver = gSeated ? gDriver.Read<ue3::Object*>(gGun.Live()).value_or(nullptr) : nullptr;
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
        // A walk-up gun left: the view handed back on foot where the head is (section 12).
        if (leftWalkUp && !seated) {
            ue3::Object* const shepard = leftDriver != nullptr ? leftDriver : gWalk.shepard.Live();
            StartHandBack(shepard);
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
        gAdopt = Adopt{};
        gLeave.Reset();
        gBody.driver = ue3::Kept();
        if (!seated || gBody.rebasedOn.Raw() != pawn) {  // (a grab's Man() did this gun's at once: kept)
            gBody.rebasedOn = ue3::Kept();
            gBody.mesh = ue3::Kept();
            gBody.driving.clear();
            gBody.drivingSet = false;  // (leaving: DriverLeave puts the blend back itself)
            gBody.drivingSets = 0;
        }
        // The gun a grab manned: its view goes on where the head was (no seat placed, no settle).
        if (seated && gWalk.pending && pawn == gWalk.gun.Raw() && gSettings.firstPerson) {
            BeginWalkUpSeat(pawn);
        } else if (seated && gWalk.pending) {
            log::Info("mounted gun: another gun was manned than the one grabbed: the grab is given up");
            gWalk.pending = false;
            gHoldWrite.on = false;
        }
        if (seated) {
            gHandBack.Reset();  // re-manned before the hand-back ended
        }
    }
    // Walk up and grip, and the hand-back after a walk-up gun (section 12): on foot only.
    if (!seated) {
        StepHandBack(controller, pawn, onFoot, scene, deltaSeconds);
        if (onFoot && !gHandBack.Active()) {
            StepUseRequest(controller, pawn);
            StepWalkUp(controller, pawn, link, deltaSeconds);
        } else if (!onFoot && gWalk.pending && GetTickCount64() - gWalk.grabMs > kPendingMaxMs) {
            log::Info("mounted gun: the grab on {} ended in game mode {}, not the gun's: the view is the player's again", gWalk.nearName, mode.value_or(255));
            gWalk.pending = false;
            gHoldWrite.on = false;
        }
        if (!gWalk.pending && !gHandBack.Active()) {
            gHoldWrite.on = false;
        }
    } else {
        gWalk.walk.Reset();
        gWalk.active = false;
    }
    // First person at the gun: the seat taken once the enter animation settled, placed again after a recenter (a walk-up seat
    // keeps the view where the head was: the recenter moves it as it would on foot).
    ue3::Object* const driver = seated ? gDriver.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    if (seated && gSettings.firstPerson) {
        if (gSeat.phase == SeatState::Phase::Settling) {
            StepSettle(pawn, driver, link, deltaSeconds);
        } else if (gSeat.phase == SeatState::Phase::Placed && link.floor && gSeat.haveRecenters && link.floor->recenters != gSeat.recenters) {
            if (gSeat.walkUp) {
                gSeat.recenters = link.floor->recenters;
            } else {
                PlaceSeat(pawn, driver, link, "a recenter");
            }
        }
        if (gSeat.walkUp && link.floor && !gSeat.haveRecenters) {
            gSeat.haveRecenters = true;
            gSeat.recenters = link.floor->recenters;
        }
    }
    bool const fp = seated && gSettings.firstPerson && gSeat.phase == SeatState::Phase::Placed;
    if (fp != gFp) {
        log::Info("mounted gun: {}", fp ? (gSeat.walkUp ? "the view stands where the player walked up (first person, walk-up)"
                                                        : "the view stands at the gun (first person)")
                                        : "the view is the game's gun camera again");
    }
    gFp = fp;
    CheckWalkUpEyes();
    // The body never leaves (section 13): the on-foot floor reference kept for the gun body, then the driver posed (or not) this tick.
    if (onFoot) {
        if (vr::host_view::State const v = vr::host_view::Latest(); v.valid && v.floorLocked) {
            gBody.footView = v;
            gBody.haveFootView = true;
        }
    }
    StepBody(seated, fp, seated ? pawn : nullptr, driver, link);
    BodyTraceTick(controller);
    // Without the body kept ([MountedGun] body 0, or a driver too far from the eyes): Shepard hidden at the gun, and from a grab until
    // the hand-back on foot is over (his authored enter and exit never seen). With it, nothing is hidden: the body is the player's.
    bool const hideOnFoot = !gSettings.body && (gWalk.pending || gHandBack.Active()) && gSettings.hideBody;
    ue3::Object* const bodyOwner = seated ? driver : (gWalk.pending || gHandBack.Active()) ? gWalk.shepard.Live() : nullptr;
    if (!seated && gHandBack.Active() && bodyOwner == nullptr) {
        SetBodyHidden(gBack.pawn.Live(), hideOnFoot);
    } else {
        SetBodyHidden(bodyOwner, seated ? gBody.decision.hidden : hideOnFoot);
    }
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

void Tick(double deltaSeconds, Link const& link) {
    TickMain(deltaSeconds, link);
    if (ue3::runtime::Up()) StepHands(deltaSeconds);  // after this tick's grips: the handles where the gun's turn puts them
}

HandleHold HeldHandle(int side) {
    if (side < 0 || side > 1) return {};
    HandOnHandle const& h = gHands[static_cast<std::size_t>(side)];
    if (!(h.weight > 0.0)) return {};
    return HandleHold{h.weight, h.point, h.hasAxis, h.axis};
}

bool Seated() {
    return gSeated;
}

bool FirstPerson() {
    return gFp;
}

ue3::Object* BodyPawn() {
    return view_anchor::GunBody() ? gBody.driver.Live() : nullptr;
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
    ue3::Object* const kept = gSeated ? gGun.Live() : nullptr;
    std::string base = std::format("{{\"seated\":{},\"gun\":\"{}\",\"keeps\":\"{}\",\"movingBase\":{},\"base\":\"{}\",\"aimer\":\"{}\",\"handAim\":{},\"vignette\":{},"
                       "\"testAim\":{},\"aim\":{{\"valid\":{},\"hit\":{},\"what\":\"{}\",\"target\":[{:.0f},{:.0f},{:.0f}]}},"
                       "\"motion\":{{\"speed\":{:.1f},\"yawRate\":{:.1f},\"moving\":{},\"turning\":{}}},\"shots\":{},\"seats\":{}}}",
        gSeated ? "true" : "false", gGunName, kept != nullptr ? gg::Describe(KeepOf(kept)) : "", gMovingBase ? "true" : "false", gBaseName,
        gs::Describe(gAimer), gSettings.handAim ? "true" : "false",
        gSettings.vignette ? "true" : "false", gTestAim.on ? "true" : "false", gAim.valid ? "true" : "false", gAim.hit ? "true" : "false", gAim.what,
        gAim.target.x, gAim.target.y, gAim.target.z, gMotionResult.speed, gMotionResult.yawRate, gMotionResult.moving ? "true" : "false",
        gMotionResult.turning ? "true" : "false", gShotsTotal, gSeatsTotal);
    base.pop_back();  // the closing brace: the first person's block goes in
    std::string const walk = std::format("\"walkUp\":{{\"setting\":{},\"releaseLeaves\":{},\"releaseAfterS\":{:.2f},\"route\":\"{}\",\"active\":{},"
                                         "\"near\":\"{}\",\"nearM\":{:.2f},\"nearGrips\":{},\"closed\":[{},{}],\"atHandle\":[{},{}],\"pending\":{},"
                                         "\"seat\":{},\"grabs\":{},\"eyeOffCm\":{:.2f},\"handBack\":{},\"handBackPlaces\":{},\"handBackOffCm\":{:.2f},"
                                         "\"holdWrite\":{}}}",
        gSettings.grabToMan ? "true" : "false", gSettings.releaseLeaves ? "true" : "false", gSettings.releaseLeaveS, gSettings.grabByUse ? "use" : "drive",
        gWalk.active ? "true" : "false", gWalk.nearName, gWalk.nearM, gWalk.nearGrips ? "true" : "false", gWalk.out.closed[0], gWalk.out.closed[1],
        gWalk.out.atHandle[0] ? "true" : "false", gWalk.out.atHandle[1] ? "true" : "false", gWalk.pending ? "true" : "false",
        gSeat.walkUp ? "true" : "false", gWalk.grabs, gWalk.eyeOffCm, gHandBack.Active() ? "true" : "false", gBack.places, gBack.lastOffCm,
        gHoldWrite.on ? "true" : "false");
    std::string const body = std::format("\"body\":{{\"setting\":{},\"posed\":{},\"hidden\":{},\"why\":\"{}\",\"driverFromEyesM\":{:.2f},"
                                         "\"drivingBlends\":{},\"drivingSets\":{},\"rebased\":{},\"posedTicks\":{},\"haveFootView\":{}}}",
        gSettings.body ? "true" : "false", gBody.decision.posed ? "true" : "false", gBody.decision.hidden ? "true" : "false",
        gg::Describe(gBody.decision.why), gBody.driverFromEyesM, gBody.driving.size(), gBody.drivingSets,
        gBody.rebasedOn.Live() != nullptr ? "true" : "false", gBody.posedTicks, gBody.haveFootView ? "true" : "false");
    std::string const answers = std::format("\"handles\":{{\"setting\":{},\"blendS\":{:.2f},\"axis\":{},\"weight\":[{:.3f},{:.3f}],"
                                            "\"holding\":[{},{}],\"holds\":[{},{}]}},\"use\":{{\"fromAfar\":{},\"reachM\":{:.2f},\"game\":{},"
                                            "\"manned\":{},\"refused\":{},\"last\":\"{}\",\"lastM\":{:.2f}}}",
        gSettings.handsOnHandles ? "true" : "false", gSettings.handleBlendS, gSettings.handleAxis, gHands[0].weight, gHands[1].weight,
        gHands[0].holding ? "true" : "false", gHands[1].holding ? "true" : "false", gHands[0].holds, gHands[1].holds,
        gSettings.useFromAfar ? "true" : "false", gSettings.useReachM, gUseCounts.game, gUseCounts.manned, gUseCounts.refused,
        gg::Describe(gUseCounts.last), gUseCounts.lastM);
    return base + "," + FirstPersonJson() + "," + walk + "," + body + "," + answers + "}";
}

// `mevr mountgun near`: the unmanned guns within reach of the player's pawn, their grips in the world and in tracking space (the
// on-foot view's frame: what a replay's `lat@`/`rat@` puts the hands at, tools/make-walk-recording.py), the walk-up's state.
std::string Near() {
    ue3::Object* const pawn = player::Pawn(player::Controller());
    auto const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    if (!at) return "mevr mountgun near: no player pawn";
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    std::string out = std::format("mevr mountgun near: Shepard at {:.0f} {:.0f} {:.0f}; on-foot view frame {}; walk-up {} ({}); closed [{} {}]",
        at->x, at->y, at->z, frame ? "yes" : "NO (no head-tracked view: tracking-space points need one)", gSettings.grabToMan ? "on" : "off",
        gWalk.active ? "active" : "not active", gWalk.out.closed[0], gWalk.out.closed[1]);
    int listed = 0;
    std::vector<ue3::Object*> const guns = Guns();
    for (std::size_t i = 0; i < guns.size(); ++i) {
        ue3::Object* const g = guns[i];
        auto const gAt = player::Location(g);
        if (!gAt) continue;
        double const m = std::hypot(gAt->x - at->x, gAt->y - at->y, gAt->z - at->z) / engine::kUnitsPerMeter;
        if (m > 8.0) continue;
        ++listed;
        out += std::format("\n[{}] {} {:.2f} m; driver {}, hidden {}, allowed to leave {}", i, ue3::runtime::FullName(g), m,
            ue3::runtime::FullName(gDriver.Read<ue3::Object*>(g).value_or(nullptr)), gHidden.ReadBool(g).value_or(false) ? 1 : 0,
            gAllowedToLeave.ReadBool(g).value_or(true) ? 1 : 0);
        std::array<gg::Vec, 2> grips{};
        if (!GripsOf(g, grips)) {
            out += "; no grip sockets posed";
            continue;
        }
        for (int side : {gg::kLeft, gg::kRight}) {
            gg::Vec const w = grips[static_cast<std::size_t>(side)];
            out += std::format("\n    {} grip world {:.1f} {:.1f} {:.1f}", side == gg::kLeft ? "left" : "right", w.x, w.y, w.z);
            if (frame) {
                XrVector3f const t = engine::ToTracking(*frame, U(w));
                out += std::format(" tracking {:.3f}@{:.3f}@{:.3f}", t.x, t.y, t.z);
            }
        }
    }
    if (listed == 0) out += "\nno mounted gun within 8 m";
    return out;
}

// The first person at the gun for the status and snapshots: the seat, the handles in the world and in tracking space (what a
// replay's `rat@`/`lat@` puts the hands at: tools/make-walk-recording.py), the grips' state.
std::string FirstPersonJson() {
    std::string handles;
    std::string tracking;
    std::optional<engine::TrackingFrame> const frame = view_anchor::SeatView();
    for (int h = 0; h < 2; ++h) {
        gg::Vec const w = HandleNow(h);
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
    gWalk = WalkUpState{};
    gHandBack.Reset();
    gBack = BackState{};
    gHoldWrite = HoldWrite{};
    gGameCam = GameCam{};
    gLastWrittenValid = false;
    gAdopt = Adopt{};
    gLeave.Reset();
    // The body: the game's driving pose given back if the mod goes while a gun is manned, the body pipeline's gun frame dropped.
    RestoreDriving();
    view_anchor::SetGunBody(false);
    BodyTraceClose("the mod's shutdown");
    gBody = BodyState{};
    gShutDown = false;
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

std::string Place(ue3::Object* gun, double metres = 1.2) {
    ue3::Object* const pawn = player::Pawn(player::Controller());
    ue3::Function* const setLocation = gSetLocation.Get();
    auto const at = player::Location(gun);
    auto const rot = player::Rotation(gun);
    if (pawn == nullptr || setLocation == nullptr || !at || !rot) {
        return "mevr mountgun place: no pawn, gun place or Actor.SetLocation";
    }
    if (IsGun(pawn)) {
        return "mevr mountgun place: the controller's pawn is a gun (manned, or its exit not over yet): nothing moved";  // it moved the gun once
    }
    // 1.2 m (or `metres`) behind the gun (its facing is where it points) and half a metre up: Shepard lands on its platform.
    engine::UnrealVector const back = engine::ToBasis(engine::UnrealRotation{0, rot->yaw, 0}).forward;
    double const units = std::clamp(metres, 0.3, 20.0) * engine::kUnitsPerMeter;
    ue3::Vector const to{static_cast<float>(at->x - back.x * units), static_cast<float>(at->y - back.y * units), at->z + 50.0f};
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
    if (verb == "near") {
        return Near();
    }
    if (verb == "grab") {
        std::string value;
        words >> value;
        if (value == "on") gGrabOverride = true;
        else if (value == "off") gGrabOverride = false;
        else gGrabOverride.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("mevr mountgun grab: walk up and grip {}", gSettings.grabToMan ? "on" : "off");
    }
    if (verb == "stream") {
        std::string package, value;
        words >> package >> value;
        return Stream(package, !(value == "off" || value == "0"));
    }
    if (verb == "place" || verb == "enter" || verb == "drive" || verb == "use") {
        std::string error;
        ue3::Object* const gun = GunAt(words, error);
        if (gun == nullptr) {
            return error;
        }
        if (verb == "place") {  // `place [n] [metres]`
            std::string metres;
            words >> metres;
            return Place(gun, ini::Number(metres).value_or(1.2));
        }
        if (verb == "enter") {  // the game's own use: custom action 13, then DriverEnter (the mod's call: never refused, section 14)
            std::string text;
            struct EnterCtx {
                ue3::Object* gun;
                std::string* out;
            } ctx{gun, &text};
            RunWithOurUse([](void* raw) {
                auto* const c = static_cast<EnterCtx*>(raw);
                *c->out = CallOnGun(c->gun, gUsed, "User", "Used");
            }, &ctx);
            return text;
        }
        if (verb == "use") {  // Used as A calls it: in VR on foot it mans the gun where the player stands or is refused (section 14)
            unsigned const before = gUseCounts.game + gUseCounts.manned + gUseCounts.refused;
            std::string const text = CallOnGun(gun, gUsed, "User", "Used");
            bool const seen = gUseCounts.game + gUseCounts.manned + gUseCounts.refused != before;
            return text + (seen ? std::format("; {} (the grips {:.2f} m from the eyes)", gg::Describe(gUseCounts.last), gUseCounts.lastM)
                                : std::string("; not seen by the A rule (not the player's use?)"));
        }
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
        std::string text = gBonesText.empty() ? std::string("mevr mountgun bones: no seat taken yet") : gBonesText;
        // Each bone's world place now (which bone the gun's yaw turns about: section 12's pivot check).
        if (ue3::Object* const mesh = gSeat.gunMesh.Live()) {
            if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
                for (std::size_t i = 0; i < skeleton->names.size(); ++i) {
                    if (auto const w = BoneWorld(mesh, static_cast<int>(i))) {
                        text += std::format("\n  {} {} (parent {}): {:.1f} {:.1f} {:.1f}", i, skeleton->names[i],
                            i < skeleton->parents.size() ? skeleton->parents[i] : -1, w->x, w->y, w->z);
                    }
                }
            }
        }
        return text;
    }
    if (verb == "body") {
        std::string value;
        words >> value;
        if (value == "on") gBodyOverride = true;
        else if (value == "off") gBodyOverride = false;
        else gBodyOverride.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("mevr mountgun body: the body kept at the gun {} ({})", gSettings.body ? "on" : "off", gg::Describe(gBody.decision.why));
    }
    if (verb == "bodytrace") {
        std::string word, label;
        words >> word >> label;
        return BodyTraceStart(std::clamp(ini::Number(word).value_or(10.0), 1.0, 600.0), label);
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
    if (verb == "handles" || verb == "afar") {
        std::string value;
        words >> value;
        std::optional<bool>& override = verb == "handles" ? gHandlesOverride : gAfarOverride;
        if (value == "on") override = true;
        else if (value == "off") override = false;
        else override.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("mevr mountgun {}: {}", verb, verb == "handles" ? (gSettings.handsOnHandles ? "the hands drawn on the handles" : "the hands on the controllers")
                                                                          : (gSettings.useFromAfar ? "A walks Shepard to the gun (the game's)" : "A mans it within reach, else refused"));
    }
    if (verb == "handleaxis") {
        std::string value;
        words >> value;
        value = Lower(value);
        if (value == "auto") gAxisOverride.reset();
        else gAxisOverride = value == "x" ? 0 : value == "y" ? 1 : value == "z" ? 2 : -1;
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("mevr mountgun handleaxis: {}", gSettings.handleAxis < 0 ? std::string("none (the hand turned as the controller)")
                                                                                   : std::format("the grip socket's {}", "xyz"[gSettings.handleAxis]));
    }
    if (verb == "sockets") {
        // Each grip socket's place and axes, in the world and in the gun's aim frame (x along the barrel, y right, z up): which axis
        // runs along the handle (section 14's [MountedGun] handleAxis).
        ue3::Object* gun = gGun.Live();
        if (gun == nullptr) gun = gWalk.nearGun.Live();
        if (gun == nullptr) {
            std::string error;
            gun = GunAt(words, error);
            if (gun == nullptr) return error;
        }
        ue3::Object* const mesh = player::Mesh(gun);
        auto const gunRot = player::Rotation(gun);
        std::string pivotName;
        int const pivot = FindPivotBone(gun, mesh, pivotName);
        auto const pivotAt = BoneWorld(mesh, pivot);
        if (mesh == nullptr || !gunRot || !pivotAt) return "mevr mountgun sockets: no gun mesh or pivot";
        auto const [aimYaw, aimPitch] = GameAim(gun, *pivotAt, gunRot->yaw * kDegPerUnit);
        std::string text = std::format("mevr mountgun sockets: {} (the aim yaw {:.1f} pitch {:.1f}, pivot {})", ue3::runtime::FullName(gun), aimYaw, aimPitch, pivotName);
        {
            ue3::Object* const info = gWorldInfo.Read<ue3::Object*>(gun).value_or(nullptr);
            float const now = info != nullptr ? gWorldTime.Read<float>(info).value_or(-1.0f) : -1.0f;
            float const drawn = gMeshLastRender.Read<float>(mesh).value_or(-1.0f);
            text += std::format("; the gun mesh last drawn {:.2f} s ago (world time {:.1f})", now - drawn, now);
        }
        for (char const* name : {"Socket_LHand", "Socket_RHand", "Socket_Synch", "Socket_Gun"}) {
            auto const f = SocketFrame(mesh, name);
            if (!f) continue;
            gg::Vec const local = gg::ToLocal(*pivotAt, aimYaw, aimPitch, f->at);
            text += std::format("\n  {} (bone {}): world {:.1f} {:.1f} {:.1f}, in the gun's frame {:+.1f} {:+.1f} {:+.1f}", name, f->bone, f->at.x, f->at.y, f->at.z, local.x, local.y, local.z);
            ik::Vec3 const unit[3] = {{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
            for (int a = 0; a < 3; ++a) {
                ik::Vec3 const w = ik::Rotate(f->rotation, unit[a]);
                gg::Vec const l = gg::ToLocal({0.0, 0.0, 0.0}, aimYaw, aimPitch, {w.x, w.y, w.z});
                text += std::format("; {} ({:+.2f} {:+.2f} {:+.2f})", "xyz"[a], l.x, l.y, l.z);
            }
        }
        // The driver's hands as drawn now (the game's authored grip when he entered with A and the body isn't posed): where the
        // fingers point (the wrist to the middle knuckle) and the thumb side (the pinky's knuckle to the index's), in the gun's frame.
        ue3::Object* const driver = gDriver.Read<ue3::Object*>(gun).value_or(nullptr);
        ue3::Object* const body = driver != nullptr ? player::Mesh(driver) : nullptr;
        if (auto const skeleton = body != nullptr ? engine::skeleton::ReadRefSkeleton(body) : std::nullopt) {
            for (int side : {0, 1}) {
                std::string const p = side == 0 ? "left" : "right";
                auto const wrist = BoneWorld(body, BoneNamed(*skeleton, {(p + "wrist").c_str()}));
                auto const middle = BoneWorld(body, BoneNamed(*skeleton, {(p + "middlefinger").c_str()}));
                auto const index = BoneWorld(body, BoneNamed(*skeleton, {(p + "indexfinger").c_str()}));
                auto const pinky = BoneWorld(body, BoneNamed(*skeleton, {(p + "pinkfinger").c_str()}));
                if (!wrist || !middle || !index || !pinky) continue;
                auto const dir = [&](gg::Vec const& a, gg::Vec const& b) {
                    gg::Vec const l = gg::ToLocal({0.0, 0.0, 0.0}, aimYaw, aimPitch, {b.x - a.x, b.y - a.y, b.z - a.z});
                    double const n = std::max(1e-6, std::sqrt(l.x * l.x + l.y * l.y + l.z * l.z));
                    return std::format("({:+.2f} {:+.2f} {:+.2f})", l.x / n, l.y / n, l.z / n);
                };
                gg::Vec const wl = gg::ToLocal(*pivotAt, aimYaw, aimPitch, *wrist);
                text += std::format("\n  the driver's {} hand: wrist {:+.1f} {:+.1f} {:+.1f}, fingers {}, thumb side {}", p, wl.x, wl.y, wl.z,
                    dir(*wrist, *middle), dir(*pinky, *index));
            }
        }
        return text;
    }
    return "usage: mevr mountgun [status | list | near | grab on|off|auto | stream <package> [off] | place [n] | enter [n] | use [n] | drive [n] | exit | "
           "aim <yawDeg> [pitchDeg] | aim off | fire <seconds> | hand on|off|auto | vignette on|off|auto | fp on|off|auto | grips on|off|auto | "
           "body on|off|auto | handles on|off|auto | handleaxis x|y|z|none|auto | afar on|off|auto | sockets [n] | "
           "bodytrace <seconds> [label] | seat | swing <yawDeg> [pitchDeg] | bones]";
}

} // namespace mevr::game::mounted_gun

#endif // MEVR_GAME_LE3
