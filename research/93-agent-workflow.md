<!-- SPDX-License-Identifier: MIT -->
# 93. The agents' workflow: what fails, what is slow, what can't be seen (2026-11-27)

The owner, 2026-11-27: "try to figure out how we can better improve our development workflow ... note things that are causing
consistent issues for failure states, as well as poor iteration speed and observability problems. Ideally, the end result
would be either more utilities and/or skills, which can be used across all agents."

This note measures seven weeks of the agents' own transcripts, ranks the problems, and records what was built for them
(the skill `agent-workflow` is the short form for agents) and what is proposed but needs the owner's yes.

## 1. The data

Every Claude Code transcript of this repository, 2026-10-07 to 2026-11-27: 388 sessions and subagents (28 main-checkout
sessions, worktree sessions, 352 subagents), 122,528 tool calls with their duration and outcome (3,447 reported an error),
and the 1,872 messages the owner typed (1,530 after removing pasted notices and duplicates). Mined with
`tools/agent-transcripts.py mine` (one record per tool call: tool, input, seconds to the result, error, the result's first and
last 500 characters; one per owner message), aggregated with `tools/agent-transcripts.py report`. The raw records hold
private paths and the owner's words: they stay in the scratchpad, never in the repository.

Caveats: a call's duration includes the time a permission prompt waited; results were kept only as their ends, so failures
printed mid-output are undercounted; 7,106 records were duplicates (same session, time and input), which puts the tool time at
285 h, not 299. The model also spends a median 5 s between a result and the next call: each call costs about 10 s in all.

## 2. Where the time went

| Kind | Calls | Tool-hours | Notes |
|---|---:|---:|---|
| sleep and poll waits | 3,198 pure waits (5,573 with a sleep) | 93.5 | 31.8 h/week in November |
| builds (cmake --build) | 3,824 | 115 build-hours (47 h of tool time in the call) | 55% whole trees with no --target |
| game-run scripts (le2-halcyon-run, fake-headset-session, launch) | ~4,300 | ~30 | median 2 launches per lane, 9 per main session |
| log reads | 11,188 | ~20 | 40% `tail -N` by hand |
| console.ps1 | 2,408 | ~12 | 55% followed by a read of the mod's log |
| ctest | 1,029 (1,603 runs) | ~15 | whole suite median 40 s |
| waiting on the owner (AskUserQuestion) | 53 | 6 | |

What the 93.5 h of waits waited for: builds and ctest 34 h (1,091 calls, median 2.1 min), game runs 26 h (626), the
game-run lock 10.5 h (375), other background scripts 9.8 h, fixed sleeps 9.2 h, a log line in the running game 4 h. 1,469
polls (49 h) watched a background task's `.output` file, which notifies by itself when the task ends. 23% of waits were
polled again; 728 ran into the 3-minute cut of subagents and were moved to the background; 157 were refused by the harness
("Blocked: sleep N followed by ..."); 293 of 510 TaskStop calls killed leftover poll loops.

Builds: 1,186 whole-tree builds (median 133 s, 63 h), 728 of them incremental where a mod-only build (12-18 s) was what the
next check needed; 500 cold first builds of new worktree trees (median 175 s, p90 800 s); 1,240 reruns within 10 minutes, of
them 263 after a background build had already finished, 126 with no edit in between, 112 after an error only to see errors a
`grep` had filtered out. CPU sharing, not locked files, was the real cost of parallel builds: build-trilogy 129 s alone, 496 s
with three others. Lanes that tested in the game reached their first game action after a median 30 min (p90 61), 7.8 min of
it building.

The game-run lock: 45 sessions waited 58 h for it (median 18 min each, 1,305 `-Status` calls); it stayed held through 201 h of
idle gaps of 5 min or more (150 h in gaps over an hour, mostly main sessions); of 102 active hours under it, 13% drove the game.

## 3. What fails, and keeps failing

Ranked by time lost. "Harness" means Claude Code's own rules, Windows, Git Bash or PowerShell 5.1; "ours" a script of ours.

| # | Cluster | Size | Cause | Fix (built: B; proposed: P) |
|---|---|---|---|---|
| A1 | a fresh worktree can't build: `external/` empty or broken | 540 setup calls in 210 sessions (170 failed); 192 "not a git repository: external/LExSDKv2/../../.git/modules"; 72 "transport 'file' not allowed"; ~12.6 h, up to 8 h recovering broken git | every agent improvised: a GitHub clone, `--reference`, robocopy, a junction; a copied submodule's `.git` file points at `.git/modules`, which a worktree hasn't | B: `tools/worktree-init.ps1` (4 s, local, repairs those states), run by the SessionStart hook and `tools/build.ps1` |
| A2 | the worktree guard ("This agent is isolated in the worktree") | 1,079 refusals, 229 of 352 subagents | it refuses what it can't prove stays inside the worktree: complex commands 372, git in loops/`$()`/chains 329, run-time values 117, `-c protocol.file.allow` 70, `git -C <main>` 66 | B: the command rules in the skill and the SubagentStart hook; A1's fix removes 220 of the refusals |
| A3 | edits by shell scripts | 6,248 (3,121 `python - <<EOF`, 1,497 `sed -i`), 548 failed in 186 sessions; 415 of 483 tracebacks | 9% fail against 1% of Edit calls; the backslash collapse (gotcha bitten 13 times) | B: the hook refuses heredocs with `\\`; the rule "edit with Edit" (it keeps CRLF: measured) |
| A4 | waiting in the foreground | 394 polls cut by the 3-minute limit, 42 that ran 600 s, 193 refused; 30 h | `until grep ...; do sleep` on task output | B: the hook refuses polls of task output and foreground sleeps of 30 s or more; `run-lock.ps1 -Take -Wait` |
| A5 | non-zero exits on output that is fine | 690 calls, 183 sessions | `Get-Process -EA SilentlyContinue` with nothing running, robocopy's codes, a false `test` at a chain's end, our judges' 1 by design | B: `tools/mevr-status.ps1` always exits 0 |
| A6 | Git Bash turns MSBuild's `/m` into `M:/` | 83 calls, 74 sessions, only 1 flagged (a `grep | head` hid it) | MSYS path conversion | B: the hook refuses `/switches` after `--` in Bash; `tools/build.ps1` writes them with a dash |
| A7 | Ghidra's project locked | 106 calls, 32 sessions | an idle MCP server held it | fixed 2026-11-26 (`tools/ghidra/mcp_server.py` lets go after 10 min); B: a hint row |
| A8 | subagents calling `update_plan` | 73 | they can't | B: the SubagentStart note |
| B1 | `launch-game.ps1` (LE1) "TIMEOUT: no gameplay", "EA app did not launch it" | 84 calls, 7 sessions | the EA job object, Steam's dialog | B: a hint row; P: a stage name and exit code per cause |
| B2 | `le2-halcyon-run/load.ps1` "artifact changed during load", "no identity transition" | 78 calls, 36 sessions, 25 not recovered within 1 h | it says that something changed, not what | P: name the artifact and what was seen at the timeout |
| B3 | `console.ps1` "No result within 10 s" | 45 calls, 19 sessions | one message for four causes | B: a hint row pointing at `mevr-status` (which names the cause) |
| B4 | the run lock held | 47 refusals | agents waited by polling | B: `-Take -Wait`, `-Status` with the hold's age |
| B5 | `mevr-parity-ledger` failing until regenerated | 55 calls, 39 sessions; `--write` run 273 times | found only after a 3-10 min ctest | B: a hint row; P: `land-on-main.py` runs the cheap checks first |
| B6 | hand-assembled builds: two builds on one tree (C1041, LNK1104), ctest in half-built trees, filtered output | ~130 calls, ~90 sessions | no wrapper | B: `tools/build.ps1` |
| B7 | tests failing in lanes that didn't touch them: `mevr-protected-session` (29 calls, 22 sessions), `mevr-le2-control-client` (15/12), `le2-diagnostic-pad` (6/6) | | possibly flaky **[verify]** | P: run each 20 times, idle and busy |
| B8 | finding a tool's parameters | 1,726 shell reads of tool sources against 157 `--help` calls | | P: a generated tools index |

Fifty-four retry loops (the same command failing three or more times in a session) cost 32.8 h of span, most of it game
launches and loads (B1, B2, B4) and spurious exits taken for failures (A5).

## 4. What the owner keeps having to do

From the owner's messages (hand-tagged; counts are messages and distinct sessions; the owner typed in 32 top-level sessions,
three of them hold 68% of the messages):

1. **Fixes that don't work in the headset** (35, 8 sessions, 10-23..11-26): the floor flicker took eight "still flickers"
   messages in one evening; a VRIK hand fix put the controllers at the neck ("you are not reliably able to test it yourself").
2. **"Is it in my build?"** (44, 17 sessions, the most widespread): changes landed but not installed, or shipped off by
   default without saying so.
3. **Regressions and the sequels losing what ME1 solved** (30 + 30 parity messages): motion blur back three times, shadows
   differing between the eyes eight times, menus following the face on ME2 after ME1 had fixed it.
4. **The owner as the agents' eyes** (46, 6 sessions): standing still for screenshots, being asked where his snapshots are.
5. **Coordinating parallel sessions** (55, 14 sessions): relaying messages, build collisions, double launches, locks held by
   idle sessions, unmerged worktree work.
6. **Slow and opaque long work** (32 speed complaints, 38 "what are you waiting on / is it stuck?").
7. **Passes on the fake headset, fails in the real one** (18): tests that don't take the player's input path.
8. **Noisy polling and stale watchers** (16, 4 sessions): "please stop polling", "absurd".
9. Launches failing and stuck loads (38, mostly fixed by the scripts); no fixture for the state under test (25); agents acting
   while he plays (19: "a process has taken over my mouse"); designs built without asking (12); disks filled (13); unclear
   headset handoffs (19).

Instructions he had to repeat: say what you are doing or waiting on (38 messages, 9 sessions); is it on main (20, 12); write it
down (19, 9); ME1 is the baseline (19, 5); stop polling (16, 4); hand it to an adversarial review (14, 5); the player is the
body (11, 4); the shipped defaults are the tuned ones (9, 6); reuse the game's screens (9, 3); shadows off (8, 4); prune
worktrees (8, 4); script the game (7, 2); sample, don't sweep (7, 2); motion blur off (5, 2); give the headset back (5, 2); ask
before designing interactions (5, 2); one deploy owner (3, 2); never ask about sharePass 0 (2, 2).

## 5. What was built (2026-11-27)

- **The hooks** (`.claude/settings.json`, `tools/hooks/guard.py`, the rows in `tools/hooks/rules.json`; ctest
  `mevr-hook-guard`): every session, subagent and worktree of this repository. PreToolUse refuses, with what to do instead,
  heredocs with doubled backslashes, polls of a background task's output, foreground sleeps of 30 s or more, MSBuild
  `/switches` in Git Bash and python waiting on stdin. PostToolUseFailure adds the known fix to a failure matching a hint row.
  SessionStart sets up a worktree whose submodules are missing and names the tools; SubagentStart gives every subagent the
  rules of section 3's A2, A3, A4 and A8. The guard lets everything through on any error of its own.
- **`tools/worktree-init.ps1`**: a worktree's submodules from the main checkout's own (the common config already points
  their URLs there), the gitignored libraries and models linked; repairs copied or linked submodules (a link is unlinked,
  never followed; a copy goes to `scratch\worktree-init-broken`). 4 s cold, 0 s again. `tools/play-latest.ps1` uses it.
- **`tools/build.ps1`**: one tree, configured if needed, one build per tree at a time (a named mutex; a second waits), Idle
  priority while a game runs, the whole log kept, the errors only shown, a `RESULT` line and the real exit code; `-Check`
  builds only what the changes since main need; `-Test` runs ctest after.
- **`tools/mevr-status.ps1`** (`-Has <commit>`, `-Json`): the game and its world, the VR runtime and fake headset, the locks
  with their age, each game's installed build, how far behind main it is and whether a commit is in it, hot reload or players'
  build and the request switch, fresh crash files, recent logs, free disk. Always exit 0.
- **`tools/mevr-log.ps1`**: a log's new lines since a cursor (per log, or `-Cursor <name>`), `-Tag`, `-Errors`, `-Halcyon`.
- **`run-lock.ps1 -Take -Wait`** and the hold's age in `-Status`.
- **`tools/agent-transcripts.py`**: the miner and report of this note, to measure again after these land.
- **The skill `agent-workflow`**: these rules and tools, the lane brief template, the owner's handoff.

### Checks

- `tests/HookGuardTests.py`: each deny row stops its cases and lets near misses through (a heredoc without backslashes, a
  short sleep, a long sleep in the background, dash switches, Python with a script, -c, a pipe or input); each hint row finds
  its failures; the hook as the harness runs it (stdin to JSON, garbage in, nothing out).
- **Replaying the guard** over every past shell command (78,252): poll-task-output would have refused 1,565 calls (the 49 h
  of polls), heredoc-backslashes 444, long-foreground-sleep 195 (109 of which had errored anyway), msys-msbuild-switch 133,
  python-stdin-repl none (the hangs were rarer than the gotcha's four bites suggest, or hid in truncated inputs). Sampled hits
  were all the pattern's target; the one near miss (a `sed` holding `<<<<<<<` and `\\`) still collapses backslashes.
- `worktree-init.ps1` on a fresh worktree (4 s, clean status, submodules at the recorded commits), again (0 s), and on the two
  broken states (a copy with a `.git` file pointing nowhere, a junction to the main checkout's submodule): both repaired, the
  main checkout's 1,183 RmlUi files untouched.
- `build.ps1` in a fresh worktree: configure plus mevr-test-programs and ctest in 84 s cold, `RESULT ok ... tests=1/1`; a
  planted compile error gave the one error line and exit 1; two builds of one tree at once: the second waited.
- `run-lock.ps1 -Take -Wait`: B waited while A held it and took it 30 s later at A's release.
- **The hook's cost per shell call**: the command strings of `.claude/settings.json` run through Git Bash as Claude Code
  runs them (`bash -c`, which is how it runs hook commands on Windows): a median 0.14 s warm (bash itself 0.05 s), against
  0.39 s with a plain `python`, which on this machine is the Python install manager's shim. So the guard writes the real
  interpreter to `%LOCALAPPDATA%\MEVR\hook-python.txt` and the command reads it with bash's `read` (no process); a missing or
  stale entry falls back to `python` and is rewritten. At the November rate (about 2,000 shell calls a day) that is about
  5 minutes a day.
- **Not verified**: the hooks firing inside a live Claude Code session (a session reads them at its start, and the headless
  CLI on this machine has no valid sign-in): the first new session after landing should see the SessionStart note and a
  refused `sleep 31`. A hook that fails to run is a non-blocking error in Claude Code, never a blocked call.

## 6. Proposed, not built

By hours saved per week (the November rate), with what needs the owner:

1. **A lease on the game-run lock** (~11 h/week): `-Status` showing the holder's idle time, and a lock idle 20 min with no
   game running released by a watchdog. Needs the owner's yes: it releases another session's hold.
2. **Warm lane worktrees** (~8 h/week of cold builds): two worktrees kept at main and prebuilt (like `play-latest`), handed to
   lanes in turn. Needs a rule for who resets them.
3. **A per-game smoke run before any install for the owner** (problems 3 and 7 of section 4): eye-diff, the menus world-locked,
   the body drawn, blur and shadows off, after every load; every bug the owner finds becomes a canary. The biggest lever on the
   owner's time; days of work; the owner's priorities decide.
4. **A flight recorder in the owner's sessions** (problems 1 and 4): the last N seconds of poses and inputs kept always and
   saved with the snapshot chord, and an intake step that reads it, the snapshots and logs before asking him anything.
   Player-facing (memory and a file per chord): needs a yes.
5. **A build stamp in the game** (problem 2): the commit and flags in the menu's About and a toast at launch. Player-facing.
6. **A session board** (problem 5): who holds the game, Ghidra and the deploy, unmerged and dirty worktrees, live background
   tasks, in one place (`mevr-status` is its machine half).
7. **Slimming CLAUDE.md** (282 kB, about 70k tokens, read by every session and all 352 subagents): an index plus per-area
   files. Unmeasured, possibly the largest lever on turn time; the owner's document, so his call. **Done 2026-11-27** (the
   owner's request): 286 KB to 30.5 KB; the system entries moved verbatim into 20 files of `docs/systems/` (every old line
   accounted for, only two headings replaced), the test loop into the skill `test-loop`, a map in CLAUDE.md's "Systems"
   table; ctest `mevr-claude-md` (`tools/check-claude-md.py`) fails CLAUDE.md past 36,000 bytes and checks the map.
8. Smaller: `load.ps1` and `launch-game.ps1` naming the stage and cause (B1, B2); `land-on-main.py` running spdx, okf and
   `parity-ledger.py --check` first (B5); the three tests of B7 run 20 times; a fast ctest label for iteration; a generated
   `tools/INDEX.md` and `--help` on the entry scripts (B8).
