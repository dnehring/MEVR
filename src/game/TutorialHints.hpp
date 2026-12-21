// SPDX-License-Identifier: MIT
#pragma once

// ME2's and ME3's tutorial hints off in VR (the owner, 2026-11-30: "Hide tutorial prompts"). The hints name the pad's buttons
// ("vault over the barricade" with a button VR doesn't use: VR's vault is the double A at the cue, B is the reload), so the
// game is told what its own Gameplay option "show hints off" would tell it: both games' hint system asks
// SFXGame.BioHintSystemBase.IsHintsOptionDisabled, which reads SFXGame.SFXProfileSettings.AreHintsEnabled (the profile's
// setting 67 on ME2, 62 on ME3). ME2's IsHintsOptionDisabled is a script event and AreHintsEnabled a script function; ME3's
// IsHintsOptionDisabled is native and AreHintsEnabled an event. So both are answered both ways: a ProcessEvent post-handler
// (native callers) and a CallFunction answer handler (script callers): IsHintsOptionDisabled true, AreHintsEnabled false.
// The player's profile is never written. Only hints: the tutorial gates are the levels' own (research/le2-tutorial-gates.md;
// the cover checks are game/ScriptedCover's), notifications (codex, journal, achievements) are another path.
// `[Game] hints = 1` gives the game's own option back. Not on ME1 (not asked; its hints are another system). Log prefix `hints:`.
// One exception on ME2 (the owner, 2026-12-03): the heavy weapon's tips (LS36's, and the weapon wheel's tutorial hints) are
// shown with our text, both hands over the shoulders and both grips (game/Holsters' back grab), while [Holsters] heavyBackGrab
// is on: ShowHint's srDefaultText picks them, and the two strings ShowHint reads (SFXGame.GetSimpleString) are replaced.
// The squad's lessons the same way (the owner, 2026-12-20): Lazarus' squad power hints name the right stick click's squad power
// wheel at the right hand, Freedom's Progress' squad order hint names Y's arc from the left hand (TutorialHints.cpp kRewrites).
namespace mevr::game::tutorial_hints {

// Registers the handlers (before the ProcessEvent and CallFunction hooks go in). False on ME1 or when nothing resolved.
bool TryStartup();

} // namespace mevr::game::tutorial_hints
