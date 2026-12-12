// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// What the player's AnimTree composes in first person, covered (research/76-no-authored-shepard.md Phase 1 items 3 and 4; the
// owner's rule of 2026-11-20: in first person Shepard's authored animation never plays on the body the player sees and is; where
// the game depends on an animation, keep its logic, not its motion). Through engine/bone_pose's pose covers: values written for
// the compose only and put back after it, so the tree ticks, blends and fires its notifies as the game wants.
//
// - **The player's own look-at chain** (item 3): the game's look-at controllers on his mesh (Engine.SkelControlLookAt and its
//   kinds: ME1/ME2 BioPawnLookAtController, ME3's) turn his neck and chest toward whom the game has him look at
//   (HMM_PLR_lookAt_Def: neck and chest up to 50 degrees each, research/72). While arm IK drives first person (arm_ik::FirstPerson)
//   they compose at strength 0. The game's looks of other people are untouched. Every game.
// - **The sequels' start, stop and skid steps** (item 4): their root motion is refused already (game/CombatStance
//   UpdateStartSteps), but the legs still played the step. Each SFXGame.BioAnimNodeLocomotion node of the player's tree (children
//   Idle, Start, Moving, Stop, SkidTurn, PoseHolder) composes with Start's and SkidTurn's weight on Moving (the run) and Stop's on
//   Idle, whenever UpdateStartSteps acts (VR on foot, [Hands] startStopAnims = 0). ME2 and ME3 (ME1 clears the game's own flags).
// - **The power cast's poses** (research/76 section 14, beta blocker B5): while arm IK drives first person, each
//   SFXGame.BioAnimNodeBlendByPower of the player's tree (children Idle, Casting, Release, Using; ME1's `Power`, ME2's six
//   `Power-*` under the `PowerAdd` additives) composes with Casting's, Release's and Using's weight on Idle: the cast plays (its
//   notifies, the release, the projectile, the cooldown) and nothing of it reaches the drawn pose.
// - **The body's camera shakes** (2026-12-11, the owner: "even when I disable [the gun kick], it still visually kind of kicks
//   out of my arm" on the sniper rifle): each SFXGame.BioAnimNodeCameraShake at the top of the player's tree (ME1's CameraShake1-3)
//   composes with its Additive's weight on primary while game/CameraShake keeps the body's view shake off (VR on foot,
//   head-tracked, [Comfort] viewShake = 0). The shot's shake additive (FX_SniperFire1-3) moved Root and the Camera bone, so the
//   body, the gun and LE1's view, back 4-5 cm for 0.1 s on each sniper shot. Every game whose tree has the class.
//
// `mevr pose covers [lookat|steps|cast|shake] [on|off|auto]` (off: the broken run), logs `pose covers:`. Game thread.
namespace mevr::game::pose_covers {

// Once a game tick after arm IK (Mod.cpp): `firstPerson` arm IK drives first person this tick; `stepsWanted` the sequels' start
// and stop steps are refused this tick (combat_stance::StartStepsActive); `convoWalk` the player is walking during a held
// sequel conversation (Idle/Start/Stop/SkidTurn composed onto Moving so the walk cycle drives the legs).
void Tick(bool firstPerson, bool stepsWanted, bool convoWalk = false);
void Shutdown();
std::string Command(std::string const& rest);
// The heartbeat's line.
void LogStats();

} // namespace mevr::game::pose_covers
