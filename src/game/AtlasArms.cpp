// SPDX-License-Identifier: MIT

// ME3 only (see the header).
#if defined(MEVR_GAME_LE3)

#include "game/AtlasArms.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/MechArms.hpp"
#include "core/ik/Throwing.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/GunSeat.hpp"
#include "core/vr/Handedness.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/BodyBounds.hpp"
#include "engine/BonePose.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/GamepadMapping.hpp"
#include "game/HandCalibration.hpp"
#include "game/HeadTracking.hpp"
#include "game/Le3Powers.hpp"
#include "game/Player.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <sstream>
#include <vector>

namespace mevr::game::atlas_arms {
namespace {

namespace gs = vr::gun_seat;
namespace ma = ik::mech_arms;
namespace sk = engine::skeleton;

constexpr ULONGLONG kFreshMs = 500;  // hands older than this aim and pose nothing
constexpr int kMaxBones = 512;
constexpr float kBoundsPad = 250.0f;  // the arms reach past the carrier's own box: never culled at the eyes
constexpr int kMeleeAction = 133;    // SFXGameModeAtlas.TryMelee's: the claw's smash

// Rows: engine/ReflectCheck CheckLe3AtlasArms.
ue3::ClassRef gCarrierClass{"Engine.SkeletalMeshActorSpawnable", ue3::kEveryGame};
ue3::ClassRef gSkinned{"Engine.SkeletalMeshComponent", ue3::kEveryGame};
ue3::FieldRef gCarrierComponent{"Engine.SkeletalMeshActor", "SkeletalMeshComponent", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gLightEnvironment{"Engine.PrimitiveComponent", "LightEnvironment", ue3::kEveryGame};
ue3::FieldRef gHiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
ue3::FieldRef gOwnerNoSee{"Engine.PrimitiveComponent", "bOwnerNoSee", ue3::kEveryGame};
ue3::FieldRef gOnlyOwnerSee{"Engine.PrimitiveComponent", "bOnlyOwnerSee", ue3::kEveryGame};
ue3::FieldRef gLastRender{"Engine.PrimitiveComponent", "LastRenderTime", ue3::kEveryGame};
ue3::FieldRef gTranslation{"Engine.PrimitiveComponent", "Translation", ue3::kEveryGame};
ue3::FieldRef gComponentRotation{"Engine.PrimitiveComponent", "Rotation", ue3::kEveryGame};
ue3::FieldRef gComponentScale{"Engine.PrimitiveComponent", "Scale", ue3::kEveryGame};
ue3::FieldRef gCurrentCustomAction{"SFXGame.BioPawn", "CurrentCustomAction", ue3::kEveryGame};
ue3::ClassRef gRocketClass{"SFXGameContent.SFXPowerCustomAction_TitanRocket_Player", ue3::kEveryGame};
ue3::FunctionRef gStartAction{"SFXGame.BioPawn.StartCustomAction", ue3::kEveryGame};
ue3::FunctionRef gTrace{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::FunctionRef gSpawn{"Engine.Actor.Spawn", ue3::kEveryGame};
ue3::FunctionRef gSetCollision{"Engine.Actor.SetCollision", ue3::kEveryGame};
ue3::FunctionRef gActorAttach{"Engine.Actor.AttachComponent", ue3::kEveryGame};
ue3::FunctionRef gActorDetach{"Engine.Actor.DetachComponent", ue3::kEveryGame};
ue3::FunctionRef gSetSkeletalMesh{"Engine.SkeletalMeshComponent.SetSkeletalMesh", ue3::kEveryGame};
ue3::FunctionRef gSetActorCollision{"Engine.PrimitiveComponent.SetActorCollision", ue3::kEveryGame};
ue3::FunctionRef gSetTraceBlocking{"Engine.PrimitiveComponent.SetTraceBlocking", ue3::kEveryGame};
ue3::FunctionRef gSetLightEnvironment{"Engine.PrimitiveComponent.SetLightEnvironment", ue3::kEveryGame};
ue3::FunctionRef gSetTranslation{"Engine.PrimitiveComponent.SetTranslation", ue3::kEveryGame};
ue3::FunctionRef gSetComponentRotation{"Engine.PrimitiveComponent.SetRotation", ue3::kEveryGame};
ue3::FunctionRef gSetScale{"Engine.PrimitiveComponent.SetScale", ue3::kEveryGame};
ue3::FunctionRef gGetMaterial{"Engine.MeshComponent.GetMaterial", ue3::kEveryGame};
ue3::FunctionRef gSetMaterial{"Engine.MeshComponent.SetMaterial", ue3::kEveryGame};
ue3::FunctionRef gGetNumElements{"Engine.MeshComponent.GetNumElements", ue3::kEveryGame};

struct Settings {
    bool arms = true;       // [Atlas] arms: the machine's arms drawn on the player's hands
    bool handAim = true;    // [Atlas] handAim: the cannon where the right hand points; 0: the middle of the view, the game's
    bool swing = true;      // [Atlas] swing: a stroke of the left hand is the melee
    double scale = 2.2;     // [Atlas] handScale: how much further out than the player's hands the machine's are (for a 0.60 m arm)
    double lagS = 0.08;     // [Atlas] lagS: how far the machine trails the hands (its weight; 0 none)
    double coneDeg = 80.0;  // [Atlas] coneDeg: the cannon's reach to the sides, from straight ahead
    double rangeM = 200.0;  // [Atlas] aimRangeM
};
Settings gSettings;
ULONGLONG gSettingsMs = 0;
std::string gSettingsText;
std::optional<bool> gArmsOverride, gAimOverride, gSwingOverride;  // `mevr atlas ...`, this session
std::optional<double> gLagOverride, gScaleOverride;

// The machine, from its mesh, once per ride.
struct Machine {
    ue3::Kept pawn;
    ue3::Kept mesh;
    ue3::Kept asset;
    std::vector<int> parents;
    std::optional<ma::Arm> left, right;
    std::array<int, 2> fingers{-1, -1};
    std::vector<int> foldTo;  // per bone: -1 drawn; else the bone whose place it is folded to
    bool ok = false;
    std::string why;
};
Machine gMachine;
bool gPiloting = false;
bool gWhole = false;  // `mevr atlas whole on`: the copy with nothing folded away (a check that it is drawn at all)

// The drawn copy.
ue3::Kept gCarrier, gCopy;
ULONGLONG gRetryAt = 0;
int gCopySlot = -1;
int gMeshSlot = -1;
std::string gCopyWhy = "not made";
std::atomic<DWORD> gGameThread{0};
std::atomic<bool> gBroken{false};

// This tick's hands, in the machine's component space.
struct Goals {
    ULONGLONG atMs = 0;
    ma::Goal left, right;
    double closed = 0.0;
};
Goals gGoals;
std::array<ma::Lag, 2> gLag;
ma::Seat gSeat;
bool gHadHands = false;

struct Aim {
    ULONGLONG atMs = 0;
    engine::UnrealVector from;
    engine::UnrealVector target;
    bool hit = false;
    std::string what;
    ue3::Object* pawn = nullptr;  // whom the ray hit (this tick's alone)
    XrVector3f eye{};
    XrVector3f direction{};
};
Aim gAim;
bool gRocketRuns = false;
constexpr std::int32_t kPowerAction = 132;  // BioPawn.StartPowerCustomAction's

ik::throwing::SwingDetector gSwing;
std::uint64_t gSwingSequence = 0;
double gClock = 0.0;
double gSwingReadyAt = 0.0;

ma::Posed gPosedLeft, gPosedRight;
struct Counts {
    unsigned rides = 0;
    unsigned copyPoses = 0;
    unsigned meshPoses = 0;
    unsigned aims = 0;
    unsigned shots = 0;
    unsigned rockets = 0;
    unsigned swings = 0;
    unsigned melees = 0;
} gCounts;

template <class F>
bool CallOn(ue3::Object* object, ue3::FunctionRef& function, F&& fill) {
    if (object == nullptr || function.Get() == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), function.Get());
    return p.Valid() && fill(p) && ue3::runtime::Call(object, function.Get(), p);
}

engine::UnrealVector ToUnreal(ue3::Vector const& v) { return {v.x, v.y, v.z}; }
gs::Vec ToVec(engine::UnrealVector const& v) { return {v.x, v.y, v.z}; }
ik::Vec3 ToIk(engine::UnrealVector const& v) { return {v.x, v.y, v.z}; }
engine::UnrealVector FromIk(ik::Vec3 const& v) { return {v.x, v.y, v.z}; }

void RefreshSettings() {
    ULONGLONG const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 1000) return;
    gSettingsMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    Settings s;
    if (auto const v = ini::GetNumber(loaded.file, "Atlas", "arms")) s.arms = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "Atlas", "handAim")) s.handAim = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "Atlas", "swing")) s.swing = *v != 0.0;
    if (auto const v = ini::GetNumber(loaded.file, "Atlas", "handScale")) s.scale = std::clamp(*v, 1.0, 4.0);
    if (auto const v = ini::GetNumber(loaded.file, "Atlas", "lagS")) s.lagS = std::clamp(*v, 0.0, 1.0);
    if (auto const v = ini::GetNumber(loaded.file, "Atlas", "coneDeg")) s.coneDeg = std::clamp(*v, 10.0, 170.0);
    if (auto const v = ini::GetNumber(loaded.file, "Atlas", "aimRangeM")) s.rangeM = std::clamp(*v, 10.0, 1000.0);
    if (gArmsOverride) s.arms = *gArmsOverride;
    if (gAimOverride) s.handAim = *gAimOverride;
    if (gSwingOverride) s.swing = *gSwingOverride;
    if (gLagOverride) s.lagS = *gLagOverride;
    if (gScaleOverride) s.scale = *gScaleOverride;
    gSettings = s;
    std::string const text = std::format("arms {} (the machine's arms on the hands), handAim {} (the cannon where the right hand points), "
                                         "swing {} (a left-hand stroke is the melee), handScale {:.2f}, lagS {:.2f}, coneDeg {:.0f}, aimRangeM {:.0f}",
        s.arms ? 1 : 0, s.handAim ? 1 : 0, s.swing ? 1 : 0, s.scale, s.lagS, s.coneDeg, s.rangeM);
    if (text != gSettingsText) {
        gSettingsText = text;
        log::Info("atlas: [Atlas] {}", text);
    }
}

// ---- The machine -------------------------------------------------------------------------------

int Named(sk::RefSkeleton const& skeleton, char const* name) {
    for (std::size_t i = 0; i < skeleton.names.size(); ++i) {
        if (_stricmp(skeleton.names[i].c_str(), name) == 0) return static_cast<int>(i);
    }
    return -1;
}

void ReadMachine(ue3::Object* pawn) {
    Machine m;
    m.pawn = ue3::Kept{pawn};
    ue3::Object* const mesh = player::Mesh(pawn);
    ue3::Object* const asset = mesh != nullptr ? player::SkeletalMesh(mesh) : nullptr;
    auto const ref = mesh != nullptr ? sk::ReadRefSkeleton(mesh) : std::nullopt;
    if (!ref || ref->names.empty() || ref->names.size() > static_cast<std::size_t>(kMaxBones)) {
        m.why = "no skeleton";
        gMachine = std::move(m);
        return;
    }
    m.mesh = ue3::Kept{mesh};
    m.asset = ue3::Kept{asset};
    m.parents = ref->parents;
    std::size_t const n = ref->names.size();
    std::vector<ik::Transform> rest(n);
    for (std::size_t i = 0; i < n; ++i) {
        int const p = ref->parents[i];
        if (p >= static_cast<int>(i)) {
            m.why = "bones out of order";
            gMachine = std::move(m);
            return;
        }
        rest[i] = p < 0 ? ref->local[i] : ik::Compose(ref->local[i], rest[static_cast<std::size_t>(p)]);
    }
    ma::Bones left, right;
    left.side = 0;
    left.chain.upper = Named(*ref, "LeftShoulder");
    left.chain.fore = Named(*ref, "LeftArm");
    left.chain.hand = Named(*ref, "LeftHand");
    left.tool = left.chain.hand;
    right.side = 1;
    right.cannon = true;
    right.chain.upper = Named(*ref, "RightShoulder");
    right.chain.fore = Named(*ref, "RightArm");
    right.chain.hand = Named(*ref, "RightHand");
    right.tool = Named(*ref, "rightCannon");
    // Where the shots leave: the game's own Socket_cannon, its forward the barrel.
    for (sk::NamedSocket const& socket : sk::Sockets(mesh)) {
        if (socket.socket.bone == right.tool && _stricmp(ue3::runtime::NameText(socket.name).c_str(), "Socket_cannon") == 0) {
            right.muzzle = socket.socket.relative.translation;
            right.axis = ik::Rotate(socket.socket.relative.rotation, {1.0, 0.0, 0.0});
        }
    }
    m.left = ma::Measure(rest, left);
    m.right = ma::Measure(rest, right);
    m.fingers = {Named(*ref, "LeftClaw01"), Named(*ref, "RightClaw01")};
    m.ok = m.left && m.right;
    m.why = m.ok ? "" : "no arms in its skeleton";
    // Everything but the two arms is folded away: a clavicle into its shoulder (the plates between them share vertices), the rest
    // into the pelvis, well below the eyes.
    m.foldTo.assign(n, std::max(0, Named(*ref, "Pelvis")));
    if (m.ok) {
        for (int const root : {left.chain.upper, right.chain.upper}) {
            m.foldTo[static_cast<std::size_t>(root)] = -1;
            for (std::size_t i = static_cast<std::size_t>(root) + 1; i < n; ++i) {
                int const p = m.parents[i];
                if (p >= root && m.foldTo[static_cast<std::size_t>(p)] == -1) m.foldTo[i] = -1;
            }
            int const clavicle = m.parents[static_cast<std::size_t>(root)];
            if (clavicle >= 0) m.foldTo[static_cast<std::size_t>(clavicle)] = root;
        }
    }
    log::Info("atlas: {}: {} bones, {}", ue3::runtime::FullName(pawn), n,
        m.ok ? std::format("arms {:.0f} and {:.0f} units long, muzzle ({:.0f} {:.0f} {:.0f}) on the cannon", m.left->Reach(), m.right->Reach(),
                   right.muzzle.x, right.muzzle.y, right.muzzle.z)
             : m.why);
    gMachine = std::move(m);
}

// ---- The pose (inside the engine's own skeleton update) ------------------------------------------

bool ReadGuarded(ue3::Object* mesh, sk::BoneAtom* out, int count) {
    __try {
        auto const atoms = sk::SpaceBases(mesh);
        if (static_cast<int>(atoms.size()) != count) return false;
        for (int i = 0; i < count; ++i) out[i] = atoms[static_cast<std::size_t>(i)];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true, std::memory_order_release);
        return false;
    }
}

bool WriteGuarded(ue3::Object* mesh, sk::BoneAtom const* in, int count) {
    __try {
        auto atoms = sk::SpaceBases(mesh);
        if (static_cast<int>(atoms.size()) != count) return false;
        for (int i = 0; i < count; ++i) atoms[static_cast<std::size_t>(i)] = in[i];
        write_journal::Wrote("AtlasArms.pose", atoms.data(), atoms.size_bytes());
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true, std::memory_order_release);
        return false;
    }
}

void PoseMesh(ue3::Object* mesh, bool copy) {
    if (gBroken.load(std::memory_order_acquire) || GetCurrentThreadId() != gGameThread.load(std::memory_order_acquire) || !gPiloting ||
        !gMachine.ok) {
        return;
    }
    int const count = static_cast<int>(gMachine.parents.size());
    static std::array<sk::BoneAtom, kMaxBones> atoms;
    static std::vector<ik::Transform> pose;
    // The copy composes nothing of its own (a carrier without an anim tree): it takes the machine's pose. Not through
    // ParentAnimComponent: the engine then draws the parent's bones and ignores these (research/14, research/trilogy-hair).
    ue3::Object* const from = copy ? gMachine.mesh.Live() : mesh;
    if (from == nullptr || !ReadGuarded(from, atoms.data(), count)) return;
    pose.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) pose[static_cast<std::size_t>(i)] = sk::ToTransform(atoms[static_cast<std::size_t>(i)]);
    bool const fresh = gGoals.atMs != 0 && GetTickCount64() - gGoals.atMs <= kFreshMs;
    if (fresh) {
        // The shoulders sway with the machine's steps: the reach is from where they are now.
        ma::Goal right = gGoals.right;
        right.hand = ma::WithinReach(pose[static_cast<std::size_t>(gMachine.right->bones.chain.upper)].translation, right.hand, gMachine.right->Reach());
        gPosedRight = ma::Pose(pose, gMachine.parents, *gMachine.right, right);
        if (copy) {
            ma::Goal left = gGoals.left;
            left.hand = ma::WithinReach(pose[static_cast<std::size_t>(gMachine.left->bones.chain.upper)].translation, left.hand, gMachine.left->Reach());
            gPosedLeft = ma::Pose(pose, gMachine.parents, *gMachine.left, left);
            ma::CloseClaw(pose, gMachine.parents, *gMachine.left, gMachine.fingers, gGoals.closed);
        }
    } else if (!copy) {
        return;
    }
    if (copy && !gWhole) {
        for (int i = 0; i < count; ++i) {
            int const to = gMachine.foldTo[static_cast<std::size_t>(i)];
            if (to < 0) continue;
            pose[static_cast<std::size_t>(i)].translation = sk::ToTransform(atoms[static_cast<std::size_t>(to)]).translation;
            pose[static_cast<std::size_t>(i)].scale = 0.001;
        }
    }
    for (int i = 0; i < count; ++i) atoms[static_cast<std::size_t>(i)] = sk::ToAtom(pose[static_cast<std::size_t>(i)]);
    if (WriteGuarded(mesh, atoms.data(), count)) ++(copy ? gCounts.copyPoses : gCounts.meshPoses);
}

void AfterCopyPose(ue3::Object* mesh) { PoseMesh(mesh, true); }
void AfterMeshPose(ue3::Object* mesh) { PoseMesh(mesh, false); }

void PauseSlots() {
    if (gCopySlot >= 0) engine::bone_pose::SetPostPoseMesh(gCopySlot, nullptr);
    if (gMeshSlot >= 0) engine::bone_pose::SetPostPoseMesh(gMeshSlot, nullptr);
}

// ---- The drawn copy -----------------------------------------------------------------------------

void DropCopy() {
    ue3::Object* const copy = gCopy.Live();
    ue3::Object* const pawn = gMachine.pawn.Live();
    if (copy != nullptr && pawn != nullptr) {
        CallOn(pawn, gActorDetach, [&](ue3::Params& p) { return p.Set("ExComponent", copy); });
    }
    if (gCopySlot >= 0) engine::bone_pose::SetPostPoseMesh(gCopySlot, nullptr);
    engine::body_bounds::PadOther(engine::body_bounds::Other::AtlasArms, nullptr, 0, 0.0f);
    // The bare carrier stays for the next ride (or the world's end): SkeletalMeshActor.Destroyed reads the component it lost.
    gCopy = ue3::Kept{};
    gCopyWhy = "not made";
}

char const* MakeCopy(ue3::Object* controller) {
    ue3::Object* const pawn = gMachine.pawn.Live();
    ue3::Object* const source = gMachine.mesh.Live();
    ue3::Object* const asset = gMachine.asset.Live();
    ue3::Object* const world = gWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
    if (pawn == nullptr || source == nullptr || asset == nullptr || world == nullptr) return "the machine is gone";
    if (gCarrierClass.Get() == nullptr || gSpawn.Get() == nullptr) return "no spawnable mesh actor";
    ue3::Object* carrier = gCarrier.Live();
    bool const reuse = carrier != nullptr && gWorldInfo.Read<ue3::Object*>(carrier) == world;
    if (!reuse) {
        ue3::Params spawn(ue3::runtime::Get(), gSpawn.Get());
        spawn.Set("SpawnClass", gCarrierClass.Get());
        spawn.Set("SpawnOwner", controller);
        spawn.Set("SpawnLocation", player::Location(pawn).value_or(ue3::Vector{}));
        spawn.SetBool("bNoCollisionFail", true);
        ue3::runtime::Call(controller, gSpawn.Get(), spawn);
        carrier = spawn.Return<ue3::Object*>().value_or(nullptr);
    }
    if (carrier == nullptr || !ue3::IsA(carrier, gCarrierClass)) return "the carrier wasn't spawned";
    ue3::Object* const copy = gCarrierComponent.Read<ue3::Object*>(carrier).value_or(nullptr);
    if (copy == nullptr || !ue3::IsA(copy, gSkinned)) return "the carrier has no mesh component";
    gCarrier = ue3::Kept{carrier};
    CallOn(carrier, gSetCollision, [](ue3::Params& p) {
        return p.SetBool("bNewColActors", false) && p.SetBool("bNewBlockActors", false) && p.SetBool("bNewIgnoreEncroachers", true);
    });
    CallOn(copy, gSetActorCollision, [](ue3::Params& p) { return p.SetBool("NewCollideActors", false) && p.SetBool("NewBlockActors", false); });
    CallOn(copy, gSetTraceBlocking,
        [](ue3::Params& p) { return p.SetBool("NewBlockZeroExtent", false) && p.SetBool("NewBlockNonZeroExtent", false); });
    CallOn(copy, gSetSkeletalMesh, [&](ue3::Params& p) { return p.Set("NewMesh", asset); });
    if (player::SkeletalMesh(copy) != asset) return "the copy didn't take the mesh";
    int elements = 0;
    if (gGetNumElements.Get() != nullptr) {
        ue3::Params count(ue3::runtime::Get(), gGetNumElements.Get());
        if (ue3::runtime::Call(source, gGetNumElements.Get(), count)) elements = count.Return<std::int32_t>().value_or(0);
    }
    for (int i = 0; i < elements && i < 16 && gGetMaterial.Get() != nullptr; ++i) {
        ue3::Params get(ue3::runtime::Get(), gGetMaterial.Get());
        if (!get.Set("ElementIndex", i) || !ue3::runtime::Call(source, gGetMaterial.Get(), get)) continue;
        ue3::Object* const material = get.Return<ue3::Object*>().value_or(nullptr);
        if (material == nullptr) continue;
        CallOn(copy, gSetMaterial, [&](ue3::Params& p) { return p.Set("ElementIndex", i) && p.Set("Material", material); });
    }
    // On the pawn exactly as its own mesh is, lit as it.
    if (!reuse && !CallOn(carrier, gActorDetach, [&](ue3::Params& p) { return p.Set("ExComponent", copy); })) {
        return "the copy stayed on its carrier";
    }
    if (auto const v = gTranslation.Read<ue3::Vector>(source)) {
        CallOn(copy, gSetTranslation, [&](ue3::Params& p) { return p.Set("NewTranslation", *v); });
    }
    if (auto const v = gComponentRotation.Read<ue3::Rotator>(source)) {
        CallOn(copy, gSetComponentRotation, [&](ue3::Params& p) { return p.Set("NewRotation", *v); });
    }
    if (auto const v = gComponentScale.Read<float>(source)) {
        CallOn(copy, gSetScale, [&](ue3::Params& p) { return p.Set("NewScale", *v); });
    }
    // Posed from its very first frame: the slot before the attach, so the whole machine is never seen around the eyes.
    if (gCopySlot < 0) gCopySlot = engine::bone_pose::RegisterPostPose(&AfterCopyPose);
    if (gCopySlot < 0) return "no pose slot";
    engine::bone_pose::SetPostPoseMesh(gCopySlot, copy);
    void const* const padded[] = {copy};
    engine::body_bounds::PadOther(engine::body_bounds::Other::AtlasArms, padded, 1, kBoundsPad);
    if (!CallOn(pawn, gActorAttach, [&](ue3::Params& p) { return p.Set("NewComponent", copy); })) {
        engine::bone_pose::SetPostPoseMesh(gCopySlot, nullptr);
        return "the copy didn't attach";
    }
    if (ue3::Object* const lights = gLightEnvironment.Read<ue3::Object*>(source).value_or(nullptr)) {
        CallOn(copy, gSetLightEnvironment, [&](ue3::Params& p) { return p.Set("NewLightEnvironment", lights); });
    }
    gCopy = ue3::Kept{copy};
    return nullptr;
}

// ---- The hands ------------------------------------------------------------------------------------

// Traced from the hand along the aim: what the cannon will hit (the machine ignores itself; its driver sits inside it).
void TraceAim(ue3::Object* pawn, engine::UnrealVector const& from, engine::UnrealVector const& direction, Aim& aim) {
    auto const along = [&](engine::UnrealVector const& a, double units) {
        return engine::UnrealVector{a.x + direction.x * units, a.y + direction.y * units, a.z + direction.z * units};
    };
    aim.from = from;
    aim.target = along(from, gSettings.rangeM * engine::kUnitsPerMeter);
    ue3::Function* const trace = gTrace.Get();
    if (trace == nullptr) return;
    engine::UnrealVector start = from;
    for (int pass = 0; pass < 2; ++pass) {
        ue3::Params p(ue3::runtime::Get(), trace);
        p.Set("TraceEnd", ue3::Vector{static_cast<float>(aim.target.x), static_cast<float>(aim.target.y), static_cast<float>(aim.target.z)});
        p.Set("TraceStart", ue3::Vector{static_cast<float>(start.x), static_cast<float>(start.y), static_cast<float>(start.z)});
        p.SetBool("bTraceActors", true);
        ue3::runtime::Call(pawn, trace, p);
        ue3::Object* const actor = p.Return<ue3::Object*>().value_or(nullptr);
        if (actor == nullptr) return;
        engine::UnrealVector const at = ToUnreal(p.Get<ue3::Vector>("HitLocation").value_or(ue3::Vector{}));
        double const out = std::hypot(at.x - from.x, at.y - from.y, at.z - from.z) / engine::kUnitsPerMeter;
        if (pass == 0 && out < 1.5 && player::IsBioPawn(actor)) {
            start = along(at, 100.0);  // Shepard inside the machine
            continue;
        }
        aim.target = at;
        aim.hit = true;
        aim.what = ue3::runtime::FullName(actor);
        aim.pawn = player::IsBioPawn(actor) ? actor : nullptr;
        return;
    }
}

// The player's own left (0) or right (1) hand, whichever holds the gun on foot.
vr::controllers::Hand const& BodyHand(vr::controllers::State const& state, int side) {
    return vr::handedness::RoleOfBody(side, state.gunInLeft) == 0 ? state.left : state.right;
}

void StepHands(double deltaSeconds) {
    ue3::Object* const pawn = gMachine.pawn.Live();
    ue3::Object* const mesh = gMachine.mesh.Live();
    auto const frame = view_anchor::SeatView();
    vr::controllers::State const state = vr::controllers::Latest();
    if (pawn == nullptr || mesh == nullptr || !frame || !state.active) return;
    ik::Affine const world = sk::LocalToWorld(mesh);
    auto const inverse = ik::InverseAffine(world);
    if (!inverse || !(frame->unitsPerMeter > 1.0)) return;
    auto const direction = [&](engine::UnrealVector const& v) { return ik::Normalize(ik::TransformDirection(*inverse, ToIk(v))); };
    // The same machine for every arm: a longer one is scaled less.
    double arm = 0.60;
    if (double const measured = hand_calibration::ArmLength(); measured > 0.3 && measured < 1.0) arm = measured;
    double const scale = gSettings.scale * 0.60 / arm;
    engine::UnrealVector const eye = frame->headWorld;
    XrVector3f const& head = frame->head.position;
    ik::Vec3 const seated = gSeat.Step({head.x, head.y, head.z});
    XrVector3f const seatAt{static_cast<float>(seated.x), static_cast<float>(seated.y), static_cast<float>(seated.z)};
    ik::Vec3 const seat = ik::TransformPoint(*inverse, ToIk(engine::ToWorld(*frame, seatAt)));

    Goals goals;
    std::array<bool, 2> tracked{};
    for (std::size_t s = 0; s < 2; ++s) {
        int const side = static_cast<int>(s);
        vr::controllers::Hand const& h = BodyHand(state, side);
        tracked[s] = h.gripValid && h.aimValid;
        if (!tracked[s]) {
            gLag[s].Reset();
            continue;
        }
        // Behind the hand by the machine's weight, in tracking space: turning the machine drags nothing.
        XrVector3f const& p = h.grip.position;
        XrQuaternionf const& q = h.aim.orientation;
        ma::Lag::Sample const lagged = gLag[s].Step({{p.x, p.y, p.z}, {q.x, q.y, q.z, q.w}}, deltaSeconds, gSettings.lagS);
        XrVector3f const at{static_cast<float>(lagged.position.x), static_cast<float>(lagged.position.y), static_cast<float>(lagged.position.z)};
        XrQuaternionf const turned{static_cast<float>(lagged.rotation.x), static_cast<float>(lagged.rotation.y),
            static_cast<float>(lagged.rotation.z), static_cast<float>(lagged.rotation.w)};
        engine::UnrealVector const handWorld = engine::ToWorld(*frame, at);
        engine::Basis const basis = engine::OrientationToWorld(*frame, turned);
        ma::Goal goal;
        goal.hand = ma::HandSeen(seat, ik::TransformPoint(*inverse, ToIk(handWorld)), scale, side);
        goal.controller = ik::Normalize(ik::FromAxes(direction(basis.forward), direction(basis.right), direction(basis.up)));
        if (side == 0) {
            goals.left = goal;
            goals.closed = std::clamp(static_cast<double>(h.squeeze), 0.0, 1.0);
            continue;
        }
        // The cannon keeps off its own cockpit; its target is what the hand's own ray hits.
        ik::Vec3 const points = ik::Rotate(goal.controller, {1.0, 0.0, 0.0});
        ik::Vec3 const held = ma::WithinCone(points, gSettings.coneDeg);
        goal.controller = ik::Normalize(ik::FromTo(points, held) * goal.controller);
        Aim aim;
        TraceAim(pawn, handWorld, FromIk(ik::Normalize(ik::TransformDirection(world, held))), aim);
        goal.target = ik::TransformPoint(*inverse, ToIk(aim.target));
        aim.eye = frame->head.position;
        aim.direction = engine::DirectionToTracking(*frame, {aim.target.x - eye.x, aim.target.y - eye.y, aim.target.z - eye.z});
        aim.atMs = GetTickCount64();
        gAim = std::move(aim);
        ++gCounts.aims;
        goals.right = goal;
    }
    if (!tracked[0] || !tracked[1]) return;
    goals.atMs = GetTickCount64();
    gGoals = goals;
    if (!gHadHands) {
        gHadHands = true;
        ik::Vec3 const eyes = ik::TransformPoint(*inverse, ToIk(eye));
        log::Info("atlas: the hands drive the arms; the eyes at ({:.0f} {:.0f} {:.0f}) of the machine, the player's arm {:.2f} m", eyes.x, eyes.y,
            eyes.z, arm);
    }
}

// `why` names the refusal; nullptr: the smash started.
char const* Smash(ue3::Object* pawn) {
    if (gCurrentCustomAction.Read<std::int32_t>(pawn).value_or(0) != 0) return "the machine is busy";
    ue3::Function* const fn = gStartAction.Get();
    if (fn == nullptr) return "BioPawn.StartCustomAction not found";
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("NewAction", static_cast<std::int32_t>(kMeleeAction)) || !ue3::runtime::Call(pawn, fn, p)) return "the call failed";
    if (!p.ReturnBool().value_or(false)) return "the game refused it";
    ++gCounts.melees;
    return nullptr;
}

// The rocket (SFXGameModeAtlas.TightAim) flies to where the game's own aim was when the trigger was pulled, level ahead: from its
// start until it leaves (SFXPowerCustomAction.ReleaseProjectilePower reads the power's two aim fields) those are the hand's.
void StepRocket() {
    ue3::Object* const pawn = gMachine.pawn.Live();
    bool const power = pawn != nullptr && gCurrentCustomAction.Read<std::int32_t>(pawn).value_or(0) == kPowerAction;
    bool const begins = power && !gRocketRuns;
    gRocketRuns = power;
    if (!power || gAim.atMs == 0 || GetTickCount64() - gAim.atMs > kFreshMs) return;
    ue3::Object* const manager = le3_powers::manager.Read<ue3::Object*>(pawn).value_or(nullptr);
    auto const list = ue3::runtime::IsAlive(manager) ? le3_powers::powers.ElementsOf(manager) : std::nullopt;
    for (int i = 0; list && i < list->count && i < 64; ++i) {
        auto** const slot = static_cast<ue3::Object**>(list->At(i));
        ue3::Object* const rocket = slot != nullptr ? *slot : nullptr;
        if (!ue3::runtime::IsAlive(rocket) || !ue3::IsA(rocket, gRocketClass)) continue;
        // A little short of a wall: the game traces to this place and moves the rocket's start when something is in the way.
        ik::Vec3 const from = ToIk(gAim.from), to = ToIk(gAim.target);
        ik::Vec3 const at = gAim.hit && gAim.pawn == nullptr ? to - ik::Normalize(ik::Vec3{to.x - from.x, to.y - from.y, to.z - from.z}) * 10.0 : to;
        ue3::Vector const place{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)};
        bool const set = le3_powers::SetAim(rocket, gAim.pawn, place);
        if (begins) {
            ++gCounts.rockets;
            log::Info("atlas: rocket {}: {} {}", gCounts.rockets, set ? "toward" : "no aim fields; the game's aim, not",
                gAim.hit ? gAim.what : std::string("the ray's end"));
        }
        return;
    }
}

void StepSwing(Link const& link) {
    vr::controllers::State const state = vr::controllers::Latest();
    auto const frame = view_anchor::SeatView();
    ue3::Object* const pawn = gMachine.pawn.Live();
    if (!state.active || !frame || pawn == nullptr || state.sequence == gSwingSequence) return;
    gSwingSequence = state.sequence;
    vr::controllers::Hand const& hand = BodyHand(state, 0);
    hand_calibration::Throwables const tuned = hand_calibration::GetThrowables();  // the player's own melee stroke
    ik::throwing::SwingInput in;
    in.now = gClock;
    in.tracked = hand.gripValid;
    in.position = {hand.grip.position.x - frame->head.position.x, hand.grip.position.y - frame->head.position.y,
        hand.grip.position.z - frame->head.position.z};
    if (auto const facing = player::Rotation(pawn)) {
        XrVector3f const ahead = engine::DirectionToTracking(*frame, engine::ToBasis(engine::UnrealRotation{0, facing->yaw, 0}).forward);
        in.bodyForward = ik::Normalize(ik::Vec3{ahead.x, 0.0, ahead.z});
    }
    ik::throwing::SwingParams params;
    params.minSpeed = tuned.meleeSpeed;
    params.minTravel = tuned.meleeTravel;
    params.cooldown = tuned.meleeCooldown;
    ik::throwing::SwingStep const stroke = gSwing.Update(in, params);
    if (!stroke.strike) return;
    ++gCounts.swings;
    char const* const no = gClock < gSwingReadyAt ? "just struck" : Smash(pawn);
    if (no == nullptr) {
        gSwingReadyAt = gClock + 1.0;
        if (link.haptic != nullptr) link.haptic(vr::handedness::RoleOfBody(0, state.gunInLeft), 0.09f, 0.9f);
    }
    log::Info("atlas: the left hand's {:.1f} m/s stroke ({:.2f} m): {}", stroke.speed, stroke.travel, no == nullptr ? "the claw smashes" : no);
}

void Leave() {
    DropCopy();
    PauseSlots();
    gMachine = Machine{};
    gGoals = Goals{};
    gAim = Aim{};
    for (ma::Lag& lag : gLag) lag.Reset();
    gSeat.Reset();
    gSwing.Reset();
    gHadHands = false;
    gRetryAt = 0;
}

bool HandAims() { return gPiloting && gSettings.handAim && gAim.atMs != 0 && GetTickCount64() - gAim.atMs <= kFreshMs; }

}  // namespace

void Tick(double deltaSeconds, Link const& link) {
    if (!ue3::runtime::Up()) return;
    RefreshSettings();
    gGameThread.store(GetCurrentThreadId(), std::memory_order_release);
    gClock += std::clamp(deltaSeconds, 0.0, 0.25);
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    auto const mode = head_tracking::GameMode();
    bool const piloting = mode && engine::adapter::GameMode(*mode) == engine::adapter::Mode::Atlas && pawn != nullptr;
    if (piloting != gPiloting || (piloting && pawn != gMachine.pawn.Raw())) {
        if (gPiloting) {
            log::Info("atlas: left the machine (game mode {}): {} poses, {} shots, {} smashes by hand", mode.value_or(255), gCounts.copyPoses,
                gCounts.shots, gCounts.melees);
        }
        Leave();
        gPiloting = piloting;
        if (piloting) {
            ++gCounts.rides;
            ReadMachine(pawn);
        }
    }
    if (!gPiloting || !gMachine.ok) return;
    if (gMachine.mesh.Live() == nullptr) {
        ReadMachine(pawn);  // another mesh on the same machine
        return;
    }
    if (!link.mainMenuOpen) {
        StepHands(deltaSeconds);
        if (gSettings.handAim) StepRocket();
        if (gSettings.swing) StepSwing(link);
    } else if (gGoals.atMs != 0) {
        gGoals.atMs = GetTickCount64();  // still, not dropped
    }
    // The arms once there are hands to follow (a gamepad's player sees the game's empty cockpit).
    bool const want = gSettings.arms && gHadHands;
    if (want && gCopy.Live() == nullptr && GetTickCount64() >= gRetryAt) {
        char const* const no = MakeCopy(controller);
        std::string const why = no != nullptr ? no : "drawn";
        if (why != gCopyWhy) log::Info("atlas: the arms: {}", why);
        gCopyWhy = why;
        gRetryAt = GetTickCount64() + 2000;
    } else if (!want && gCopy.Raw() != nullptr) {
        DropCopy();
    }
    // The machine's own cannon arm: the muzzle flash and the tracer leave from its socket.
    if (gMeshSlot < 0) gMeshSlot = engine::bone_pose::RegisterPostPose(&AfterMeshPose);
    if (gMeshSlot >= 0) engine::bone_pose::SetPostPoseMesh(gMeshSlot, gHadHands && gSettings.handAim ? gMachine.mesh.Live() : nullptr);
}

bool Piloting() { return gPiloting; }

void AdjustPad(gamepad::Options& options) {
    if (!gPiloting) return;
    options.leftTrigger = true;
    options.leftTriggerShoulder = false;
}

bool ShotRotation(ue3::Rotator const& game, ue3::Rotator& out) {
    if (!HandAims()) return false;
    // As every ME3 weapon starts its trace (SFXWeapon.CalcWeaponFire): the camera moved along its forward to the pawn's plane.
    auto const camera = player::CameraPov(player::Camera(player::Controller()));
    auto const at = player::Location(gMachine.pawn.Live());
    if (!camera || camera->location == nullptr || camera->rotation == nullptr || !at) return false;
    engine::UnrealVector const forward = engine::ToBasis(engine::UnrealRotation{camera->rotation->pitch, camera->rotation->yaw, 0}).forward;
    gs::Vec const start = gs::ProjectedStart(ToVec(ToUnreal(*camera->location)), ToVec(forward), ToVec(ToUnreal(*at)));
    auto const rotation = gs::Toward(start, ToVec(gAim.target), game.pitch, game.yaw);
    if (!rotation) return false;
    out = ue3::Rotator{rotation->pitch, rotation->yaw, 0};
    if (++gCounts.shots <= 3) {
        log::Info("atlas: shot {}: game pitch {} yaw {} -> pitch {} yaw {}, toward {} {:.1f} m out", gCounts.shots, game.pitch, game.yaw, out.pitch,
            out.yaw, gAim.hit ? gAim.what : std::string("the ray's end"),
            std::hypot(gAim.target.x - start.x, gAim.target.y - start.y, gAim.target.z - start.z) / engine::kUnitsPerMeter);
    }
    return true;
}

std::optional<vr::aim_ray::Ray> AimRay() {
    if (!HandAims()) return std::nullopt;
    vr::aim_ray::Ray ray;
    ray.valid = true;
    ray.origin = gAim.eye;
    ray.direction = gAim.direction;
    return ray;
}

std::string StatusJson() {
    auto const vec = [](ik::Vec3 const& v) { return std::format("[{:.1f},{:.1f},{:.1f}]", v.x, v.y, v.z); };
    auto const flag = [](bool b) { return b ? "true" : "false"; };
    bool const fresh = gGoals.atMs != 0 && GetTickCount64() - gGoals.atMs <= kFreshMs;
    ue3::Object* const mesh = gMachine.mesh.Live();
    std::string text = std::format("{{\"piloting\":{},\"machine\":{},\"hands\":{},\"arms\":{},\"copy\":\"{}\",\"meshHidden\":{},\"handAim\":{},"
                                   "\"swing\":{},\"lagS\":{:.3f},",
        flag(gPiloting), flag(gMachine.ok), flag(fresh), flag(gSettings.arms), gCopyWhy,
        flag(mesh != nullptr && gHiddenGame.ReadBool(mesh).value_or(false)), flag(gSettings.handAim), flag(gSettings.swing), gSettings.lagS);
    text += std::format("\"aim\":{{\"valid\":{},\"hit\":{},\"what\":\"{}\",\"target\":[{:.0f},{:.0f},{:.0f}]}},", flag(HandAims()), flag(gAim.hit),
        gAim.what, gAim.target.x, gAim.target.y, gAim.target.z);
    text += std::format("\"left\":{{\"ok\":{},\"hand\":{},\"wrist\":{},\"elbow\":{},\"points\":{}}},", flag(gPosedLeft.ok), vec(gGoals.left.hand),
        vec(gPosedLeft.wrist), vec(gPosedLeft.elbow), vec(gPosedLeft.direction));
    text += std::format("\"right\":{{\"ok\":{},\"hand\":{},\"wrist\":{},\"elbow\":{},\"muzzle\":{},\"points\":{}}},", flag(gPosedRight.ok),
        vec(gGoals.right.hand), vec(gPosedRight.wrist), vec(gPosedRight.elbow), vec(gPosedRight.muzzle), vec(gPosedRight.direction));
    text += std::format("\"rides\":{},\"copyPoses\":{},\"meshPoses\":{},\"shots\":{},\"rockets\":{},\"swings\":{},\"melees\":{},\"broken\":{}}}", gCounts.rides,
        gCounts.copyPoses, gCounts.meshPoses, gCounts.shots, gCounts.rockets, gCounts.swings, gCounts.melees, flag(gBroken.load()));
    return text;
}

void LogStats() {
    if (gCounts.rides == 0) return;
    log::Info("    atlas: {}, {} rides, arms {} ({} poses, {} on the machine), {} aims, {} shots, {} strokes, {} smashes{}",
        gPiloting ? "piloting" : "on foot", gCounts.rides, gCopyWhy, gCounts.copyPoses, gCounts.meshPoses, gCounts.aims, gCounts.shots,
        gCounts.swings, gCounts.melees, gBroken.load() ? ", BROKEN (a fault while posing)" : "");
}

std::string Command(std::string const& arguments) {
    std::istringstream words(arguments);
    std::string verb, value;
    words >> verb >> value;
    auto const applied = [] {
        gSettingsMs = 0;
        RefreshSettings();
        return "atlas: " + gSettingsText;
    };
    auto const choose = [&](std::optional<bool>& setting) {
        setting = value == "on" ? std::optional<bool>(true) : value == "off" ? std::optional<bool>(false) : std::nullopt;
        return applied();
    };
    if (verb.empty() || verb == "status") return "atlas: " + StatusJson();
    if (verb == "arms") return choose(gArmsOverride);
    if (verb == "aim") return choose(gAimOverride);
    if (verb == "swing") return choose(gSwingOverride);
    if (verb == "lag") {
        auto const v = ini::Number(value);
        gLagOverride = v ? std::optional<double>(std::clamp(*v, 0.0, 1.0)) : std::nullopt;
        return applied();
    }
    if (verb == "scale") {
        auto const v = ini::Number(value);
        gScaleOverride = v ? std::optional<double>(std::clamp(*v, 1.0, 4.0)) : std::nullopt;
        return applied();
    }
    if (verb == "whole") {
        gWhole = value == "on";
        return gWhole ? "atlas: the whole copy drawn" : "atlas: the copy's arms alone";
    }
    if (verb == "copy") {
        std::string text = "atlas: the drawn copy (" + gCopyWhy + "), then the machine's own mesh";
        for (ue3::Object* const c : {gCopy.Live(), gMachine.mesh.Live()}) {
            if (c == nullptr) {
                text += "\n  none";
                continue;
            }
            auto const yes = [&](ue3::FieldRef& f) { return f.ReadBool(c).value_or(false) ? 1 : 0; };
            ik::Vec3 const origin = ik::TransformPoint(sk::LocalToWorld(c), {0.0, 0.0, 0.0});
            text += std::format("\n  {}: hidden {}, ownerNoSee {}, onlyOwnerSee {}, last drawn {:.2f}, scale {:.2f}, at {:.0f} {:.0f} {:.0f}, {} bones",
                ue3::runtime::FullName(c), yes(gHiddenGame), yes(gOwnerNoSee), yes(gOnlyOwnerSee), gLastRender.Read<float>(c).value_or(-1.0f),
                gComponentScale.Read<float>(c).value_or(0.0f), origin.x, origin.y, origin.z, sk::SpaceBases(c).size());
        }
        return text;
    }
    if (verb == "melee") {
        ue3::Object* const pawn = gPiloting ? gMachine.pawn.Live() : nullptr;
        if (pawn == nullptr) return "atlas: not piloting one";
        char const* const no = Smash(pawn);
        return std::string("atlas: ") + (no != nullptr ? no : "the claw smashes");
    }
    if (verb == "bones") {
        ue3::Object* const mesh = gMachine.mesh.Live();
        auto const ref = mesh != nullptr ? sk::ReadRefSkeleton(mesh) : std::nullopt;
        auto const frame = view_anchor::SeatView();
        if (!ref) return "atlas: no machine";
        std::string text = "atlas: component space, ahead right up";
        if (auto const inverse = ik::InverseAffine(sk::LocalToWorld(mesh)); inverse && frame) {
            ik::Vec3 const eye = ik::TransformPoint(*inverse, ToIk(frame->headWorld));
            text += std::format("\n  the eyes: {:.1f} {:.1f} {:.1f}", eye.x, eye.y, eye.z);
        }
        for (char const* name : {"God", "Spine01", "LeftShoulder", "LeftArm", "LeftHand", "RightShoulder", "RightArm", "RightHand", "rightCannon"}) {
            if (auto const at = sk::BoneLocation(mesh, Named(*ref, name), sk::Space::Component)) {
                text += std::format("\n  {}: {:.1f} {:.1f} {:.1f}", name, at->x, at->y, at->z);
            }
        }
        return text;
    }
    return "usage: mevr atlas [status | arms on|off|auto | aim on|off|auto | swing on|off|auto | lag <seconds>|auto | scale <x>|auto | melee | bones | copy | whole on|off]";
}

void Shutdown() {
    Leave();
    gPiloting = false;
    for (int* const slot : {&gCopySlot, &gMeshSlot}) {
        if (*slot >= 0) engine::bone_pose::UnregisterPostPose(*slot);
        *slot = -1;
    }
    gGameThread.store(0, std::memory_order_release);
}

} // namespace mevr::game::atlas_arms

#endif // MEVR_GAME_LE3
