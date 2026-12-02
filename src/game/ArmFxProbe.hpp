// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>

namespace mevr::vr::vfx {
struct ShellPoint;
}

// The biotic arm spike (research/106 section 7; test only, the console's `mevr armfx`): the game's own effects on Shepard's
// first-person arm, to see which of them make the arm look charged with biotics on any armour:
//   emt list                 the effects materials Shepard's materials offer (ME2, ME3: their groups' names; ME1: the enum)
//   emt <type|name> <0..1>   BioPawn.SetEffectsMaterialType and SetFractionOfEffectsMaterialEnabled on Shepard
//   emt off                  back to none
//   find <text>              loaded effect templates (BioVFXTemplate, ParticleSystem, ...) whose path holds <text>
//   crust <text> [seconds]   BioVisualEffect.CreateCrustEffect of the first such template on Shepard (ME1, ME2)
//   tint <r> <g> <b>         the live omni-tool gauntlet's colour particle parameters (game/OmniTool TintForTest)
//   parts | part <i|all> <name|off> [fraction] | mic <i> <scalar> <value>   the effects material per mesh piece (section 8)
//   shell on [stride] [offset cm] [frame|persistent|vfx] | shell off | shell   the arm's shell (research/106 section 9:
//                            `mevr-rig shell` from the game files, core/vr/ArmShell) posed on Shepard's skeleton and drawn as the
//                            game's debug lines (the frame's or the persistent ones; ME1 draws neither in the eyes), every `stride`th
//                            edge, or as our renderer's dots (`vfx`, HostServices v52), `offset` cm out along the surface: does it sit
//                            on the armour's plates in every pose
//   wear [<mesh>|off]        another armour mesh loaded in the level put on Shepard's body (the shell's second armour); none: the list
namespace mevr::game::arm_fx_probe {

std::string Command(std::string const& rest);
// The shell, while on (game thread, each mod tick): the game's lines, or `publishShell`'s dots (null on a host without v52).
using ShellPublish = void (*)(vr::vfx::ShellPoint const* points, std::uint32_t count);
void Tick(ShellPublish publishShell);

}  // namespace mevr::game::arm_fx_probe
