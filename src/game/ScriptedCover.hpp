// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

// The level scripts' "is the player in cover?", answered from the VR player's body (research/23 section 9, 2026-11-26; rule
// core/vr/ScriptedCover). ME2 and ME3 never snap a VR player into cover ([Hands] noCover), and some scripts wait for the
// game's cover: ME2's first mission held the owner at its cover tutorial (LS7_Cover_Tutorial_A loops on SFXSeqAct_IsInCover
// until it says "In Cover"; LS15_VaultTutorial and LS25_CoverTutorial on SFXSeqAct_IsPawnInCover at their crates). Three
// kinds of check, all answered for the player's pawn only, only while the game's cover is refused (game/posture
// RefusingCover: VR on foot with noCover):
// - scripted ones (ME2's SFXGameContent.SFXSeqAct_IsInCover, ME3's SFXGameContentLiveKismet.SFXSeqCond_IsInCover): their
//   Activated asks BioPawn.IsInCover, answered true inside a Kismet op's Activated (engine/call_function) when the player
//   has taken cover at any slot near them;
// - the native one (SFXGame.SFXSeqAct_IsPawnInCover, its Activated hooked by engine/kismet_cover_check): its "Yes" output
//   when the player has taken cover at a slot of one of its Targets' cover links.
// Settings: [Cover] scripted (1; 0 the game's own answer), scriptedReachM (1.0), scriptedFrom (eyes: the pawn moved by your real steps; body: the
// pawn's location). Logs `scripted cover:`.
namespace mevr::game::scripted_cover {

// Finds the script functions and fields, registers the answer handler. Before the CallFunction hook goes in; false until the
// script packages have loaded (true at once on LE1, where there's nothing to answer).
bool TryStartup();
// The native check's hook is wanted (the sequels, the module started): Mod.cpp puts engine/kismet_cover_check in (once).
bool WantsHook();
// The function the native hook calls after the game's answer (game thread).
void AfterNativeCheck(void* action);
// After game/posture's tick: whether the player can be answered this tick. Game thread.
void Tick();
std::string StatusJson();
void LogStats();
// `mevr cover scripted [on|off|auto | test]`. Game thread.
std::string Console(std::string_view args);
void Shutdown();

} // namespace mevr::game::scripted_cover
