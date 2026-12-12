// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// The skycab's shell at run time (research/130, the owner 2026-12-10/11): the taxi the player drives in the Lair's chase
// (SFXVehicleHover_TaxiCab, VEH_TXI_MDL) is drawn as the game's own cutscene car (CIN_VEH_FlyingCar_World, already in the
// player's chase package), carried on the taxi's Chassis bone, with the taxi's own mesh hidden. Nothing of the game's ships:
// the mod points the engine at the player's own mesh. Defaults on with the complete payload. SkycarShell = 0 disables it.
namespace mevr::game::skycar_shell {

#if defined(MEVR_GAME_LE2)
std::uintptr_t AttachedTaxi();
bool Tick();                             // game thread, each frame: set up on the taxi, or take down without one; true
                                         // while the passenger is seated (game/SkycarPassenger: the pose hook is needed)
void Stop(bool exiting);                 // the carrier destroyed, the taxi's mesh shown again
std::string Command(std::string_view args);  // `mevr skycarshell [on|off|auto|status|offset x y z|yaw u]`
#endif

} // namespace mevr::game::skycar_shell
