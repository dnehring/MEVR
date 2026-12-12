// SPDX-License-Identifier: MIT
#pragma once

#if defined(MEVR_GAME_LE2)

#include <cstdint>
#include <string>
#include <string_view>

namespace mevr::ue3 {
struct Object;
}

// research/130 step 4: Liara in the skycab's passenger seat, made at run time from what the chase already has. Her pawn
// (`SFXPawn_Liara_0`, the chase conversation's owner) is live through the chase; her body, head and headgear are copied from it
// (each mesh and its materials) onto spawned carriers, whose components ride the taxi's Chassis bone at the seat. Her pose is
// one of our generated clips (tools/motion: `seat-passenger-liara`, ARDY "sits still ... hands resting on her thighs"),
// written by the shared seated writer (engine/SeatPose) with her pelvis at the seat's hip point. Nothing of the game's level
// is changed: game/SkycarShell makes and drops her with the cabin. LE2 only.
namespace mevr::game::skycar_passenger {

// Game thread, each tick while the shell's cabin is on the taxi: makes her once her pawn and the clip are there (retried each
// second). True while she is seated (the pose hook is needed).
bool Tick(ue3::Object* controller, ue3::Object* taxiMesh, std::uint64_t bone);
bool CinematicMenu();
// The mission drops the walking squad when it possesses the taxi.
void ObserveSquadmate(ue3::Object* world, ue3::Object* pawn);
// Gone with the cabin (a cutscene, another taxi, the shell off, unload).
void Drop(char const* why);
// engine/BonePose's UpdateSkelPose hook, right after the engine composed a body.
void AfterPose(ue3::Object* component);
// `mevr skycarshell passenger [on|off|at x y z|yaw u|clip <name>]`; the status line.
std::string Command(std::string_view args);
std::string Status();

}  // namespace mevr::game::skycar_passenger

#endif
