// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>

namespace mevr::vr::vfx {
struct ShellPoint;
struct ArmShellHeader;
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
//   shell on [stride] [offset cm] [frame|persistent|vfx|skin] [layers] | shell off | shell | shell dump <file>
//                            the arm's shell (research/106 sections 9 and 10: `mevr-rig shell` from the game files, core/vr/ArmShell)
//                            posed on Shepard's skeleton and drawn as the game's debug lines (the frame's or the persistent ones; ME1
//                            draws neither in the eyes), every `stride`th edge, or by our renderer (HostServices v52) as dots (`vfx`:
//                            does it sit on the armour's plates in every pose) or as the biotic skin's `layers` (`skin`, vr::vfx
//                            kSkin... bits, default the channels), `offset` cm out along the surface; `dump` writes what the host was
//                            sent next tick (the frozen frames of section 10: mevr-vfx-preview --arm)
//   wear [<mesh>|off]        another armour mesh loaded in the level put on Shepard's body (the shell's second armour); none: the list
namespace mevr::game::arm_fx_probe {

std::string Command(std::string const& rest);
// The shell, while on (game thread, each mod tick): the game's lines, or `publishShell`'s dots (null on a host without v52).
// Also the player's arm, the new design (the owner, 2026-12-02: "keep everything about the new design"): while game/PowerWheel's
// ArmMetersNow asks for layers (a gesture tile equipped, on foot), the shell of what Shepard wears drawn as the biotic skin with
// them; the console's `shell on` wins for its test.
// `headerGestures`: the host takes the header with the badges' gestures (HostServices v59); else it is sent at v58's size.
using ShellPublish = void (*)(vr::vfx::ArmShellHeader const* header, vr::vfx::ShellPoint const* points, std::uint32_t count);
void Tick(ShellPublish publishShell, bool headerGestures);
// A shell fits what Shepard wears, as far as known (true before the first try: the first overlay doesn't flash up while the shell
// loads); false where none was found (ME3 for now, an armour `mevr-rig shell-all` didn't reach). Game thread.
bool PlayerArmReady();

}  // namespace mevr::game::arm_fx_probe
