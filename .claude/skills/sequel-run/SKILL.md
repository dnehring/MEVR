---
name: sequel-run
description: Runs ME2 or ME3 unattended on SteamVR's null-driver "fake headset" through tools/le2-halcyon-run/ and puts the machine back after - takes the one-game-run lock, backs up saves, settings and Win64 once per task, deploys build-trilogy, launches through Steam, loads a save by script (load.ps1 / mevr load), waits on the drawn world, drives the game through the console request file and replayed controllers, runs the existing checks (powers, melee, holsters, vault, sights, reload, ME3 combat, the owner's smoke path), hot-reloads the mod between checks, judges the logs and restores everything hash for hash. Use when a change must be checked in a running ME2 or ME3 without the owner, when a sequel save or level has to be played by script, when one of the le2-halcyon-run checks must be (re)run, or before handing the owner a sequel headset test. For ME1 use fake-headset-run.
---

# Running ME2 or ME3 unattended (tools/le2-halcyon-run)

The counterpart of `fake-headset-run` for the sequels. Read `tools/le2-halcyon-run/README.md` when something here is not
enough; every script's header says what it checks and its flags. Script the game only: no computer use, no menus.

## 1. The lock: one game run at a time

`%LOCALAPPDATA%\MEVR\game-run.lock` names who runs the game, across every session and agent. `prep.ps1` takes it,
`restore.ps1` releases it. It refuses while `tools/qa-le2`/`qa-cafeteria` hold a `*.lock` or the game slot is held.

```powershell
tools\le2-halcyon-run\run-lock.ps1 -Status
tools\le2-halcyon-run\run-lock.ps1 -Take -Holder <you> -Note <what for>   # only around a run prep doesn't cover (an LE1 run)
tools\le2-halcyon-run\run-lock.ps1 -Release -Holder <you>
tools\le2-halcyon-run\run-lock.ps1 -Extend -Holder <you> [-Minutes 15]   # the run still makes progress: push the cap
```

**The cap** (the owner, 2026-11-29): a stretch may drive the game 30 minutes from its take; `-Extend` pushes the deadline
while a run makes progress, never past an hour from the take. A watchdog ends the run at the deadline, or after 10 minutes
with no world drawn (a stuck load, a blocked game thread): it stops the game and runs the stretch's `restore.ps1`. Plan
for it: stop a step that has not answered after two tries, extend only when a step just answered, and read
`run-lock.ps1 -Status` (or `tools\mevr-status.ps1`) when a command finds the game gone: the watchdog says why it ended it.

Never take a lock someone holds, never delete the file. A game running with no lock held is someone else's (the owner,
another agent): leave it alone and wait. Never `tools/game-slot.ps1` while a stretch is open.

## 2. A stretch: prep, launch, load, restore

`-Holder` is required on every command. Backups happen **once per task** (the first prep); later preps by the same holder
only redeploy. Restore copies changed files back, moves files the runs added aside into the session folder (never deletes),
checks every hash, and only then releases the lock. **Always run it in a `finally`.**

```powershell
$h = '<you>'
try {
    tools\le2-halcyon-run\prep.ps1 -Holder $h [-Tag what] [-Diagnostics] [-CalibrationKey owner] [-BuildDir <dir>]   # default build-trilogy
    #   [-FakeDriver mevrfake -HeadsetProfile psvr2]: our driver, 90 Hz unattended while frames fit the period (research/125)
    #   [-FakeGpuLoadMs 5]: with it, the GPU held at each present as on a wired headset (research/125 7b; live: fake-headset.ps1 -SetGpuLoadMs)
    #   [-HammerheadCockpit]: ME2's Hammerhead from its cockpit. A run reads only its own ASI ini ([Debug] shared = 0): a setting
    #   it needs goes there (prep's switches, or appended within the stretch), never into settings.ini (gotchas/sequel-run-ignores-settings-ini)
    tools\le2-halcyon-run\launch.ps1 -Holder $h            # Steam's -game 2, waits for XR and the mod's settings to settle
    tools\le2-halcyon-run\load.ps1 -Holder $h [-Save <career>\<file>.pcsav]   # default: VR Shepard's Save 4, Freedom's Progress
    # ... checks ...
    tools\le2-halcyon-run\launch.ps1 -Holder $h -Kill      # next run: closes ME2 and starts it again
} finally {
    tools\le2-halcyon-run\finish.ps1 -Holder $h          # -Stop (asked again if it fails), then restore whatever the stop said
}
```

**Never put `launch.ps1 -Stop` and `restore.ps1` as two lines in a finally** (lane BETA3's trap, 2026-11-27): ME2's teardown can
outlast a wait, `-Stop` threw "Owned game did not exit within 15 seconds", and the restore on the next line never ran (the
machine stayed on the fake headset with the run's files in place). `finish.ps1` runs the stop (each `-Stop` now asks the game
three times over a minute, and a second `-Stop` accepts the process the first one left exiting), then the restore whatever
happened, and throws one line naming every failure. A restore still refuses while a game runs; then the session and the lock
stay open and the report says so: run `finish.ps1` again once the game is gone.

If prep failed before opening a session, inspect the lock and backup state instead; never release an unresolved lock or stop
a process the ownership checks reject. `-Stop` then prep again is how a host change (`src/plugin/`) is redeployed.

**ME3: `-Game LE3 -RendererPreview` on every command**, prep, launch, load, `-Stop`, restore, finish, with the same holder (a
mismatch is refused; LE3 without a mode is refused). Preview options are prep-only and recorded: `-PreviewRendererMode 0|2|4`
(default 4), `-PreviewRenderSize 3072x2216`, `-PreviewSharedWindow`, `-PreviewMirrorEvery 1|2|4|8`; restore before another
variant. It needs every game, launcher and SteamVR stopped first. ME3 needs an explicit save or fixture:
`load.ps1 -Holder $h -Game LE3 -RendererPreview -Save <career>\Save_0031.pcsav`. **ME3 in gameplay: `-Fixture citadel-gameplay`**
(2026-11-29, the owner's ask): Shepard on foot in BioP_CitHub after the docking ride, game mode 0. The save lives outside every
career in `%LOCALAPPDATA%\MEVR\beta-fixtures\ME3\citadel-gameplay.pcsav` (game data, never committed; written by `mevr save
990` in the game); `tools/scene-reach-arrivals.json` names it, `load.ps1 -Fixture` copies it into its career's runner slot
Save_0990 and loads it, and restore moves the copy aside. scene-reach and the canaries use it the same way (an arrival like
the LE2 fixtures). A save that lands on a wheel (Save_0090's docking ride) gets a reply by itself (`-WheelPick`, README).
`prep.ps1 -PreviewHdrDisplay 0|-1` puts `[Colour] hdrDisplay` into ME3's protected text: ME3 asks its HDR question at startup,
so a key written after the launch comes too late. (`-DesktopDump`/`-EngineProbe`/
`-EngineRequests` are the separate dump and reflection modes, README "ME3 development dump only".)

## 3. Loads: by script, judged by the drawn world

- `load.ps1` asks the console for `mevr load <career> <save name> <index> <type>` (the engine's own load) and waits for
  gameplay. It never writes a save; the save, the binaries, the mod's ini and the `.modpath` target are hashed before and
  after. A refusal such as `Save or runtime artifact changed during load` means something changed during the load (a rebuild
  of the mod, an appended settings block): not that the save is bad. Don't rebuild while a load runs.
- ME2 accepts a same-map reload when the pawn object changes; ME3 demands world/pawn identities, a transition and the exact
  descriptor. Each attempt writes `load-<stamp>-<id>\receipt.json` in the session folder.
- **The console answers on a loading screen.** After anything that can load (a save, a pick, a travel, `open <map>`):
  `tools\game-watch.ps1 -UntilWorld -TimeoutS 120`. Exit 0 drawn, 2 stuck (evidence in `%LOCALAPPDATA%\MEVR\game-watch\`:
  stop, restore, report), 4 the game went away. `tools\game-watch.ps1 -Watch -AlertsOnly` as a background watcher.

## 4. Driving the game

| Need | How |
|---|---|
| Console, mod verbs | `tools\console.ps1 "cmd" "cmd2"` (development build only) |
| World, pawn, game mode | `mevr state`; the save the game would resume: `mevr savedesc` |
| Walk, face, play a stick plan | `. tools\steer-common.ps1`, then `Steer-Init -Out <dir>`, `Walk-To -X .. -Y ..`, `Steer-Face -Yaw ..`, `Steer-Play '<plan>'`, `Steer-Where` |
| Controllers (none otherwise) | `tools\replay.ps1 -Path <rec> -Loop -Inputs` from `tools/make-walk-recording.py` (`--hands view`, `--stand-eye`), `make-power-recording.py` ... |
| What the eyes show | `tools\snapshot.ps1 -Delay s -Tag x`, then Read the PNGs |
| A class, powers, ranks on any save | skill `qa-combinations` (`tools\qa-combos\run.ps1`) |

A stretch's first replay with tracked hands opens our menu's controller guide, which pauses the game: close it with a
replayed B (`tools/owner-calibration.ps1` `Close-FirstRunMenuLe2`) or your check measures a frozen world. Pass arrays to
`-Phases` in-process (`& .\posture-walk.ps1 -Phases @('crouch','l3')`); through `powershell -File` a comma list is one string.

## 5. The checks (open stretch, a save loaded; results in the stretch's session folder)

- `powers.ps1` - the left-hand power wheel: look, every tile picked and equipped, tap mode, the coach card.
- `biotics.ps1 [-Drone]` - biotics by gesture: every gesture replayed alone, each assigned one cast at a target (ME2: `-Drone`;
  the class from `tools/qa-combos/specs/le2-adept-biotic-gestures.json`). ME3's loaded saves have no hostile: casts unproven there.
  `-Tile Tech`: the Tech tile's motions instead (an Engineer: `tools/qa-combos/specs/le2-engineer-tech.json`; research/88 s. 15).
  ME3 targets: `-Trooper` spawns a Cerberus trooper ahead before each targeted motion (`le3-engineer-tech.json`'s quicksave).
- `cooldowns.ps1 [-Game LE3] [-Drone|-Trooper] [-First g] [-Second g] [-TechArmor]` - individual power cooldowns (research/107):
  two Biotics-tile gestures cast from the console, `mevr cooldowns status` between them (the first cools, the second is ready and
  casts), then `mevr cooldowns off` for vanilla; specs `le2-adept-cooldowns`, `le3-adept-cooldowns`, `le3-sentinel-cooldowns`.
  ME2's defaults are place powers (Shockwave, Singularity): its Throw and Warp need a locked enemy, which a drone isn't for long.
- `melee.ps1` - ME1's melee gesture on ME2 and its reload on an empty magazine; `melee-b.ps1` - B never reaches the game's melee (call trace plus canary).
- `holsters.ps1` - grabs at the shoulder and hip, let-go holsters, the trigger refused with the weapon away (ME3 too).
- `vault.ps1 [-Runs 3] [-Mode tap|go|single]` - the vault fixture at Save 4's spaceport (CoverLink_10).
- `sights.ps1` - the pistol's dot to the aiming eye, the sniper's ADS and scope; `reload.ps1` - the reload by hand.
- `firefight.ps1` - a let-go gun in a fight, cover watch, the barrier; `crouched-cover.ps1` - VR cover from the crouched head (never with `god`).
- `posture-walk.ps1`, `crouch-anchor.ps1` - start steps, crouch, L3, the arm-IK anchor; at the owner's calibration by default.
- `hands.ps1 [-Game LE2|LE3]`, `steps.ps1` - drawn hands and stepping legs while walking (camera traces).
- `place.ps1` - squad placement by the B arc; `leave.ps1` - the top bar's Leave.
- `conversation-world.ps1`, `conversation-exit.ps1`, `scene-action.ps1` - first-person conversations, exits, scene actions.
  Their regression check is `tools\scene-check.ps1 [-Games LE2]` (it preps, takes the lock and restores by itself: not inside an
  open stretch; skill `first-person-scene-audit`, "The loop for a dialogue change").
- `galaxy.ps1` / `galaxy-steps.ps1` - the galaxy map over the CIC's projector; `vfx-dash.ps1` - the Biotic Charge dash.
- `me3-combat.ps1` - ME3's fight fixture: BioP_SPDish by console, god mode, Cerberus troopers (Save 31 first).
- `mission-saves.ps1 -Map BioP_X [-Only n,..]` - ME3: loads the saves `tools/mission-saves.py write` made at a mission's own
  checkpoints and judges each (research/135); the last one is left standing for the next check.
- `atlas-use.ps1` - ME3's Atlas piloted by replayed controllers, from a save beside one (`-BoardOnly`, then
  `atlas-arms.ps1`: its arms on the hands, aim, rocket, swing; `-Look` for pictures); `mounted-gun-use.ps1` - a mounted gun.
- `reaper-laser.ps1 [-Steps aim,letgo,fight] [-Easier off] [-Aim off]` - Rannoch's Reaper: loads its save, checks the laser
  follows the hand and stays in it, then dodges the beams and paints until the fight is won or Shepard dies (research/136).
- `smoke-owner-save.ps1 -Holder <you> [-God] [-Phases ...]` - the owner's Freedom's Progress path, judged at the end.

Judge any run's log: `python tools\session-judge.py --mod <Win64>\Logs\LE2MEVR.log --halcyon %LOCALAPPDATA%\MELE2VR\MELE2VR_Log.txt`.

**A run that played a scene ends by feeding it back to the offline model** (the owner, 2026-12-06): the ledger rerun and
`tools/offline-gap.py` over the run's stance records, a rule the run found landed in the predictor with its test (skill
`first-person-scene-audit`, "The loop for a dialogue change" step 8).

## 6. Hot reload between checks

The deployed `.modpath` points at the build tree, so rebuild only the mod (`MEVR-LE2-mod` / `MEVR-LE3-mod` in `build-trilogy`)
and the game picks it up within a second; host changes need `-Stop`, prep, launch. While the game runs build at idle on half
the cores (CLAUDE.md "Build"): `$env:CL_MPCount=8; cmd /c start "" /b /low /wait cmake --build build-trilogy --config
Release --target MEVR-LE2-mod --parallel 4 -- -nodeReuse:false -p:EnforceProcessCountAcrossBuilds=false`. Not during a load.

## 7. Where things are

- ME2 logs: `<ME2>\Binaries\Win64\Logs\LE2MEVR.log`, `%LOCALAPPDATA%\MELE2VR\MELE2VR_Log.txt`. ME3: `Logs\LE3MEVR.log`
  (or `%LOCALAPPDATA%\MEVR`), the renderer's `%LOCALAPPDATA%\MELEVR\ME3PassiveDxgiProbe.log`.
- Sessions: `%LOCALAPPDATA%\MEVR\sessions\<stamp>-<tag>` (backups, receipts, `launch-candidates.txt`, `mod-settings.txt`,
  `effective-mod.ini`, each check's folder); the open one is `le2-current.json` / `le3-current.json` there.
- Crashes: `%LOCALAPPDATA%\MEVR\crash-breadcrumbs.txt`, `crash-firstchance.txt`.

## 8. Traps

- A launch shows two processes and the first ends (EA's launcher starts suspended); `launch.ps1` adopts over time. Don't kill by hand.
- Load right after `launch.ps1`: it already waited for the mod's first-run settings.
- `-God` hides every hit from VR cover: judge cover from a run without it. ME2's drones kill a walking Shepard in about 13 s.
  The console's own `god` does nothing in the shipped ME2 (no cheat manager): `mevr god on` sets `Controller.bGodMode` (the
  runners' `-God` use it); count hits then by `mevr calltrace <s> takedamage` (`TakeDamage on SFXPawn_Player...`).
- A comma list through `powershell -File` is one string: `smoke-owner-save.ps1` needs `-Command "& ... -Phases @('a','b')"`;
  `lazarus-shuttle.ps1` and `freedom-veetor.ps1` split it themselves.
- Replayed `aim@` shots under `-CalibrationKey owner` go ~58 degrees low (the calibrated gun hangs from the real grip frame, the
  replay writes one pose for grip and aim): `Steer-Shoot` learns the offset when `$script:SteerShotLog` names the mod's log.
  The same holds for the fixed grip (research/126, on by default without a calibration: the barrel 56-70 degrees below the
  grip). A held gun that must point ahead: `make-ads-recording.py ... --grip-pitch <deg>` tips the grip up by that much.
- On LE2 `game/SystemSettings` waits 3 s of gameplay after a load; a `scale set` during a load hung the game.
- A loaded ME3 save has no live encounter; use `me3-combat.ps1` (or qa-combinations' private quicksave) for hostiles.
- An LEBinkProxy install in ME2 is accepted and restored as it was; any other loader is refused.
- Offline self-tests (no game): `tools\le2-halcyon-run\test-session.ps1`, `test-load.ps1`.
