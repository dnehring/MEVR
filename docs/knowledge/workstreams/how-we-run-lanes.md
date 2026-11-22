---
type: Playbook
title: How lanes are run and landed
description: The coordinator session runs the work as background worktree lanes (at most two), shares the one game through the run lock, puts the installed players' build back after every run, and lands a lane on main only after both build trees build and every test passes.
tags: [process, coordination, lanes]
status: stable
timestamp: 2026-11-22T15:00:00Z
generated: { by: claude-code/opus-5.5, at: 2026-11-22T15:00:00Z }
---

# Roles

- **The owner** decides player-facing behaviour, often over Remote Control: questions go in the closing text with options and
  a recommendation. Interaction designs go to them as options first; a new player-facing default needs their yes.
- **The coordinator** (one session, its own worktree) writes the briefs, starts lanes, relays questions and answers, lands
  lanes on main, keeps the installed games consistent, prunes worktrees, and keeps the shared notes
  (`side-session-notes/<session>/trilogy-lanes.md`, outside the repo).
- **Lanes** are background agents in their own git worktrees (`.claude/worktrees/agent-*`, branch `worktree-agent-*`), named
  by a short code (FPC10, CUT1). At most two at a time (the owner, 2026-11-17). A lane never pushes or lands on main; it
  messages "the session that started you" for owner questions, and ends with a report.

# A lane's brief

Built from the last brief of the same kind (the scratchpad's `coord/brief-*.md`): who it is, what to read in order, the
owner's words verbatim (binding), where things stand, the numbered task, the strict run rules, the build and repo rules,
and the report's format. Every rule in CLAUDE.md applies; the brief repeats the ones that bit before.

# The one game

- **One game run at a time:** `tools/le2-halcyon-run/run-lock.ps1 -Take -Holder <LANE> -Note <what>`, `-Release`, `-Status`.
  A game running with no lock held is the owner's: never touch it.
- **The games run the installed players' build** (0.4.0+031e2d324a since 2026-11-22; monolithic, no `.modpath`). A runner
  deploys the lane's development build and must put the installed build back, hash for hash, after every run.
- ME1: `tools/fake-headset-session.ps1` (`-Restore <session folder>` for a run stopped half way: it quits the game, turns the
  fake headset off, restores saves and settings.ini; it does **not** put the installed ASI folder back). ME2/ME3:
  `tools/le2-halcyon-run/prep.ps1` / `restore.ps1` (restore verifies hashes).
- **The ASI folder after a stopped run:** copy back a hashed backup of the installed folder (lane CUT1 keeps one with a
  `manifest.json` of SHA-256 hashes: `%LOCALAPPDATA%\MEVR\cut1-asi-backup-runA-done`), `robocopy /MIR`, then compare every
  hash and check `LE1MEVR.asi`'s ProductVersion and that no `LE1MEVR.modpath` is left. Done this way on 2026-11-22 after
  FPC10 was stopped mid-run: 121 files, 0 different.
- Back up saves and inis before runs; never write the owner's saves; scripts only, never computer use; never start Steam from
  a harness shell; never `streamlevelin`; never `tools/game-slot.ps1 return` without asking.

# Landing a lane

1. Merge its branch `--no-ff` into the coordinator's worktree (merge main first if main moved; resolve the parity ledger by
   taking ours and `python tools/parity-ledger.py --write`).
2. Build both trees at Idle priority and run ctest (the scratchpad's `coord/build-*.ps1`: build-trilogy and build-mono with
   `-- /nodeReuse:false /p:EnforceProcessCountAcrossBuilds=false`, then `ctest -C Release -E mevr-setup` on each).
3. `python tools/check-spdx.py`, then `python tools/land-on-main.py <old main> HEAD` (compare-and-swap).
4. Prune: `git worktree unlock <path>` if the harness locked it, then
   `python tools/clean-worktrees.py --apply --only <folder> --idle-hours 0 --delete-branches`.
5. Note it in the shared notes. Landing does not install: the owner sees landed work only after a re-package and reinstall
   ([Release and the installed build](release-and-install.md)).

# Numbering

Research notes and T-numbers collide between parallel lanes (research/80 and T56 were taken twice on 2026-11-21): check
`research/` and `docs/trilogy-plan.md` on main before landing and renumber with a script if needed. On 2026-11-22 both
stopped lanes claimed research/69 number 47 (FPC10's item 47, CUT1's status row 47): FPC10's became item 48 at the merge.

# Citations

- [CLAUDE.md](../../../CLAUDE.md) "How we work", the test loop, "Git".
- [Status on 2026-11-22](status-2026-11-22.md).
