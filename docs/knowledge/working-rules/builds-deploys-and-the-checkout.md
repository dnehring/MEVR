---
type: Playbook
title: Builds, deploys and the shared checkout
description: Rules for building and installing the mod when several sessions share one checkout and one game folder - host and mod from the same commit, one owner for the installed build, play builds through tools/play-latest.ps1, history and staging rules for the shared main checkout, pruning landed worktrees, and keeping lanes fast - with the incidents that set each one.
tags: [process, build, deploy, git, worktrees, lanes]
status: living
timestamp: 2026-12-11T16:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-07T02:09:43Z }
---

# The setting

The mod is two binaries per game: a small **host** ASI the game loads at start (`src/plugin`, with Halcyon's renderer
linked in) and the **mod** DLL with the game code, which the host hot-reloads in a development build and links in a
players' (monolithic, `build-mono`) build. Several sessions commit to `main` in one checkout while lanes work in their own
worktrees, and all of them share one game folder per game. The build tools are in
[CLAUDE.md](../../../CLAUDE.md) "Build" and [agent-workflow](../../../.claude/skills/agent-workflow/SKILL.md) section 3;
the lane process is [How lanes are run and landed](../workstreams/how-we-run-lanes.md); what the owner has installed is
[Release and the installed build](../workstreams/release-and-install.md).

# The host and the mod must come from the same commit

**Build host and mod from the same, current main and deploy them together, on every game; after a deploy, check which mod
the host actually loaded.**

- Why: the host hands the mod a `HostServices` table whose fields are only ever appended; its version is
  `kHostServicesVersion` in `src/mod/ModApi.hpp` (52 on 2026-12-06), and the mod checks `host->version >= N` before each
  newer service. Shared structures carry their size (`controllerStateSize`, `sightSize`, `hudPiecesSize`...), and a
  mismatched pair turns the feature off rather than corrupting memory. So a stale host with a newer mod does not crash,
  it quietly loses features: no voice orders, the controllers ignored, a sight or a picture never sent. Some changes have
  no size to check at all (c1471c1a, 2026-11-25: a new pad flag that an older host lets through).
- Bit many times between 2026-10-25 and 2026-11-25 while two or three sessions raised the version in turn and redeployed
  over each other. On 2026-11-17 the owner's ME1 run loaded an old `ASI\LE1MEVR_mod.dll` beside that night's host because
  the `.modpath` had gone: the voice services' sizes differed (`voice: the host has no voice services`), Thespian mode's
  switch flipped back off and the voice orders were dead. `tools/deploy-asi.ps1` refreshes that ASI copy too since
  fd9d9196.
- How: build and deploy from current main (`tools/build.ps1`, `tools/deploy-asi.ps1 -Game LEn -BuildDir <tree>`); the voice
  DLL (`ASI\voice\MEVR-Voice.dll`, interface `MEVR_VOICE_API_VERSION`, 3 since 9d19da39) deploys with the host from the
  same build directory, so build its target in that tree too. After launch, the host's log line
  `mod generation N loaded from <path>` must name the build you deployed. `tools/mevr-status.ps1 -Has <commit>` says
  whether a commit is in each game's installed build. Worktree branches can start from a stale base (three of five did on
  2026-10-31): merge main into them and rebuild before landing.

Version steps that changed what must be deployed together (each checkable with
`git show <commit> -- src/mod/ModApi.hpp`):

| version | commit | date | what it added |
|---|---|---|---|
| 27 | bd326645 | 2026-11-04 | the game's screens in the room (`setWorldUi`) |
| 31 | 49acde0f | 2026-11-05 | the voice orders; host services for the recognizer and the model |
| 32 | 7bd3dd73 | 2026-11-05 | squad placement by an arc |
| 39 | 9d19da39 | 2026-11-13 | Thespian mode's panel; the voice DLL's interface 3 |
| 47 | 7d55dee8 | 2026-11-23 | the streamer view on every game (`eyeFovs`); the host serves it on ME2 and ME3 too |
| 48 | 17f11b59 | 2026-11-24 | the power VFX bolt |
| 52 | 02e2b6d7 | 2026-12-01 | the biotic arm's shell drawn by our renderer |

# One owner for the installed build

**Only one session decides what is installed in the game folders. Everyone else commits (or lands) to main and hands that
session the hashes with what they touch (host, mod, struct sizes, settings migrations); a test run deploys its own build
only for the run and puts the installed one back, hash for hash.**

- Set by the owner on 2026-11-06 ("that session should own the build/deploy so we don't keep tripping over each other"),
  the evening two sessions nearly deployed over the QA build MEVR Setup had installed. Since the lanes started (2026-11-14)
  the coordinator session holds this role; the run tools restore the installed build after each stretch
  ([gotcha](../gotchas/test-run-left-its-build-installed.md), 2026-11-28).
- The claim is a file every agent reads (2026-12-11, since Codex works on the repository beside Claude sessions and the two
  can't message each other): `tools/deploy-claim.ps1 -Take -Holder "<agent>: <session>"` for a stretch of deploys,
  `-Release` after; `-Status`, `tools/mevr-status.ps1` and `tools/agent-start.ps1` show it. While it is held,
  `tools/deploy-asi.ps1` (and `tools/play-latest.ps1`) refuse anyone but the holder (`-Holder` or `$env:MEVR_DEPLOY_HOLDER`),
  except a runner under the run lock, which restores what it deployed. No claim, no change.
- How: before any deploy, find out who owns the game folders now (`tools/deploy-claim.ps1 -Status`; else ask the coordinator
  or the owner). Never build in a tree
  a running game hot-reloads from (the main checkout's `build/` once its `.modpath` points there) without telling whoever
  is playing: a build there lands in their game within a second.

# Play builds: tools/play-latest.ps1

**When the owner asks for "a build of latest to play", run `powershell -File tools\play-latest.ps1` from the main checkout
(`-Tests` when several lanes landed at once; `-Games`, `-Ref`, `-NoInstall`); never a fresh worktree or a release package
for it.**

- Set 2026-11-26: the old route (a fresh worktree with a 6-minute cold build, `package-release.ps1`, then an install with
  MEVR Setup) took more than 10 minutes, and the owner asked for the leftover build folders to be cleaned up too.
- What it does: reuses the locked worktree `.claude\worktrees\play-latest` (never unlock or remove it), builds only the
  install's targets, deploys with `deploy-asi.ps1` (the replaced files go to `%LOCALAPPDATA%\MEVR\play-backup`, the newest
  3 kept), then runs `clean-worktrees.py --apply --delete-branches`. 16 s with nothing changed. It refuses while a game it
  installs to runs or the run lock is held. A release for players is still `tools/package-release.ps1` (skill
  [release-prep](../../../.claude/skills/release-prep/SKILL.md)).

# The shared main checkout

Several sessions commit to `main` in one checkout, with their uncommitted edits in the same working tree and index. Lanes
avoid most of this by working in worktrees and landing with `tools/land-on-main.py`; these rules are for anyone who works
in the main checkout itself.

**Pin hashes; never `HEAD~1`.** Bit 2026-11-03: a `git reset --soft HEAD~1` meant to reopen one's own commit undid a
peer's instead (two of theirs had landed in between). Recovered with `git reset --soft <their hash>`, only because the
index was untouched. Before any history operation, `git log --oneline -3` and use explicit hashes.

**Stage by path, and by hunk in the files everyone edits.** Never `git add -A` or `git add .`: peers' modified files are
always in the tree. A path is not enough for shared files (`tests/Main.cpp`, `src/mod/Mod.cpp`, `CMakeLists.txt`,
`src/game/HandCalibration.*`, `CLAUDE.md`, research notes): on 2026-11-04 a peer's `git add tests/Main.cpp` took another
session's uncommitted tests twice, and main referenced code only that session's tree had. Stage your hunks (`git add -p`,
or a patch applied with `git apply --cached`) and check `git diff --cached` holds nothing of theirs. Bit again on
2026-11-13 (9d19da39, fixed in b07cdc10): a zero-context patch (`git diff -U0`, `git apply --unidiff-zero`) landed the
hunks lines off below another session's uncommitted hunk, and main's `CMakeLists.txt` stopped configuring. The reliable
form: build the file's blob from the working copy with the others' hunks taken out, `git hash-object -w`, then
`git update-index --cacheinfo`; check every line of the last commit's file is still there, and parse-check
(`cmake -S <clean worktree>`) before telling anyone main is good. Bit again on 2026-12-11 (d2854754, fixed in 6e3f6e52): a
whole-path `git add src/engine/BonePose.cpp` took another session's include of an uncommitted header; the shared `build` tree
compiled it (the header was in the working tree), and only `play-latest`'s clean worktree failed (C1083). A green build in the
shared checkout proves nothing about main: check `git status` for others' modified files before staging, and `git diff
--cached` hunk by hunk.

**List a new source in CMake, and add its call sites, only once it compiles.** Bit twice in an hour on 2026-11-05: a draft
listed in `CMakeLists.txt` broke every peer's next mod build. A build that fails in a peer's files may be their
half-saved draft: rebuild before reporting it (a false alarm on 2026-11-04). When the shared tree won't configure, build in
a clean worktree at HEAD with your files copied in; that also proves the commit builds without the peers' drafts. Never
name anything after a `Windows.h` macro (`near`, `far`, `min`, `max`, `SetProp`): the mod includes it and the tests
don't, so only one build breaks ([gotcha](../gotchas/windows-h-macros.md)).

**Rewrite history only in a temporary worktree, and move main by compare-and-swap.** Amend, squash or rebase in
`git worktree add --detach <tmp>` (with `GIT_LFS_SKIP_SMUDGE=1`; `concept/assets` images and models are in Git LFS), then
`git update-ref refs/heads/main <new> <expected-old>` so a commit made meanwhile fails the swap instead of being
clobbered. Tell the peers to hold commits first and send them the old-to-new hash map after.

**Land a branch onto a dirty main checkout with `tools/land-on-main.py <old-main> <new>`** (`--dry-run` first). Bit
2026-11-09: an "is main an ancestor" check went stale between commands and a compare-and-swap moved main onto a branch
that didn't contain a peer's newer commit; it was off main until the release session caught it. The script does what that
landing needed: the swap refuses if main moved, files with local edits get a three-way merge in place (CRLF kept), and a
failure after the move is rolled back. Merge main into the branch and build first.

# Data a tool reads again never lives in scratch/

The owner, 2026-12-11, after a drive cleanup took the reach chain from `scratch\` on 2026-12-05 and the sequels' proven pools read
0 for a block: "build it so it won't be destroyed". `scratch\` is throw-away: any session or cleanup may empty it. Data a tool reads
on a later run (inputs it would take an hour to make again, a runner's history that nothing can make again) goes to
`%LOCALAPPDATA%\MEVR\<the tool's folder>`, with a README there saying what it is, a command that makes it again, and a guard row
refusing its deletion when losing it would cost more than a rebuild. The scene tools' is `scene-data` (tools/scene_data.py;
gotchas/scene-data-lost-in-a-cleanup). A cleanup of the drive asks before deleting anything under `%LOCALAPPDATA%\MEVR`.

# Prune a worktree as soon as its work has landed

**When a lane's or agent's commits are on main and it is finished:
`python tools/clean-worktrees.py --apply --only <its folder name> --idle-hours 0 --delete-branches`.**

- Set by the owner on 2026-11-14 ("Make sure when changes land you prune the work trees. There should be a script"). A
  worktree with its builds is 1-6 GB; the repository's drive filled on 2026-11-13 (34 worktrees, 93 GB)
  ([gotcha](../gotchas/run-data-fills-the-disk.md)).
- How: a background agent's worktree is locked by the harness while it runs: `git worktree unlock <path>` once the agent
  has finished. Run the plain `--apply` (finished and idle for 12 h) now and then; `play-latest.ps1` does it after each
  install. Junctions in a worktree's `external\` are unlinked, never followed (f048a2fe). Never prune a worktree whose
  agent may still be resumed for unfinished work.

# Lanes must be fast

**Two build trees to land, hot reload inside one launch, ME1 shown unchanged by its compiled code, at most two lanes, the
owner's test install only when they ask.**

- Set by the owner on 2026-11-17, after a day of lanes taking 1-2.5 hours each ("this process has been much too slow").
  Most of the time was machine round trips, not code: 10-20 minutes of backup, launch, XR start, save load and restore
  before each check; three cold build trees per fresh worktree; a same-pose ME1 pair per lane; several lanes compiling at
  once and starving the game runs; test installs going in and out while lanes needed the runner.
- How: land after `build-trilogy` and `build-mono` build and pass their tests (`build` is a subset of `build-trilogy`); in
  a game stretch, launch once and iterate mod changes by hot reload, relaunching only for host or renderer changes; show
  ME1 unchanged by its compiled code (identical objects or preprocessed sources) before running an ME1 same-pose pair (the
  coordinator runs one pair per batch); run the setup tests only when the installer or loader changed. The rest of the
  lane process: [How lanes are run and landed](../workstreams/how-we-run-lanes.md).

# Parallel work when new sessions can't be started

**If the desktop app's session tools refuse to start a new session (they did on 2026-11-14, while the owner worked
remotely), run the parallel work as background subagents in their own worktrees and say so in one line.**

- Each lane is briefed like a session (the template is in
  [agent-workflow](../../../.claude/skills/agent-workflow/SKILL.md) section 7), takes the game through the run lock, lands
  with `tools/land-on-main.py` and reports back. The owner can still start real sessions from the desktop app.

# Citations

- [CLAUDE.md](../../../CLAUDE.md) "Build", "How we work", "Git"; [docs/systems/build.md](../../systems/build.md).
- `src/mod/ModApi.hpp` (`kHostServicesVersion`, the size fields), `src/plugin/ModLoader.cpp` (the generation log line),
  `tools/deploy-asi.ps1`, `tools/play-latest.ps1`, `tools/land-on-main.py` (tests: ctest `mevr-land-on-main`),
  `tools/clean-worktrees.py`.
- [research/93](../../../research/93-agent-workflow.md) (where the agents' time went: builds, worktrees, polling).
