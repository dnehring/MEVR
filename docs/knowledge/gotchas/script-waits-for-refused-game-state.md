---
type: Gotcha
title: A level script waits for a game state the VR mod refuses
description: The mod refuses some of the game's own states for a VR player (cover, the cover camera); a Kismet sequence that polls for that state never moves on, and the story stops with no error
tags: [cover, kismet, level-scripts, sequels]
status: stable
timestamp: 2026-11-26T23:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-26T23:30:00Z }
bitten: [2026-11-26]
---

# Symptom

| wording | where |
|---|---|
| "it says press A to get to cover, and so it means I cannot proceed through the game" | the owner, ME2's new career, Lazarus Station's cover tutorial (`LS7_Cover_Tutorial_A`), 2026-11-26 |
| the HUD's cover prompt shown hundreds of times a period, `posture: refused a cover entry` (noCover = 1) or nothing at all (noCover = 0, A going to the selected object) | the same run's `LE2MEVR.log` |
| "I thought we fixed this previously" | the owner: research/23 section 5 had only assumed no script waits for cover |

# Cause

A VR rule that refuses a game state (here `[Hands] noCover`: the player is never in the game's cover) also hides that state from
the level's Kismet. ME2 and ME3 have sequences that loop on a check of it: a script `SFXSeqAct_IsInCover` / `SFXSeqCond_IsInCover`
asking `BioPawn.IsInCover()`, the native `SFXSeqAct_IsPawnInCover` comparing the pawn's `CurrentLink` with its cover links. They
answer "no" forever, and nothing in the log says so.

# Check

- Census the game's data for checks of the refused state before calling it "never needed": `conversation-scan <BioGame>
  <out.jsonl> --class-census "<regex>" --game LE2|LE3`, then `--sequence <package>:Main_Sequence` on a hit, and read whether the
  check's "no" output loops back (a `SeqAct_Delay` into the same check).
- In the game: `mevr cover scripted test` (the verdict the scripts get), the log's `scripted cover:` lines.

# Fix in place

`game/ScriptedCover` (research/23 section 9) answers the level's cover checks from the body while the game's cover is refused.
For any other refused state (a cover action, a roll, a camera mode), census its checks the same way before shipping the refusal.
The other direction too: a script that *forces* the refused state (ME2's and ME3's `SFXSeqAct_ForcePlayerIntoCover` calls the
controller's `AcquireCover`, even during a save's load) is refused at the game's entry for the VR player, its outputs left to the
op (`game/ScriptedCover` `DecideEntry`, research/le2-tutorial-gates.md "Lane BETA5"). Census a forcing op's script before
assuming the snapping refusal covers it: the snapping is refused only in the A press's path.

# Citations

- [research/23 section 9](../../../research/23-cover.md): the census, the native check (LE2 0xBC1D00, LE3 0xC2E150) and the rule.
- `src/game/ScriptedCover.cpp`, `src/engine/KismetCoverCheck.cpp`, `src/core/vr/ScriptedCover.cpp`.
