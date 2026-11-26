// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Ik.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

// VRIK arms, route 2 (research/14): Shepard's arms follow the hand targets (game/hand_targets)
// through arm bones written after the animation (engine/bone_pose). Route 1, driving the AnimTree's
// own SkelControlLimb, is out: the player's tree has limb controls only on the ankles and on the
// gun's off-hand (LeftWrist), none on the right arm.
//
// Each tick, on foot: finds the player's body mesh; resolves both arm chains by bone name (once
// per skeleton, logged); checks the bone layouts against the engine's own GetBoneLocation (once per
// mesh, logged); turns the targets into component space and hands them to the writer. Anything
// that doesn't resolve stops all writes, and the status says why. Nothing is kept across ticks
// but values and pointers compared by address.
//
// Desktop test: with no VR session, arm IK on (`.`) holds the right hand at a fixed point in
// front of the chest, visible in the normal third-person camera.
namespace mevr::game::arm_ik {

struct OverlayMenu {
    bool eligible = false; // fresh host world view, normal module, not calibration or native cinema
    bool open = false;     // ONLY the shared overlay menu; no native UI/wrist/cinematic ownership
    bool epochKnown = false;
    std::uint32_t sessions = 0;
    std::uint32_t recenters = 0;
};

// Game thread, after each engine tick (needs the engine::bone_pose hook installed to write).
// Holding a gun (game/weapon has its grip), the right hand turns so the gun's barrel points along
// the right controller's aim ray instead of following the grip pose (core/ik HandForBarrel).
void Tick(float deltaSeconds, OverlayMenu const& menu = {});
// This tick's request points the held gun along the right controller's aim, and the writer is
// writing the pose: the gun model follows the controller, so shots can follow the gun.
bool RightHandAimsGun();
// This tick's request asks the writer for the two-handed grip (a settled foregrip on the aimed gun,
// the left controller followed): game/support_grip's distance and blend are about this gun.
bool SupportRequested();
// Both of Shepard's hands' frames and the gun's bones (Prop01 and what hangs on it) are known: the writer can mirror the gun's
// hold onto his left hand (research/89). game/GunHand gives the left hand the gun only then.
bool GunCanChangeHands();
// The torso's heading this tick (OpenXR yaw in tracking space, ik::BodyYaw's convention), while arm
// IK turns the torso to it (game/holsters hangs the body slots off it). Nullopt otherwise.
std::optional<double> TorsoYaw();
// Arm IK placed the controllers in the view's own frame (first person: the view near Shepard's head bone) within the
// last half second (game/combat_stance, research/38).
bool FirstPerson();
// The factor the writer draws the player's body at (body scale), 1 when none.
double BodyScaleNow();
// The old placement's head (scaled about the view's pivot): only for the broken run `mevr convo markhead old`.
std::optional<ik::Vec3> AnimatedHeadScaledAboutView();
// Shepard's head bone as the animation left it, unscaled (scale it about the floor under it with BodyScaleNow and
// ik::body_scale::StandingAt: "The view that floated"), in the mesh's component space: without
// our writes (the body follower's slide, the spine). Within half a second of the last write; nullopt when nothing is written
// (the drawn pose is the animation's then). Whatever places the player by Shepard's head (a scene's opening, its follower)
// takes this one: his drawn head is where our body follower put it, under the player (research/69 "The body that stayed at
// the mark", 2026-11-13).
std::optional<ik::Vec3> AnimatedHeadComponent();
// A seat's upright head (research/76 section 12.4; the Mako's rule: the seat sets the eye, not the game's sit): from the animated
// pose (unscaled component space, before our writes), the bottom spine joint and the head bone where an upright spine would hold
// it, straight above that joint at the spine's own length (its bones' lengths summed, bottom to head); with the animated head
// bone itself. nullopt: no fresh animated pose or no spine.
struct SeatUpright {
    ik::Vec3 bottom;
    ik::Vec3 upright;
    ik::Vec3 animated;
};
std::optional<SeatUpright> SeatUprightHeadComponent();

// The scene's arms while the player's head drives Shepard in a held scene whose animation owns his arms (the sequels' moments,
// conversation_world::BodyAwayState::torsoOnly; research/le2-conversations-in-world.md section 14): Blend (the default) retargets
// each hand by what it is near (core/ik/SceneHands: near his animated mouth onto the driven head, away at the animation's place
// within reach), Carry is lane FPC7's animated place carried with the body's slide (the before picture). `nearM`/`farM`: the
// blend's zone around the animated mouth (0.30 and 0.45 m); `swingS` the shortest swing between the goals (0.5 s). ME1 never has
// torsoOnly: untouched.
enum class SceneArms { Blend, Carry };
void SetSceneArms(SceneArms mode, std::optional<double> nearM = std::nullopt, std::optional<double> farM = std::nullopt,
    std::optional<double> swingS = std::nullopt);
SceneArms SceneArmsMode();
std::string SceneArmsStatus();
// The legs standing under the player in a held scene (BodyAwayState::legsStand; research/76 Phase 1 item 2): on by the rule;
// `mevr convo legs off` is the broken run (the scene's animated legs), for this session.
void SetSceneLegs(bool on);
bool SceneLegsOn();
// The writer's last retarget of the scene's hands for the records (`null` when none): each hand's source (face, place, blend),
// its weight, its animated distance from his animated mouth and its goal's from the driven one, and the props on his mesh
// (each one's lag behind its bone this frame and its distance from the drawn mouth). Game thread.
std::string SceneHandsJson();
// Where Shepard's drawn hands are against the player's controllers (research/69 "Seeing the body in the audit", 2026-11-13):
// each drawn wrist (the last posed pose) taken into tracking space through the view's frame (view_anchor), its distance from
// that controller's grip, and whether it lies inside the head's view (35 degrees up, down and to each side of its forward:
// clear of the edge of the fake headset's 45-degree field). In first person the wrist sits 7 units behind the grip; a body left behind (arm IK's third
// person, the council hearing's 3.85 m) puts it metres away. The audit's placement measure, independent of arm IK's own
// verdict. Game thread.
struct HandsPlaced {
    std::array<bool, 2> valid{};        // left, right: a tracked controller and a drawn wrist read
    std::array<double, 2> fromGripM{};  // the drawn wrist from its controller's grip, metres
    std::array<bool, 2> inView{};       // the drawn wrist inside the head's view
};
// Nullopt without tracked controllers, a view frame or a posed player mesh.
std::optional<HandsPlaced> MeasureHands();
// The snapshot's "hands": MeasureHands as JSON, or null.
std::string HandsJson();
bool Toggle();
void SetEnabled(bool on);
bool Enabled();
// One line: what arm IK does now ("off", "driving: ...", or why it can't), as LogStats prints it.
std::string const& Status();
// Where the hand targets come from (game/hand_targets' name for it).
char const* HandSource();
void LogStats();
// The console's `mevr armik step [off|camera] [units]` (research/le2-vrik.md "Arm IK across root-motion steps"): what the
// writer does when a step moves the mesh between the goals and the write; no word: the rule and its counts.
std::string Command(std::string const& args);
// Stops all writes and forgets everything.
void Shutdown();

} // namespace mevr::game::arm_ik
