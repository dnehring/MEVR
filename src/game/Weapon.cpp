// SPDX-License-Identifier: MIT
#include "game/Weapon.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/ArmPose.hpp"
#include "core/vr/Controllers.hpp"
#include "engine/BonePose.hpp"
#include "engine/Engine.hpp"
#include "engine/Skeleton.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace mevr::game::weapon {
namespace {

std::string gStatus = "off";
std::string gLoggedStatus;

void SetStatus(std::string status) {
    if (status != gLoggedStatus) {
        log::Info("weapon: {}", status);
        gLoggedStatus = status;
    }
    gStatus = std::move(status);
}

#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)

// Our reflection layer (research/34): the fields research/14 read from the code ("Weapon and muzzle":
// Pawn.Weapon +0x4A8, Weapon.Mesh +0x394, BioWeapon.SkelMeshComp +0x3E8, BioWeaponRanged.m_MuzzleSocketName
// +0x490, bIsZoomed bit 0x4 of the word at +0x548, which GetPlayerAimError 0xC59920 tests), found by name;
// engine/ReflectCheck compares each with LExSDKv2.
#if defined(MEVR_GAME_LE1)
ue3::ClassRef gBioWeaponRanged{"SFXGame.BioWeaponRanged"};
ue3::FieldRef gPawnWeapon{"Engine.Pawn", "Weapon"};
ue3::FieldRef gWeaponMesh{"Engine.Weapon", "Mesh"};
ue3::FieldRef gSkelMeshComp{"SFXGame.BioWeapon", "SkelMeshComp"};
ue3::FieldRef gMuzzleSocketName{"SFXGame.BioWeaponRanged", "m_MuzzleSocketName"};
ue3::FieldRef gIsZoomed{"SFXGame.BioWeaponRanged", "bIsZoomed"};
ue3::FieldRef gBounds{"Engine.SkeletalMesh", "Bounds"};
ue3::FieldRef gBoundsOrigin{gBounds, "Origin"};
ue3::FieldRef gBoundsExtent{gBounds, "BoxExtent"};

ue3::FunctionRef gGetMuzzleLocFn{"SFXGame.BioWeaponRanged.GetMuzzleLoc"};
ue3::FunctionRef gGetSocketWorldFn{"Engine.SkeletalMeshComponent.GetSocketWorldLocationAndRotation"};
ue3::FunctionRef gGetRangedWeaponTypeFn{"SFXGame.BioWeaponRanged.GetRangedWeaponType"};
ue3::FunctionRef gGetPlayerAimErrorFn{"SFXGame.BioWeaponRanged.GetPlayerAimError"};
ue3::FunctionRef gTickFireFn{"SFXGame.BioWeaponRanged.TickFire"};
ue3::FunctionRef gPawnStartTraceFn{"SFXGame.BioPawn.GetWeaponStartTraceLocation"};
#else
// ME2's weapons (research/le2-vrik.md "The gun in the hand"): SFXWeapon on Engine.Weapon, its model the Weapon's own Mesh
// (SFXWeapon.GetMuzzleLoc reads SkeletalMeshComponent(Mesh)'s MuzzleSocketName socket), the muzzle socket's name
// SFXWeapon.MuzzleSocketName. ME2 has no ranged-type query (its types are classes), no bIsZoomed field and no TickFire:
// those handles are ME1's only and never resolve here. ME3 retains the same reflected mesh/socket
// route, but uses Pistol_Base and a zoom flag on SFXWeapon_NativeBase (research/le3-body-pose.md).
ue3::ClassRef gBioWeaponRanged{"SFXGame.SFXWeapon", ue3::kEveryGame};
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
ue3::ClassRef gSniperRifle{"SFXGame.SFXWeapon_SniperRifle_Base", ue3::kEveryGame};
ue3::ClassRef gAssaultRifle{"SFXGame.SFXWeapon_AssaultRifle_Base", ue3::kEveryGame};
#if defined(MEVR_GAME_LE3)
ue3::ClassRef gHeavyPistol{"SFXGame.SFXWeapon_Pistol_Base", ue3::kEveryGame};
ue3::ClassRef gSmg{"SFXGame.SFXWeapon_SMG_Base", ue3::kEveryGame};
#else
ue3::ClassRef gHeavyPistol{"SFXGame.SFXWeapon_HeavyPistol_Base", ue3::kEveryGame};
ue3::ClassRef gSmg{"SFXGame.SFXWeapon_AutoPistol_Base", ue3::kEveryGame};  // ME2's name for its submachine guns
#endif
ue3::ClassRef gHeavyWeapon{"SFXGame.SFXHeavyWeapon", ue3::kEveryGame};
ue3::ClassRef gShotgun{"SFXGame.SFXWeapon_Shotgun_Base", ue3::kEveryGame};
#endif
ue3::FieldRef gPawnWeapon{"Engine.Pawn", "Weapon", ue3::kEveryGame};
ue3::FieldRef gWeaponMesh{"Engine.Weapon", "Mesh", ue3::kEveryGame};
ue3::FieldRef gSkelMeshComp{"Engine.Weapon", "Mesh", ue3::kEveryGame};
ue3::FieldRef gMuzzleSocketName{"SFXGame.SFXWeapon", "MuzzleSocketName", ue3::kEveryGame};
// The zoom flag is SFXWeapon_NativeBase's on both sequels (ME2 0x3D0 bit 0x20, ME3 0x3BC bit 0x80).
ue3::FieldRef gIsZoomed{"SFXGame.SFXWeapon_NativeBase", "bIsZoomed", ue3::kEveryGame};
ue3::FieldRef gBounds{"Engine.SkeletalMesh", "Bounds", ue3::kEveryGame};
ue3::FieldRef gBoundsOrigin{gBounds, "Origin"};
ue3::FieldRef gBoundsExtent{gBounds, "BoxExtent"};

ue3::FunctionRef gGetMuzzleLocFn{"SFXGame.SFXWeapon.GetMuzzleLoc", ue3::kEveryGame};
ue3::FunctionRef gGetSocketWorldFn{"Engine.SkeletalMeshComponent.GetSocketWorldLocationAndRotation", ue3::kEveryGame};
ue3::FunctionRef gGetRangedWeaponTypeFn{"SFXGame.SFXWeapon.GetRangedWeaponType"};
// The aim error for an accuracy (ME1: BioWeaponRanged.GetPlayerAimError(Accuracy)): ME3's SFXWeapon.GetPlayerAimError takes
// the accuracy too; ME2's takes none and asks SFXWeapon.GetAimError(Accuracy), which is the one with ME1's shape. Each is
// script: the zoomed range is picked by bIsZoomed in GetWeaponAimErrorRange (research/le2-vrik.md "The sights").
#if defined(MEVR_GAME_LE3)
ue3::FunctionRef gGetPlayerAimErrorFn{"SFXGame.SFXWeapon.GetPlayerAimError", ue3::kEveryGame};
#else
ue3::FunctionRef gGetPlayerAimErrorFn{"SFXGame.SFXWeapon.GetAimError", ue3::kEveryGame};
#endif
ue3::FunctionRef gTickFireFn{"SFXGame.SFXWeapon.TickFire"};
ue3::FunctionRef gPawnStartTraceFn{"SFXGame.BioPawn.GetWeaponStartTraceLocation", ue3::kEveryGame};
#endif
ue3::ClassRef gSkeletalMeshComponent{"Engine.SkeletalMeshComponent", ue3::kEveryGame};

// Our muzzle and the native GetMuzzleLoc must agree this closely (Unreal units).
constexpr double kVerifyTolerance = 1.0;
// A weapon whose pose isn't there yet is retried for this many ticks before giving up.
constexpr int kVerifyAttempts = 240;
// The barrel must point within this of the direction from the weapon's origin (its grip) to the
// muzzle; without such a direction (a muzzle at the origin), within this of the mesh's own X.
constexpr double kBarrelMaxDegrees = 60.0;
constexpr double kAxesMaxDegrees = 45.0;
// Grip measurement: the hand holds still when it moved and turned less than this since the last
// tick; a measurement is settled after this many still ticks that agree with each other.
constexpr double kStillUnits = 0.5;
constexpr double kStillDegrees = 1.0;
constexpr int kSettleTicks = 5;
// Until then a provisional grip aims the gun (the owner, 2026-12-05: "when I initially grip a weapon in me1, the initial angle
// is off and then it corrects itself"): a hand bringing the gun up after a grab is never still, so the first draw of each gun
// in a level showed it on the empty hand's pose for about a second (rifle 1.07 s, sniper 1.16 s in the owner's logs of
// 2026-12-04) and then snapped. The provisional grip is two consecutive measurements that agree this closely, the hand moving
// or not: a weapon drawn a tick behind the hand is off by the hand's turn in one tick, about 1 degree, against tens on the empty
// hand's pose. The two ticks keep out the tick the gun still hangs at the holster. A settled measurement replaces it.
constexpr double kProvisionalUnits = 3.0;
constexpr double kProvisionalDegrees = 4.0;
constexpr double kProvisionalMaxUnits = 250.0;  // the muzzle this near the hand bone (a sniper rifle's is 76)
// A settled measurement this far from the kept grip replaces it.
constexpr double kRegripUnits = 1.0;
constexpr double kRegripDegrees = 2.0;
constexpr unsigned kLoggedRegrips = 3;
// Follow check: the muzzle counts as moving above this (units per tick), as still below the
// second; the verdict comes after this many moving ticks with the pose written.
constexpr double kMovingUnits = 1.0;
constexpr double kStillMuzzleUnits = 0.1;
constexpr int kFollowSamples = 40;

ue3::Function* gGetMuzzleLoc = nullptr;
ue3::Function* gGetSocketWorld = nullptr;
ue3::Function* gGetRangedWeaponType = nullptr;
ue3::Function* gGetPlayerAimError = nullptr;  // aimed fire for scoped shots (game/sights)

// A weapon-mesh socket for the off hand, by name (lowercase substrings).
constexpr char const* kOffHandSocketWords[] = {"lefthand", "left_hand", "lhand", "lhik", "offhand", "off_hand", "support",
    "foregrip", "fore_grip", "handguard", "grip_l", "l_grip"};

// A world transform as its origin and unit axes.
struct Frame {
    ik::Vec3 origin;
    ik::Vec3 x;
    ik::Vec3 y;
    ik::Vec3 z;
};

ik::Vec3 V(engine::UnrealVector const& v) {
    return {v.x, v.y, v.z};
}

ik::Vec3 V(ue3::Vector const& v) {
    return {v.x, v.y, v.z};
}

engine::UnrealVector U(ik::Vec3 const& v) {
    return {v.x, v.y, v.z};
}

std::string Text(ik::Vec3 const& v) {
    return std::format("({:.1f}, {:.1f}, {:.1f})", v.x, v.y, v.z);
}

std::string Text3(ik::Vec3 const& v) {
    return std::format("({:.3f}, {:.3f}, {:.3f})", v.x, v.y, v.z);
}

double Degrees(ik::Vec3 const& a, ik::Vec3 const& b) {
    double const lengths = ik::Length(a) * ik::Length(b);
    if (!(lengths > 0.0)) {
        return 180.0;
    }
    return std::acos(std::clamp(ik::Dot(a, b) / lengths, -1.0, 1.0)) * 180.0 / std::numbers::pi;
}

void const* CurrentWorld() {
    return engine::World();
}

std::string FullName(ue3::Object const* object) {
    return ue3::runtime::FullName(object);
}

// `local` (a mesh's component space) through the mesh's LocalToWorld.
Frame WorldFrame(ik::Affine const& localToWorld, ik::Transform const& local) {
    auto const axis = [&](ik::Vec3 v) {
        return ik::Normalize(ik::TransformDirection(localToWorld, ik::Rotate(local.rotation, v)), v);
    };
    return {ik::TransformPoint(localToWorld, local.translation), axis({1.0, 0.0, 0.0}), axis({0.0, 1.0, 0.0}),
        axis({0.0, 0.0, 1.0})};
}

// The socket in its mesh's component space, from the mesh's current pose. Nullopt if the pose
// isn't computed or the skeleton changed.
std::optional<ik::Transform> SocketInMesh(ue3::Object* mesh, engine::skeleton::Socket const& socket) {
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(mesh);
    if (socket.bone < 0 || static_cast<std::size_t>(socket.bone) >= pose.size() ||
        static_cast<int>(pose.size()) != engine::skeleton::RefBoneCount(mesh) ||
        engine::skeleton::RefBoneKey(mesh, socket.bone) != socket.boneKey) {
        return std::nullopt;
    }
    // GetBoneMatrix (0x583540): the bone atom (rotation, translation, scale); the socket's offset
    // comes first (GetSocketWorldLocationAndRotation, 0x584640).
    return ik::Compose(socket.relative, engine::skeleton::ToTransform(pose[socket.bone]));
}

std::optional<Frame> MuzzleFrame(ue3::Object* mesh, engine::skeleton::Socket const& socket) {
    auto const local = SocketInMesh(mesh, socket);
    if (!local) {
        return std::nullopt;
    }
    return WorldFrame(engine::skeleton::LocalToWorld(mesh), *local);
}

enum class Axis { Socket, Mesh };

Muzzle ToMuzzle(Frame const& muzzle, ik::Affine const& meshToWorld, Axis axis) {
    ik::Vec3 barrel = muzzle.x;
    ik::Vec3 up = muzzle.z;
    if (axis == Axis::Mesh) {
        barrel = ik::Normalize(ik::TransformDirection(meshToWorld, {1.0, 0.0, 0.0}), {1.0, 0.0, 0.0});
        up = ik::Normalize(ik::TransformDirection(meshToWorld, {0.0, 0.0, 1.0}), {0.0, 0.0, 1.0});
    }
    up = ik::Normalize(up - barrel * ik::Dot(up, barrel), {0.0, 0.0, 1.0});
    return {U(muzzle.origin), U(barrel), U(up), U(ik::TransformPoint(meshToWorld, {0.0, 0.0, 0.0}))};
}

// This tick's pointers, read from the local player. All live objects.
struct Live {
    ue3::Object* pawn = nullptr;
    ue3::Object* body = nullptr;    // the pawn's SkeletalMeshComponent
    ue3::Object* weapon = nullptr;  // an SFXGame.BioWeaponRanged
    ue3::Object* mesh = nullptr;    // its SkelMeshComp
};

std::optional<Live> LivePointers(std::string& why) {
    if (!ue3::runtime::Up()) {
        why = "our reflection layer is off (see the 'reflect:' log lines)";
        return std::nullopt;
    }
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    ue3::Object* const body = player::Mesh(pawn);
    if (pawn == nullptr || body == nullptr || player::SkeletalMesh(body) == nullptr) {
        why = "no player body";
        return std::nullopt;
    }
    ue3::Object* const weapon = gPawnWeapon.Read<ue3::Object*>(pawn).value_or(nullptr);
    if (weapon == nullptr) {
        why = "no weapon";
        return std::nullopt;
    }
    if (!ue3::IsA(weapon, gBioWeaponRanged)) {
        why = std::format("{} isn't a ranged weapon", FullName(weapon));
        return std::nullopt;
    }
    ue3::Object* const mesh = gSkelMeshComp.Read<ue3::Object*>(weapon).value_or(nullptr);
    if (mesh == nullptr || !ue3::IsA(mesh, gSkeletalMeshComponent) || player::SkeletalMesh(mesh) == nullptr) {
        why = std::format("{} has no skeletal mesh", FullName(weapon));
        return std::nullopt;
    }
    return Live{pawn, body, weapon, mesh};
}

// The weapon looked at last: compared by address only, everything else re-read live.
struct Resolved {
    ue3::Object const* weapon = nullptr;
    ue3::Object const* mesh = nullptr;
    ue3::Object const* asset = nullptr;
    void const* world = nullptr;
    std::uint64_t socketName = 0;
    engine::skeleton::Socket socket;
    Axis axis = Axis::Socket;
    bool verified = false;
    bool failed = false;
    int attempts = 0;
    std::string name;
    int rangedType = -1;  // RangedType
    std::optional<engine::skeleton::Socket> offHand;  // a socket for the off hand (support grip)
    bool box = false;         // the muzzle is an end of the model's box (no muzzle socket: FallbackMuzzle)
    bool boxChecked = false;  // ...and that end was checked against the arm holding it (BoxEndCheck)
#if defined(MEVR_GAME_LE2)
    std::optional<engine::skeleton::Socket> ammoSocket;
#endif
};
std::optional<Resolved> gResolved;

// The body's right hand, per skeleton asset.
struct Body {
    ue3::Object const* asset = nullptr;
    int boneCount = 0;
    int hand = -1;
    std::vector<int> parents;
    std::vector<std::string> names;
};
std::optional<Body> gBody;

// Grips measured before, per weapon mesh asset, body asset and holding bone, in this world: a gun drawn
// again is aimed at once instead of after the hand has held still for a moment (2026-10-22: a left grip
// squeezed in that gap, right after a draw, found no gun to hold). A still measurement that differs
// replaces it as before. Cleared when the world changes (assets can move).
struct CachedGrip {
    ue3::Object const* weaponAsset = nullptr;
    ue3::Object const* bodyAsset = nullptr;
    int bone = -1;
    Grip grip;
};
std::array<CachedGrip, 8> gGripCache{};
std::size_t gGripCacheNext = 0;
void const* gGripCacheWorld = nullptr;

bool gHeld = false;
int gHeldBone = -1;
std::optional<Grip> gGrip;
bool gGripProvisional = false;  // gGrip is a moving hand's (kProvisionalUnits), not yet settled
std::optional<Grip> gLastMeasure;
std::optional<Frame> gLastHand;
int gStillTicks = 0;
unsigned gRegrips = 0;

struct Follow {
    std::optional<ik::Vec3> lastExpected;
    std::uint64_t lastWrites = 0;
    int moving = 0;
    double sumMoved = 0.0;
    double sumNow = 0.0;
    double maxNow = 0.0;
    double sumPrev = 0.0;
    int still = 0;
    double sumStill = 0.0;
    bool logged = false;
    // Heartbeat window.
    int windowMoving = 0;
    double windowSumNow = 0.0;
    double windowMaxNow = 0.0;
    double windowSumPrev = 0.0;
};
Follow gFollow;

std::string BoneName(Body const& body, int bone) {
    return bone >= 0 && static_cast<std::size_t>(bone) < body.names.size() ? std::format("{}({})", body.names[bone], bone)
                                                                              : std::format("#{}", bone);
}

Body const* BodySkeleton(ue3::Object* body) {
    ue3::Object const* const asset = player::SkeletalMesh(body);
    int const count = engine::skeleton::RefBoneCount(body);
    if (gBody && gBody->asset == asset && gBody->boneCount == count) {
        return &*gBody;
    }
    gBody.reset();
    auto bones = engine::skeleton::ReadRefSkeleton(body);
    if (!bones) {
        return nullptr;
    }
    auto const chain = ik::FindArmChain(bones->names, bones->parents, 1);
    gBody = Body{asset, count, chain ? chain->hand : -1, std::move(bones->parents), std::move(bones->names)};
    return &*gBody;
}

// `bone` is `ancestor` or hangs below it.
bool Under(Body const& body, int bone, int ancestor) {
    int const count = static_cast<int>(body.parents.size());
    for (int b = bone, guard = 0; b >= 0 && b < count && guard < 512; b = body.parents[b], ++guard) {
        if (b == ancestor) {
            return true;
        }
    }
    return false;
}

void ResetGripMeasurement() {
    gLastMeasure.reset();
    gLastHand.reset();
    gStillTicks = 0;
}

void RememberGrip(void const* world, ue3::Object const* weaponAsset, ue3::Object const* bodyAsset, int bone, Grip const& grip) {
    if (world != gGripCacheWorld) {
        gGripCache = {};
        gGripCacheWorld = world;
    }
    for (CachedGrip& cached : gGripCache) {
        if (cached.weaponAsset == weaponAsset && cached.bodyAsset == bodyAsset && cached.bone == bone) {
            cached.grip = grip;
            return;
        }
    }
    gGripCache[gGripCacheNext] = {weaponAsset, bodyAsset, bone, grip};
    gGripCacheNext = (gGripCacheNext + 1) % gGripCache.size();
}

std::optional<Grip> RecallGrip(void const* world, ue3::Object const* weaponAsset, ue3::Object const* bodyAsset, int bone) {
    if (world != gGripCacheWorld || weaponAsset == nullptr || bodyAsset == nullptr) {
        return std::nullopt;
    }
    for (CachedGrip const& cached : gGripCache) {
        if (cached.weaponAsset == weaponAsset && cached.bodyAsset == bodyAsset && cached.bone == bone) {
            return cached.grip;
        }
    }
    return std::nullopt;
}

void Forget() {
    gResolved.reset();
    gHeld = false;
    gHeldBone = -1;
    gGrip.reset();
    gGripProvisional = false;
    gRegrips = 0;
    ResetGripMeasurement();
    gFollow = {};
}

// Diagnostic, once per weapon: whether a native with struct out parameters (OutLocation,
// OutRotation) returns them through ProcessEvent, and the engine's socket rotation against ours.
void LogSocketNative(ue3::Object* mesh, ue3::Name socket, Frame const& ours) {
    if (gGetSocketWorld == nullptr) {
        return;
    }
    // The function's own parameter block (never a generated wrapper).
    ue3::Params parms(ue3::runtime::Get(), gGetSocketWorld);
    parms.Set("InSocketName", socket);
    parms.Set("Space", std::int32_t{0});  // world
    ue3::runtime::Call(mesh, gGetSocketWorld, parms);
    ik::Vec3 const location = V(parms.Get<ue3::Vector>("OutLocation").value_or(ue3::Vector{}));
    ue3::Rotator const rotation = parms.Get<ue3::Rotator>("OutRotation").value_or(ue3::Rotator{});
    engine::Basis const axes = engine::ToBasis(engine::UnrealRotation{rotation.pitch, rotation.yaw, rotation.roll});
    bool const unbound = location.x == 0.0 && location.y == 0.0 && location.z == 0.0;
    log::Info("weapon: GetSocketWorldLocationAndRotation through ProcessEvent returned {}, location {} ({:.2f} units from ours), "
              "rotation X {:.1f} degrees and Z {:.1f} degrees from ours{}",
        parms.ReturnBool().value_or(false), Text(location), ik::Length(location - ours.origin), Degrees(V(axes.forward), ours.x),
        Degrees(V(axes.up), ours.z), unbound ? " (out parameters not bound through ProcessEvent)" : "");
}

char const* TypeName(int type) {
    switch (type) {
    case 0: return "pistol";
    case 1: return "shotgun";
    case 2: return "assault rifle";
    case 3: return "sniper rifle";
    case 4: return "SMG";
    case 5: return "heavy weapon";
    default: return "unknown type";
    }
}

// Resolve the weapon family and the mesh sockets used by sights and the support grip.
void DescribeForSupport(Live const& live, Resolved& r) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (ue3::IsA(live.weapon, gSniperRifle)) {
        r.rangedType = static_cast<int>(RangedType::Sniper);
    } else if (ue3::IsA(live.weapon, gAssaultRifle)) {
        r.rangedType = static_cast<int>(RangedType::AssaultRifle);
    } else if (ue3::IsA(live.weapon, gHeavyPistol)) {
        r.rangedType = static_cast<int>(RangedType::Pistol);
    } else if (ue3::IsA(live.weapon, gShotgun)) {
        r.rangedType = static_cast<int>(RangedType::Shotgun);
    } else if (ue3::IsA(live.weapon, gSmg)) {
        r.rangedType = static_cast<int>(RangedType::Smg);
    } else if (ue3::IsA(live.weapon, gHeavyWeapon)) {
        r.rangedType = static_cast<int>(RangedType::Heavy);
    }
#else
    if (gGetRangedWeaponType != nullptr) {
        ue3::Params parms(ue3::runtime::Get(), gGetRangedWeaponType);
        parms.Set("ReturnValue", std::uint8_t{0xFF});
        ue3::runtime::Call(live.weapon, gGetRangedWeaponType, parms);  // directly: never a generated wrapper
        std::uint8_t const type = parms.Return<std::uint8_t>().value_or(0xFF);
        r.rangedType = type <= 3 ? type : -1;
    }
#endif
    std::string list;
    std::string chosen;
    for (auto const& named : engine::skeleton::Sockets(live.mesh)) {
        std::string const name = ue3::runtime::NameText(named.name);
#if defined(MEVR_GAME_LE2)
        if (name == "Ammo") r.ammoSocket = named.socket;  // SFXWeapon.EnableAmmoPowerHologram
#endif
        list += std::format("{}{} on {} at {}", list.empty() ? "" : "; ", name,
            ue3::runtime::NameText(named.socket.boneKey), Text(named.socket.relative.translation));
        if (named.name == r.socketName || r.offHand) {
            continue;
        }
        std::string lower = name;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        for (char const* word : kOffHandSocketWords) {
            if (lower.find(word) != std::string::npos) {
                r.offHand = named.socket;
                chosen = name;
                break;
            }
        }
    }
    log::Info("weapon: {} ({}); mesh sockets: {}; off-hand socket: {}", r.name, TypeName(r.rangedType),
        list.empty() ? std::string("none") : list, chosen.empty() ? std::string("none by name") : chosen);
}

// Muzzle sockets by name, for a model without the weapon's own MuzzleSocketName (ME2's heavy weapons all name 'Flash_2', but
// the missile launcher's model HVYb has only Flash_1 and the grenade launcher's HVYa no socket at all: the game's own
// GetMuzzleLoc then answers the right hand socket plus FireOffset, research/le2-vrik.md "Heavy weapons").
constexpr char const* kMuzzleSocketFallbacks[] = {"Flash_1", "Flash_2", "Tracer"};

// A box end (below) decided per model: which end of its box the barrel points to, from the arm holding it (BoxEndCheck), kept
// for the world so a gun drawn again starts with the right one (its cached grip was measured with it).
struct BoxEnd {
    ue3::Object const* asset = nullptr;
    bool back = false;
};
std::array<BoxEnd, 4> gBoxEnds{};
std::size_t gBoxEndNext = 0;
void const* gBoxEndWorld = nullptr;

std::optional<bool> BoxEndOf(void const* world, ue3::Object const* asset) {
    if (world != gBoxEndWorld) {
        gBoxEnds = {};
        gBoxEndWorld = world;
    }
    for (BoxEnd const& end : gBoxEnds) {
        if (end.asset == asset && asset != nullptr) {
            return end.back;
        }
    }
    return std::nullopt;
}

void RememberBoxEnd(ue3::Object const* asset, bool back) {
    for (BoxEnd& end : gBoxEnds) {
        if (end.asset == asset) {
            end.back = back;
            return;
        }
    }
    gBoxEnds[gBoxEndNext] = {asset, back};
    gBoxEndNext = (gBoxEndNext + 1) % gBoxEnds.size();
}

// One end of the model's reference box on its root bone, its X along the barrel: the front (+X, the model's own axes) or the
// back (-X, turned half round Z). Nullopt if the pose or the box isn't there yet.
std::optional<engine::skeleton::Socket> BoxMuzzle(Live const& live, bool back, ik::Vec3& at) {
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(live.mesh);
    ue3::Object* const asset = player::SkeletalMesh(live.mesh);
    void* const boundsAt = asset != nullptr ? gBounds.Address(asset) : nullptr;
    ue3::Vector const* const origin = gBoundsOrigin.In<ue3::Vector>(boundsAt);
    ue3::Vector const* const extent = gBoundsExtent.In<ue3::Vector>(boundsAt);
    if (pose.empty() || origin == nullptr || extent == nullptr || !(extent->x > 1.0f) ||
        static_cast<int>(pose.size()) != engine::skeleton::RefBoneCount(live.mesh)) {
        return std::nullopt;
    }
    ik::Transform end;
    end.translation = {static_cast<double>(origin->x) + (back ? -1.0 : 1.0) * extent->x, origin->y, origin->z};
    if (back) {
        end.rotation = ik::Quat{0.0, 0.0, 1.0, 0.0};  // half a turn about Z: X to -X, Z kept
    }
    at = end.translation;
    engine::skeleton::Socket socket;
    socket.bone = 0;
    socket.boneKey = engine::skeleton::RefBoneKey(live.mesh, 0);
    socket.relative = ik::Relative(end, engine::skeleton::ToTransform(pose[0]));
    socket.relative.scale = 1.0;
    return socket;
}

// A muzzle for a model with none of the weapon's own: a muzzle-named socket, else an end of the model's reference box (the
// front, +X, as every heavy weapon's sockets lie along +X of its root, until the arm holding it says otherwise: BoxEndCheck).
// Nullopt if the pose or the box isn't there yet. `how` says which; `box` whether it is the box's.
std::optional<engine::skeleton::Socket> FallbackMuzzle(Live const& live, void const* world, std::string& how, bool& box) {
    box = false;
    for (auto const& named : engine::skeleton::Sockets(live.mesh)) {
        std::string const name = ue3::runtime::NameText(named.name);
        for (char const* fallback : kMuzzleSocketFallbacks) {
            if (name == fallback) {
                how = std::format("its socket '{}'", name);
                return named.socket;
            }
        }
    }
    std::optional<bool> const decided = BoxEndOf(world, player::SkeletalMesh(live.mesh));
    bool const back = decided.value_or(false);
    ik::Vec3 at;
    auto socket = BoxMuzzle(live, back, at);
    if (!socket) {
        return std::nullopt;
    }
    box = true;
    how = std::format("the {} of its model's box at {} (no muzzle-named socket{})", back ? "back (-X)" : "front (+X)", Text(at),
        decided ? ", the end found when it was last held" : "; checked against the arm once in the hand");
    return socket;
}

// Checks the weapon's muzzle against the engine's and picks the barrel axis (logged). Leaves
// `r` pending if the weapon's pose isn't there yet.
void Verify(Live const& live, Resolved& r) {
    ++r.attempts;
    std::string socketText = ue3::runtime::NameText(r.socketName);
    auto socket = engine::skeleton::FindSocket(live.mesh, r.socketName);
    // The game's own muzzle isn't on the model: ours stands in, and the native GetMuzzleLoc (the hand's socket then) is only
    // logged against it. HandAim spawns the player's projectiles at it (SFXWeapon.GetPhysicalFireStartLoc).
    bool fallback = false;
    if (!socket) {
        std::string how;
        bool box = false;
        socket = FallbackMuzzle(live, r.world, how, box);
        r.box = box;
        r.boxChecked = box && BoxEndOf(r.world, r.asset).has_value();
        if (!socket) {
            if (r.attempts >= kVerifyAttempts) {
                r.failed = true;
                log::Warn("weapon: {}: muzzle socket '{}' not found on {}, and no stand-in (no muzzle-named socket, its pose or "
                          "its box missing): shots and the hand keep the controller's aim",
                    r.name, socketText, FullName(player::SkeletalMesh(live.mesh)));
            }
            return;
        }
        fallback = true;
        log::Info("weapon: {}: muzzle socket '{}' not on {}: its muzzle is {}", r.name, socketText,
            FullName(player::SkeletalMesh(live.mesh)), how);
        socketText = std::format("{} (stand-in)", how);
    }
    r.socket = *socket;
    auto const frame = MuzzleFrame(live.mesh, *socket);
    if (!frame) {
        if (r.attempts >= kVerifyAttempts) {
            r.failed = true;
            log::Warn("weapon: {}: its pose never appeared; shots and the hand keep the controller's aim", r.name);
        }
        return;
    }
    if (gGetMuzzleLoc == nullptr) {
        r.failed = true;
        log::Warn("weapon: BioWeaponRanged.GetMuzzleLoc not found: can't verify the muzzle; no weapon aim");
        return;
    }
    // The engine's own answer (a plain return value, which ProcessEvent passes back). Called
    // directly: the SDK's wrappers corrupt FunctionFlags (CLAUDE.md).
    ue3::Params parms(ue3::runtime::Get(), gGetMuzzleLoc);
    float const unset = std::numeric_limits<float>::max();
    parms.Set("ReturnValue", ue3::Vector{unset, unset, unset});
    ue3::runtime::Call(live.weapon, gGetMuzzleLoc, parms);
    ue3::Vector const returned = parms.Return<ue3::Vector>().value_or(ue3::Vector{unset, unset, unset});
    ik::Vec3 const native = V(returned);
    double const error = ik::Length(native - frame->origin);
    bool const match = returned.x != unset && error <= kVerifyTolerance;
    ik::Vec3 const offset = socket->relative.translation;
    log::Info("weapon: {} (mesh {}): muzzle socket '{}' on bone {}({}), offset {}: muzzle {} vs GetMuzzleLoc {}: {} ({:.2f} units)",
        r.name, FullName(player::SkeletalMesh(live.mesh)), socketText,
        ue3::runtime::NameText(socket->boneKey), socket->bone, Text(offset), Text(frame->origin), Text(native),
        fallback ? "not compared (the game's answer is the hand's socket)" : match ? "match" : "MISMATCH", error);
    if (!match && !fallback) {
        r.failed = true;
        log::Warn("weapon: {}: muzzle not verified; shots and the hand keep the controller's aim", r.name);
        return;
    }
    if (!fallback) {
        LogSocketNative(live.mesh, ue3::Name::FromKey(r.socketName), *frame);
    }

    // The barrel: the socket's X, unless that points away from the muzzle's side of the weapon.
    ik::Affine const meshToWorld = engine::skeleton::LocalToWorld(live.mesh);
    ik::Vec3 const origin = ik::TransformPoint(meshToWorld, {0.0, 0.0, 0.0});
    ik::Vec3 const meshX = ik::Normalize(ik::TransformDirection(meshToWorld, {1.0, 0.0, 0.0}), {1.0, 0.0, 0.0});
    ik::Vec3 const toMuzzle = frame->origin - origin;
    double const socketAngle = Degrees(frame->x, toMuzzle);
    double const meshAngle = Degrees(meshX, toMuzzle);
    double const apart = Degrees(frame->x, meshX);
    bool const reference = ik::Length(toMuzzle) >= 2.0;
    char const* choice = nullptr;
    if (reference ? socketAngle <= kBarrelMaxDegrees : apart <= kAxesMaxDegrees) {
        r.axis = Axis::Socket;
        choice = "the muzzle socket's X axis";
    } else if (reference && meshAngle <= kBarrelMaxDegrees) {
        r.axis = Axis::Mesh;
        choice = "the weapon mesh's X axis (the socket's points elsewhere)";
    }
    log::Info("weapon: barrel: {} (socket X {:.0f} and mesh X {:.0f} degrees from the origin-to-muzzle direction, {:.0f} degrees "
              "apart; the muzzle is {:.1f} units from the weapon's origin)",
        choice != nullptr ? choice : "NONE fits", socketAngle, meshAngle, apart, ik::Length(toMuzzle));
    if (choice == nullptr) {
        r.failed = true;
        log::Warn("weapon: {}: no barrel axis; shots and the hand keep the controller's aim", r.name);
        return;
    }
    ue3::Object* const attached = gWeaponMesh.Read<ue3::Object*>(live.weapon).value_or(nullptr);
    if (attached != live.mesh) {
        log::Info("weapon: {}: its attached mesh ({}) isn't its muzzle mesh; held only if the muzzle mesh hangs on the hand",
            r.name, FullName(attached));
    }
    r.verified = true;
    DescribeForSupport(live, r);
}

// The right hand bone the gun hangs on, as written: Shepard's own, or with the gun in the left hand (research/89) the one the bone
// writer carried the gun with (engine::bone_pose::MirroredGunHand), his own right hand being the free one then. Before the
// writer's first such write the gun still rides on his right hand: that one.
ik::Transform GunHand(ue3::Object const* body, std::span<engine::skeleton::BoneAtom const> pose, int hand) {
    if (vr::controllers::Latest().gunInLeft) {
        if (auto const carried = engine::bone_pose::MirroredGunHand(body)) {
            return *carried;
        }
    }
    return engine::skeleton::ToTransform(pose[static_cast<std::size_t>(hand)]);
}

// A box muzzle (FallbackMuzzle) checked once the gun hangs in the hand: the game's animation holds a gun with its barrel
// forward along the forearm, so a barrel toward the elbow is the box's other end (ME2's grenade launcher, HVYa: its model's X
// points back; the owner, 2026-11-29: "angled backwards"). True if the muzzle changed (the grip is measured again).
bool BoxEndCheck(Live const& live, Body const& body) {
    Resolved& r = *gResolved;
    if (!r.box || r.boxChecked || vr::controllers::Latest().gunInLeft) {
        return false;
    }
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(live.body);
    int const hand = body.hand;
    int const elbow = hand >= 0 && static_cast<std::size_t>(hand) < body.parents.size() ? body.parents[hand] : -1;
    if (elbow < 0 || static_cast<std::size_t>(hand) >= pose.size() || static_cast<std::size_t>(elbow) >= pose.size()) {
        return false;
    }
    ik::Affine const bodyToWorld = engine::skeleton::LocalToWorld(live.body);
    ik::Vec3 const forearm = ik::TransformPoint(bodyToWorld, engine::skeleton::ToTransform(pose[hand]).translation) -
        ik::TransformPoint(bodyToWorld, engine::skeleton::ToTransform(pose[elbow]).translation);
    auto const frame = MuzzleFrame(live.mesh, r.socket);
    if (ik::Length(forearm) < 1.0 || !frame) {
        return false;
    }
    Muzzle const muzzle = ToMuzzle(*frame, engine::skeleton::LocalToWorld(live.mesh), r.axis);
    double const degrees = Degrees(V(muzzle.barrel), forearm);
    bool const back = degrees > 90.0;
    r.boxChecked = true;
    RememberBoxEnd(r.asset, back);
    log::Info("weapon: {}: the box's front points {:.0f} degrees from the forearm ({} to {}): {}", r.name, degrees,
        BoneName(body, elbow), BoneName(body, hand),
        back ? "toward the elbow, so its muzzle is the box's back end (the model's X points back)" : "forward: its muzzle stays");
    if (!back) {
        return false;
    }
    ik::Vec3 at;
    auto const socket = BoxMuzzle(live, true, at);
    if (!socket) {
        return false;
    }
    r.socket = *socket;
    gGrip.reset();
    gGripProvisional = false;
    ResetGripMeasurement();
    gFollow = {};
    log::Info("weapon: {}: its muzzle is now the back of its model's box at {}", r.name, Text(at));
    return true;
}

// The grip: muzzle, barrel and up in the right hand bone's axes, measured while the hand holds
// still (so a weapon updated before or after the hand reads the same) and kept once it settles.
void MeasureGrip(Live const& live, Body const& body, Muzzle const& muzzle) {
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(live.body);
    if (body.hand < 0 || static_cast<std::size_t>(body.hand) >= pose.size()) {
        return;
    }
    ik::Transform const hand = GunHand(live.body, pose, body.hand);
    ik::Affine const bodyToWorld = engine::skeleton::LocalToWorld(live.body);
    auto const worldToBody = ik::InverseAffine(bodyToWorld);
    if (!worldToBody) {
        return;
    }
    Frame const handWorld = WorldFrame(bodyToWorld, hand);
    bool const still = gLastHand && ik::Length(handWorld.origin - gLastHand->origin) < kStillUnits &&
        Degrees(handWorld.x, gLastHand->x) < kStillDegrees && Degrees(handWorld.z, gLastHand->z) < kStillDegrees;
    gLastHand = handWorld;

    ik::Quat const toHand = ik::Conjugate(hand.rotation);
    double const inverseScale = hand.scale > 1e-6 ? 1.0 / hand.scale : 1.0;
    ik::Vec3 const muzzleInBody = ik::TransformPoint(*worldToBody, V(muzzle.location));
    Grip grip;
    grip.barrel = ik::Normalize(ik::Rotate(toHand, ik::TransformDirection(*worldToBody, V(muzzle.barrel))), {1.0, 0.0, 0.0});
    ik::Vec3 const up = ik::Normalize(ik::Rotate(toHand, ik::TransformDirection(*worldToBody, V(muzzle.up))), {0.0, 0.0, 1.0});
    grip.up = ik::Normalize(up - grip.barrel * ik::Dot(up, grip.barrel), {0.0, 0.0, 1.0});
    grip.muzzle = ik::Rotate(toHand, muzzleInBody - hand.translation) * inverseScale;

    auto const sameGrip = [](Grip const& a, Grip const& b, double units, double degrees) {
        return ik::Length(a.muzzle - b.muzzle) < units && Degrees(a.barrel, b.barrel) < degrees && Degrees(a.up, b.up) < degrees;
    };
    bool const agrees = gLastMeasure && sameGrip(grip, *gLastMeasure, kStillUnits, kStillDegrees);
    bool const roughlyAgrees = gLastMeasure && sameGrip(grip, *gLastMeasure, kProvisionalUnits, kProvisionalDegrees);
    gLastMeasure = grip;
    gStillTicks = still && agrees ? gStillTicks + 1 : 0;
    auto const describe = [&] {
        return std::format("barrel {}, up {}, muzzle {} ({:.1f} units from the {} bone)", Text3(grip.barrel), Text3(grip.up),
            Text(grip.muzzle), ik::Length(grip.muzzle), BoneName(body, body.hand));
    };
    if (gStillTicks < kSettleTicks) {
        if (!gGrip && roughlyAgrees && ik::Length(grip.muzzle) < kProvisionalMaxUnits) {
            gGrip = grip;
            gGripProvisional = true;
            log::Info("weapon: grip taken from a moving hand (provisional, until the hand holds still): {}", describe());
        }
        return;
    }
    std::string const text = describe();
    if (!gGrip) {
        gGrip = grip;
        log::Info("weapon: grip measured in the right hand's axes: {}", text);
    } else if (gGripProvisional) {
        log::Info("weapon: grip settled, {:.1f} units and {:.1f} degrees from the provisional one: {}",
            ik::Length(grip.muzzle - gGrip->muzzle), Degrees(grip.barrel, gGrip->barrel), text);
        gGrip = grip;
    } else if (!sameGrip(grip, *gGrip, kRegripUnits, kRegripDegrees)) {
        if (++gRegrips <= kLoggedRegrips) {
            log::Info("weapon: grip moved by {:.1f} units, {:.1f} degrees; now {}", ik::Length(grip.muzzle - gGrip->muzzle),
                Degrees(grip.barrel, gGrip->barrel), text);
        }
        gGrip = grip;
    } else {
        return;
    }
    gGripProvisional = false;
    if (gResolved) {
        RememberGrip(gResolved->world, gResolved->asset, body.asset, gHeldBone, *gGrip);
    }
}

// Does the weapon follow the written hand in the same frame? The muzzle where the engine put it
// (the weapon mesh's LocalToWorld) against where the body's current pose (our write, if any) and
// the attachment put it, this tick and last tick. Only ticks whose pose our writer wrote count.
void CheckFollow(Live const& live, Body const& body, engine::skeleton::Attachment const& attachment, Frame const& actual) {
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(live.body);
    auto const socket = SocketInMesh(live.mesh, gResolved->socket);
    if (static_cast<std::size_t>(attachment.bone) >= pose.size() || !socket) {
        return;
    }
    // The attachment's offset first, then its bone (scale dropped) [verify: the log's still error].
    ik::Transform bone = engine::skeleton::ToTransform(pose[attachment.bone]);
    bone.scale = 1.0;
    ik::Vec3 const expected = ik::TransformPoint(engine::skeleton::LocalToWorld(live.body),
        ik::Apply(ik::Compose(attachment.relative, bone), socket->translation));
    std::uint64_t const writes = engine::bone_pose::TotalWrites();
    bool const written = writes != gFollow.lastWrites;
    gFollow.lastWrites = writes;
    std::optional<ik::Vec3> const last = gFollow.lastExpected;
    gFollow.lastExpected = expected;
    if (!written || !last) {
        return;
    }
    double const now = ik::Length(actual.origin - expected);
    double const previous = ik::Length(actual.origin - *last);
    double const moved = ik::Length(expected - *last);
    if (moved < kStillMuzzleUnits) {
        ++gFollow.still;
        gFollow.sumStill += now;
    } else if (moved >= kMovingUnits) {
        ++gFollow.moving;
        gFollow.sumMoved += moved;
        gFollow.sumNow += now;
        gFollow.maxNow = std::max(gFollow.maxNow, now);
        gFollow.sumPrev += previous;
        ++gFollow.windowMoving;
        gFollow.windowSumNow += now;
        gFollow.windowMaxNow = std::max(gFollow.windowMaxNow, now);
        gFollow.windowSumPrev += previous;
    }
    if (gFollow.logged || gFollow.moving < kFollowSamples) {
        return;
    }
    gFollow.logged = true;
    double const meanNow = gFollow.sumNow / gFollow.moving;
    double const meanPrev = gFollow.sumPrev / gFollow.moving;
    double const meanStill = gFollow.still > 0 ? gFollow.sumStill / gFollow.still : -1.0;
    double const allowed = std::max(0.5, (meanStill >= 0.0 ? meanStill : 0.0) + 0.5);
    char const* const verdict = meanNow <= allowed ? "follows the written hand in the same frame"
        : meanPrev < 0.5 * meanNow                 ? "LAGS one tick behind the written hand"
                                                   : "does NOT follow the written hand";
    log::Info("weapon: follow check, attached to {} ({} moving ticks, {:.1f} units per tick): muzzle vs the written hand + "
              "attachment {:.2f} avg / {:.2f} max units, vs last tick's hand {:.2f}; holding still {:.2f} ({} ticks): {}",
        BoneName(body, attachment.bone), gFollow.moving, gFollow.sumMoved / gFollow.moving, meanNow, gFollow.maxNow, meanPrev,
        meanStill, gFollow.still, verdict);
}

// The gun kick in the drawn pose (engine::bone_pose::WrittenGunKicks, game/gun_kick, research/24 section 8): what we read of the
// gun is taken back to where the controller holds it, so the aim ray, the shots and the sights never see the kick. The pose is
// the writer's latest call's; a weapon whose transform the engine updated late (a deferred attachment update) still shows the
// call before's: the sample whose written right hand turns the grip's barrel onto the drawn barrel is the one the gun shows.
struct DrawnKick {
    ik::gun_kick::Written kick;
    ik::Affine bodyToWorld;
    ik::Affine worldToBody;
};

// Heartbeat: readings that had a kick taken out, how many by the call before's sample, and how well the chosen sample's written
// hand explained the drawn barrel (degrees; the grip's own accuracy when the gun follows the written hand).
struct KickReads {
    unsigned reads = 0;
    unsigned previous = 0;
    double maxResidual = 0.0;
};
KickReads gKickReads;

std::optional<DrawnKick> SelectKick(Live const& live, ik::Vec3 const& drawnBarrel) {
    engine::bone_pose::KickSamples const s = engine::bone_pose::WrittenGunKicks();
    if (s.mesh == nullptr || s.mesh != live.body || (!s.latest.kicked && !s.previous.kicked)) {
        return std::nullopt;
    }
    ik::Affine const bodyToWorld = engine::skeleton::LocalToWorld(live.body);
    auto const worldToBody = ik::InverseAffine(bodyToWorld);
    if (!worldToBody) {
        return std::nullopt;
    }
    engine::bone_pose::KickSample const* chosen = &s.latest;
    if (gGrip && s.latest.posed && s.previous.posed) {
        ik::Vec3 const barrel = ik::Normalize(ik::TransformDirection(*worldToBody, drawnBarrel), {1.0, 0.0, 0.0});
        double const latest = Degrees(barrel, ik::Rotate(s.latest.hand, gGrip->barrel));
        double const previous = Degrees(barrel, ik::Rotate(s.previous.hand, gGrip->barrel));
        if (previous < latest) {
            chosen = &s.previous;
            ++gKickReads.previous;
        }
        gKickReads.maxResidual = std::max(gKickReads.maxResidual, std::min(latest, previous));
    }
    if (!chosen->kicked) {
        return std::nullopt;
    }
    ++gKickReads.reads;
    return DrawnKick{chosen->kick, bodyToWorld, *worldToBody};
}

ik::Vec3 UnkickPoint(DrawnKick const& k, ik::Vec3 const& world) {
    return ik::TransformPoint(k.bodyToWorld, ik::gun_kick::UnkickPoint(k.kick, ik::TransformPoint(k.worldToBody, world)));
}

ik::Vec3 UnkickDirection(DrawnKick const& k, ik::Vec3 const& world) {
    return ik::Normalize(ik::TransformDirection(k.bodyToWorld, ik::gun_kick::UnkickDirection(k.kick, ik::TransformDirection(k.worldToBody, world))),
        world);
}

Muzzle Unkicked(Muzzle const& drawn, DrawnKick const& k) {
    return {U(UnkickPoint(k, V(drawn.location))), U(UnkickDirection(k, V(drawn.barrel))), U(UnkickDirection(k, V(drawn.up))),
        U(UnkickPoint(k, V(drawn.origin)))};
}

// The held, verified weapon as drawn now and the kick in it: what Current, the model's points and the bones read.
struct Reading {
    Live live;
    Muzzle drawn;
    std::optional<DrawnKick> kick;
};

std::optional<Reading> ReadHeld() {
    if (!gResolved || !gResolved->verified || !gHeld) {
        return std::nullopt;
    }
    std::string why;
    auto const live = LivePointers(why);
    if (!live || live->weapon != gResolved->weapon || live->mesh != gResolved->mesh ||
        player::SkeletalMesh(live->mesh) != gResolved->asset) {
        return std::nullopt;
    }
    // Still in the hand: it can be put away between two ticks.
    auto const attachment = engine::skeleton::FindAttachment(live->body, live->mesh);
    if (!attachment || attachment->bone != gHeldBone) {
        return std::nullopt;
    }
    auto const frame = MuzzleFrame(live->mesh, gResolved->socket);
    if (!frame) {
        return std::nullopt;
    }
    Muzzle const drawn = ToMuzzle(*frame, engine::skeleton::LocalToWorld(live->mesh), gResolved->axis);
    return Reading{*live, drawn, SelectKick(*live, V(drawn.barrel))};
}

#endif  // trilogy reflected weapon adapter

} // namespace

bool TryStartup() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (!ue3::runtime::Up()) {
        log::Warn("weapon: off: our reflection layer is off (see the 'reflect:' log lines)");
        return false;
    }
    if (!engine::skeleton::Supported()) {
        SetStatus("skeletal element layout unverified; weapon pose unavailable");
        return false;
    }
    gGetMuzzleLoc = gGetMuzzleLocFn.Get();
    gGetSocketWorld = gGetSocketWorldFn.Get();
    gGetRangedWeaponType = gGetRangedWeaponTypeFn.Get();
    gGetPlayerAimError = gGetPlayerAimErrorFn.Get();
    // Research: where the natives behind the fire path live, to tie the code reading (TickFire's
    // body at 0xC621E0, GetMuzzleLoc's at 0xC59870) to the script functions.
    auto const base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    auto const where = [base](ue3::Function* function) {
        return function != nullptr
            ? std::format("exe+0x{:X}", reinterpret_cast<std::uintptr_t>(ue3::runtime::Get().NativeFunc(function)) - base)
            : std::string("not found");
    };
#if defined(MEVR_GAME_LE1)
    log::Info("weapon: natives: BioWeaponRanged.GetMuzzleLoc {}, BioWeaponRanged.TickFire {}, BioPawn.GetWeaponStartTraceLocation {}, "
              "SkeletalMeshComponent.GetSocketWorldLocationAndRotation {}",
        where(gGetMuzzleLoc), where(gTickFireFn.Get()), where(gPawnStartTraceFn.Get()), where(gGetSocketWorld));
#else
    (void)where;
    log::Info("weapon: SFXWeapon.GetMuzzleLoc {}, SkeletalMeshComponent.GetSocketWorldLocationAndRotation {} (sequel guns: "
              "SFXWeapon, the model its Mesh)", gGetMuzzleLoc != nullptr ? "found" : "not found",
        gGetSocketWorld != nullptr ? "found" : "not found");
#endif
    return gGetMuzzleLoc != nullptr;
#else
    return false;
#endif
}

void Tick(bool wanted) {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (!wanted) {
        if (gResolved) {
            Forget();
        }
        SetStatus("off");
        return;
    }
    std::string why;
    auto const live = LivePointers(why);
    if (!live) {
        if (gResolved) {
            Forget();
        }
        SetStatus(why);
        return;
    }
    std::uint64_t const socketName = gMuzzleSocketName.Read<ue3::Name>(live->weapon).value_or(ue3::Name{}).Key();
    void const* const world = CurrentWorld();
    ue3::Object const* const asset = player::SkeletalMesh(live->mesh);
    if (!gResolved || gResolved->weapon != live->weapon || gResolved->mesh != live->mesh ||
        gResolved->asset != asset || gResolved->socketName != socketName || gResolved->world != world) {
        Forget();
        Resolved r;
        r.weapon = live->weapon;
        r.mesh = live->mesh;
        r.asset = asset;
        r.world = world;
        r.socketName = socketName;
        r.name = FullName(live->weapon);
        gResolved = std::move(r);
    }
    if (!gResolved->verified) {
        if (!gResolved->failed) {
            Verify(*live, *gResolved);
        }
        if (!gResolved->verified) {
            SetStatus(std::format("{}: {}", gResolved->name, gResolved->failed ? "not usable (see above)" : "waiting for its pose"));
            return;
        }
    }
    Body const* const body = BodySkeleton(live->body);
    auto const attachment = engine::skeleton::FindAttachment(live->body, live->mesh);
    bool const held = body != nullptr && body->hand >= 0 && attachment && Under(*body, attachment->bone, body->hand);
    int const heldBone = held ? attachment->bone : -1;
    if (held != gHeld || heldBone != gHeldBone) {
        if (heldBone != gHeldBone && gGrip) {
            gGrip.reset();  // another bone: another grip
            gGripProvisional = false;
        }
        ResetGripMeasurement();
        gFollow.lastExpected.reset();
        if (held) {
            log::Info("weapon: {} in the right hand: its mesh hangs on {} under {}{}", gResolved->name, BoneName(*body, heldBone),
                BoneName(*body, body->hand), attachment->uniformScale ? "" : " (non-uniform attachment scale)");
            if (!gGrip) {
                if (auto const cached = RecallGrip(gResolved->world, gResolved->asset, body->asset, heldBone)) {
                    gGrip = cached;
                    gGripProvisional = false;
                    log::Info("weapon: {}: grip as measured the last time it was held (aimed at once; a still hand re-checks it)",
                        gResolved->name);
                }
            }
        } else {
            std::string const where = !attachment ? "its mesh isn't attached to the body"
                : body == nullptr                 ? "body skeleton unreadable"
                : body->hand < 0                  ? "no right hand in the body's skeleton"
                                                  : std::format("attached to {}", BoneName(*body, attachment->bone));
            log::Info("weapon: {} not in the right hand ({})", gResolved->name, where);
        }
    }
    gHeld = held;
    gHeldBone = heldBone;
    if (!held) {
        SetStatus(std::format("{}: not in the right hand", gResolved->name));
        return;
    }
    BoxEndCheck(*live, *body);
    auto const frame = MuzzleFrame(live->mesh, gResolved->socket);
    if (!frame) {
        SetStatus(std::format("{}: no pose", gResolved->name));
        return;
    }
    Muzzle const muzzle = ToMuzzle(*frame, engine::skeleton::LocalToWorld(live->mesh), gResolved->axis);
    MeasureGrip(*live, *body, muzzle);
    CheckFollow(*live, *body, *attachment, *frame);
    SetStatus(std::format("{}: in the right hand, grip {}", gResolved->name, !gGrip ? "being measured (hold still)" : gGripProvisional ? "provisional (settles when the hand holds still)" : "measured"));
#else
    if (wanted) {
        SetStatus("LE1 only");
    }
#endif
}

std::optional<Muzzle> Current() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    auto const r = ReadHeld();
    if (!r) {
        return std::nullopt;
    }
    return r->kick ? Unkicked(r->drawn, *r->kick) : r->drawn;
#else
    return std::nullopt;
#endif
}

std::optional<Muzzle> CurrentAsDrawn() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    auto const r = ReadHeld();
    return r ? std::optional<Muzzle>(r->drawn) : std::nullopt;
#else
    return std::nullopt;
#endif
}

std::optional<engine::UnrealVector> ToDrawn(engine::UnrealVector const& world) {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    auto const r = ReadHeld();
    if (!r || !r->kick) {
        return std::nullopt;
    }
    DrawnKick const& k = *r->kick;
    return U(ik::TransformPoint(k.bodyToWorld, ik::gun_kick::RekickPoint(k.kick, ik::TransformPoint(k.worldToBody, V(world)))));
#else
    (void)world;
    return std::nullopt;
#endif
}

std::optional<Grip> RightHandGrip() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (!gResolved || !gResolved->verified || !gHeld) {
        return std::nullopt;
    }
    return gGrip;
#else
    return std::nullopt;
#endif
}

std::uintptr_t Key() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return gResolved && gResolved->verified && gHeld ? reinterpret_cast<std::uintptr_t>(gResolved->weapon) : 0;
#else
    return 0;
#endif
}

ue3::Object* HeldObject() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (Key() == 0) {
        return nullptr;
    }
    // Resolved keeps the weapon by address only: the live one from the pawn must still be it.
    std::string why;
    auto const live = LivePointers(why);
    if (!live || live->weapon != gResolved->weapon || !ue3::runtime::IsAlive(live->weapon)) {
        return nullptr;
    }
    return live->weapon;
#else
    return nullptr;
#endif
}

std::optional<engine::UnrealVector> AmmoSocketAsDrawn() {
#if defined(MEVR_GAME_LE2)
    if (gResolved && gResolved->ammoSocket) {
        if (auto const held = ReadHeld()) {
            if (auto const socket = MuzzleFrame(held->live.mesh, *gResolved->ammoSocket)) return U(socket->origin);
        }
    }
#endif
    return std::nullopt;
}

RangedType Type() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (gResolved && gResolved->verified && gResolved->rangedType >= 0 && gResolved->rangedType <= static_cast<int>(RangedType::Heavy)) {
        return static_cast<RangedType>(gResolved->rangedType);
    }
#endif
    return RangedType::Unknown;
}

std::optional<bool> Zoomed() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    std::string why;
    auto const live = LivePointers(why);
    if (!live) {
        return std::nullopt;
    }
    return gIsZoomed.ReadBool(live->weapon);
#else
    return std::nullopt;
#endif
}

#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
namespace {
// GetPlayerAimError (0xC59920): lerp(Stats' aim-error range picked by bIsZoomed, accuracy). A native with
// a plain float in and out, so ProcessEvent passes both (research/14). Never a generated wrapper. The sequels' counterpart
// (gGetPlayerAimErrorFn above) is script with the same parameters.
std::optional<float> CallAimError(ue3::Object* weapon, float accuracy) {
    if (gGetPlayerAimError == nullptr) {
        return std::nullopt;
    }
    ue3::Params parms(ue3::runtime::Get(), gGetPlayerAimError);
    if (!parms.Set("Accuracy", accuracy)) {
        return std::nullopt;
    }
    ue3::runtime::Call(weapon, gGetPlayerAimError, parms);
    std::optional<float> const error = parms.Return<float>();
    return error && std::isfinite(*error) ? error : std::nullopt;
}

ue3::Object* HeldRanged(ue3::Object* weapon) {
    std::string why;
    auto const live = LivePointers(why);
    if (!live || weapon == nullptr || weapon != live->weapon) {
        return nullptr;
    }
    return live->weapon;
}

struct AimErrorCall {
    ue3::Object* weapon = nullptr;
    float accuracy = 0.0f;
    std::optional<float> error;
};

void AimErrorThunk(void* context) {
    auto* const call = static_cast<AimErrorCall*>(context);
    call->error = CallAimError(call->weapon, call->accuracy);
}

// POD only (no unwinding objects, so __finally is allowed): the flag set, the call, the flag put back whatever happens in
// the call (a fault caught further up would otherwise leave the weapon zoomed where the camera can see it, research/18).
void WithFlagSet(std::uint32_t* word, std::uint32_t mask, void (*call)(void*), void* context) {
    std::uint32_t const was = *word;
    __try {
        *word |= mask;
        write_journal::Wrote("Weapon.bIsZoomed (one aim-error call)", word, sizeof(std::uint32_t));
        call(context);
    } __finally {
        *word = (*word & ~mask) | (was & mask);
        write_journal::Wrote("Weapon.bIsZoomed (restore)", word, sizeof(std::uint32_t));
    }
}
} // namespace
#endif

std::optional<float> AimError(ue3::Object* weapon, float accuracy) {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (ue3::Object* const held = HeldRanged(weapon)) {
        return CallAimError(held, accuracy);
    }
#else
    (void)weapon;
    (void)accuracy;
#endif
    return std::nullopt;
}

std::optional<float> ZoomedAimError(ue3::Object* weapon, float accuracy) {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    ue3::Object* const held = HeldRanged(weapon);
    std::optional<bool> const zoomed = held != nullptr ? gIsZoomed.ReadBool(held) : std::nullopt;
    ue3::PropertyInfo const* const info = gIsZoomed.Get();
    if (!zoomed || *zoomed || info == nullptr || info->boolMask == 0) {
        return std::nullopt;
    }
    // For this one call (journalled, put back in a __finally, as the vault's one-call writes): the game's own zoomed range.
    auto* const word = reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::uint8_t*>(held) + info->offset);
    AimErrorCall call{held, accuracy, std::nullopt};
    WithFlagSet(word, info->boolMask, &AimErrorThunk, &call);
    return call.error;
#else
    (void)weapon;
    (void)accuracy;
    return std::nullopt;
#endif
}

std::optional<ik::Vec3> OffHandSocketInHand() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (!gResolved || !gResolved->verified || !gHeld || !gResolved->offHand || !gBody || gBody->hand < 0) {
        return std::nullopt;
    }
    std::string why;
    auto const live = LivePointers(why);
    if (!live || live->weapon != gResolved->weapon || live->mesh != gResolved->mesh) {
        return std::nullopt;
    }
    auto const local = SocketInMesh(live->mesh, *gResolved->offHand);
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(live->body);
    if (!local || static_cast<std::size_t>(gBody->hand) >= pose.size()) {
        return std::nullopt;
    }
    ik::Vec3 const world = ik::TransformPoint(engine::skeleton::LocalToWorld(live->mesh), local->translation);
    auto const worldToBody = ik::InverseAffine(engine::skeleton::LocalToWorld(live->body));
    if (!worldToBody) {
        return std::nullopt;
    }
    ik::Transform const hand = GunHand(live->body, pose, gBody->hand);
    double const inverseScale = hand.scale > 1e-6 ? 1.0 / hand.scale : 1.0;
    return ik::Rotate(ik::Conjugate(hand.rotation), ik::TransformPoint(*worldToBody, world) - hand.translation) * inverseScale;
#else
    return std::nullopt;
#endif
}

std::optional<Model> ModelInGunFrame(engine::UnrealVector const& topWorld) {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    // The gun as the controller holds it, its points too (the kick taken out).
    auto const reading = ReadHeld();
    if (!reading) {
        return std::nullopt;
    }
    Muzzle const muzzle = reading->kick ? Unkicked(reading->drawn, *reading->kick) : reading->drawn;
    std::optional<DrawnKick> const& kick = reading->kick;
    Live const& live = reading->live;
    ue3::Object* const asset = player::SkeletalMesh(live.mesh);
    // SkeletalMesh.Bounds (+0x60, research/21 section 11): the reference pose's box in the mesh's space.
    void* const boundsAt = asset != nullptr ? gBounds.Address(asset) : nullptr;
    ue3::Vector const* const boundsOrigin = gBoundsOrigin.In<ue3::Vector>(boundsAt);
    ue3::Vector const* const boundsExtent = gBoundsExtent.In<ue3::Vector>(boundsAt);
    if (live.mesh != gResolved->mesh || boundsOrigin == nullptr || boundsExtent == nullptr) {
        return std::nullopt;
    }
    ik::Vec3 const origin = V(muzzle.location);
    ik::Vec3 const barrel = ik::Normalize(V(muzzle.barrel), {1.0, 0.0, 0.0});
    ik::Vec3 top = V(topWorld);
    top = top - barrel * ik::Dot(top, barrel);
    if (!(ik::Length(top) > 1e-6)) {
        return std::nullopt;
    }
    top = ik::Normalize(top);
    ik::Vec3 const side = ik::Cross(top, barrel);  // UE axes (X forward, Z up): up x forward = right
    auto const inFrame = [&](std::string name, ik::Vec3 const& drawn) {
        ik::Vec3 const d = (kick ? UnkickPoint(*kick, drawn) : drawn) - origin;
        return ModelPoint{std::move(name), -ik::Dot(d, barrel), ik::Dot(d, top), ik::Dot(d, side)};
    };
    ik::Affine const meshToWorld = engine::skeleton::LocalToWorld(live.mesh);
    Model model;
    ue3::Vector const& o = *boundsOrigin;
    ue3::Vector const& e = *boundsExtent;
    bool first = true;
    for (int corner = 0; corner < 8; ++corner) {
        ik::Vec3 const local{o.x + ((corner & 1) != 0 ? e.x : -e.x), o.y + ((corner & 2) != 0 ? e.y : -e.y),
            o.z + ((corner & 4) != 0 ? e.z : -e.z)};
        ModelPoint const p = inFrame({}, ik::TransformPoint(meshToWorld, local));
        if (!std::isfinite(p.back) || !std::isfinite(p.up) || !std::isfinite(p.side)) {
            return std::nullopt;
        }
        model.backMin = first ? p.back : std::min(model.backMin, p.back);
        model.backMax = first ? p.back : std::max(model.backMax, p.back);
        model.upMin = first ? p.up : std::min(model.upMin, p.up);
        model.upMax = first ? p.up : std::max(model.upMax, p.up);
        model.sideMin = first ? p.side : std::min(model.sideMin, p.side);
        model.sideMax = first ? p.side : std::max(model.sideMax, p.side);
        first = false;
    }
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(live.mesh);
    if (auto const bones = engine::skeleton::ReadRefSkeleton(live.mesh); bones && bones->names.size() == pose.size()) {
        for (std::size_t i = 0; i < pose.size() && i < 64; ++i) {
            model.points.push_back(inFrame(bones->names[i], ik::TransformPoint(meshToWorld, engine::skeleton::ToTransform(pose[i]).translation)));
        }
    }
    for (auto const& named : engine::skeleton::Sockets(live.mesh)) {
        if (auto const local = SocketInMesh(live.mesh, named.socket)) {
            model.points.push_back(inFrame("socket " + ue3::runtime::NameText(named.name),
                ik::TransformPoint(meshToWorld, local->translation)));
        }
    }
    return model;
#else
    (void)topWorld;
    return std::nullopt;
#endif
}

std::optional<engine::UnrealVector> BoneWorld(std::size_t index) {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    auto const reading = ReadHeld();
    if (!reading) {
        return std::nullopt;
    }
    ue3::Object* const mesh = reading->live.mesh;
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(mesh);
    if (index >= pose.size() || static_cast<int>(pose.size()) != engine::skeleton::RefBoneCount(mesh)) {
        return std::nullopt;
    }
    ik::Vec3 const drawn = ik::TransformPoint(engine::skeleton::LocalToWorld(mesh), engine::skeleton::ToTransform(pose[index]).translation);
    return U(reading->kick ? UnkickPoint(*reading->kick, drawn) : drawn);
#else
    (void)index;
    return std::nullopt;
#endif
}

ue3::Object* HeldMesh() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (!Current()) {
        return nullptr;
    }
    std::string why;
    auto const live = LivePointers(why);
    return live && live->mesh == gResolved->mesh ? live->mesh : nullptr;
#else
    return nullptr;
#endif
}

std::string const& Status() {
    return gStatus;
}

void LogStats() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (gStatus == "off") {
        return;
    }
    std::string follow;
    if (gFollow.windowMoving > 0) {
        follow = std::format("; follow error {:.2f} avg / {:.2f} max units over {} moving ticks (vs last tick's hand {:.2f})",
            gFollow.windowSumNow / gFollow.windowMoving, gFollow.windowMaxNow, gFollow.windowMoving,
            gFollow.windowSumPrev / gFollow.windowMoving);
    }
    std::string kick;
    if (gKickReads.reads > 0) {
        kick = std::format("; the gun kick taken out of {} readings ({} by the pose before: an attachment updated late), the drawn barrel "
                           "within {:.2f} degrees of the written hand's", gKickReads.reads, gKickReads.previous, gKickReads.maxResidual);
    }
    log::Info("    weapon: {}{}{}", gStatus, follow, kick);
    gFollow.windowMoving = 0;
    gFollow.windowSumNow = gFollow.windowMaxNow = gFollow.windowSumPrev = 0.0;
    gKickReads = {};
#endif
}

void Shutdown() {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    Forget();
    gBody.reset();
    gGetMuzzleLoc = nullptr;
    gGetSocketWorld = nullptr;
    gGetRangedWeaponType = nullptr;
    gGetPlayerAimError = nullptr;
    gKickReads = {};
#endif
    gStatus = "off";
    gLoggedStatus.clear();
}

} // namespace mevr::game::weapon
