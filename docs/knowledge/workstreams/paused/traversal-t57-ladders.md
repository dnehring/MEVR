---
type: Report
title: "One traversal system (T57): ME3 ladders, ME1 mount and fall"
description: "One traversal system (T57): ME3's ladders and ME1's mount and fall through one core; finished on main, with what still needs the game and the headset."
tags: [paused-work, traversal, ladders, t57]
status: living
timestamp: 2026-11-30T19:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-30T19:00:00Z }
---

# One traversal system (T57): ME3 ladders, ME1 mount and fall

- Session: T57 ladders, worktree `ladders-t57-092a8e`, started by "VR performance optimization" (local_7e1dcfa8-1fca-44ca-b602-06285ceb89e0); this session's own local_ id is not visible to it. Written: 2026-11-30

## Goal

T57 in `docs/trilogy-plan.md`: ME3's campaign ladders and ME1's mount and fall go through one shared traversal system, with one shared core and thin per-game adapters. The owner's design (memory "One traversal system", 2026-11-21): grip, then dip; hand over hand optional. From the top, the head and the rails above the landing take the grip (owner 2026-11-27).

## State

**Finished and on main.** Landing merge `d0c42ced`; main contains it.
- `a9c0f503`: TRV2's WIP (`bf40e0ea`) cherry-picked: the climb rules in `src/core/vr/Traversal.*` (Route, LadderRoute, RungAt, RailAt, Segments, InGrabZone, ClimbHands, ClimbPace, ClimbPhase, Advance, Dip) and the Rung/Rail/Ledge parts in `src/core/ik/HandContact.*`.
- `a984b0ae`, `870d36cc`: the driver and the adapters.
  - `src/game/TraversalClimb.*`: the one climb driver over `climb::Adapter` (nearest, all, guard, commit, cancel, observe, pawn, tracer, setPace, restorePace).
  - `src/game/Le3Traversal.cpp`: ME3's adapter. Ladders come from `BioWorldInfo.Ladders`, the climb starts through `CanUseLadder`/`TryUseLadder`, and the pace through the pawn's `CustomTimeDilation`. The game's own walk-in (`TickJumpDown`) and sprint-in (`AutoUseFromStorm`) are refused.
  - `src/game/Le1Traversal.inc`: ME1's observer. It watches `BioActiveMount`/`BioActiveFall` and shows a "Climb up"/"Drop down" label at `m_vBioMountLocation`.
  - Ladder rungs and rails become hand-contact capsules (`engine::adapter::kLadders`, LE3 only).
  - New rows in `engine/ReflectCheck.cpp` `CheckTraversalSystem()`.
  - Tests: `tests/TraversalTests.cpp`, `tests/HandContactTests.cpp`.
  - Check script: `tools/le2-halcyon-run/ladder.ps1`.
- `5d3db518`: the owner's "Both" (`ClimbSettings::railAboveM` = 1.0, `vr::traversal::RailAbove`; a grab zone only, never a collider). Docs updated: research/81 section 8, T57, ledger rows G63 and "Traversal, ladders", `notes/headset-checklist.md` ("One traversal system"), CHANGELOG.
- Settings: `[Traversal] climb = dip | ride | paced | use` (default `dip`), plus climbLetGo, dipPace, dipMaxS, climbFadeS, climbReachM, grabM, rungSpacingM, firstRungM, ladderWidthM, ladderFaceM, railAboveM, maxPace, holdPace, hangS, climbWalkIn.
- Branch `claude/ladders-t57-092a8e`: everything on it is on main.
- Uncommitted: nothing of this work (only an unrelated submodule pointer, `external/freetype`).
- TRV2's worktree and branch are removed; the ref is archived as `refs/archive/trv2-wip-bf40e0ea`.
- Not installed by this session (another session owns deploys).
- 2026-12-03, the owner in the headset (research/81 section 8.9): grips on the ladder's bars didn't take, only the sides did
  (the rungs' heights are guessed). Fixed on branch `claude/ladder-face-grip`: a grip anywhere on the face counts (`grabM` 0.15),
  hand contact takes the rails only, the cue reads "Grip ladder" (`Kind::LadderGrip`; a host change: needs the game closed and a
  redeploy). The owner's settings file carries a temporary `[Traversal] grabM = 0.25` (backup `settings.ini.before-grab`): take
  it out once the fix is installed.

## Verified

- Builds and tests: `build-trilogy` and `build-mono` build; ctest 86/86 in each; `check-spdx` and `check-okf` are clean.
- ME1's compiled objects (COFF sections compared, debug sections and timestamps ignored) changed only in the intended places: the observer in Traversal.cpp, the ReflectCheck rows, the shared core rules (unused on ME1), the new TraversalClimb.obj, and Mod.obj's build date.
- Fake headset, ME3, Save 31 then `me3-combat.ps1` (Firebase Dagger, `SFXNav_LadderNode_4`, 3 m):
  - Session `20261126-223750-391-LE3-ladders`:
    - The pace: ride 3.09 s against dip 0.53 s up; down (JumpDown) 2.38 s against 0.36 s.
    - A replayed hand climbed up under 0.45–0.53 s of black, with the tick on touch and the click on grip.
    - Both kinds of refusal by the game gave two buzzes (CanUseLadder said no; OnUse refused with a trooper 0.3 m away).
    - The floor lock and the base body held through the climb.
    - Hand contact had 12 capsules (10 rungs, 2 rails).
  - Session `20261127-062217-825-LE3-ladders2`: up 0.62 s with 0.53 s of black; down by a hand on the rail 0.8 m above the landing, 0.58 s with 0.47 s of black.
  - Both sessions restored with 0 differences and the lock released.
- The owner in the headset, 2026-12-03, Priority: Earth: a grip on a side climbed up (4.27 m in 0.62 s, 0.53 s of black);
  grips on the bars were refused until the face fix above.

## Not verified / known problems

- `paced` (hand over hand): built, but the hand isn't pinned to its rung during the climb, and no replayed pull has been seen in a game.
- ME2's vault (`Le2Traversal`) isn't on `climb::Adapter` yet.
- ME1's mount and fall haven't run in a game. No validation save stands Shepard at a mount volume, and a run would deploy a dev build over the installed one.
- Whether ME3's own walk-in climbs in VR is unknown. With `climb = use` (the rule off) a scripted walk into the ladder didn't start it.
- ME3's gap jump (custom actions 28/29, `Kind::GapJump`) and the sprint-in refusal haven't been seen: no jump node on this map, no sprint run.
- The black follows the frame rate: at 8 fps a dip took 1.61 s of black. The 2.5 s cap (`dipMaxS`) was never reached.
- Console requests stop while `slomo` is below 1, so a dip can't be slowed down for a snapshot.

## To resume

1. Read research/81 section 8 (8.1–8.8; 8.8 is the open list, written as an implementation guide), then T57 in `docs/trilogy-plan.md`, then `docs/knowledge/workstreams/traversal.md` (section TRV3).
2. Read `src/game/TraversalClimb.hpp` (the adapter contract), `src/game/Le3Traversal.cpp` (the reference adapter) and `tools/le2-halcyon-run/ladder.ps1` (the check).
3. Paced pin and pull:
   - Pin the hand to the gripped rung with `HandContact::Pin` while `climb = paced`.
   - Feed the pull into `ClimbPace`.
   - Check: `ladder.ps1 -Grip hand` with a replayed pull recording (`make-walk-recording.py` with a hand pull). Pass when the climb's time follows the pull and the hand stays on its rung.
4. ME2's vault onto the adapter:
   - Run `tools/le2-halcyon-run/vault.ps1 -Runs 3` before the change (baseline).
   - Write `climb::Adapter` functions in `src/game/Le2Traversal.cpp`.
   - Run vault.ps1 again. Pass when the numbers match the baseline.
5. ME1's mount run:
   - Make a save at a mount volume (`tools/le1-save.py write` a place next to a `BioActiveMount` trigger), or find one with `tools/save-dictionary.py`.
   - Run with `tools/fake-headset-session.ps1` (it backs up and puts back the installed build).
   - Check the log for the observer's begin/end lines with time, rise and run, and that the floor lock holds.
6. Gap jump and sprint-in: find an ME3 map with jump nodes (the `game-data-census` skill: ladders and cover moves), then repeat ladder.ps1's pattern there.
7. Every game run: `run-lock.ps1`, back up saves, 30-min cap. Land with `tools/land-on-main.py`; never push.

## Waiting on the owner

- In the headset (`notes/headset-checklist.md`, "One traversal system"):
  - Does grip-then-dip feel natural, from the top too, seated and one-handed? Answers: yes / dip too long or short (`dipPace`, `climbFadeS`) / prefer `ride`.
  - `ride` against `paced`: which should be offered, and which by default? Default today: `dip`.
  - Is the refusal's two-buzz pattern clear? Answers: yes / stronger / add a visual.
  - ME1: is the mount label legible, and is the view steady through a mount or fall?
- Design, only if `paced` is pursued: hand over hand with a pinned hand, or a pull scaled to the hand's travel? Ask before building (memory "Ask before interaction designs").
