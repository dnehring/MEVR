---
type: Report
title: "ME2 tutorial gates, the reload, B/Y and the power wheel toggle, vague voice orders"
description: "ME2's prologue tutorial steps VR can't satisfy (cover, the reload), the reload on the gun hand, B/Y and the power wheel toggle, vague voice orders."
tags: [paused-work, tutorial, controls, me2]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# ME2 tutorial gates, the reload, B/Y and the power wheel toggle, vague voice orders

- Session: Mass Effect 2 cover crouch registration (a4de7d); Written: 2026-11-30

## Goal

The owner playing ME2's Lazarus prologue in VR kept hitting tutorial steps VR can't satisfy (cover, the reload) and controls
that didn't work in VR. "Remove that blocker for the tutorial or figure out a better system"; then: the reload on the gun hand's
button, squad placement on Y, the game's power wheel usable, and vague voice orders ("Jacob, use your biotics") carried out.

## State

All landed on main and installed on all three games (play-latest at ac3d8754, 0.5.0+ac3d87544e, 2026-11-29). Nothing of this
session is uncommitted or on a branch.

- 1a718bf2 `game/ScriptedCover`: a scripted cover check is judged from Shepard's pawn plus the head's real step since the
  recenter (at most 0.75 m; `[Cover] scriptedFrom = eyes|body`).
- 35fce5b3 `game/Reload` `ReloadOnEmpty`: an empty magazine with spare clips reloads itself once the gun is in the right hand
  (`[Reload] onEmpty`, default 1), through `SFXGameModeDefault.TryReload`.
- 7cd07fc1 `tools/play-latest.ps1`: refuses only while a game it installs to runs.
- dc5b4651 `lazarus-gates.ps1 -Phases ls10-draw` (run LS7 first: `cover-crouch.ps1 -Phases step`); LS10's reload event saves only
  at `ProCer_LevelState` == 10 (research/le2-tutorial-gates.md).
- 12cff8c8 Y reload (superseded by afa2a69b), the pad flag `kFlagModOwnsY` (bit 29, then named modReloadY),
  `Latches::yKept`, `make-walk-recording.py` part `y`, `lazarus-gates.ps1 -Phases y`; ME2/ME3 pad bindings read from their
  configs into the gestures-and-input audits (INP-20).
- 7a6f13ec `vr::scripted_cover::IsTutorialCheck` + `[Cover] scriptedTutorials = skip` (default): a cover check whose op path
  names a tutorial is answered yes at once (LS7, LS15, LS25); `engine::call_function::AnswerCallerObject()` gives answer
  handlers the calling frame's object.
- afa2a69b B and Y swapped on foot: B reloads (`[Reload] bButton`, `ReloadOnB`) on ME2/ME3; Y is squad placement from the LEFT
  hand (`game/SquadPlace` `kHand = 0`, `controllers.left`, `Options::modOwnsY`); ME1's medi-gel goes from B as the game's Y
  (`Options::bAsGameY`, `kFlagBAsGameY` bit 30, `Latches::bAsY`); test `TestReloadY`.
- 3a5c89ab Voice: `squad_parser` tag `AnyPower` ("biotics", "powers", "abilities"...) picks the named squadmate's first ready
  hostile power; `squad_context::Validate` falls back to the nearest group when no target is named, aimed at or looked at.
- 41fa92d6 The game's power wheel by the right stick click is a toggle (`gamepad::PowerHoldFromStickClick`: hold or lone tap
  opens, the next press closes, `Phase::TapWait`, `PowerWheelClosedByGame`); `TestPowerHold` updated.

## Verified

- Unit tests: 96/96 (`build`), squad phrasings 180/180, `TestReloadY`, `TestPowerHold`, `TestTutorialCheck` (ScriptedCoverTests).
- Fake headset, ME2, Save_0001 of the owner's Lazarus career:
  - sessions `...-LE2-reload-on-empty` (2026-11-29): LS7 then LS10 with the pistol drawn and no trigger: `reload: the
    magazine is empty`, `GenerateTutorialEvent`, the tutorial's `SFXSeqAct_SaveGame_1`.
  - Y reload (before the swap): Y at 12/0/51 refused, one shot then Y 11/1/51 -> 12/0/50, no `TryUsePower`.
  - scriptedFrom eyes: 1.31 m "too far", head 0.5 m ahead 0.81 m "standing at low cover".
- Every run restored with "verification: 0 differences".

## Not verified / known problems

- Nothing of afa2a69b, 3a5c89ab, 41fa92d6, 7a6f13ec has run in the game (the owner checks in the headset).
- ME3: none of it run (Y/B, the reload, the tutorial skip; ME3's Earth prologue checks).
- Found, not fixed: the left trigger reaches the sequels as LB, whose tap is `TryUsePower 0` (quick power 1): a pull under
  0.3 s may cast a power [verify with `mevr calltrace`].
- The weapon wheel: with biotics by gesture equipped, the left trigger is the biotics' focus whenever the left hand is free,
  the weapon wheel only with the hand on the foregrip ("unreliable" to the owner). Undecided (below).
- A partial magazine still reloads only by B; the reload by hand (`[Reload] enabled`) stays off until its gesture is
  redesigned (the owner: rack feels wrong; per-weapon rack positions like Shepard's own reload).
- Code smell: `game/Reload` keeps `gY*` names for the B button's state; `game/SquadPlace` keeps a dead `melee`/`gStoodDown`
  stand-down (always false now).

## To resume

1. Read docs/systems/weapons.md "The reload (ME2, ME3)", docs/systems/squad.md "Squad placement by an arc" (its 2026-11-29
   note), docs/systems/input-and-movement.md (scripted cover), research/le2-tutorial-gates.md (LS10), research/23-cover.md
   section 9 (the tutorial skip).
2. Ask the owner how B, Y, the power wheel toggle and "use your biotics" felt in the headset; fix from the LE2 log
   (`reload: B:`, `squad place:`, `holsters: the right stick click`, `voice:` lines).
3. The LT tap: `mevr calltrace 10 tryusepower` on ME2 with a short left-trigger pull; if it casts, keep LB from the game on a
   tap shorter than 0.3 s (game/SquadWeapons' trigger route) or send only the hold.
4. The weapon wheel decision (below), then implement in `squad_menu::RouteTrigger` / game/PowerWheel's biotics focus.
5. ME3 checks: `tools/le2-halcyon-run` with `-Game LE3 -RendererPreview` (skill `sequel-run`): B reload, Y placement, the Earth
   prologue's cover checks.
6. Cleanup: rename `gY*` in game/Reload to `gB*`; drop SquadPlace's dead stand-down.

## Waiting on the owner

- Headset: do B (reload), Y (squad placement from the left hand), the right-click power wheel toggle and "Jacob, use your
  biotics" work as wanted? Options: yes / adjust (which).
- Weapon wheel with biotics equipped: (a) keep the left trigger as the biotics' focus and open the wheel by holding it still,
  (b) move the wheel to another control (the right stick flicked down is free), (c) keep as is but show which one is coming?
- The reload gesture redesign (per-weapon rack like Shepard's): later, or never?
