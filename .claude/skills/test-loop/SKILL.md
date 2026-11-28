---
name: test-loop
description: See what the headset shows and drive the running game from scripts, on all three games - eye snapshots (tools/snapshot.ps1: each eye with our quads, the world alone, the HUD, and a JSON of poses and the mod's state), pose and input recordings (tools/record.ps1, tools/mevrrec.py) and their replay (tools/replay.ps1 -Loop -Inputs -Fovs, the floor sample with them), the player's own snapshot and recording triggers, console commands through the request file (tools/console.ps1, pause), the script call trace, whether the world is drawn (tools/game-watch.ps1 -UntilWorld), the unattended session and the cafeteria QA, the request files being a development-build feature, the crash files and how the test loop hooks into the session. Use when checking a VR change yourself instead of asking the owner what they see, when a scene needs a still frame or a replayed pose, when finding which script route the game takes, after an action that can start a load, or after a crash.
---

# Test loop: see what the headset shows, replay a session

Moved verbatim from CLAUDE.md on 2026-11-27. It began on LE1; the snapshot, record, replay, console and world requests work in every game's host (the skill `sequel-run` uses them on ME2 and ME3). Unattended runs: the skills `fake-headset-run` (LE1) and `sequel-run` (LE2, LE3). Frame timing (tools/perf-probe.ps1, measuring without a person, the render levers) is in [docs/systems/performance.md](../../../docs/systems/performance.md) and the skill `perf-measurement`.

Use it to check VR changes yourself instead of asking the user what they see
(`src/plugin/TestLoop.hpp`; host side, so changes need a redeploy). Everything lives in
`%LOCALAPPDATA%\MEVR`; the log lines start with `test loop:`.
- **An unattended run in the game: `tools/fake-headset-session.ps1`** (skill `fake-headset-run`): deploys, backs up the saves and
  inis, fake headset on, launches through Steam, waits for a player, dot-sources your run script, and always puts everything
  back (saves the run made moved aside, never deleted); `%LOCALAPPDATA%\MEVR\sessions\<stamp>-<tag>`. Land a worktree's commit
  with `python tools/land-on-main.py <main> <commit>` (compare-and-swap; another session's edits in the main checkout merged
  three-way). Worktrees whose work is on main stay on disk with their builds (1-6 GB each; H: filled up on 2026-11-13):
  `python tools/clean-worktrees.py` lists the finished ones (clean, on main, idle 12 h), `--apply` removes them.
  Run folders and snapshots are pruned before every run (`tools/prune-run-data.py --apply`, called by `fake-headset-session.ps1`
  and `prep.ps1`: runs over 3 days old but the newest 20 and any open stretch's, snapshots over 7 days; never recordings or perf
  captures); C: fell to 15 GB free without it (gotchas/run-data-fills-the-disk).
  First-person scenes are judged from above with the skill `first-person-scene-audit`.
- **Is the world drawn? `tools/game-watch.ps1`** (2026-11-20, the owner: "you need a better system for polling the failure
  to load"; gotchas/console-answers-during-a-stuck-load): the console answers on a loading screen, so never judge a load by
  console answers. The host writes a `"world"` block into `testloop.status` every second (development builds: `unixMs`, the
  last Present, the last Present with a scene render; `render_levers::WorldDrawn`, all three games); `-UntilWorld [-TimeoutS
  120]` after any action that can start a load (a pick, a travel, a save's load) exits 0 once drawn, 2 with evidence in
  `%LOCALAPPDATA%\MEVR\game-watch\` when not, 4 if the game went away; `-Watch` prints a `STUCK` line once a state without a
  drawn world outlasts `-LimitS` (120 s; the coordinator runs it under its Monitor during lanes' runs); `tools/console.ps1` and
  `Steer-Ask` warn on every command after 30 s without one.
- **Repeatable cafeteria QA:** [tools/qa-cafeteria/README.md](tools/qa-cafeteria/README.md) documents the checked
  CIC-to-mess-table walk, High/Current workload, clean turn capture and backup/restore runner. Use `run.ps1 -Plan`
  first, coordinate exclusive native-session ownership, and supply the reviewed ASI hash. Sources generate their
  inputs; saves, captures and run receipts stay in ignored scratch folders.
- **Snapshots:** `tools/snapshot.ps1 [-Count N -Interval s -Delay s -Tag x]` writes
  `snapshot.request` and waits. Output in `snapshots\`: `<stamp>-left.png` / `-right.png` (what
  each eye shows: the world plus our HUD panel, reticle, the game's wheel and Halcyon's
  menu, sight, scope, composited like the runtime does), `-left-world.png` (world layer alone), `-hud.png`,
  `-wheel.png`, `-menu.png`, and `<stamp>.json` (head and eye poses/FOVs,
  controllers, aim ray, host view, the mod's arm IK / hand aim / weapon / support grip / holsters /
  squad state, every layer). The JSON
  is written last. Read the PNGs to look.
- **Recording:** `tools/record.ps1 -Seconds N` (or `-Start` / `-Stop`) writes `record.request`;
  frames go to `recordings\<stamp>.mevrrec` (head eye views, both controllers' poses and inputs, the floor sample).
  `python tools/mevrrec.py --latest [--csv out.csv]` summarizes or dumps one.
- **Replay:** `tools/replay.ps1 [-Path f] [-Loop] [-Inputs] [-Fovs] [-Wait]` / `-Stop` writes
  `replay.request` (`<path|latest|stop> [loop=1] [inputs=1] [fovs=1]`). The recorded head (the runtime's
  FOVs kept, or the recorded per-eye FOVs with `-Fovs`: a PS VR2 recording's asymmetric projections on the
  fake headset, research/37) and controller poses stand in for the live ones; buttons and sticks only with
  `-Inputs`. Since 2026-11-19 a replay drives the host's floor sample too (the recording's own, version 2, else the live
  one moved by the replayed head's height), so a recorded crouch, lean or reach reaches posture, floor lock, body scale and
  the holsters on the fake headset (`make-walk-recording.py --stand-eye`; gotchas/replay-leaves-the-floor-sample-live).
  Replay + snapshot = look at a recorded pose: `tools/replay.ps1 -Loop`,
  `tools/snapshot.ps1 -Delay 2`, `tools/replay.ps1 -Stop`.
- **Player triggers:** End = snapshot, Home = recording on/off (game focused); a quick tap of both
  stick clicks = snapshot (both down within 100 ms of each other and up within 300 ms of the first
  press; held 400 ms they open our main menu instead, never both: `gamepad::UpdateStickChord` in
  `HalcyonBridge`; L3 is held back 100 ms so the tap is never a crouch, and R3 opens the power wheel only
  after 300 ms alone); our menu's Advanced > Diagnostics (Snapshot, Record) and the classic menu's VR
  hands tab ("Test loop": snapshot in 3 s, record, replay the last recording). There's no controller
  chord for recording (the left grip is the gun's support grip, the right holds the gun).
- **Frame timing**: [docs/systems/performance.md](../../../docs/systems/performance.md) and the skill `perf-measurement`.
- **Call trace:** `tools/console.ps1 "mevr calltrace 10 drawprimary fireweapon -canfire"` logs every script call (with its
  caller, the frame's Node) and ProcessEvent whose function path holds a word and no `-word`, for that many seconds, at most
  600 lines (`game/call_trace`, `call trace:`): how to find which route the game takes. Nothing while off.
- **Console:** `tools/console.ps1 "UMBRA OCCLUSIONCULLING"` writes `console.request`; the mod (`game/ConsoleRequest`,
  hot-reloaded) runs each line through `PlayerController.ConsoleCommand` on the game thread and writes what it
  printed to `console.result` (log `console:`). Flat or in VR, wherever there is a local player: A/Bs without a restart.
- `testloop.status` (JSON, once a second): recording, replay, last snapshot, `framesRunning`.
- **The request files are a development-build feature** (since 2026-11-04, `core/DevChannels`, docs/release-checklist.md):
  the hot-reload build reads `console.request`, `snapshot`/`record`/`replay`/`perf`/`eyediff.request`; the players'
  (monolithic) build ignores them unless `[Debug] requests = 1` in `ASI\LE1MEVR.ini` (so set it when testing a
  `build-mono` deploy with these tools). Its classic menu has no replay, its open-ended recordings stop after 30 minutes,
  and it keeps the newest 2 GB of snapshots, 512 MB of recordings and 256 MB of perf captures (`[Debug] snapshotsMB`,
  `recordingsMB`, `perfMB`; 0 no limit; development builds keep everything). Halcyon's `MELEVR_Log.txt` over 16 MB moves
  to `MELEVR_Log.prev.txt` at a launch (`[MEVR]` in its logger). The mod's status block (heartbeat plus every module's
  `LogStats`) comes every 30 s in the players' build, every 5 s in development builds (`[Debug] heartbeatS`, read once).
- **After a crash:** read `%LOCALAPPDATA%\MEVR\crash-breadcrumbs.txt` (the one before is `.prev.txt`; the same text
  is at the end of `LE1MEVR.log`). It holds the exception, the registers, the native stack, the script frames
  (FFrames) on the faulting thread, and the last ProcessEvents, script handler calls and mod writes, with names
  (research/36). The unhandled-exception filter writes it once per process; handled AVs don't write it. **A game that just
  vanishes** (no report; Windows' Application log has an APPCRASH): the game ends some faults its own way, past the filter, so
  the first-chance handler writes the same report to `crash-firstchance.txt` (`.prev.txt` before it) when the game's own code
  reads or writes a null-ish address, the first time at that address, at most 3 a process (2026-11-05: leaving the Mako ended
  the game three times at `MassEffect1.exe+0x307120` reading 0x0 with no report; not reproduced on the fake headset).
- **Console commands:** `tools/console.ps1 "<command>" ...` runs them through the local PlayerController's
  `ConsoleCommand` (`game/ConsoleRequest`, mod side) and prints the output. `tools/console.ps1 pause` freezes the
  world but keeps rendering, which holds a scene still for snapshots and A/B captures.
- Needs a running VR session (Halcyon only runs frames between READY and STOPPING). Not focused
  (headset off the face, VISIBLE) is fine: replay drives the view and controllers. SYNCHRONIZED or
  asleep: no eye images (`shouldRender` false) or no frames at all. See notes/next-vr-session.md.
- How it hooks in: one seam in Halcyon's `ResolveSessionFunctions` (`MevrBridge::
  WrapSessionFunctions`) wraps `xrAcquireSwapchainImage` / `xrReleaseSwapchainImage` (copy each
  image to staging before release, only while a snapshot is armed), `xrEndFrame` (the layers) and
  `xrLocateViews` (record the head; substitute it in a replay). Our quads report their images from
  `HalcyonOverlays` (HUD, reticle, wheel). Staging copies are mapped 2+ frames later and converted on a
  worker thread.
