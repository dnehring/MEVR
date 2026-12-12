// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/ArmPose.hpp"
#include "core/ik/Rigid.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mevr::ue3 {
struct Object;
}
namespace mevr::engine::bone_pose {
struct Request;
}

// The player's base pose, the mod's side (research/76 Phase 2; the owner's rule of 2026-11-20: in first person, Shepard's
// authored animation never plays on the body the player sees and is). Every game. Each skeleton's base is a still standing
// frame, learned once from the game's own idle (standing, holstered, not crouched, on foot in first person, held still for a
// third of a second: ik::StillPose), saved per mesh in `%LOCALAPPDATA%\MEVR\body-base\` (meshes the game builds at run time,
// ME2's composite body, are learned each run; the last one is kept as `<GAME>-built-at-run-time.pose`, read back only as a
// borrowed base). Until a mesh's own is learned it borrows a saved base of the same game whose bones
// fit its skeleton, the rotations over its own bone offsets (research/76 section 14: in a fight the gun is drawn the whole time,
// so the holstered idle may never come), and, with `[Body] baseClip` naming one of tools/motion's generated clips for the
// skeleton, its first frame's rotations over the mapped bones (an ARDY neutral stand). With a weapon drawn the hand's grip (the
// fingers, Prop01, LHIK, RHIK) is a frame learned per weapon type the same way while standing still with it drawn, else the
// animation's. Arm IK fills the request each tick it drives the body (engine/bone_pose's BasePose stage applies it).
//
// `[Body] basePose` 1 (the default) or 0 (the console's `mevr body base on|off|auto` over it for the session), `[Body] baseMovingLegs`
// animation|base|steps (the legs while the pawn moves: the game's cycle, research/76 Q1 held by the owner on 2026-11-21, the base's
// standing legs, or procedural steps: each foot planted and stepping as the body moves, research/79, an option to compare, off by
// default). Logs `body base:`. Game thread.
namespace mevr::game::body_base {

struct Skeleton {
    std::uintptr_t asset = 0;  // the SkeletalMesh (identity and the saved file's name)
    std::vector<std::string> const* names = nullptr;
    std::vector<int> const* parents = nullptr;
    int body = -1;  // the body's root (LE1 `Root`)
    std::array<std::optional<ik::ArmChain>, 2> arms;
    std::array<std::optional<ik::ArmChain>, 2> legs;
    std::vector<int> keep;  // the camera hook bones
};

struct Inputs {
    ue3::Object* pawn = nullptr;  // the player's pawn (its speed)
    double deltaSeconds = 0.0;
    bool firstPerson = false;     // arm IK drives first person (the view's anchor)
    bool crouched = false;        // the game's crouch or the physical one
    std::uintptr_t weaponKey = 0; // the drawn weapon (0: holstered)
    bool scene = false;           // a held scene (the legs are the scene rule's)
    bool learnable = true;        // nothing else forbids learning this tick (no held view, no menu)
    // A seat is a place (research/76 Q2 (a), section 11; conversation_world::BodyAwayState): while he sits down the writer keeps
    // each call's animated pose; from the cut down the hips and legs hold the seat's frame (the pose the game sat him in, taken
    // once per seat) under the standing base's upper body, the body's root where it sat.
    bool seatCapture = false;
    bool seatedBody = false;
    std::uint32_t seatSerial = 0;
    // A native traversal move (ME2's vault; TraversalBody()): the base's legs whatever the pawn's speed (the move's root motion).
    bool traversal = false;
    // Held-scene walk speed over the floor (units a second; conversation_world::BodyAwayState::walkSpeedUps): lets BodyBase
    // release the legs to the walk animation while walking in a held conversation even if Actor.Velocity was zeroed by physics.
    double sceneWalkSpeedUps = 0.0;
};

// Arm IK: the base for this tick (Request::basePose), when the setting is on and a base is known; else learning.
void Fill(engine::bone_pose::Request& request, Skeleton const& skeleton, Inputs const& inputs);
// Stepping legs (research/79; `[Body] baseMovingLegs = steps`): after Fill, with the base applied this tick, both legs of the
// request are stepped (engine/bone_pose Leg::steps): each foot planted on the floor where it landed and stepping when the body has
// moved far enough from it (core/ik/Stepping), the floor traced under each landing. A leg the request already stands (a held
// scene's `stand`) is left alone. The positions are the mesh's drawn pose (SpaceBases as the last write left them), component space.
struct StepInputs {
    ue3::Object* pawn = nullptr;  // the tracer (the floor traces)
    ik::Affine componentToWorld;
    ik::Affine worldToComponent;
    std::array<std::optional<ik::ArmChain>, 2> legs;  // hip, knee, ankle
    std::array<std::array<std::uint64_t, 3>, 2> keys{};  // their RefSkeleton names (the writer checks them)
    std::array<ik::Vec3, 2> hips;    // drawn, component space
    std::array<ik::Vec3, 2> knees;
    std::array<ik::Vec3, 2> ankles;
    double deltaSeconds = 0.0;
    double unitsPerMeter = 100.0;  // the drawn world's (body scale and the game's)
};
void FillSteps(engine::bone_pose::Request& request, StepInputs const& in);
// The switch is `steps` and the base is on (the request will be stepped once the base applies).
bool SteppingWanted();

// A native traversal move runs (game/traversal FloorMoving(): ME2's vault and climb, ME3's ladders and climbs, not its rolls)
// and the base carries the body through it (research/76 Q3 (a), section 11.4): first person under the level view whatever his animated head does, the base's
// legs tucked by leg IK toward the pawn's floor, the move's root motion and its end the game's. `mevr body base traversal off`: the
// broken run (the animation's body, handed over by the anchor) for the session.
bool TraversalBody();

// Not driving: no base this tick (eases the legs' weight back).
void Idle();
bool On();
std::string Command(std::string const& args);  // `mevr body base ...`
std::string StatusJson();
void LogStats();
void Shutdown();

} // namespace mevr::game::body_base
