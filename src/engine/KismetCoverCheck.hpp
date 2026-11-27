// SPDX-License-Identifier: MIT
#pragma once

namespace mevr::hook {
class Context;
}

// The sequels' native Kismet check "is this pawn in cover at one of these cover links?" (SFXSeqAct_IsPawnInCover, research/23
// section 9): its Activated (USequenceOp vtable slot 128; LE2 0xBC1D00, LE3 0xC2E150, the class's own override) reads the
// action's Pawn variable (or that controller's pawn), then for each CoverLink among its Targets compares the pawn's
// CurrentLink with it, and fires output 0 ("Yes") on a match, else output 1 ("No"). A VR player never has a CurrentLink, so
// every such check says No. A post-hook lets game/ScriptedCover give the script the answer from the player's body: it runs
// after the game's own, on the game thread (the level's sequence update), and may rewrite the two outputs' impulses.
// No address on LE1 (ME1 has no such action).
namespace mevr::engine::kismet_cover_check {

// Called after the game's Activated with the action; the game module reads and writes its fields through our reflection
// layer. Null: nothing after the game's own answer.
using After = void (*)(void* action);

// The hook goes in once (lazily): false if it couldn't (no address for this game, not a function start, refused).
bool Install(hook::Context& init);
// False: still live (or a call still inside it after waiting), so this module must stay loaded.
bool Uninstall(hook::Context& init, bool waitForCalls);
bool Installed();

// Game thread.
void SetAfter(After after);

} // namespace mevr::engine::kismet_cover_check
