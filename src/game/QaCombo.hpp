// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

// `mevr qa ...`: the QA combinations' runtime adapter on every game (research/88, tools/qa-combos; docs/trilogy-plan.md T61).
// A test tool, reached only through the development builds' console request; nothing runs on its own.
//   status                                   one JSON line: the game, the pawn's class, its powers with class and rank (the
//                                            sequels; ME1's on the wheel's roster), the power wheel's state (its roster and
//                                            the equipped power), the carried weapons, the squad, the world and the place
//   place <x> <y> <z> [yaw degrees]          the player's pawn moved with the game's own Actor.SetLocation, it and its
//                                            controller turned with SetRotation (ME1's place; the sequels' is the save's)
//   power <Package.Class> [rank] [package]   the sequels: the power's class found or loaded (FindClass; else the game's own
//                                            SFXEngine.LoadSeekFreeObject of <package>, ME2's class package by BIOEngine.ini's
//                                            DynamicLoadMapping, then of the power itself; else Core.Object.DynamicLoadObject),
//                                            the game's own SFXPowerManager.AddPower unless GetPowerByClass has it, then Rank
//   rank <PowerName|Class> <rank>            the sequels: one power's Rank (a journalled write)
// ME1 grants its powers through the game's own console (GiveBonusTalent, ScaleTalentByIncrement); tools/qa-combos sends those.
// Game thread only (the console request's tick).
namespace mevr::game::qa_combo {

#if defined(MEVR_DEV_TOOLS)
std::string Command(std::string_view args);
#else
inline std::string Command(std::string_view) { return {}; }
#endif

} // namespace mevr::game::qa_combo
