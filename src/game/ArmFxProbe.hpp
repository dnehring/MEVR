// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// The biotic arm spike (research/106 section 7; test only, the console's `mevr armfx`): the game's own effects on Shepard's
// first-person arm, to see which of them make the arm look charged with biotics on any armour:
//   emt list                 the effects materials Shepard's materials offer (ME2, ME3: their groups' names; ME1: the enum)
//   emt <type|name> <0..1>   BioPawn.SetEffectsMaterialType and SetFractionOfEffectsMaterialEnabled on Shepard
//   emt off                  back to none
//   find <text>              loaded effect templates (BioVFXTemplate, ParticleSystem, ...) whose path holds <text>
//   crust <text> [seconds]   BioVisualEffect.CreateCrustEffect of the first such template on Shepard (ME1, ME2)
//   tint <r> <g> <b>         the live omni-tool gauntlet's colour particle parameters (game/OmniTool TintForTest)
namespace mevr::game::arm_fx_probe {

std::string Command(std::string const& rest);

}  // namespace mevr::game::arm_fx_probe
