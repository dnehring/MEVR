// SPDX-License-Identifier: MIT
#include "game/ArmIk.hpp"

#include "core/Log.hpp"
#include "core/ik/ArmLength.hpp"
#include "core/ik/BodyScale.hpp"
#include "core/ik/ArmPose.hpp"
#include "core/ik/BoneNames.hpp"
#include "core/ik/CameraHook.hpp"
#include "core/ik/GoalStep.hpp"
#include "core/ik/HandFrame.hpp"
#include "core/ik/HandleHold.hpp"
#include "core/ik/TorsoPose.hpp"
#include "core/ik/TouchReference.hpp"
#include "core/vr/Calibration.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/Handedness.hpp"
#include "game/BodyCalibration.hpp"
#include "game/BodyFollow.hpp"
#include "game/CollarCap.hpp"
#include "game/BodyScale.hpp"
#include "game/VehicleSeat.hpp"
#include "game/Fingers.hpp"
#include "game/GunKick.hpp"
#include "game/BodyBase.hpp"
#include "game/HandContact.hpp"
#include "game/HandsTrace.hpp"
#include "game/HandCalibration.hpp"
#include "engine/BodyBounds.hpp"
#include "engine/BonePose.hpp"
#include "engine/Engine.hpp"
#include "engine/Skeleton.hpp"
#include "game/HandTargets.hpp"
#include "game/MenuBodyHold.hpp"
#include "game/Player.hpp"
#include "game/Posture.hpp"
#include "core/vr/HostView.hpp"
#include "game/Sights.hpp"
#include "game/SupportGrip.hpp"
#include "game/Weapon.hpp"
#include "game/WorldUi.hpp"
#if defined(MEVR_GAME_LE2)
#endif
#include "game/ViewAnchor.hpp"
#include "game/ConversationWorld.hpp"
#if defined(MEVR_GAME_LE3)
#include "game/MountedGun.hpp"
#endif
#include "ue3/Handles.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace mevr::game::arm_ik {
namespace {

enum Side { kLeft = 0, kRight = 1 };
constexpr char const* kSideNames[2] = {"left", "right"};
constexpr unsigned char kGameModeOnFoot = 0;  // SFXGameModeManager.EGameModes, all three games
// Desktop test: the right wrist this far from the shoulders' midpoint, in arm lengths
// (forward, outward, up): in front of the chest at about shoulder height, elbow bent.
constexpr ik::Vec3 kDesktopWrist{0.70, 0.15, -0.05};
// Our SpaceBases reading and the engine's GetBoneLocation must agree this closely (Unreal units).
constexpr double kLayoutTolerance = 0.5;
// An arm chain whose segments fall outside these (Unreal units, ratio) isn't an arm: not driven.
constexpr double kMinSegment = 3.0;
constexpr double kMaxSegment = 150.0;
constexpr double kMaxSegmentRatio = 2.5;

bool gEnabled = false;
OverlayMenu gOverlayMenu;
menu_body::Hold gMenuBody;
std::optional<menu_body::Identity> gBodyTrackingSpace;
std::string gStatus = "off";
std::string gLastLoggedStatus;
hand_targets::Source gSource = hand_targets::Source::None;
// This tick's request turns the right hand to aim the held gun (game/weapon's grip), and the
// writer has been writing the pose (engine::bone_pose::TotalWrites moved since the last tick).
bool gGunAimed = false;
// The body's scale the last published request asked for (research/58): the animated head is unscaled, the view isn't.
ik::body_scale::Scale gLastBodyScale;
bool gGunAimedAndWritten = false;
std::uint64_t gLastWrites = 0;
// This tick's request asks the writer for the support grip (engine::bone_pose::Support).
bool gSupportRequested = false;
hand_targets::Anchor gLoggedAnchor = hand_targets::Anchor::None;
// When arm IK last placed the hands in the view's own frame (first person): FirstPerson().
std::uint64_t gFirstPersonMs = 0;
double gLoggedScale = 0.0;
// Reach scaling from the arm-length calibration stays within these.
constexpr double kMinReachScale = 0.5;
constexpr double kMaxReachScale = 3.0;

// Per skeleton asset: names, parents, arm chains. Re-resolved when the asset or its bones change.
struct SkeletonInfo {
    ue3::Object const* asset = nullptr;  // compared by address only
    int boneCount = 0;
    engine::skeleton::RefSkeleton bones;
    std::array<std::optional<ik::ArmChain>, 2> arms;
    std::array<std::optional<ik::ArmChain>, 2> legs;  // hip, knee, ankle (ik::FindLegChain): the Mako's seated driver
    int head = -1;
    // Per hand: the middle, index and pinky finger base bones (-1: not found), for the hand frame.
    std::array<std::array<int, 3>, 2> fingers{{{-1, -1, -1}, {-1, -1, -1}}};
    // The spine and clavicles (core/ik/TorsoPose) and the eyes (-1: not found).
    std::optional<ik::TorsoChain> torso;
    std::array<int, 2> eyes{-1, -1};
    // LHIK: the off-hand IK goal (under Prop01 under RightWrist; research/14), -1: not found.
    int lhik = -1;
    // The gun in the left hand (research/89): the bone the gun hangs on under the right hand (Prop01: the right hand's child
    // that LHIK hangs below, else by name) and everything below it, parents first. Empty: the gun can't change hands.
    std::vector<int> gunBones;
    // The camera hook bones (`Camera`, `God`; research/18): the writer never writes them.
    std::vector<int> cameraHooks;
    // Immutable topology shared with engine/BonePose without per-tick vector copies.
    std::shared_ptr<engine::bone_pose::SkeletonTopology const> topology;
};
std::optional<SkeletonInfo> gSkeleton;

// The bone layout check, per mesh (addresses compared only), and which arms look like arms.
struct LayoutCheck {
    ue3::Object const* mesh = nullptr;
    ue3::Object const* asset = nullptr;
    bool passed = false;
    std::array<bool, 2> arms{};
    std::array<double, 2> lengths{};  // upper arm + forearm, animated (Unreal units)
};
LayoutCheck gLayout;

// VR: each hand's anatomical frame in its bone's own axes (core/ik/HandFrame), measured once per
// skeleton from the finger bases, so a controller grip maps to the hand the same way every time.
std::array<std::optional<ik::Quat>, 2> gAnatomy;
std::array<bool, 2> gAnatomyTried{};
bool gGunCanChangeHands = false;  // both hands' frames and the gun's bones known (the gun in the left hand, research/89)

// A hand's anatomical frame in its bone's axes, from the finger bases' positions relative to the
// hand bone (rigid children, so any pose will do). Logged once per skeleton and hand.
std::optional<ik::Quat> HandAnatomy(SkeletonInfo const& info, std::span<engine::skeleton::BoneAtom const> pose,
    int side, int handBone) {
    std::array<int, 3> const& fingers = info.fingers[side];
    char const* const sideName = side == kLeft ? "left" : "right";
    int const count = static_cast<int>(pose.size());
    for (int bone : fingers) {
        if (bone < 0 || bone >= count || handBone < 0 || handBone >= count) {
            log::Warn("arm IK: {} hand: finger base bones not found; the hand keeps its animated rotation", sideName);
            return std::nullopt;
        }
    }
    ik::Transform const hand = engine::skeleton::ToTransform(pose[handBone]);
    auto const local = [&](int bone) {
        return ik::Rotate(ik::Conjugate(hand.rotation), engine::skeleton::ToTransform(pose[bone]).translation - hand.translation);
    };
    ik::Vec3 const middle = local(fingers[0]), index = local(fingers[1]), pinky = local(fingers[2]);
    auto anatomy = ik::AnatomyInHand(middle, index, pinky);
    if (!anatomy) {
        log::Warn("arm IK: {} hand: the finger bases don't span a hand frame; the hand keeps its animated rotation", sideName);
        return std::nullopt;
    }
    log::Info("arm IK: {} hand frame from {}, {}, {} (local middle ({:.1f}, {:.1f}, {:.1f}), index ({:.1f}, {:.1f}, {:.1f}), "
              "pinky ({:.1f}, {:.1f}, {:.1f}))", sideName, info.bones.names[fingers[0]], info.bones.names[fingers[1]],
        info.bones.names[fingers[2]], middle.x, middle.y, middle.z, index.x, index.y, index.z, pinky.x, pinky.y, pinky.z);
    return anatomy;
}

// The forearm's twist (research/14 "The forearm's twist"): each hand's thumb side, for the writer to spread the hand's roll about
// the forearm along its twist bones ([Hands] forearmTwist).
int gForearmTwistOverride = -1;  // `mevr armik twist on|off|auto`: 1 on, 0 off, -1 the setting's
void FillForearmTwist(engine::bone_pose::Request& request) {
    request.forearmTwist = gForearmTwistOverride >= 0 ? gForearmTwistOverride != 0 : hand_calibration::ForearmTwist();
    for (int side : {kLeft, kRight}) {
        engine::bone_pose::Arm& arm = request.arms[static_cast<std::size_t>(side)];
        arm.hasThumb = gAnatomy[side].has_value();
        arm.thumbInHand = arm.hasThumb ? ik::Rotate(*gAnatomy[side], {0.0, 1.0, 0.0}) : ik::Vec3{};
    }
}

// Once per grip (weapon): how the gun is held, against what its model's axes would have said.
std::optional<weapon::Grip> gLoggedGrip;

void LogGunHold(weapon::Grip const& grip, std::optional<ik::Vec3> const& upInHand) {
    if (gLoggedGrip && ik::Length(gLoggedGrip->muzzle - grip.muzzle) < 1e-6 && ik::Length(gLoggedGrip->barrel - grip.barrel) < 1e-9) {
        return;
    }
    gLoggedGrip = grip;
    if (!upInHand) {
        log::Warn("arm IK: gun held, but no thumb-side up for it ({}): the hand doesn't aim it",
            gAnatomy[kRight] ? "barrel along the thumb side" : "no right hand frame");
        return;
    }
    double const apart = std::acos(std::clamp(ik::Dot(*upInHand, grip.up), -1.0, 1.0)) * 180.0 / std::numbers::pi;
    log::Info("arm IK: gun held thumb side up, roll trim {:.1f} degrees: up in the hand's axes ({:.3f}, {:.3f}, {:.3f}); "
              "the weapon model's up is {:.0f} degrees from it (ignored)",
        hand_calibration::GunRoll(), upInHand->x, upInHand->y, upInHand->z, apart);
}

// Through our reflection layer (game/player, research/34).
struct Body {
    ue3::Object* pawn = nullptr;  // an SFXGame.BioPawn
    ue3::Object* mesh = nullptr;  // its SkeletalMeshComponent
};

// UE3's usual physics-asset bounds may use only the pelvis. Our post-animation IK/scale can put the arms
// outside it. Ask the engine to include every physics body, including pose followers (armour pieces).
ue3::FieldRef gAllBodyBounds{"Engine.SkeletalMeshComponent", "bConsiderAllBodiesForBounds", ue3::kEveryGame};
ue3::FieldRef gBodyComponents{"Engine.Actor", "AllComponents", ue3::kEveryGame};
ue3::FieldRef gDesiredRotation{"Engine.Pawn", "DesiredRotation", ue3::kEveryGame};  // the hands' predicted turn (research/84)
ue3::ClassRef gSkeletalComponent{"Engine.SkeletalMeshComponent", ue3::kEveryGame};
struct BoundsWrite {
    ue3::Object* mesh = nullptr;
    ue3::Object* outer = nullptr;
    ue3::Name name;
    bool original = false;
};
std::vector<BoundsWrite> gBoundsWrites;
ue3::Object* gBoundsPawn = nullptr;
ue3::Name gBoundsPawnName;
void const* gBoundsWorld = nullptr;
bool gBoundsWarned = false;
float gBoundsPadLogged = 0.0f;  // the pad last logged (units)
int gBoundsExtraLogged = -1;   // the weapon and attached meshes padded when last logged
bool gAttachedBounds = true;   // `mevr armik bounds off`: the held weapon and what hangs on the body unpadded (the broken run)
ue3::FieldRef gPrimitiveLastRender{"Engine.PrimitiveComponent", "LastRenderTime", ue3::kEveryGame};
ue3::FieldRef gPrimitiveBounds{"Engine.PrimitiveComponent", "Bounds", ue3::kEveryGame};
ue3::FieldRef gPrimitiveExtent{gPrimitiveBounds, "BoxExtent"};
ue3::FieldRef gActorWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gWorldTimeSeconds{"Engine.WorldInfo", "TimeSeconds", ue3::kEveryGame};
bool gLegsStood = false;        // the standing legs are on (logged once per stretch)
bool gLegsSeated = false;       // the seated legs are on (logged once per seat)
bool gSceneLegs = true;         // `mevr convo legs on|off` (SetSceneLegs): off is the broken run
bool gLegsPlanted = false;      // the feet planted standing still (logged once per stretch)
// The goals in the frame the mesh is drawn in (core/ik/GoalStep GoalsInNextFrame, research/84, lane HAND1): the last driven tick's
// mesh and view (any tick that doesn't reach the controllers' publish clears it), the console's switch (`mevr armik next on|off`:
// off is the broken run) and the counts for the heartbeat.
struct NextFrameState {
    bool valid = false;
    ue3::Object const* mesh = nullptr;
    ik::Affine componentToWorld;
    ik::Vec3 head;
    ik::Quat view;
    double remaining = std::numeric_limits<double>::quiet_NaN();  // degrees from the pawn's facing to its DesiredRotation
};
NextFrameState gNextFrame;
bool gNextFrameOn = true;
std::uint64_t gNextFramePredicted = 0;
std::uint64_t gNextFrameRefused = 0;
bool gNextFrameLogged = false;
double gExpectedTick = 0.0;  // seconds: an average of the ticks that a hitch moves only a little (ik::NextTickShare)
bool gHoldScaleLogged = false;
// The scene's hands in a head-driven scene (SceneArmsMode; `mevr convo headdrive arms`): retargeted by what they're near, or
// FPC7's animated place carried with the body (the broken run's before picture).
SceneArms gSceneArms = SceneArms::Blend;
double gSceneNearM = 0.30;
double gSceneFarM = 0.45;
double gSceneSwingS = 0.5;
bool gSceneHandsSet = false;
ue3::ClassRef gScenePrimitive{"Engine.PrimitiveComponent", ue3::kEveryGame};  // SceneHandsJson's props

void RestoreBodyBounds() {
    // A load/unload can destroy the previous pawn before this tick. Validate before forming any field address.
    if (ue3::runtime::Up() && gBoundsWorld != nullptr && gBoundsWorld == engine::World() &&
        ue3::runtime::IsAlive(gBoundsPawn) && player::IsBioPawn(gBoundsPawn) &&
        ue3::runtime::Get().NameOf(gBoundsPawn) == gBoundsPawnName) {
        auto& r = ue3::runtime::Get();
        for (auto const& w : gBoundsWrites) {
            if (!w.original && ue3::runtime::IsAlive(w.mesh) && ue3::IsA(w.mesh, gSkeletalComponent) &&
                r.NameOf(w.mesh) == w.name && r.OuterOf(w.mesh) == w.outer &&
                gAllBodyBounds.ReadBool(w.mesh).value_or(false)) {
                gAllBodyBounds.WriteBool(w.mesh, false); // masked and journalled by FieldRef
            }
        }
    }
    engine::body_bounds::Pad(nullptr, 0, 0.0f);
    gBoundsWrites.clear();
    gBoundsPawn = nullptr;
    gBoundsWorld = nullptr;
    gBoundsWarned = false;
}

void ProtectBodyBounds(Body const& body) {
    auto& r = ue3::runtime::Get();
    if (gBoundsPawn != body.pawn || gBoundsWorld != engine::World() || r.NameOf(body.pawn) != gBoundsPawnName) {
        RestoreBodyBounds();
        gBoundsPawn = body.pawn;
        gBoundsPawnName = r.NameOf(body.pawn);
        gBoundsWorld = engine::World();
    }
    auto const protect = [&](ue3::Object* mesh) {
        if (mesh == nullptr || !ue3::runtime::IsAlive(mesh) || !ue3::IsA(mesh, gSkeletalComponent)) return;
        auto const original = gAllBodyBounds.ReadBool(mesh);
        if (!original) {
            if (!gBoundsWarned) log::Warn("body bounds: bConsiderAllBodiesForBounds unresolved for {}: no write", r.FullName(body.pawn));
            gBoundsWarned = true;
            return; // unresolved field: no raw offsets or writes
        }
        auto const found = std::find_if(gBoundsWrites.begin(), gBoundsWrites.end(), [&](auto const& w) {
            return w.mesh == mesh && w.name == r.NameOf(mesh) && w.outer == r.OuterOf(mesh);
        });
        if (found == gBoundsWrites.end()) {
            gBoundsWrites.push_back({mesh, r.OuterOf(mesh), r.NameOf(mesh), *original});
            log::Info("body bounds: pawn {}, mesh {}: bConsiderAllBodiesForBounds {} -> 1 (IK pose; independent of floor lock)",
                r.FullName(body.pawn), r.FullName(mesh), *original ? 1 : 0);
        }
        if (!*original) gAllBodyBounds.WriteBool(mesh, true); // preserves adjacent bits, journalled
    };
    protect(body.mesh);
    void const* padded[engine::body_bounds::kMaxMeshes] = {body.mesh};
    int paddedCount = 1;
    if (auto const components = gBodyComponents.ElementsOf(body.pawn)) {
        for (int i = 0; i < components->count; ++i) {
            auto* const mesh = *static_cast<ue3::Object**>(components->At(i));
            if (mesh != nullptr && ue3::runtime::IsAlive(mesh) && ue3::IsA(mesh, gSkeletalComponent) &&
                engine::skeleton::PoseParent(mesh) == body.mesh) {
                protect(mesh);
                if (paddedCount < engine::body_bounds::kMaxMeshes) padded[paddedCount++] = mesh;
            }
        }
    }
    // What hangs on the body's bones is culled by its own box: the gun in the hand (on Prop01 under the wrist), the holstered
    // guns, a prop in a hand. Held at the chest, right under the eye, the gun's tight box lay behind the culling camera and the
    // gun was not drawn until it was held further out (2026-11-23's report; gotchas/culling-camera-ahead-of-the-eye). They are
    // padded like the body. Only skeletal meshes (the hook is the skeletal component's UpdateBounds), and no field written on
    // them: bConsiderAllBodiesForBounds is the body's physics asset's question.
    auto const addPadded = [&](ue3::Object const* mesh) {
        if (mesh == nullptr || paddedCount >= engine::body_bounds::kMaxMeshes || !ue3::runtime::IsAlive(mesh) ||
            !ue3::IsA(mesh, gSkeletalComponent)) {
            return false;
        }
        for (int i = 0; i < paddedCount; ++i) {
            if (padded[i] == mesh) return false;
        }
        padded[paddedCount++] = mesh;
        return true;
    };
    bool const weaponPadded = gAttachedBounds && addPadded(weapon::HeldMesh());
    int attachedPadded = 0;
    if (gAttachedBounds) {
        for (engine::skeleton::Attached const& a : engine::skeleton::Attachments(body.mesh, engine::body_bounds::kMaxMeshes)) {
            if (addPadded(a.component)) ++attachedPadded;
        }
    }
    // The engine culls with the game's camera, and the eye is drawn behind it by the render-side view offset (the "view
    // back" framing and the lean, GPU matrices only): the body's boxes grow by that distance, so a body the eye can see is
    // never outside the culling frustum (engine/BodyBounds; research/69 "The culling camera is ahead of the eye").
    vr::host_view::State const view = vr::host_view::Latest();
    float pad = 0.0f;
    if (view.valid || view_anchor::GunBody()) {  // (a manned gun's view isn't a world view to the host, the offsets are its)
        pad = std::min(150.0f, std::sqrt(view.offsetForward * view.offsetForward + view.offsetRight * view.offsetRight +
                                         view.offsetUp * view.offsetUp) + 15.0f);
    }
    engine::body_bounds::Pad(padded, paddedCount, pad);
    int const extra = (weaponPadded ? 1 : 0) + attachedPadded;
    if (engine::body_bounds::Installed() && pad > 0.0f &&
        (std::fabs(pad - gBoundsPadLogged) > 20.0f || extra != gBoundsExtraLogged)) {
        log::Info("body bounds: the body's boxes are padded by {:.0f} units: the culling camera is that far from the eye "
                  "(the view offset {:.0f}/{:.0f}/{:.0f} forward/right/up), {} meshes ({} the held weapon's, {} more on its bones)",
            pad, view.offsetForward, view.offsetRight, view.offsetUp, paddedCount, weaponPadded ? 1 : 0, attachedPadded);
        gBoundsPadLogged = pad;
        gBoundsExtraLogged = extra;
    }
}

std::optional<Body> PlayerBody() {
    ue3::Object* pawn = player::BioPawn(player::Controller());
#if defined(MEVR_GAME_LE3)
    // A manned mounted gun with the body kept (research/le3-mounted-guns.md section 13): the controller's pawn is the gun, Shepard
    // its driver; his body is the player's as on foot.
    if (pawn == nullptr) pawn = mounted_gun::BodyPawn();
#endif
    ue3::Object* const mesh = player::Mesh(pawn);
    if (pawn == nullptr || mesh == nullptr || player::SkeletalMesh(mesh) == nullptr) {
        return std::nullopt;
    }
    return Body{pawn, mesh};
}

// On-foot gameplay: no conversation, cinematic, GUI or vehicle; or a game screen projected from the wrist (the bypass minigame,
// research/53 section 6): Shepard stands as on foot, the view held at his, and the omni-tool on his left forearm must meet the
// controller that projects the screen. A conversation shown in the world (research/59): the player stands in Shepard's place,
// the view held at his, the arms on the controllers. A held scene in which the player's head drives Shepard (a moment with the
// view with him, conversation_world::BodyAwayState::headDrives): his body is the player's as on foot.
bool OnFoot() {
    std::optional<std::uint8_t> const mode = player::GameMode(player::Controller());
    if (!mode) return false;
    if (*mode == kGameModeOnFoot || world_ui::WristScreenUp() || conversation_world::InWorld()) return true;
#if defined(MEVR_GAME_LE3)
    // A manned mounted gun with the body kept (research/le3-mounted-guns.md section 13): the player stands at its grips as on foot.
    if (view_anchor::GunBody() && mounted_gun::BodyPawn() != nullptr) return true;
#endif
    // A seat in a held scene (research/76 section 11): the player's upper body over the seat's frame, as on foot (the head drive
    // stands down while he sits, so without this the seated body was the animation's in a cinematic mode).
    conversation_world::BodyAwayState const away = conversation_world::BodyAway();
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    // A held moment on the sequels (game/SequelConversationWorld: BodyAway().on): his body goes with the player, as ME1's moments
    // (whose InWorld() above already covers them).
    if (away.on) return true;
#endif
    return away.headDrives || away.seatCapture || away.seatedBody;
}

bool MenuBodyEligible(Body const& body) {
#if defined(MEVR_GAME_LE3)
    if (!gOverlayMenu.eligible || !vr::host_view::Latest().valid || view_anchor::Held() ||
        world_ui::WristScreenUp() || player::GameMode(player::Controller()) != 0) return false;
    auto const floor = player::FloorLockSample();
    if (!floor.onFoot || !floor.pawn || floor.cover || !floor.cameraOwned) return false;
    // Audited LE3 fields/functions; a mode-0 authored custom action is not ordinary standing (the one admission read:
    // game/Player `MovementRefused`).
    namespace admit = player::admission;
    return player::MovementAdmitted(player::Controller(), body.pawn, admit::kNoAction | admit::kMoveInput | admit::kAlive);
#else
    (void)body;
    return false; // LE1/LE2 presentation behavior is unchanged by the LE3 candidate.
#endif
}

menu_body::Identity MenuBodyIdentity(Body const& body, ik::Affine const& transform) {
    menu_body::Identity identity;
    auto* pc = player::Controller();
    auto* asset = player::SkeletalMesh(body.mesh);
    auto& runtime = ue3::runtime::Get();
    for (auto* object : {pc, body.pawn, body.mesh, asset})
        if (!ue3::runtime::IsAlive(object)) return identity;
    auto const pov = player::CameraPov(player::Camera(pc));
    if (!pov) return identity;
    identity.objects = {reinterpret_cast<std::uintptr_t>(engine::World()), reinterpret_cast<std::uintptr_t>(pc),
        reinterpret_cast<std::uintptr_t>(body.pawn), reinterpret_cast<std::uintptr_t>(body.mesh),
        reinterpret_cast<std::uintptr_t>(asset), reinterpret_cast<std::uintptr_t>(runtime.ClassOf(pc)),
        reinterpret_cast<std::uintptr_t>(runtime.ClassOf(body.pawn)), reinterpret_cast<std::uintptr_t>(runtime.ClassOf(body.mesh))};
    identity.names = {runtime.NameOf(pc).Key(), runtime.NameOf(body.pawn).Key(),
        runtime.NameOf(body.mesh).Key(), runtime.NameOf(asset).Key()};
    identity.camera = {pov->location->x, pov->location->y, pov->location->z,
        static_cast<double>(pov->rotation->pitch), static_cast<double>(pov->rotation->yaw), static_cast<double>(pov->rotation->roll)};
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 4; ++column)
            identity.componentToWorld[static_cast<std::size_t>(row * 4 + column)] = transform.m[row][column];
    identity.epochKnown = gOverlayMenu.epochKnown;
    identity.floorLocked = vr::host_view::Latest().floorLocked;
    identity.sessions = gOverlayMenu.sessions;
    identity.recenters = gOverlayMenu.recenters;
    return identity;
}

std::string Format(engine::UnrealVector const& v) {
    return std::format("({:.1f}, {:.1f}, {:.1f})", v.x, v.y, v.z);
}

std::string ChainText(SkeletonInfo const& info, std::optional<ik::ArmChain> const& chain) {
    if (!chain) {
        return "not found";
    }
    auto const& names = info.bones.names;
    return std::format("{}({}) > {}({}) > {}({})", names[chain->upper], chain->upper, names[chain->fore], chain->fore,
        names[chain->hand], chain->hand);
}

// LE1's camera hangs off the bone named `Camera` (`God` for a sniper crouch mode), read from
// SpaceBases (research/18): if we moved it, the view would follow our writes (489ef51's loop).
// The writer never writes these (Request::keep). Once per skeleton, whether any subtree we write
// (the bottom spine joint's, the clavicles', the upper arms') contains one: it shouldn't, since
// they hang off the root, not the spine.
void LogCameraHooks(SkeletonInfo& info) {
    info.cameraHooks = ik::FindCameraHookBones(info.bones.names);
    auto const& names = info.bones.names;
    auto const& parents = info.bones.parents;
    if (info.cameraHooks.empty()) {
        log::Warn("arm IK: no Camera or God bone in this skeleton: the camera hook can't be guarded (research/18)");
        return;
    }
    std::vector<int> roots;
    std::string written;
    auto const add = [&](int bone, char const* what) {
        if (bone >= 0) {
            roots.push_back(bone);
            written += std::format("{}{} {}({})", written.empty() ? "" : ", ", what, names[bone], bone);
        }
    };
    if (info.torso && !info.torso->spine.empty()) {
        add(info.torso->spine.front(), "spine");
        add(info.torso->collars[kLeft], "clavicle");
        add(info.torso->collars[kRight], "clavicle");
    }
    for (auto const& arm : info.arms) {
        add(arm ? arm->upper : -1, "arm");
    }
    std::string hooks;
    for (int bone : info.cameraHooks) {
        int const parent = parents[bone];
        hooks += std::format("{}{}({}, parent {})", hooks.empty() ? "" : ", ", names[bone], bone,
            parent >= 0 ? std::format("{}({})", names[parent], parent) : std::string("none: the root"));
    }
    std::vector<int> const inside = ik::InSubtrees(parents, roots, info.cameraHooks);
    if (inside.empty()) {
        log::Info("arm IK: camera hook bones {}: outside every subtree we write ({}), so the view can't follow our "
                  "writes; the writer skips them anyway",
            hooks, written.empty() ? "none" : written);
    } else {
        std::string text;
        for (int bone : inside) {
            text += std::format("{}{}({})", text.empty() ? "" : ", ", names[bone], bone);
        }
        log::Warn("arm IK: camera hook bones {}: {} INSIDE a subtree we write ({}): the writer keeps them animated, but the "
                  "bones around them move (research/18)",
            hooks, text, written);
    }
}

// The asset's skeleton and arm chains, resolved once per asset (logged). Nullopt: unreadable.
SkeletonInfo const* Skeleton(ue3::Object* mesh) {
    ue3::Object const* const asset = player::SkeletalMesh(mesh);
    int const count = engine::skeleton::RefBoneCount(mesh);
    if (gSkeleton && gSkeleton->asset == asset && gSkeleton->boneCount == count) {
        // Same address and size; also the same arm bones (a level load can put another asset there).
        bool same = true;
        for (auto const& arm : gSkeleton->arms) {
            for (int bone : {arm ? arm->upper : -1, arm ? arm->fore : -1, arm ? arm->hand : -1}) {
                same = same && (bone < 0 || engine::skeleton::RefBoneKey(mesh, bone) == gSkeleton->bones.keys[bone]);
            }
        }
        if (same) {
            return &*gSkeleton;
        }
    }
    gSkeleton.reset();
    gLayout = {};
    gAnatomy = {};
    gAnatomyTried = {};
    auto bones = engine::skeleton::ReadRefSkeleton(mesh);
    if (!bones) {
        return nullptr;
    }
    SkeletonInfo info;
    info.asset = asset;
    info.boneCount = count;
    info.bones = std::move(*bones);
    for (int side : {kLeft, kRight}) {
        info.arms[side] = ik::FindArmChain(info.bones.names, info.bones.parents, side);
        info.legs[side] = ik::FindLegChain(info.bones.names, info.bones.parents, side);
    }
    for (int i = 0; i < count; ++i) {
        if (ik::IsHeadBone(info.bones.names[i])) {
            info.head = i;
            break;
        }
    }
    for (int i = 0; i < count; ++i) {
        if (_stricmp(info.bones.names[i].c_str(), "LHIK") == 0) {
            info.lhik = i;
            break;
        }
    }
    for (int side : {kLeft, kRight}) {
        std::string const prefix = side == kLeft ? "Left" : "Right";
        std::array<char const*, 3> const fingers{"MiddleFinger", "IndexFinger", "PinkFinger"};
        for (std::size_t f = 0; f < fingers.size(); ++f) {
            for (int i = 0; i < count; ++i) {
                if (info.bones.names[i] == prefix + fingers[f]) {
                    info.fingers[side][f] = i;
                    break;
                }
            }
        }
    }
    log::Info("arm IK: skeleton {} ({} bones): left arm {}; right arm {}; head {}; legs {} and {}", ue3::runtime::FullName(player::SkeletalMesh(mesh)), count,
        ChainText(info, info.arms[kLeft]), ChainText(info, info.arms[kRight]),
        info.head >= 0 ? std::format("{}({})", info.bones.names[info.head], info.head) : "not found", ChainText(info, info.legs[kLeft]),
        ChainText(info, info.legs[kRight]));
    if (!info.legs[kLeft] || !info.legs[kRight]) {
        std::string names;
        for (std::string const& name : info.bones.names) {
            names += names.empty() ? name : ", " + name;
        }
        log::Info("arm IK: no leg chain by name for the seated driver: the bones are {}", names);
    }
    // The eyes: a bone named just "eye" and a side (Eye_Left), not eyeBlink, underEye or lids.
    for (int i = 0; i < count; ++i) {
        std::vector<std::string> const tokens = ik::NameTokens(info.bones.names[i]);
        if (tokens.size() == 2 && tokens[0] == "eye") {
            int const side = tokens[1] == "left" || tokens[1] == "l" ? kLeft : tokens[1] == "right" || tokens[1] == "r" ? kRight : -1;
            if (side >= 0 && info.eyes[side] < 0) {
                info.eyes[side] = i;
            }
        }
    }
    if (info.arms[kLeft] && info.arms[kRight]) {
        info.torso = ik::FindTorsoChain(info.bones.names, info.bones.parents, *info.arms[kLeft], *info.arms[kRight]);
    }
    std::string spine;
    if (info.torso) {
        for (int bone : info.torso->spine) {
            spine += std::format("{}{}({})", spine.empty() ? "" : " > ", info.bones.names[bone], bone);
        }
    }
    auto const named = [&](int bone) {
        return bone >= 0 ? std::format("{}({})", info.bones.names[bone], bone) : std::string("none");
    };
    log::Info("arm IK: torso: spine {}; clavicles {} and {}; eyes {} and {}; off-hand IK goal {}",
        info.torso ? spine : std::string("not found"), named(info.torso ? info.torso->collars[kLeft] : -1),
        named(info.torso ? info.torso->collars[kRight] : -1), named(info.eyes[kLeft]), named(info.eyes[kRight]), named(info.lhik));
    LogCameraHooks(info);
    // The gun's bones (the gun in the left hand): Prop01 and what hangs on it.
    if (info.arms[kRight]) {
        int const boneCount = static_cast<int>(info.bones.parents.size());
        int const hand = info.arms[kRight]->hand;
        int root = -1;
        for (int bone = info.lhik; bone >= 0 && bone < boneCount && root < 0; bone = info.bones.parents[static_cast<std::size_t>(bone)]) {
            if (info.bones.parents[static_cast<std::size_t>(bone)] == hand) {
                root = bone;
            }
        }
        for (int i = 0; i < boneCount && root < 0; ++i) {
            if (_stricmp(info.bones.names[static_cast<std::size_t>(i)].c_str(), "Prop01") == 0 &&
                info.bones.parents[static_cast<std::size_t>(i)] == hand) {
                root = i;
            }
        }
        if (root >= 0) {
            info.gunBones.push_back(root);
            for (int i = root + 1; i < boneCount; ++i) {
                if (std::find(info.gunBones.begin(), info.gunBones.end(), info.bones.parents[static_cast<std::size_t>(i)]) !=
                    info.gunBones.end()) {
                    info.gunBones.push_back(i);
                }
            }
            if (info.gunBones.size() > static_cast<std::size_t>(engine::bone_pose::kMaxGunBones)) {
                info.gunBones.clear();
            }
        }
        log::Info("arm IK: the gun's bones for the left hand: {}", info.gunBones.empty()
                ? std::string("none found (the gun stays in the right hand)")
                : std::format("{} from {}", info.gunBones.size(), info.bones.names[static_cast<std::size_t>(info.gunBones.front())]));
    }
    {
        auto topo = std::make_shared<engine::bone_pose::SkeletonTopology>();
        topo->boneCount = info.boneCount;
        topo->parents = info.bones.parents;
        topo->keep.reserve(info.cameraHooks.size());
        topo->keepKeys.reserve(info.cameraHooks.size());
        topo->keepMask.assign(static_cast<std::size_t>(info.boneCount), 0);
        for (int bone : info.cameraHooks) {
            if (bone >= 0 && bone < info.boneCount) {
                topo->keep.push_back(bone);
                topo->keepKeys.push_back(info.bones.keys[static_cast<std::size_t>(bone)]);
                topo->keepMask[static_cast<std::size_t>(bone)] = 1;
            }
        }
        if (info.torso) {
            topo->torsoChain = *info.torso;
            topo->torsoKeys.reserve(topo->torsoChain.spine.size() + 2);
            for (int bone : topo->torsoChain.spine) {
                topo->torsoKeys.push_back(info.bones.keys[static_cast<std::size_t>(bone)]);
            }
            for (int bone : topo->torsoChain.collars) {
                topo->torsoKeys.push_back(bone >= 0 ? info.bones.keys[static_cast<std::size_t>(bone)] : 0);
            }
        }
        info.topology = std::move(topo);
    }
    gSkeleton = std::move(info);
    return &*gSkeleton;
}

// Our reading of SpaceBases against the engine's GetBoneLocation (component and world space),
// for the head and both hands. Once per mesh, before the first write.
LayoutCheck CheckLayout(ue3::Object* mesh, SkeletonInfo const& info) {
    using engine::skeleton::Space;
    std::vector<int> bones;
    if (info.head >= 0) {
        bones.push_back(info.head);
    }
    for (auto const& arm : info.arms) {
        if (arm) {
            bones.push_back(arm->hand);
        }
    }
    bool ok = !bones.empty();
    for (int bone : bones) {
        for (Space space : {Space::Component, Space::World}) {
            auto const ours = engine::skeleton::BoneLocation(mesh, bone, space);
            auto const native = engine::skeleton::NativeBoneLocation(mesh, info.bones.keys[bone], space);
            double const error = ours && native ? std::hypot(ours->x - native->x, ours->y - native->y, ours->z - native->z) : -1.0;
            bool const match = error >= 0.0 && error <= kLayoutTolerance;
            log::Info("arm IK: layout check {} {}: SpaceBases {} vs GetBoneLocation {}: {}", info.bones.names[bone],
                space == Space::World ? "world" : "component", ours ? Format(*ours) : "none", native ? Format(*native) : "none",
                match ? "match" : "MISMATCH");
            ok = ok && match;
        }
    }
    log::Info("arm IK: bone layout {} for {}", ok ? "verified" : "NOT verified: no writes", ue3::runtime::FullName(mesh));
    LayoutCheck check{mesh, info.asset, ok, {}};
    // Segment lengths from the animated pose: a wrong chain shows up here.
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(mesh);
    for (int side : {kLeft, kRight}) {
        auto const& chain = info.arms[side];
        if (!chain || !ok) {
            continue;
        }
        auto const at = [&](int bone) { return engine::skeleton::ToTransform(pose[bone]).translation; };
        double const upper = ik::Length(at(chain->fore) - at(chain->upper));
        double const lower = ik::Length(at(chain->hand) - at(chain->fore));
        bool const plausible = upper >= kMinSegment && upper <= kMaxSegment && lower >= kMinSegment && lower <= kMaxSegment &&
            upper <= lower * kMaxSegmentRatio && lower <= upper * kMaxSegmentRatio;
        check.arms[side] = plausible;
        check.lengths[side] = upper + lower;
        log::Info("arm IK: {} arm upper {:.1f}, forearm {:.1f} units: {}", kSideNames[side], upper, lower,
            plausible ? "plausible" : "IMPLAUSIBLE, not driven");
    }
    return check;
}

// The body's axes in component space, from the pawn's facing.
std::optional<ik::BodyFrame> BodyAxes(ue3::Object const* pawn, ik::Affine const& worldToComponent) {
    std::optional<ue3::Rotator> const rotation = player::Rotation(pawn);
    if (!rotation) {
        return std::nullopt;
    }
    double const yaw = rotation->yaw * std::numbers::pi / 32768.0;
    ik::Vec3 const forwardWorld{std::cos(yaw), std::sin(yaw), 0.0};
    ik::Vec3 const rightWorld{-std::sin(yaw), std::cos(yaw), 0.0};
    ik::Vec3 const upWorld{0.0, 0.0, 1.0};
    ik::BodyFrame frame;
    frame.up = ik::Normalize(ik::TransformDirection(worldToComponent, upWorld));
    ik::Vec3 forward = ik::TransformDirection(worldToComponent, forwardWorld);
    forward = forward - frame.up * ik::Dot(forward, frame.up);
    ik::Vec3 right = ik::TransformDirection(worldToComponent, rightWorld);
    right = right - frame.up * ik::Dot(right, frame.up);
    if (ik::Length(forward) < 1e-6 || ik::Length(right) < 1e-6) {
        return std::nullopt;
    }
    frame.forward = ik::Normalize(forward);
    right = right - frame.forward * ik::Dot(right, frame.forward);
    frame.right = ik::Normalize(right);
    return frame;
}

void Stop(std::string status) {
    gMenuBody.Clear();
    gBodyTrackingSpace.reset();
    gFirstPersonMs = 0;
    gGunAimed = gGunAimedAndWritten = false;
    gSource = hand_targets::Source::None;
    hand_targets::ResetTracking();
    engine::bone_pose::Clear();
    body_follow::Reset();
    fingers::Stop("arm IK isn't driving");
    body_base::Idle();
    gSupportRequested = false;
    gLastBodyScale = {};  // nothing is written now: the pose is the animation's, unscaled
    gStatus = std::move(status);
}

// The AnimTree's own off-hand IK, the SkelControlLimb named `LeftArm` (research/18): found by
// name once per AnimTree, then followed by address (the lists are walked each time, so a control
// that went away is never read).
// Through our reflection layer (research/34): SkelControlBase.ControlStrength +0xA8 and StrengthTarget +0xB4
// as research/18 read them, checked by engine/ReflectCheck.
constexpr int kMaxControlsPerList = 32;
ue3::ClassRef gAnimTree{"Engine.AnimTree", ue3::kEveryGame};
ue3::FieldRef gAnimations{"Engine.SkeletalMeshComponent", "Animations", ue3::kEveryGame};
ue3::FieldRef gSkelControlLists{"Engine.AnimTree", "SkelControlLists", ue3::kEveryGame};
ue3::FieldRef gControlHead{gSkelControlLists, "ControlHead"};
ue3::FieldRef gNextControl{"Engine.SkelControlBase", "NextControl", ue3::kEveryGame};
ue3::FieldRef gControlName{"Engine.SkelControlBase", "ControlName", ue3::kEveryGame};
ue3::FieldRef gControlStrength{"Engine.SkelControlBase", "ControlStrength", ue3::kEveryGame};
ue3::FieldRef gStrengthTarget{"Engine.SkelControlBase", "StrengthTarget", ue3::kEveryGame};
ue3::FieldRef gStrengthFromAnimNode{"Engine.SkelControlBase", "bSetStrengthFromAnimNode", ue3::kEveryGame};
ue3::Object const* gIkTree = nullptr;
ue3::Object const* gIkControl = nullptr;
bool gIkSearched = false;

ue3::Object* FindControl(ue3::Object* tree, ue3::Object const* address, char const* name) {
    auto const lists = gSkelControlLists.ElementsOf(tree);
    if (!lists) {
        return nullptr;
    }
    for (std::int32_t i = 0; i < lists->count; ++i) {
        int depth = 0;
        for (ue3::Object* control = gControlHead.Read<ue3::Object*>(lists->At(i)).value_or(nullptr);
             control != nullptr && depth < kMaxControlsPerList;
             control = gNextControl.Read<ue3::Object*>(control).value_or(nullptr), ++depth) {
            if (address != nullptr ? control == address
                                   : ue3::runtime::NameText(gControlName.Read<ue3::Name>(control).value_or(ue3::Name{})) == name) {
                return control;
            }
        }
    }
    return nullptr;
}

std::optional<support_grip::NativeIkSample> NativeLeftArmIk(ue3::Object* mesh) {
    ue3::Object* const tree = gAnimations.Read<ue3::Object*>(mesh).value_or(nullptr);
    if (tree == nullptr || !ue3::IsA(tree, gAnimTree)) {
        return std::nullopt;
    }
    if (tree != gIkTree) {
        gIkTree = tree;
        gIkControl = nullptr;
        gIkSearched = false;
    }
    ue3::Object* control = nullptr;
    if (gIkControl != nullptr) {
        control = FindControl(tree, gIkControl, nullptr);
        gIkSearched = gIkSearched && control != nullptr;  // it went away: look it up by name again
    }
    if (control == nullptr && !gIkSearched) {
        control = FindControl(tree, nullptr, "LeftArm");  // once per tree, unless it goes away
        gIkSearched = true;
    }
    gIkControl = control;
    if (control == nullptr) {
        return std::nullopt;
    }
    std::optional<float> const strength = gControlStrength.Read<float>(control);
    std::optional<float> const target = gStrengthTarget.Read<float>(control);
    std::optional<bool> const fromAnimNode = gStrengthFromAnimNode.ReadBool(control);
    if (!strength || !target || !fromAnimNode) {
        return std::nullopt;
    }
    return support_grip::NativeIkSample{*strength, *target, *fromAnimNode};
}

// The two-handed grip (game/support_grip): this tick's foregrip candidates, all in the right hand
// bone's axes, and, once a foregrip has settled and the left controller is followed, the writer's
// support request. LHIK hangs below the right hand (Prop01), so our write carries it rigidly: its
// place in the hand's axes is the animation's either way.
bool RequestSupport(ue3::Object* mesh, SkeletonInfo const& info, std::span<engine::skeleton::BoneAtom const> pose,
    weapon::Grip const& grip, ik::Vec3 const& up, hand_targets::Targets const& targets, engine::bone_pose::Request& request,
    bool gunInLeft) {
    int const right = info.arms[kRight]->hand;
    int const count = static_cast<int>(pose.size());
    if (right < 0 || right >= count) {
        return false;
    }
    // The gun in the left hand (research/89): the request's arms are Shepard's, the gun on his left one; the gun hangs on the
    // right hand the writer carried it with (MirroredGunHand), his own right hand being the free one.
    int const gunArm = gunInLeft ? kLeft : kRight;
    int const offArm = gunInLeft ? kRight : kLeft;
    support_grip::Candidates c;
    c.gun = weapon::Key();
    c.barrel = grip.barrel;
    c.muzzle = grip.muzzle;
    c.up = up;
    c.socket = weapon::OffHandSocketInHand();
    ik::Transform hand = engine::skeleton::ToTransform(pose[right]);
    if (gunInLeft) {
        auto const carried = engine::bone_pose::MirroredGunHand(mesh);
        if (!carried) {
            return false;  // not written in the left hand yet: the right hand isn't where the gun is
        }
        hand = *carried;
    }
    if (info.lhik >= 0 && info.lhik < count) {
        c.lhik = ik::Relative(engine::skeleton::ToTransform(pose[info.lhik]), hand).translation;
    }
    if (auto const animated = engine::bone_pose::AnimatedHands()) {
        c.animatedLeft = ik::Relative(animated->left, animated->right);
    }
    c.nativeIk = NativeLeftArmIk(mesh);
    support_grip::Measure(c);
    auto const foregrip = support_grip::Current();
    if (!foregrip || !targets.hands[kLeft].valid || request.arms[offArm].target != engine::bone_pose::Target::Component ||
        !request.arms[gunArm].hasRotation) {
        return false;
    }
    engine::bone_pose::Support& s = request.support;
    s.enabled = true;
    s.foregrip.translation = foregrip->position;
    s.foregrip.rotation = foregrip->rotation;
    s.foregrip.scale = 1.0;
    s.hasRotation = foregrip->hasRotation;
    s.twoHandAim = foregrip->twoHandAim;
    s.blend = support_grip::Blend();
    double const reach = request.arms[offArm].reachScale;
    s.unitsPerMeter = targets.body.unitsPerMeter * (std::isfinite(reach) && reach > 0.0 ? reach : 1.0);
    // The grab zone: a capsule along the gun, not just a point at the foregrip (support_grip::Zone).
    support_grip::Zone const zone = support_grip::CurrentZone();
    s.hasGun = zone.capsule;
    s.barrel = grip.barrel;
    s.muzzle = grip.muzzle;
    s.hasUp = true;  // the gun's top (its roll in the hand): the vent's receiver zone is measured in that frame
    s.up = up;
    s.frontMeters = zone.frontMeters;
    s.pastMeters = zone.pastMeters;
    s.hold = support_grip::HoldSerial();
    return true;
}

// ---- The guided calibration (game/body_calibration, research/25) -------------------------------------------
namespace cal = vr::calibration;

// The calibrated sight line moves the gun at most this far (tracking meters) to put its sight on it.
constexpr double kMaxStanceShiftMeters = 0.20;
// The body down to the head (TorsoGoal::crouchMaxDrop): this much deeper than the player's own head went down, for the
// skeleton's own differences from the neck model (research/29 "A run never lowers the body").
constexpr double kCrouchDropMarginMeters = 0.02;
std::string gLoggedStance;  // once per gun and stance: how far the sight line moved the gun

double ComponentScale(ik::Affine const& worldToComponent) {
    double const s = ik::Length(ik::TransformDirection(worldToComponent, {1.0, 0.0, 0.0}));
    return std::isfinite(s) && s > 1e-6 ? s : 1.0;
}

// The move (component units) that puts the held gun's own sight, as it will be drawn (the right wrist at `wrist`,
// the hand bone at `handRotation`), on the calibrated sight line from the grip: where the player's eye looked
// when aiming the orb. Nullopt without a sight place.
std::optional<ik::Vec3> StanceShift(weapon::Grip const& grip, ik::Vec3 const& upInHand, ik::Vec3 const& wrist, ik::Quat const& handRotation,
    XrPosef const& gripPose, cal::Stance const& stance, hand_targets::Targets const& targets, ik::Affine const& worldToComponent) {
    auto const sight = sights::SightInHand(grip, upInHand);
    if (!sight) {
        return std::nullopt;
    }
    ik::Vec3 const at = wrist + ik::Rotate(handRotation, *sight);
    cal::Line const line = cal::SightLine(gripPose, stance);
    XrVector3f const ahead{line.point.x + line.direction.x, line.point.y + line.direction.y, line.point.z + line.direction.z};
    engine::UnrealVector const a = engine::ToWorld(targets.body, line.point);
    engine::UnrealVector const b = engine::ToWorld(targets.body, ahead);
    ik::Vec3 const p = ik::TransformPoint(worldToComponent, {a.x, a.y, a.z});
    ik::Vec3 const d = ik::Normalize(ik::TransformPoint(worldToComponent, {b.x, b.y, b.z}) - p);
    ik::Vec3 const delta = p - at;
    ik::Vec3 shift = delta - d * ik::Dot(delta, d);
    double const perMeter = targets.body.unitsPerMeter * ComponentScale(worldToComponent);
    double const max = kMaxStanceShiftMeters * perMeter;
    double const length = ik::Length(shift);
    if (!std::isfinite(length)) {
        return std::nullopt;
    }
    if (length > max) {
        shift = shift * (max / length);
    }
    // Which hold: a long gun in one hand takes the pistol's, eased onto the rifle's as the left hand takes it (body_calibration::
    // CalibratedStanceFor). Once per gun and hold, not per tick of the 0.1 s blend between them.
    double const blend = support_grip::Blend();
    bool const pistol = weapon::Type() == weapon::RangedType::Pistol;
    if (!pistol && blend > 0.0 && blend < 1.0) {
        return shift;  // between the holds: logged once settled
    }
    char const* const hold = pistol ? "pistol" : blend <= 0.0 ? "long gun in one hand" : "long gun in both hands";
    std::string const key = std::format("{}/{}/{}", static_cast<unsigned long long>(weapon::Key()), hold, cal::FormatRotation(stance.trim));
    if (key != gLoggedStance) {
        gLoggedStance = key;
        // In the gun's own axes, for the log: up and right of the sight as drawn.
        ik::Vec3 const barrel = ik::Normalize(ik::Rotate(handRotation, grip.barrel), {1.0, 0.0, 0.0});
        ik::Vec3 const top = ik::Rotate(handRotation, upInHand);
        ik::Vec3 const up = ik::Normalize(top - barrel * ik::Dot(top, barrel), {0.0, 0.0, 1.0});
        ik::Vec3 const right = ik::Cross(up, barrel);
        log::Info("calibration: the held gun follows the calibrated stance ({}): its sight moves {:.1f} cm {} and {:.1f} cm {} onto your "
                  "sight line ({:.1f} cm{})",
            hold, std::abs(ik::Dot(shift, up)) / perMeter * 100.0,
            ik::Dot(shift, up) >= 0.0 ? "up" : "down", std::abs(ik::Dot(shift, right)) / perMeter * 100.0,
            ik::Dot(shift, right) >= 0.0 ? "right" : "left", ik::Length(shift) / perMeter * 100.0,
            length > max ? ", capped" : "");
    }
    return shift;
}

// Two-hand aim's line (the owner, 2026-12-24; research/133): from the gun hand's controller to the off hand's, and the barrel
// turned onto it; calibrated, the player's own line between the grips from the rifle stance instead of the barrel (and the left
// hand's rotation on the gun when the animation offers none). The grips themselves, not Shepard's wrists: those sit behind each
// fist, so they turn with the controllers and lie elsewhere than where the calibration measured. The gun hand's grip is where
// hand_targets put it (the shouldered stock's pull in it).
void SupportLine(engine::bone_pose::Request& request, weapon::Grip const& heldGrip, hand_targets::Targets const& targets,
    vr::controllers::State const& controllers, ik::Affine const& worldToComponent, ik::Quat const& componentRotation, int gunArm) {
    if (!controllers.active || !controllers.right.gripValid || !controllers.left.gripValid) {
        return;
    }
    auto const component = [&](XrVector3f const& p) {
        engine::UnrealVector const w = engine::ToWorld(targets.body, p);
        return ik::TransformPoint(worldToComponent, {w.x, w.y, w.z});
    };
    XrPosef const& right = controllers.right.grip;
    XrVector3f const rear = support_grip::StockGrip(targets.head, right.position);
    XrVector3f const front = controllers.left.grip.position;
    ik::Quat const gunHand = request.arms[gunArm].rotation;
    ik::Quat const toHand = ik::Conjugate(gunHand);
    engine::bone_pose::Support& s = request.support;
    s.hasLine = true;
    s.lineMeters = std::hypot(front.x - rear.x, front.y - rear.y, front.z - rear.z);
    s.line = ik::Rotate(toHand, component(front) - component(rear));
    s.lineAxis = heldGrip.barrel;
    auto const stance = body_calibration::TwoHanded();
    if (!stance || weapon::Type() == weapon::RangedType::Pistol) {
        return;
    }
    XrQuaternionf const gun = cal::GunOrientation(right.orientation, *stance);
    XrVector3f const offset = cal::Rotate(gun, stance->foregrip);
    if (!(std::hypot(offset.x, offset.y, offset.z) > s.minSpanMeters)) {
        return;
    }
    s.lineAxis = ik::Rotate(toHand,
        component({right.position.x + offset.x, right.position.y + offset.y, right.position.z + offset.z}) - component(right.position));
    s.calibrated = true;
    if (!s.hasRotation && gAnatomy[kLeft]) {
        XrQuaternionf const left = cal::Normalize(cal::Multiply(gun, stance->leftTrim));
        ik::Quat const grip = ik::Normalize(ik::Conjugate(componentRotation) * hand_targets::WorldRotation(targets.body, left));
        ik::Quat const hand = ik::HandFromGrip(grip, hand_calibration::Trim(kLeft), *gAnatomy[kLeft]);
        s.foregrip.rotation = ik::Normalize(toHand * hand);
        s.hasRotation = true;
    }
}

void LogStatusChange() {
    if (gStatus != gLastLoggedStatus) {
        log::Info("arm IK: {}", gStatus);
        gLastLoggedStatus = gStatus;
    }
}

// First person, every few seconds: where Halcyon's camera sits relative to Shepard's head bone, in
// the view's own axes (the headset's yaw, world up), and the MELEVR.ini camera offsets that would
// cancel it. Halcyon's first-person camera sat about 44 units from his eyes (2026-10-08), so the
// player stood in front of Shepard's shoulders. Stand where you recentered for a clean reading.
std::uint64_t gNextCameraLogMs = 0;
void LogCameraOffset(hand_targets::Targets const& targets) {
    std::uint64_t const now = GetTickCount64();
    if (targets.anchor != hand_targets::Anchor::View || targets.viewToHeadBone < 0.0 || now < gNextCameraLogMs) {
        return;
    }
    gNextCameraLogMs = now + 5000;
    XrVector3f const& h = targets.head.position;
    XrQuaternionf const& q = targets.head.orientation;
    // The headset's forward (-Z), flattened, into the world.
    double const fx = -2.0 * (q.x * q.z + q.w * q.y), fz = -(1.0 - 2.0 * (q.x * q.x + q.y * q.y));
    double const flat = std::hypot(fx, fz);
    if (!(flat > 1e-6)) {
        return;
    }
    XrVector3f const ahead{h.x + static_cast<float>(fx / flat), h.y, h.z + static_cast<float>(fz / flat)};
    engine::UnrealVector const a = engine::ToWorld(targets.body, h);
    engine::UnrealVector const b = engine::ToWorld(targets.body, ahead);
    ik::Vec3 const up{0.0, 0.0, 1.0};
    ik::Vec3 const forward = ik::Normalize(ik::Vec3{b.x - a.x, b.y - a.y, 0.0});
    ik::Vec3 const right = ik::Cross(up, forward);
    ik::Vec3 const d{targets.viewFromHeadBone.x, targets.viewFromHeadBone.y, targets.viewFromHeadBone.z};
    double const f = ik::Dot(d, forward), r = ik::Dot(d, right), u = ik::Dot(d, up);
    // The same at the recenter point (the view without the player's own lean), for the menu.
    engine::UnrealVector const origin = engine::OriginWorld(targets.body);
    ik::Vec3 const n{origin.x - a.x + d.x, origin.y - a.y + d.y, origin.z - a.z + d.z};
    hand_calibration::PublishCameraOffset(ik::Dot(n, forward), ik::Dot(n, right), ik::Dot(n, up));
    // Halcyon's camera offsets are metres at 50 units each (kMetersToUU); flatScreenDistance + is back.
    log::Info("arm IK: first person camera vs Shepard's head bone: forward {:.1f}, right {:.1f}, up {:.1f} units "
              "(headset {:.2f}/{:.2f}/{:.2f} m from the recenter point); to cancel: flatScreenDistance = {:.3f}, "
              "cameraOffsetRight = {:.3f}, cameraOffsetUp = {:.3f} (plus the current values)",
        f, r, u, h.x, h.y, h.z, f / 50.0, -r / 50.0, -u / 50.0);
}

void LogAnchor(hand_targets::Targets const& targets) {
    if (targets.anchor == gLoggedAnchor && std::abs(targets.body.unitsPerMeter - gLoggedScale) < 1e-6) {
        return;
    }
    gLoggedAnchor = targets.anchor;
    gLoggedScale = targets.body.unitsPerMeter;
    // With the view's height the player's own (the floor lock, a crouch on foot), only the horizontal distance decides
    // (ik::FirstPersonAnchor, research/29 "The crouch that went third person").
    log::Info("arm IK: body anchor: {}, view {} from Shepard's animated head bone{}, {:.1f} units per meter",
        hand_targets::Name(targets.anchor),
        targets.viewToHeadBone >= 0.0 ? std::format("{:.0f} units", targets.viewToHeadBone) : std::string("(no head bone)"),
        targets.viewHeightIsPlayers && targets.anchorGap >= 0.0
            ? std::format(" ({:.0f} across: the view's height is your own head's, so only the horizontal distance counts)", targets.anchorGap)
            : std::string(),
        targets.body.unitsPerMeter);
}

// The Mako's seated driver (research/47 "Shepard in the seat"): game/cockpit_probe shows the driver and puts its hips on the
// chair; here the legs reach the heels with the knees toward the layout's knees, and the hands go where the controllers are,
// on a held control's grip. The torso keeps the animation's.
std::uint64_t gSeatReachLogMs = 0;
// Where a closed fist's middle sits in the hand, and the wrist that puts it on a handle: core/ik/HandleHold, one mechanism for the
// Mako's controls, the controller's own handle on foot and ME3's mounted guns' grips (research/le3-mounted-guns.md section 14).
namespace handle_hold = ik::handle_hold;
// On foot, each empty hand's placement as last logged: 1 the handle in the fist ([Hands] fistOnGrip), 0 the old wrist, -1 neither.
std::array<int, 2> gFistLogged{-1, -1};
constexpr float kHeldIndexCurl = 0.5f;  // a held handle's index: at least this much of the trigger's curl

void DriveSeated(vehicle_seat::Seat const& seat, bool poseHands = true) {
    ue3::Object* const mesh = seat.mesh;
    if (player::SkeletalMesh(mesh) == nullptr || engine::skeleton::PoseParent(mesh) != nullptr) {
        return Stop("seated: the driver's mesh isn't usable");
    }
    SkeletonInfo const* const info = Skeleton(mesh);
    if (info == nullptr) {
        return Stop("seated: skeleton unreadable");
    }
    if (static_cast<int>(engine::skeleton::SpaceBases(mesh).size()) != info->boneCount) {
        return Stop("seated: pose not computed yet");
    }
    if (gLayout.mesh != mesh || gLayout.asset != info->asset) {
        gLayout = CheckLayout(mesh, *info);
    }
    if (!gLayout.passed) {
        return Stop("seated: bone layout not verified (see the layout check lines)");
    }
    ik::Affine const componentToWorld = engine::skeleton::LocalToWorld(mesh);
    auto const worldToComponent = ik::InverseAffine(componentToWorld);
    auto const frame = worldToComponent ? BodyAxes(seat.driver, *worldToComponent) : std::nullopt;
    auto const componentRotation = ik::RotationOf(componentToWorld);
    if (!frame || !componentRotation) {
        return Stop("seated: component transform unusable");
    }
    std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(mesh);
    auto const toComponent = [&](engine::UnrealVector const& v) { return ik::TransformPoint(*worldToComponent, {v.x, v.y, v.z}); };
    std::optional<ik::Vec3> hips, head;
    // The hips' midpoint as animated: the placement puts it on the H-point.
    if (info->legs[kLeft] && info->legs[kRight]) {
        ik::Vec3 const left = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(info->legs[kLeft]->upper)]).translation;
        ik::Vec3 const right = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(info->legs[kRight]->upper)]).translation;
        if (info->head >= 0 && info->head < static_cast<int>(pose.size())) {
            head = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(info->head)]).translation;
        }
        hips = (left + right) * 0.5;
        vehicle_seat::NotePose(seat, mesh, *hips, head, true);
    }
    engine::bone_pose::Request request;
    request.mesh = mesh;
    request.boneCount = info->boneCount;
    request.topology = info->topology;
    request.body = *frame;
    request.head = info->head;
    request.maxStretch = hand_calibration::ArmStretch();
    std::string driven;
    ik::Vec3 const up = frame->up;
    for (int side : {kLeft, kRight}) {
        auto const& chain = info->legs[side];
        if (!chain) {
            continue;
        }
        engine::bone_pose::Leg& leg = request.legs[side];
        leg.enabled = true;
        leg.chain = *chain;
        leg.keys[0] = info->bones.keys[chain->upper];
        leg.keys[1] = info->bones.keys[chain->fore];
        leg.keys[2] = info->bones.keys[chain->hand];
        double const ankleUnits = vehicle_seat::kAnkleAboveHeelM * engine::kUnitsPerMeter;
        leg.ankle = seat.fixedAnkle[side] ? toComponent(*seat.fixedAnkle[side]) : toComponent(seat.heel[side]) + up * ankleUnits;
        leg.knee = toComponent(seat.knee[side]);
    }
    if (request.legs[kLeft].enabled || request.legs[kRight].enabled) {
        driven = "legs seated";
    }
    // The hands: the view's frame (the controllers where the player sees them), a held control's grip instead of the controller.
    hand_targets::Targets const targets = poseHands
        ? hand_targets::Current(std::nullopt, true, false, false, seat.tracking) : hand_targets::Targets{};
    vr::controllers::State const controllers = vr::controllers::Latest();
    gSource = targets.source;
    if (targets.source == hand_targets::Source::Controllers) {
        for (int side : {kLeft, kRight}) {
            int const role = seat.skycar ? vr::handedness::RoleOfBody(side, controllers.gunInLeft) : side;
            hand_targets::Hand const& hand = targets.hands[role];
            auto const& chain = info->arms[side];
            if (!hand.valid || !chain || !gLayout.arms[side]) {
                continue;
            }
            engine::bone_pose::Arm& arm = request.arms[side];
            arm.chain = *chain;
            arm.keys[0] = info->bones.keys[chain->upper];
            arm.keys[1] = info->bones.keys[chain->fore];
            arm.keys[2] = info->bones.keys[chain->hand];
            arm.target = engine::bone_pose::Target::Component;
            engine::UnrealVector wrist = hand.position;
            vr::controllers::Hand const& tracked = role == kLeft ? controllers.left : controllers.right;
            ik::Quat handRotation = hand.rotation;
            ik::Quat trim = hand_calibration::Trim(side);
            if (seat.held[side] && tracked.gripValid) {
                // The wrist where it sits behind the controller's grip, moved with the grip onto the control's; with the handle's
                // axis, the hand turned onto it about the grip as on a pistol grip (the knuckles along the bar or the stick, the
                // thumb side up it, however the controller is held).
                engine::UnrealVector const grip = engine::ToWorld(targets.body, tracked.grip.position);
                ik::Vec3 offset{wrist.x - grip.x, wrist.y - grip.y, wrist.z - grip.z};
                if (seat.haveAxes && hand.hasRotation) {
                    engine::UnrealVector const& a = seat.axis[side];
                    // The hand as it would be drawn (the controller's grip with this hand's trim) is what goes onto the handle.
                    ik::Quat const drawn = ik::Normalize(hand.rotation * trim);
                    const ik::Vec3 thumb{a.x, a.y, a.z};
                    if (seat.wheelForward) {
                        // Use the grip's thumb direction as the wheel turns, even when a controller rolls over during a grab.
                        auto const& f = *seat.wheelForward;
                        const ik::Vec3 forward{f.x, f.y, f.z};
                        const auto fingers = ik::Normalize(forward - thumb * ik::Dot(forward, thumb));
                        handRotation = ik::FromAxes(fingers, ik::Cross(thumb, fingers), thumb);
                    } else {
                        handRotation = ik::AlignGripToAxis(drawn, thumb);
                    }
                    offset = ik::Rotate(handRotation * ik::Conjugate(drawn), offset);
                    trim = ik::Quat{};
                }
                wrist = {seat.grip[side].x + offset.x, seat.grip[side].y + offset.y, seat.grip[side].z + offset.z};
            }
            arm.wrist = toComponent(wrist);
            if (std::uint64_t const nowMs = GetTickCount64(); side == kRight && nowMs - gSeatReachLogMs > 10000) {
                // Whether each hand can reach its target from the animated shoulder (the seated pose's reach; research/47).
                gSeatReachLogMs = nowMs;
                std::string line;
                for (int s2 : {kLeft, kRight}) {
                    engine::bone_pose::Arm const& a2 = request.arms[s2];
                    if (!info->arms[s2]) {
                        continue;
                    }
                    auto const& c = *info->arms[s2];
                    ik::Vec3 const shoulder = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(c.upper)]).translation;
                    ik::Vec3 const elbow = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(c.fore)]).translation;
                    ik::Vec3 const hand2 = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(c.hand)]).translation;
                    double const reach = ik::Length(elbow - shoulder) + ik::Length(hand2 - elbow);
                    double const want = ik::Length(a2.wrist - shoulder);
                    line += std::format("{}{}: target {:.2f} m from the shoulder, reach {:.2f}{}", line.empty() ? "" : "; ", kSideNames[s2],
                        want / engine::kUnitsPerMeter, reach / engine::kUnitsPerMeter, seat.held[s2] ? " (held)" : "");
                    // As drawn last frame: the palm's centre (the hand bone and the middle finger's base) from the handle's grip,
                    // and where the fingers and the thumb side point, along the body's forward, right, up (cm; unit).
                    int const middle = info->fingers[s2][0];
                    if (middle >= 0 && middle < static_cast<int>(pose.size())) {
                        ik::Transform const handBone = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(c.hand)]);
                        ik::Vec3 const knuckle = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(middle)]).translation;
                        ik::Vec3 const palm = (handBone.translation + knuckle) * 0.5;
                        ik::Vec3 const off = palm - toComponent(seat.grip[s2]);
                        ik::Vec3 const fingersDir = ik::Normalize(knuckle - handBone.translation);
                        auto const along = [&](ik::Vec3 v, double scale) {
                            return std::format("({:+.1f} {:+.1f} {:+.1f})", ik::Dot(v, frame->forward) * scale, ik::Dot(v, frame->right) * scale,
                                ik::Dot(v, frame->up) * scale);
                        };
                        line += std::format(", palm {} cm from the grip, fingers {}", along(off, 100.0 / engine::kUnitsPerMeter), along(fingersDir, 1.0));
                    }
                }
                if (info->head >= 0 && info->head < static_cast<int>(pose.size())) {
                    ik::Vec3 const headBone = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(info->head)]).translation;
                    ik::Vec3 const d = headBone - toComponent(seat.eye);
                    line += std::format("; the head bone ({:+.1f} {:+.1f} {:+.1f}) cm from the cockpit's eye (forward, right, up)",
                        ik::Dot(d, frame->forward) * 100.0 / engine::kUnitsPerMeter, ik::Dot(d, frame->right) * 100.0 / engine::kUnitsPerMeter,
                        ik::Dot(d, frame->up) * 100.0 / engine::kUnitsPerMeter);
                }
                log::Info("arm ik: seated reach: {}", line);
            }
            if (!gAnatomyTried[side]) {
                gAnatomyTried[side] = true;
                gAnatomy[side] = HandAnatomy(*info, pose, side, chain->hand);
            }
            if (hand.hasRotation && gAnatomy[side]) {
                ik::Quat const grip = ik::Normalize(ik::Conjugate(*componentRotation) * handRotation);
                arm.hasRotation = true;
                arm.rotation = ik::HandFromGrip(grip, trim, *gAnatomy[side]);
                if (seat.held[side] && seat.haveAxes) {
                    // On a handle the hand goes by its own shape: the fist's middle (the closed fingers' tube: most of the way
                    // to the middle knuckle, toward the palm) on the handle's grip, not the wrist where it sits behind a
                    // controller (which put the palm 5-8 cm past the handle, research/47 "The hands on the handles").
                    int const middle = info->fingers[side][0];
                    std::optional<ik::Vec3> const palm = fingers::PalmNormal(info->asset, side);
                    if (middle >= 0 && middle < static_cast<int>(pose.size()) && palm) {
                        ik::Transform const handBone = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(chain->hand)]);
                        ik::Vec3 const knuckle = ik::Rotate(ik::Conjugate(handBone.rotation),
                            engine::skeleton::ToTransform(pose[static_cast<std::size_t>(middle)]).translation - handBone.translation);
                        arm.wrist = handle_hold::WristForFist(toComponent(seat.grip[side]), arm.rotation, handle_hold::FistInHand(knuckle, *palm));
                    }
                }
                if (seat.held[side] && seat.holdWeight[side] < 1.0) {
                    ik::Quat const freeGrip = ik::Normalize(ik::Conjugate(*componentRotation) * hand.rotation);
                    auto const freeRotation = ik::HandFromGrip(freeGrip, hand_calibration::Trim(side), *gAnatomy[side]);
                    auto const mixed = handle_hold::Mix({toComponent(hand.position), freeRotation},
                        {arm.wrist, arm.rotation}, seat.holdWeight[side]);
                    arm.wrist = mixed.wrist;
                    arm.rotation = mixed.rotation;
                }
            }
            driven += std::format("{}{} hand {}", driven.empty() ? "" : ", ", kSideNames[side], seat.held[side] ? "on its control" : "on its controller");
        }
        fingers::Skeleton fingerSkeleton;
        fingerSkeleton.asset = info->asset;
        fingerSkeleton.names = info->bones.names;
        fingerSkeleton.parents = info->bones.parents;
        fingerSkeleton.keys = info->bones.keys;
        fingerSkeleton.hands = {info->arms[kLeft] ? info->arms[kLeft]->hand : -1, info->arms[kRight] ? info->arms[kRight]->hand : -1};
        fingers::Inputs fingerInputs;
        fingerInputs.firstPerson = true;
        // On a held handle the index rests curled round it (at least half) rather than straight out at a trigger at rest.
        vr::controllers::State fingerState = seat.skycar ? vr::handedness::Physical(controllers) : controllers;
        for (int side : {kLeft, kRight}) {
            vr::controllers::Hand& h = side == kLeft ? fingerState.left : fingerState.right;
            if (seat.held[side]) {
                float const weight = static_cast<float>(seat.holdWeight[side]);
                h.squeeze += (1.0f - h.squeeze) * weight;
                h.trigger = std::max(h.trigger, kHeldIndexCurl * weight);
                if (weight >= 0.5f) h.triggerTouch = true;  // round the handle, never lifted off it to point
            } else if (seat.pointing[side]) {
                // Pressing the repair button: the index straight out to the cap, the others closed, on any controller (one
                // without a touch sensor never lifts the index by itself; research/48 section 27).
                h.trigger = 0.0f;
                h.triggerTouch = false;
                h.triggerTouchKnown = true;
                h.squeeze = 1.0f;
            }
        }
        fingers::Fill(request, fingerSkeleton, pose, fingerState, fingerInputs);
    } else {
        fingers::Stop("seated without controllers");
    }
    body_follow::Reset();
    if (driven.empty()) {
        return Stop("seated: no leg chains and no hand targets");
    }
    FillForearmTwist(request);
    engine::bone_pose::Publish(std::move(request));
    if (hips && targets.source == hand_targets::Source::Controllers) {
        vehicle_seat::NotePose(seat, mesh, *hips, head, false);
    }
    gStatus = std::format("seated in the {}: {}", seat.vehicleName, driven);
}

void Drive(double deltaSeconds) {
    hand_calibration::Refresh();
    NextFrameState const lastTick = std::exchange(gNextFrame, NextFrameState{});
    if (!engine::bone_pose::Installed()) {
        return Stop("writeback hook not installed (see the log above)");
    }
    if (auto const seat = vehicle_seat::Current(OnFoot())) {
        return DriveSeated(*seat);
    }
    auto const body = PlayerBody();
    if (!body) {
        return Stop("no player body");
    }
    if (!OnFoot()) {
        return Stop("not on foot");
    }
    ue3::Object* const mesh = body->mesh;
    ProtectBodyBounds(*body);
    if (engine::skeleton::PoseParent(mesh) != nullptr) {
        return Stop("the body mesh takes its pose from a ParentAnimComponent: not supported");
    }
    SkeletonInfo const* const info = Skeleton(mesh);
    if (info == nullptr) {
        return Stop("skeleton unreadable");
    }
    if (!info->arms[kLeft] && !info->arms[kRight]) {
        return Stop("no arm chains found in the skeleton");
    }
    if (static_cast<int>(engine::skeleton::SpaceBases(mesh).size()) != info->boneCount) {
        return Stop("pose not computed yet");
    }
    if (gLayout.mesh != mesh || gLayout.asset != info->asset) {
        gLayout = CheckLayout(mesh, *info);
    }
    if (!gLayout.passed) {
        return Stop("bone layout not verified (see the layout check lines)");
    }
    ik::Affine const componentToWorld = engine::skeleton::LocalToWorld(mesh);
    auto const worldToComponent = ik::InverseAffine(componentToWorld);
    auto const frame = worldToComponent ? BodyAxes(body->pawn, *worldToComponent) : std::nullopt;
    if (!frame) {
        return Stop("component transform unusable");
    }

    // Main-menu input remains hidden. Keep only the last stationary first-person body placement,
    // never controller targets or gun ownership, instead of dropping the torso into the eye.
    bool const menuEligible = MenuBodyEligible(*body);
    auto const menuIdentity = menuEligible ? MenuBodyIdentity(*body, componentToWorld) : menu_body::Identity{};
    if (gOverlayMenu.open) {
        auto const* held = gMenuBody.Get(menuIdentity, menuEligible, GetTickCount64());
        if (!held) return Stop("shared menu: no eligible stationary body placement");
        engine::bone_pose::Publish(*held);
        gLastBodyScale = held->bodyScale;
        gFirstPersonMs = 0;
        gSource = hand_targets::Source::None;
        gGunAimed = gGunAimedAndWritten = gSupportRequested = false;
        fingers::Stop("shared menu: presentation-only torso, controls hidden");
        gStatus = "shared menu: stationary torso retained; hand targets and gun control off";
        return;
    }
    gMenuBody.Close();

    // Reuse the ordinary-gameplay admission and fresh owner/epoch identity from
    // the menu-body audit, but solve from this tick's head rather than a held pose.
    bool const headOnlyEligible = menuEligible && menuIdentity.Valid() && menuIdentity.epochKnown;
    if (headOnlyEligible) {
        if (!gBodyTrackingSpace || !gBodyTrackingSpace->SameTrackingSpace(menuIdentity)) {
            body_follow::Reset();
            hand_targets::ResetTracking();
            gLastBodyScale = {};
        }
        gBodyTrackingSpace = menuIdentity;
    } else if (!view_anchor::GunBody()) {  // (a manned gun's body keeps the on-foot identity: no re-anchor when it's left)
        gBodyTrackingSpace.reset();
    }

    // The head bone as the animation left it: our spine writes move it, and the hands' anchor
    // mustn't chase them (engine::bone_pose::AnimatedHead). Before the first write, the pose is
    // the animation's anyway.
    // Scaled as the writer draws it (research/58): the animated head is the unscaled pose's, so with the body at the player's
    // size (1.18 for a 1.97 m player) it sat ~44 units under the view with a gun drawn, at the first-person test's 45-unit
    // entry: a crouch took it past the 75-unit exit and it never came back until holstering raised Shepard's head, the hands
    // left at the third-person anchor (the owner's "weapons very low" after a crouch, 2026-11-09).
    std::optional<engine::UnrealVector> headBone;
    if (auto const animated = engine::bone_pose::AnimatedHead()) {
        ik::Vec3 const drawn = gLastBodyScale.Active() ? ik::body_scale::Apply(gLastBodyScale, *animated) : *animated;
        ik::Vec3 const world = ik::TransformPoint(componentToWorld, drawn);
        headBone = engine::UnrealVector{world.x, world.y, world.z};
    } else if (info->head >= 0) {
        headBone = engine::skeleton::BoneLocation(mesh, info->head, engine::skeleton::Space::World);
    }
    // The view held away from Shepard's pawn (a scripted walk; research/69 "The body stays with the player") is first
    // person whatever the distance to his animated head: his body is drawn where the player stands (the body follower).
    // Every game since 2026-11-26 (the owner's ME2 prologue: the walk with Joker had no body; research/76 section 2 B's note).
    conversation_world::BodyAwayState const away = conversation_world::BodyAway();
    bool const bodyAway = away.on;
    // The player's head drives Shepard in a held scene (the owner's "Your head drives him", 2026-11-20; cw::StepHeadDrive): the
    // view's frame whatever his animated head does (a drink's matinee lays it on the bar, a metre in front of the eyes, where the
    // distance test put arm IK in its third person: the body stayed the animation's), every game.
    conversation_world::BodyAwayState const scene = conversation_world::BodyAway();
    bool const headDrives = scene.headDrives;
    bool const torsoOnly = headDrives && scene.torsoOnly;
    // The view's height is the player's own head (research/29 "The crouch that went third person", 2026-11-18): the host's
    // floor lock puts the eye at the pawn's floor plus the headset's height in ordinary first person on foot (never in third
    // person, cover, the Mako, cinematics or menus); without it (no floor from the runtime, `[Body] floorLock = 0`), a crouch
    // on foot out of cover: the physical one lowers the view by the real head only (constant eye), the button's crouch camera
    // goes down with him. Then the vertical gap to Shepard's animated head is how the
    // player stands against the animation: the game's crouch (which the physical crouch asks for) put his head 45-60 units
    // under a player who crouched less or was already standing up, the view went 75 units from it, arm IK fell to its
    // third-person anchor and the drawn body jumped 0.5-0.76 m back to where the game had the pawn, against the barrier
    // ("almost magnetic", the owner's ME2 session). Only the horizontal distance decides then; a third-person camera is still
    // a metre or more behind him.
    bool viewHeightIsPlayers = false;
    {
        vr::host_view::State const hostView = vr::host_view::Latest();
        bool const floorLocked = hostView.valid && hostView.floorLocked && !view_anchor::BodyHeld();
        vr::floor_lock::PawnSample const pawnSample = player::FloorLockSample();
        bool const crouched = posture::PhysicallyCrouched() || player::Crouched(body->pawn).value_or(false);
        // A manned gun with the body kept: the view written at the gun carries the floor-locked eye of the grab (ME3, section 13).
        viewHeightIsPlayers = floorLocked || (crouched && pawnSample.onFoot && !pawnSample.cover) || view_anchor::GunBody();
    }
    // A seat (research/76 section 11: the view stays while he sits down, then moves once) and a native traversal move under the
    // base (section 11.4: the level view while the vault's pose carries his head a metre away) are first person too.
    // A manned gun with the body kept (ME3, research/le3-mounted-guns.md section 13): the view's frame, whatever his head does.
    bool const seatOrMove = scene.seatCapture || scene.seatedBody || body_base::TraversalBody() || view_anchor::GunBody();
    hand_targets::Targets const targets =
        hand_targets::Current(headBone, bodyAway || headDrives || seatOrMove, headOnlyEligible, viewHeightIsPlayers);
    gFirstPersonMs = targets.source == hand_targets::Source::Controllers && targets.anchor == hand_targets::Anchor::View ? GetTickCount64() : 0;
    gSource = targets.source;
    engine::bone_pose::Request request;
    request.mesh = mesh;
    request.boneCount = info->boneCount;
    request.topology = info->topology;
    request.body = *frame;
    request.head = info->head;
    // Where these goals are computed (engine/bone_pose GoalFrame, research/le2-vrik.md "Arm IK across root-motion steps"): the
    // mesh's frame now and the camera's hook bone in the pose they are computed against, so the writer keeps them with the
    // camera when a root-motion step moves the component under them (ME2's vault).
    request.frame.valid = true;
    request.frame.componentToWorld = componentToWorld;
    // The view hangs on the camera's bone: first person on foot with the game's own camera (a held view, a conversation shown
    // in the world or a scripted walk, stays where it is held whatever the bone does).
    request.frame.viewOnAnchor = targets.source == hand_targets::Source::Controllers && targets.anchor == hand_targets::Anchor::View &&
        !view_anchor::BodyHeld() && !bodyAway;
    if (std::span<engine::skeleton::BoneAtom const> const bases = engine::skeleton::SpaceBases(mesh);
        static_cast<int>(bases.size()) == info->boneCount) {
        for (int bone : info->cameraHooks) {
            if (bone < 0 || bone >= info->boneCount) {
                continue;
            }
            ik::Vec3 const at = engine::skeleton::ToTransform(bases[static_cast<std::size_t>(bone)]).translation;
            if (info->bones.parents[static_cast<std::size_t>(bone)] < 0) {
                request.frame.root = bone;
                request.frame.rootAt = at;
            } else if (_stricmp(info->bones.names[static_cast<std::size_t>(bone)].c_str(), "Camera") == 0) {
                request.frame.anchor = bone;
                request.frame.anchorKey = info->bones.keys[static_cast<std::size_t>(bone)];
                request.frame.anchorAt = at;
            }
        }
    }
    // Arms that resolved and look like arms; the others stay with the animation.
    std::array<std::optional<ik::ArmChain>, 2> arms;
    for (int side : {kLeft, kRight}) {
        if (info->arms[side] && gLayout.arms[side]) {
            arms[side] = info->arms[side];
        }
    }
    for (int side : {kLeft, kRight}) {
        if (auto const& chain = arms[side]) {
            engine::bone_pose::Arm& arm = request.arms[side];
            arm.chain = *chain;
            arm.keys[0] = info->bones.keys[chain->upper];
            arm.keys[1] = info->bones.keys[chain->fore];
            arm.keys[2] = info->bones.keys[chain->hand];
        }
    }

    std::string driven;
    bool gunAimed = false;
    bool supportRequested = false;
    std::optional<hand_contact::HeldGun> heldGun;  // the gun aimed by the right hand, for hand contact (research/73 section 5)
    hand_contact::Shoulders shoulders;             // each arm's shoulder as drawn, for the reach lines (research/104 section 4)
    if (targets.source == hand_targets::Source::DesktopTest) {
        if (!arms[kRight]) {
            return Stop("desktop test: no usable right arm chain in the skeleton");
        }
        request.arms[kRight].target = engine::bone_pose::Target::Chest;
        request.arms[kRight].wrist = kDesktopWrist;
        driven = "right hand held in front of the chest (desktop test)";
        fingers::Stop("desktop test");
    } else if (targets.source == hand_targets::Source::Controllers || targets.source == hand_targets::Source::HeadOnly) {
        LogAnchor(targets);
        LogCameraOffset(targets);
        // The shoulders under the headset (game/body_follow, research/29): the whole body (not God or Camera)
        // turns and steps under the view, the spine leans Shepard's head to the head's pivot.
        bool torso = false;
        if (hand_calibration::BodyFollowsHead() && info->torso && arms[kLeft] && arms[kRight]) {
            body_follow::Bones bones;
            bones.head = info->head;
            bones.eyes = info->eyes;
            int const bottom = info->torso->spine.front();
            int const parent = bottom >= 0 ? info->bones.parents[bottom] : -1;
            if (parent >= 0 && info->bones.parents[parent] >= 0 &&
                ik::InSubtrees(info->bones.parents, std::vector<int>{parent}, info->cameraHooks).empty()) {
                bones.body = parent;  // LE1: Root (God > Root > LowerBack, Pelvis); Camera hangs off God
            }
            engine::bone_pose::Torso& t = request.torso;
            if (body_follow::Fill(targets, *worldToComponent, *frame, body->pawn, bones, deltaSeconds, t.goal)) {
                t.enabled = true;
                // Chain and bone-name keys are shared via request.topology (built once per skeleton asset).
                torso = true;
            }
        }
        if (!torso) {
            body_follow::Reset();
        } else if (targets.anchor == hand_targets::Anchor::View) {
            collar_cap::Want(body->pawn, body->mesh);  // the hidden head's open collar closed (research/29 "The collar cap")
        }
        request.maxStretch = hand_calibration::ArmStretch();
        // The body at the player's size (research/58, game/body_scale): scaled about the floor under the view so Shepard's eyes
        // are where the view is; the writer maps the goals below through the inverse. The writer measures his unscaled eyes
        // above his floor from `eyes`.
        request.eyes = info->eyes;
        double bodyScale = 1.0;
        {
            ik::Vec3 const view = ik::TransformPoint(*worldToComponent, {targets.headWorld.x, targets.headWorld.y, targets.headWorld.z});
            if (auto const unscaled = engine::bone_pose::UnscaledBody()) {
                auto const hostView = view_anchor::BodyFloorReference();
                std::optional<double> shepardEyeM;
                double pivotZ = unscaled->floorZ;
                bool worldReference = false;  // Shepard's standing eye height in metres of world units (else component units)
                if (hostView.valid && hostView.floorLocked && targets.body.unitsPerMeter > 0.0) {
                    auto const eyeWorld = ik::TransformPoint(componentToWorld, unscaled->eye);
                    shepardEyeM = (eyeWorld.z - hostView.pawnFloorZ) / targets.body.unitsPerMeter;
                    pivotZ = ik::TransformPoint(*worldToComponent,
                        {targets.headWorld.x, targets.headWorld.y, hostView.pawnFloorZ}).z;
                    worldReference = true;
                } else if (body_calibration::Position() == vr::calibration::PlayPosition::Seated && targets.body.unitsPerMeter > 0.0) {
                    // Bootstrap the unscaled standing Shepard reference before a seated floor lock is possible.
                    auto const pawn = player::FloorLockSample();
                    if (pawn.floorValid && pawn.onFoot && !pawn.cover) {
                        auto const eyeWorld = ik::TransformPoint(componentToWorld, unscaled->eye);
                        shepardEyeM = (eyeWorld.z - pawn.floorZ) / targets.body.unitsPerMeter;
                        pivotZ = ik::TransformPoint(*worldToComponent, {targets.headWorld.x, targets.headWorld.y, pawn.floorZ}).z;
                        worldReference = true;
                    }
                }
                bodyScale = body_scale::Step(view.z - unscaled->floorZ, targets.body.unitsPerMeter, deltaSeconds,
                    shepardEyeM, reinterpret_cast<std::uintptr_t>(info->asset));
                request.bodyScale = {bodyScale, {view.x, view.y, pivotZ}};
                // The body goes down to the head no deeper than the player's own head went down (research/29 "A run never
                // lowers the body", 2026-11-18): the torso measures its gap on this tick's animated pose, and ME2's run and
                // the steps after it hold Shepard's head 13-15 cm higher than his standing pose, so with the player's eyes at
                // standing height the body went down 14-17 cm, the knees bent, mid-run. The limit is the gap a standing
                // Shepard would show: his standing eyes above the floor (body_scale's frozen reference), scaled as drawn,
                // over the same floor, against the player's head pivot (the goal's head).
                if (request.torso.enabled && request.torso.goal.crouch && targets.body.unitsPerMeter > 0.0) {
                    if (auto const standingM = body_scale::ShepardStandingEyeM()) {
                        double const perMeter = targets.body.unitsPerMeter * (worldReference ? ComponentScale(*worldToComponent) : 1.0);
                        ik::TorsoGoal& goal = request.torso.goal;
                        goal.crouchMaxDrop = ik::CrouchDropLimit(pivotZ + bodyScale * *standingM * perMeter, goal.neckDown, goal.head.z,
                            kCrouchDropMarginMeters * perMeter);
                    }
                }
                if (view_anchor::BodyHeld() && !gHoldScaleLogged) {
                    gHoldScaleLogged = true;
                    log::Info("floor lock: IK hold start: live locked {}, saved locked {}, floor Z {:.3f}, "
                              "component pivot Z {:.3f}, body scale {:.4f}",
                        vr::host_view::Latest().floorLocked, hostView.floorLocked, hostView.pawnFloorZ, pivotZ, bodyScale);
                }
            } else {
                body_scale::Idle(deltaSeconds);  // nothing measured yet: the request stays unscaled, the reach too
            }
        }
        if (targets.source == hand_targets::Source::HeadOnly) {
            if (!request.torso.enabled || !request.torso.goal.bodyMoves)
                return Stop("head only: no eligible body-follow solve");
            request = menu_body::TorsoOnly(std::move(request));
            gLastBodyScale = request.bodyScale;
            gGunAimed = gGunAimedAndWritten = gSupportRequested = false;
            fingers::Stop("head only: controller targets unavailable");
            gMenuBody.Capture(request, menuIdentity, headOnlyEligible, GetTickCount64());
            engine::bone_pose::Publish(std::move(request));
            gStatus = "head only: fresh torso follows the view; hand targets and gun IK off";
            return; // no hand/support/finger/calibration side effects
        }
        auto const componentRotation = ik::RotationOf(componentToWorld);
        std::span<engine::skeleton::BoneAtom const> const pose = engine::skeleton::SpaceBases(mesh);
        std::optional<weapon::Grip> heldGrip;
        std::optional<ik::Vec3> heldUp;
        vr::controllers::State const controllers = vr::controllers::Latest();
        std::array<double, 2> fullReach{1.0, 1.0};
        std::array<double, 2> reachWeight{1.0, 1.0};
        std::optional<ik::Vec3> stanceShift;  // the calibrated sight line's move of the gun (component units)
        // The gun in the left hand (research/89, core/vr/Handedness): the controllers come in role order (`right` the gun hand);
        // each of Shepard's arms (`side`) follows its role's controller, the gun on his left arm, its hold a right hand's (the
        // writer mirrors it). Otherwise role == side.
        bool const gunInLeft = controllers.gunInLeft;
        int const gunArm = gunInLeft ? kLeft : kRight;
        int const offArm = gunInLeft ? kRight : kLeft;
        if (gunInLeft) {
            for (int side : {kLeft, kRight}) {  // the hold is a right hand's: both frames, whichever arm comes first
                if (!gAnatomyTried[side] && arms[side]) {
                    gAnatomyTried[side] = true;
                    gAnatomy[side] = HandAnatomy(*info, pose, side, arms[side]->hand);
                }
            }
        }
        for (int side : {kLeft, kRight}) {
            int const role = vr::handedness::RoleOfBody(side, gunInLeft);
            hand_targets::Hand const& hand = targets.hands[role];
            auto const& chain = arms[side];
            if (!hand.valid || !chain || torsoOnly) {
                continue;  // (torsoOnly: the scene's animation keeps his arms)
            }
            engine::bone_pose::Arm& arm = request.arms[side];
            arm.target = engine::bone_pose::Target::Component;
            arm.wrist = ik::TransformPoint(*worldToComponent, {hand.position.x, hand.position.y, hand.position.z});
            // Arm-length calibration: the player's full reach is Shepard's full reach, except near the
            // eyes, where the hand sits on its controller (a gun at the cheek lines up with the eye).
            if (double const player = body_calibration::ArmLength().value_or(hand_calibration::ArmLength());
                player > 0.0 && gLayout.lengths[side] > 0.0) {
                // With the body at the player's size (research/58) the hands go on the controllers, 1:1 (the arms stretch for
                // what's left, [Hands] armStretch): the calibrated arm is measured from shoulders 0.27 m apart, Shepard's joints
                // are 0.37 apart, so comparing them understated his reach by 8%; his grip span at the player's size matches the
                // player's (1.75 against 1.74 m, measured 2026-11-05).
                fullReach[side] = std::abs(bodyScale - 1.0) > ik::body_scale::kOffWithin
                    ? 1.0
                    : std::clamp(gLayout.lengths[side] / (player * targets.body.unitsPerMeter), kMinReachScale, kMaxReachScale);
                vr::controllers::Hand const& tracked = role == kLeft ? controllers.left : controllers.right;
                if (controllers.active && tracked.gripValid) {
                    XrVector3f const& g = tracked.grip.position;
                    XrVector3f const& h = targets.head.position;
                    reachWeight[side] = ik::ReachWeight(std::hypot(g.x - h.x, g.y - h.y, g.z - h.z), hand_calibration::ReachNearFace());
                }
                arm.reachScale = ik::ScaledReach(fullReach[side], reachWeight[side]);
            }
            if (!gAnatomyTried[side]) {
                gAnatomyTried[side] = true;
                gAnatomy[side] = HandAnatomy(*info, pose, side, chain->hand);
            }
            // Holding a gun: the gun sits at a fixed pose on the controller and the hand follows
            // it. Its barrel points along the controller's aim ray (without one, along the Touch
            // reference frame's forward), and its top is the hand's thumb side turned to the
            // controller's up, so its roll follows the wrist. The weapon model's own axes don't
            // decide the roll (core/ik GunUpInHand, HandForBarrel; game/weapon's grip).
            // With the gun in the left hand the gun hand's arm is the left one, its hold still a right hand's (mirrored by the writer).
            if (role == kRight && componentRotation && (hand.hasAim || hand.hasRotation)) {
                if (auto const grip = weapon::RightHandGrip()) {
                    auto const upInHand = gAnatomy[kRight]
                        ? ik::GunUpInHand(grip->barrel, *gAnatomy[kRight], hand_calibration::GunRoll())
                        : std::nullopt;
                    LogGunHold(*grip, upInHand);
                    // Calibrated (research/25): the barrel along the sight line the player aimed the orb along, in the
                    // right grip's frame, level at calibration (its roll follows the grip); not the runtime's aim pose.
                    auto const stance = body_calibration::StanceFor(weapon::PresentationProfile());
                    vr::controllers::Hand const& tracked = controllers.right;
                    bool const calibrated = stance.has_value() && controllers.active && tracked.gripValid;
                    ik::Quat const held = calibrated
                        ? hand_targets::WorldRotation(targets.body, cal::GunOrientation(tracked.grip.orientation, *stance))
                        : hand.hasAim ? hand.aim
                                      : ik::Normalize(hand.rotation * ik::TouchReferenceRotationUe());
                    ik::Quat const aim = ik::Normalize(ik::Conjugate(*componentRotation) * held);
                    auto const rotation = upInHand ? ik::HandForBarrel(grip->barrel, *upInHand,
                                                         ik::Rotate(aim, {1.0, 0.0, 0.0}), ik::Rotate(aim, {0.0, 0.0, 1.0}))
                                                   : std::nullopt;
                    if (rotation) {
                        arm.hasRotation = true;
                        arm.rotation = *rotation;
                        gunAimed = true;
                        heldGrip = grip;
                        heldUp = upInHand;
                        // A long gun on the pistol's stance (no rifle calibration) keeps its grip frame but not the
                        // pistol's sight line: a pistol at arm's length says nothing about a rifle at the cheek. The fixed
                        // grip (research/126) keeps the gun where the hand holds it: the player brings the sight to the eye.
                        if (calibrated && upInHand && !body_calibration::FixedGrip() &&
                            !body_calibration::StanceBorrowed(weapon::PresentationProfile())) {
                            stanceShift = StanceShift(*grip, *upInHand, arm.wrist, *rotation, tracked.grip, *stance, targets, *worldToComponent);
                        }
                    }
                }
            }
            if (!arm.hasRotation && hand.hasRotation && componentRotation && gAnatomy[side]) {
                vr::controllers::Hand const& tracked = role == kLeft ? controllers.left : controllers.right;
                if (auto const neutral = body_calibration::HandTrim(side); neutral && controllers.active && tracked.gripValid) {
                    // Calibrated (research/25 section 10): the relaxed hand's frame is grip * its neutral trim; the [Hands] hand
                    // angle trims around it (identity at its 90/0/0 default).
                    ik::Quat const relaxed = hand_targets::WorldRotation(targets.body, cal::Normalize(cal::Multiply(tracked.grip.orientation, *neutral)));
                    ik::Quat const grip = ik::Normalize(ik::Conjugate(*componentRotation) * relaxed);
                    arm.rotation = ik::HandFromGrip(grip, hand_calibration::FineTrim(side), *gAnatomy[side]);
                } else {
                    ik::Quat const grip = ik::Normalize(ik::Conjugate(*componentRotation) * hand.rotation);
                    arm.rotation = ik::HandFromGrip(grip, hand_calibration::Trim(side), *gAnatomy[side]);
                }
                arm.hasRotation = true;
                // The controller's handle in Shepard's fist (research/25 section 19): the fist's middle (as on the Mako's
                // handles: most of the way to the middle knuckle, toward the palm) on the grip, the wrist wherever that puts
                // it, behind the fist along his forearm. hand_targets' wrist sits 7 units along the handle's own axis (thumb to
                // little finger), which points down out of an upright fist and swings round the handle as the forearm rolls:
                // his hands went inward when the controllers were held upright or the wrists turned in (the owner, 2026-11-18).
                // Placed from the hand as drawn, a roll of the forearm turns the hand about the forearm and the wrist stays.
                int const middle = info->fingers[side][0];
                std::optional<ik::Vec3> const palm = fingers::PalmNormal(info->asset, side);
                int const count = static_cast<int>(pose.size());
                bool const onGrip = hand_calibration::FistOnGrip() && controllers.active && tracked.gripValid && palm &&
                    middle >= 0 && middle < count && chain->hand >= 0 && chain->hand < count;
                if (onGrip) {
                    ik::Transform const handBone = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(chain->hand)]);
                    ik::Vec3 const knuckle = ik::Rotate(ik::Conjugate(handBone.rotation),
                        engine::skeleton::ToTransform(pose[static_cast<std::size_t>(middle)]).translation - handBone.translation);
                    ik::Vec3 const fist = handle_hold::FistInHand(knuckle, *palm);
                    engine::UnrealVector const g = engine::ToWorld(targets.body, tracked.grip.position);
                    ik::Vec3 const before = arm.wrist;
                    arm.wrist = handle_hold::WristForFist(ik::TransformPoint(*worldToComponent, {g.x, g.y, g.z}), arm.rotation, fist);
                    if (gFistLogged[side] != 1) {
                        gFistLogged[side] = 1;
                        log::Info("arm IK: {} hand: the controller's handle in the fist ([Hands] fistOnGrip): the fist's middle "
                                  "({:.1f}, {:.1f}, {:.1f}) in the hand bone, the wrist {:.1f} units from the old 7-unit point",
                            kSideNames[side], fist.x, fist.y, fist.z, ik::Length(arm.wrist - before));
                    }
                } else if (gFistLogged[side] != 0) {
                    gFistLogged[side] = 0;
                    log::Info("arm IK: {} hand: the wrist 7 units along the handle's axis ({})", kSideNames[side],
                        !hand_calibration::FistOnGrip() ? "[Hands] fistOnGrip = 0"
                        : !palm                         ? "the palm's side isn't measured yet (game/fingers)"
                                                        : "no tracked grip or finger bones");
                }
            }
#if defined(MEVR_GAME_LE3)
            // A hand on a mounted gun's handle (the owner, 2026-11-25: "hands behave like the Mako's controls";
            // research/le3-mounted-guns.md section 14): the Mako's held control on the on-foot body, the hand turned onto the handle's
            // axis about its grip and the fist's middle on the handle, wherever the controller is; eased in at the grab and out at the
            // release by game/MountedGun's weight, so the drawn hand glides on and off (never a jump).
            if (mounted_gun::HandleHold const held = mounted_gun::HeldHandle(role); held.weight > 0.0 && arm.hasRotation && gAnatomy[side]) {
                int const middle = info->fingers[side][0];
                std::optional<ik::Vec3> const palm = fingers::PalmNormal(info->asset, side);
                int const count = static_cast<int>(pose.size());
                if (palm && middle >= 0 && middle < count && chain->hand >= 0 && chain->hand < count) {
                    ik::Transform const handBone = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(chain->hand)]);
                    ik::Vec3 const knuckle = ik::Rotate(ik::Conjugate(handBone.rotation),
                        engine::skeleton::ToTransform(pose[static_cast<std::size_t>(middle)]).translation - handBone.translation);
                    ik::Quat onHandle = arm.rotation;
                    if (held.hasAxis) {
                        ik::Vec3 const axis = ik::TransformDirection(*worldToComponent, {held.axis.x, held.axis.y, held.axis.z});
                        if (ik::Length(axis) > 1e-6) onHandle = handle_hold::HandBoneOnAxis(arm.rotation, *gAnatomy[side], axis);
                    }
                    ik::Vec3 const point = ik::TransformPoint(*worldToComponent, {held.point.x, held.point.y, held.point.z});
                    handle_hold::Pose const mixed = handle_hold::Mix({arm.wrist, arm.rotation},
                        {handle_hold::WristForFist(point, onHandle, handle_hold::FistInHand(knuckle, *palm)), onHandle}, held.weight);
                    arm.wrist = mixed.wrist;
                    arm.rotation = mixed.rotation;
                    arm.reachScale += (1.0 - arm.reachScale) * held.weight;  // on the handle 1:1 (the Mako's hands are never reach-scaled)
                    driven += std::format("{}{} hand on the gun's handle{}", driven.empty() ? "" : ", ", kSideNames[side],
                        held.weight < 1.0 ? std::format(" ({:.0f}%)", held.weight * 100.0) : std::string());
                    continue;
                }
            }
#endif
            driven += driven.empty() ? kSideNames[side] : std::string(" and ") + kSideNames[side];
        }
        // A left hand holding the gun scales like the gun hand, so the line between them (two-hand aim)
        // isn't bent by the face rule: at the cheek both are 1:1.
        if (double const blend = support_grip::Blend(); blend > 0.0 && request.arms[offArm].target == engine::bone_pose::Target::Component) {
            double const weight = reachWeight[offArm] + (reachWeight[gunArm] - reachWeight[offArm]) * blend;
            request.arms[offArm].reachScale = ik::ScaledReach(fullReach[offArm], weight);
        }
        if (heldGrip && heldUp && arms[kLeft] && arms[kRight]) {
            supportRequested = RequestSupport(mesh, *info, pose, *heldGrip, *heldUp, targets, request, gunInLeft);
            if (supportRequested && componentRotation) {
                SupportLine(request, *heldGrip, targets, controllers, *worldToComponent, *componentRotation, gunArm);
            }
        }
        // The sight alignment assist (game/sights): the held gun slides so its sight line runs through
        // the aiming eye; tracking meters through the body frame into component units.
        // The calibrated stance's sight line first (where the gun sits in the hand), the assist on top of it (the
        // last centimetre, measured on the gun as drawn with the stance's move in it).
        XrVector3f const shift = sights::TakeGunShift();
        if (gunAimed && stanceShift) {
            request.gunShift = *stanceShift;
        }
        if (gunAimed && (shift.x != 0.0f || shift.y != 0.0f || shift.z != 0.0f)) {
            XrVector3f const& p = targets.head.position;
            engine::UnrealVector const a = engine::ToWorld(targets.body, p);
            engine::UnrealVector const b = engine::ToWorld(targets.body, {p.x + shift.x, p.y + shift.y, p.z + shift.z});
            request.gunShift = request.gunShift + ik::TransformDirection(*worldToComponent, {b.x - a.x, b.y - a.y, b.z - a.z});
        }
        // The gun in the left hand (research/89): the writer mirrors the right hand's hold onto Shepard's left hand
        // (engine::bone_pose::Mirror). Without both hands' frames or the gun's bones it can't: the left hand holds no gun then
        // (its arm still follows), and game/GunHand doesn't hand it the gun again (GunCanChangeHands).
        gGunCanChangeHands = gAnatomy[kLeft].has_value() && gAnatomy[kRight].has_value() && !info->gunBones.empty();
        if (gunInLeft && gunAimed && heldGrip && heldUp) {
            if (gGunCanChangeHands) {
                engine::bone_pose::Mirror& m = request.mirror;
                m.enabled = true;
                m.anatomyLeft = *gAnatomy[kLeft];
                m.anatomyRight = *gAnatomy[kRight];
                m.barrel = heldGrip->barrel;
                m.up = *heldUp;
                m.muzzle = heldGrip->muzzle;
                m.gunCount = static_cast<int>(info->gunBones.size());
                for (int k = 0; k < m.gunCount; ++k) {
                    m.gunBones[static_cast<std::size_t>(k)] = info->gunBones[static_cast<std::size_t>(k)];
                    m.gunKeys[static_cast<std::size_t>(k)] = info->bones.keys[static_cast<std::size_t>(info->gunBones[static_cast<std::size_t>(k)])];
                }
            } else {
                request.arms[gunArm].hasRotation = false;
                request.support = {};
                gunAimed = false;
                supportRequested = false;
            }
        }
        // The shot's kick of the gun in the hand (game/gun_kick, research/24 section 8): the writer turns and moves the right
        // hand's goal by it after the support grip; game/weapon takes it back out of its readings (visual only).
        if (gunAimed && heldGrip && heldUp) {
            if (gun_kick::Kick const kick = gun_kick::Current(); kick.active && targets.body.unitsPerMeter > 0.0) {
                request.gunKick.enabled = true;
                request.gunKick.barrel = heldGrip->barrel;
                request.gunKick.up = *heldUp;
                request.gunKick.angleRadians = kick.angleDeg * std::numbers::pi / 180.0;
                request.gunKick.backUnits = kick.backM * targets.body.unitsPerMeter;
            }
        }
        // Each arm's shoulder as drawn: where the reach line of the world contact starts (inside the player's own space).
        for (int armIndex : {kLeft, kRight}) {
            int const upper = arms[armIndex] ? arms[armIndex]->upper : -1;
            if (upper >= 0 && static_cast<std::size_t>(upper) < pose.size()) {
                ik::Vec3 const at = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(upper)]).translation;
                shoulders.at[armIndex][0] = at.x;
                shoulders.at[armIndex][1] = at.y;
                shoulders.at[armIndex][2] = at.z;
                shoulders.valid[armIndex] = std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z);
            }
        }
        // The gun for hand contact (research/73 section 5): its bore in the hand, the drawn hand's scale, the shoulder its arm's
        // line starts from (the walls' trace).
        if (gunAimed && heldGrip && arms[kRight]) {
            hand_contact::HeldGun g;
            g.barrel[0] = heldGrip->barrel.x;
            g.barrel[1] = heldGrip->barrel.y;
            g.barrel[2] = heldGrip->barrel.z;
            g.muzzle[0] = heldGrip->muzzle.x;
            g.muzzle[1] = heldGrip->muzzle.y;
            g.muzzle[2] = heldGrip->muzzle.z;
            int const hand = arms[kRight]->hand;  // the right hand bone the gun hangs on (its scale), whichever hand holds it
            int const upper = arms[gunArm] ? arms[gunArm]->upper : -1;  // the shoulder of the arm that holds it
            if (hand >= 0 && static_cast<std::size_t>(hand) < pose.size()) {
                double const s = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(hand)]).scale;
                g.handScale = s > 1e-6 && std::isfinite(s) ? s : 1.0;
            }
            if (upper >= 0 && static_cast<std::size_t>(upper) < pose.size()) {
                ik::Vec3 const at = engine::skeleton::ToTransform(pose[static_cast<std::size_t>(upper)]).translation;
                g.shoulder[0] = at.x;
                g.shoulder[1] = at.y;
                g.shoulder[2] = at.z;
                g.shoulderValid = std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z);
            }
            heldGun = g;
        }
        // The fingers (game/fingers, research/43): on the hands as they will be written, from this tick's controllers.
        fingers::Skeleton fingerSkeleton;
        fingerSkeleton.asset = info->asset;
        fingerSkeleton.names = info->bones.names;
        fingerSkeleton.parents = info->bones.parents;
        fingerSkeleton.keys = info->bones.keys;
        fingerSkeleton.hands = {arms[kLeft] ? arms[kLeft]->hand : -1, arms[kRight] ? arms[kRight]->hand : -1};
        fingers::Inputs fingerInputs;
        fingerInputs.firstPerson = targets.anchor == hand_targets::Anchor::View;
        fingerInputs.weaponDrawn = gunAimed || weapon::Key() != 0;
        fingerInputs.leftOnGun = support_grip::Held();
        fingerInputs.gunSide = gunArm;
        // The fingers are Shepard's: each hand's from its own (physical) controller.
#if defined(MEVR_GAME_LE3)
        vr::controllers::State fingerState = vr::handedness::Physical(controllers);
        // A hand on a mounted gun's handle closes round it as on the Mako's (DriveSeated): the grip full, the index curled at least
        // half round the handle (the trigger still curls it further), never lifted off to point; eased with the hand's weight.
        for (int side : {kLeft, kRight}) {
            double const w = mounted_gun::HeldHandle(vr::handedness::RoleOfBody(side, gunInLeft)).weight;
            if (!(w > 0.0)) continue;
            vr::controllers::Hand& h = side == kLeft ? fingerState.left : fingerState.right;
            float const wf = static_cast<float>(std::min(1.0, w));
            h.squeeze += (1.0f - h.squeeze) * wf;
            h.trigger = std::max(h.trigger, kHeldIndexCurl * wf);
            if (wf >= 0.5f) h.triggerTouch = true;
        }
        fingers::Fill(request, fingerSkeleton, pose, fingerState, fingerInputs);
#else
        fingers::Fill(request, fingerSkeleton, pose, vr::handedness::Physical(controllers), fingerInputs);
#endif
        if (!driven.empty()) {
            driven += " following the controllers";
            if (request.torso.enabled) {
                driven += ", shoulders under the headset";
            }
            if (gunAimed) {
                driven += supportRequested && support_grip::Held()
                    ? " (both hands on the gun: the barrel between them)"
                    : gunInLeft ? " (the left hand points the gun's barrel along the controller's aim)"
                                : " (the right hand points the gun's barrel along the controller's aim)";
            }
        }
    }
    if (torsoOnly && request.torso.enabled) {
        // His arms keep the scene's animation (the drink in his hand): only the body under them is the player's. The legs stay
        // in the request (planted below).
        auto legs = request.legs;
        request = menu_body::TorsoOnly(std::move(request));
        request.legs = legs;
        // The hands where the scene's animation holds them, carried with the body as the torso moved it (the last result's
        // slide and lift): the glass stays in front of him at the bar's height and the arms reach to it from the shoulders the
        // player's head placed. Carried with the chest instead (the spine straightened 60 degrees and more), the hands rose in
        // the air in front of the eyes (Purgatory's drink on the fake headset, 2026-11-20).
        if (auto const hands = engine::bone_pose::AnimatedHands()) {
            ik::Vec3 carry;
            if (auto const last = engine::bone_pose::LatestTorso(); last && last->ok) {
                carry = last->bodyShift + request.body.up * last->bodyLift;
            }
            for (int side : {kLeft, kRight}) {
                if (!arms[side]) continue;
                ik::Transform const& hand = side == kLeft ? hands->left : hands->right;
                ik::Vec3 const at = hand.translation + carry;
                engine::bone_pose::Arm& arm = request.arms[side];
                arm.target = engine::bone_pose::Target::Component;
                arm.wrist = request.bodyScale.Active() ? ik::body_scale::Apply(request.bodyScale, at) : at;
                arm.hasRotation = true;
                arm.rotation = hand.rotation;
            }
        }
        // The scene's hands by what they're near (the owner, 2026-11-20: "He needs to actually move his arms, pick up the drink,
        // and bring it up to his face"; core/ik/SceneHands, research/le2-conversations-in-world.md section 14): the writer
        // retargets each hand from its own call's animated pose, near the animated mouth onto the head the player's head drives
        // (the glass at the player's mouth), away from it at the animation's place within the arm's reach (the glass on the
        // bar). The goals above stand where the writer can't (no head bone), and are the broken run's (`carry`).
        {
            engine::bone_pose::SceneHands hands;
            hands.apply = gSceneArms == SceneArms::Blend;  // carry: measured for the records only
            double const upm = targets.body.unitsPerMeter > 0.0 ? targets.body.unitsPerMeter : 100.0;
            hands.settings.nearUnits = gSceneNearM * upm;
            hands.settings.farUnits = gSceneFarM * upm;
            hands.settings.mouthDownUnits = 0.08 * upm;
            hands.settings.swingSeconds = gSceneSwingS;
            engine::bone_pose::SetSceneHands(hands);
            gSceneHandsSet = true;
        }
        gunAimed = supportRequested = false;
        heldGun.reset();
        fingers::Stop("a scene: the player's head drives Shepard's body, his arms the scene's");
        driven = gSceneArms == SceneArms::Blend
            ? "the player's head drives Shepard's body in a held scene (his arms the scene's, retargeted onto his head by what they're near)"
            : "the player's head drives Shepard's body in a held scene (his arms the scene's animation)";
    }
    // The player's base pose (research/76 Phase 2, game/body_base): the still pose under the solvers instead of the animation's.
    auto const fillBase = [&]() {
        body_base::Skeleton base;
        base.asset = reinterpret_cast<std::uintptr_t>(info->asset);
        base.names = &info->bones.names;
        base.parents = &info->bones.parents;
        if (info->torso && !info->torso->spine.empty()) {
            int const bottom = info->torso->spine.front();
            int const parent = bottom >= 0 ? info->bones.parents[static_cast<std::size_t>(bottom)] : -1;
            if (parent >= 0 && info->bones.parents[static_cast<std::size_t>(parent)] >= 0 &&
                ik::InSubtrees(info->bones.parents, std::vector<int>{parent}, info->cameraHooks).empty()) {
                base.body = parent;  // LE1: Root (as the body follower's)
            }
        }
        base.arms = {info->arms[kLeft], info->arms[kRight]};
        base.legs = {info->legs[kLeft], info->legs[kRight]};
        base.keep = info->cameraHooks;
        body_base::Inputs in;
        in.pawn = body->pawn;
        in.deltaSeconds = deltaSeconds;
        in.firstPerson = targets.anchor == hand_targets::Anchor::View;
        in.crouched = posture::PhysicallyCrouched() || player::Crouched(body->pawn).value_or(false);
        in.weaponKey = weapon::Key();
        in.scene = scene.on || headDrives;
        in.learnable = !view_anchor::BodyHeld() && !gOverlayMenu.open;
        in.seatCapture = scene.seatCapture;
        in.seatedBody = scene.seatedBody;
        in.seatSerial = scene.seatSerial;
        in.traversal = body_base::TraversalBody();
        in.sceneWalkSpeedUps = scene.walkSpeedUps;
        body_base::Fill(request, base, in);
        // The stepping legs (research/79, `[Body] baseMovingLegs = steps`): the legs below the hips from planted, stepping feet.
        if (body_base::SteppingWanted() && info->legs[kLeft] && info->legs[kRight]) {
            auto const drawn = engine::skeleton::SpaceBases(mesh);
            body_base::StepInputs steps;
            steps.pawn = body->pawn;
            steps.componentToWorld = componentToWorld;
            steps.worldToComponent = *worldToComponent;
            steps.legs = {info->legs[kLeft], info->legs[kRight]};
            steps.deltaSeconds = deltaSeconds;
            steps.unitsPerMeter = targets.body.unitsPerMeter;
            bool usable = static_cast<int>(drawn.size()) == info->boneCount;
            for (int side : {kLeft, kRight}) {
                auto const& chain = info->legs[side];
                usable = usable && chain->upper < info->boneCount && chain->fore < info->boneCount && chain->hand < info->boneCount;
                if (!usable) break;
                steps.keys[side] = {info->bones.keys[chain->upper], info->bones.keys[chain->fore], info->bones.keys[chain->hand]};
                steps.hips[side] = engine::skeleton::ToTransform(drawn[static_cast<std::size_t>(chain->upper)]).translation;
                steps.knees[side] = engine::skeleton::ToTransform(drawn[static_cast<std::size_t>(chain->fore)]).translation;
                steps.ankles[side] = engine::skeleton::ToTransform(drawn[static_cast<std::size_t>(chain->hand)]).translation;
            }
            if (usable) {
                body_base::FillSteps(request, steps);
            }
        }
    };
    // A seat (research/76 section 12, the Mako's way on every seat): the legs from the hips on the seat to the floor by leg IK, the
    // shin down, the knee ahead (ik::seated_body::SeatedLeg in the writer), never the game's sitting legs. With or without hand
    // targets.
    auto const seatLegs = [&]() {
        bool const seated = request.torso.enabled && request.torso.goal.seated && info->legs[kLeft] && info->legs[kRight];
        if (seated) {
            for (int side : {kLeft, kRight}) {
                auto const& chain = info->legs[side];
                engine::bone_pose::Leg& leg = request.legs[side];
                leg = engine::bone_pose::Leg{};
                leg.enabled = true;
                leg.seated = true;
                leg.chain = *chain;
                leg.keys[0] = info->bones.keys[chain->upper];
                leg.keys[1] = info->bones.keys[chain->fore];
                leg.keys[2] = info->bones.keys[chain->hand];
            }
            if (!gLegsSeated) {
                log::Info("arm IK: seated: the hips on the seat under the player's head, the legs to the floor by leg IK (the Mako's "
                          "seated body; never the game's sit)");
            }
        }
        gLegsSeated = seated;
        return seated;
    };
    if (driven.empty()) {
        // No tracked controllers in first person (research/76 Q6, the owner's (a), 2026-11-21): the torso under the view and the
        // base pose's arms at the sides, never the animation's.
        if (targets.source == hand_targets::Source::Controllers && targets.anchor == hand_targets::Anchor::View &&
            request.torso.enabled && body_base::On()) {
            request = menu_body::TorsoOnly(std::move(request));
            seatLegs();
            fillBase();
            if (request.basePose.enabled) {
                gLastBodyScale = request.bodyScale;
                gGunAimed = gGunAimedAndWritten = gSupportRequested = false;
                fingers::Stop("no hand targets: the base pose's arms at the sides");
                engine::bone_pose::Publish(std::move(request));
                gStatus = "no hand targets: the torso under the view, the base pose's arms at the sides";
                return;
            }
        }
        return Stop(std::format("no hand targets (source {})", hand_targets::Name(targets.source)));
    }
    gLastBodyScale = request.bodyScale;
    // The legs stand under the player while the script walks Shepard's actor elsewhere and the view rests (research/69 "The
    // legs under the player"): the mod's own leg IK, the feet on the player's floor, instead of the walk animation in place.
    // Every game since the owner's rule (Shepard's authored animation never plays on the body the player is, 2026-11-20;
    // research/76 Phase 1 item 2): BodyAway's legsStand is 0 out of a held scene (cw::LegsStandWanted).
    bool const seatedLegs = seatLegs();
    if (!seatedLegs && gSceneLegs && scene.legsStand > 0.0 && info->legs[kLeft] && info->legs[kRight]) {
        for (int side : {kLeft, kRight}) {
            auto const& chain = info->legs[side];
            engine::bone_pose::Leg& leg = request.legs[side];
            leg.enabled = true;
            leg.stand = true;
            leg.weight = scene.legsStand;
            leg.chain = *chain;
            leg.keys[0] = info->bones.keys[chain->upper];
            leg.keys[1] = info->bones.keys[chain->fore];
            leg.keys[2] = info->bones.keys[chain->hand];
        }
        if (!gLegsStood) {
            log::Info("arm IK: the legs stand under the player by leg IK in a held scene (weight {:.2f}{})", scene.legsStand,
                scene.headDrives ? ", the view with him" : scene.on ? ", the view away from the pawn or in a conversation" : "");
        }
        gLegsStood = true;
    } else {
        gLegsStood = false;
    }
    // Standing still the feet stay where the idle animation planted them (research/72): the body's slide under the view
    // carried them with the animation's sway; the torso's feet correction puts them back. And the body down to the player's
    // head (research/29 "The eyes inside the body", [Hands] crouchBody): the feet stay on the floor, the knees bend; the
    // writer moves the body along its up only with both legs in the request.
    bool const plantFeet = request.torso.enabled && request.torso.goal.plantWeight > 0.0;
    bool const crouchLegs = request.torso.enabled && request.torso.goal.crouch;
    bool const planted = !request.legs[kLeft].enabled && !request.legs[kRight].enabled && (plantFeet || crouchLegs) &&
                         info->legs[kLeft] && info->legs[kRight];
    if (planted) {
        for (int side : {kLeft, kRight}) {
            auto const& chain = info->legs[side];
            engine::bone_pose::Leg& leg = request.legs[side];
            leg.enabled = true;
            leg.planted = true;
            leg.chain = *chain;
            leg.keys[0] = info->bones.keys[chain->upper];
            leg.keys[1] = info->bones.keys[chain->fore];
            leg.keys[2] = info->bones.keys[chain->hand];
        }
        if (!gLegsPlanted && plantFeet) {
            log::Info("arm IK: standing still, Shepard's feet stay where the idle animation planted them while his body stays "
                      "under the view ([Hands] steadyIdle)");
        }
    }
    gLegsPlanted = planted && plantFeet;
    gMenuBody.Capture(request, menuIdentity, menuEligible && targets.anchor == hand_targets::Anchor::View,
        GetTickCount64());
    // The people near the player as capsules for the writer: the hands stop at their bodies (research/73).
    hand_contact::Fill(request, body->pawn, *worldToComponent, targets.anchor == hand_targets::Anchor::View);
    // ...and the gun in the right hand stops at them and at the walls (research/73 section 5).
    if (heldGun) {
        hand_contact::FillGun(request, body->pawn, *heldGun, componentToWorld, *worldToComponent,
            targets.anchor == hand_targets::Anchor::View);
    } else {
        hand_contact::NoGun("standing by: no gun aimed by the right hand");
    }
    // ...and each hand's reach line to the world: a surface between the shoulder and the palm holds the drawn hand off it
    // (research/104 section 4), the gun hand when it holds no gun, the other hand always.
    hand_contact::FillWorld(request, body->pawn, shoulders, componentToWorld, *worldToComponent,
        targets.anchor == hand_targets::Anchor::View);
    fillBase();
    // Through a native traversal move under the base (research/76 Q3 (a), section 11.4): after fillBase() enables basePose,
    // tuck the base's straight legs toward the pawn's floor (never clobbering seated/standing scene legs).
    if (request.basePose.enabled && body_base::TraversalBody() &&
        !(request.legs[kLeft].enabled && (request.legs[kLeft].seated || request.legs[kLeft].stand)) &&
        !(request.legs[kRight].enabled && (request.legs[kRight].seated || request.legs[kRight].stand)) &&
        info->legs[kLeft] && info->legs[kRight]) {
        vr::floor_lock::PawnSample const sample = player::FloorLockSample();
        if (sample.floorValid && worldToComponent) {
            ik::Vec3 const floorAt = ik::TransformPoint(*worldToComponent, {targets.headWorld.x, targets.headWorld.y, sample.floorZ});
            for (int side : {kLeft, kRight}) {
                auto const& chain = info->legs[side];
                engine::bone_pose::Leg& leg = request.legs[side];
                leg = engine::bone_pose::Leg{};
                leg.enabled = true;
                leg.stand = true;
                leg.weight = 1.0;
                leg.floorZ = floorAt.z;
                leg.chain = *chain;
                leg.keys[0] = info->bones.keys[chain->upper];
                leg.keys[1] = info->bones.keys[chain->fore];
                leg.keys[2] = info->bones.keys[chain->hand];
            }
        }
    }
    // The goals in the frame the mesh is drawn in (core/ik/GoalStep GoalsInNextFrame, research/84): the next frame's pose update
    // writes them before the game moves and turns the actor, and the view follows its move but not its turn (nor the mesh's own
    // step-up easing): repeating the last tick, each hand goes where it stands against the predicted view in the predicted mesh's
    // frame. Before, a wrist was drawn 0.68 cm off for each degree the pawn turned in that tick (ME1, 137 fps).
    std::array<std::optional<ik::Vec3>, 2> atControllers;
    for (int side : {kLeft, kRight}) {
        if (request.arms[side].target == engine::bone_pose::Target::Component) atControllers[side] = request.arms[side].wrist;
    }
    bool const ridesView = targets.source == hand_targets::Source::Controllers && targets.anchor == hand_targets::Anchor::View;
    ik::Vec3 const headNow{targets.body.headWorld.x, targets.body.headWorld.y, targets.body.headWorld.z};
    engine::Basis const& axes = targets.body.rotation;
    ik::Quat const viewNow = ik::FromAxes({axes.forward.x, axes.forward.y, axes.forward.z}, {axes.right.x, axes.right.y, axes.right.z},
        {axes.up.x, axes.up.y, axes.up.z});
    auto yawOf = [](ik::Affine const& a) { return std::atan2(a.m[0][1], a.m[0][0]) * 180.0 / std::numbers::pi; };
    double remainingNow = std::numeric_limits<double>::quiet_NaN();
    {
        std::optional<ue3::Rotator> const facing = player::Rotation(body->pawn);
        std::optional<ue3::Rotator> const wanted = gDesiredRotation.Read<ue3::Rotator>(body->pawn);
        if (facing && wanted) remainingNow = std::remainder((wanted->yaw - facing->yaw) * 360.0 / 65536.0, 360.0);
    }
    if (gNextFrameOn && ridesView && lastTick.valid && lastTick.mesh == mesh) {
        ik::NextFrameInput in;
        in.componentBefore = lastTick.componentToWorld;
        in.componentNow = componentToWorld;
        in.headBefore = lastTick.head;
        in.headNow = headNow;
        in.viewBefore = lastTick.view;
        in.viewNow = viewNow;
        in.scale = ik::NextTickShare(deltaSeconds, gExpectedTick > 0.0 ? gExpectedTick : deltaSeconds);
        // The pawn turns toward its DesiredRotation and stops there (ik::NextYawTurn): the turn's last tick turns what is left.
        if (std::isfinite(remainingNow)) {
            double const lastTurn = std::remainder(yawOf(componentToWorld) - yawOf(lastTick.componentToWorld), 360.0);
            if (auto const yaw = ik::NextYawTurn(lastTurn, remainingNow, in.scale, lastTick.remaining)) {
                in.nextYawRadians = *yaw * std::numbers::pi / 180.0;
            }
        }
        if (auto const toNext = ik::GoalsInNextFrame(in)) {
            for (int side : {kLeft, kRight}) {
                engine::bone_pose::Arm& arm = request.arms[side];
                if (arm.target != engine::bone_pose::Target::Component) continue;
                arm.wrist = ik::Apply(*toNext, arm.wrist);
                if (arm.hasRotation) arm.rotation = ik::Normalize(toNext->rotation * arm.rotation);
            }
            if (request.torso.enabled && !request.torso.goal.relative) {
                request.torso.goal.head = ik::Apply(*toNext, request.torso.goal.head);
                if (request.torso.goal.bodyMoves) request.torso.goal.bodyAt = ik::Apply(*toNext, request.torso.goal.bodyAt);
                ik::Vec3 fwd = ik::Rotate(toNext->rotation, request.torso.goal.forward);
                fwd = fwd - request.body.up * ik::Dot(fwd, request.body.up);
                request.torso.goal.forward = ik::Normalize(fwd, request.torso.goal.forward);
            }
            request.gunShift = ik::Rotate(toNext->rotation, request.gunShift);
            if (request.contact.enabled) {
                for (ik::hand_contact::Capsule& capsule : request.contact.capsules) {
                    capsule.a = ik::Apply(*toNext, capsule.a);
                    capsule.b = ik::Apply(*toNext, capsule.b);
                }
                for (ik::hand_contact::Wall& wall : request.contact.walls) {
                    wall.point = ik::Apply(*toNext, wall.point);
                    wall.normal = ik::Normalize(ik::Rotate(toNext->rotation, wall.normal), wall.normal);
                }
                for (ik::hand_contact::Wall& wall : request.contact.freeWalls) {
                    wall.point = ik::Apply(*toNext, wall.point);
                    wall.normal = ik::Normalize(ik::Rotate(toNext->rotation, wall.normal), wall.normal);
                }
            }
            if (request.bodyScale.Active()) {
                request.bodyScale.pivot = ik::Apply(*toNext, request.bodyScale.pivot);
            }
            ++gNextFramePredicted;
            if (!gNextFrameLogged) {
                gNextFrameLogged = true;
                log::Info("arm IK: the hands' goals go into the frame the mesh is drawn in (the last tick's turn and moves repeated; "
                          "research/84)");
            }
        } else {
            ++gNextFrameRefused;
        }
    }
    gNextFrame = {ridesView, mesh, componentToWorld, headNow, viewNow, remainingNow};
    if (std::isfinite(deltaSeconds) && deltaSeconds > 0.0) {
        // A hitch (a tick past twice the average) counts as twice the average: the next tick after it is an ordinary one.
        gExpectedTick = gExpectedTick > 0.0 ? gExpectedTick + 0.1 * ((std::min)(deltaSeconds, 2.0 * gExpectedTick) - gExpectedTick)
                                            : deltaSeconds;
    }
    if (hands_trace::Running()) {  // `mevr armik trace` (research/84): the goals this frame will draw
        std::array<std::optional<ik::Vec3>, 2> published;
        std::array<int, 2> bones{-1, -1};
        for (int side : {kLeft, kRight}) {
            if (arms[side]) bones[side] = arms[side]->hand;
            if (request.arms[side].target == engine::bone_pose::Target::Component) published[side] = request.arms[side].wrist;
        }
        hands_trace::NoteGoals(mesh, bones, componentToWorld, targets.body, atControllers, published);
    }
    FillForearmTwist(request);
    engine::bone_pose::Publish(std::move(request));
    gStatus = "driving: " + driven;
    gGunAimed = gunAimed;
    gSupportRequested = supportRequested;
}

} // namespace

void LogSeat();  // below, with the seat's measure

void Tick(float deltaSeconds, OverlayMenu const& menu) {
    gOverlayMenu = menu;
    collar_cap::Tick();  // hidden unless the last Drive wanted it
    // The scene's hands are asked for again by every tick that wants them (Drive's head-driven scene): none left over for an
    // on-foot write.
    if (gSceneHandsSet) {
        engine::bone_pose::SetSceneHands(std::nullopt);
        gSceneHandsSet = false;
    }
    if (!view_anchor::BodyHeld()) gHoldScaleLogged = false;
    // The writer wrote the player's pose since the last tick: what was published is being shown.
    std::uint64_t const writes = engine::bone_pose::TotalWrites();
    bool const written = writes != gLastWrites;
    gLastWrites = writes;
    gGunAimed = false;
    if (hands_trace::Running()) {  // the frame just drawn, before this tick's goals (research/84)
        auto const body = PlayerBody();
        auto const seat = vehicle_seat::Current(true);
        hands_trace::Tick(seat ? seat->mesh : body ? body->mesh : nullptr, deltaSeconds);
    }
    if (!gEnabled) {
        gGunAimedAndWritten = false;
        if (engine::bone_pose::Installed() && vehicle_seat::FixedPoseActive()) {
            if (auto const seat = vehicle_seat::Current(false)) {
                DriveSeated(*seat, false);
                LogStatusChange();
                engine::bone_pose::LogFirstWrite();
                return;
            }
        }
        if (gStatus != "off") {
            Stop("off");
            LogStatusChange();
        }
        return;
    }
    Drive(deltaSeconds);
    LogSeat();
    gGunAimedAndWritten = gGunAimed && written;
    LogStatusChange();
    engine::bone_pose::LogFirstWrite();
}

bool RightHandAimsGun() {
    return gGunAimedAndWritten;
}

bool SupportRequested() {
    return gEnabled && gSupportRequested;
}

bool GunCanChangeHands() {
    return gEnabled && gGunCanChangeHands;
}

std::optional<double> TorsoYaw() {
    if (!gEnabled) {
        return std::nullopt;
    }
    return body_follow::Yaw();
}

bool Toggle() {
    gEnabled = !gEnabled;
    return gEnabled;
}

void SetEnabled(bool on) {
    gEnabled = on;
}

bool FirstPerson() {
    return gFirstPersonMs != 0 && GetTickCount64() - gFirstPersonMs <= 500;
}

std::optional<ik::Vec3> AnimatedHeadComponent() {
    auto const animated = engine::bone_pose::AnimatedHead();
    if (!animated) {
        return std::nullopt;
    }
    // Unscaled: the caller scales it about the floor under the head where the scene has Shepard (StandingAt), which can be metres
    // from the view and above the pawn's own floor; about the view's pivot it rose and moved off (research/69 "The view that
    // floated", 2026-11-13).
    return *animated;
}

std::optional<SeatUpright> SeatUprightHeadComponent() {
    auto const animated = engine::bone_pose::AnimatedPose();
    if (!animated || !gSkeleton || !gSkeleton->torso || gSkeleton->torso->spine.empty() || gSkeleton->head < 0) {
        return std::nullopt;
    }
    SkeletonInfo const& info = *gSkeleton;
    std::vector<ik::Transform> const& pose = animated->pose;
    int const bottom = info.torso->spine.front();
    int const count = static_cast<int>(pose.size());
    if (count != info.boneCount || bottom < 0 || bottom >= count || info.head >= count ||
        static_cast<int>(info.bones.parents.size()) != count) {
        return std::nullopt;
    }
    // The spine's length: each bone's length from the head up its parents to the bottom joint.
    double length = 0.0;
    int bone = info.head;
    for (int guard = 0; bone != bottom && bone >= 0 && guard < count; ++guard) {
        int const parent = info.bones.parents[static_cast<std::size_t>(bone)];
        if (parent < 0) {
            return std::nullopt;  // the head isn't below the bottom spine joint
        }
        length += ik::Length(pose[static_cast<std::size_t>(bone)].translation - pose[static_cast<std::size_t>(parent)].translation);
        bone = parent;
    }
    if (bone != bottom || !(length > 1.0)) {
        return std::nullopt;
    }
    SeatUpright out;
    out.bottom = pose[static_cast<std::size_t>(bottom)].translation;
    out.upright = out.bottom + ik::Vec3{0.0, 0.0, length};  // the component's up (UE3: +Z)
    out.animated = pose[static_cast<std::size_t>(info.head)].translation;
    return out;
}

void SetSceneArms(SceneArms mode, std::optional<double> nearM, std::optional<double> farM, std::optional<double> swingS) {
    gSceneArms = mode;
    if (swingS && std::isfinite(*swingS) && *swingS >= 0.0) gSceneSwingS = *swingS;
    if (nearM && std::isfinite(*nearM) && *nearM >= 0.0) gSceneNearM = *nearM;
    if (farM && std::isfinite(*farM) && *farM >= 0.0) gSceneFarM = *farM;
    if (gSceneFarM < gSceneNearM + 0.01) gSceneFarM = gSceneNearM + 0.01;
}

SceneArms SceneArmsMode() {
    return gSceneArms;
}

void SetSceneLegs(bool on) {
    gSceneLegs = on;
}

bool SceneLegsOn() {
    return gSceneLegs;
}

std::string SceneArmsStatus() {
    return std::format("{} (the face's goal within {:.2f} m of the animated mouth, the animation's place past {:.2f} m, a swing "
                       "between them at least {:.2f} s)",
        gSceneArms == SceneArms::Blend ? "blend" : "carry", gSceneNearM, gSceneFarM, gSceneSwingS);
}

double BodyScaleNow() {
    return gLastBodyScale.Active() ? gLastBodyScale.s : 1.0;
}

std::optional<ik::Vec3> AnimatedHeadScaledAboutView() {
    auto const animated = AnimatedHeadComponent();
    if (!animated) {
        return std::nullopt;
    }
    return gLastBodyScale.Active() ? ik::body_scale::Apply(gLastBodyScale, *animated) : *animated;
}

std::optional<HandsPlaced> MeasureHands() {
    vr::controllers::State const controllers = vr::controllers::Latest();
    auto const frame = view_anchor::BodyFrame();
    auto const body = PlayerBody();
    if (!controllers.active || !frame || !body) {
        return std::nullopt;
    }
    SkeletonInfo const* const info = Skeleton(body->mesh);
    if (info == nullptr || static_cast<int>(engine::skeleton::SpaceBases(body->mesh).size()) != info->boneCount) {
        return std::nullopt;
    }
    XrPosef const& head = frame->head;
    ik::Quat const toHead = ik::Conjugate({head.orientation.x, head.orientation.y, head.orientation.z, head.orientation.w});
    HandsPlaced out;
    for (int side : {kLeft, kRight}) {
        vr::controllers::Hand const& tracked = side == kLeft ? controllers.left : controllers.right;
        auto const& chain = info->arms[side];
        if (!tracked.gripValid || !chain || chain->hand < 0) {
            continue;
        }
        auto const world = engine::skeleton::BoneLocation(body->mesh, chain->hand, engine::skeleton::Space::World);
        if (!world) {
            continue;
        }
        XrVector3f const wrist = engine::ToTracking(*frame, *world);
        XrVector3f const& grip = tracked.grip.position;
        out.valid[side] = true;
        out.fromGripM[side] = std::hypot(wrist.x - grip.x, wrist.y - grip.y, wrist.z - grip.z);
        // In the head's own axes (OpenXR: -Z ahead, +X right, +Y up): inside 35 degrees each way (tan 35 = 0.70), clear of the
        // picture's edge (a wrist at 43 degrees down was in a 45-degree field, cut off at the snapshot's bottom).
        ik::Vec3 const v = ik::Rotate(toHead, {wrist.x - head.position.x, wrist.y - head.position.y, wrist.z - head.position.z});
        out.inView[side] = v.z < -0.05 && std::abs(v.x) <= -0.70 * v.z && std::abs(v.y) <= -0.70 * v.z;
    }
    if (!out.valid[kLeft] && !out.valid[kRight]) {
        return std::nullopt;
    }
    return out;
}

// A seat as drawn (research/76 section 12), in tracking space (metres): Shepard's head bone against the eyes, his hips against the
// point under the eyes, his ankles' height under the eyes, and each seated leg's shape. Nullopt: not seated by the seated body.
struct SeatPlaced {
    double headToEyesM = 0.0;
    double hipsFlatFromEyesM = 0.0;
    double hipsBelowEyesM = 0.0;
    std::array<double, 2> anklesBelowEyesM{};
    std::array<char const*, 2> shapes{"-", "-"};
};

std::optional<SeatPlaced> MeasureSeat() {
    auto const frame = view_anchor::Current();
    auto const body = PlayerBody();
    if (!gLegsSeated || !frame || !body) {
        return std::nullopt;
    }
    SkeletonInfo const* const info = Skeleton(body->mesh);
    if (info == nullptr || info->head < 0 || !info->legs[kLeft] || !info->legs[kRight] ||
        static_cast<int>(engine::skeleton::SpaceBases(body->mesh).size()) != info->boneCount) {
        return std::nullopt;
    }
    auto const at = [&](int bone) -> std::optional<XrVector3f> {
        auto const world = engine::skeleton::BoneLocation(body->mesh, bone, engine::skeleton::Space::World);
        if (!world) return std::nullopt;
        return engine::ToTracking(*frame, *world);
    };
    auto const head = at(info->head);
    auto const hipL = at(info->legs[kLeft]->upper);
    auto const hipR = at(info->legs[kRight]->upper);
    auto const ankleL = at(info->legs[kLeft]->hand);
    auto const ankleR = at(info->legs[kRight]->hand);
    if (!head || !hipL || !hipR || !ankleL || !ankleR) {
        return std::nullopt;
    }
    XrVector3f const& eyes = frame->head.position;  // OpenXR: +Y up
    SeatPlaced out;
    out.headToEyesM = std::hypot(head->x - eyes.x, head->y - eyes.y, head->z - eyes.z);
    double const hx = 0.5 * (hipL->x + hipR->x);
    double const hy = 0.5 * (hipL->y + hipR->y);
    double const hz = 0.5 * (hipL->z + hipR->z);
    out.hipsFlatFromEyesM = std::hypot(hx - eyes.x, hz - eyes.z);
    out.hipsBelowEyesM = eyes.y - hy;
    out.anklesBelowEyesM = {eyes.y - ankleL->y, eyes.y - ankleR->y};
    if (auto const legs = engine::bone_pose::LatestSeatedLegs()) {
        for (int side : {kLeft, kRight}) {
            if (legs->used[side]) out.shapes[side] = ik::seated_body::LegShapeName(legs->shapes[side]);
        }
    }
    return out;
}

std::string SeatJson() {
    auto const s = MeasureSeat();
    if (!s) {
        return "null";
    }
    return std::format("{{\"headToEyesM\": {:.3f}, \"hipsFlatFromEyesM\": {:.3f}, \"hipsBelowEyesM\": {:.3f}, \"anklesBelowEyesM\": [{:.3f}, "
                       "{:.3f}], \"legs\": [\"{}\", \"{}\"]}}",
        s->headToEyesM, s->hipsFlatFromEyesM, s->hipsBelowEyesM, s->anklesBelowEyesM[0], s->anklesBelowEyesM[1], s->shapes[0], s->shapes[1]);
}

std::uint64_t gSeatLogMs = 0;
void LogSeat() {
    if (!gLegsSeated) {
        return;
    }
    std::uint64_t const now = GetTickCount64();
    if (now - gSeatLogMs < 2000) {
        return;
    }
    gSeatLogMs = now;
    if (auto const s = MeasureSeat()) {
        log::Info("arm IK: seated: Shepard's head bone {:.2f} m from your eyes; his hips {:.2f} m from under them, {:.2f} m below; ankles "
                  "{:.2f} and {:.2f} m below; legs {} and {} (the Mako's seated body, research/76 section 12)",
            s->headToEyesM, s->hipsFlatFromEyesM, s->hipsBelowEyesM, s->anklesBelowEyesM[0], s->anklesBelowEyesM[1], s->shapes[0], s->shapes[1]);
    }
}

std::string HandsJson() {
    auto const h = MeasureHands();
    if (!h) {
        return "null";
    }
    // `heldOffM`: how far hand contact held the drawn hand off its goal (a wall, a person), so the scene audit does not read a hand
    // stopped at a wall as the body away from the player (veetor_door 2026-12-06: the right hand held 0.35 m at a door's wall).
    std::array<double, 2> const held = hand_contact::HeldOffM();
    auto side = [&](int s) {
        return h->valid[s] ? std::format("{{\"fromGripM\": {:.2f}, \"inView\": {}, \"heldOffM\": {:.2f}}}", h->fromGripM[s],
                                 h->inView[s] ? "true" : "false", held[static_cast<std::size_t>(s)])
                           : std::string("null");
    };
    // For the scene audit's authored-motion rule (research/76 section 3.4): the drawn chest (the top of the spine) in the drawn head
    // bone's frame (component units), which no solve of ours changes (the torso turns the upper body rigidly), and each controller's
    // grip in the head's axes (metres): with the player's head and hands still, a chest that moves against the head is authored.
    std::string chest = "null";
    std::string grips = "null";
    if (auto const body = PlayerBody()) {
        SkeletonInfo const* const info = Skeleton(body->mesh);
        std::span<engine::skeleton::BoneAtom const> const bases = engine::skeleton::SpaceBases(body->mesh);
        if (info != nullptr && info->torso && !info->torso->spine.empty() && info->head >= 0 &&
            static_cast<int>(bases.size()) == info->boneCount) {
            ik::Transform const head = engine::skeleton::ToTransform(bases[static_cast<std::size_t>(info->head)]);
            ik::Transform const top = engine::skeleton::ToTransform(bases[static_cast<std::size_t>(info->torso->spine.back())]);
            ik::Vec3 const c = ik::Apply(ik::Inverse(head), top.translation);
            chest = std::format("[{:.2f}, {:.2f}, {:.2f}]", c.x, c.y, c.z);
        }
        vr::controllers::State const controllers = vr::controllers::Latest();
        if (auto const frame = view_anchor::BodyFrame(); frame && controllers.active && controllers.left.gripValid && controllers.right.gripValid) {
            XrPosef const& head = frame->head;
            ik::Quat const toHead = ik::Conjugate({head.orientation.x, head.orientation.y, head.orientation.z, head.orientation.w});
            auto inHead = [&](XrVector3f const& p) {
                ik::Vec3 const v = ik::Rotate(toHead, {p.x - head.position.x, p.y - head.position.y, p.z - head.position.z});
                return std::format("[{:.3f}, {:.3f}, {:.3f}]", v.x, v.y, v.z);
            };
            grips = std::format("[{}, {}]", inHead(controllers.left.grip.position), inHead(controllers.right.grip.position));
        }
    }
    return std::format("{{\"firstPerson\": {}, \"left\": {}, \"right\": {}, \"chestInHead\": {}, \"gripsInHead\": {}, \"seat\": {}}}",
        FirstPerson() ? "true" : "false", side(kLeft), side(kRight), chest, grips, SeatJson());
}

std::string SceneHandsJson() {
    auto const sample = engine::bone_pose::LatestSceneHands();
    auto const body = PlayerBody();
    if (!sample || !body || (!sample->used[kLeft] && !sample->used[kRight])) {
        return "null";
    }
    constexpr double kUnitsPerMeter = 100.0;
    double const s = sample->scale > 0.0 && std::isfinite(sample->scale) ? sample->scale : 1.0;
    auto side = [&](int i) {
        if (!sample->used[i]) {
            return std::string("null");
        }
        ik::scene_hands::Result const& r = sample->sides[i];
        char const* const source = r.faceWeight >= 0.999 ? "face" : r.faceWeight <= 0.001 ? "place" : "blend";
        return std::format("{{\"source\": \"{}\", \"faceWeight\": {:.2f}, \"fromMouthM\": {:.2f}, \"toDrivenMouthM\": {:.2f}, "
                           "\"clamped\": {}, \"shortM\": {:.2f}, \"targetWeight\": {:.2f}}}",
            source, r.faceWeight, r.fromMouth * s / kUnitsPerMeter, r.toDrivenMouth * s / kUnitsPerMeter, r.clamped ? "true" : "false",
            r.placeShort * s / kUnitsPerMeter, ik::scene_hands::WeightOf(r.targetProgress));
    };
    // The drawn mouth (the written head bone, scaled as drawn) and the props hanging on his mesh: each one's place against
    // where its bone and offset put it this frame (the glass riding the hand the writer posed, or a frame behind) and its
    // distance from the drawn mouth.
    std::span<engine::skeleton::BoneAtom> const bases = engine::skeleton::SpaceBases(body->mesh);
    ik::Affine const toWorld = engine::skeleton::LocalToWorld(body->mesh);
    std::optional<ik::Vec3> mouth;
    if (sample->head >= 0 && static_cast<std::size_t>(sample->head) < bases.size()) {
        ik::Transform const head = engine::skeleton::ToTransform(bases[static_cast<std::size_t>(sample->head)]);
        mouth = ik::TransformPoint(toWorld, ik::Apply(head, sample->mouthInHead));
    }
    std::string props;
    SkeletonInfo const* const info = Skeleton(body->mesh);
    for (engine::skeleton::Attached const& a : engine::skeleton::Attachments(body->mesh, 12)) {
        if (!ue3::IsA(a.component, gScenePrimitive) || a.attachment.bone < 0 ||
            static_cast<std::size_t>(a.attachment.bone) >= bases.size()) {
            continue;
        }
        ik::Vec3 const at = ik::TransformPoint(engine::skeleton::LocalToWorld(a.component), {});
        ik::Transform const bone = engine::skeleton::ToTransform(bases[static_cast<std::size_t>(a.attachment.bone)]);
        ik::Vec3 const expected = ik::TransformPoint(toWorld, ik::Apply(ik::Compose(a.attachment.relative, bone), {}));
        std::string const boneName = info != nullptr && static_cast<std::size_t>(a.attachment.bone) < info->bones.names.size()
            ? info->bones.names[static_cast<std::size_t>(a.attachment.bone)]
            : std::string("?");
        std::string name = ue3::runtime::FullName(a.component);
        if (name.size() > 80) name = name.substr(name.size() - 80);
        for (char& c : name) {
            if (c == '"' || c == '\\') c = '\'';
        }
        // Which hand holds it (the bone at or under a hand bone): ME2's armour hangs on the chest, its glass on a finger.
        char const* held = "null";
        if (info != nullptr) {
            for (int walk = a.attachment.bone, guard = 0; walk >= 0 && guard < 256 && static_cast<std::size_t>(walk) < info->bones.parents.size();
                 walk = info->bones.parents[static_cast<std::size_t>(walk)], ++guard) {
                if (info->arms[kLeft] && walk == info->arms[kLeft]->hand) { held = "\"left\""; break; }
                if (info->arms[kRight] && walk == info->arms[kRight]->hand) { held = "\"right\""; break; }
            }
        }
        props += std::format("{}{{\"component\": \"{}\", \"bone\": \"{}\", \"hand\": {}, \"lagM\": {:.3f}, \"fromMouthM\": {}}}",
            props.empty() ? "" : ", ", name, boneName, held, ik::Length(at - expected) / kUnitsPerMeter,
            mouth ? std::format("{:.2f}", ik::Length(at - *mouth) / kUnitsPerMeter) : std::string("null"));
    }
    return std::format("{{\"applied\": {}, \"left\": {}, \"right\": {}, \"writes\": {}, \"props\": [{}]}}",
        sample->applied ? "true" : "false", side(kLeft), side(kRight), sample->writes, props);
}

bool Enabled() {
    return gEnabled;
}

std::string const& Status() {
    return gStatus;
}

char const* HandSource() {
    return hand_targets::Name(gSource);
}

void LogStats() {
    if (gEnabled) {
        log::Info("    arm IK: {} (hand source {}); the hands' goals in the drawn frame: {} ({} ticks predicted, {} refused by the limits)",
            gStatus, hand_targets::Name(gSource), gNextFrameOn ? "on" : "off", gNextFramePredicted, gNextFrameRefused);
        body_follow::LogStats();
        collar_cap::LogStats();
    }
    engine::bone_pose::LogStats();
}

std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string verb;
    std::string rule;
    words >> verb >> rule;
    namespace bp = engine::bone_pose;
    if (verb == "next") {  // `mevr armik next [on|off]` (research/84): the goals in the frame the mesh is drawn in
        if (rule == "on" || rule == "off") {
            gNextFrameOn = rule == "on";
            log::Info("arm IK: the hands' goals in the drawn frame {} (the console)", gNextFrameOn ? "on" : "off (the broken run)");
        }
        return std::format("arm IK: the hands' goals in the drawn frame {}; {} ticks predicted, {} refused by the limits",
            gNextFrameOn ? "on" : "off", gNextFramePredicted, gNextFrameRefused);
    }
    if (verb == "twist") {  // `mevr armik twist [on|off|auto]` (research/14 "The forearm's twist"): off is the measured broken run
        if (rule == "on" || rule == "off" || rule == "auto") {
            gForearmTwistOverride = rule == "auto" ? -1 : rule == "on" ? 1 : 0;
            log::Info("arm IK: the forearm's twist {} (the console)", rule == "auto" ? "as [Hands] forearmTwist says" : rule == "on" ? "on" : "off (the broken run: the whole roll at the wrist)");
        }
        constexpr double kDeg = 180.0 / std::numbers::pi;
        std::string text = std::format("arm IK: the forearm's twist {} ([Hands] forearmTwist {})",
            (gForearmTwistOverride >= 0 ? gForearmTwistOverride != 0 : hand_calibration::ForearmTwist()) ? "on" : "off",
            hand_calibration::ForearmTwist() ? 1 : 0);
        auto const samples = bp::LatestForearmTwist();
        for (int side : {kLeft, kRight}) {
            auto const& t = samples[static_cast<std::size_t>(side)].result;
            if (!samples[static_cast<std::size_t>(side)].valid || !t.measured) {
                text += std::format("; {} not measured ({})", side == kLeft ? "left" : "right", t.why != nullptr ? t.why : "not driven");
                continue;
            }
            text += std::format("; {}: {:.0f} deg added (the hand {:.0f} from the neutral grip, animated {:.0f}), twist bones {:.0f}/{:.0f}, the wrist {:.0f}",
                side == kLeft ? "left" : "right", t.added * kDeg, t.hand * kDeg, t.animated * kDeg, t.turned[0] * kDeg, t.turned[1] * kDeg,
                t.atWrist * kDeg);
        }
        return text;
    }
    if (verb == "halfturn") {  // `mevr armik halfturn [on|off]` (research/29 "The turn past half a circle")
        if (rule == "on" || rule == "off") {
            bp::SetHalfTurnMemory(rule == "on");
            log::Info("arm IK: the body's turn past half a circle {} (the console)",
                rule == "on" ? "goes on the way it went" : "takes the short side (the broken run)");
        }
        return std::format("arm IK: the body's turn past half a circle {}",
            bp::HalfTurnMemory() ? "goes on the way it went" : "takes the short side (off)");
    }
    if (verb == "bounds") {  // `mevr armik bounds [on|off]`: the held weapon's box padded like the body's, and whether it is drawn
        if (rule == "on" || rule == "off") {
            gAttachedBounds = rule == "on";
            log::Info("body bounds: the held weapon and what hangs on the body {} (the console)", gAttachedBounds ? "padded" : "not padded (the broken run)");
        }
        std::string text = std::format("body bounds: the held weapon and what hangs on the body {}", gAttachedBounds ? "padded" : "not padded");
        ue3::Object* const mesh = weapon::HeldMesh();
        if (mesh == nullptr) {
            return text + "; no weapon in the hand";
        }
        ue3::Object* const pawn = player::Pawn(player::Controller());
        ue3::Object* const world = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? gActorWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
        auto const now = world != nullptr ? gWorldTimeSeconds.Read<float>(world) : std::nullopt;
        auto const drawn = gPrimitiveLastRender.Read<float>(mesh);
        void const* const bounds = gPrimitiveBounds.Address(mesh);  // BoxExtent is a field of the Bounds struct, not of the mesh
        auto const extent = bounds != nullptr ? gPrimitiveExtent.Read<ue3::Vector>(bounds) : std::nullopt;
        text += std::format("; the weapon's mesh {}", ue3::runtime::FullName(mesh));
        if (extent) text += std::format(", its box {:.1f} x {:.1f} x {:.1f} units", 2 * extent->x, 2 * extent->y, 2 * extent->z);
        if (now && drawn) text += std::format(", drawn {:.2f} s ago", *now - *drawn);
        return text;
    }
    if (verb == "trace") {  // `mevr armik trace <seconds> [label]` (research/84)
        std::string rest;
        std::getline(words, rest);
        return hands_trace::Command(rule + rest);
    }
    if (verb != "step") {
        return "usage: mevr armik step [off|camera] [units] | next [on|off] | bounds [on|off] | trace <seconds> [label]";
    }
    bp::StepSettings settings = bp::GetStepSettings();
    if (!rule.empty()) {
        if (rule == "off") {
            settings.rule = bp::StepRule::Off;
        } else if (rule == "camera") {
            settings.rule = bp::StepRule::Camera;
        } else {
            return "usage: mevr armik step [off|camera] [units]";
        }
        if (double units = 0.0; words >> units && std::isfinite(units) && units > 0.0) {
            settings.units = units;
        }
        bp::SetStepSettings(settings);
        log::Info("arm IK: steps between the goals and the write: rule {}, past {:.1f} units (the console)", bp::StepRuleName(settings.rule),
            settings.units);
    }
    bp::StepStats const stats = bp::GetStepStats();
    return std::format("arm IK steps: rule {}, past {:.1f} units; {} steps in {} writes (the camera's bone up to {:.1f} units, the mesh up to "
                       "{:.1f}; by the bone's move: {} under 1 unit, {} 1-5, {} 5-20, {} past 20), {} solved in the goals' frame",
        bp::StepRuleName(settings.rule), settings.units, stats.steps, stats.writes, stats.maxAnchorUnits, stats.maxComponentUnits,
        stats.byAnchor[0], stats.byAnchor[1], stats.byAnchor[2], stats.byAnchor[3], stats.corrected);
}

void Shutdown() {
    gMenuBody.Clear();
    hands_trace::Shutdown();
    gNextFrame = {};
    gNextFrameOn = true;
    gNextFramePredicted = gNextFrameRefused = 0;
    gExpectedTick = 0.0;
    gNextFrameLogged = false;
    gBodyTrackingSpace.reset();
    hand_targets::ResetTracking();
    gOverlayMenu = {};
    engine::bone_pose::Clear();
    RestoreBodyBounds();
    gHoldScaleLogged = false;
    gEnabled = false;
    gGunAimed = gGunAimedAndWritten = false;
    gSupportRequested = false;
    gLastWrites = 0;
    gStatus = "off";
    gLastLoggedStatus.clear();
    gSource = hand_targets::Source::None;
    gSkeleton.reset();
    gLayout = {};
    gAnatomy = {};
    gAnatomyTried = {};
    gLoggedGrip.reset();
    gIkTree = nullptr;
    gIkControl = nullptr;
    gIkSearched = false;
    body_follow::Shutdown();
    collar_cap::Shutdown();
    fingers::Shutdown();
    gLoggedAnchor = hand_targets::Anchor::None;
    gLoggedScale = 0.0;
}

} // namespace mevr::game::arm_ik
