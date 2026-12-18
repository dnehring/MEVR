// SPDX-License-Identifier: GPL-3.0-only
#include "engine/BonePose.hpp"

#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/CombatStance.hpp"
#include "core/ik/HandMirror.hpp"
#include "core/ik/PoseGraft.hpp"
#include "core/ik/Stepping.hpp"
#include "core/ik/TwoHand.hpp"
#include "engine/Addresses.hpp"
#include "engine/Engine.hpp"
#include "engine/ClipPose.hpp"
#include "engine/HairPose.hpp"
#include "engine/NativeHook.hpp"
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "engine/ScenePose.hpp"
#endif
#include "engine/Skeleton.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace mevr::engine::bone_pose {
namespace {

// The skeletal mesh component, as our reflection layer's pointer.
using Mesh = ue3::Object;

constexpr char const* kHookName = "USkeletalMeshComponent::UpdateSkelPose";

// Verified as a function start in .pdata and by its code (research/14): it sizes SpaceBases and
// LocalAtoms to the RefSkeleton with 0x20-byte elements, blends the AnimTree into LocalAtoms and
// calls ComposeSkeleton (0x580A60). USkeletalMeshComponent::Tick calls it at 0x58D709 with the
// frame's DeltaTime; Attach and the various force-update paths call it with 0. LE1 and LE2 (ME2: 0x79B8A0, the same
// function; research/le2-vrik.md "UpdateSkelPose"); LE3 0x796EB0 has the same call ABI and atom layout
// (research/le3-body-pose.md). The game-specific hook address remains owned by engine/Addresses.hpp.
constexpr std::uint32_t kUpdateSkelPoseRva = addresses::kUpdateSkelPose;

// (this, DeltaTime, bTickFaceFX); callers also set r9, which the function never reads. All four
// register arguments are passed through unchanged.
using tUpdateSkelPose = void(Mesh* self, float deltaTime, unsigned tickFaceFx, unsigned unused);
NativeHook<tUpdateSkelPose> gHook;
std::uintptr_t gModuleBase = 0;

// Fixed-slot post-pose mesh registry (runs after scene_pose, before hair_pose).
// Fast path checks gActivePostCount lock-free; when non-zero, snapshots matching callbacks
// onto the stack under a brief shared SRWLOCK so mesh/fn pairs can never tear across slot reuse,
// and invokes them outside the lock.
struct PostPoseSlot {
    ue3::Object const* mesh = nullptr;  // guarded by gPostLock
    PostPoseFn fn = nullptr;            // guarded by gPostLock
    bool used = false;                  // guarded by gPostLock
};
SRWLOCK gPostLock = SRWLOCK_INIT;
std::array<PostPoseSlot, kMaxPostPoseSlots> gPostSlots{};
std::atomic<int> gActivePostCount{0};

void RunPostPoseSlots(Mesh* self) {
    if (self == nullptr || gActivePostCount.load(std::memory_order_acquire) <= 0) {
        return;
    }
    std::array<PostPoseFn, kMaxPostPoseSlots> matched{};
    int count = 0;
    AcquireSRWLockShared(&gPostLock);
    for (PostPoseSlot const& slot : gPostSlots) {
        if (slot.used && slot.mesh == self && slot.fn != nullptr) {
            matched[static_cast<std::size_t>(count++)] = slot.fn;
        }
    }
    ReleaseSRWLockShared(&gPostLock);
    for (int i = 0; i < count; ++i) {
        matched[static_cast<std::size_t>(i)](self);
    }
}

void ClearAllPostPoseSlots() {
    AcquireSRWLockExclusive(&gPostLock);
    for (PostPoseSlot& slot : gPostSlots) {
        slot.mesh = nullptr;
        slot.fn = nullptr;
        slot.used = false;
    }
    gActivePostCount.store(0, std::memory_order_release);
    ReleaseSRWLockExclusive(&gPostLock);
}

// A request is only good for the mesh it was made for: the same component address, owned by the
// same actor, in the same world, and recent. Across a level load the mod doesn't tick, and a new
// component with the same skeleton can land at a freed address (another actor's, or one in the
// new level); the owner and world catch that, the age catches anything else the mod missed.
// Published every mod tick, so a write normally uses the previous tick's request.
constexpr ULONGLONG kMaxRequestAgeMs = 500;

// What to write. The hook compares the mesh address lock-free, then checks the rest and copies
// the request under the lock and works on the copy.
std::atomic<Mesh const*> gMesh{nullptr};
SRWLOCK gRequestLock = SRWLOCK_INIT;
Request gRequest;
void const* gRequestOwner = nullptr;  // compared by address only, never dereferenced
void const* gRequestWorld = nullptr;  // engine::World() when published; compared by address only
ULONGLONG gRequestTimeMs = 0;
std::atomic<bool> gBroken{false};  // an access violation in the writer: writes stop for good

// Stats (any thread; the hook normally runs on the game thread).
std::atomic<unsigned> gCalls{0};
std::atomic<unsigned> gPlayerCalls{0};
std::atomic<unsigned> gWrites{0};
// The unscaled body (research/58): the last write's eye height and floor (UnscaledBody), under gSampleLock.
Unscaled gUnscaled;
std::uint64_t gUnscaledMs = 0;
std::atomic<std::uint64_t> gTotalWrites{0};
std::atomic<unsigned> gRejects{0};
// Writes in which a solve moved a kept bone (Request::keep), which then kept its animated entry.
std::atomic<unsigned> gKeptMoves{0};
std::atomic<std::uint64_t> gTotalKeptMoves{0};
std::atomic<char const*> gLastReject{nullptr};
struct Slot {
    std::atomic<std::uintptr_t> key{0};
    std::atomic<unsigned> count{0};
};
Slot gCallers[4];
Slot gThreads[4];

struct Sample {
    bool valid = false;
    ik::ArmResult result;
    ik::Vec3 target;
    float deltaTime = 0.0f;
};
struct TorsoSample {
    bool valid = false;
    ik::TorsoResult result;
    double collars[2] = {0.0, 0.0};  // degrees each clavicle turned
    double stretch[2] = {1.0, 1.0};
};
SRWLOCK gSampleLock = SRWLOCK_INIT;
Sample gSamples[2];
// The forearm's twist per arm (core/ik/ForearmTwist): the writer's continuity (the last angle, the neutral), and the sample.
struct TwistState {
    Mesh const* mesh = nullptr;
    ULONGLONG timeMs = 0;
    ik::forearm_twist::Result last;
};
TwistState gTwist[2];
TorsoSample gTorso;
// The torso's last result for LatestTorso (not cleared by the heartbeat).
Mesh const* gLatestTorsoMesh = nullptr;
ik::TorsoResult gLatestTorso;
ULONGLONG gLatestTorsoTimeMs = 0;
std::atomic<bool> gHalfTurnMemory{true};
// The seated legs' last write for LatestSeatedLegs.
Mesh const* gSeatedLegsMesh = nullptr;
SeatedLegs gSeatedLegs;
ULONGLONG gSeatedLegsTimeMs = 0;
// The head bone before our writes (AnimatedHead).
Mesh const* gAnimatedMesh = nullptr;
ik::Vec3 gAnimatedHead;
ULONGLONG gAnimatedTimeMs = 0;
// The whole pose before our writes (AnimatedPose), the base pose's last result and capture.
Mesh const* gAnimatedPoseMesh = nullptr;
std::vector<ik::Transform> gAnimatedPose;
ULONGLONG gAnimatedPoseMs = 0;
Mesh const* gBaseMesh = nullptr;
BaseSample gBase;
ULONGLONG gBaseMs = 0;
std::uint64_t gBaseWrites = 0;
BaseCapture gBaseCapture;
// Both hands before our writes (AnimatedHands), and the support grip's last result.
Mesh const* gHandsMesh = nullptr;
Hands gAnimatedHands;
ULONGLONG gHandsTimeMs = 0;
Mesh const* gSupportMesh = nullptr;
SupportSample gSupport;
ULONGLONG gSupportTimeMs = 0;
// Hand contact's last result (LatestContact).
Mesh const* gContactMesh = nullptr;
ContactSample gContact;
ULONGLONG gContactTimeMs = 0;
// The scene's hands (SetSceneHands; game thread both ends) and the writer's last use of them (LatestSceneHands).
std::optional<SceneHands> gSceneHands;
ULONGLONG gSceneHandsTimeMs = 0;
Mesh const* gSceneHandsMesh = nullptr;
SceneHandsSample gSceneHandsSample;
ULONGLONG gSceneHandsSampleTimeMs = 0;
std::uint64_t gSceneHandsWrites = 0;
// Each hand's progress toward the face over the writes (ik::scene_hands::StepProgress; the writer's thread), NaN after a pause.
std::array<double, 2> gSceneProgress{std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN()};
ULONGLONG gSceneProgressMs = 0;
// The fingers' last result (LatestFingers).
Mesh const* gFingersMesh = nullptr;
FingersSample gFingers;
ULONGLONG gFingersTimeMs = 0;
// The gun in the left hand: the right hand bone the gun hangs on as written (MirroredGunHand), under gSampleLock.
Mesh const* gMirrorMesh = nullptr;
ik::Transform gMirrorHand;
ULONGLONG gMirrorTimeMs = 0;
// The gun kick each call left in the pose (WrittenGunKicks), under gSampleLock.
KickSamples gKicks;
// Hands closer than Support::minSpanMeters: the distance reported, so the hold lets go.
constexpr double kCrossedMeters = 99.0;
bool gFirstWriteLogged = false;  // game thread
std::atomic<double> gStepDrop{0.0};  // the stepped legs' drop on the last write (research/79)
std::atomic<bool> gFirstWriteReady{false};

// Counts `key` in the first slot that holds it or is free (distinct callers / threads).
void Count(Slot (&slots)[4], std::uintptr_t key) {
    for (Slot& slot : slots) {
        std::uintptr_t current = slot.key.load(std::memory_order_relaxed);
        if (current == 0 && slot.key.compare_exchange_strong(current, key, std::memory_order_relaxed)) {
            current = key;
        }
        if (current == key) {
            slot.count.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
}

void Reject(char const* why) {
    gRejects.fetch_add(1, std::memory_order_relaxed);
    gLastReject.store(why, std::memory_order_relaxed);
}

std::string EntryBytes(void const* address) {
    auto const* const bytes = static_cast<unsigned char const*>(address);
    std::string text;
    for (int i = 0; i < 16; ++i) {
        text += std::format("{:02x} ", bytes[i]);
    }
    return text;
}

// The wrist target for an arm, in component space.
bool Goal(Request const& request, std::span<ik::Transform const> pose, int side, ik::Vec3& wrist) {
    Arm const& arm = request.arms[side];
    if (arm.target == Target::Component) {
        wrist = arm.wrist;
        return true;
    }
    // Chest: from the shoulders' midpoint (or this shoulder alone), in this arm's lengths.
    ik::Vec3 const shoulder = pose[arm.chain.upper].translation;
    double const length = ik::Length(pose[arm.chain.fore].translation - shoulder) +
        ik::Length(pose[arm.chain.hand].translation - pose[arm.chain.fore].translation);
    Arm const& other = request.arms[1 - side];
    ik::Vec3 outward = side == 1 ? request.body.right : request.body.right * -1.0;
    ik::Vec3 chest = shoulder - outward * (0.35 * length);  // about half the shoulder width
    if (other.chain.upper >= 0 && other.chain.upper < static_cast<int>(pose.size())) {
        chest = (shoulder + pose[other.chain.upper].translation) * 0.5;
    }
    wrist = chest + (request.body.forward * arm.wrist.x + outward * arm.wrist.y + request.body.up * arm.wrist.z) * length;
    return std::isfinite(wrist.x) && std::isfinite(wrist.y) && std::isfinite(wrist.z);
}

// ActorComponent.Owner, found through our reflection layer on the game thread (Install, Publish) and only
// read by the hook. -1: not found (no request is then published).
std::atomic<std::int32_t> gOwnerOffset{-1};

bool ResolveOwner() {
    if (gOwnerOffset.load(std::memory_order_acquire) >= 0) {
        return true;
    }
    if (!ue3::runtime::Up()) {
        return false;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    std::optional<ue3::PropertyInfo> const owner = r.PropertyOf(r.FindClass("Engine.ActorComponent"), "Owner");
    ue3::runtime::FlushNotes();
    if (!owner || owner->elementSize != static_cast<std::int32_t>(sizeof(void*))) {
        return false;
    }
    gOwnerOffset.store(owner->offset, std::memory_order_release);
    return true;
}

bool ReadOwnerGuarded(Mesh const* mesh, std::uint32_t offset, void const** out) noexcept {
    __try {
        *out = ue3::Reflection::Read<void const*>(mesh, offset);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *out = nullptr;
        return false;
    }
}

void const* OwnerOf(Mesh const* mesh) {
    std::int32_t const offset = gOwnerOffset.load(std::memory_order_acquire);
    if (mesh == nullptr || offset < 0) {
        return nullptr;
    }
    void const* owner = nullptr;
    return ReadOwnerGuarded(mesh, static_cast<std::uint32_t>(offset), &owner) ? owner : nullptr;
}

void const* CurrentWorld() {
    return engine::World();
}

// The explore stance's left hand on the gun for this call (StanceHands::leftInRight; set by the stance's hands stage,
// read by Write for AnimatedHands; the hook's thread). Reset at the start of every hook call.
thread_local bool tStanceLeftOnGun = false;
thread_local int tStanceRightHand = -1;
thread_local ik::Transform tStanceLeftInRight;

// The current hold (the writer's thread): its serial, and the guided calibration's span if it took that at its first write
// (Support::useCalibratedSpan), kept while the hold blends out after a release.
// (The two-hand aim's rule is in ApplySupport.)
thread_local std::uint32_t tHeldHold = 0;
thread_local std::optional<ik::Vec3> tHoldCalibratedSpan;

// The support grip on this write's goals (Request::support). Measures the left goal's distance from
// the grab zone (a capsule along the gun and the foregrip; at the one-hand pose while not held; at the
// two-hand pose while held, like Overlord's grip_presenter: a correctly held rifle must not drop when
// the right wrist turns), then blends the right hand toward the two-hand rotation and the left wrist
// onto the foregrip. Adapted from Overlord's grip_presenter.hpp (https://github.com/Aeka0/Overlord,
// GPL-3.0, Aeka0).
SupportSample ApplySupport(Support const& s, double handScale, ik::ArmGoal& left, ik::ArmGoal& right) {
    SupportSample out;
    double const unitsPerMeter = s.unitsPerMeter > 1e-6 && std::isfinite(s.unitsPerMeter) ? s.unitsPerMeter : 50.0;
    double const blend = std::clamp(std::isfinite(s.blend) ? s.blend : 0.0, 0.0, 1.0);
    ik::Vec3 const span = s.foregrip.translation * handScale;
    ik::Quat const one = right.rotation;
    ik::Vec3 const controller = left.wrist;
    double const minSpan = s.minSpanMeters * unitsPerMeter;
    // Two-hand aim (the owner, 2026-12-11): one fixed relation between the hands and the gun, wherever on the gun the left
    // hand took hold. The barrel turns so the gun's foregrip lies on the line from the right hand to the left controller
    // (with the guided calibration, Calibrated: the calibrated span instead), eased in over the blend, and the drawn left
    // hand goes to the foregrip and stays there while held. Not the grab's line captured (before 2026-12-11: a different
    // offset on every grab), nor the hand slid along the barrel to its distance (c44f3eb2: the hand slid up and down the gun
    // as the hands moved). The calibrated span is decided at a hold's first write and kept while it blends out.
    if (s.hold != 0 && s.hold != tHeldHold) {
        tHeldHold = s.hold;
        bool const calibrated = s.twoHandAim && s.useCalibratedSpan && std::isfinite(s.calibratedSpan.x) &&
            std::isfinite(s.calibratedSpan.y) && std::isfinite(s.calibratedSpan.z) && ik::Length(s.calibratedSpan) > std::max(minSpan, 0.5);
        tHoldCalibratedSpan = calibrated ? std::optional<ik::Vec3>(s.calibratedSpan) : std::nullopt;
    } else if (s.hold == 0 && blend <= 0.0) {
        tHeldHold = 0;
        tHoldCalibratedSpan.reset();
    }
    out.calibrated = tHoldCalibratedSpan.has_value();
    ik::Vec3 const aimSpan = tHoldCalibratedSpan ? *tHoldCalibratedSpan : span;  // what two-hand aim puts on the hands' line
    std::optional<ik::Quat> two;
    if (s.twoHandAim) {
        two = ik::TwoHandRotation(one, aimSpan, right.wrist, controller, minSpan);
    }
    ik::Quat const check = blend > 0.0 && two ? *two : one;
    ik::Vec3 const foregripAt = right.wrist + ik::Rotate(check, span);
    out.foregripMeters = ik::Length(controller - foregripAt) / unitsPerMeter;
    if (s.twoHandAim && !two) {
        out.distanceMeters = kCrossedMeters;  // the hands define no axis
    } else {
        // The grab zone: the capsule along the gun (as posed for the check) and the foregrip.
        auto const zone = s.hasGun ? ik::MakeSupportZone(right.wrist, check, s.barrel, s.muzzle, s.foregrip.translation, handScale,
                                         s.frontMeters * unitsPerMeter, s.pastMeters * unitsPerMeter)
                                   : std::nullopt;
        out.distanceMeters = (zone ? ik::DistanceToZone(controller, *zone) : ik::Length(controller - foregripAt)) / unitsPerMeter;
        if (zone) {
            ik::Vec3 const axis = ik::Normalize(zone->end - zone->start, ik::Rotate(check, s.barrel));
            ik::Vec3 const rel = controller - right.wrist;
            out.alongMeters = ik::Dot(rel, axis) / unitsPerMeter;
            // The gun's frame for the vent's receiver zone (core/ik/Vent): its top squared against the axis, its
            // right from the two (component space is left-handed: right = up x forward).
            if (s.hasUp && ik::Length(s.up) > 1e-6) {
                ik::Vec3 top = ik::Rotate(check, s.up);
                top = top - axis * ik::Dot(top, axis);
                if (ik::Length(top) > 1e-6) {
                    top = ik::Normalize(top);
                    ik::Vec3 const side = ik::Cross(top, axis);
                    out.upMeters = ik::Dot(rel, top) / unitsPerMeter;
                    out.sideMeters = ik::Dot(rel, side) / unitsPerMeter;
                    out.gunFrame = true;
                }
            }
        }
    }
    out.blend = blend;
    if (blend <= 0.0) {
        return out;
    }
    ik::Quat const held = two ? *two : one;
    ik::Quat const rotation = blend >= 1.0 ? held : ik::Slerp(one, held, blend);
    right.rotation = rotation;
    out.twoHand = two.has_value();
    out.swingDegrees = ik::AngleBetween(one, rotation) * 180.0 / 3.14159265358979323846;
    // The left hand on the gun's foregrip (one place per gun, wherever it took hold).
    ik::Vec3 const onGun = right.wrist + ik::Rotate(rotation, span);
    left.wrist = controller + (onGun - controller) * blend;
    if (s.hasRotation) {
        ik::Quat const hand = ik::Normalize(rotation * s.foregrip.rotation);
        left.rotation = left.hasRotation ? ik::Slerp(left.rotation, hand, blend) : hand;
        left.hasRotation = true;
    }
    return out;
}

// ---- Root-motion steps between the goals and the write (GoalFrame, StepRule; research/le2-vrik.md) ----------------------

SRWLOCK gStepLock = SRWLOCK_INIT;
StepSettings gStepSettings;  // under gStepLock
StepStats gStepStats;        // under gStepLock
std::atomic<int> gStepLines{0};
constexpr int kMaxStepLines = 60;  // detailed lines per process (a vault has three big steps), then only the heartbeat's counts
constexpr double kStepLineUnits = 20.0;  // a detailed line for a step past this (the vault's: 20-113 units); every one is counted

std::string Text(ik::Vec3 const& v) {
    return std::format("({:.1f}, {:.1f}, {:.1f})", v.x, v.y, v.z);
}

// The step between the goals' frame and this call (component now <- component then), or nullopt: none, or below the rule's
// `units`, or the rule off. All lock-taking stats updates and logging are deferred into `out` (committed after __try).
struct DeferredStep {
    bool valid = false;
    ik::Step step;
    bool logLine = false;
    bool rooted = false;
    ik::Vec3 rootMove;
    bool viewOnAnchor = false;
    StepRule rule = StepRule::Off;
};

std::optional<ik::Transform> StepSince(Request const& request, Mesh const* mesh, skeleton::RefBonesView const& refBones,
    std::span<ik::Transform const> pose, StepSettings const& settings, DeferredStep& out) {
    GoalFrame const& f = request.frame;
    if (!f.valid) {
        return std::nullopt;
    }
    int const count = static_cast<int>(pose.size());
    ik::StepInput in;
    in.rule = settings.rule;
    in.units = settings.units;
    in.viewOnAnchor = f.viewOnAnchor;
    in.componentThen = f.componentToWorld;
    in.componentNow = skeleton::LocalToWorld(mesh);
    in.anchorKnown = f.anchor >= 0 && f.anchor < count && refBones.Key(f.anchor) == f.anchorKey;
    in.anchorThen = f.anchorAt;
    in.anchorNow = in.anchorKnown ? pose[static_cast<std::size_t>(f.anchor)].translation : ik::Vec3{};
    ik::Step const step = ik::FindStep(in);
    out.valid = true;
    out.step = step;
    out.viewOnAnchor = f.viewOnAnchor;
    out.rule = settings.rule;
    if (step.seen && step.anchorUnits > kStepLineUnits && gStepLines.fetch_add(1, std::memory_order_relaxed) < kMaxStepLines) {
        out.logLine = true;
        out.rooted = f.root >= 0 && f.root < count;
        out.rootMove = out.rooted ? pose[static_cast<std::size_t>(f.root)].translation - f.rootAt : ik::Vec3{};
    }
    return step.toNow;
}

// The gun's bones for the left hand (Request::mirror) as published: in range, the same names, the first hanging on the right
// hand bone and each other one below an earlier one.
bool MirrorBonesMatch(skeleton::RefBonesView const& refBones, Request const& request, std::span<int const> parents, int count, int rightHand) {
    Mirror const& m = request.mirror;
    if (m.gunCount <= 0 || m.gunCount > kMaxGunBones || rightHand < 0 || rightHand >= count) {
        return false;
    }
    for (int k = 0; k < m.gunCount; ++k) {
        int const bone = m.gunBones[static_cast<std::size_t>(k)];
        if (bone < 0 || bone >= count || refBones.Key(bone) != m.gunKeys[static_cast<std::size_t>(k)]) {
            return false;
        }
        int const parent = parents[static_cast<std::size_t>(bone)];
        bool const hangs = k == 0 ? parent == rightHand
                                  : std::find(m.gunBones.begin(), m.gunBones.begin() + k, parent) != m.gunBones.begin() + k;
        if (!hangs) {
            return false;
        }
    }
    return true;
}

// Copies the request for `self`, or false if there's nothing to write for it.
// Uses full struct copy-assignment (`copy = gRequest`): std::vector copy-assignment reuses destination
// capacity with zero allocations in steady state, shared_ptr fields are O(1) refcount copies, and any
// future field added to Request is automatically copied without needing a manual line here.
bool TakeRequest(Mesh const* self, Request& copy) {
    void const* const owner = OwnerOf(self);
    void const* const world = CurrentWorld();
    ULONGLONG const now = GetTickCount64();
    char const* stale = nullptr;
    AcquireSRWLockShared(&gRequestLock);
    bool matches = gRequest.mesh == self;
    if (matches) {
        if (gRequestOwner != owner) {
            stale = "the mesh's owner changed (another component at the same address)";
        } else if (gRequestWorld != world) {
            stale = "the world changed since the request (level load)";
        } else if (now >= gRequestTimeMs && now - gRequestTimeMs > kMaxRequestAgeMs) {
            stale = "request too old (the mod stopped publishing)";
        }
        matches = stale == nullptr;
    }
    if (matches) {
        copy = gRequest;
    }
    ReleaseSRWLockShared(&gRequestLock);
    if (stale != nullptr) {
        // Stop matching this address until the mod publishes again.
        Mesh const* expected = self;
        gMesh.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
        Reject(stale);
    }
    return matches;
}

// How long the free left hand's hold-off from the gun takes to come back after the support grip let go (its blend out ended):
// the hand left on the foregrip sits inside the gun's capsule, and a full push at once would throw it 7 cm in a frame.
constexpr double kOtherHandEaseS = 0.25;

// Hand contact (Request::contact, research/73): each enabled hand's final goal pushed out of the people near the player,
// sliding along them. The right hand and the gun it holds are one rigid thing (Contact::gun, section 5): pushed out of the
// people and the walls together, so a barrel stops at a body or a wall. A left hand the support grip holds on the gun moves by
// as much as the right (one gun) and its own contact isn't measured; a free left hand stops at the gun too
// (Contact::otherHand). Where each hand was pushed to is kept for the next call (the side it came from: core/ik/HandContact).
// `mirrored`: the goals are in role order with the gun in the left hand (Request::mirror), so a role's palm is measured on the
// other side's hand bones.
void ApplyContact(Request const& request, std::span<ik::Transform const> pose, bool support, std::array<bool, 2> const& haveGoal,
    std::array<ik::ArmGoal, 2>& goals, ContactSample& sample, double deltaTime, bool mirrored) {
    namespace hc = ik::hand_contact;
    thread_local std::optional<ik::Vec3> tPreviousLeft;
    thread_local std::optional<hc::Held> tPreviousRight;
    thread_local double tOtherHandWeight = 1.0;
    thread_local std::vector<hc::Capsule> tLeftObstacles;
    Contact const& contact = request.contact;
    bool const leftOnGun = support && request.support.hold != 0;
    double const radius = contact.handRadius;
    auto const usable = [&](int side) {
        int const bodySide = mirrored ? 1 - side : side;
        return haveGoal[side] && request.arms[bodySide].target == Target::Component && contact.hands[bodySide] && radius > 0.0;
    };
    // The palm, not the wrist joint: halfway to the middle finger's knuckle as the animation holds the hand, turned with the
    // goal's rotation (the fingers module's bones; without them the wrist itself).
    auto const palmOf = [&](int side) {
        ik::Vec3 palm;
        int const bodySide = mirrored ? 1 - side : side;
        int const handBone = request.arms[bodySide].chain.hand;
        int const knuckle = request.fingers.hands[bodySide].bones.fingers[2].joints[0];
        if (goals[side].hasRotation && handBone >= 0 && knuckle >= 0 && static_cast<std::size_t>(handBone) < pose.size() &&
            static_cast<std::size_t>(knuckle) < pose.size()) {
            ik::Transform const& h = pose[static_cast<std::size_t>(handBone)];
            ik::Vec3 const local = ik::Rotate(ik::Conjugate(h.rotation), pose[static_cast<std::size_t>(knuckle)].translation - h.translation);
            if (ik::Length(local) < radius * 4.0) {
                palm = ik::Rotate(goals[side].rotation, local) * 0.5;
            }
        }
        return palm;
    };
    auto const partOf = [&](int capsule) {
        return capsule >= 0 && static_cast<std::size_t>(capsule) < contact.capsules.size()
            ? contact.capsules[static_cast<std::size_t>(capsule)].part
            : hc::Part::None;
    };
    // The gun on the gun hand's final goal (the support grip, the sight shift and the kick in it).
    std::optional<hc::Gun> gun;
    int const gunSide = mirrored ? 0 : 1;
    if (contact.gun && haveGoal[1] && goals[1].hasRotation && request.arms[gunSide].target == Target::Component) {
        int const handBone = request.arms[1].chain.hand;  // the right hand bone the gun hangs on (its scale), mirrored or not
        double const handScale = handBone >= 0 && static_cast<std::size_t>(handBone) < pose.size() &&
                                         pose[static_cast<std::size_t>(handBone)].scale > 1e-6
                                     ? pose[static_cast<std::size_t>(handBone)].scale
                                     : 1.0;
        gun = hc::GunOnHand(goals[1].wrist, goals[1].rotation, contact.gunBarrel, contact.gunMuzzle, handScale, contact.gunRadius,
            contact.gunRadius);
    }
    sample.gun = gun.has_value();
    // The right hand and its gun.
    if (usable(1) && (!contact.capsules.empty() || !contact.walls.empty())) {
        ik::Vec3 const wanted = goals[1].wrist + palmOf(1);
        std::optional<hc::Held> previous = tPreviousRight;
        if (previous && ik::Length(previous->palm - wanted) > radius * 8.0) {
            previous.reset();  // far from where the hand is now (a jump, a teleport): no side to keep
        }
        hc::HeldResult const result = hc::PushOutHeld(wanted, radius, gun, contact.capsules, contact.walls, previous);
        ContactHand& hand = sample.hands[1];
        hand.handRadius = radius;
        hand.palm = wanted;
        hand.hasPalm = true;
        if (result.touching) {
            goals[1].wrist = goals[1].wrist + result.delta;
            tPreviousRight = result.placed;
            hand.touching = true;
            hand.depth = result.depth;
            hand.moved = ik::Length(result.delta);
            hand.byGun = result.byGun;
            hand.part = result.wall >= 0 ? hc::Part::Wall : partOf(result.capsule);
            if (gun) {
                gun = result.placed.gun;
            }
            if (leftOnGun && haveGoal[0]) {
                goals[0].wrist = goals[0].wrist + result.delta;
            }
        } else {
            tPreviousRight.reset();
        }
    } else {
        tPreviousRight.reset();
    }
    // The left hand: the people, and the gun unless the support grip holds the hand on it or still blends it out.
    bool const supportBusy = leftOnGun || (support && std::isfinite(request.support.blend) && request.support.blend > 0.0);
    double const dt = std::isfinite(deltaTime) && deltaTime > 0.0 ? (std::min)(deltaTime, 0.1) : 0.0;
    tOtherHandWeight = supportBusy ? 0.0 : (std::min)(1.0, tOtherHandWeight + dt / kOtherHandEaseS);
    bool const gunInTheWay = contact.otherHand && gun.has_value() && !supportBusy;
    if (!usable(0) || leftOnGun || (contact.capsules.empty() && !gunInTheWay && contact.freeWalls.empty())) {
        tPreviousLeft.reset();
        return;
    }
    ik::Vec3 const palm = palmOf(0);
    ik::Vec3 const wanted = goals[0].wrist + palm;
    std::optional<ik::Vec3> previous = tPreviousLeft;
    if (previous && ik::Length(*previous - wanted) > radius * 8.0) {
        previous.reset();
    }
    tLeftObstacles.assign(contact.capsules.begin(), contact.capsules.end());
    int gunIndex = -1;
    if (gunInTheWay) {
        gunIndex = static_cast<int>(tLeftObstacles.size());
        tLeftObstacles.push_back({gun->a, gun->b, gun->radius, hc::Part::Gun});
    }
    hc::Result result = hc::PushOut(wanted, radius, tLeftObstacles, previous);
    if (result.touching && gunIndex >= 0 && tOtherHandWeight < 1.0) {
        // Eased in after the support grip let go: between the people's hold-off alone and the gun's too.
        hc::Result people;
        people.point = wanted;
        if (!contact.capsules.empty()) {
            people = hc::PushOut(wanted, radius, contact.capsules, previous);
        }
        result.point = people.point + (result.point - people.point) * tOtherHandWeight;
    }
    // The world: the surfaces the arm's line met on its way to the palm (game/HandContact FillWorld). After the people, so a palm
    // pushed off a person into a table stays off both.
    hc::WallsResult const walls = hc::PushOutOfWalls(result.point, radius, contact.freeWalls);
    bool const byWall = walls.touching;
    if (byWall) {
        result.point = walls.point;
        result.depth = (std::max)(result.depth, walls.depth);
        result.touching = true;
    }
    ContactHand& hand = sample.hands[0];
    hand.handRadius = radius;
    hand.palm = wanted;
    hand.hasPalm = true;
    if (!result.touching) {
        tPreviousLeft.reset();
        return;
    }
    goals[0].wrist = result.point - palm;
    tPreviousLeft = result.point;
    hand.touching = true;
    hand.depth = result.depth;
    hand.moved = ik::Length(result.point - wanted);
    hand.part = byWall && walls.depth >= result.depth - 1e-9 ? hc::Part::Wall
        : result.capsule == gunIndex && gunIndex >= 0 ? hc::Part::Gun : partOf(result.capsule);
}

// Pre-read snapshot and deferred outputs for Write(), so Write() itself never acquires ANY lock
// (gRequestLock, gSampleLock, gStepLock, or log mutex) inside __try.
// This eliminates SEH self-deadlock on AV, fixes the gTwist data race, and collapses lock cycles per frame.
struct WriteContext {
    std::optional<SceneHands> sceneHands;
    std::optional<double> lastBodyTurnDegrees;
    std::array<TwistState, 2> twistIn{};
    StepSettings stepSettings;
};
struct WriteOutputs {
    bool hasUnscaled = false;
    Unscaled unscaled;
    bool hasAnimatedPose = false;
    std::vector<ik::Transform> animatedPose;
    std::optional<ik::base_pose::Base> baseCapture;
    bool hasAnimatedHead = false;
    ik::Vec3 animatedHead;
    bool hasAnimatedHands = false;
    Hands animatedHands;
    bool hasBase = false;
    ik::base_pose::Result baseResult;
    ik::base_pose::Weights baseWeights;
    bool hasSceneHandsSample = false;
    bool sceneHandsWrote = false;
    SceneHandsSample sceneHandsSample;
    bool hasContact = false;
    ContactSample contact;
    bool hasArmSample[2] = {false, false};
    Sample armSample[2];
    bool hasTwist[2] = {false, false};
    TwistState twistOut[2];
    bool hasTorso = false;
    TorsoSample torso;
    bool hasSupport = false;
    SupportSample support;
    bool hasSeatedLegs = false;
    SeatedLegs seatedLegs;
    bool hasFingers = false;
    FingersSample fingers;
    bool hasMirrorHand = false;
    ik::Transform mirrorHand;
    DeferredStep deferredStep;
    bool hasKick = false;
    KickSample kick;

    void Clear() {
        hasUnscaled = false;
        hasAnimatedPose = false;
        animatedPose.clear();
        baseCapture.reset();
        hasAnimatedHead = false;
        hasAnimatedHands = false;
        hasBase = false;
        hasSceneHandsSample = false;
        sceneHandsWrote = false;
        hasContact = false;
        hasArmSample[0] = hasArmSample[1] = false;
        hasTwist[0] = hasTwist[1] = false;
        hasTorso = false;
        hasSupport = false;
        hasSeatedLegs = false;
        hasFingers = false;
        hasMirrorHand = false;
        deferredStep = {};
        hasKick = false;
        kick = {};
    }
};
thread_local Request tRequest;
thread_local WriteContext tWriteIn;
thread_local WriteOutputs tWriteOut;

void Write(Mesh* self, float deltaTime, Request& request) {
    thread_local std::vector<ik::Transform> pose;
    thread_local std::vector<std::uint8_t> fallbackKeepMask;
    // Resolve shared immutable topology (or inline fallback vectors for standalone tests).
    SkeletonTopology const* const topo = request.topology.get();
    std::span<int const> const parents = topo != nullptr && !topo->parents.empty()
        ? std::span<int const>(topo->parents)
        : std::span<int const>(request.parents);
    std::span<int const> const keep = topo != nullptr && request.keep.empty()
        ? std::span<int const>(topo->keep)
        : std::span<int const>(request.keep);
    std::span<std::uint64_t const> const keepKeys = topo != nullptr && request.keepKeys.empty()
        ? std::span<std::uint64_t const>(topo->keepKeys)
        : std::span<std::uint64_t const>(request.keepKeys);
    // The same skeleton as when the request was made: bone count, pose size and the chains' names.
    // One RefBonesView lookup replaces ~25-70 redundant RefBoneKey() pointer chases per pose write.
    Mesh* const mesh = self;
    skeleton::RefBonesView const refBones = skeleton::ReadRefBonesView(mesh);
    int const count = refBones.Valid() ? refBones.count : skeleton::RefBoneCount(mesh);
    std::span<skeleton::BoneAtom> const bases = skeleton::SpaceBases(mesh);
    if (count != request.boneCount || static_cast<int>(bases.size()) != count ||
        static_cast<int>(parents.size()) != count) {
        Reject(bases.empty() ? "pose not computed" : "skeleton changed (bone count)");
        return;
    }
    for (Arm const& arm : request.arms) {
        if (arm.target == Target::Off && arm.chain.upper < 0) {
            continue;
        }
        int const bones[3] = {arm.chain.upper, arm.chain.fore, arm.chain.hand};
        for (int i = 0; i < 3; ++i) {
            if (bones[i] < 0 || bones[i] >= count || refBones.Key(bones[i]) != arm.keys[i]) {
                Reject("skeleton changed (arm bone names)");
                return;
            }
        }
    }
    for (Leg const& leg : request.legs) {
        if (!leg.enabled) {
            continue;
        }
        int const bones[3] = {leg.chain.upper, leg.chain.fore, leg.chain.hand};
        for (int i = 0; i < 3; ++i) {
            if (bones[i] < 0 || bones[i] >= count || refBones.Key(bones[i]) != leg.keys[i]) {
                Reject("skeleton changed (leg bone names)");
                return;
            }
        }
    }
    if (keepKeys.size() != keep.size()) {
        Reject("kept bones without names");
        return;
    }
    for (std::size_t k = 0; k < keep.size(); ++k) {
        int const bone = keep[k];
        if (bone < 0 || bone >= count || refBones.Key(bone) != keepKeys[k]) {
            Reject("skeleton changed (kept bone names)");
            return;
        }
    }
    // O(1) kept-bone membership mask (precomputed in SkeletonTopology, else built in thread_local scratch).
    std::span<std::uint8_t const> keepMask;
    if (topo != nullptr && request.keep.empty() && static_cast<int>(topo->keepMask.size()) == count) {
        keepMask = topo->keepMask;
    } else {
        fallbackKeepMask.assign(static_cast<std::size_t>(count), 0);
        for (int bone : keep) {
            fallbackKeepMask[static_cast<std::size_t>(bone)] = 1;
        }
        keepMask = fallbackKeepMask;
    }
    pose.resize(bases.size());
    for (std::size_t i = 0; i < bases.size(); ++i) {
        pose[i] = skeleton::ToTransform(bases[i]);
    }
    // The body's scale (research/58). The animated pose is unscaled (the animation recomposed it): its floor (the lowest
    // bone not kept) and Shepard's eyes above it go to the mod for the factor. The goals are in the scaled world: through the
    // inverse they land where they were meant to once the finished pose is scaled (below, after the fingers).
    double animatedFloorZ = std::numeric_limits<double>::infinity();  // the lowest bone not kept (the standing legs' floor)
    {
        double floorZ = std::numeric_limits<double>::infinity();
        for (int i = 0; i < count; ++i) {
            if (keepMask[static_cast<std::size_t>(i)] == 0) {
                floorZ = (std::min)(floorZ, pose[static_cast<std::size_t>(i)].translation.z);
            }
        }
        animatedFloorZ = floorZ;
        int const eyeL = request.eyes[0];
        int const eyeR = request.eyes[1];
        if (std::isfinite(floorZ) && eyeL >= 0 && eyeL < count && eyeR >= 0 && eyeR < count) {
            double const eyeZ = 0.5 * (pose[static_cast<std::size_t>(eyeL)].translation.z + pose[static_cast<std::size_t>(eyeR)].translation.z);
            tWriteOut.hasUnscaled = true;
            tWriteOut.unscaled = {eyeZ - floorZ, floorZ,
                (pose[static_cast<std::size_t>(eyeL)].translation + pose[static_cast<std::size_t>(eyeR)].translation) * 0.5};
        }
    }
    ik::body_scale::Scale const scale = request.bodyScale;
    if (scale.Active()) {
        namespace bs = ik::body_scale;
        for (Arm& arm : request.arms) {
            if (arm.target == Target::Component) {
                arm.wrist = bs::Unscale(scale, arm.wrist);
            }
        }
        ik::TorsoGoal& goal = request.torso.goal;
        goal.head = goal.relative ? bs::UnscaleVector(scale, goal.head) : bs::Unscale(scale, goal.head);
        goal.bodyAt = bs::Unscale(scale, goal.bodyAt);
        goal.maxBodyShift = bs::UnscaleLength(scale, goal.maxBodyShift);
        goal.neckDown = bs::UnscaleLength(scale, goal.neckDown);
        goal.crouchSlack = bs::UnscaleLength(scale, goal.crouchSlack);
        goal.crouchMaxDrop = bs::UnscaleLength(scale, goal.crouchMaxDrop);
        if (std::isfinite(goal.bodyRise)) {
            goal.bodyRise = bs::UnscaleLength(scale, goal.bodyRise);
        }
        goal.seatTolerance = bs::UnscaleLength(scale, goal.seatTolerance);
        goal.maxPlant = bs::UnscaleLength(scale, goal.maxPlant);
        // The support grip's left-controller meters become fewer unscaled units; its foregrip, barrel and muzzle are in the
        // hand bone's own axes, already without the bone's scale (game/weapon divides it out); the calibrated span is in
        // drawn component units.
        request.support.unitsPerMeter = bs::UnscaleLength(scale, request.support.unitsPerMeter);
        request.support.calibratedSpan = bs::UnscaleVector(scale, request.support.calibratedSpan);
        request.gunShift = bs::UnscaleVector(scale, request.gunShift);
        request.gunKick.backUnits = bs::UnscaleLength(scale, request.gunKick.backUnits);
        for (Leg& leg : request.legs) {
            leg.ankle = bs::Unscale(scale, leg.ankle);
            leg.knee = bs::Unscale(scale, leg.knee);
            leg.stepRaise = bs::UnscaleLength(scale, leg.stepRaise);
            leg.stepDropMax = bs::UnscaleLength(scale, leg.stepDropMax);
            if (std::isfinite(leg.floorZ)) {
                leg.floorZ = bs::Unscale(scale, {scale.pivot.x, scale.pivot.y, leg.floorZ}).z;
            }
        }
        for (ik::hand_contact::Capsule& capsule : request.contact.capsules) {
            capsule.a = bs::Unscale(scale, capsule.a);
            capsule.b = bs::Unscale(scale, capsule.b);
            capsule.radius = bs::UnscaleLength(scale, capsule.radius);
        }
        request.contact.handRadius = bs::UnscaleLength(scale, request.contact.handRadius);
        request.contact.gunRadius = bs::UnscaleLength(scale, request.contact.gunRadius);
        for (ik::hand_contact::Wall& wall : request.contact.walls) {
            wall.point = bs::Unscale(scale, wall.point);  // a uniform scale: the normal stays
        }
        for (ik::hand_contact::Wall& wall : request.contact.freeWalls) {
            wall.point = bs::Unscale(scale, wall.point);
        }
    }
    // The whole animated pose (AnimatedPose) and, for the mod's learning, each bone in its parent's frame (the base pose).
    {
        if (request.basePose.capture) {
            std::optional<ik::base_pose::Base> captured = ik::base_pose::Capture(pose, parents);
            if (captured && !captured->Empty()) {
                tWriteOut.baseCapture = std::move(captured);
            }
        }
        tWriteOut.hasAnimatedPose = true;
        tWriteOut.animatedPose.assign(pose.begin(), pose.end());
    }
    if (request.head >= 0 && request.head < count) {
        tWriteOut.hasAnimatedHead = true;
        tWriteOut.animatedHead = pose[request.head].translation;
    }
    int const leftHand = request.arms[0].chain.hand;
    int const rightHand = request.arms[1].chain.hand;
    if (leftHand >= 0 && leftHand < count && rightHand >= 0 && rightHand < count) {
        // Composed as explore with the arms put back: the left hand where the AnimTree's off-hand IK held it on the gun
        // in the combat pose (the explore pose's off-hand IK reached for where the explore animation had LHIK).
        ik::Transform const left = tStanceLeftOnGun && tStanceRightHand == rightHand ? ik::Compose(tStanceLeftInRight, pose[rightHand])
                                                                                      : pose[leftHand];
        tWriteOut.hasAnimatedHands = true;
        tWriteOut.animatedHands = {left, pose[rightHand]};
    }
    // A step between the goals and this call (GoalFrame, StepRule; research/le2-vrik.md "Arm IK across root-motion steps"):
    // everything below is solved in the goals' own frame (the animated pose moved there) and moved back before the write. The
    // samples above stay in this call's frame (the mod reads them with the next tick's LocalToWorld).
    std::optional<ik::Transform> const step = StepSince(request, mesh, refBones, pose, tWriteIn.stepSettings, tWriteOut.deferredStep);
    if (step) {
        ik::Transform const back = ik::Inverse(*step);
        for (ik::Transform& bone : pose) {
            bone = ik::Compose(bone, back);
        }
        animatedFloorZ = std::numeric_limits<double>::infinity();
        for (int i = 0; i < count; ++i) {
            if (keepMask[static_cast<std::size_t>(i)] == 0) {
                animatedFloorZ = (std::min)(animatedFloorZ, pose[static_cast<std::size_t>(i)].translation.z);
            }
        }
    }
    // The kept bones as the animation left them (before basePose::Apply too), to tell whether any solve moved one.
    thread_local std::vector<ik::Transform> kept;
    kept.clear();
    for (int bone : keep) {
        kept.push_back(pose[bone]);
    }
    // The base pose (research/76 Phase 2): the still pose that is the player's body under the solvers, the animation's only where
    // a group's weight leaves it (the legs while the pawn moves). After every sample of the animated pose above.
    int baseFirst = -1;  // the lowest bone the base pose changed (-1: none or not applied)
    thread_local std::vector<ik::Transform> preBase;  // the animated pose in the goals' frame, for the scene's hands below
    std::span<ik::Transform const> animatedPose = pose;
    BasePosePayload const* const bpPayload = request.basePose.payload.get();
    std::span<ik::base_pose::Group const> const baseGroups = bpPayload != nullptr
        ? std::span<ik::base_pose::Group const>(bpPayload->groups)
        : std::span<ik::base_pose::Group const>(request.basePose.groups);
    ik::base_pose::Base const& baseRef = bpPayload != nullptr ? bpPayload->base : request.basePose.base;
    if (BasePose const& bp = request.basePose; bp.enabled) {
        preBase.assign(pose.begin(), pose.end());
        animatedPose = preBase;
        if (static_cast<int>(baseGroups.size()) != count || static_cast<int>(baseRef.relative.size()) != count) {
            Reject("base pose for another skeleton (bone count)");
        } else {
            ik::base_pose::Result const r = ik::base_pose::Apply(pose, parents, baseGroups, baseRef, bp.weights, request.body.up);
            if (!r.ok) {
                Reject("base pose refused");
            } else {
                baseFirst = r.firstBone;
                tWriteOut.hasBase = true;
                tWriteOut.baseResult = r;
                tWriteOut.baseWeights = bp.weights;
            }
        }
    }
    int first = baseFirst >= 0 ? baseFirst : count;
    ik::BodyFrame body = request.body;
    // The scene's hands (SetSceneHands): pre-snapshotted before __try to avoid taking gSampleLock here.
    std::optional<SceneHands> sceneHands = tWriteIn.sceneHands;
    ik::Transform sceneAnimatedHead;
    std::array<ik::Transform, 2> sceneAnimatedHands;
    ik::Vec3 sceneMouthInHead;
    if (sceneHands && (request.head < 0 || request.head >= count || leftHand < 0 || leftHand >= count || rightHand < 0 ||
                          rightHand >= count)) {
        sceneHands.reset();
    }
    if (sceneHands) {
        ULONGLONG const nowMs = GetTickCount64();
        if (gSceneProgressMs == 0 || nowMs - gSceneProgressMs > kMaxRequestAgeMs) {
            gSceneProgress = {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN()};
        }
        gSceneProgressMs = nowMs;
        sceneAnimatedHead = animatedPose[static_cast<std::size_t>(request.head)];
        sceneAnimatedHands = {animatedPose[static_cast<std::size_t>(leftHand)], animatedPose[static_cast<std::size_t>(rightHand)]};
        int const eyeL = request.eyes[0];
        int const eyeR = request.eyes[1];
        bool const haveEyes = eyeL >= 0 && eyeL < count && eyeR >= 0 && eyeR < count;
        ik::Vec3 const eyesMid = haveEyes
            ? (animatedPose[static_cast<std::size_t>(eyeL)].translation + animatedPose[static_cast<std::size_t>(eyeR)].translation) * 0.5
            : ik::Vec3{};
        sceneMouthInHead = ik::scene_hands::MouthInHead(sceneAnimatedHead, eyesMid, haveEyes, body.up * -1.0,
            sceneHands->settings.mouthDownUnits);
    }
    SceneHandsSample sceneSample;
    TorsoSample torso;
    Torso const& t = request.torso;
    ik::TorsoChain const& torsoChain = topo != nullptr && t.keys.empty() ? topo->torsoChain : t.chain;
    std::span<std::uint64_t const> const torsoKeys = topo != nullptr && t.keys.empty()
        ? std::span<std::uint64_t const>(topo->torsoKeys)
        : std::span<std::uint64_t const>(t.keys);
    if (t.enabled) {
        // The same skeleton: the spine and clavicle names as when the request was made.
        bool same = torsoKeys.size() == torsoChain.spine.size() + 2;
        for (std::size_t k = 0; same && k < torsoChain.spine.size(); ++k) {
            int const bone = torsoChain.spine[k];
            same = bone >= 0 && bone < count && refBones.Key(bone) == torsoKeys[k];
        }
        for (int side = 0; same && side < 2; ++side) {
            int const bone = torsoChain.collars[side];
            same = bone < 0 || (bone < count && refBones.Key(bone) == torsoKeys[torsoChain.spine.size() + side]);
        }
        if (!same) {
            Reject("skeleton changed (spine bone names)");
        } else {
            torso.valid = true;
            // The body down to the player's head (TorsoGoal::crouch, research/29 "The eyes inside the body"): only as far as
            // both legs, posed below, keep the feet on the floor; without both legs in the request, not at all.
            ik::TorsoGoal goal = t.goal;
            // A pose the animation carries far from its pawn (TorsoGoal::bodyRiseFloorZ: ME2's cutscenes park the pawn at the
            // world's origin and animate the bones at the scene): the rise from the pose's own floor, not the pawn's.
            if (std::isfinite(goal.bodyRiseFloorZ) && std::isfinite(animatedFloorZ) &&
                std::abs(animatedFloorZ - goal.bodyRiseFloorZ) > 100.0) {
                goal.bodyRise -= animatedFloorZ - goal.bodyRiseFloorZ;
            }
            goal.maxDrop = goal.maxRise = 0.0;
            if (goal.crouch && request.legs[0].enabled && request.legs[1].enabled) {
                std::array<ik::ArmChain, 2> const legChains{request.legs[0].chain, request.legs[1].chain};
                ik::LegRoom const room = ik::LegsRoom(pose, legChains, body.up);
                goal.maxDrop = room.drop;
                goal.maxRise = goal.crouchUp ? room.rise : 0.0;
            }
            // A seat (TorsoGoal::seated, research/76 section 12): the hips come up off it for a head above the spine only as far as
            // both seated legs, straightening, still reach the floor; without both, not at all.
            goal.seatMaxRise = 0.0;
            if (goal.seated && request.legs[0].enabled && request.legs[0].seated && request.legs[1].enabled && request.legs[1].seated &&
                std::isfinite(animatedFloorZ)) {
                double rise = std::numeric_limits<double>::infinity();
                double const awayRise = std::isfinite(goal.bodyRise) ? goal.bodyRise : 0.0;  // moves the hips and the floor alike
                for (Leg const& leg : request.legs) {
                    ik::Vec3 const hip = pose[leg.chain.upper].translation;
                    double const length = ik::Length(pose[leg.chain.fore].translation - hip) +
                                          ik::Length(pose[leg.chain.hand].translation - pose[leg.chain.fore].translation);
                    double const floor = (std::isfinite(leg.floorZ) ? leg.floorZ - awayRise : animatedFloorZ) + leg.floorUp;
                    rise = (std::min)(rise, length * 0.95 - (hip.z - floor));
                }
                goal.seatMaxRise = std::isfinite(rise) ? (std::max)(0.0, rise) : 0.0;
            }
            // The body's last turn on this mesh (TorsoGoal::lastBodyTurnDegrees), pre-snapshotted before __try.
            if (tWriteIn.lastBodyTurnDegrees) {
                goal.lastBodyTurnDegrees = *tWriteIn.lastBodyTurnDegrees;
            }
            torso.result = ik::PoseTorso(pose, parents, torsoChain, request.arms[0].chain, request.arms[1].chain, body, goal);
            if (!torso.result.ok) {
                Reject(torso.result.error);
            } else {
                first = (std::min)(first, torso.result.firstBone >= 0 ? torso.result.firstBone : torsoChain.spine.front());
                body.forward = torso.result.facing;
                body.right = ik::Normalize(ik::Cross(body.up, body.forward), body.right);
            }
        }
    }
    // The stepped legs' reach (research/79): the base's standing legs are straight, so a foot planted ahead of or behind the hip
    // is out of reach; the body (the base pose's groups, never Camera, God or what hangs off them) comes down as far as the feet
    // need, at most Leg::stepDropMax, before the arms reach for the controllers and the legs for the feet.
    if (Leg const& l0 = request.legs[0], &l1 = request.legs[1]; baseFirst >= 0 && l0.enabled && l0.steps && l1.enabled && l1.steps &&
        baseGroups.size() == static_cast<std::size_t>(count)) {
        std::array<ik::ArmChain, 2> const chains{l0.chain, l1.chain};
        std::array<ik::Vec3, 2> ankles;
        bool usable = true;
        for (int side : {0, 1}) {
            Leg const& leg = request.legs[side];
            auto const g = ik::stepping::StepLegGoal(pose, parents, leg.chain, leg.ankle, leg.footForward, leg.footPitch,
                leg.stepRaise, body);
            usable = usable && g.has_value();
            if (g) ankles[side] = g->wrist;
        }
        double const drop = usable ? ik::stepping::StepDrop(pose, chains, ankles, body.up, (std::max)(l0.stepDropMax, l1.stepDropMax)) : 0.0;
        if (drop > 0.01) {
            ik::Vec3 const down = ik::Normalize(body.up, {0.0, 0.0, 1.0}) * drop;
            for (int i = 0; i < count; ++i) {
                if (baseGroups[static_cast<std::size_t>(i)] != ik::base_pose::Group::None) {
                    pose[static_cast<std::size_t>(i)].translation = pose[static_cast<std::size_t>(i)].translation - down;
                    first = (std::min)(first, i);
                }
            }
        }
        gStepDrop.store(drop, std::memory_order_relaxed);
    }
    // Both goals first (each clavicle moves only its own arm), so the support grip can tie them.
    std::array<ik::ArmGoal, 2> goals;
    std::array<bool, 2> haveGoal{};
    for (int side : {0, 1}) {
        Arm const& arm = request.arms[side];
        if (arm.target == Target::Off) {
            continue;
        }
        ik::ArmGoal& goal = goals[side];
        if (!Goal(request, pose, side, goal.wrist)) {
            Reject("target not finite");
            continue;
        }
        // The scene's hands: retargeted from this call's animated hand onto the head where the torso put it.
        bool scened = false;
        ik::Quat sceneRotation;
        if (sceneHands && arm.target == Target::Component) {
            ik::scene_hands::Inputs in;
            in.animatedHead = sceneAnimatedHead;
            in.drivenHead = pose[static_cast<std::size_t>(request.head)];
            in.mouthInHead = sceneMouthInHead;
            in.animatedHand = sceneAnimatedHands[side];
            ik::Vec3 const upper = pose[arm.chain.upper].translation;
            ik::Vec3 const fore = pose[arm.chain.fore].translation;
            ik::Vec3 const hand = pose[arm.chain.hand].translation;
            in.shoulder = upper;
            in.reach = ik::Length(fore - upper) + ik::Length(hand - fore);
            // The progress toward the face steps over the writes (no faster than Settings::swingSeconds a swing).
            ik::Vec3 const animatedMouth = ik::Apply(in.animatedHead, in.mouthInHead);
            double const target = ik::scene_hands::FaceProgress(ik::Length(in.animatedHand.translation - animatedMouth), sceneHands->settings);
            gSceneProgress[side] = ik::scene_hands::StepProgress(gSceneProgress[side], target, deltaTime, sceneHands->settings.swingSeconds);
            in.progress = gSceneProgress[side];
            ik::scene_hands::Result const r = ik::scene_hands::Retarget(in, sceneHands->settings);
            if (r.ok) {
                if (sceneHands->apply) {
                    goal.wrist = r.hand.translation;
                    sceneRotation = r.hand.rotation;
                    scened = true;
                }
                sceneSample.used[side] = true;
                sceneSample.sides[side] = r;
            }
        }
        if (arm.target == Target::Component && t.enabled && t.collars && torsoChain.collars[side] >= 0) {
            torso.collars[side] = ik::PoseCollar(pose, parents, torsoChain.collars[side], arm.chain, goal.wrist);
            if (torso.collars[side] > 0.0) {
                first = (std::min)(first, torsoChain.collars[side]);
            }
        }
        if (!scened && arm.target == Target::Component && arm.reachScale != 1.0 && std::isfinite(arm.reachScale) &&
            arm.reachScale > 0.0) {
            ik::Vec3 const shoulder = pose[arm.chain.upper].translation;
            goal.wrist = shoulder + (goal.wrist - shoulder) * arm.reachScale;
        }
        goal.hasRotation = scened || arm.hasRotation;
        goal.rotation = scened ? sceneRotation : arm.rotation;
        goal.maxStretch = arm.target == Target::Component ? request.maxStretch : 1.0;
        haveGoal[side] = true;
    }
    if (sceneHands) {
        sceneSample.applied = sceneHands->apply;
        sceneSample.mouthInHead = sceneMouthInHead;
        sceneSample.head = request.head;
        sceneSample.scale = scale.Active() ? scale.s : 1.0;
        tWriteOut.hasSceneHandsSample = true;
        tWriteOut.sceneHandsWrote = sceneHands->apply && (sceneSample.used[0] || sceneSample.used[1]);
        tWriteOut.sceneHandsSample = sceneSample;
    }
    // The gun in the left hand (research/89, Request::mirror): the gun hand's goal (on Shepard's left arm, with a right hand's
    // rotation) and the free hand's into role order, for the support grip, the sight assist, the kick and the contact below,
    // which work as for a right hand; the hands are mirrored back onto Shepard's arms after them. Off: nothing changes.
    Mirror const& mirror = request.mirror;
    bool const mirrored = mirror.enabled && haveGoal[0] && goals[0].hasRotation && MirrorBonesMatch(refBones, request, parents, count, rightHand) &&
        ik::hand_mirror::GunPlane(ik::Transform{}, mirror.barrel, mirror.up, mirror.muzzle).has_value();
    if (mirror.enabled && !mirrored) {
        Reject("the gun in the left hand: its bones or its grip don't match (nothing written)");
        return;
    }
    ik::ArmGoal freeOwn;  // the free hand's own goal (Shepard's right arm), before the support grip ties it to the gun
    if (mirrored) {
        std::swap(goals[0], goals[1]);
        std::swap(haveGoal[0], haveGoal[1]);
        freeOwn = goals[0];
    }
    bool const support = request.support.enabled && haveGoal[0] && haveGoal[1] && goals[1].hasRotation &&
        request.arms[0].target == Target::Component && request.arms[1].target == Target::Component;
    int const gunTargetSide = mirrored ? 0 : 1;
    // The sight alignment assist: the gun hand moves, and the support hand with it as far as it
    // holds the gun, before the support grip ties them (so its line between the hands doesn't turn).
    ik::Vec3 const shift = request.gunShift;
    if (haveGoal[1] && request.arms[gunTargetSide].target == Target::Component && std::isfinite(shift.x) && std::isfinite(shift.y) &&
        std::isfinite(shift.z) && ik::Length(shift) > 0.0) {
        goals[1].wrist = goals[1].wrist + shift;
        if (support && haveGoal[0]) {
            // Held: all of it (the line between the hands stays as it is); blending out after a release: fading
            // with the blend.
            double const blend = std::clamp(std::isfinite(request.support.blend) ? request.support.blend : 0.0, 0.0, 1.0);
            goals[0].wrist = goals[0].wrist + shift * (request.support.hold != 0 ? 1.0 : blend);
        }
    }
    SupportSample supportSample;
    if (support) {
        double const handScale = pose[rightHand].scale > 1e-6 ? pose[rightHand].scale : 1.0;
        supportSample = ApplySupport(request.support, handScale, goals[0], goals[1]);
    }
    // The gun kick (research/24 section 8): after the support grip, so its zone, its two-hand aim and the vent's receiver zone
    // measured the gun where the controller holds it; the support hand on the gun moves with it, like the sight assist's shift.
    std::optional<ik::gun_kick::Motion> kick;
    GunKick const& kickRequest = request.gunKick;
    if (kickRequest.enabled && haveGoal[1] && goals[1].hasRotation && request.arms[gunTargetSide].target == Target::Component &&
        (kickRequest.angleRadians != 0.0 || kickRequest.backUnits != 0.0)) {
        kick = ik::gun_kick::HandMotion(goals[1].rotation, kickRequest.barrel, kickRequest.up, kickRequest.angleRadians, kickRequest.backUnits);
        if (kick) {
            ik::Vec3 const pivot = goals[1].wrist;
            ik::gun_kick::ApplyToHand(*kick, goals[1].wrist, goals[1].rotation);
            if (support && haveGoal[0]) {
                double const blend = std::clamp(std::isfinite(request.support.blend) ? request.support.blend : 0.0, 0.0, 1.0);
                ik::gun_kick::ApplyToHeld(*kick, pivot, request.support.hold != 0 ? 1.0 : blend, goals[0].wrist,
                    goals[0].hasRotation ? &goals[0].rotation : nullptr);
            }
        }
    }
    // Hand contact with other characters (research/73): the final goals pushed out of the bodies near the player.
    if (request.contact.enabled) {
        ContactSample contactSample;
        contactSample.capsules = static_cast<int>(request.contact.capsules.size());
        contactSample.walls = static_cast<int>(request.contact.walls.size() + request.contact.freeWalls.size());
        ApplyContact(request, pose, support, haveGoal, goals, contactSample, deltaTime, mirrored);
        tWriteOut.hasContact = true;
        tWriteOut.contact = contactSample;
    }
    // The gun in the left hand: the hands mirrored in the gun's plane of symmetry (core/ik/HandMirror), back onto Shepard's arms.
    // The right hand that would hold the gun at the gun hand's goal becomes his LEFT hand there; the gun stays where that right
    // hand carries it, moved by what the reflection moved the wrist; the support grip's left hand on the foregrip becomes his right
    // hand on the mirrored foregrip, as far as the grip holds, else his right hand is at its own goal (the contact's push in it).
    std::optional<ik::Transform> gunHand;  // the right hand bone the gun hangs on (component space, unscaled)
    if (mirrored) {
        double const handScale = pose[rightHand].scale > 1e-6 ? pose[rightHand].scale : 1.0;
        ik::ArmGoal const gun = goals[1];
        ik::Transform hand{gun.rotation, gun.wrist, handScale};
        std::optional<ik::hand_mirror::Plane> plane = ik::hand_mirror::GunPlane(hand, mirror.barrel, mirror.up, mirror.muzzle);
        if (!plane) {
            Reject("the gun in the left hand: no gun plane (nothing written)");
            return;
        }
        ik::Transform const leftOnGun = ik::hand_mirror::MirrorHand(*plane, hand, mirror.anatomyRight, mirror.anatomyLeft);
        ik::Vec3 const offset = gun.wrist - leftOnGun.translation;
        hand.translation = hand.translation + offset;
        plane->point = plane->point + offset;
        ik::ArmGoal left = gun;
        left.rotation = leftOnGun.rotation;
        left.hasRotation = true;
        double const blend = support ? std::clamp(std::isfinite(request.support.blend) ? request.support.blend : 0.0, 0.0, 1.0) : 0.0;
        ik::ArmGoal right = blend > 0.0 ? freeOwn : goals[0];
        if (blend > 0.0 && haveGoal[0]) {
            ik::Vec3 const onGun = ik::hand_mirror::ReflectPoint(*plane, goals[0].wrist + offset);
            right.wrist = freeOwn.wrist + (onGun - freeOwn.wrist) * blend;
            if (request.support.hasRotation && goals[0].hasRotation) {
                ik::Quat const held = ik::hand_mirror::MirrorHandRotation(*plane, goals[0].rotation, mirror.anatomyLeft, mirror.anatomyRight);
                right.rotation = freeOwn.hasRotation ? ik::Slerp(freeOwn.rotation, held, blend) : held;
                right.hasRotation = true;
            }
        }
        goals[0] = left;
        goals[1] = right;
        std::swap(haveGoal[0], haveGoal[1]);
        gunHand = hand;
    }
    bool rightPosed = false;
    for (int side : {0, 1}) {
        Arm const& arm = request.arms[side];
        if (!haveGoal[side]) {
            continue;
        }
        ik::ArmGoal goal = goals[side];
        // The forearm's twist (core/ik/ForearmTwist): continuous from this arm's last write within 250 ms.
        TwistState const& twist = tWriteIn.twistIn[side];
        ULONGLONG const twistNow = GetTickCount64();
        bool const twistFresh = twist.mesh == self && twistNow >= twist.timeMs && twistNow - twist.timeMs <= 250 && twist.last.measured;
        goal.twist.on = request.forearmTwist;
        goal.twist.hasThumb = arm.hasThumb;
        goal.twist.thumbInHand = arm.thumbInHand;
        goal.twist.previous = twistFresh ? twist.last.added : std::numeric_limits<double>::quiet_NaN();
        ik::ArmResult const result = ik::PoseArm(pose, parents, arm.chain, side, body, goal);
        if (result.ok && result.twist.measured) {
            tWriteOut.hasTwist[side] = true;
            tWriteOut.twistOut[side] = {self, twistNow, result.twist};
        }
        if (side == (mirrored ? 1 : 0) && support) {
            supportSample.leftErrorUnits = ik::Length(pose[arm.chain.hand].translation - goal.wrist);
        }
        torso.stretch[side] = result.stretch;
        tWriteOut.hasArmSample[side] = true;
        tWriteOut.armSample[side] = {true, result, goal.wrist, deltaTime};
        if (!result.ok) {
            Reject(result.error);
            continue;
        }
        first = (std::min)(first, arm.chain.upper);
        rightPosed = rightPosed || side == 1;
    }
    // The gun in the left hand: the gun where the right hand it hangs on would carry it (its bones' places relative to Shepard's
    // right hand are the animation's: the arm solve carried them rigidly).
    if (gunHand) {
        std::array<ik::Transform, kMaxGunBones> relative{};
        for (int k = 0; k < mirror.gunCount; ++k) {
            relative[static_cast<std::size_t>(k)] = ik::Relative(pose[mirror.gunBones[static_cast<std::size_t>(k)]], pose[rightHand]);
        }
        for (int k = 0; k < mirror.gunCount; ++k) {
            pose[mirror.gunBones[static_cast<std::size_t>(k)]] = ik::Compose(relative[static_cast<std::size_t>(k)], *gunHand);
        }
        first = (std::min)(first, mirror.gunBones[0]);
    }
    // What this call leaves of the kick in the pose (set as the call's sample once the pose is written, below).
    KickSample kickSample;
    if (gunHand) {
        kickSample.posed = true;
        kickSample.hand = gunHand->rotation;
        if (kick) {
            kickSample.kicked = true;
            kickSample.kick = ik::gun_kick::ToWritten(*kick, gunHand->translation);
        }
    } else if (rightPosed && rightHand >= 0 && rightHand < count) {
        kickSample.posed = true;
        kickSample.hand = pose[rightHand].rotation;
        if (kick) {
            kickSample.kicked = true;
            kickSample.kick = ik::gun_kick::ToWritten(*kick, pose[rightHand].translation);
        }
    }
    if (torso.valid) {
        tWriteOut.hasTorso = true;
        tWriteOut.torso = torso;
    }
    if (support) {
        tWriteOut.hasSupport = true;
        tWriteOut.support = supportSample;
    }
    // The legs (the seated driver): the ankle to its place, the knee bending toward its point.
    SeatedLegs seatedSample;
    for (int side : {0, 1}) {
        Leg const& leg = request.legs[side];
        if (!leg.enabled) {
            continue;
        }
        ik::ArmGoal goal;
        goal.wrist = leg.ankle;
        goal.hasPole = true;
        goal.pole = leg.knee - pose[leg.chain.upper].translation;
        if (leg.steps) {
            // Stepped (research/79): the foot where the mod's stepper planted it or carries it through its swing.
            auto const stepped = ik::stepping::StepLegGoal(pose, parents, leg.chain, leg.ankle, leg.footForward, leg.footPitch,
                leg.stepRaise, body);
            if (!stepped) {
                Reject("stepped leg not usable");
                continue;
            }
            goal = *stepped;
        } else if (leg.seated) {
            // Seated (research/76 section 12): from the hip on the seat to the floor the body stands on now, the shin down to it,
            // the knee ahead along the hips' facing (a low seat folds the knee up, an out-of-reach floor lets the leg hang).
            ik::Vec3 const hip = pose[leg.chain.upper].translation;
            bool const solved = torso.valid && torso.result.ok;
            double const shiftZ = solved ? torso.result.bodyShift.z : 0.0;
            ik::seated_body::LegInput in;
            in.hip = hip;
            in.thigh = ik::Length(pose[leg.chain.fore].translation - hip);
            in.shin = ik::Length(pose[leg.chain.hand].translation - pose[leg.chain.fore].translation);
            double const floor = std::isfinite(leg.floorZ) ? leg.floorZ : std::isfinite(animatedFloorZ) ? animatedFloorZ + shiftZ : hip.z - (in.thigh + in.shin);
            in.ankleUp = floor + leg.floorUp;
            in.forward = solved ? torso.result.hipsFacing : body.forward;
            in.up = body.up;
            ik::seated_body::LegGoal const sat = ik::seated_body::SeatedLeg(in);
            if (!sat.ok) {
                Reject("seated leg not usable");
                continue;
            }
            goal.wrist = sat.ankle;
            goal.pole = sat.knee - hip;
            seatedSample.used[side] = true;
            seatedSample.shapes[side] = sat.shape;
            seatedSample.ankles[side] = sat.ankle;
            seatedSample.hips[side] = hip;
            seatedSample.floor = floor;
        } else if (leg.stand) {
            // Standing: the ankle under the hip on the floor the body stands on now, as far down as the leg reaches.
            ik::Vec3 const hip = pose[leg.chain.upper].translation;
            ik::Vec3 const animated = pose[leg.chain.hand].translation;
            double const length = ik::Length(pose[leg.chain.fore].translation - hip) + ik::Length(animated - pose[leg.chain.fore].translation);
            double const shiftZ = torso.valid && torso.result.ok ? torso.result.bodyShift.z : 0.0;
            double floor = std::isfinite(animatedFloorZ) ? animatedFloorZ + shiftZ + leg.floorUp : hip.z - length * 0.98;
            if (std::isfinite(leg.floorZ)) floor = (std::min)(leg.floorZ + leg.floorUp, hip.z - length * 0.35);  // a tuck at most
            ik::Vec3 const stood{hip.x, hip.y, (std::max)(floor, hip.z - length * 0.995)};
            double const w = std::clamp(leg.weight, 0.0, 1.0);
            // The animation's foot on its floor: the body's lift down to the player's head (TorsoGoal::crouch) undone.
            double const lift = torso.valid && torso.result.ok ? torso.result.bodyLift : 0.0;
            ik::Vec3 const walked = animated - body.up * lift;
            goal.wrist = walked + (stood - walked) * w;
            goal.pole = body.forward;
        } else if (leg.planted) {
            // Planted: the foot goes back where the idle animation planted it (the body's slide under the view carried it
            // with the animation's sway) and down to the floor the body was lifted off or lowered into (the body down to the
            // player's head, TorsoGoal::crouch), its angle to the floor kept, the knee bending the way it bends.
            bool const solved = torso.valid && torso.result.ok;
            // Under the base pose the feet are the base's, fixed to the body: the idle's sway (what the correction undoes) is not in them.
            double const plantShare = 1.0 - (baseFirst >= 0 ? std::clamp(request.basePose.weights.legs, 0.0, 1.0) : 0.0);
            ik::Vec3 const move = solved ? torso.result.feetCorrection * plantShare - body.up * torso.result.bodyLift : ik::Vec3{};
            auto const under = ik::LegUnderBody(pose, leg.chain, move, body);
            if (!under) {
                continue;   // nothing to correct: the leg as animated
            }
            goal = *under;
        }
        ik::ArmResult const result = ik::PoseArm(pose, parents, leg.chain, side, body, goal);
        if (!result.ok) {
            Reject(result.error);
            continue;
        }
        first = (std::min)(first, leg.chain.upper);
    }
    if (seatedSample.used[0] || seatedSample.used[1]) {
        tWriteOut.hasSeatedLegs = true;
        tWriteOut.seatedLegs = seatedSample;
    }
    // The fingers, on the hands as solved (research/43): each joint turned in place, its children carried.
    bool anyFingers = false;
    FingersSample fingersSample;
    for (int side : {0, 1}) {
        FingerHand const& hand = request.fingers.hands[side];
        if (!hand.enabled) {
            continue;
        }
        anyFingers = true;
        std::array<int, ik::fingers::kMaxBones> bones{};
        int const n = hand.bones.All(bones);
        bool same = n == hand.keyCount && n > 0;
        for (int i = 0; same && i < n; ++i) {
            int const bone = bones[static_cast<std::size_t>(i)];
            same = bone >= 0 && bone < count && refBones.Key(bone) == hand.keys[static_cast<std::size_t>(i)];
        }
        if (!same) {
            fingersSample.skipped[side] = true;
            Reject("skeleton changed (finger bone names)");
            continue;
        }
        int const written = ik::fingers::Apply(pose, parents, hand.bones, hand.axes, hand.curl, request.fingers.fullCurlDegrees);
        fingersSample.bonesWritten[side] = written;
        if (written > 0) {
            for (int f = 0; f < ik::fingers::kFingerCount; ++f) {
                int const knuckle = hand.bones.fingers[static_cast<std::size_t>(f)].joints[0];
                if (knuckle >= 0 && hand.bones.fingers[static_cast<std::size_t>(f)].count > 0) {
                    first = (std::min)(first, knuckle);
                }
            }
        }
    }
    if (anyFingers) {
        tWriteOut.hasFingers = true;
        tWriteOut.fingers = fingersSample;
    }
    // The body's scale (research/58): every bone but the kept ones (Camera and God) scaled about the pivot, its own scale
    // too, so the skinned mesh and what's attached to it grow; the goals went through the inverse above.
    if (scale.Active()) {
        int root = -1;
        for (int i = 0; i < count; ++i) {
            if (keepMask[static_cast<std::size_t>(i)] != 0) {
                continue;
            }
            pose[static_cast<std::size_t>(i)] = ik::body_scale::Apply(scale, pose[static_cast<std::size_t>(i)]);
            root = root < 0 ? i : root;
        }
        if (root >= 0) {
            first = (std::min)(first, root);
        }
    }
    if (first >= count) {
        return;
    }
    // The kept bones are never written: their entries stay the animation's, bit for bit, whatever
    // the solves did (they only move one that hangs under a bone they turn).
    bool movedKept = false;
    for (std::size_t k = 0; k < keep.size(); ++k) {
        ik::Transform const& now = pose[keep[k]];
        ik::Transform const& was = kept[k];
        movedKept = movedKept || now.translation.x != was.translation.x || now.translation.y != was.translation.y ||
            now.translation.z != was.translation.z || now.rotation.x != was.rotation.x || now.rotation.y != was.rotation.y ||
            now.rotation.z != was.rotation.z || now.rotation.w != was.rotation.w || now.scale != was.scale;
    }
    if (movedKept) {
        gKeptMoves.fetch_add(1, std::memory_order_relaxed);
        gTotalKeptMoves.fetch_add(1, std::memory_order_relaxed);
    }
    if (step) {
        // Back into this call's frame: what is written (the bones from `first` on) and what this call's kick sample says.
        for (int i = first; i < count; ++i) {
            pose[static_cast<std::size_t>(i)] = ik::Compose(pose[static_cast<std::size_t>(i)], *step);
        }
        if (kickSample.posed) {
            kickSample.hand = ik::Normalize(step->rotation * kickSample.hand);
        }
        if (kickSample.kicked) {
            ik::gun_kick::Written& w = kickSample.kick;
            w.rotation = ik::Normalize(step->rotation * w.rotation * ik::Conjugate(step->rotation));
            w.pivot = ik::Apply(*step, w.pivot);
            w.translation = ik::Rotate(step->rotation, w.translation);
        }
    }
    if (gunHand) {
        // The right hand bone the gun hangs on as written: scaled like the pose and in this call's frame (MirroredGunHand).
        ik::Transform written = scale.Active() ? ik::body_scale::Apply(scale, *gunHand) : *gunHand;
        if (step) {
            written = ik::Compose(written, *step);
        }
        tWriteOut.hasMirrorHand = true;
        tWriteOut.mirrorHand = written;
    }
    for (int i = first; i < count; ++i) {
        if (keepMask[static_cast<std::size_t>(i)] == 0) {
            bases[i] = skeleton::ToAtom(pose[i]);
        }
    }
    write_journal::Wrote("BonePose.SpaceBases", &bases[static_cast<std::size_t>(first)],
        static_cast<std::size_t>(count - first) * sizeof(skeleton::BoneAtom));
    gWrites.fetch_add(1, std::memory_order_relaxed);
    gTotalWrites.fetch_add(1, std::memory_order_relaxed);
    gFirstWriteReady.store(true, std::memory_order_release);
    tWriteOut.hasKick = true;
    tWriteOut.kick = kickSample;
}

// Pre-reads request, step settings, and shared sample inputs once before entering __try, and commits all
// deferred write outputs, step stats, and kick under locks after __try/__except so an AV inside Write()
// can never deadlock any SRWLOCK or log mutex.
bool PrepareWriteContext(Mesh const* self) {
    if (!TakeRequest(self, tRequest)) {
        return false;
    }
    ULONGLONG const now = GetTickCount64();
    tWriteIn = {};
    AcquireSRWLockShared(&gSampleLock);
    if (gSceneHands && now >= gSceneHandsTimeMs && now - gSceneHandsTimeMs <= kMaxRequestAgeMs) {
        tWriteIn.sceneHands = gSceneHands;
    }
    if (gHalfTurnMemory.load(std::memory_order_relaxed) && gLatestTorsoMesh == self &&
        now >= gLatestTorsoTimeMs && now - gLatestTorsoTimeMs <= kMaxRequestAgeMs) {
        tWriteIn.lastBodyTurnDegrees = gLatestTorso.bodyTurnDegrees;
    }
    tWriteIn.twistIn[0] = gTwist[0];
    tWriteIn.twistIn[1] = gTwist[1];
    ReleaseSRWLockShared(&gSampleLock);
    AcquireSRWLockShared(&gStepLock);
    tWriteIn.stepSettings = gStepSettings;
    ReleaseSRWLockShared(&gStepLock);
    tWriteOut.Clear();
    return true;
}

void CommitWriteOutputs(Mesh const* self) {
    tRequest.topology.reset();
    tRequest.basePose.payload.reset();
    ULONGLONG const now = GetTickCount64();
    if (tWriteOut.deferredStep.valid) {
        ik::Step const& step = tWriteOut.deferredStep.step;
        AcquireSRWLockExclusive(&gStepLock);
        ++gStepStats.writes;
        gStepStats.steps += step.seen ? 1 : 0;
        gStepStats.corrected += step.toNow ? 1 : 0;
        if (std::isfinite(step.anchorUnits)) {
            gStepStats.maxAnchorUnits = (std::max)(gStepStats.maxAnchorUnits, step.anchorUnits);
            ++gStepStats.byAnchor[step.anchorUnits < 1.0 ? 0 : step.anchorUnits < 5.0 ? 1 : step.anchorUnits < 20.0 ? 2 : 3];
        }
        if (std::isfinite(step.componentUnits)) {
            gStepStats.maxComponentUnits = (std::max)(gStepStats.maxComponentUnits, step.componentUnits);
        }
        gStepStats.lastAnchorUnits = std::isfinite(step.anchorUnits) ? step.anchorUnits : -1.0;
        gStepStats.lastCorrected = step.toNow.has_value();
        ReleaseSRWLockExclusive(&gStepLock);
        if (tWriteOut.deferredStep.logLine) {
            log::Info("arm IK: a step between the goals and the write: the camera's bone moved {:.1f} units {} and the root {} in "
                      "component space, the mesh {:.1f} units in the world; rule {}{}: {}",
                step.anchorUnits, Text(step.anchorMove),
                tWriteOut.deferredStep.rooted ? Text(tWriteOut.deferredStep.rootMove) : std::string("(unknown)"),
                step.componentUnits, StepRuleName(tWriteOut.deferredStep.rule),
                tWriteOut.deferredStep.viewOnAnchor ? "" : " (the view isn't on it)",
                step.toNow ? std::format("the goals solved {:.1f} units off, in their own frame", ik::Length(step.toNow->translation))
                           : std::string("the goals as published"));
        }
    }
    AcquireSRWLockExclusive(&gSampleLock);
    if (tWriteOut.hasUnscaled) {
        gUnscaled = tWriteOut.unscaled;
        gUnscaledMs = now;
    }
    if (tWriteOut.hasAnimatedPose) {
        gAnimatedPoseMesh = self;
        gAnimatedPose.assign(tWriteOut.animatedPose.begin(), tWriteOut.animatedPose.end());
        gAnimatedPoseMs = now;
    }
    if (tWriteOut.baseCapture) {
        ++gBaseCapture.serial;
        gBaseCapture.mesh = self;
        gBaseCapture.base = std::move(*tWriteOut.baseCapture);
    }
    if (tWriteOut.hasAnimatedHead) {
        gAnimatedMesh = self;
        gAnimatedHead = tWriteOut.animatedHead;
        gAnimatedTimeMs = now;
    }
    if (tWriteOut.hasAnimatedHands) {
        gHandsMesh = self;
        gAnimatedHands = tWriteOut.animatedHands;
        gHandsTimeMs = now;
    }
    if (tWriteOut.hasBase) {
        ++gBaseWrites;
        gBaseMesh = self;
        gBase = {tWriteOut.baseResult, tWriteOut.baseWeights, gBaseWrites};
        gBaseMs = now;
    }
    if (tWriteOut.hasSceneHandsSample) {
        if (tWriteOut.sceneHandsWrote) {
            ++gSceneHandsWrites;
        }
        tWriteOut.sceneHandsSample.writes = gSceneHandsWrites;
        gSceneHandsMesh = self;
        gSceneHandsSample = tWriteOut.sceneHandsSample;
        gSceneHandsSampleTimeMs = now;
    }
    if (tWriteOut.hasContact) {
        gContactMesh = self;
        gContact = tWriteOut.contact;
        gContactTimeMs = now;
    }
    for (int side : {0, 1}) {
        if (tWriteOut.hasTwist[side]) {
            gTwist[side] = tWriteOut.twistOut[side];
        }
        if (tWriteOut.hasArmSample[side]) {
            gSamples[side] = tWriteOut.armSample[side];
        }
    }
    if (tWriteOut.hasTorso) {
        gTorso = tWriteOut.torso;
        gLatestTorsoMesh = self;
        gLatestTorso = tWriteOut.torso.result;
        gLatestTorsoTimeMs = now;
    }
    if (tWriteOut.hasSupport) {
        gSupportMesh = self;
        gSupport = tWriteOut.support;
        gSupportTimeMs = now;
    }
    if (tWriteOut.hasSeatedLegs) {
        gSeatedLegsMesh = self;
        gSeatedLegs = tWriteOut.seatedLegs;
        gSeatedLegsTimeMs = now;
    }
    if (tWriteOut.hasFingers) {
        gFingersMesh = self;
        gFingers = tWriteOut.fingers;
        gFingersTimeMs = now;
    }
    if (tWriteOut.hasMirrorHand) {
        gMirrorMesh = self;
        gMirrorHand = tWriteOut.mirrorHand;
        gMirrorTimeMs = now;
    }
    if (tWriteOut.hasKick) {
        if (gKicks.mesh != self) {
            gKicks.mesh = self;
            gKicks.latest = {};
        }
        gKicks.previous = gKicks.latest;
        gKicks.latest = tWriteOut.kick;
        if (tWriteOut.kick.kicked) {
            ++gKicks.kickedWrites;
        }
    }
    ReleaseSRWLockExclusive(&gSampleLock);
}

// No C++ objects here, so it can catch an access violation: writes then stop for good instead of
// taking the game down.
void WriteGuarded(Mesh* self, float deltaTime) {
    if (!PrepareWriteContext(self)) {
        return;
    }
    __try {
        Write(self, deltaTime, tRequest);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true);
        gMesh.store(nullptr);
        Reject("access violation in the writer: writes stopped");
        tWriteOut.Clear();
    }
    CommitWriteOutputs(self);
}

void AfterUpdateSkelPose(Mesh* self, float deltaTime, std::uintptr_t caller) {
    gCalls.fetch_add(1, std::memory_order_relaxed);
    if (self != nullptr && self == gMesh.load(std::memory_order_acquire) && !gBroken.load(std::memory_order_relaxed)) {
        gPlayerCalls.fetch_add(1, std::memory_order_relaxed);
        Count(gCallers, caller);
        Count(gThreads, GetCurrentThreadId());
        WriteGuarded(self, deltaTime);
    }
}

// ---- The combat stance's pre-stage (research/38 A) -------------------------------------------------------------

std::atomic<Mesh const*> gStanceMesh{nullptr};
SRWLOCK gStanceLock = SRWLOCK_INIT;
Stance gStance;
DWORD gStanceThread = 0;
ULONGLONG gStanceTimeMs = 0;
std::atomic<bool> gStanceBroken{false};
// The hook's own state: touched only on the publishing (game) thread, read by GetStanceStats on it too.
vr::combat_stance::OrderCheck gOrder;
StanceStats gStanceStats;

// One call's state, from before the engine's call to after it.
struct StanceCall {
    bool active = false;
    Stance s;
    bool valid[4] = {false, false, false, false};
    bool wrote[4] = {false, false, false, false};
    float saved[4][2] = {};
    StanceProbe probe;
};

void StanceReject(char const* why) {
    ++gStanceStats.rejected;
    gStanceStats.lastReject = why;
}

float* ChildWeight(Stance const& s, std::uint8_t const* children, int index) {
    return reinterpret_cast<float*>(const_cast<std::uint8_t*>(children) + static_cast<std::size_t>(index) * s.childStride + s.weightOffset);
}

HandCapture gHandCapture;  // game thread

// The arms' bones as published: in range, parents first, the same names (no C++ objects: called under __try).
bool HandsMatch(Mesh const* self, StanceHands const& h) {
    skeleton::RefBonesView const refBones = skeleton::ReadRefBonesView(self);
    int const count = refBones.count;
    if (h.count <= 0 || h.count > kMaxStanceHandBones || !refBones.Valid()) {
        return false;
    }
    for (int i = 0; i < h.count; ++i) {
        int const bone = h.bones[static_cast<std::size_t>(i)];
        int const parent = h.parents[static_cast<std::size_t>(i)];
        if (bone < 0 || bone >= count || parent < 0 || parent >= bone || refBones.Key(bone) != h.keys[static_cast<std::size_t>(i)]) {
            return false;
        }
    }
    return h.leftHand >= 0 && h.leftHand < count && h.rightHand >= 0 && h.rightHand < count &&
        refBones.Key(h.leftHand) == h.leftKey && refBones.Key(h.rightHand) == h.rightKey;
}

// Reads and writes the game's memory: no C++ objects with destructors, so it can catch an access violation.
void StancePreGuarded(Mesh* self, float deltaTime, StanceCall& c) {
    __try {
        Stance const& s = c.s;
        if (ue3::Reflection::Read<void const*>(self, s.animationsOffset) != s.tree) {
            c.active = false;
            StanceReject("the mesh's AnimTree changed");
            return;
        }
        // Only with the arms' combat pose to put back after the call (research/38 A: without it the gun's bones follow
        // the explore animations).
        bool write = s.apply && gOrder.Result() == vr::combat_stance::OrderCheck::Order::Before;
        if (write && !(s.hands.apply && HandsMatch(self, s.hands))) {
            write = false;
            StanceReject("the arms' bones changed (not composed as explore)");
        }
        c.probe.deltaTime = deltaTime;
        for (int i = 0; i < s.nodeCount; ++i) {
            StanceNode const& n = s.nodes[i];
            auto const* const array = reinterpret_cast<std::uint8_t const*>(n.node) + s.childrenOffset;
            std::uint8_t const* const data = ue3::Reflection::Read<std::uint8_t const*>(array, 0);
            std::int32_t const count = ue3::Reflection::Read<std::int32_t>(array, sizeof(void*));
            if (data != n.children || count != n.childCount) {
                StanceReject("a CombatMode node's children changed");
                continue;
            }
            c.valid[i] = true;
            float* const nonCombat = ChildWeight(s, data, n.nonCombat);
            float* const combat = ChildWeight(s, data, n.combat);
            c.saved[i][0] = *nonCombat;
            c.saved[i][1] = *combat;
            if (i == 0) {
                c.probe.startWeights[0] = *nonCombat;
                c.probe.startWeights[1] = *combat;
                c.probe.startTag = ue3::Reflection::Read<std::int32_t>(n.node, s.tickTagOffset);
                c.probe.valid = true;
            }
            if (write) {
                *nonCombat = 1.0f;
                *combat = 0.0f;
                write_journal::Wrote("BonePose.combatStance", nonCombat, sizeof(float));
                write_journal::Wrote("BonePose.combatStance", combat, sizeof(float));
                c.wrote[i] = true;
                c.probe.wrote = true;
            }
        }
        if (s.drawSequence != nullptr) {
            c.probe.drawPlaying = (ue3::Reflection::Read<std::uint32_t>(s.drawSequence, s.playingOffset) & s.playingMask) != 0;
            c.probe.drawStart = ue3::Reflection::Read<float>(s.drawSequence, s.currentTimeOffset);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gStanceBroken.store(true);
        gStanceMesh.store(nullptr);
        c.active = false;
        StanceReject("access violation in the pre-stage: stopped");
    }
}

void StancePostGuarded(StanceCall& c) {
    __try {
        Stance const& s = c.s;
        for (int i = 0; i < s.nodeCount; ++i) {
            if (!c.valid[i]) {
                continue;
            }
            StanceNode const& n = s.nodes[i];
            float* const nonCombat = ChildWeight(s, n.children, n.nonCombat);
            float* const combat = ChildWeight(s, n.children, n.combat);
            if (i == 0) {
                c.probe.endWeights[0] = *nonCombat;
                c.probe.endWeights[1] = *combat;
                c.probe.endTag = ue3::Reflection::Read<std::int32_t>(n.node, s.tickTagOffset);
            }
            if (!c.wrote[i]) {
                continue;
            }
            if (*nonCombat == 1.0f && *combat == 0.0f) {
                *nonCombat = c.saved[i][0];
                *combat = c.saved[i][1];
                write_journal::Wrote("BonePose.combatStance(restore)", nonCombat, sizeof(float));
                write_journal::Wrote("BonePose.combatStance(restore)", combat, sizeof(float));
            } else {
                ++gStanceStats.overridden;  // the call changed them: its values stay
            }
        }
        if (s.drawSequence != nullptr) {
            c.probe.drawEnd = ue3::Reflection::Read<float>(s.drawSequence, s.currentTimeOffset);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gStanceBroken.store(true);
        gStanceMesh.store(nullptr);
        StanceReject("access violation after the call: stopped");
    }
}

// After the call (the pose composed, skeletal controls applied) and before arm IK: the arms back at their combat pose
// (a call composed as explore), or the combat pose learned (a call composed as combat, CombatMode fully on Combat).
void StanceHandsWork(Mesh* self, StanceCall& c) {
    StanceHands const& h = c.s.hands;
    bool const graft = c.probe.wrote && h.apply;
    bool const capture = !c.probe.wrote && h.capture && c.valid[0] && c.saved[0][0] <= 0.001f && c.saved[0][1] >= 0.999f;
    if (!graft && !capture) {
        return;
    }
    std::span<skeleton::BoneAtom> const bases = skeleton::SpaceBases(self);
    if (static_cast<int>(bases.size()) != skeleton::RefBoneCount(self) || !HandsMatch(self, h)) {
        StanceReject(bases.empty() ? "the pose isn't computed (the arms not put back)" : "the arms' bones changed after the call");
        gStanceStats.notGrafted += graft ? 1 : 0;
        return;
    }
    thread_local std::vector<ik::Transform> pose;
    pose.resize(bases.size());
    for (std::size_t i = 0; i < bases.size(); ++i) {
        pose[i] = skeleton::ToTransform(bases[i]);
    }
    std::span<int const> const bones(h.bones.data(), static_cast<std::size_t>(h.count));
    std::span<int const> const parents(h.parents.data(), static_cast<std::size_t>(h.count));
    if (capture) {
        std::vector<ik::Transform> const relative = ik::CaptureRelative(pose, bones, parents);
        if (relative.size() != bones.size()) {
            return;
        }
        std::copy(relative.begin(), relative.end(), gHandCapture.relative.begin());
        gHandCapture.count = h.count;
        gHandCapture.leftInRight = ik::Relative(pose[static_cast<std::size_t>(h.leftHand)], pose[static_cast<std::size_t>(h.rightHand)]);
        ++gHandCapture.serial;
        ++gStanceStats.captured;
        return;
    }
    if (!ik::ApplyRelative(pose, bones, parents, std::span<ik::Transform const>(h.relative.data(), static_cast<std::size_t>(h.count)))) {
        ++gStanceStats.notGrafted;
        StanceReject("the arms' combat pose didn't fit");
        return;
    }
    int lowest = h.bones[0];
    int highest = h.bones[0];
    for (int bone : bones) {
        bases[static_cast<std::size_t>(bone)] = skeleton::ToAtom(pose[static_cast<std::size_t>(bone)]);
        lowest = (std::min)(lowest, bone);
        highest = (std::max)(highest, bone);
    }
    write_journal::Wrote("BonePose.combatStanceArms", &bases[static_cast<std::size_t>(lowest)],
        static_cast<std::size_t>(highest - lowest + 1) * sizeof(skeleton::BoneAtom));
    ++gStanceStats.grafted;
    if (h.hasLeftInRight) {
        tStanceLeftOnGun = true;
        tStanceRightHand = h.rightHand;
        tStanceLeftInRight = h.leftInRight;
    }
}

void StanceHandsGuarded(Mesh* self, StanceCall& c) {
    __try {
        StanceHandsWork(self, c);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gStanceBroken.store(true);
        gStanceMesh.store(nullptr);
        StanceReject("access violation putting the arms back: stopped");
    }
}

void StancePre(Mesh* self, float deltaTime, StanceCall& c) {
    if (self == nullptr || self != gStanceMesh.load(std::memory_order_acquire) || gStanceBroken.load(std::memory_order_relaxed)) {
        return;
    }
    DWORD thread = 0;
    ULONGLONG published = 0;
    AcquireSRWLockShared(&gStanceLock);
    bool const same = gStance.mesh == self;
    if (same) {
        c.s = gStance;
        thread = gStanceThread;
        published = gStanceTimeMs;
    }
    ReleaseSRWLockShared(&gStanceLock);
    if (!same || c.s.nodeCount <= 0) {
        return;
    }
    if (GetCurrentThreadId() != thread) {
        // Only on the game thread: the hook's state (the order check, the stats) lives there.
        return;
    }
    ++gStanceStats.calls;
    if (GetTickCount64() - published > kMaxRequestAgeMs) {
        StanceReject("request too old (the mod stopped publishing)");
        return;
    }
    c.active = true;
    StancePreGuarded(self, deltaTime, c);
}

void StancePost(StanceCall& c) {
    if (!c.active) {
        return;
    }
    StancePostGuarded(c);
    if (c.probe.valid) {
        gOrder.Feed(c.probe.deltaTime, c.probe.startTag, c.probe.endTag);
        gStanceStats.last = c.probe;
        if (c.probe.drawPlaying && !gStanceStats.firstDraw.valid) {
            gStanceStats.firstDraw = c.probe;
        }
    }
    if (c.probe.wrote) {
        ++gStanceStats.applied;
    }
}

// ---- The Mako's turret (research/44): the controls' DesiredBoneRotation re-asserted before the vehicle's pose ----
std::atomic<Mesh const*> gTurretMesh{nullptr};
SRWLOCK gTurretLock = SRWLOCK_INIT;
Turret gTurret;
DWORD gTurretThread = 0;
ULONGLONG gTurretTimeMs = 0;
std::atomic<bool> gTurretBroken{false};
TurretStats gTurretStats;  // the publishing (game) thread only

void TurretReject(char const* why) {
    ++gTurretStats.rejected;
    gTurretStats.lastReject = why;
}

void TurretPreGuarded(Mesh* self, Turret const& t) {
    __try {
        if (ue3::Reflection::Read<void const*>(self, t.animationsOffset) != t.tree) {
            TurretReject("the vehicle mesh's AnimTree changed");
            return;
        }
        for (int i = 0; i < t.count; ++i) {
            TurretControl const& c = t.controls[i];
            if (c.control == nullptr) {
                continue;
            }
            auto* const rotation = reinterpret_cast<std::int32_t*>(static_cast<std::uint8_t*>(c.control) + t.rotationOffset);
            rotation[0] = c.pitch;
            rotation[1] = c.yaw;
            rotation[2] = c.roll;
            write_journal::Wrote("BonePose.makoTurret", rotation, 3 * sizeof(std::int32_t));
        }
        ++gTurretStats.written;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gTurretBroken.store(true);
        gTurretMesh.store(nullptr);
        TurretReject("access violation in the turret stage: stopped");
    }
}

void TurretPre(Mesh* self) {
    if (self == nullptr || self != gTurretMesh.load(std::memory_order_acquire) || gTurretBroken.load(std::memory_order_relaxed)) {
        return;
    }
    Turret t;
    DWORD thread = 0;
    ULONGLONG published = 0;
    AcquireSRWLockShared(&gTurretLock);
    bool const same = gTurret.mesh == self;
    if (same) {
        t = gTurret;
        thread = gTurretThread;
        published = gTurretTimeMs;
    }
    ReleaseSRWLockShared(&gTurretLock);
    if (!same || t.count <= 0 || GetCurrentThreadId() != thread) {
        return;  // only on the game thread: the stats live there
    }
    ++gTurretStats.calls;
    if (GetTickCount64() - published > kMaxRequestAgeMs) {
        TurretReject("request too old (the mod stopped publishing)");
        return;
    }
    TurretPreGuarded(self, t);
}

// ---- The vent's visible rack (research/45 section 6): one part of the held gun moved after its pose --------------
std::atomic<Mesh const*> gPartMesh{nullptr};
SRWLOCK gPartLock = SRWLOCK_INIT;
WeaponPart gPart;
DWORD gPartThread = 0;
ULONGLONG gPartTimeMs = 0;
std::atomic<bool> gPartBroken{false};
WeaponPartStats gPartStats;  // the publishing (game) thread only
// What the stage wrote last (the game thread): an entry that still holds our write wasn't recomposed by the call, so the
// part moves from the animation's place remembered then, not again from our own write.
struct PartMemory {
    Mesh const* mesh = nullptr;
    int count = 0;
    std::array<int, kMaxWeaponPartBones> bones{};
    std::array<std::array<float, 3>, kMaxWeaponPartBones> base{};
    std::array<std::array<float, 3>, kMaxWeaponPartBones> written{};
};
PartMemory gPartMemory;

void PartReject(char const* why) {
    ++gPartStats.rejected;
    gPartStats.lastReject = why;
}

// Reads and writes the gun's pose: no C++ objects with destructors, so it can catch an access violation.
void PartPostGuarded(Mesh* self, WeaponPart const& p) {
    __try {
        skeleton::RefBonesView const refBones = skeleton::ReadRefBonesView(self);
        int const count = refBones.Valid() ? refBones.count : skeleton::RefBoneCount(self);
        std::span<skeleton::BoneAtom> const bases = skeleton::SpaceBases(self);
        if (count != p.boneCount || static_cast<int>(bases.size()) != count || p.count <= 0 || p.count > kMaxWeaponPartBones) {
            PartReject(bases.empty() ? "the gun's pose isn't computed" : "the gun's skeleton changed (bone count)");
            return;
        }
        for (int i = 0; i < p.count; ++i) {
            int const bone = p.bones[static_cast<std::size_t>(i)];
            if (bone < 0 || bone >= count || refBones.Key(bone) != p.keys[static_cast<std::size_t>(i)]) {
                PartReject("the gun's skeleton changed (the part's bone names)");
                return;
            }
        }
        bool same = gPartMemory.mesh == self && gPartMemory.count == p.count;
        for (int i = 0; same && i < p.count; ++i) {
            same = gPartMemory.bones[static_cast<std::size_t>(i)] == p.bones[static_cast<std::size_t>(i)];
        }
        if (!same) {
            gPartMemory.mesh = self;
            gPartMemory.count = p.count;
            gPartMemory.bones = p.bones;
        }
        float const offset[3] = {static_cast<float>(p.offset.x), static_cast<float>(p.offset.y), static_cast<float>(p.offset.z)};
        bool stale = false;
        int lowest = p.bones[0];
        int highest = p.bones[0];
        for (int i = 0; i < p.count; ++i) {
            std::size_t const k = static_cast<std::size_t>(i);
            int const bone = p.bones[k];
            skeleton::BoneAtom& atom = bases[static_cast<std::size_t>(bone)];
            float base[3] = {atom.tx, atom.ty, atom.tz};
            if (same && atom.tx == gPartMemory.written[k][0] && atom.ty == gPartMemory.written[k][1] && atom.tz == gPartMemory.written[k][2]) {
                // Not recomposed since our write: from the animation's place then.
                base[0] = gPartMemory.base[k][0];
                base[1] = gPartMemory.base[k][1];
                base[2] = gPartMemory.base[k][2];
                stale = stale || offset[0] != 0.0f || offset[1] != 0.0f || offset[2] != 0.0f;
            }
            atom.tx = base[0] + offset[0];
            atom.ty = base[1] + offset[1];
            atom.tz = base[2] + offset[2];
            gPartMemory.base[k] = {base[0], base[1], base[2]};
            gPartMemory.written[k] = {atom.tx, atom.ty, atom.tz};
            lowest = (std::min)(lowest, bone);
            highest = (std::max)(highest, bone);
        }
        write_journal::Wrote("BonePose.ventPart", &bases[static_cast<std::size_t>(lowest)],
            static_cast<std::size_t>(highest - lowest + 1) * sizeof(skeleton::BoneAtom));
        ++gPartStats.written;
        gPartStats.stale += stale ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gPartBroken.store(true);
        gPartMesh.store(nullptr);
        PartReject("access violation in the vent's part stage: stopped");
    }
}

void PartPost(Mesh* self) {
    if (self == nullptr || self != gPartMesh.load(std::memory_order_acquire) || gPartBroken.load(std::memory_order_relaxed)) {
        return;
    }
    WeaponPart p;
    DWORD thread = 0;
    ULONGLONG published = 0;
    AcquireSRWLockShared(&gPartLock);
    bool const same = gPart.mesh == self;
    if (same) {
        p = gPart;
        thread = gPartThread;
        published = gPartTimeMs;
    }
    ReleaseSRWLockShared(&gPartLock);
    if (!same || p.count <= 0 || GetCurrentThreadId() != thread) {
        return;  // only on the game thread: the stats and the memory live there
    }
    ++gPartStats.calls;
    if (GetTickCount64() - published > kMaxRequestAgeMs) {
        PartReject("request too old (the mod stopped publishing)");
        return;
    }
    PartPostGuarded(self, p);
}

// ---- Pose covers (research/76 Phase 1 items 3 and 4): values of the player's tree for the compose only ----
std::atomic<Mesh const*> gCoverMesh[kCoverOwners]{};
SRWLOCK gCoverLock = SRWLOCK_INIT;
Covers gCovers[kCoverOwners];
DWORD gCoverThread[kCoverOwners] = {};
ULONGLONG gCoverTimeMs[kCoverOwners] = {};
std::atomic<bool> gCoverBroken[kCoverOwners]{};
CoverStats gCoverStats[kCoverOwners];  // the publishing (game) thread only

struct CoverCall {
    bool active = false;
    Covers c;
    std::int32_t tag = 0;
    float savedStrength[kMaxCoverControls] = {};
    bool wroteStrength[kMaxCoverControls] = {};
    float saved[kMaxCoverBlends][kMaxCoverChildren] = {};
    float wrote[kMaxCoverBlends][kMaxCoverChildren] = {};
    bool wroteBlend[kMaxCoverBlends] = {};
};

void CoverReject(int owner, char const* why) {
    ++gCoverStats[owner].rejected;
    gCoverStats[owner].lastReject = why;
}

float* CoverWeight(Covers const& c, std::uint8_t const* children, int index) {
    return reinterpret_cast<float*>(const_cast<std::uint8_t*>(children) + static_cast<std::size_t>(index) * c.childStride + c.weightOffset);
}

void CoverPreGuarded(Mesh* self, int owner, CoverCall& k) {
    __try {
        Covers const& c = k.c;
        if (ue3::Reflection::Read<void const*>(self, c.animationsOffset) != c.tree || c.tree == nullptr) {
            CoverReject(owner, "the player's AnimTree changed");
            k.active = false;
            return;
        }
        for (int b = 0; b < c.blendCount; ++b) {
            CoverBlend const& n = c.blends[b];
            auto const* const array = static_cast<std::uint8_t const*>(n.node) + c.childrenOffset;
            if (n.node == nullptr || *reinterpret_cast<std::uint8_t const* const*>(array) != n.children ||
                *reinterpret_cast<std::int32_t const*>(array + 8) != n.childCount) {
                CoverReject(owner, "a blend node's children changed");
                k.active = false;
                return;
            }
        }
        k.tag = ue3::Reflection::Read<std::int32_t>(c.tree, c.tickTagOffset);
        double moved = 0.0;
        for (int i = 0; i < c.controlCount; ++i) {
            if (c.controls[i] == nullptr) continue;
            auto* const strength = reinterpret_cast<float*>(static_cast<std::uint8_t*>(c.controls[i]) + c.strengthOffset);
            if (*strength > 0.0f) {
                k.savedStrength[i] = *strength;
                moved += *strength;
                *strength = 0.0f;
                k.wroteStrength[i] = true;
                write_journal::Wrote("BonePose.cover(strength)", strength, sizeof(float));
            }
        }
        for (int b = 0; b < c.blendCount; ++b) {
            CoverBlend const& n = c.blends[b];
            int const count = std::min<int>(n.childCount, kMaxCoverChildren);
            bool any = false;
            for (int i = 0; i < count; ++i) {
                k.saved[b][i] = *CoverWeight(c, n.children, i);
                any = any || (n.to[i] >= 0 && n.to[i] < count && k.saved[b][i] > 0.0f);
            }
            if (!any) continue;
            for (int i = 0; i < count; ++i) k.wrote[b][i] = k.saved[b][i];
            for (int i = 0; i < count; ++i) {
                if (n.to[i] >= 0 && n.to[i] < count && k.saved[b][i] > 0.0f) {
                    k.wrote[b][n.to[i]] += k.wrote[b][i];
                    moved += k.wrote[b][i];
                    k.wrote[b][i] = 0.0f;
                }
            }
            for (int i = 0; i < count; ++i) {
                float* const w = CoverWeight(c, n.children, i);
                *w = k.wrote[b][i];
                write_journal::Wrote("BonePose.cover(weight)", w, sizeof(float));
            }
            k.wroteBlend[b] = true;
        }
        if (moved > 0.0) {
            ++gCoverStats[owner].covered;
            gCoverStats[owner].lastMoved = moved;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gCoverBroken[owner].store(true);
        gCoverMesh[owner].store(nullptr);
        k.active = false;
        CoverReject(owner, "access violation in the pre-stage: stopped");
    }
}

void CoverPostGuarded(int owner, CoverCall& k) {
    __try {
        Covers const& c = k.c;
        for (int i = 0; i < c.controlCount; ++i) {
            if (!k.wroteStrength[i]) continue;
            auto* const strength = reinterpret_cast<float*>(static_cast<std::uint8_t*>(c.controls[i]) + c.strengthOffset);
            if (*strength == 0.0f) {
                *strength = k.savedStrength[i];
                write_journal::Wrote("BonePose.cover(strength, restore)", strength, sizeof(float));
            } else {
                ++gCoverStats[owner].overridden;
            }
        }
        for (int b = 0; b < c.blendCount; ++b) {
            if (!k.wroteBlend[b]) continue;
            CoverBlend const& n = c.blends[b];
            int const count = std::min<int>(n.childCount, kMaxCoverChildren);
            bool same = true;
            for (int i = 0; i < count; ++i) same = same && *CoverWeight(c, n.children, i) == k.wrote[b][i];
            if (!same) {
                ++gCoverStats[owner].overridden;  // the call changed them: its values stay
                continue;
            }
            for (int i = 0; i < count; ++i) {
                float* const w = CoverWeight(c, n.children, i);
                *w = k.saved[b][i];
                write_journal::Wrote("BonePose.cover(weight, restore)", w, sizeof(float));
            }
        }
        if (ue3::Reflection::Read<std::int32_t>(c.tree, c.tickTagOffset) != k.tag) {
            ++gCoverStats[owner].inside;
            gCoverBroken[owner].store(true);
            gCoverMesh[owner].store(nullptr);
            CoverReject(owner, "the tree ticked inside UpdateSkelPose: stopped");
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gCoverBroken[owner].store(true);
        gCoverMesh[owner].store(nullptr);
        CoverReject(owner, "access violation after the call: stopped");
    }
}

void CoverPre(Mesh* self, CoverCall (&calls)[kCoverOwners]) {
    for (int owner = 0; owner < kCoverOwners; ++owner) {
        if (self == nullptr || self != gCoverMesh[owner].load(std::memory_order_acquire) || gCoverBroken[owner].load()) {
            continue;
        }
        CoverCall& k = calls[owner];
        DWORD thread = 0;
        ULONGLONG published = 0;
        AcquireSRWLockShared(&gCoverLock);
        bool const same = gCovers[owner].mesh == self;
        if (same) {
            k.c = gCovers[owner];
            thread = gCoverThread[owner];
            published = gCoverTimeMs[owner];
        }
        ReleaseSRWLockShared(&gCoverLock);
        if (!same || GetCurrentThreadId() != thread) {
            continue;  // only on the game thread: the stats live there
        }
        ++gCoverStats[owner].calls;
        if (GetTickCount64() - published > kMaxRequestAgeMs) {
            CoverReject(owner, "request too old (the mod stopped publishing)");
            continue;
        }
        k.active = true;
        CoverPreGuarded(self, owner, k);
    }
}

void CoverPost(CoverCall (&calls)[kCoverOwners]) {
    for (int owner = kCoverOwners - 1; owner >= 0; --owner) {
        if (calls[owner].active) {
            CoverPostGuarded(owner, calls[owner]);
        }
    }
}

bool CoverWanted(Mesh const* self) {
    for (int owner = 0; owner < kCoverOwners; ++owner) {
        if (self != nullptr && self == gCoverMesh[owner].load(std::memory_order_acquire)) return true;
    }
    return false;
}

__declspec(noinline) void UpdateSkelPoseCovered(Mesh* self, float deltaTime, unsigned tickFaceFx, unsigned unused, bool stance);

// No C++ objects with destructors here, so __finally keeps the in-flight count right even when an
// exception unwinds through the engine's call (a count left up would keep the mod pinned).
// The stance's call state is several KB: only the player's mesh, while the stance is published, pays for it (every
// other skeletal mesh of the frame goes straight to the engine's call).
__declspec(noinline) void UpdateSkelPoseWithStance(Mesh* self, float deltaTime, unsigned tickFaceFx, unsigned unused) {
    StanceCall stance;
    StancePre(self, deltaTime, stance);
    gHook.Orig()(self, deltaTime, tickFaceFx, unused);
    StancePost(stance);
    if (stance.active && stance.s.hands.count > 0) {
        StanceHandsGuarded(self, stance);
    }
}

// The pose covers around the call (and the stance's inside them when it is published too).
__declspec(noinline) void UpdateSkelPoseCovered(Mesh* self, float deltaTime, unsigned tickFaceFx, unsigned unused, bool stance) {
    CoverCall covers[kCoverOwners];
    CoverPre(self, covers);
    if (stance) {
        UpdateSkelPoseWithStance(self, deltaTime, tickFaceFx, unused);
    } else {
        gHook.Orig()(self, deltaTime, tickFaceFx, unused);
    }
    CoverPost(covers);
}

void UpdateSkelPoseHook(Mesh* self, float deltaTime, unsigned tickFaceFx, unsigned unused) {
    std::uintptr_t const caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    gHook.Enter();
    __try {
        tStanceLeftOnGun = false;
        if (self != nullptr && self == gTurretMesh.load(std::memory_order_acquire)) {
            TurretPre(self);  // the Mako's turret controls, before its pose (research/44)
        }
        bool const stance = self != nullptr && self == gStanceMesh.load(std::memory_order_acquire);
        if (CoverWanted(self)) {
            UpdateSkelPoseCovered(self, deltaTime, tickFaceFx, unused, stance);  // the pose covers (research/76 Phase 1)
        } else if (stance) {
            UpdateSkelPoseWithStance(self, deltaTime, tickFaceFx, unused);
        } else {
            gHook.Orig()(self, deltaTime, tickFaceFx, unused);
        }
        if (self != nullptr && self == gPartMesh.load(std::memory_order_acquire)) {
            PartPost(self);  // the vent's rack: one part of the held gun moved (research/45 section 6)
        }
        if (clip_pose::Wants(self)) {
            clip_pose::AfterPose(self, deltaTime);  // a generated clip first: the hair then reacts to it
        }
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        if (scene_pose::Wants(self)) {
            scene_pose::AfterPose(self, deltaTime);  // a held scene's people never pop (lanes POSE1, ME1CONT): before the hair reacts
        }
#endif
        RunPostPoseSlots(self);  // gameplay post-pose callbacks (e.g. LE2 skycar / Firewalker crew), before hair reacts
        if (hair_pose::Wants(self)) {
            hair_pose::AfterPose(self, deltaTime);  // hair on simulated bone chains (docs/trilogy-hair-plan.md)
        }
        AfterUpdateSkelPose(self, deltaTime, caller);
    } __finally {
        gHook.Leave();
    }
}

std::string Format(ik::Vec3 v) {
    return std::format("({:.1f}, {:.1f}, {:.1f})", v.x, v.y, v.z);
}

std::string Describe(Sample const& sample) {
    ik::ArmResult const& r = sample.result;
    if (!r.ok) {
        return std::format("not written ({}), target {}", r.error != nullptr ? r.error : "?", Format(sample.target));
    }
    constexpr double kDeg = 180.0 / std::numbers::pi;
    ik::forearm_twist::Result const& t = r.twist;
    std::string const twist = !t.measured ? std::format("forearm twist not measured ({})", t.why != nullptr ? t.why : "no rotation goal")
        : std::format("forearm twist: {:.0f} deg added{}, {}", t.added * kDeg,
              t.hasAngles ? std::format(" (the hand {:.0f} deg from the neutral grip, animated {:.0f})", t.hand * kDeg, t.animated * kDeg)
                          : std::string(),
              t.applied ? std::format("{} twist bone(s) took {:.0f}/{:.0f} deg, the wrist {:.0f}", t.bones, t.turned[0] * kDeg,
                              t.bones > 1 ? t.turned[1] * kDeg : 0.0, t.atWrist * kDeg)
                        : std::format("all at the wrist ({})", t.why != nullptr ? t.why : "?"));
    return std::format("target {}, wrist {} -> {} ({:.1f} from target{}), elbow {} -> {}, shoulder {}, upper {:.1f} lower {:.1f}, {} bones; {}",
        Format(sample.target), Format(r.oldWrist), Format(r.newWrist), ik::Length(r.newWrist - sample.target),
        r.reached ? "" : ", out of reach", Format(r.oldElbow), Format(r.newElbow), Format(r.shoulder), r.upperLength,
        r.lowerLength, r.bonesWritten, twist);
}

std::string DescribeTorso(TorsoSample const& sample) {
    ik::TorsoResult const& r = sample.result;
    if (!r.ok) {
        return std::format("not written ({})", r.error != nullptr ? r.error : "?");
    }
    return std::format("shoulders {} -> {} (wanted {}, {:.1f} short{}), twist {:.0f} deg, bend {:.0f} deg, body turn {:.0f} of {:.0f} deg, "
                       "body shift {:.1f} units{}, body lift {:.1f} units (gap {:.1f}{}), reference {:.1f} from its goal, clavicles "
                       "{:.0f}/{:.0f} deg, arm stretch {:.2f}/{:.2f}, {} bones",
        Format(r.oldShoulders), Format(r.newShoulders), Format(r.wantedShoulders), ik::Length(r.newShoulders - r.wantedShoulders),
        r.limited ? ", limited" : "", r.twistDegrees, r.bendDegrees, r.bodyTurnDegrees, r.wantedTurnDegrees, ik::Length(r.bodyShift),
        r.shiftLimited ? std::format(" (wanted {:.1f}: capped)", ik::Length(r.wantedBodyShift)) : std::string(), r.bodyLift,
        r.crouchGap, r.liftByHead ? ", held at the player's own head drop" : r.liftLimited ? ", held by the legs" : "",
        ik::Length(r.newReference - r.goalReference), sample.collars[0], sample.collars[1], sample.stretch[0], sample.stretch[1],
        r.bonesWritten);
}

std::string Slots(Slot (&slots)[4], bool rva) {
    std::string text;
    for (Slot& slot : slots) {
        std::uintptr_t const key = slot.key.exchange(0);
        unsigned const count = slot.count.exchange(0);
        if (key != 0) {
            text += rva ? std::format(" exe+0x{:X}x{}", key - gModuleBase, count) : std::format(" {}x{}", key, count);
        }
    }
    return text;
}

} // namespace

int RegisterPostPose(PostPoseFn fn, ue3::Object const* mesh) {
    if (fn == nullptr) {
        return -1;
    }
    AcquireSRWLockExclusive(&gPostLock);
    int handle = -1;
    for (int i = 0; i < kMaxPostPoseSlots; ++i) {
        if (!gPostSlots[static_cast<std::size_t>(i)].used) {
            PostPoseSlot& slot = gPostSlots[static_cast<std::size_t>(i)];
            slot.used = true;
            slot.fn = fn;
            slot.mesh = mesh;
            if (mesh != nullptr) {
                gActivePostCount.fetch_add(1, std::memory_order_release);
            }
            handle = i;
            break;
        }
    }
    ReleaseSRWLockExclusive(&gPostLock);
    return handle;
}

void SetPostPoseMesh(int slotIndex, ue3::Object const* mesh) {
    if (slotIndex < 0 || slotIndex >= kMaxPostPoseSlots) {
        return;
    }
    AcquireSRWLockExclusive(&gPostLock);
    PostPoseSlot& slot = gPostSlots[static_cast<std::size_t>(slotIndex)];
    if (slot.used && slot.mesh != mesh) {
        ue3::Object const* const prev = slot.mesh;
        slot.mesh = mesh;
        if (prev == nullptr && mesh != nullptr) {
            gActivePostCount.fetch_add(1, std::memory_order_release);
        } else if (prev != nullptr && mesh == nullptr) {
            gActivePostCount.fetch_sub(1, std::memory_order_release);
        }
    }
    ReleaseSRWLockExclusive(&gPostLock);
}

void UnregisterPostPose(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= kMaxPostPoseSlots) {
        return;
    }
    AcquireSRWLockExclusive(&gPostLock);
    PostPoseSlot& slot = gPostSlots[static_cast<std::size_t>(slotIndex)];
    if (slot.used) {
        ue3::Object const* const prev = slot.mesh;
        slot.mesh = nullptr;
        slot.fn = nullptr;
        slot.used = false;
        if (prev != nullptr) {
            gActivePostCount.fetch_sub(1, std::memory_order_release);
        }
    }
    ReleaseSRWLockExclusive(&gPostLock);
}

bool Install(hook::Context& init) {
    if (kUpdateSkelPoseRva == 0) {
        log::Warn("arm IK: no UpdateSkelPose address for this game; arm writeback unavailable");
        return false;
    }
    if (!skeleton::Supported()) {
        log::Warn("arm IK: bone layouts unknown for this game; arm writeback unavailable");
        return false;
    }
    void* const target = init.Resolve(kUpdateSkelPoseRva);
    if (target == nullptr || !exe::IsFunctionStart(target)) {
        log::Error("arm IK: UpdateSkelPose at {} is not a function start; not hooking", target);
        return false;
    }
    gModuleBase = init.ModuleBase();
    if (!ResolveOwner()) {
        log::Warn("arm IK: Engine.ActorComponent.Owner not found through our reflection layer; arm writeback stays idle");
    }
    log::Info("arm IK: UpdateSkelPose at {} (entry bytes {})", target, EntryBytes(target));
    return gHook.Install(init, kHookName, kUpdateSkelPoseRva, &UpdateSkelPoseHook);
}

bool Uninstall(hook::Context& init, bool waitForCalls) {
    if (!gHook.Installed()) {
        return true;
    }
    Clear();
    ClearStance();
    ClearTurret();
    ClearWeaponPart();
    for (int o = 0; o < kCoverOwners; ++o) {
        ClearCovers(static_cast<CoverOwner>(o));
    }
    ClearAllPostPoseSlots();
    bool const drained = gHook.Uninstall(init, kHookName, waitForCalls);
    if (drained) {
        gBroken = false;
        gStanceBroken = false;
        gPartBroken = false;
        gPartStats = {};
        gPartMemory = {};
        gOrder.Reset();
        gStanceStats = {};
        for (int o = 0; o < kCoverOwners; ++o) {
            gCoverBroken[o].store(false);
            gCoverStats[o] = {};
        }
        gHandCapture = {};
        gFirstWriteLogged = false;
        gFirstWriteReady = false;
    }
    return drained;
}

bool Installed() {
    return gHook.Installed();
}

void Publish(Request request) {
    Mesh const* const mesh = ResolveOwner() ? request.mesh : nullptr;  // without the owner check, nothing is written
    void const* const owner = OwnerOf(mesh);
    void const* const world = CurrentWorld();
    AcquireSRWLockExclusive(&gRequestLock);
    if (gRequest.mesh != request.mesh || gRequestOwner != owner) {
        gFirstWriteLogged = false;
        gFirstWriteReady = false;
    }
    gRequest = std::move(request);
    gRequestOwner = owner;
    gRequestWorld = world;
    gRequestTimeMs = GetTickCount64();
    ReleaseSRWLockExclusive(&gRequestLock);
    gMesh.store(gBroken.load() ? nullptr : mesh, std::memory_order_release);
}

void SetStepSettings(StepSettings settings) {
    AcquireSRWLockExclusive(&gStepLock);
    gStepSettings = settings;
    ReleaseSRWLockExclusive(&gStepLock);
}

StepSettings GetStepSettings() {
    AcquireSRWLockShared(&gStepLock);
    StepSettings const settings = gStepSettings;
    ReleaseSRWLockShared(&gStepLock);
    return settings;
}

char const* StepRuleName(StepRule rule) {
    switch (rule) {
    case StepRule::Off: return "off";
    case StepRule::Camera: return "camera";
    }
    return "?";
}

StepStats GetStepStats() {
    AcquireSRWLockShared(&gStepLock);
    StepStats const stats = gStepStats;
    ReleaseSRWLockShared(&gStepLock);
    return stats;
}

void Clear() {
    gMesh.store(nullptr, std::memory_order_release);
    AcquireSRWLockExclusive(&gRequestLock);
    gRequest = {};
    gRequestOwner = gRequestWorld = nullptr;
    gRequestTimeMs = 0;
    ReleaseSRWLockExclusive(&gRequestLock);
}

void PublishStance(Stance const& stance) {
    AcquireSRWLockExclusive(&gStanceLock);
    gStance = stance;
    gStanceThread = GetCurrentThreadId();
    gStanceTimeMs = GetTickCount64();
    ReleaseSRWLockExclusive(&gStanceLock);
    gStanceMesh.store(gBroken.load() || gStanceBroken.load() || stance.nodeCount <= 0 ? nullptr : stance.mesh, std::memory_order_release);
}

void PublishCovers(CoverOwner owner, Covers const& covers) {
    int const o = static_cast<int>(owner);
    AcquireSRWLockExclusive(&gCoverLock);
    gCovers[o] = covers;
    gCoverThread[o] = GetCurrentThreadId();
    gCoverTimeMs[o] = GetTickCount64();
    ReleaseSRWLockExclusive(&gCoverLock);
    bool const empty = covers.controlCount <= 0 && covers.blendCount <= 0;
    gCoverMesh[o].store(gBroken.load() || gCoverBroken[o].load() || empty ? nullptr : covers.mesh, std::memory_order_release);
}

void ClearCovers(CoverOwner owner) {
    int const o = static_cast<int>(owner);
    gCoverMesh[o].store(nullptr, std::memory_order_release);
    AcquireSRWLockExclusive(&gCoverLock);
    gCovers[o] = {};
    gCoverTimeMs[o] = 0;
    ReleaseSRWLockExclusive(&gCoverLock);
}

CoverStats GetCoverStats(CoverOwner owner) {
    int const o = static_cast<int>(owner);
    CoverStats stats = gCoverStats[o];
    stats.broken = gCoverBroken[o].load();
    return stats;
}

void ClearStance() {
    gStanceMesh.store(nullptr, std::memory_order_release);
    AcquireSRWLockExclusive(&gStanceLock);
    gStance = {};
    gStanceTimeMs = 0;
    ReleaseSRWLockExclusive(&gStanceLock);
}

HandCapture const& LatestHandCapture() {
    return gHandCapture;
}

void PublishTurret(Turret const& turret) {
    AcquireSRWLockExclusive(&gTurretLock);
    gTurret = turret;
    gTurretThread = GetCurrentThreadId();
    gTurretTimeMs = GetTickCount64();
    ReleaseSRWLockExclusive(&gTurretLock);
    gTurretMesh.store(gTurretBroken.load() || turret.count <= 0 ? nullptr : turret.mesh, std::memory_order_release);
}

void ClearTurret() {
    gTurretMesh.store(nullptr, std::memory_order_release);
    AcquireSRWLockExclusive(&gTurretLock);
    gTurret = {};
    gTurretTimeMs = 0;
    ReleaseSRWLockExclusive(&gTurretLock);
}

TurretStats GetTurretStats() {
    TurretStats stats = gTurretStats;
    stats.broken = gTurretBroken.load();
    return stats;
}

void PublishWeaponPart(WeaponPart const& part) {
    AcquireSRWLockExclusive(&gPartLock);
    gPart = part;
    gPartThread = GetCurrentThreadId();
    gPartTimeMs = GetTickCount64();
    ReleaseSRWLockExclusive(&gPartLock);
    gPartMesh.store(gPartBroken.load() || part.count <= 0 ? nullptr : part.mesh, std::memory_order_release);
}

void ClearWeaponPart() {
    gPartMesh.store(nullptr, std::memory_order_release);
    AcquireSRWLockExclusive(&gPartLock);
    gPart = {};
    gPartTimeMs = 0;
    ReleaseSRWLockExclusive(&gPartLock);
    gPartMemory = {};  // the game thread (the hook runs there for the part's mesh)
}

WeaponPartStats GetWeaponPartStats() {
    WeaponPartStats stats = gPartStats;
    stats.broken = gPartBroken.load();
    return stats;
}

StanceStats GetStanceStats() {
    StanceStats stats = gStanceStats;
    stats.order = static_cast<int>(gOrder.Result());
    stats.confirmations = gOrder.Confirmations();
    stats.insideCalls = gOrder.InsideCalls();
    stats.broken = gStanceBroken.load();
    return stats;
}

void LogFirstWrite() {
    if (gFirstWriteLogged || !gFirstWriteReady.load(std::memory_order_acquire)) {
        return;
    }
    gFirstWriteLogged = true;
    AcquireSRWLockShared(&gSampleLock);
    Sample const samples[2] = {gSamples[0], gSamples[1]};
    TorsoSample const torso = gTorso;
    ReleaseSRWLockShared(&gSampleLock);
    if (torso.valid) {
        log::Info("arm IK: first write, torso (component space): {}", DescribeTorso(torso));
    }
    for (int side : {0, 1}) {
        if (samples[side].valid) {
            log::Info("arm IK: first write, {} arm (component space): {}", side == 0 ? "left" : "right", Describe(samples[side]));
        }
    }
}

std::optional<ik::Vec3> AnimatedHead() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    bool const fresh = mesh != nullptr && gAnimatedMesh == mesh && GetTickCount64() - gAnimatedTimeMs <= kMaxRequestAgeMs;
    ik::Vec3 const head = gAnimatedHead;
    ReleaseSRWLockShared(&gSampleLock);
    return fresh ? std::optional<ik::Vec3>(head) : std::nullopt;
}

std::optional<Animated> AnimatedPose() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    std::optional<Animated> out;
    if (mesh != nullptr && gAnimatedPoseMesh == mesh && GetTickCount64() - gAnimatedPoseMs <= kMaxRequestAgeMs) {
        out = Animated{mesh, gAnimatedPose};
    }
    ReleaseSRWLockShared(&gSampleLock);
    return out;
}

double LatestStepDrop() {
    return gStepDrop.load(std::memory_order_relaxed);
}

std::optional<BaseSample> LatestBase() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    std::optional<BaseSample> out;
    if (mesh != nullptr && gBaseMesh == mesh && GetTickCount64() - gBaseMs <= kMaxRequestAgeMs) {
        out = gBase;
    }
    ReleaseSRWLockShared(&gSampleLock);
    return out;
}

BaseCapture LatestBaseCapture() {
    AcquireSRWLockShared(&gSampleLock);
    BaseCapture out = gBaseCapture;
    ReleaseSRWLockShared(&gSampleLock);
    return out;
}

std::optional<Hands> AnimatedHands() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    bool const fresh = mesh != nullptr && gHandsMesh == mesh && GetTickCount64() - gHandsTimeMs <= kMaxRequestAgeMs;
    Hands const hands = gAnimatedHands;
    ReleaseSRWLockShared(&gSampleLock);
    return fresh ? std::optional<Hands>(hands) : std::nullopt;
}

std::optional<SupportSample> LatestSupport() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    bool const fresh = mesh != nullptr && gSupportMesh == mesh && GetTickCount64() - gSupportTimeMs <= kMaxRequestAgeMs;
    SupportSample const sample = gSupport;
    ReleaseSRWLockShared(&gSampleLock);
    return fresh ? std::optional<SupportSample>(sample) : std::nullopt;
}

std::optional<ContactSample> LatestContact() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    bool const fresh = mesh != nullptr && gContactMesh == mesh && GetTickCount64() - gContactTimeMs <= kMaxRequestAgeMs;
    ContactSample const sample = gContact;
    ReleaseSRWLockShared(&gSampleLock);
    return fresh ? std::optional<ContactSample>(sample) : std::nullopt;
}

std::array<ForearmTwistSample, 2> LatestForearmTwist() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    std::array<ForearmTwistSample, 2> samples{};
    ULONGLONG const now = GetTickCount64();
    AcquireSRWLockShared(&gSampleLock);
    for (int side : {0, 1}) {
        Sample const& s = gSamples[side];
        samples[side].valid = s.valid && mesh != nullptr && gTwist[side].mesh == mesh && now - gTwist[side].timeMs <= kMaxRequestAgeMs &&
            s.result.ok;
        samples[side].result = s.result.twist;
    }
    ReleaseSRWLockShared(&gSampleLock);
    return samples;
}

std::optional<ik::Transform> MirroredGunHand(ue3::Object const* mesh) {
    AcquireSRWLockShared(&gSampleLock);
    bool const fresh = mesh != nullptr && gMirrorMesh == mesh && GetTickCount64() - gMirrorTimeMs <= 500;
    ik::Transform const hand = gMirrorHand;
    ReleaseSRWLockShared(&gSampleLock);
    return fresh ? std::optional<ik::Transform>(hand) : std::nullopt;
}

std::optional<FingersSample> LatestFingers() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    bool const fresh = mesh != nullptr && gFingersMesh == mesh && GetTickCount64() - gFingersTimeMs <= kMaxRequestAgeMs;
    FingersSample const sample = gFingers;
    ReleaseSRWLockShared(&gSampleLock);
    return fresh ? std::optional<FingersSample>(sample) : std::nullopt;
}

std::optional<Unscaled> UnscaledBody(std::uint64_t maxAgeMs) {
    AcquireSRWLockShared(&gSampleLock);
    Unscaled const copy = gUnscaled;
    std::uint64_t const at = gUnscaledMs;
    ReleaseSRWLockShared(&gSampleLock);
    if (at == 0 || GetTickCount64() - at > maxAgeMs) {
        return std::nullopt;
    }
    return copy;
}

KickSamples WrittenGunKicks() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    KickSamples samples = gKicks;
    ReleaseSRWLockShared(&gSampleLock);
    // Only while the writer still writes that mesh: once it stops (cleared, republished for another mesh, broken) the engine
    // composes the pose without us from the next call on.
    if (mesh == nullptr || samples.mesh != mesh || gBroken.load(std::memory_order_relaxed)) {
        std::uint64_t const total = samples.kickedWrites;
        samples = {};
        samples.kickedWrites = total;
    }
    return samples;
}

std::optional<SeatedLegs> LatestSeatedLegs() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    bool const fresh = mesh != nullptr && gSeatedLegsMesh == mesh && GetTickCount64() - gSeatedLegsTimeMs <= kMaxRequestAgeMs;
    SeatedLegs const result = gSeatedLegs;
    ReleaseSRWLockShared(&gSampleLock);
    return fresh ? std::optional<SeatedLegs>(result) : std::nullopt;
}

void SetHalfTurnMemory(bool on) {
    gHalfTurnMemory.store(on, std::memory_order_relaxed);
}

bool HalfTurnMemory() {
    return gHalfTurnMemory.load(std::memory_order_relaxed);
}

std::optional<ik::TorsoResult> LatestTorso() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    bool const fresh = mesh != nullptr && gLatestTorsoMesh == mesh && GetTickCount64() - gLatestTorsoTimeMs <= kMaxRequestAgeMs;
    ik::TorsoResult const result = gLatestTorso;
    ReleaseSRWLockShared(&gSampleLock);
    return fresh ? std::optional<ik::TorsoResult>(result) : std::nullopt;
}

void SetSceneHands(std::optional<SceneHands> hands) {
    AcquireSRWLockExclusive(&gSampleLock);
    gSceneHands = hands;
    gSceneHandsTimeMs = hands ? GetTickCount64() : 0;
    ReleaseSRWLockExclusive(&gSampleLock);
}

std::optional<SceneHandsSample> LatestSceneHands() {
    Mesh const* const mesh = gMesh.load(std::memory_order_acquire);
    AcquireSRWLockShared(&gSampleLock);
    bool const fresh = mesh != nullptr && gSceneHandsMesh == mesh && GetTickCount64() - gSceneHandsSampleTimeMs <= kMaxRequestAgeMs;
    SceneHandsSample const sample = gSceneHandsSample;
    ReleaseSRWLockShared(&gSampleLock);
    return fresh ? std::optional<SceneHandsSample>(sample) : std::nullopt;
}

std::uint64_t TotalWrites() {
    return gTotalWrites.load(std::memory_order_relaxed);
}

void LogStats() {
    if (!gHook.Installed()) {
        return;
    }
    unsigned const calls = gCalls.exchange(0);
    unsigned const player = gPlayerCalls.exchange(0);
    unsigned const writes = gWrites.exchange(0);
    unsigned const rejects = gRejects.exchange(0);
    unsigned const keptMoves = gKeptMoves.exchange(0);
    char const* const lastReject = gLastReject.exchange(nullptr);
    std::string const callers = Slots(gCallers, true);
    std::string const threads = Slots(gThreads, false);
    if (player == 0 && rejects == 0 && gMesh.load() == nullptr) {
        log::Info("    arm IK writeback: idle ({} UpdateSkelPose calls){}", calls, gBroken.load() ? ", STOPPED after a fault" : "");
        return;
    }
    log::Info("    arm IK writeback: {} UpdateSkelPose calls, {} for the player mesh (from{}; threads{}), {} written, {} rejected{}{}",
        calls, player, callers, threads, writes, rejects, lastReject != nullptr ? std::format(" (last: {})", lastReject) : "",
        gBroken.load() ? ", STOPPED after a fault" : "");
    static std::uint64_t loggedSteps = 0;  // the heartbeat's thread
    if (StepStats const steps = GetStepStats(); steps.steps != loggedSteps) {
        loggedSteps = steps.steps;
        StepSettings const settings = GetStepSettings();
        log::Info("    arm IK writeback: {} steps between the goals and the write in {} writes since the hook went in (the camera's "
                  "bone up to {:.1f} units, the mesh up to {:.1f}; by the bone's move: {} under 1 unit, {} 1-5, {} 5-20, {} past 20), {} "
                  "solved in the goals' frame (rule {}, past {:.0f} units)",
            steps.steps, steps.writes, steps.maxAnchorUnits, steps.maxComponentUnits, steps.byAnchor[0], steps.byAnchor[1],
            steps.byAnchor[2], steps.byAnchor[3], steps.corrected, StepRuleName(settings.rule), settings.units);
    }
    if (keptMoves > 0) {
        log::Warn("    arm IK writeback: {} writes moved a camera hook bone (Camera/God) in the solve; kept animated, not "
                  "written ({} since the hook went in)",
            keptMoves, gTotalKeptMoves.load(std::memory_order_relaxed));
    }
    AcquireSRWLockExclusive(&gSampleLock);
    Sample samples[2] = {gSamples[0], gSamples[1]};
    TorsoSample const torso = gTorso;
    gSamples[0].valid = gSamples[1].valid = false;
    gTorso.valid = false;
    ReleaseSRWLockExclusive(&gSampleLock);
    if (torso.valid) {
        log::Info("    arm IK torso (component space): {}", DescribeTorso(torso));
    }
    for (int side : {0, 1}) {
        if (samples[side].valid) {
            log::Info("    arm IK {} (component space, dt {:.4f}): {}", side == 0 ? "left" : "right", samples[side].deltaTime,
                Describe(samples[side]));
        }
    }
}

} // namespace mevr::engine::bone_pose
