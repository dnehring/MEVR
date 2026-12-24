<!-- SPDX-License-Identifier: MIT -->
# Protected ME2 runs and ME3 candidate runs

Until `tools/qa-le2`'s responder and Halcyon's renderer share one LE2 host (docs/le2-from-le1.md section 3.3), these
scripts run ME2 as the players' host does: our `halcyon-le2` host from `build-trilogy`, loaded by LEBinkProxy, on
SteamVR's null driver. They are what the ME2 lanes of [the continuation plan](../../docs/le2-continuation-plan.md) use.

One game run at a time on this machine, across every session and agent: **`run-lock.ps1`** names who runs the game
(`%LOCALAPPDATA%\MEVR\game-run.lock`). `prep.ps1` takes it and `restore.ps1` gives it back; take it by hand around any
other run (an LE1 run with `tools/fake-headset-session.ps1`). It follows `tools/qa-le2`'s and `tools/qa-cafeteria`'s
convention: their runners refuse while any `*.lock` is in that folder and hold `qa-cafeteria.lock` while they run, and
this one refuses while theirs is held. A game running while no lock is held is someone else's (the owner, another agent
driving ME2 by hand): leave it alone and wait.

**Every take has a cap** (the owner, 2026-11-29: "a reasonable cap for how long a session can drive so we're not wasting
time/hanging on failure"): a deadline 30 minutes after the take (`-MaxMinutes`), which a holder still making progress pushes
with `run-lock.ps1 -Extend -Holder <you> [-Minutes 15]`, never past an hour from the take (`-HardMinutes`; after that,
restore and start a new stretch). A hidden watchdog (`run-watchdog.ps1`, started by the take) ends the run when the
deadline passes, or when the holder's game shows no world for 10 minutes on end (a load that never finishes, a blocked
game thread, no frames): it stops the game and runs the stretch's `restore.ps1` (prep.ps1 gives it the line), or, for a
take by hand without `-Restore '<command>'`, releases the lock and says the holder's own restore was not run (a game left
running with the fake headset off is left alone: it may be the owner's). `run-lock.ps1 -Status` and `tools\mevr-status.ps1`
show the deadline and what the watchdog did (`%LOCALAPPDATA%\MEVR\run-watchdog.json`, `run-watchdog.log`). Plan a
stretch as 30 minutes of game time (POSE1's stretches took 12-18), extend when a step answers, and stop a step that hasn't answered after two tries.

```powershell
tools\le2-halcyon-run\run-lock.ps1 -Status
tools\le2-halcyon-run\run-lock.ps1 -Extend -Holder <session name> [-Minutes 15]   # a run still making progress: push the cap
tools\le2-halcyon-run\prep.ps1 -Holder <session name> [-Tag what] [-Diagnostics] [-FirstVrStart] [-CalibrationKey owner|<key>]   # once per stretch: backups, loader, deploy, fake headset
tools\le2-halcyon-run\launch.ps1 -Holder <session name> [-Kill]                                           # each run: Steam's -game 2, waits for the XR session
tools\le2-halcyon-run\load.ps1 -Holder <session name> [-Save <career>\<file>.pcsav]   # default LE2: Freedom's Progress
# ... the run: logs in ME2\Binaries\Win64\Logs\LE2MEVR.log and %LOCALAPPDATA%\MELE2VR\MELE2VR_Log.txt
#     (each launch's own copies, with the crash reports, in <session>\logs\launch-<request UTC>\: launch.ps1 keeps the one
#     before each start, restore.ps1 the last; the game truncates its logs at every start)
tools\le2-halcyon-run\launch.ps1 -Holder <session name> -Kill                                             # the next run: closes ME2 and starts it again
tools\le2-halcyon-run\launch.ps1 -Holder <session name> -Stop                                             # only closes ME2 (to rebuild, then prep.ps1 again to redeploy)
tools\le2-halcyon-run\restore.ps1 -Holder <session name>                          # once at the end of the task
tools\le2-halcyon-run\finish.ps1 -Holder <session name>                           # from a finally: -Stop (asked again if it fails), then restore regardless
```

- **End a stretch from a finally with `finish.ps1`, never `-Stop` and `restore.ps1` as two lines** (2026-11-27, lane BETA5):
  ME2's teardown after `Stop-Process -Force` can outlast a 15 s wait, `-Stop` threw and the finally's restore never ran.
  Each `-Stop` now asks three times over a minute (`Stop-RunProcess`), a second `-Stop` accepts the process the first left
  exiting (`Assert-RunProcessForStop`: its PID and whatever of its identity still reads), and `finish.ps1` restores whatever the
  stop said and throws one line naming every failure. A restore never runs beneath a live game: the session stays open then.

- **Posture runs at the owner's height and calibration** (since 2026-11-19, lane POS; gotcha
  [replay-leaves-the-floor-sample-live](../../docs/knowledge/gotchas/replay-leaves-the-floor-sample-live.md)): a replay drives
  the floor sample, so a replayed crouch, lean or reach lowers the eyes for posture, floor lock and the torso. `-CalibrationKey
  owner` writes `[Debug] calibrationKey` (calibration.ini's `[Calibration] last`, read only) into the stretch's file, and
  `posture-walk.ps1` / `crouch-anchor.ps1` (`-OwnerCalibration`, on by default) put it there themselves, relaunching once
  if needed, with recordings at the owner's standing eye height (`make-walk-recording.py --stand-eye`). A stretch's first
  replay with tracked hands opens our main menu's controller guide, which pauses the game: those scripts close it with a
  replayed B (`tools/owner-calibration.ps1` `Close-FirstRunMenuLe2`); a script of your own must too, or it measures a frozen
  world. Pass an array to `-Phases` in-process (`& .\posture-walk.ps1 -Phases @('crouch','l3')`): through `powershell -File`
  a comma list arrives as one string.
- **Backups once per task, not per run** (the owner, 2026-11-14): the first `prep.ps1` backs up the profile's saves and
  settings, ME2's `BioGame\Config` and `Binaries\Win64` with hash manifests into `%LOCALAPPDATA%\MEVR\sessions\<stamp>-<tag>`;
  later preps by the same holder only redeploy. `restore.ps1` copies changed files back, moves files the runs added aside
  into the session folder (never deletes them), checks every file hash for hash, and only then releases the lock.
- **Saves by script, no menus** (the owner, 2026-11-14: no computer use for driving the game): `load.ps1` loads the VR
  Shepard career's Save 4 (Freedom's Progress) by default, or `-Save <career folder>\<file>` (or a full path), from the
  title screen or in game, and waits for gameplay (another world, a pawn, game mode 0). It asks the mod's console for
  `mevr load <career> <save name> <index> <type>`: the engine's own load of that save's descriptor
  (`SFXEngine.QueueSaveGameCommand(SaveGame_Load)`, what ME2's Load screen and QuickLoad call; research/
  le2-engine-access-discovery.md "A save loaded by script"). It reads the save and never writes one; the save file's hash
  is checked before and after, and the game's own autosaves after a load are put back by `restore.ps1`. `mevr state`
  (the world, the pawn, the game mode) and `mevr savedesc` (the save the game would resume) are the console's other ME2
  lines. Needs a development build (the console request).
- **The mod's first-run settings are waited out at launch** (since 2026-11-17; gotcha
  [mod-settings-appended-after-xr-ready](../../docs/knowledge/gotchas/mod-settings-appended-after-xr-ready.md)): every
  prep leaves only `[Debug] openxrRuntime` (and `[Display] eyeSizeSet = 1`, below) in `ASI\LE2MEVR.ini`, and the mod appends its default blocks on its first tick,
  about 2 s after the XR marker at the title (a block the busy file refused about a second later). `load.ps1` hashes that
  file with the save and the binaries before its first request, so a load started at once was refused as `Save or runtime
  artifact changed during load` although the save had loaded. After the XR marker `launch.ps1` now waits for this
  launch's `hands: calibration pitch` and `colour: profile` lines in the mod's log, then for 3 s without a write to the
  file (attributes only: it never opens the file, so it can't make an append fail), at most 90 s, and prints
  `mod settings settled: LE2MEVR.ini unchanged for ...` (a timeout only warns `mod settings did not settle ...`); both go
  to the session's `mod-settings.txt`, the settled file to `effective-mod.ini`. Load at once after `launch.ps1`: no
  waiting at the title. `load.ps1` accepts nothing new: any change to a recorded artifact during a load, an appended block
  included, still refuses it. ME3's renderer preview has waited the same way since 2026-11-15
  (`Wait-PreviewInitializedConfig`, stricter: every known block, nothing unknown) and needed nothing.
- `-Diagnostics` turns `MELE2VR.ini`'s `[VR] Diagnostics` on for the stretch (Halcyon's `[ME2FP]`, `[ME2DISC]` lines; F3
  held 0.3 s dumps the camera graph).
- Never run anything that takes the game slot (`tools/game-slot.ps1`) while a stretch is open, and never `return` a
  slot without asking the owner.
- **The render size of a stretch is `MELE2VR.ini`'s** (since 2026-11-18, lane AU4): prep writes `[Display] eyeSizeSet = 1`
  into `ASI\LE2MEVR.ini`, so the host's first-VR-start rule (the render target from the headset's eye size, as ME1's:
  `plugin/MainMenuSettings` `FirstStartEyeSize`) stands down and every launch renders at the same size. `-FirstVrStart`
  leaves the key out: the first launch's VR start writes 0.85 of the eye (sides in multiples of 8) into `MELE2VR.ini` and
  `GamerSettings.ini` (log `first VR start:`, `[VRRES] [MEVR] next launch`), the next launch renders at it.
- **A launch shows two processes, and the first one ends** (since 2026-11-16; gotcha
  [ea-steam-launcher-starts-the-launcher-suspended](../../docs/knowledge/gotchas/ea-steam-launcher-starts-the-launcher-suspended.md)):
  Steam hands `-applaunch 1328670` to EA's `EASteamLauncher.exe`, which creates `MassEffectLauncher.exe` **suspended**
  and resumes it 0.2-14 s later; the launcher starts the game and exits. A suspended process has no readable path, which
  the old one-shot check refused (`Live process identity unavailable or changed; not adopted (pid=... path='' ...)`), and
  the launcher's exit looked like a first game process. `launch.ps1` now follows every `MassEffectLauncher` and game
  process over time (`Step-RunAdoption` in `session-common.ps1`): one whose identity can't be read yet is waited for (at
  most 60 s), one that exits is dropped, the launcher is recorded once its identity reads, and the game is adopted only
  as the single live one whose path and start time have stayed readable and unchanged for 5 s. A wrong path, a start
  before the request, a PID whose identity changes or comes back after exiting, a process another open session records
  and two live game processes at once are still refused. Every candidate (with its parent process) and every verdict is
  printed and appended to the session's `launch-candidates.txt`. The recorded `gameProcess`/`launcherProcess` are as
  before, so `-Stop`, `-Kill`, `load.ps1` and `restore.ps1` are unchanged; the by-hand workaround (console `mevr load`,
  `Stop-Process`) is no longer needed.
- **A player's install with LEBinkProxy already in ME2** (the owner plays ME2 with it since 2026-11-18) is accepted by
  `prep.ps1` (lane SMOKE, 2026-11-19): `bink2w64.dll` LEBinkProxy over a stock `bink2w64_original.dll` is backed up with the
  rest of `Binaries\Win64` and left as it is; restore checks it hash for hash. MEVR's own loader (`src/loader`, ProductName
  `MEVR`; the owner's three games since 2026-12-05) is accepted the same way, there and as ME1's loader that prep copies into
  a game with the stock Bink DLL. Any other loader is still refused.
- **A same-map reload** (the autosave of the level Shepard stands in) is accepted by `load.ps1` on ME2 when the player pawn's
  object changes (`SFXPawn_PlayerSoldier_0` to `_1`): ME2's `mevr state` has no identities, and only another world counted.
- **A save that lands on a conversation wheel** (game mode 7: ME3's Save_0090 opens on the docking officer's ride wheel, where
  the owner watched a run wait, 2026-11-29): `load.ps1` matches the loaded save's descriptor at the wheel, then picks
  `-WheelPick <n>` (default 0; the wheel's first position when it hasn't that one; `-1` never) with `mevr convo pick` once the
  wheel has stood `-WheelAfterSeconds` (default 6), then waits for gameplay and `game-watch.ps1 -UntilWorld`. The receipt's
  `wheelPicks` lists them. Offline: `test-load.ps1`'s Save_0090 case.
- **Fixtures by id**: `load.ps1 -Fixture <id>` takes an entry of `tools/scene-reach-arrivals.json` with a `fixture` (a save
  kept in `%LOCALAPPDATA%\MEVR\beta-fixtures\<ME2|ME3>\`, never committed), copies it into its career's runner slot (990-999)
  and loads it; restore moves the copy aside. ME3's standard gameplay fixture is `citadel-gameplay` (BioP_CitHub on foot after
  the docking ride, written with `mevr save 990` on 2026-11-29, the owner's ask): no ride, no wheel.
- **ME3's HDR answer from the first frame**: `prep.ps1 -Game LE3 -RendererPreview -PreviewHdrDisplay 0` (or `-1`) writes
  `[Colour] hdrDisplay` into the protected text with Colour's own first keys, so Colour appends nothing and the launch doesn't
  wait for its block. ME3 asks GetDesc1 and decides its swap chain's format at startup (lane STEREO2 measured a key appended
  after the launch: format 28 stayed). Recorded with the stretch's options like `-SubmitDepth`.
- **ME3's Hybrid stereo**: `prep.ps1 -Game LE3 -RendererPreview -PreviewAlternateFrameWarp 5` (0-5) writes `[Stereo]
  alternateFrameWarp` into the protected text (read once at the host's attach), recorded with the stretch's options; another
  mode needs a restore first (research/78-afw-trilogy-feasibility section 10). ME2's runs: `afw-sweep.ps1`. With DLSS:
  `-PreviewDlssSr 1` (full eye; 2 fixed foveated) and an NGX build, `-BuildDir <play-latest worktree>\build-mono-ngx`: the
  run reads only its protected text (`[Debug] shared = 0`), never the player's `[Stereo.LE3] dlssSr`. Give it a render DLSS
  accepts, no wider than the eye (`-PreviewRenderSize 2304x2352` on the fake PS VR2 for the full eye): at ME3's 3072x2216
  DLSS falls back to plain eye copies for the session and the Hybrid stands down with it (section 10.2). The menu's DLSS
  tier sizes the render in a player's install; the protected text doesn't. DLSS records its base (`dlssBaseWidth`,
  `dlssBaseHeight`) after the protected text, and the run's check accepts those two keys only.

## Smoke runs on a mission's real path, and the session judge

Our checks ran at fixtures; the owner's log of 2026-11-18 already showed what they then met on Freedom's Progress, and
nothing read it. Two tools since lane SMOKE (2026-11-19):

```powershell
tools\le2-halcyon-run\smoke-owner-save.ps1 -Holder <you> [-God] [-Phases door,stairs,fight,letgo,cover,crouch,vault,barrier]
python tools\session-judge.py --mod <Win64>\Logs\LE2MEVR.log [--halcyon %LOCALAPPDATA%\MELE2VR\MELE2VR_Log.txt] [--all]
```

- `smoke-owner-save.ps1` loads the owner's autosave (career `VR_31_Soldier_141126_336072f`, before Freedom's Progress's
  drone stretch: SFXDoor_11, two flights of stairs, the courtyard) and plays it by script on the fake headset, its header
  says each phase and the lines that pass it; results in the stretch's `smoke-<tag>-<time>\`, the judge's verdict last.
  Through `powershell -File` its `-Phases` comma list arrives as one string: call it with `-Command "& ... -Phases @('door','stairs')"`.
- `lazarus-shuttle.ps1` (lane BETA9) plays Lazarus's shuttle bay from `lazarus-fixture.py --state 90` (LS90 to LS110: the door,
  the bay's mechs, Miranda's point of interest and the conversations' wheel); `freedom-veetor.ps1` Freedom's Progress from the
  courtyard (the drones, the follower check by the B arc, the heavy mech, Veetor's door with a game-written fixture: `mevr save`).
  Their headers say each phase and what passes it (research/le2-tutorial-gates.md "Lane BETA9"). Console helpers on ME2:
  `mevr plot int|bool <n>`, `mevr save <990..999>`, `mevr god on|off` (the console's own `god` does nothing in the shipped game).
- `tools\steer-common.ps1` walks Shepard by script on any game: short left-stick replays (`make-walk-recording.py`'s plan,
  the last segment standing 10 minutes so the next replay takes over with no gap: the controllers never drop), his place
  read back through the console (`mevr state`, ME1's `mevr loc`), the view turned exactly with the console's
  `set <PlayerController class> Rotation (Pitch=0,Yaw=..,Roll=0)`. `Walk-To`, `Steer-Face`, `Steer-Play`, `Steer-Pawns`
  (`mevr cover pawns` parsed: hostiles' places), `Steer-Snapshot`. `make-walk-recording.py`'s plan has `grip` (the right
  grip for that segment), `turn@X` (the right stick) and `aim@YAW@PITCH` (the right controller pointed off the head) for it.
- `session-judge.py` lists the known bad signs in a mod log (one table, `RULES`, and a few window rules, `AGGREGATES`): arm
  IK's third-person anchor on foot, A pressed for a vault with a slot in reach and nothing happening, the game refusing the
  vault with Shepard close and facing the slot, VR cover's covered share of a fight's hits, let-go guns that
  stay out, unasked draws, the crouch flipping, the body lowered while not crouched, off-thread ProcessEvents, crash reports
  and first-chance faults in our code, swapchain refusals, warnings by module, Halcyon's error lines. Its canary is the
  owner's log of 2026-11-18 (kept out of git); its ctest `mevr-session-judge` runs synthetic lines.
- The drones kill a Shepard who only walks down the stairs in about 13 s. `-God` (the console's `god`) keeps him alive but
  **no hit reaches VR cover then** (0 judged with drones firing, 55 in 13 s without): judge VR cover from a run without it.
  The third load of the same map in one process crashed the game on 2026-11-19: ours, fixed the same day (a camera-shake restore
  into another object at a freed object's address, research/le2-reload-crash.md; 13 loads in one process since). `-Fresh` still
  restarts the game first.
- On this path no surface stands at eye height within reach toward the drones (`mevr cover probe` from the landing and the
  stairs' foot): VR cover can only count a hit as covered with the head below the low walls (their top about 1 m above the
  floor), so it waits for a replayed physical crouch (the host's floor sample, lane POS).

## ME3 development dump only

The same runner accepts `-Game LE3 -DesktopDump` on **all three commands**. LE2 is still the default;
LE3 without `-DesktopDump` (including `-DesktopDump:$false`) and LE2 with it are refused. This is a protected
native data capture, not ME3 VR support or a save-loading/fixture test. LE3 normal loading requires the separately
enabled engine-probe/request mode described below; a dump-only session cannot issue load requests.

```powershell
tools\le2-halcyon-run\prep.ps1 -Holder <session name> -Game LE3 -DesktopDump -Tag le3-dump -BuildDir <development build>
tools\le2-halcyon-run\launch.ps1 -Holder <session name> -Game LE3 -DesktopDump
# Capture/review the private desktop-dump.json receipt. Stop before restoring.
tools\le2-halcyon-run\launch.ps1 -Holder <session name> -Game LE3 -DesktopDump -Stop
tools\le2-halcyon-run\restore.ps1 -Holder <session name> -Game LE3 -DesktopDump
```

- Desktop dump mode requires `MEVR_HOT_RELOAD=ON` and a built `Release/LE3MEVR.asi` containing the dump-only
  gate marker. Prep writes `[Debug] dumpOnly = 1`; launch refuses changed configuration or an older host.
  The host returns immediately after its existing code-dump attempt, before hooks and renderer initialization.
  This mode never invokes `fake-headset.ps1`, `vr-game-settings.ps1`, or SteamVR startup/maturity checks.
- Both modes back up the complete Legendary Edition profile plus the **selected game's** `BioGame/Config`
  and `Binaries/Win64`. Every robocopy exit code, file count, source hash and copied hash must agree before
  current-session metadata or loader/deployment writes. Reparse roots/children are refused. Keep the lock
  after a failed backup or deployment until the state is inspected; a partial backup is not a restoration receipt.
- Sessions use `le2-current.json` or `le3-current.json` under `%LOCALAPPDATA%/MEVR/sessions`, with explicit
  `game` and boolean `desktopDump`. Redeployment requires the same holder/game/mode and original install/profile.
  An open stretch for the other game is refused even with the same holder (profile backups would overlap).
  Old metadata without those fields means LE2 VR only and remains restorable. A legacy running process without
  a recorded identity is intentionally **not** adopted by `-Stop` or `-Kill`; close it manually, then restore.
- `launch.ps1` now requires `-Holder`, including `-Stop`/`-Kill`. It verifies session and global lock before acting,
  adopts only the selected executable and launcher started after this request, and records PID, executable path,
  and start time. Stop checks all three values again. Another game or an unowned/reused process is refused.
  Audited repository callers were README examples only; no other PowerShell/Python launch caller needed updating.
- Steam is asked for `-applaunch 1328670 -game 3 -autoterminate`. Success requires the fresh host-log marker
  `dump-only: code dump attempted; renderer and hooks disabled`, then a dump binary and metadata whose PE
  timestamp, `.text` RVA, virtual size and binary length agree with the **current installed executable**.
  The private receipt records executable/host/dump/metadata SHA-256 hashes, PID, dump age and `freshDump`.
  The existing dumper may keep a cleaner old dump: `freshDump=false` is explicit, not fresh capture success.
  Header and length checks do not establish byte provenance, decrypted-code correctness, reflection support,
  gameplay or VR acceptance. No save is loaded by this route. Keep dumps and receipts private.
- Restore validates original backup hashes before writes, restores changed/missing files, moves additions aside,
  checks every original hash/count and only then releases the lock. A second restoration attempt preserves any
  prior aside file under a unique suffix. LE3 desktop/probe restoration does not invoke fake-headset cleanup.

### ME3 engine cross-check

Add `-EngineProbe` to **each** LE3 desktop command (prep, launch, stop and restore) to
run the development reflection cross-check instead of stopping after code capture.
Prep writes only `[Debug] engineProbe = 1`. The host skips the renderer; the mod runs
the shared reflection checks on the game thread with gameplay modules disabled.
The runner requires a fresh `reflect-check.json` with consistent counts and no
mismatches, and copies the report into the protected session. This mode does not load
a save or establish gameplay/VR acceptance. Its report and dump receipts remain private.

```powershell
tools\le2-halcyon-run\prep.ps1 -Holder <session name> -Game LE3 -DesktopDump -EngineProbe -BuildDir <development build>
tools\le2-halcyon-run\launch.ps1 -Holder <session name> -Game LE3 -DesktopDump -EngineProbe
tools\le2-halcyon-run\launch.ps1 -Holder <session name> -Game LE3 -DesktopDump -EngineProbe -Stop
tools\le2-halcyon-run\restore.ps1 -Holder <session name> -Game LE3 -DesktopDump -EngineProbe
```

### Offline checks

Synthetic files only; these checks never launch or deploy the game.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\le2-halcyon-run\test-session.ps1
```

These cover mode/holder/game refusals, legacy metadata, path boundaries, PID reuse, launch adoption over time (a
suspended launcher, a candidate that exits before its successor settles, unreadable then readable identities, two live
candidates, earlier or foreign processes), ME2's wait for the mod's settings (stale markers, a late append restarting
the quiet time under an exclusive writer, a file that never stands still, lost ownership), failed/altered/empty backups,
wrong-build and truncated dump metadata, and rejecting hosts without the dump-only gate. They do not replace the
first protected native launch and hash-verified restoration acceptance.

## The skycab chase and crash transition `skycar-chase.ps1`

```powershell
tools\le2-halcyon-run\skycar-chase.ps1 [-Holder <session name>] [-Squad1 5] [-Squad2 -1] [-NoOpen]
tools\le2-halcyon-run\skycar-chase.ps1 -Holder <session name> -ChaseSave <career/Save_0996.pcsav> -Squad1 6 -CheckExit
```

Opens Lair of the Shadow Broker's taxi chase (`BioP_Exp1Lvl2`) in the running ME2 and stops once Shepard drives the taxi
(`mevr state`: pawn `SFXVehicleHover_TaxiCab`, exit 0): `open BioP_Exp1Lvl2`, `game-watch.ps1 -UntilWorld`, the squad set on
the selection's handler and confirmed (`mevr omni party`), the loadout left with B (`mevr omni close`), the world awaited
again, then `mevr skycarliara status`. It is the route the skycar lane typed by hand with fixed sleeps (2026-12-03). The map
opened bare has no story state; the chapter save in the lane's `local-tools\lair-skycar-source\le2-game-v002\` has it. It says
whether `[Experimental] SkycarFirstPerson=1` is set in `%LOCALAPPDATA%\MEVR\settings.ini` (the first-person cabin, read at
launch) and changes nothing. It refuses while `game-run.lock` is held by anyone but `-Holder`. The owner playing with no lock
held runs it with no arguments. Then `skycar-liara.ps1` replays Liara's warnings in the taxi. Transcript in
`%LOCALAPPDATA%\MEVR\skycar-chase\`.

For an exit regression test, start at the title screen in a protected session. Stage a copy of the chase chapter
in an unused runner slot (990–999). Pass its career-relative path to `-ChaseSave`. The script checks the native
save descriptor and waits for the chase map. A chapter can arrive at squad selection instead of on foot.
Without `-CheckExit`, driving stays under the player's control. With it, the map's `ce endcarchase` event starts
the crash sequence immediately. Success requires a cinematic or movie followed by two samples of Shepard on
foot in game mode 0. Check the transcript for both restored companions. This shortcut leaves driving, retries
and headset comfort untested.

## Loads that never finish: `tools\game-watch.ps1`

The console answers on a loading screen, so a stuck load looks like a working game to every script that only asks the
console (2026-11-19 and 2026-11-20 on ME3; docs/knowledge/gotchas/console-answers-during-a-stuck-load.md). After any step
that can start a load (a reply picked, a travel, a save's load, a level's chain fired), wait on the world instead:

```powershell
tools\game-watch.ps1 -UntilWorld -TimeoutS 120
```

Exit 0: the world is drawn again. Exit 2: no world drawn within the timeout, with evidence in
`%LOCALAPPDATA%\MEVR\game-watch\<stamp>-<game>-<state>\` (the status, the logs' tails, a snapshot, crash reports): stop the
run, restore and report. Exit 4: the game went away. `tools\console.ps1` and `Steer-Ask` warn on every command once no world
has been drawn for 30 s. It reads the host's `"world"` block in `testloop.status`, so it needs a host built from main of
2026-11-20 or later.

## Owned normal-save loading

`load.ps1` reuses `console.ps1`; it never launches a game, deploys a build, changes VR settings or edits a save.
Every request (including polling) rereads the protected session and global lock, requires the explicit holder,
compares the session metadata hash, and checks the only running game's PID, exact executable path and start time.
The selected install and backed-up profile must also match. A pending request, unrelated reply echo, stale reply,
changed process, changed session or another game causes refusal. `-Holder` is now required for LE2 too; the
repository call-site audit found no executable PS/Python callers to migrate, only these invocation examples.
LE2 remains the default game and retains its existing Save 4 discovery.

For an already prepared and launched **LE3 engine-request session**:

```powershell
tools\le2-halcyon-run\load.ps1 -Game LE3 -Holder <owned holder> -Save <career>\Save_0031.pcsav
```

Prepare that session with `-Game LE3 -DesktopDump -EngineProbe -EngineRequests` on prep, launch, stop and restore.
`-EngineRequests` without `-EngineProbe` is refused. The native reflection check must pass before the mod consumes
the existing console channel; gameplay modules and the VR renderer remain disabled. Prep preserves prior request
and result files before clearing the channel; restore preserves this run's files and restores the originals.
Always stop the owned process and restore in `finally`, including after a failed load.

LE3 requires an explicit save and actual JSON `true` values for `desktopDump`, `engineProbe` and `engineRequests`
in the session. These flags are established by the coordinator's `prep.ps1`/`launch.ps1` engine-request mode;
this load helper does not enable them. Manual/quick/auto/chapter descriptors (types 0..3) are accepted.
LE3 also accepts `LegendSave.pcsav` as its native Legend descriptor (type 5, index -1);
LE2 continues to reject it. This reuses the same queue/load and acceptance gates without renaming or editing the file.
The audited native Legend request failed acceptance: the resulting resume descriptor reported unnamed Auto,
not the requested Legend descriptor. This remains a diagnostic candidate, not a verified load shortcut;
the exact descriptor gate is intentionally unchanged. See `research/le3-save-foundation.md`.
The file must be directly under a career in that game's save root. Reparse points, other-game files, malformed
names, import/export/NG+ saves and command-unsafe career tokens are refused.

A queued acknowledgement is not completion. LE3 must report world/pawn identities, an observed transition
(including a transient absence then recovery), the exact requested current descriptor and on-foot gameplay
which remains stable through a second state query. This permits a same-map reload with changed object identity.
If all observed identities remain unchanged, acceptance times out even if the descriptor already matches.
LE2's old state format remains accepted and requires a changed world name; a future identity-bearing LE2 state
would enable the same stricter same-map check without changing the parser.

Each attempt writes a private `load-<stamp>-<id>/receipt.json` below the protected session. It records session
metadata hash, game/process, executable/host/config and optional hot-reload module hashes, selected save hash,
expected/observed descriptors, before/after states and timestamped request replies. Save and runtime artifact
hashes must still match at the end. The receipt proves only normal-load acceptance for that exact artifact;
combat suitability, resource-variant persistence, VR rendering and physical gestures remain separate gates.
Session restore still owns any autosave/settings changes caused by the game.

Offline checks: `powershell -NoProfile -File tools/le2-halcyon-run/test-load.ps1`. They cover types, state parsing,
identity transitions, gameplay refusals, exact descriptor/response matching, strict mode booleans and process
ownership, and the artifact freeze after launch's settings wait (an appended block, an edited key, a same-length
rewrite or another artifact changed during the load each refuse it). They do not call the request channel or touch a game/profile.


## The real headset (the headset tour)

`-RealHeadset` (2026-12-03, research/113, `tools/headset-tour.ps1`) is the owner in his own headset on the build the game
has installed, on either sequel. `prep.ps1 -RealHeadset` takes no other mode, build or setting: it refuses while a game runs
or without `ASI\<Game>MEVR.asi`, takes the lock with `restore.ps1 -RealHeadset` as its restore, backs up the profile, Config and
Win64 as any stretch does and records `realHeadset: true`; nothing is deployed, no loader copied, no setting written, no fake
headset turned on. `launch.ps1 -RealHeadset` waits for no SteamVR (the owner's runtime) and takes ME3's renderer's own ready
line; `load.ps1 -RealHeadset` loads only in such a stretch, and such a stretch only with it; `restore.ps1` / `finish.ps1
-RealHeadset` put back hash for hash with no fake headset to turn off. Every call of the stretch passes the flag, as the other
modes do. The console needs the installed build to read request files (`[Debug.LEn] requests = 1` in settings.ini; the
tour checks it, nothing here writes it).

## Explicit ME3 renderer preview

`-RendererPreview` is a separate, opt-in candidate mode. LE3 without an explicit mode
still refuses; it cannot be combined with `-DesktopDump`, `-EngineProbe` or
`-EngineRequests`. LE2 defaults and the LE3 desktop/probe route are unchanged.
Every prep/launch/stop/restore and preview load must supply the same flag and holder;
metadata uses actual JSON booleans, not truthy strings. Default LE3 `load.ps1` still
requires the engine-request session.

Start only in an assigned exclusive game window, with all games, launchers and
SteamVR processes stopped and no existing fake-headset undo record or enabled null
driver. The runner refuses to stop/reconfigure someone else's existing VR session.
This is one extension of the existing runner, using its global lock, verified
profile/config/Win64 backups, PID/path/start-time ownership, console, and save-load
proof flow. It does not use computer automation.

```powershell
$holder = 'owned-me3-preview'
# The finally block attempts recovery even if prep or launch fails after publishing a session.
try {
    tools\le2-halcyon-run\prep.ps1 -Holder $holder -Game LE3 -RendererPreview -BuildDir <candidate build>
    tools\le2-halcyon-run\launch.ps1 -Holder $holder -Game LE3 -RendererPreview
    tools\le2-halcyon-run\load.ps1 -Holder $holder -Game LE3 -RendererPreview -Save <career>\Save_0031.pcsav
    # Existing tools: console.ps1, snapshot.ps1, record.ps1, replay.ps1, perf-probe.ps1.
    # Only issue a replay with Inputs intentionally after inspecting its source.
} finally {
    # If prep failed before opening a session, inspect the lock/backup state instead.
    # Do not release an unresolved lock or stop a process that ownership checks reject.
    tools\le2-halcyon-run\finish.ps1 -Holder $holder -Game LE3 -RendererPreview   # -Stop, then restore whatever the stop said
}
```

Prep writes a small `ASI/LE3MEVR.ini` with `[Debug] requests=1`, a process-only
SteamVR OpenXR manifest override and `[Display] eyeSizeSet = 1` (the host's first-VR-start rule, which would write the
headset's size into `MELE3VR.ini` for the next launch, stands down: `-PreviewRenderSize` decides). It writes the actual renderer file,
`Binaries/Win64/MELE3VR.ini` (over the one `deploy-asi.ps1 -Game LE3` installs when there is none,
`src/halcyon/le3/runtime/MELE3VR.ini`: this preview's defaults without the Diagnostics line). The candidate selects
source mode 4 (SFR2), ME3's default render size 3072x2216, each eye's own frustum, head look, head aim off, native
positional scale 2.0 and first-person conversations off. `vr-game-settings.ps1` supplies matching dimensions,
SDR and borderless/non-fullscreen settings. No nonexistent `[FirstPerson] Enabled`
key is written: since 2026-11-17 (lane FP3) the renderer's `ApplyMevrBaseline` pins first
person, the head hidden, after every ini load, in memory (research/trilogy-first-person.md),
so the preview runs in first person and this file stays as prep wrote it.
For a bounded renderer bisection, prep accepts `-PreviewRendererMode 0` (mono), `2`
(alternate-eye stereo) or the default `4` (same-frame stereo), and optional
`-Diagnostics`. The session records these typed options; launch verifies the exact
corresponding config and artifact hashes. Restore before selecting another variant.
`MetricEyeFrustum=1` (each eye's own frustum, mode 2, with the host's `[Stereo] flareWindow`) is ME3's default since
2026-11-17 (the owner's answer to docs/trilogy-plan.md question 17); `-PreviewSharedWindow` writes `MetricEyeFrustum=0`
(the shared symmetric window, mode 1), and `-PreviewEyeFrustum` (the default) is still accepted. `-PreviewRenderSize
<W>x<H>` (multiples of 8, 1280..8192, four digits each; default `3072x2216`, ME3's default: ME3 rounds its
scene targets up to a multiple of 8 and the renderer's capture needs them the backbuffer's size) sets `RenderW`/`RenderH` and
`vr-game-settings.ps1`'s ResX/ResY (research/le3-flares-and-window.md). Both are recorded in the session like the
mode and checked by launch.
Launch checks the renderer config and binary hashes again after XR readiness. The
mod may append its known first-run settings sections; its original Debug/Pointer
prefix cannot change, duplicate or unknown appended sections/keys are refused, and
the effective mod ini is saved in the session receipt. Legacy mode
`1` is refused: upstream unconditionally migrates it to `4`, so an INI requesting
side-by-side mode does not establish which renderer actually ran.
Mono is diagnostic evidence only and cannot satisfy stereo acceptance. Desktop dump
mode rejects these renderer options.
`-PreviewMirrorEvery 1` updates the desktop mirror every frame; the default `8`
retains the imported renderer's throttle. Values `2` and `4` are also explicit
comparisons. The option is recorded and checked before and after startup. Compare
engine frame timings separately from visible monitor updates: full-rate mirroring
can reintroduce desktop-compositor back pressure and does not prove headset pacing.
The preview enables the existing `[Debug] dumpNatives=1` diagnostic once per
session. Its local native-function CSV supplies names to the existing Ghidra
tools; this is research data, never a published artifact or gameplay acceptance.
It is part of the exact prepared configuration and is restored with the other
settings. No extra game launch is needed just to obtain the symbol map.

The preview also sets `[Pointer] setCursor=0`, as the fake-headset skill requires for
synthetic controller replays, so the recorded pointer cannot move the desktop cursor.
Source: `src/halcyon/le3/me2_menu.cpp` `LoadValues`/resolution rows and
`d3d_capture.cpp` `RenderW`/`RenderH` startup handling. These are candidate settings,
not a measured optimal resolution or accepted metric calibration.

Before fake-headset setup, preview preserves the exact current bytes or absence of
all four files that `fake-headset.ps1` changes: null-driver defaults, SteamVR settings,
chaperone data and the helper's LE1MEVR.ini. It uses a fresh per-session
`-BackupDirectory`, preserving the global helper's unrelated backups. Restore first
validates the owned SteamVR processes and backup hashes, invokes the existing helper's
`-Off`, then restores the exact saved files/absence. This retains an original null
universe and original LE1 runtime key, which the standalone helper's cleanup would
otherwise remove. `preview-environment-restored.json` records the final hash result.
No registry OpenXR runtime is changed. An unexpected/replaced VR server or helper
keeps the session owned for inspection; it is not permission to kill that process.

The console backup primitive also preserves and quarantines recognized pending
`snapshot`, `record`, `replay`, `perf`, `eyediff`, `mainmenu`, `voice` and `setup`
`.request` files before prep/each launch. The initial request/result bytes and missing
files are restored after the game is stopped; newer files are retained in the
session's aside directory. In particular, an old replay-with-inputs cannot silently
start with this preview. These original pending requests become eligible again in
a future session after restoration; do not launch an unrelated test over them.

The real LE3 renderer log is `%LOCALAPPDATA%/MELEVR/ME3PassiveDxgiProbe.log`, with an
exe-directory fallback of the same name (`src/halcyon/le3/logger.cpp`). Readiness
requires a newly appended/fresh `[ME3XR] VR session ready; starting frame submission.`
line from this launch (`me2_xr.cpp`); an existing line is not accepted. Launch defaults
remain bounded to 240 seconds for the process and 80 seconds for readiness; the
optional `-LaunchTimeoutSeconds`/`-ReadyTimeoutSeconds` can shorten them. A failure
retains ownership and a receipt for stop/restore.

Renderer-preview launch then waits up to 30 seconds for compiled settings initialization.
Fresh `hands: calibration pitch` and `colour: profile` markers must appear in the
same host log (the game `Logs/LE3MEVR.log`, or its `%LOCALAPPDATA%/MEVR` fallback).
The effective ini must remain unchanged for 1.25 seconds and contain all 21 known ([Reload] since 2026-11-16),
populated default sections. Suffix parsing waits for stable text so a readable
half-written append is not mistaken for corruption. Every poll still verifies
process/lock ownership, the exact protected prefix, renderer ini and runtime binaries.
The receipt records the completion log and quiet interval. This startup allowance
ends before `load.ps1` freezes hashes: any settings or binary change during load
still rejects the run. An XR-ready marker or a console reply alone is insufficient;
console requests are consumed before settings refresh later in the same game tick.

`renderer-preview-launch.json` records launch/process identity, expected and current
exe/host/module/config hashes (including the actual `.modpath` target), readable
loaded-module paths/hashes or an explicit read error, readiness source/freshness,
and errors. `stereoAccepted` and `physicalHeadsetAccepted` remain false: XR startup
proves neither correct two-eye rendering nor a playable VR view. Preserve this
receipt and the existing snapshots/replays privately. The first protected preview
still needs native evidence of hook/frame progression, valid separate eye captures,
loaded-save world/controllers, first-person body/weapon alignment, stable projection,
menu ownership, and a zero-difference restoration. Physical headset comfort is a
later gate; the null headset cannot establish it or judge real headset stutter.

Offline: `test-session.ps1` now covers preview flag/type refusals, stale-channel
quarantine, exact environment restoration/corrupt backups, fake-owner/VR-process
refusal, PID reuse and helper ownership, candidate config/artifact identity and fresh
log detection. `test-load.ps1` covers explicit preview load mode. Both run under
Windows PowerShell 5 using synthetic files; no native launch is part of those tests.

### ME3's first hours crossed by the double A (lane BETA7; research/81 section 9.8.4)

With a preview stretch open and a career's save loaded, `me3-crossings.ps1 -Holder <holder> [-Levels ProEar,ProMar,KroGar]
[-Only <n>] [-BackM 0.6] [-Tries 2] [-Ladders] [-Snapshots] [-GunHeld]` reads the 18 vault and climb-up places of ME3's first hours from
the installed game (tools/conversation-scan `--nav-graph`, into the run folder: game data, never committed), opens each mission,
streams each place's package in, stands Shepard before it and replays a double A; `results.md` says per place whether the game's
vault (31/32) or climb (33) began and Shepard ended on the far side; `-GunHeld` replays it with the right grip held (the gun in the
hand: the double A works so on ME3 as on ME2). `-PlanOnly [-Out <folder>]` lists the places with no game.
`-FromSaves` loads the mission save next to each place first (the skill `mission-saves`; the way Menae's places past the 500 gate
are reached), `-AsShipped` leaves the double A as the build has it (on by default on ME3).
`frame-places.ps1 -Holder <holder> [-Places cic,<map>:<save number>,...] [-Combos 'k=v;k=v',...]` captures ME3's frame time at a list
of places, or compares `[Performance]` settings at each (research/94's last section).
`me3-jumps.ps1 -Holder <holder> -Start <map>:<save>|open:<map> -Jumps <name>,...` fires a mission's own test jumps (`ce <name>`;
`python tools/mission-saves.py jumps <map>` lists them) and watches what follows; `-Gun` puts replayed hands on a gun the level mans
(Rannoch's chase), `-Burst` takes a picture a second instead. Its header has the rest.
`earth-slide.ps1 -Holder <holder> -Rule on|off` plays Earth's collapsing balcony with first-person scenes on, from the mission save
1310, and judges that the view goes down with Shepard and he walks afterwards.
Without `-AsShipped` the double A is turned on for the session and off at the end. Its pure parts are
`me3-crossings-common.ps1`, tested by `test-session.ps1`.
