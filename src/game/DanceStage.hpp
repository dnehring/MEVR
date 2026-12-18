// SPDX-License-Identifier: MIT
#pragma once

#include <string>

// A local dance stage (tools/dance-stage/README.md): several characters at once, each looping one of the clubs' dances from
// our package MEVR_Dances_<GAME> (tools/rig `dances`, built from the player's own game files), placed on an arc in front of
// the player and facing them. The body each wears is game/Hair's (a rigged stand-in, so the soft tissue moves). Developer
// tool, off until a `mevr dance` command; `mevr dance stop`, a level change or shutdown puts every dancer's animation sets,
// gestures and visibility back (not the place: they stay where they danced).
//
//   mevr dance load                         loads MEVR_Dances_<GAME>.Dances (DynamicLoadObject) and lists its dances
//   mevr dance list                         the dances loaded (ours and any other loaded sequence named Dance)
//   mevr dance add <who> <dance> [slot] [rate]
//                                           <who>: part of a stunt actor's or pawn's name or body/hair mesh; <dance>: part of a
//                                           dance's name (`pod_01`, `kneeling04`) or `any` (the next one not yet danced);
//                                           slot 0.. on the arc (default the next free), 2 m out, 40 degrees apart
//   mevr dance next                         every dancer to the next dance
//   mevr dance room [list|clear|restore] [radius]
//                                           the room's small props within the radius (units, default 220) of a dancer (the bed,
//                                           the dressers: a clubs' dance loop ignores them): list says which, clear hides them and
//                                           takes their collision away, restore (or stop) puts them back
//   mevr dance stop                         everyone put back
//   mevr dance status
namespace mevr::game::dance_stage {

#if defined(MEVR_DEV_TOOLS)
std::string Command(std::string const& args);
void Tick(double deltaSeconds);
std::string StatusJson();
void Shutdown();
#else
inline std::string Command(std::string const&) { return {}; }
inline void Tick(double) {}
inline std::string StatusJson() { return "{}"; }
inline void Shutdown() {}
#endif

} // namespace mevr::game::dance_stage
