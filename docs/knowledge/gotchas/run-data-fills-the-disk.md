---
type: Gotcha
title: The agents' run data fills a drive within days, because nothing deleted it
description: Every unattended game run left its session folder (0.2-5 GB) in %LOCALAPPDATA%\MEVR\sessions, every worktree kept its builds, and the third-party build cache keyed on the superproject's commit where a worktree's submodule folder wasn't a checkout, so it added 0.9 GB per commit on main; H: filled on 2026-11-13 and C: fell from 198 GB free to 15 in the week to 2026-11-23; the run tools now prune old runs and snapshots before each run, and the cache refuses a folder that isn't its submodule's own checkout and evicts entries unused for 3 days.
tags: [tooling, disk, sessions, build]
status: stable
timestamp: 2026-11-23T14:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-23T14:00:00Z }
bitten: [2026-11-13, 2026-11-23]
---

# Symptom

A drive runs out of space for no reason anyone can name: "these drives have exploded", "something ballooned usage".

| date | where | what was seen |
|---|---|---|
| 2026-11-13 | H: | full; the finished worktrees' builds (1-6 GB each) were the bulk (`tools/clean-worktrees.py` since) |
| 2026-11-16 | H:, the owner | 25 GB free; 36 GB of LE2 run captures (each a copy of the game launcher's content) and 13 GB of preserved worktree copies in `local-tools`, 67 GB of worktrees |
| 2026-11-23 | C:, the owner | 15 GB free (198 a week before): `%LOCALAPPDATA%\MEVR\sessions` 156 GB in 584 run folders, `MEVR\build-cache` 26 GB in 122 entries, a session's Claude scratchpad 48 GB (`asi-guard-*` copies of the game's ASI folder, 1.5 GB each) |

# Cause

- **Runs:** `tools/fake-headset-session.ps1` and `tools/le2-halcyon-run/prep.ps1` make a session folder per run (logs,
  snapshots, and backups of the saves, the game's config and `Binaries\Win64`) and nothing ever removed one.
- **The build cache:** `tools/cmake/ThirdParty.cmake` keys an entry on each submodule's commit from `git -C
  external/<module> rev-parse HEAD`. In some worktrees `external/<module>` is not a checkout of its own, so git answered
  from the enclosing repository: the worktree's own commit, the same for all four submodules. Every commit on main was a
  new key and a new 0.9 GB entry (LExSDKv2's SDKs) or 0.2 GB (base), and the 14-day eviction kept them all.
- **Scratchpads:** a long Claude session's scratchpad (`%LOCALAPPDATA%\Temp\claude\<id>\<session>\scratchpad`) is only
  cleared when the session or Windows clears it.

# Check

    python "H:\ME VR Attempt\local-tools\disk_scan.py" C:\ --depth 3 --min-mb 2000 --json c.json

Read-only and parallel (48 threads; C: in 70-160 s). The folders to look at first: `%LOCALAPPDATA%\MEVR\sessions`,
`MEVR\build-cache`, `MEVR\snapshots`, `%LOCALAPPDATA%\Temp\claude`, `.claude\worktrees` and `local-tools` in the repo.
`python tools/prune-run-data.py` lists what the pruner would delete. In the cache, `grep -h "^RmlUi=" mevr-key.txt` over
the entries showing one commit for all four submodules is the bad key.

# Fix in place

- `tools/prune-run-data.py --apply` (MIT) runs at the start of every `fake-headset-session.ps1` and `prep.ps1` run:
  session folders whose newest file is over 3 days old go, except the newest 20 and any an open stretch's
  `sessions\*-current.json` names (its backup is what `restore.ps1` puts back); snapshots over 7 days. Recordings
  (named ones are replay inputs) and perf captures (cited as measurements) are never touched.
- `ThirdParty.cmake` refuses a module folder that isn't its own checkout (`rev-parse --show-toplevel` must be the folder;
  then that group builds from source, as before the cache) and deletes a group's entries unused for 3 days (an entry
  rebuilds in under a minute).
- Worktrees: `python tools/clean-worktrees.py --apply` once their work is on main.
- `local-tools/prune_old.py <folder> <days> [--apply]` deletes any folder's children older than N days by their newest
  file (what cleaned the scratchpad and the cache on 2026-11-23).

# Citations

[1] [tools/prune-run-data.py](../../../tools/prune-run-data.py), called from [tools/fake-headset-session.ps1](../../../tools/fake-headset-session.ps1) and [tools/le2-halcyon-run/prep.ps1](../../../tools/le2-halcyon-run/prep.ps1).
[2] [tools/cmake/ThirdParty.cmake](../../../tools/cmake/ThirdParty.cmake): `mevr_third_party_key`, `mevr_third_party_prune`.
