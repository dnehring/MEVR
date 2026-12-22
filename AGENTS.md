# AGENTS.md: for every coding agent (Codex and others)

**[CLAUDE.md](CLAUDE.md) is this repository's instruction file for every agent, not only Claude.** Read it whole before any
work: the owner's standing rules, licensing, the build, the game runs and the map of the system docs. Everything below only
adds what an agent without Claude Code's harness would otherwise miss. Where this file and CLAUDE.md disagree, CLAUDE.md wins;
fix this file.

## First, every session

1. `powershell -NoProfile -File tools\agent-start.ps1`: what a Claude session is told at its start (the workflow tools, the
   owner's unread bug reports from the game's menu, an open session ledger and its rules, a fresh worktree's submodules set
   up), then who holds the game (`run-lock.ps1`) and the deploys (`tools/deploy-claim.ps1`).
2. `powershell -NoProfile -File tools\mevr-status.ps1` before anything that touches the game: is it running, which build is
   installed and whether your commit is in it, locks, crash files.
3. Before proposing a design or a default, read [the owner's decisions](docs/knowledge/owner-decisions/index.md); before
   running the game, building or committing, read [the working rules](docs/knowledge/working-rules/index.md). They hold about
   60 rules with their reasons; many were set after an agent got it wrong.

## Other agents work here at the same time

Claude sessions, their worktree lanes and you share one machine, one game install and one `main`. You can't message them and
they can't see you, so everything shared goes through files:

- **The game: one run at a time.** `tools/le2-halcyon-run/run-lock.ps1 -Take -Holder "<agent>: <session>"` before any game
  launch, request file, deploy for a run or save restore; `-Release` right after. Hold it for the capture only (prepare first,
  analyse after). Its caps: 30 min a take, `-Extend` +15, 1 h at most. If it refuses, **stop**: the request files
  (`console.request`, `snapshot.request`...) reach whatever game runs, even another agent's.
- **Deploys into the game folders: one owner.** `tools/deploy-claim.ps1 -Status`; if someone else holds it, commit to `main`
  and leave the hashes (with what they touch: host, mod, struct sizes) in your report for the owner. `tools/deploy-asi.ps1`
  refuses while another holder's claim stands (`-Holder` / `$env:MEVR_DEPLOY_HOLDER`).
- **The shared checkout.** Others' uncommitted edits sit in the main checkout's tree and index: stage by path
  (`git add -- <paths>`, never `-A` or `.`), and by hunk in files everyone edits (`tests/Main.cpp`, `CMakeLists.txt`,
  `src/mod/Mod.cpp`, CLAUDE.md); use explicit hashes, never `HEAD~1`. A failed build or run may be another agent's half-done
  work: check `git status` before blaming your change.
- **Areas with an owner.** First-person dialogue tuning belongs to one Claude session
  ([docs/knowledge/first-person-dialogue/start-here.md](docs/knowledge/first-person-dialogue/start-here.md)); resuming a paused
  stream starts at [paused-work.md](docs/knowledge/workstreams/paused-work.md). Ask the owner before changing an owned area.
- **No private memory as the only home.** When the owner decides something, write it to `docs/knowledge/owner-decisions/`
  (product rules) or `docs/knowledge/working-rules/` (how work is done) in the same commit, with the date, the owner's words,
  why and how to apply it. A problem that bit twice goes to `docs/knowledge/gotchas/`. Your own memory may keep a pointer.

## Claude's words, and what you do instead

CLAUDE.md, the skills and the docs were written for Claude Code. Read their tool names this way:

| Written there | What it means for you |
|---|---|
| "the skill X" | Read `.claude/skills/X/SKILL.md` (list below) and follow it. |
| `run_in_background`, `Monitor`, "wait for the notification" | Start a long command (build, test, game run, `run-lock.ps1 -Take -Wait`) detached and wait for it to exit. Never loop on `sleep` and re-read its output or `-Status`. |
| subagent, lane, worktree agent | A separate worker in its own git worktree (`tools/worktree-init.ps1` sets one up; never copy submodules). At most two at a time. |
| `SendMessage`, `ListAgents`, "ask the coordinator" | You can't reach Claude sessions: use the lock and claim files above, or ask the owner. |
| `Edit` / `Write` tool | Edit files with exact replacements; keep CRLF where the file has it. |
| hooks (`.claude/settings.json`, `tools/hooks/guard.py`) | They don't run for you. After a command fails in a familiar way: `<output> \| python tools/hooks/guard.py hint`. The refusals they enforce: no foreground `sleep` over 30 s, no MSBuild `/switch` in Git Bash (use `-m`, `-p:`), no bare `python` waiting on stdin. |
| "memory", `MEMORY.md` | Claude's private notes; their content is in `docs/knowledge/owner-decisions/` and `docs/knowledge/working-rules/`. |
| computer use | Only where a doc says so (pressing Play in Steam when the scripted launch fails); the game is driven by scripts. |

## The skills (`.claude/skills/<name>/SKILL.md`)

Read the one whose "when" matches before starting that kind of work.

| Skill | When |
|---|---|
| agent-workflow | Any build, test, game run or parallel work; a familiar-looking failure; before telling the owner something is ready to play |
| test-loop | Seeing what the headset shows (snapshots), recording and replaying poses and input, the console request file |
| fake-headset-run | Checking a change in a running ME1 without the owner |
| sequel-run | Checking a change in a running ME2 or ME3 without the owner |
| crash-triage | A crash, a hang, a vanished game or a load that never finished; before changing code to fix one |
| perf-measurement | Anything that may cost or save frame time; stutter reports; choosing a performance default |
| first-person-scene-audit | Any first-person conversation or scripted-walk change; scene regressions |
| qa-combinations | A check that needs a class, powers, ranks or weapons there is no save for |
| mission-saves | Reaching, replaying or auditing a part of a mission without a hand-made save (ME3); editing a save; testing the Atlas or a mounted gun |
| game-data-census | "Which / how many / every ... in the game" questions, answered offline from the game files; regenerating generated tables |
| native-code | A native function, global, vtable slot or raw exe address; a hook |
| game-screen-to-hologram | Turning one of LE1's full-screen game screens into an in-world hologram |
| tripo-game-ready | Making a Tripo or other AI-generated model a game-ready asset |
| release-prep | A players' release, a version bump, or checking `main` before the owner pushes |

## Never

- Push (the owner pushes `origin`), or commit with an address other than the no-reply one in this repository's config.
- Commit game data, dumps, recordings, snapshots, binaries, personal paths or decompiled game code (CLAUDE.md "Git").
- Copy code from UEVR, TF2VR, LExASIs or LEBinkProxy, or run or decompile closed binaries (CLAUDE.md "Licensing rules").
- Offer the owner a fix that needs players to change runtime, Windows HDR or SteamVR/Link settings, or propose an interaction
  design (a new gesture, slot or control flow) without bringing the options to the owner first.
