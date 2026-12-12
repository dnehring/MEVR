---
type: Gotcha
title: The scene tools' data lost in a cleanup of scratch/ (the reach chain, the proven pool)
description: "The scans, the scene ledger, scene-reach's routes and the runner's history lived in scratch/, which a drive cleanup took on 2026-12-05; the sequels' proven pools read 0 for a block. They live in %LOCALAPPDATA%\\MEVR\\scene-data now (tools/scene_data.py), a guard row refuses deleting it, and one command makes the rest again."
tags: [tooling, scenes, first-person, data]
status: stable
timestamp: 2026-12-11T23:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-11T23:30:00Z }
bitten: [2026-12-06]
---

# Symptom

| wording | where |
|---|---|
| "ME2's and ME3's proven pools read 0 for the whole block" | research/121 section 5, the second first-person block (2026-12-06) |
| `scratch/scene-reach`, `scene-ledger` and `cutscene` are gone from the main checkout | the session ledger's note of 2026-12-06 01:22 |
| `scene-sweep.ps1` samples nothing for ME2 or ME3; `scene-reach.py routes` says `--scans: no scan files` | any sweep after the loss |

# Cause

`scratch/` is the repository's throw-away folder (gitignored, every session writes into it, a cleanup may empty it). The reach
chain kept its inputs (the scans, the doors), its outputs (the ledger, the routes) and the runner's history (`results.jsonl`, the
only record of which scenes the runner has started: the proven pool) there. A drive cleanup between 2026-12-05 20:33 and
2026-12-06 01:20 removed them.

# Check

`python -I tools/scene_data.py status`: each game's steps (`ok` with a date, or `MISSING`) and the history's run count.

# Fix in place

Since 2026-12-11 (the owner: build it so it can't be destroyed):

- The data lives in `%LOCALAPPDATA%\MEVR\scene-data\<game>\{scan, doors.txt, ledger, reach, cutscene}` (`MEVR_SCENE_DATA`
  overrides), beside the stance records, shared by every checkout and worktree, with a `README.txt` that says what it is. Every
  tool asks `tools/scene_data.py` (PowerShell: `Get-MevrSceneData` in `tools/common.ps1`) for its paths; none default to scratch/.
- `python -I tools/scene_data.py rebuild` makes again whatever is missing (the scans, the doors, the ledger, the routes, the
  cutscene census) and keeps a copy of the scanner it ran in the home's `scanner\`.
- The runner's history (`reach\results.jsonl`, `reach\arrivals-seen.json`) cannot be made again: `rebuild` never writes it, and
  keeps a dated copy of it in the home's `history\` once a day (the newest 30).
- The guard row `scene-data-delete` (tools/hooks/rules.json) refuses a Bash or PowerShell command that deletes the folder.
- `tools/prune-run-data.py` deletes only run sessions and snapshots: it never touches the folder.

Never keep data a tool reads again in scratch/: put it in `%LOCALAPPDATA%\MEVR\<tool's folder>` and say in the tool how it is made.

# Citations

[1] research/121 section 5 (the block that ran without its reach chain); tools/scene_data.py; tests/SceneDataTests.py.
