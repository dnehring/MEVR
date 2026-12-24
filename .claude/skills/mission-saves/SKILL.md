---
name: mission-saves
description: Uses the save editor and generator - writes a save at each of an ME3 mission's own checkpoints so any part of any mission can be loaded and checked without playing up to it, picks the save for a place (an Atlas, a mounted gun, a fight), loads and judges them in the running game (tools/mission-saves.py, tools/le2-halcyon-run/mission-saves.ps1), and edits a single save's level, place, plot or streaming on ME1 and ME2 (tools/le1-save.py, le2-save.py). Use when a level, mission or encounter must be reached, replayed or audited without a hand-made save, when the owner asks for the save editor or for saves along a mission, when testing the Atlas or a mounted gun, or when porting the generator to ME2.
---

# Saves anywhere in a mission

research/135 is the guide (how a checkpoint resumes, what loaded, the known gaps). Generated saves are game data: they stay in
`%LOCALAPPDATA%\MEVR\scene-data\le3\missions`, never in the repository. A player's save is only read, never written over.

## 1. What works on which game

| Game | Saves along a mission | Editing one save |
|---|---|---|
| ME3 | **yes**: `tools/mission-saves.py` | `tools/le3-save.py prepare` (a strict recipe) |
| ME2 | **no**, see section 5 | `tools/le2-save.py write` (plot, place, streaming), `diff` / `--rewind` (a story beat again) |
| ME1 | scenes, not missions: `tools/conversation-sweep.py saves` (a save in front of each conversation) | `tools/le1-save.py write` (level, place, plot), `diff` / `--rewind` |

For a class, powers or weapons rather than a place: the skill `qa-combinations`.

## 2. Find the save (no game needed)

All 32 missions are already written on the owner's machine; look before writing.

```powershell
python tools/mission-saves.py dictionary          # every save written and how its last load went
python tools/mission-saves.py list BioP_Cat004    # a mission's checkpoints in order, with their doubts
python tools/mission-saves.py places --kind atlas # or gun: where each one stands
```

Read the doubts first:

- **"turned on to show its package"** or **"its package does not show there"**: usually wrong (7 of 11 loads). Take a neighbour.
- Other doubts, or none: 26 of 28 landed.
- **`BioP_End001` and `BioP_End002` (the final mission): don't use any.** They ignore the checkpoint (research/135 section 6).
  The mission's own test jumps (`tools/le2-halcyon-run/me3-jumps.ps1`, `mission-saves.py jumps <map>`) reach London's places, but
  still in the opening's cutscene mode. They work for the rides (Rannoch's chase, Mars' gondola).

## 3. Write saves

```powershell
python tools/mission-saves.py scanner                                             # once: builds the scanner `scan` uses
python tools/mission-saves.py scan BioP_Cat004                                    # once per mission: its script
python tools/mission-saves.py write BioP_Cat004 BioP_GthN7a --base <save.pcsav>   # a save at every checkpoint with a place
python tools/mission-saves.py write BioP_GthN7a --base <save.pcsav> --only 12 --squad ""      # one again, nobody beside Shepard
python tools/mission-saves.py write BioP_OmgJck --base <save.pcsav> --package BioD_OmgJck_600DockBay --place=-6950,-26898,-494,0
```

- `--base` gives the class, powers, weapons and the story outside the mission. Use a save with a weapon loadout; never one from the
  career the owner is playing without asking.
- `--squad ""` for a gun or a tight place: the squad spawns on top of Shepard and hides what you check.
- Name many missions in one call: starting Python costs more than a mission does.

## 4. Load and check in the game

The game must be free: skill `sequel-run` (the lock, prep, launch, and the restore in a `finally`). Inside an open ME3 stretch:

```powershell
tools\le2-halcyon-run\mission-saves.ps1 -Holder <you> -Map BioP_Cat004 -Only 3,14   # about 40 s each, a verdict and a snapshot
tools\le2-halcyon-run\atlas-use.ps1 -Holder <you>          # after BioP_OmgJck 1600: board, walk, turn, fire, melee, leave
tools\le2-halcyon-run\atlas-arms.ps1 -Holder <you>         # aboard (atlas-use.ps1 -BoardOnly first): the arms, hand aim, rocket, swing
tools\le2-halcyon-run\mounted-gun-use.ps1 -Holder <you>    # after BioP_GthN7a 12: man, grip, swing, fire, let go
tools\le2-halcyon-run\reaper-laser.ps1 -Holder <you>       # loads BioP_Gth002 12 itself: Rannoch's Reaper, the laser, the fight
```

- The save goes through slot 990 of a career folder; the stretch's restore moves it aside.
- Sample: one save per mission or per kind of place, not all 446. A load that fails twice is a finding, not something to retry.
- Look at the snapshot as well as the verdict: `ok` says Shepard stands in the right place with the right part shown, not that
  the fight started.
- Check the frame rate first. On a busy machine (5-50 frames a second) short presses are lost and time-boxed traces end early.
- `results.jsonl` beside the manifest keeps each verdict; put anything new about a mission in research/135 section 6.

## 5. ME2: what is missing

Checked 2026-12-22, offline, on `BioP_OmgGrA` and `BioP_PrsCvA`. ME2's levels mark checkpoints the same way (526
`SFXSeqAct_SaveGame`, 1,072 `SFXSeqVar_SavedBool`), its saves hold the same `streaming_states`, `levels` and `kismet_records`, the
scanner reads its missions (`--game LE2`, 6 s each) and `list` finds the checkpoints (10 and 6). To do:

1. **The place**: only 1 of those 16 checkpoints got one. The rule follows ME3's touch volumes and teleports; read what leads to
   an ME2 save. The floor nodes are read as `le3-<map>.jsonl`; ME2's are `scene-data\le2\reach\nav\le2-<map>.jsonl`.
2. **The game's constants**: the data folder, `--game LE3` in `scan`, the squad's plot bools (`PARTY`) and the start checks.
3. **The writer**: `compose` / `encode` use le3-save's v59 schema; ME2 needs le2-save's v30.
4. **The runner**: `mission-saves.ps1` is ME3-only (`-RendererPreview`, `le3-current.json`).

Build it as one generator with a small adapter per game, not a copy (CLAUDE.md "One trilogy, one ledger").

## 6. After a change

`python -I tests/MissionSavesTests.py` (ctest `mevr-mission-saves`; an invented mission, no game files).
