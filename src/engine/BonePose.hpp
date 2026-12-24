// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/ArmPose.hpp"
#include "core/ik/BasePose.hpp"
#include "core/ik/BodyScale.hpp"
#include "core/ik/Fingers.hpp"
#include "core/ik/GoalStep.hpp"
#include "core/ik/GunKick.hpp"
#include "core/ik/HandContact.hpp"
#include "core/ik/SceneHands.hpp"
#include "core/ik/SeatedBody.hpp"
#include "core/ik/TorsoPose.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace mevr::ue3 {
struct Object;
}

namespace mevr::hook {
class Context;
}

// VRIK route 2 (research/14): arm IK written into the player's pose after the animation, before
// anything shows it. USkeletalMeshComponent::UpdateSkelPose (LE1 0x592440) blends the AnimTree into
// LocalAtoms, composes them into SpaceBases (component space) and applies the skeletal controls
// (ComposeSkeleton, 0x580A60). Everything that shows the pose reads SpaceBases afterwards: the
// render data update and attachments in UpdateTransform, GetBoneMatrix, sockets. A post-hook on it
// rewrites the arm chains in SpaceBases (core/ik/ArmPose), carrying every bone below each upper
// arm along rigidly, so fingers and anything on the hand follow, except the forearm's twist bones, which take their share of the
// hand's roll about the forearm (core/ik/ForearmTwist, research/14 "The forearm's twist").
//
// The game thread publishes what to write (Publish); the hook only reads it, and writes nothing
// unless the mesh, its owner, the world, its bone count and the chain's bone names all still
// match and the request is recent (a level load runs no mod tick in between). The owner
// (ActorComponent.Owner), the world (engine::World()) and the bones come through our reflection
// layer (research/34, stage 3), resolved on the game thread and only read by the hook.
namespace mevr::engine::bone_pose {

enum class Target {
    Off,        // the animation keeps this arm
    Component,  // `wrist` is a component-space point
    Chest,      // `wrist` is (forward, outward, up) from the shoulders' midpoint, in arm lengths (desktop test)
};

struct Arm {
    Target target = Target::Off;
    ik::ArmChain chain;          // set for every arm found, even when Off (Chest uses both shoulders)
    std::uint64_t keys[3] = {};  // RefSkeleton names of the upper arm, forearm and hand
    ik::Vec3 wrist;
    bool hasRotation = false;
    ik::Quat rotation;  // the hand bone's component-space rotation
    // The wrist target's distance from the shoulder (after the torso and clavicle moved it) is
    // scaled by this: arm-length calibration (the player's full reach is Shepard's). 1: none.
    double reachScale = 1.0;
    // The hand's thumb side in its bone's axes (AnatomyInHand * +Y, game/arm_ik): with Request::forearmTwist the roll the hand's
    // rotation adds about the forearm is spread along the chain's twist bones (core/ik/ForearmTwist). Without it: none.
    bool hasThumb = false;
    ik::Vec3 thumbInHand;
};

// The upper body under the headset (core/ik/TorsoPose), solved before the arms so they reach
// from where the shoulders end up.
struct Torso {
    bool enabled = false;
    ik::TorsoChain chain;
    std::vector<std::uint64_t> keys;  // RefSkeleton names: the spine bones, then both clavicles (0: none)
    ik::TorsoGoal goal;               // component space
    bool collars = true;              // clavicles shrug toward far hand targets (ik::PoseCollar)
};

// The support grip (game/support_grip): the right hand holds a gun that has a place for the left
// hand. Both arms must target Component and the right hand have a rotation (the gun's aim). The
// writer then measures how far the left hand's goal (after reach scaling, as it will be written)
// is from that place (SupportSample), and with `blend` > 0 holds the gun with both hands: the
// barrel swings toward the left hand (ik::TwoHandRotation, `twoHandAim`) and the left wrist goes
// to the foregrip on the gun as written, not where the animation had the gun.
struct Support {
    bool enabled = false;
    ik::Transform foregrip;    // the left hand bone in the right hand bone's axes (translation unscaled)
    bool hasRotation = false;  // foregrip.rotation is the left hand's on the gun; else the controller's
    // The span from the right hand to the foregrip runs along the gun (a rifle's foregrip), so the
    // two hands define the barrel. False (a pistol cupped from below): the right hand keeps aiming.
    bool twoHandAim = true;
    double blend = 0.0;          // 0 one-handed .. 1 both hands
    double unitsPerMeter = 50.0;  // written units per meter of left-controller motion (distance in meters)
    double minSpanMeters = 0.08;  // hands closer than this define no axis: no hold
    // The grab zone (ik::MakeSupportZone, 2026-10-22): the gun's barrel and muzzle in the right hand
    // bone's axes (game/weapon's grip), and how far the capsule reaches ahead of the right hand and past
    // the muzzle (meters of left-controller motion). Without a barrel: the foregrip alone, as before.
    bool hasGun = false;
    ik::Vec3 barrel;
    ik::Vec3 muzzle;
    double frontMeters = 0.10;
    double pastMeters = 0.10;
    // The gun's top in the right hand bone's axes (ik::GunUpInHand; the roll arm IK gives the gun): with it the
    // writer also measures the left goal's place above and beside the bore (SupportSample::upMeters, sideMeters,
    // the vent's receiver zone, core/ik/Vent).
    bool hasUp = false;
    ik::Vec3 up;
    // + 1 for each new hold (0: not held). The drawn left hand goes to the foregrip wherever the hand took hold (2026-12-11).
    std::uint32_t hold = 0;
    // Two-hand aim's line (the owner, 2026-12-24; research/133): the left controller's grip from the right one's (`line`, any
    // length, `lineMeters` apart in tracking space), and what is turned onto it (`lineAxis`): the barrel, or with the guided
    // calibration (`calibrated`) the calibrated left grip from the right one, so the pose the player calibrated keeps its aim.
    // Both in the right hand bone's axes, measured every tick against that tick's right hand (its hold eases from the
    // one-handed to the rifle's over the grab). Without it (no tracked controllers) the foregrip goes on the wrists' line.
    bool hasLine = false;
    double lineMeters = 0.0;
    ik::Vec3 line;
    ik::Vec3 lineAxis;
    bool calibrated = false;
};

// Fingers that follow the controllers (game/fingers, research/43): after the arms are solved, each enabled hand's
// finger joints turn by `curl` x `fullCurlDegrees` about their measured flexion axes (core/ik/Fingers), carrying
// what hangs below them, inside the same SpaceBases write. The bones are checked by name on every call like the
// chains'; a hand whose names changed is skipped (logged as a rejection).
struct FingerHand {
    bool enabled = false;
    ik::fingers::HandBones bones;
    std::array<std::uint64_t, ik::fingers::kMaxBones> keys{};  // RefSkeleton names of bones.All(), in that order
    int keyCount = 0;
    ik::fingers::HandAxes axes;
    ik::fingers::Curl curl;  // -1..1 per finger (negative extends)
};
struct Fingers {
    std::array<FingerHand, 2> hands;  // 0 left, 1 right
    double fullCurlDegrees = 70.0;
};

// A shot's visual kick of the held gun (game/gun_kick, research/24 section 8). Applied to the right hand's goal after the
// support grip tied the hands (its grab zone, its two-hand aim and the vent's receiver zone see the gun where the controller
// holds it) and before the arms are solved: the hand, and the gun on it, turns muzzle up by `angleRadians` toward the gun's top
// (about the hand bone) and moves `backUnits` back along the barrel (ik::gun_kick::HandMotion); a left hand on the gun moves with
// it as far as the support grip holds. What was written goes to WrittenGunKicks, for readers of the drawn gun (game/weapon).
struct GunKick {
    bool enabled = false;
    ik::Vec3 barrel;  // the gun's barrel in the right hand bone's axes (game/weapon's grip)
    ik::Vec3 up;      // its top in the same axes (ik::GunUpInHand)
    double angleRadians = 0.0;
    double backUnits = 0.0;  // component units
};

// Hand contact with other characters (game/hand_contact, core/ik/HandContact, research/73): the people near the player as
// capsules from their own bones, in this request's component space and scaled world (like the goals; the writer unscales
// them with the goals). Each enabled hand's final goal (after the support grip, the sight shift and the gun kick) is a sphere
// of `handRadius` pushed out of them right before the arm is solved, so the drawn hand stops at a body and slides along it
// while the controller goes on. A left hand the support grip holds on the gun moves with the right instead (the gun is one
// thing). Nobody is moved.
// The gun in the player's LEFT hand (research/89, core/ik/HandMirror; ported from the left-hand-mode branch's research/61). The
// game's animations hang every gun on Prop01 under the right wrist, so the request is made as for a right hand, in ROLE order:
// `arms[0]` (Shepard's left arm) holds the gun hand's goal with the rotation a RIGHT hand holding the gun there would have,
// `arms[1]` (Shepard's right arm) the free hand's goal and its own rotation; `support`, `gunShift`, `gunKick` and `contact` as
// for a right hand. The writer swaps the two goals into role order, runs the support grip, the shift, the kick and the contact
// as it always does, then mirrors the hands in the gun's plane of symmetry: Shepard's left wrist goes to the gun hand's goal, his
// left hand the mirror image of the right hand that would hold the gun there; the gun (`gunBones`: Prop01 and what hangs on it,
// LHIK included) where that right hand would carry it; his right hand on the mirrored foregrip as far as the support grip
// holds, else at its own goal. Off: nothing of this runs. Checked by the bones' names like the chains'.
inline constexpr int kMaxGunBones = 16;
struct Mirror {
    bool enabled = false;
    ik::Quat anatomyLeft;   // each hand's anatomical frame in its bone's axes (core/ik/HandFrame's AnatomyInHand)
    ik::Quat anatomyRight;
    ik::Vec3 barrel;  // the gun in the right hand bone's axes (game/weapon's grip): its barrel, its top (ik::GunUpInHand),
    ik::Vec3 up;      // its muzzle (unscaled units)
    ik::Vec3 muzzle;
    std::array<int, kMaxGunBones> gunBones{};  // parents first; gunBones[0] hangs on the right hand bone
    std::array<std::uint64_t, kMaxGunBones> gunKeys{};
    int gunCount = 0;
};

// What the writer did with Request::mirror on its last write, within half a second: the right hand bone the gun hangs on as
// written (component space, scaled like the pose, in the call's frame), for readers measuring the gun in that hand (game/weapon's
// grip, the support grip's foregrip), since Shepard's own right hand is on the foregrip or free then.
std::optional<ik::Transform> MirroredGunHand(ue3::Object const* mesh);

//   The gun (research/73 section 5, 2026-11-24): with `gun` the right hand's palm and the gun it holds are one rigid thing pushed
// out of the people and out of `walls` (the surfaces game/hand_contact's traces found along the arm and the gun this tick), so a
// barrel stops at a body or a wall instead of the hand alone; the shots follow the drawn gun (game/weapon takes only the kick
// back out). With `otherHand` the free left hand also stops at the gun (not while the support grip holds it or blends out).
struct Contact {
    bool enabled = false;
    std::vector<ik::hand_contact::Capsule> capsules;
    double handRadius = 0.0;  // component units
    std::array<bool, 2> hands{true, true};
    bool gun = false;
    ik::Vec3 gunBarrel;       // the bore's direction in the right hand bone's axes (game/weapon's grip)
    ik::Vec3 gunMuzzle;       // the muzzle from the right hand bone, in its axes, unscaled (as Support::muzzle)
    double gunRadius = 0.0;   // component units (the scaled world, like handRadius)
    std::vector<ik::hand_contact::Wall> walls;  // component space, the scaled world (like the capsules)
    // The other hand's (the one that is not the gun hand; research/104 section 4): the surfaces its arm's line met between the
    // shoulder and its palm, each holding the palm off (Wall::palm). The gun hand's are `walls`, with or without a gun.
    std::vector<ik::hand_contact::Wall> freeWalls;
    bool otherHand = false;
};

// A leg (ik::FindLegChain: hip, knee, ankle) posed by the same two-bone solve as an arm: the ankle to `ankle`, the knee
// bending toward `knee` (component space). The Mako's seated driver (research/47 "Shepard in the seat").
struct Leg {
    bool enabled = false;
    ik::ArmChain chain;
    std::uint64_t keys[3] = {};  // RefSkeleton names of the hip, knee and ankle
    ik::Vec3 ankle;
    ik::Vec3 knee;
    // Standing under the body instead (research/69 "The legs under the player"): the ankle straight under the hip as the
    // torso left it, `floorUp` above the floor of the animated pose moved with the body (the torso's body shift), the knee
    // bending forward; `ankle` and `knee` are not read. `weight` blends from the animated leg (0) to that (1): the script's
    // walk animation plays in place under a player whose view is away from the pawn, and is kept while the view moves.
    bool stand = false;
    double floorUp = 9.0;  // the ankle bone's height above the floor (component units)
    double weight = 1.0;
    // Standing on this floor instead of the animated pose's (component units along the body's up; NaN: the animated one), never
    // with the ankle above a full tuck (0.35 of the leg under the hip): a native traversal move's legs tucked toward the pawn's
    // floor (research/76 section 11.4).
    double floorZ = std::numeric_limits<double>::quiet_NaN();
    // Planted (research/72, 2026-11-14): standing still, the ankle moved by the torso's feet correction
    // (ik::TorsoResult::feetCorrection: back where the idle animation planted it, which the whole body's slide under the view
    // had carried along with the animation's sway), and back to the floor by the body's lift (TorsoResult::bodyLift: the body
    // down to the player's head, research/29 "The eyes inside the body"), the foot's angle kept and the knee bending the way it
    // bends (ik::LegUnderBody); `ankle` and `knee` are not read. Nothing to move: the leg as animated. Both legs in the request
    // (planted or `stand`) are also what lets the torso move the body along its up at all (ik::LegsRoom).
    bool planted = false;
    // Stepped (core/ik/Stepping, research/79; `[Body] baseMovingLegs = steps`): `ankle` is the sole's point on the floor where the
    // mod's stepper put the foot (component space, the drawn world like the goals), the ankle goes above it by its height over the
    // foot's lowest bone in this pose (the base's foot) plus `stepRaise`, the foot turned to `footForward` and pitched by `footPitch`
    // (+ toe down, radians), the knee bending toward the foot (ik::stepping::StepLegGoal); `knee` is not read.
    bool steps = false;
    // Seated (research/76 section 12, core/ik/SeatedBody; every game's seats): the leg from the hip where the torso put the body
    // on its seat (TorsoGoal::seated) to the floor of the animated pose moved with the body (as `stand`'s; `floorZ` instead if
    // set), `floorUp` above it: the shin down to the floor, the knee ahead, folding for a low seat, hanging where the floor is out
    // of reach (ik::seated_body::SeatedLeg), along the hips' facing; `ankle` and `knee` are not read. Both legs seated are also
    // what lets the hips come up off the seat for a head above the spine (TorsoGoal::seatMaxRise).
    bool seated = false;
    ik::Vec3 footForward{1.0, 0.0, 0.0};
    double footPitch = 0.0;
    double stepRaise = 0.0;    // component units
    double stepDropMax = 0.0;  // how far the body may come down for the feet's reach (component units; both legs stepped)
};

// Where the goals were computed (research/le2-vrik.md "Arm IK across root-motion steps"). The mod computes them in its tick,
// after the frame, and the next frame's UpdateSkelPose writes them before the game moves the actor. ME2's vault composes a
// pose whose `Camera` bone (and the body) is moved back by as much as the actor then steps (1.1-1.5 m), so the body and the
// camera stay where they were in the world, and goals left in component space rode the step: the arms and the gun drawn
// 0.4-1.1 m off for a frame, three times a vault (lane E's finding). The writer compares the anchor (the bone the camera
// hangs on) in this call's animated pose with where it stood when the goals were computed (core/ik/GoalStep).
struct GoalFrame {
    bool valid = false;
    ik::Affine componentToWorld;  // the mesh's LocalToWorld when the goals were computed (diagnostics)
    int anchor = -1;              // the camera's hook bone (`Camera`; -1: none)
    std::uint64_t anchorKey = 0;  // its RefSkeleton name, checked on each call
    ik::Vec3 anchorAt;            // its SpaceBases translation then (component space; the writer never writes it)
    bool viewOnAnchor = false;    // the view hangs on it (first person on foot, not held): the camera goes where it goes
    int root = -1;                // the skeleton's root (`God`): diagnostics only
    ik::Vec3 rootAt;
};

// What the writer does when the anchor moved under the goals (GoalFrame; core/ik/GoalStep).
using StepRule = ik::StepRule;
struct StepSettings {
    StepRule rule = StepRule::Camera;
    double units = 1.0;  // a step: the anchor moved more than this (standing it moves under a unit a frame)
};
// Any thread (the console, tests): what the writer does from its next call on.
void SetStepSettings(StepSettings settings);
StepSettings GetStepSettings();
char const* StepRuleName(StepRule rule);
struct StepStats {
    std::uint64_t writes = 0;      // writes with a goal frame
    std::uint64_t steps = 0;       // ...where the anchor moved past `units`
    std::uint64_t corrected = 0;   // ...solved in the goals' frame (the rule applied)
    double maxAnchorUnits = 0.0;   // the largest anchor move seen (component space) since the hook went in
    double maxComponentUnits = 0.0;  // the largest component move between the goals and a write (world; 0 on ME2)
    // Writes by the anchor's move: under 1 unit, 1-5, 5-20, past 20.
    std::array<std::uint64_t, 4> byAnchor{};
    // The last write's (the hands trace, research/84): the anchor's move and whether the goals were solved in their own frame.
    double lastAnchorUnits = 0.0;
    bool lastCorrected = false;
};
StepStats GetStepStats();

// The player's base pose (core/ik/BasePose; research/76 sections 3 and 9; the owner's rule of 2026-11-20): right after this call's
// animated pose is sampled (AnimatedHead, AnimatedHands, AnimatedPose, UnscaledBody: every reader of "his animated" bones gets
// the pose from before the base), each grouped bone takes the base's transform in its parent's frame by its group's weight
// (ik::base_pose::Apply, the feet put back on the animated floor), and the torso, the legs, the arms and the fingers are solved
// from there. Never Camera, God or what hangs off them (the groups say None). `capture`: this call's animated pose (each bone in
// its parent's frame, before the base) goes to LatestBaseCapture() for the mod's learning.
// Immutable per-skeleton topology shared between publisher (game/ArmIk) and writer (engine/BonePose),
// built once per skeleton asset to avoid per-tick vector copies and give O(1) kept-bone lookups.
struct SkeletonTopology {
    int boneCount = 0;
    std::vector<int> parents;
    std::vector<int> keep;
    std::vector<std::uint64_t> keepKeys;
    std::vector<std::uint8_t> keepMask;  // size == boneCount; 1 if bone is in `keep`
    ik::TorsoChain torsoChain;
    std::vector<std::uint64_t> torsoKeys;
};

// Immutable base-pose payload shared between game/BodyBase and engine/BonePose,
// eliminating per-tick ~8 KB copies of group classifications and relative transforms.
struct BasePosePayload {
    std::vector<ik::base_pose::Group> groups;
    ik::base_pose::Base base;
};

struct BasePose {
    bool enabled = false;
    std::shared_ptr<BasePosePayload const> payload;  // preferred shared payload; fallback fields below used by tests
    std::vector<ik::base_pose::Group> groups;  // per bone (ik::base_pose::Classify)
    ik::base_pose::Base base;
    ik::base_pose::Weights weights;
    bool capture = false;
};

struct Request {
    ue3::Object const* mesh = nullptr;  // the SkeletalMeshComponent: compared by address only, never dereferenced
    int boneCount = 0;
    std::shared_ptr<SkeletonTopology const> topology;  // preferred shared topology; fallback vectors below used by tests
    std::vector<int> parents;
    ik::BodyFrame body;  // component space
    std::array<Arm, 2> arms;  // 0 left, 1 right
    Torso torso;
    double maxStretch = 1.0;  // arms may stretch this much to reach (ik::ArmGoal::maxStretch)
    // The forearm's twist (research/14 "The forearm's twist", [Hands] forearmTwist): a hand turned on its forearm turns the
    // forearm's twist bones with it, so the wrist doesn't wring (the candy wrapper). False: the twist bones stay rigid.
    bool forearmTwist = true;
    int head = -1;            // the head bone: its animated position is kept for AnimatedHead()
    Support support;
    // The sight alignment assist (game/sights, research/21): the held gun moves by this (component
    // space units), added to the right wrist's goal after reach scaling, and to the left's while the
    // support grip holds (fading with its blend after a release): a hand on the gun moves with it, so the
    // two-hand line doesn't turn; a free left hand stays. Zero: none.
    ik::Vec3 gunShift;
    GunKick gunKick;
    Mirror mirror;  // the gun in the left hand (research/89); off: as before
    Fingers fingers;
    std::array<Leg, 2> legs;  // 0 left, 1 right

    // Bones the writer never writes, whatever the torso and arms did: their SpaceBases entries
    // stay the animation's (LE1: the camera hook bones `Camera` and `God`, ik::FindCameraHookBones;
    // the camera reads its hook from SpaceBases, so moving one moves the view, research/18). With
    // their RefSkeleton names, checked like the chains'. A future whole-body move must keep them too.
    std::vector<int> keep;
    std::vector<std::uint64_t> keepKeys;

    // The body's scale (research/58, game/body_scale): after every solve, every bone but `keep` scaled by `bodyScale.s` about
    // its pivot (the floor under the view), its own scale too, so the skinned mesh and what's attached (the gun) grow; the
    // goals above are in the scaled world and the writer maps them through the inverse before solving. Inactive near 1.
    ik::body_scale::Scale bodyScale;
    // Shepard's eye bones (-1: unknown): the writer measures their height above his lowest bone in the unscaled pose for
    // the scale's factor (UnscaledEyeHeight).
    std::array<int, 2> eyes{-1, -1};
    // Where the goals were computed (GoalFrame, StepRule): without it the goals ride the component as before.
    GoalFrame frame;
    Contact contact;
    BasePose basePose;
};

// What the writer did with Request::support on its last write.
struct SupportSample {
    // The left hand's goal from the grab zone (the capsule along the gun, or the foregrip; -1: not
    // measured; 99: hands crossed).
    double distanceMeters = -1.0;
    double foregripMeters = -1.0;  // ...from the foregrip itself (diagnostics)
    double alongMeters = 0.0;      // how far along the barrel from the right hand the left goal is
    // The left goal in the gun's frame (core/ik/Vent): `alongMeters`, and with Support::hasUp its height above the
    // bore and its distance beside it (+ to the gun's right); `gunFrame` says all three were measured this write.
    bool gunFrame = false;
    double upMeters = 0.0;
    double sideMeters = 0.0;
    bool calibrated = false;       // two-hand aim keeps the guided calibration's line (Support::calibrated)
    double blend = 0.0;
    bool line = false;             // two-hand aim follows the controllers' line (Support::hasLine)
    bool twoHand = false;          // the barrel swung toward the left hand
    double swingDegrees = 0.0;     // how far the right hand turned for it
    double leftErrorUnits = 0.0;   // the written left wrist from its goal (out of reach)
};

// The weapon drawn, composed as exploring (research/38 A, "tick as combat, compose as explore"). One AnimTree node,
// CombatMode, switches Shepard's whole body between its NonCombat and Combat children. The tree ticks as the game
// wants (weights, times and every notify of the draw, fire, grenade and power animations inside the Combat branch);
// a pre-stage in this hook, for the published mesh only and only when `apply` (the mod's decision this tick), saves
// the two child weights, writes NonCombat 1 / Combat 0, lets UpdateSkelPose compose the pose, and puts them back, so
// the node's own blend is untouched next tick. Only once the order is confirmed (vr::combat_stance::OrderCheck: the
// node's NodeTickTag moves between calls and never during one): if the tree ticked inside this function our weights
// would feed its tick. Everything is checked on each call: the mesh, its AnimTree (Animations), each node's Children
// buffer and count, the game thread, the age. Offsets come from our reflection layer (the mod, game/combat_stance).
struct StanceNode {
    void* node = nullptr;                    // a CombatMode node (an AnimNodeBlendBase)
    std::uint8_t const* children = nullptr;  // its Children's buffer when published (compared, never freed)
    std::int32_t childCount = 0;
    int nonCombat = 0;  // child indices
    int combat = 1;
};
// The arms keep the combat pose (research/38 A, "Redesign"): the explore animations also move the arms, the hands,
// the fingers and the bones the gun hangs on (Prop01 under RightWrist, LHIK under it: the support grip's foregrip),
// so the gun sat differently in the hand and the foregrip wandered. Each arm from its upper arm down (the camera hook
// bones excluded) is put back, after the explore pose is composed (skeletal controls included) and before arm IK reads
// it, at the combat pose's place relative to the bone it hangs from (core/ik/PoseGraft): learned from calls composed
// as combat (`capture`), kept per weapon type by the mod. The left hand that the AnimTree's own off-hand IK (LeftArm)
// would have held on the gun is reported to AnimatedHands() at the combat place relative to the right hand.
inline constexpr int kMaxStanceHandBones = 96;
struct StanceHands {
    int count = 0;  // 0: no graft and no capture
    std::array<int, kMaxStanceHandBones> bones{};  // parents first
    std::array<int, kMaxStanceHandBones> parents{};
    std::array<std::uint64_t, kMaxStanceHandBones> keys{};  // RefSkeleton names, checked each call
    int leftHand = -1;  // the hand bones (AnimatedHands' left on the gun)
    int rightHand = -1;
    std::uint64_t leftKey = 0;
    std::uint64_t rightKey = 0;
    // Graft: when the call composed as explore, each bone goes to relative[i] in its parent's frame.
    bool apply = false;
    std::array<ik::Transform, kMaxStanceHandBones> relative{};
    bool hasLeftInRight = false;
    ik::Transform leftInRight;  // the left hand bone in the right hand bone's frame, as combat had it
    // Learn: when the call composed as combat with CombatMode fully on Combat (the game's weights), its relative
    // transforms go to LatestHandCapture().
    bool capture = false;
};
// One call composed as combat: what StanceHands::capture learns.
struct HandCapture {
    std::uint64_t serial = 0;  // + 1 per capture (0: none yet)
    int count = 0;
    std::array<ik::Transform, kMaxStanceHandBones> relative{};
    ik::Transform leftInRight;
};
// Game thread (the hook runs there for the published mesh): the latest capture.
HandCapture const& LatestHandCapture();
struct Stance {
    ue3::Object const* mesh = nullptr;  // compared by address
    void const* tree = nullptr;         // the mesh's Animations when published
    std::array<StanceNode, 4> nodes{};
    int nodeCount = 0;
    std::uint32_t animationsOffset = 0;  // SkeletalMeshComponent.Animations
    std::uint32_t childrenOffset = 0;    // AnimNodeBlendBase.Children (a TArray)
    std::uint32_t childStride = 0;       // AnimBlendChild's size
    std::uint32_t weightOffset = 0;      // AnimBlendChild.Weight
    std::uint32_t tickTagOffset = 0;     // AnimNode.NodeTickTag
    bool apply = false;
    // The [verify] probe: the player's CB_Draw sequence (nullptr: none), its CurrentTime and bPlaying.
    void const* drawSequence = nullptr;
    std::uint32_t currentTimeOffset = 0;
    std::uint32_t playingOffset = 0;
    std::uint32_t playingMask = 0;
    StanceHands hands;
};
// Game thread: what the pre-stage does from the next call on (the calls must come on this thread).
void PublishStance(Stance const& stance);
void ClearStance();
// One UpdateSkelPose call on the player's mesh, seen at its start and its end (node 0's weights before our write
// and before our restore, NodeTickTag, CB_Draw's time).
struct StanceProbe {
    bool valid = false;
    float deltaTime = 0.0f;
    float startWeights[2] = {0.0f, 0.0f};  // NonCombat, Combat
    float endWeights[2] = {0.0f, 0.0f};
    std::int32_t startTag = 0;
    std::int32_t endTag = 0;
    bool drawPlaying = false;
    float drawStart = 0.0f;
    float drawEnd = 0.0f;
    bool wrote = false;
};
struct StanceStats {
    int order = 0;  // vr::combat_stance::OrderCheck::Order
    int confirmations = 0;
    int insideCalls = 0;
    std::uint64_t calls = 0;       // calls for the published mesh
    std::uint64_t applied = 0;     // ...that composed as explore
    std::uint64_t overridden = 0;  // ...where the call changed our weights (kept the call's, not restored)
    std::uint64_t rejected = 0;    // ...where something no longer matched (the tree, a node's children, the thread)
    std::uint64_t grafted = 0;     // ...composed as explore with the arms put back at their combat pose
    std::uint64_t captured = 0;    // ...composed as combat and captured for StanceHands
    std::uint64_t notGrafted = 0;  // ...composed as explore without the arms put back (the pose was missing or rejected)
    char const* lastReject = nullptr;
    bool broken = false;           // an access violation: the pre-stage stopped for good
    StanceProbe last;              // the latest call
    StanceProbe firstDraw;         // the first call with CB_Draw playing (once; for the one-time [verify] line)
};
StanceStats GetStanceStats();

// The Mako's turret (research/44, game/mako): right before UpdateSkelPose composes the vehicle's pose, its turret's
// BioSkelControl_TurretConstrained controls get back the DesiredBoneRotation the game's own SetDesiredTurretAimPoint
// computed for our aim point this tick, so whatever the game set after our call doesn't stand at pose time. Checked
// on each call: the mesh (by address), its AnimTree (Animations), the game thread, the age; the controls are written
// at the offset the mod resolved (BioSkelControl_TurretConstrained.DesiredBoneRotation), inside SEH.
struct TurretControl {
    void* control = nullptr;  // a BioSkelControl_TurretConstrained (compared and written, never freed here)
    std::int32_t pitch = 0;
    std::int32_t yaw = 0;
    std::int32_t roll = 0;
};
struct Turret {
    ue3::Object const* mesh = nullptr;  // the vehicle's SkeletalMeshComponent, compared by address
    void const* tree = nullptr;         // its Animations when published
    std::uint32_t animationsOffset = 0;
    std::uint32_t rotationOffset = 0;   // DesiredBoneRotation
    std::array<TurretControl, 4> controls{};
    int count = 0;
};
// Game thread: what the pre-stage writes from the next call on (the calls must come on this thread); Clear stops it.
void PublishTurret(Turret const& turret);
void ClearTurret();
struct TurretStats {
    std::uint64_t calls = 0;     // UpdateSkelPose calls for the published mesh
    std::uint64_t written = 0;   // ...where the controls were written
    std::uint64_t rejected = 0;  // ...where something no longer matched
    char const* lastReject = nullptr;
    bool broken = false;         // an access violation: the stage stopped for good
};
TurretStats GetTurretStats();

// Pose covers (research/76 Phase 1 items 3 and 4; the owner's rule of 2026-11-20: Shepard's authored animation never plays on the
// body the player is): values in the player's AnimTree written for one UpdateSkelPose call (the compose, skeletal controls
// included) and put back right after it, so the tree's tick, its blends' own timing and every notify go on as the game wants and
// only the pose drawn is covered (exploreStance's way). A control composes at strength 0 (its ControlStrength: the player's own
// look-at chain, item 3); a blend node composes with the weight of some children moved onto another (`to[i]` >= 0: child i's
// weight added to child to[i] and child i at 0; the sequels' explore start, stop and skid steps onto the run and the idle, item
// 4). A value the call changed stays the call's. Checked each call: the mesh (by address), its AnimTree (Animations), each
// blend's Children buffer and count, the game thread, the age; the tree's NodeTickTag must not move during the call (else the
// tree ticks inside it, our values would feed its tick: that owner stops for good). Inside SEH, journalled ("BonePose.cover").
inline constexpr int kMaxCoverControls = 8;
// ME2's tree has six power nodes, one per posture; ME3's nine custom slots (research/76 section 14).
inline constexpr int kMaxCoverBlends = 12;
inline constexpr int kMaxCoverChildren = 8;
struct CoverBlend {
    void* node = nullptr;                    // an AnimNodeBlendBase
    std::uint8_t const* children = nullptr;  // its Children's buffer when published (compared, never freed)
    std::int32_t childCount = 0;
    std::array<std::int8_t, kMaxCoverChildren> to{};  // -1: keep; else the child this one's weight goes to
};
struct Covers {
    ue3::Object const* mesh = nullptr;  // compared by address
    void const* tree = nullptr;         // the mesh's Animations when published
    std::uint32_t animationsOffset = 0;  // SkeletalMeshComponent.Animations
    std::uint32_t tickTagOffset = 0;     // AnimNode.NodeTickTag (the tree's)
    std::uint32_t strengthOffset = 0;    // SkelControlBase.ControlStrength
    std::uint32_t childrenOffset = 0;    // AnimNodeBlendBase.Children
    std::uint32_t childStride = 0;       // AnimBlendChild's size
    std::uint32_t weightOffset = 0;      // AnimBlendChild.Weight
    std::array<void*, kMaxCoverControls> controls{};
    int controlCount = 0;
    std::array<CoverBlend, kMaxCoverBlends> blends{};
    int blendCount = 0;
};
// LookAt: the player's own look-at chain; Steps: the sequels' explore start, stop and skid steps; Cast: the power cast's own
// poses (research/76 section 14, beta blocker B5); Shake: the body's camera shakes, the additives at the top of the player's tree
// that push Root and the Camera bone back on a shot (ME1's sniper rifle about 4 cm, 2026-12-11).
enum class CoverOwner : int { LookAt = 0, Steps = 1, Cast = 2, Shake = 3 };
inline constexpr int kCoverOwners = 4;
// Game thread: what the stage covers from the next call on, per owner; Clear stops it.
void PublishCovers(CoverOwner owner, Covers const& covers);
void ClearCovers(CoverOwner owner);
struct CoverStats {
    std::uint64_t calls = 0;       // calls for the published mesh
    std::uint64_t covered = 0;     // ...where something was covered (a control above 0, a blend's weight moved)
    std::uint64_t overridden = 0;  // ...where the call changed a value we wrote (the call's kept)
    std::uint64_t rejected = 0;
    std::uint64_t inside = 0;      // ...where the tree ticked during the call (the owner then stopped)
    double lastMoved = 0.0;        // the weight moved (blends) or the strength taken (controls) in the latest covered call
    char const* lastReject = nullptr;
    bool broken = false;
};
CoverStats GetCoverStats(CoverOwner owner);

// The vent's visible rack (research/45 section 6, game/vent): one part of the held gun's own model (its slide, heat sink
// or receiver cover: a bone and every bone below it) moved by `offset` (the gun mesh's component space) right after
// UpdateSkelPose composed the gun's pose, before anything shows it. Absolute, not cumulative: a call that didn't
// recompose the part (its entries still hold our last write) moves it from where the animation had it last. Checked on
// each call: the mesh (by address), its bone count and the part's bone names, the game thread, the age; inside SEH,
// journalled ("BonePose.ventPart").
inline constexpr int kMaxWeaponPartBones = 32;
struct WeaponPart {
    ue3::Object const* mesh = nullptr;  // the gun's SkeletalMeshComponent, compared by address
    int boneCount = 0;                  // the mesh's RefSkeleton size when published
    std::array<int, kMaxWeaponPartBones> bones{};  // the part, parents first
    std::array<std::uint64_t, kMaxWeaponPartBones> keys{};  // their RefSkeleton names
    int count = 0;
    ik::Vec3 offset;  // component space units (0: the part at the animation's place)
};
// Game thread: what the stage writes from the next call on; Clear stops it (the next pose is the animation's alone).
void PublishWeaponPart(WeaponPart const& part);
void ClearWeaponPart();
struct WeaponPartStats {
    std::uint64_t calls = 0;     // UpdateSkelPose calls for the published mesh (since the hook went in)
    std::uint64_t written = 0;   // ...where the part was written
    std::uint64_t rejected = 0;  // ...where something no longer matched
    std::uint64_t stale = 0;     // ...where the pose wasn't recomposed (the part moved from its remembered place)
    char const* lastReject = nullptr;
    bool broken = false;         // an access violation: the stage stopped for good
};
WeaponPartStats GetWeaponPartStats();

// How far the last write brought the body down for the stepped legs' reach (Leg::stepDropMax; component units, unscaled).
double LatestStepDrop();

// The base pose's last write (Request::basePose enabled), within half a second.
struct BaseSample {
    ik::base_pose::Result result;
    ik::base_pose::Weights weights;
    std::uint64_t writes = 0;  // writes with the base applied since the hook went in
};
std::optional<BaseSample> LatestBase();
// The latest capture (Request::basePose.capture): each bone in its parent's frame as the animation composed it.
struct BaseCapture {
    std::uint64_t serial = 0;  // + 1 per capture (0: none yet)
    ue3::Object const* mesh = nullptr;
    ik::base_pose::Base base;
};
// Game thread (copied).
BaseCapture LatestBaseCapture();

// Post-pose mesh callback registry: lets gameplay modules run a pose pass on a specific
// SkeletalMeshComponent inside UpdateSkelPose (right after scene_pose, before hair_pose)
// without engine/BonePose including any game/ headers.
using PostPoseFn = void (*)(ue3::Object* mesh);
inline constexpr int kMaxPostPoseSlots = 12;
// Registers a callback (and optional initial mesh). Returns a slot handle (0..kMaxPostPoseSlots-1) or -1 if full.
int RegisterPostPose(PostPoseFn fn, ue3::Object const* mesh = nullptr);
// Updates the target mesh for a registered slot (nullptr pauses it). Cheap fast-path when unchanged.
void SetPostPoseMesh(int slot, ue3::Object const* mesh);
// Releases a registered slot.
void UnregisterPostPose(int slot);

// LE1/LE2/LE3: false (logged) if unsupported or the address isn't a function start.
bool Install(hook::Context& init);
// Removes the hook and waits (up to 200 ms, if `waitForCalls`) for calls still inside it. False
// if the hook couldn't be removed or a call is still inside: this DLL must stay loaded.
bool Uninstall(hook::Context& init, bool waitForCalls);
bool Installed();

// Game thread. Replaces what the hook writes (also noting the mesh's owner, the world and the
// time, which the hook checks); Clear stops all writes.
void Publish(Request request);
void Clear();

// Game thread: logs the first write for the published mesh in detail (once per mesh).
void LogFirstWrite();
// Poses written since the hook went in (any thread; never reset by the heartbeat): a caller
// compares it across ticks to know the pose it asked for is being written.
std::uint64_t TotalWrites();
// Heartbeat: calls, writes, rejections, the latest before/after per arm, and how often a solve
// moved a kept bone (Request::keep; kept animated anyway).
void LogStats();

// The published mesh's head bone (Request::head) as the animation left it, before our writes
// (component space), from the last write within half a second. Moving the spine moves the head,
// so whatever is anchored to the head must use this, or it would chase its own writes.
std::optional<ik::Vec3> AnimatedHead();

// The published mesh's whole pose as the animation (and the AnimTree's controls) left it, before any of our writes (the base pose
// included), component space, from the last write within half a second. Readers of his animated bones use this (or AnimatedHead,
// AnimatedHands, UnscaledBody), never the drawn SpaceBases, which hold our writes.
struct Animated {
    ue3::Object const* mesh = nullptr;
    std::vector<ik::Transform> pose;
};
std::optional<Animated> AnimatedPose();

// Both hand bones (Request::arms[side].chain.hand) as the animation and the AnimTree's controls left
// them, before our writes (component space), from the last write within half a second.
struct Hands {
    ik::Transform left;
    ik::Transform right;
};
std::optional<Hands> AnimatedHands();

// The torso's last result (Request::torso enabled), within half a second (component space): what the
// body turn, the slide and the spine did (research/29).
std::optional<ik::TorsoResult> LatestTorso();
// The body's turn past half a circle goes on the way it went (TorsoGoal::lastBodyTurnDegrees, research/29 "The turn past half
// a circle"); off: the short side, as before 2026-11-26 (the broken run, `mevr armik halfturn off`).
void SetHalfTurnMemory(bool on);
bool HalfTurnMemory();

// The seated legs' last write (Leg::seated, research/76 section 12), within half a second (component space, unscaled like the
// pose): each leg's shape, hip and ankle goal, and the floor they reached for.
struct SeatedLegs {
    std::array<bool, 2> used{};
    std::array<ik::seated_body::LegShape, 2> shapes{};
    std::array<ik::Vec3, 2> hips{};
    std::array<ik::Vec3, 2> ankles{};
    double floor = 0.0;
};
std::optional<SeatedLegs> LatestSeatedLegs();

// The scene's hands on a body the player's head drives (core/ik/SceneHands; research/le2-conversations-in-world.md section 14):
// while set (game thread, renewed each tick: older than half a second it lapses) for the published mesh, each arm the request
// sends to a component-space goal is retargeted in the writer from this call's own animated pose: its animated hand near the
// animated mouth goes to the same place from the head where the torso put it (the driven head), away from it to the animation's
// place within the arm's reach (Request::head and Request::eyes must be set; else the request's goals stand). Unset: nothing.
struct SceneHands {
    ik::scene_hands::Settings settings;
    bool apply = true;  // false: measured for LatestSceneHands only, the request's goals stand (the broken run's records)
};
void SetSceneHands(std::optional<SceneHands> hands);
// What the writer did with SceneHands on its last write (within half a second), each side's retarget in the writer's unscaled
// component space; `scale` the body's (Request::bodyScale, 1 inactive), so distances * scale are as drawn. `mouthInHead` places
// the mouth in the head bone's frame (Apply(SpaceBases[head], mouthInHead) is the drawn mouth).
struct SceneHandsSample {
    bool applied = false;  // SceneHands::apply
    std::array<bool, 2> used{};
    std::array<ik::scene_hands::Result, 2> sides{};
    ik::Vec3 mouthInHead;
    int head = -1;
    double scale = 1.0;
    std::uint64_t writes = 0;  // writes that retargeted at least one hand since the hook went in
};
std::optional<SceneHandsSample> LatestSceneHands();

// The last write's support grip result (Request::support enabled, both arm goals there), within
// half a second.
std::optional<SupportSample> LatestSupport();

// What one UpdateSkelPose call of the published mesh left of Request::gunKick in its pose.
struct KickSample {
    bool posed = false;          // our writer wrote the right hand in this call (`hand` is its rotation)
    ik::Quat hand;               // the right hand bone's written rotation, component space (the kick in it)
    bool kicked = false;         // ...turned and moved by a kick
    ik::gun_kick::Written kick;  // identity unless kicked
};
// The last two calls' samples, for the mesh they were for (any thread; normally read on the game thread). The pose is the latest
// call's; a component whose transform the engine updated late (an attachment's deferred update) still shows the previous one's.
struct KickSamples {
    ue3::Object const* mesh = nullptr;  // compared by address only
    KickSample latest;
    KickSample previous;
    std::uint64_t kickedWrites = 0;  // writes with a kick in them since the hook went in (never reset)
};
KickSamples WrittenGunKicks();
// Shepard's eyes above his lowest bone in the last write's unscaled pose (component units), and that lowest bone's height (the
// floor the body's scale pivots on); nullopt without eyes in the request or a write within `maxAgeMs`. Any thread.
struct Unscaled {
    double eyeHeight = 0.0;
    double floorZ = 0.0;
    ik::Vec3 eye; // before our solves/scaling; for a standing eye measured against the pawn cylinder floor
};
std::optional<Unscaled> UnscaledBody(std::uint64_t maxAgeMs = 500);

// What the writer did with Request::fingers on its last write (any hand enabled), within half a second.
struct FingersSample {
    std::array<int, 2> bonesWritten{0, 0};  // per hand: bones turned or carried (0: nothing, or the hand was skipped)
    std::array<bool, 2> skipped{false, false};  // the hand's bone names no longer matched
};
std::optional<FingersSample> LatestFingers();

// What the writer did with Request::contact on its last write (contact enabled), within half a second.
struct ContactHand {
    bool touching = false;
    double depth = 0.0;         // how far the controller's point went into a body (unscaled component units)
    double handRadius = 0.0;    // the hand's radius in the same units
    double moved = 0.0;         // how far the drawn hand was moved off its goal
    ik::hand_contact::Part part = ik::hand_contact::Part::None;  // what it touched (the deepest; Wall, or Gun for the other hand)
    bool byGun = false;         // the gun in this hand made that touch (not the palm)
    ik::Vec3 palm;              // where the controller put the palm (component space, before any push): the hand the contact is judged for
    bool hasPalm = false;
};
struct ContactSample {
    std::array<ContactHand, 2> hands;
    int capsules = 0;
    int walls = 0;
    bool gun = false;  // the right hand's gun took part (Contact::gun and a gun on the hand's goal)
};
std::optional<ContactSample> LatestContact();

// The forearm's twist on the last write of each of Shepard's arms (0 left, 1 right; core/ik/ForearmTwist): the animated hand's
// angle on its forearm, the controller's, the roll added, what each twist bone took and what the wrist joint kept. Fresh 500 ms.
struct ForearmTwistSample {
    bool valid = false;
    ik::forearm_twist::Result result;
};
std::array<ForearmTwistSample, 2> LatestForearmTwist();

} // namespace mevr::engine::bone_pose
