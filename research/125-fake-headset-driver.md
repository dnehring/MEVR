<!-- SPDX-License-Identifier: MIT -->
# 125. Our own fake-headset driver: a test bed that holds 90 Hz with nobody at the desk (plan, 2026-12-07)

Status: **built (steps 1-7), gate A passed, gate B passed within the period and failed past it; gate C run: not
reproduced at a true 90 Hz**, with the mod's head or with the head through SteamVR (section 7). **Late frames:** no
driver can let a late frame run free in driver direct mode; **5 ms of extra GPU work at each present reproduces about half
of the PS VR2's signature** (unready occlusion reads, draws, render work; section 7 "Late frames").
Asked for by the owner on 2026-12-07 after the 31 fps run of research/124 ("31 frames a second is nowhere close to
sufficient ... we need a better system of testing this"). Written so another session can build it from this page.

## 1. Why the present fake headset cannot answer timing questions

SteamVR's compositor has three ways to reach a headset. Its own log (`<Steam>\logs\vrcompositor*.txt`) names the one in
use at every start; all three were seen on this PC on 2026-12-06:

| mode (the log's words) | who | where the vsync comes from | xrWaitFrame in our probe |
|---|---|---|---|
| `Headset display is on desktop` (+ `Forcing debug mode for null driver`) | the null driver (today's fake headset) | a desktop window, so Windows' desktop compositor and the monitor | blocks (27 ms a frame at 31 fps) |
| `Headset is using direct mode` (+ `Creating nvapi display ... 4000 2040 ... 90`) | PS VR2 (22:46); a Bigscreen Beyond and an Index are the same class | the headset's real panel, through the GPU driver | returns at once (0.02 ms) |
| `Headset is using driver direct mode` | Quest 3 through SteamVR (23:23, 23:33, 23:38: Steam Link's or Virtual Desktop's driver) | the driver itself | returns at once (0.02 ms) |

- The null driver is the only one that goes through the desktop. That fits its fault: with nobody at the machine it runs
  at 31 fps (once 9), the GPU a third busy and stuck at its idle clock (gotchas/fake-headset-thirty-fps-gpu-idle-clock).
  The exact trigger was never found (monitor asleep, idle session); step 2 below measures it.
- It is also the only one whose xrWaitFrame blocks. research/124's mechanism needs the opposite: a runtime that never
  holds the render thread. So even at 90 fps the null driver could not show it.
- **A driver of ours can be the third mode**: `IVRDriverDirectModeComponent` (OpenVR driver API). SteamVR hands every
  finished frame to the driver, and the driver says when the vsync was. A timer gives 90 Hz whatever the monitor does.
- **What it cannot be**: the second mode. That needs a physical display the GPU driver exposes as a headset. Ours is one
  step from the PS VR2 and the Beyond: the same OpenXR runtime, the same compositor process and the same app-facing
  timing (the Quest-through-SteamVR capture has the PS VR2's 0.02 ms), but SteamVR's last pass (distortion, the present
  to the panel) is the driver's. Gates B and C below say whether that step matters; do not assume it doesn't.

## 2. What gets built

| piece | where | what |
|---|---|---|
| the driver | `tools/fake-headset-driver/` -> `driver_mevrfake.dll`, CMake target `mevr-fake-headset-driver` (next to `mevr-swapchain-probe`, CMakeLists.txt about line 2528; dev trees only, never packaged) | SteamVR driver `mevrfake`: one headset, driver direct mode, vsync from a timer, a headset profile |
| the pace probe | `tools/pace-probe/Main.cpp` -> `mevr-pace-probe.exe` (pattern: `tools/swapchain-probe/Main.cpp`) | a small OpenXR app with a set CPU and GPU load per frame; times xrWaitFrame, xrEndFrame and the frame interval. Tests the driver with **no game** |
| profiles | `tools/fake-headset-driver/profiles/<name>.json`, `tools/headset-profile.py` | per headset: eye size, eye FOVs, IPD, Hz, panel size, name strings |
| switches | `tools/fake-headset.ps1 -Driver mevrfake -Profile psvr2`, passed through by `le2-halcyon-run/prep.ps1` and `fake-headset-session.ps1` | registers the driver, forces it, undoes it at `-Off` |

Licences: OpenVR's headers are BSD-3-Clause (already vendored: `third_party/openvr/openvr.h`, tag v2.5.1). Add
`headers/openvr_driver.h` from the same tag beside it, its SHA-256 in that README, one line in NOTICE.md. Our files are
MIT. Pattern references, both readable and compatible: Valve's `samples/drivers` (BSD-3) and ALVR's server driver (MIT,
its `OvrDirectModeComponent`, the best-known driver-direct-mode implementation with a timer vsync). Add both repositories
to `tools/fetch-references.ps1`. If code is copied from ALVR, the file keeps its notice and NOTICE.md lists it.

The head and hands stay as they are: the mod's replay (`tools/replay.ps1 -Loop -Fovs -Inputs`) overrides poses and eye
FOVs inside the game, so the driver reports a still head and no controllers, like the null driver.

## 3. The steps

Each step ends in a check. SteamVR is restarted in steps 2 to 6 and 8: take the run lock for exactly those minutes
(`run-lock.ps1 -Take -Holder <you> -Note fake-driver`, release right after), no game involved until step 8.

1. **References and the header (20 min).** Fetch the two repositories into `reference/`. Vendor `openvr_driver.h` v2.5.1.
   Read the sample's `HmdDriverFactory` / provider / device and ALVR's direct-mode component for the call order.
   Check: the header names `IVRDriverDirectModeComponent_009` and `IVRDisplayComponent_003` (what SteamVR's own drivers
   report in `vrserver.txt` today; the copy in `reference/REFramework` is the older `_007`).
2. **The pace probe, and the null driver's baseline (1 h).** Loop: xrWaitFrame, xrBeginFrame, `--cpu-ms` of spinning,
   `--gpu-ms` of fill passes into both eye swapchains (sized as the runtime recommends), xrEndFrame. Output: a CSV row a
   frame, a JSON summary (interval median/p90/p99, share over 1.5 periods, xrWaitFrame and xrEndFrame wall, the period
   handed out), one `RESULT` line. Beside it: idle seconds (`GetLastInputInfo`) and `nvidia-smi` clock and P-state.
   Then, with `fake-headset.ps1 -On` (null driver) and the desk idle: 2 minutes as found, 2 minutes after switching the
   monitor off by script (`SC_MONITORPOWER`), 2 minutes after waking it.
   Check: the probe shows the known 31 fps state and which of the three it follows. This is the "before", and the
   reproducer gate A must beat. If the null driver holds 90 in all three, stop and say so: the trigger is something else
   and gate A's condition has to be found first (45 min, then report).
3. **The driver's skeleton (1.5 h).** `HmdDriverFactory`; an `IServerTrackedDeviceProvider`; one HMD device
   (`ITrackedDeviceServerDriver`) whose `Activate` sets the profile's properties (`Prop_DisplayFrequency_Float`,
   `Prop_UserIpdMeters_Float`, `Prop_SecondsFromVsyncToPhotons_Float`, `Prop_IsOnDesktop_Bool = false`, the model and
   manufacturer strings, `Prop_CurrentUniverseId_Uint64`) and calls `SetDisplayEyeToHead`; an `IVRDisplayComponent`
   (`IsDisplayOnDesktop` false, `GetRecommendedRenderTargetSize` and `GetProjectionRaw` from the profile: tangents of the
   eye FOVs, no distortion); a still pose. Files: `driver.vrdrivermanifest`, `resources/settings/default.vrsettings`
   (section `driver_mevrfake`: `profile`, `hz`). Register: `vrpathreg.exe adddriver <folder>` (`<SteamVR>\bin\win64`).
   Check in the logs: `driver mevrfake implements interfaces ...`, `Active HMD set to mevrfake...`,
   `HMD driver recommended: 3400x3468 90.0Hz` for the PS VR2 profile.
4. **Direct mode and the vsync (2 h).** The direct-mode component with its own D3D11 device on the game's adapter:
   `CreateSwapTextureSet` (three shared textures a set, per process), `GetNextSwapTextureSetIndex`, `SubmitLayer`,
   `Present` (takes the frame; optional copy of both eyes into a panel-sized texture, so SteamVR's missing final pass
   still costs GPU time: `compositeCost = copy|none`), `PostPresent` (blocks to the next tick of `VsyncClock`, then
   `VRServerDriverHost()->VsyncEvent(0)`), `GetFrameTiming`. `VsyncClock` is pure (start time, period, frame number ->
   next vsync; a late frame skips whole periods) and unit-tested in `tests/Main.cpp`, as is the profile reader. The wait:
   a high-resolution waitable timer plus a spin for the last 0.3 ms; the thread opts out of Windows' power throttling
   (`SetProcessInformation(ProcessPowerThrottling)`, both bits off), as vrcompositor does for itself.
   Log `%LOCALAPPDATA%\MEVR\fake-headset\driver.log`: every 10 s the presents, vsyncs without a new frame, and the
   vsync timer's error (median, p99).
   Check: `vrcompositor.txt` says `Headset is using driver direct mode`; the pace probe at a light load runs.
   [verify at this step, from ALVR and the header: the sync texture's handling in `Present`, and whether
   `Prop_DriverDirectModeSendsVsyncEvents_Bool` must be set.]
5. **Gate A: 90 Hz with nobody there (30 min of machine time).** Desk idle at least 30 minutes, monitor asleep (the
   state step 2 found). Pace probe 5 minutes at 3 ms of GPU load, 5 minutes at 8 ms.
   Pass: interval median 11.11 ms +/- 0.05, p99 at most 12.0, at most 0.5% of frames over 1.5 periods, the driver's timer
   error p99 at most 0.3 ms, and the GPU out of P3 under the 8 ms load.
   Fail: read which side is late (the driver's timer, or SteamVR not calling `Present`), check Windows' throttling of
   vrserver, vrcompositor and the probe (EcoQoS), 45 minutes at most, then park with the numbers. Do not go on to a game
   run on a test bed that failed this gate.
6. **Gate B: does a game see what a real headset gives (30 min).** Pace probe at 4, 9 and 12 ms of work, against the real
   captures of 2026-12-06 (`%LOCALAPPDATA%\MEVR\perf\2026-12-06_23-07-38-psvr2-owner-probe.json`,
   `...23-40-15-quest-steamvr-profre-probe.json`, research/123 and 124's tables):

   | | PS VR2 (real) | Quest 3 via SteamVR (real) | pass |
   |---|---|---|---|
   | xrWaitFrame, wall | 0.02 ms | 0.02 ms | at most 0.1 ms |
   | period handed out | 11.11 ms | 11.11 ms | 11.11 ms |
   | a frame of 12 ms of work | 12.12 ms a frame (82.5 fps, not locked to 45) | - | 12.0-12.3 ms |

   If xrWaitFrame blocks here, the driver is not yet the mode it claims: try the vsync-event property and the debug-mode
   property, read what Steam Link's driver sets (`vrserver.txt` lists properties per driver), 45 minutes, then report.
7. **The switches and the docs (1 h).** `fake-headset.ps1`: `-Driver null|mevrfake` (default `null` until gates A and B
   pass, then `mevrfake`), `-Profile <name>`, `-Hz`; `forcedDriver = mevrfake`; the `driver_mevrfake` keys and the
   registration in `undo.json`; a chaperone universe for our universe id, as the null driver's today; `-Off` runs
   `vrpathreg removedriver`. `prep.ps1 -HeadsetProfile`, `fake-headset-session.ps1` the same. Self-test on a fake Steam
   tree (the script already takes `-SteamRoot` and `-BackupDirectory`). Update the skills `fake-headset-run`,
   `sequel-run`, `perf-measurement` (step 7 there: the 31 fps warning becomes the null driver's only), the gotcha (its
   "Fix in place"), and add a `tools/fake-headset-driver/README.md`.
8. **Gate C: the game, and the question of research/124 (one stretch, 30 min cap).** ME2, current main, `prep.ps1
   -HeadsetProfile psvr2`, Save 4, the three recordings of 2026-12-07 (`psvr2-turn-in-place`, `psvr2-head-only`,
   `psvr2-stick-run-look`), 2 rounds of a 20 s probe each, `earlyFrameWait` auto, `nvidia-smi` beside it. First confirm
   in the probe that the run is at 90 Hz and xrWaitFrame returns at once; a run that isn't is not read.

   | | PS VR2 (real) | fake at 31 fps (2026-12-07) | "reproduced" means |
   |---|---|---|---|
   | first eye's draws, median / p90 | 4149 / 4483 | 789-1476 / 1583-1735 | median at least 3000 |
   | draws a frame, median | 8119 | - | at least 6000 |
   | render thread's work | 11.50 ms | - | at least 10 ms |
   | copies and quads | 5.34 ms | 0.24-0.26 | reported, no threshold |

   - Reproduced: the wired-headset fault now has an offline reproducer. The candidates of research/124 (the GPU hold
     before the early wait, the others it lists) get same-pose A/Bs at 90 Hz with no headset; a new default still needs
     the owner's yes.
   - Not reproduced, gates A and B passed: the cause is in what only SteamVR's own direct mode has. Then, in this order:
     the hidden-area mesh (the PS VR2 reports 22.56% hidden, the null driver 0%; `CVRHiddenAreaHelpers` in the driver
     API), the driver feeding the head pose from the recording (the compositor's pose path), and last a real PS VR2
     minute. The driver stays the 90 Hz test bed for every other performance lane either way.
9. **Profiles (30 min, after gate B).** `tools/headset-profile.py --logs <folder with vrserver.txt and vrcompositor.txt>
   [--recording x.mevrrec]` writes a profile: eye size and Hz from `HMD driver recommended`, panel size from `Creating
   nvapi display`, the IPD and the FOVs from a recording's eyes.
   - `psvr2`: 3400x3468 an eye, 90 Hz, panel 4000x2040, IPD 59 mm, eyes 61.5/43.4 out/in and 53 up/down (this PC's logs
     and `recordings\fxr-psvr2-still-level.mevrrec`).
   - `quest3-steamvr`: 2688x2880, 90 Hz (the 23:23 log).
   - `beyond`: from the second PC's two log files when the owner can copy them; until then from the published panel
     (2560x2560 an eye) and marked provisional in the file.
   - The name strings decide what the mod's `auto` frame wait picks (`colour::StreamedHeadset`, `plugin/QuestPacing.cpp`
     about line 339): a profile must make the mod classify it as the real headset is classified. Check the log line
     `quest pacing:` at launch against a real session's.

## 4. Time and what it needs

- About 7 hours of a session's work plus one 30-minute game stretch. Steps 1 to 4 need no game and no lock except the
  minutes SteamVR restarts; step 2's baseline can run today.
- Nothing from the owner at the desk. Useful when convenient: `vrserver.txt` and `vrcompositor.txt` from the second PC
  (`<Steam>\logs`) for the Beyond profile.
- Stop rules: 45 minutes on a failed gate, then park with the numbers (session ledger). No game run before gates A and B
  pass.

## 5. Risks

| risk | how it shows | what then |
|---|---|---|
| the 31 fps is not the desktop path (Windows throttles the processes, or the GPU, when the display sleeps) | gate A fails with the driver's timer on time | step 5's fail branch; the fix would be in the run scripts (power requests, QoS), and helps the null driver too |
| driver direct mode's app-facing timing differs from SteamVR's own direct mode | gate B passes on xrWaitFrame but gate C doesn't reproduce | step 8's second branch; say plainly that the wired class is still unproven offline |
| SteamVR refuses or half-loads an unsigned third-party driver | step 3's log lines missing | SteamVR loads registered external drivers by design (ALVR, Virtual Desktop); read `vrserver.txt` for the reason |
| a SteamVR update changes the interface versions | `implements interfaces` line changes | old versions stay supported for existing drivers; re-vendor the header when needed |
| the fake driver left registered breaks the owner's real headset | SteamVR starts with no headset | `-Off` removes the registration and the forced driver; `fake-headset.ps1 -Status` prints both; the run lock's watchdog already calls the restore |

## 7. Results (2026-12-07)

Every run: `mevr-pace-probe` (`--cpu-ms`, `--gpu-ms`, `--seconds`), the run lock held for the minutes SteamVR ran, no game.
Data in `%LOCALAPPDATA%\MEVR\pace-probe\<stamp>-<tag>\` (frames CSV, summary JSON, the driver's and SteamVR's logs,
`nvidia-smi` beside it); never committed.

**The probe's own lesson.** Its first GPU load (one long pixel-shader draw an eye, not flushed) stalled SteamVR on every
driver for seconds, and its load controller compounded stale timestamp readings up to 388,711 iterations. The first null
baseline was the probe's fault. Fixed before any number below: 48 scissored strips an eye, `Flush` before xrEndFrame, the
controller scaled from the measured frame's own count (a step of 0.9-1.1, at most 50,000), the D3D11 device-removed reason
in the result line. A load generator for a compositor must submit in small pieces, as a game does.

**Step 2, the null driver (the "before")**, desk idle 13-16 minutes (`20261207-114955-null-fixedprobe`): 29.4 fps, interval
median 34.0 ms (p99 35.5), 100% of frames over 1.5 periods, **xrWaitFrame 30.5 ms**, xrEndFrame 0.26 ms. The same with the
monitor switched off by script and at 8 ms of GPU load. So the 31 fps state needs no game and no particular monitor state
in this run: the desk idle is enough (the gotcha's trigger stays "nobody at the machine").

**Steps 3-4, the driver.** `vrcompositor.txt`: `Headset is using driver direct mode`, `HMD driver recommended: 3400x3468
90.0Hz`; the probe's system name `SteamVR/OpenXR : playstation_vr2` (so the mod classifies it as the real PS VR2). The
sync texture: opened per present, keyed mutex `AcquireSync(0, 10)` / `ReleaseSync(0)`, as ALVR does. Vsync events are not
needed (`vsyncEvents` false: SteamVR times its vsync from PostPresent's return); with them on nothing changed.

**Gate A: passed** (monitor off, desk idle 17-27 minutes, `20261207-115341-gateA`):

| load | frames | interval median / p99 | over 1.5 periods | driver timer error p99 | GPU clock |
|---|---|---|---|---|---|
| 3 ms GPU, 300 s | 26,997 | 11.10 / 11.52 ms | 0.0% | 0.001 ms | P0 193, P3 114, P5 5 samples, mean 1873 MHz |
| 8 ms GPU, 300 s | 27,000 | 11.11 / 11.50 ms | 0.0% | 0.000 ms | P0 every sample, mean 2775 MHz |

**Gate B: passed within the period, failed past it** (`20261207-120438-gateB`, 60 s each, 4 ms of GPU):

| CPU work a frame | interval median (fps) | xrWaitFrame | xrEndFrame | period handed out |
|---|---|---|---|---|
| 4 ms | 11.11 ms (90.0) | 0.02 ms | 6.89 ms | 11.11 ms |
| 9 ms | 11.10 ms (90.1) | 0.02 ms | 1.90 ms | 11.11 ms |
| 11.5 ms | **22.22 ms (45.0)** | 0.02 ms | 10.53 ms | 22.22 ms |
| 12 ms | **22.22 ms (45.0)** | 0.02 ms | 10.02 ms | 22.22 ms |
| real PS VR2, 11.5 ms of work (2026-12-06) | 12.12 ms (82.5) | 0.02 ms | 0.27 ms | 11.11 ms |

- xrWaitFrame returns at once and the period is 11.11 ms, as on the real headsets: the first two rows of the gate pass.
- A frame over the period does not run free as on the PS VR2: SteamVR holds the app in **xrEndFrame** until the next
  compositor slot and hands out a 22.22 ms period. Its log: about half the presents `Timed out` (no new frame), `0
  reprojected`. In driver direct mode SteamVR does no reprojection, so a late frame waits for the next slot. The real
  PS VR2 and the Beyond use SteamVR's own direct mode, whose asynchronous reprojection releases the app at once (0.27 ms)
  and lets it run at its own rate (82.5 fps there, 60 fps on the Beyond).
- Tried, no change: the driver's vsync events (`fake-headset.ps1 -VsyncEvents`; 45.0 fps at 11.5 ms). Motion smoothing is
  off in this PC's SteamVR settings. A Quest through SteamVR (also driver direct mode) waited in xrEndFrame the same way
  in its real capture (2.07 ms at 7.43 ms of work), so the fake is a faithful driver-direct headset.

So this driver is the 90 Hz test bed for frames that fit the period. A question about how a late frame is paced cannot
be read from it.

**Gate C: not reproduced at a true 90 Hz** (main a352f1ea's build-trilogy, `prep.ps1 -FakeDriver mevrfake -HeadsetProfile
psvr2`, Save 4 at Freedom's Progress, MELE2VR.ini 3400x1912, the frame wait auto, the three recordings of research/124
replayed with their eye FOVs, 2 rounds of a 20 s `perf-probe.ps1` each; the run folder
`perf-regress\runs\20261207-134052-LE2-gatec-mevrfake`, probes `perf\2026-12-07_13-4*-gatec-*`). Every probe: 90.0 fps,
xrWaitFrame 0.02 ms, the same render levers as the PS VR2 session (sharePass 0, keepBoundShaderStates 1, minScreenRadiusPx
4, umbraEyeMatrix 1, umbraQueryWait 1). The frames fit the period, so the driver's late-frame limit never came into play.

| motion | first eye's draws, median / p90 | whole frame | render thread's work | copies and quads | GPU behind at the 1st eye |
|---|---|---|---|---|---|
| head turn in place | 693 / 1536, 695 / 1539 | 1930, 1891 | 3.84, 3.60 ms | 0.12 ms | 1.25, 1.23 ms |
| the head alone | 1399 / 1639, 1218 / 1602 | 2880, 2467 | 4.80, 4.31 | 0.13 | 1.09, 1.18 |
| stick run, looking around | 1134 / 1615, 1046 / 1367 | 2426, 2191 | 4.32, 4.06 | 0.13 | 1.40, 1.49 |
| **real PS VR2** (2026-12-06) | **4149 / 4483** | **8119** | **11.50** | **5.34** | 2.51 |

- At 90 Hz with xrWaitFrame returning at once, culling worked as on the Quest. The PS VR2's pinned first eye and its 8,119
  draws did not come back. So the runtime's timing, as an app sees it, is not the cause either. Together with research/124's
  closer run (the eyes, the size, the IPD and a moving player ruled out), the cause is in what only the real PS VR2 session
  had.
- The 5.34 ms of "copies and quads" did not come back either (0.12 ms here at the same picture size).
- Left, in research/124's order: the hidden-area mesh (the PS VR2 reports 22.56% hidden, this driver none), the head pose
  through the compositor's pose path (the driver reports a still head, and the replay moves the view inside the game), and
  a minute of the real PS VR2 with a 20 s probe and its `LE2MEVR.log` lever lines read before the next launch.

**The head through SteamVR (the owner's question, 2026-12-07: "was it simulated head turning or the right stick?").**
Gate C's head was the mod's: its replay put the recorded eye poses into the game's xrLocateViews, while SteamVR saw a still
headset. Anything asking SteamVR for the head another way (its prediction, the compositor, a located space) saw no motion.
So the driver now plays a recording's head itself:
- `tools/fake-headset-head.ps1 -Path <file.mevrrec> [-Once]` / `-Stop` writes `%LOCALAPPDATA%\MEVR\fake-headset\head.request`;
  the driver's head thread takes it within 250 ms and sends the head's pose to SteamVR about 350 times a second, with
  linear and angular velocities so SteamVR's prediction works as with a real head. The pure part is
  `fake_headset::ReadHeadTrack` / `SampleHead` (core/vr/FakeHeadset, tested against the recording format's own encoder).
  A loop's period is the recording's length plus one frame step, so a full turn wraps without a jump; a loop whose ends are
  apart gets no velocity across the seam.
- `tools/replay.ps1 ... -NoHead` (`head=0` in replay.request, plugin/TestLoop) replays only the controllers and, with
  `-Inputs`, the sticks and buttons; the runtime's head and floor stay live. The profile's eye FOVs are the recordings'
  (61.5/43.4/53/53), so `-Fovs` is not needed.
- Checked with no game (`20261207-140254-head-check*`): the pace probe, a plain OpenXR app, saw the head yaw sweep from -180 to
  +180 degrees through SteamVR at 90.0 fps; after the seam fix every frame's step was the expected 0.40 degrees (0 of 2,250
  off).

**Gate C again, the head through SteamVR** (`perf-regress\runs\20261207-141006-LE2-gatec-head`, probes
`perf\2026-12-07_14-1*-gatech-*`; otherwise as above). Every probe 90.0 fps, xrWaitFrame 0.02 ms; the game's own head poses
in the snapshots moved (a 33 degree turn, 30 cm of sway, 59 mm between the eyes) with nothing substituted.

| motion | first eye's draws, median / p90 | whole frame | render thread's work | copies and quads |
|---|---|---|---|---|
| head turn in place | 692 / 1538, 695 / 1539 | 1922, 1923 | 3.71, 3.75 ms | 0.13 ms |
| the head alone | 1396 / 1637, 1216 / 1598 | 2891, 2465 | 4.77, 4.33 | 0.13 |
| stick run (left stick, right-stick turns), looking around | 1108 / 1602, 1013 / 1338 | 2379, 2138 | 4.25, 4.00 | 0.13 |
| real PS VR2 | 4149 / 4483 | 8119 | 11.50 | 5.34 |

- The same numbers as with the mod's head, within a round's spread. SteamVR's pose path is ruled out.
- The hidden-area mesh is ruled out by reading: nothing in the mod or the renderers asks for it (no `XR_KHR_visibility_mask`
  or hidden-area call in `src/`), so it cannot change the game's draws.
- What is left is only what the real session had and this run did not: SteamVR's own direct mode (its last pass and its
  swapchains, which may be what the 5.34 ms of copies and quads is), the build installed that night (main has moved since),
  and where the owner ran (this run stays within about 15 m of the landing). A minute of the PS VR2 at the landing area with a
  20 s probe and the lever lines read after still settles it; `tools/record.ps1` during that minute would let this test bed
  replay the exact motion afterwards, now through SteamVR.

**Late frames (the owner's go, 2026-12-07: "Build option 1").** The idea under test, unverified: on a headset that lets a
late app run free (the PS VR2, the Beyond), one late frame lets the CPU start the next while the GPU is still behind, the
occlusion results are not ready, everything they would hide is drawn, and the next frame is late too; driver direct mode's
hold (a late frame waits a whole slot) would give the GPU its lead back each time and hide the runaway. So the driver
gained what a test of that needs:
- `latePolicy` (`fake-headset.ps1 -LatePolicy hold|adaptive|free`; the pure part `fake_headset::PanelPacer`, unit-tested):
  `hold` the fixed grid as before; `adaptive` a variable refresh (a late present scans out at once, the next refresh a
  period after it); `free` adaptive plus a repeated frame let through at once. `reportAsync` (GetFrameTiming claims
  `VRCompositor_ReprojectionAsync`), `appThrottling` (`Prop_Hmd_SupportsAppThrottling_Bool`).
- `gpuLoadMs` (`-GpuLoadMs`, live with `fake-headset.ps1 -SetGpuLoadMs <ms>` through `gpuload.request`): extra GPU work at
  each present, copies between two panel-sized textures, as many as timestamp queries say the target needs. It stands in
  for a real compositor's last pass (the PS VR2's 5.34 ms of "copies and quads"; section 7b: the compositor costs 0.6 ms, so
  the load stands for the runtime's GPU hold instead). Checked: 5.00 ms measured of 5 wanted
  (143 copies a present), the pace probe still at 90.0 fps with 4 ms of its own GPU work (`20261207-185432-gpuload5`).

**Gate B with the late policies: no policy changes anything** (`pace-probe\20261207-1842*-late-*`, `-1850*-late-*`; the
probe at 11.5 and 12 ms of CPU work, 4 ms of GPU):

| driver | 4 ms of work | 11.5 ms | 12 ms |
|---|---|---|---|
| hold | 90.0 fps | 45.0 fps, xrEndFrame 10.51 ms | 45.0 |
| adaptive | 90.0 | 45.0, 10.53 ms | 45.0 |
| free | 90.0 | 45.0, 10.52 ms | 45.0 |
| free + reportAsync / + appThrottling / both | - | 45.0, 10.52 ms each | - |

- The policies never had anything to act on: SteamVR's compositor presented to the driver 900 times in 10 s, every one on
  time, never the same texture twice, while the app ran at 45 fps. In driver direct mode the compositor copies the app's
  latest frame into a fresh texture at every vsync; the late app frame never reaches the driver late.
- The hold is SteamVR's own: its log counts every second slot `Timed out` with `0 reprojected`, and the flags it passes to
  GetFrameTiming carry `VRCompositor_ReprojectionMotion_AppThrottled` (0x400) on every present. Its throttle (Throttling_t)
  stayed 0, and claiming async reprojection or app throttling changed nothing.
- So no driver in driver direct mode can let a late frame run free on SteamVR 2.19.6: the asynchronous compositor that
  does it on the PS VR2 exists only in SteamVR's own direct mode. The late-frame half of the runaway idea cannot be tested
  on this test bed; the options stay in the driver as the record of what was tried.

**ME2 with the GPU load: about half the signature comes back** (`perf-regress\runs\20261207-185614-LE2-gpuload`, probes
`perf\2026-12-07_18-5*-gpuload-*`; worktree build-trilogy as gate C, prep `-FakeDriver mevrfake -HeadsetProfile psvr2`
with the hold, Save 4 at Freedom's Progress, 3400x1912, the stick run looking around with the head through SteamVR; one
launch, the load changed live between 20 s rounds; the PS VR2 session's levers: sharePass 0, umbraQueryWait 1):

| driver's GPU load | interval | first eye's draws, median / p90 | whole frame, median / p90 | render thread's work | GPU behind at the 1st eye, median / p90 | 2nd eye's unready Umbra reads, 10 s |
|---|---|---|---|---|---|---|
| 0 ms (round 1) | 11.16 ms | 1142 / 1643 | 2393 / 3382 | 6.76 ms | 1.66 / 2.49 | 29, 5 |
| 5 ms (round 2) | 11.21 | 1788 / 3533 | 3796 / 7091 | 8.15 | 2.53 / 4.95 | 4585, 3536 |
| 0 ms (round 3) | 11.11 | 1175 / 1592 | 2391 / 3234 | 4.46 | 1.44 / 1.66 | 44 |
| 5 ms (round 4) | 11.16 | 1880 / 3700 | 4042 / 7120 | 7.86 | 2.80 / 5.05 | 3952, 5502 |
| 8 ms (round 5) | 22.05 (45 fps) | 2002 / 4198 | 4585 / 8440 | 11.30 | 8.27 / 15.54 | 6976, 11699 |
| **real PS VR2** (2026-12-06) | 12.12 | **4149 / 4483** | **8119** | **11.50** | 2.51 / 5.64 | (log lost) |

- The mechanism of research/94 §1 shows: the extra GPU work at each vsync puts the GPU 1 ms further behind the CPU, the
  second eye's occlusion reads find no result (30-50 in 10 s without the load, 3,500-5,500 with it), what they would hide is
  drawn (whole frame +60%, p90 doubled) and the render thread's work rises 1.7-3.4 ms. Both 5 ms rounds agree, both 0 ms
  rounds agree on the draws and the reads (the render work's spread between the two 0 ms rounds is 2.3 ms: scene drift).
- With 5 ms of load the GPU sits as far behind as the PS VR2's did (2.53-2.80 ms median, p90 about 5 ms, against 2.51 / 5.64),
  but the first eye draws 1,800-1,900, not 4,149: about half way. At 8 ms the frame goes late and the driver's hold drops it
  to 45 fps, where the PS VR2 would run free; that state can't be followed on this test bed (above).
- The load does not show in the game's own "copies and quads" span (0.11-0.13 ms), nor in its GPU frame span: so work in
  another process on the GPU is not what the PS VR2's 5.34 ms in that span was. Whether SteamVR's own compositor does about
  5 ms of GPU work a vsync on the PS VR2 is not known [verify]; fpsVR's or SteamVR's frame timing on the real headset
  (compositor GPU ms) would say.
- So the fake headset with `-GpuLoadMs 5` is now a partial reproducer of the wired signature: a fix aimed at unready
  occlusion reads (research/124's GPU hold before the early wait, `umbraQueryWait`, `ue3QueryWait`) can be A/B'd against it
  with the load on, alternating live (`fake-headset.ps1 -SetGpuLoadMs`). A new default still needs the owner's yes, and a
  real PS VR2 minute still decides it.

## 7b. The real PS VR2 (2026-12-08, the owner's headset up, nobody wearing it)

The same tests on SteamVR's own direct mode (`Headset is using direct mode`, `HMD driver recommended: 3400x3468 90.0Hz
HiddenArea(22.56%)`). The game: the installed build 0.5.2+e20ff8c9, the build of the 2026-12-06 capture, `prep.ps1
-RealHeadset` (nothing deployed, the owner's settings), Save 4 at Freedom's Progress, the stick run looking around (`-Inputs`)
and the turn in place replayed with the mod's head, 2 rounds of a 20 s probe each. Run folders `perf-regress\runs\
20261208-113601-LE2-psvr2-real` (probe + ME2 at the owner's ini size) and `20261208-114446-LE2-psvr2-real-1912`; probes
`perf\2026-12-08_11-*-psvr2real*`. This players' build writes no 10 s lever lines, so the unready Umbra reads are not counted.

**The probe, no game:**

| CPU work a frame (4 ms GPU) | interval median (fps) | xrWaitFrame | xrEndFrame | SteamVR: reprojected of presents |
|---|---|---|---|---|
| 4 ms | 11.12 ms (89.9) | 6.74 ms | 0.22 ms | - |
| 11.5 ms | **11.89 ms (84.1)** | 0.01 | 0.21 | 313 of 3,148 |
| 12 ms | **12.39 ms (80.7)** | 0.01 | 0.22 | 472 of 3,149 |

- A late frame runs free with asynchronous reprojection, as the 2026-12-06 capture said and as driver direct mode cannot
  (section 7: 45.0 fps there). Confirmed.
- **SteamVR's compositor costs 0.60-0.67 ms of GPU a frame** on the PS VR2 (`Compositor Time........CPU: 0.40-0.58ms / GPU:
  0.60-0.67ms`, every app tonight). So `-GpuLoadMs 5` does not stand for the compositor's own work.

**ME2, the same place, build and headset as 2026-12-06:**

| run | picture | interval | first eye's draws, median / p90 | whole frame, median / p90 | render thread's work | GPU behind at the 1st eye | copies and quads | GPU held after xrEndFrame |
|---|---|---|---|---|---|---|---|---|
| stick run r1, r2 | 5232x2944 (the owner's ini tonight) | 11.13, 11.13 | 1874 / 3928, 1506 / 3271 | 4393 / 7678, 3420 / 6467 | 9.05, 7.98 | 5.52, 6.21 | 0.33 | 4.65, 4.79 |
| turn r1, r2 | 5232x2944 | 11.13, 11.13 | 885 / 4115, 886 / 4039 | 2504 / 8016, 2499 / 7975 | 7.05, 7.08 | 5.94, 6.34 | 0.32 | 4.99, 4.99 |
| stick run r1, r2 | **3400x1912** (2026-12-06's) | 11.12, 11.13 | 1848 / 3863, 1426 / 3316 | 4428 / 7489, 3266 / 6514 | 8.53, 7.82 | 4.43, 4.53 | 0.16 | 7.66, 7.91 |
| turn r1, r2 | 3400x1912 | 11.13, 11.13 | 880 / 4224, 880 / 4215 | 2476 / 8160, 2470 / 8180 | 7.31, 7.21 | 4.52, 4.63 | 0.15 | 8.17, 8.18 |
| fake, `-GpuLoadMs 5`, stick run (section 7) | 3400x1912 | 11.21, 11.16 | 1788 / 3533, 1880 / 3700 | 3796 / 7091, 4042 / 7120 | 8.15, 7.86 | 2.53, 2.80 | 0.11-0.13 | - |
| fake, no load, stick run (section 7) | 3400x1912 | 11.16, 11.11 | 1142 / 1643, 1175 / 1592 | 2393 / 3382, 2391 / 3234 | 6.76, 4.46 | 1.66, 1.44 | 0.11-0.13 | - |
| **real PS VR2, the owner playing** (2026-12-06) | 3400x1912 | **12.12** | **4149 / 4483** | **8119 / 8808** | **11.50** | 2.51 | **5.34** | 0.12 |

- **Tonight the PS VR2 held 90 fps** at both sizes, with the render thread at 7-9 ms. The 2026-12-06 state (the first eye
  pinned at 4,149 with a p90 only 8% above it, 82.5 fps, 5.34 ms of copies and quads) did not come back with the same build,
  picture size, headset, place and save. The picture size changes little (the larger one costs the GPU 3 ms more and the
  draws nothing).
- **The real headset holds the GPU after every xrEndFrame** (4.7-5.0 ms at the larger size, 7.7-8.2 ms at the smaller: the GPU
  waits for SteamVR's frame sync, then starts the next frame late), so its GPU runs 4.4-6.3 ms behind the CPU at the first
  eye, more than the fake with its 5 ms load (2.5-2.8). The second eye's occlusion reads then find no result more often,
  and the draws run between the fake's two rows: **the fake with `-GpuLoadMs 5` matches tonight's real PS VR2 within a
  round's spread** (first eye 1,790-1,880 against 1,430-1,850, whole frame 3,800-4,040 against 3,270-4,430). Its load stands for
  the runtime's GPU hold, not for compositor work; it keeps its value as the wired headsets' stand-in.
- The p90 under the turn (4,215-4,224) is the 2026-12-06 median: the same "everything drawn" level, reached in some frames and
  left again. On 2026-12-06 the session sat in it for the whole 20 s. So that night was most likely a **state the session
  entered** (occlusion stuck at drawing everything, the frame late, SteamVR's sync moving into the next frame's copies:
  0.12 ms held after xrEndFrame, 5.34 ms in the copies), not the headset's timing alone. What put it there is not known
  [verify]: the owner's own play (time in the level, our menu, a pause or recenter, combat, fpsVR's overlay) is what tonight's
  fresh load and replay did not have.
- Next: the owner plays ME2 on the PS VR2 as on 2026-12-06 for a few minutes while a probe runs every minute and
  `tools/record.ps1` records; the first probe that pins says when the state began, and the recording lets the fake replay it
  (with `-GpuLoadMs 5`). A development build with the 10 s lever lines would also count the unready reads.

## 7c. The owner playing, reprojection, and the query waits on the real PS VR2 (2026-12-08)

**The owner playing ME2** (his Vanguard at Freedom's Progress, the installed build e20ff8c9 at 5232x2944, a 20 s probe every
minute, `perf-regress\runs\20261208-115635-LE2-psvr2-play`, probes `perf\2026-12-08_1*-psvr2play-*`, three pose recordings
`recordings\2026-12-08_11-57-37-946`, `_12-02-40-611`, `_12-07-40-814.mevrrec`). The median interval sits at 11.1 ms, which
hides it; the share of late frames does not (`overshare.py`-style: intervals over 1.05 periods, and the render thread's work
without the XR waits over the period):

| capture | late frames | work over the period | render work, median / p90 / p99 | first eye's CPU |
|---|---|---|---|---|
| PS VR2, the owner playing (#01, 02, 05, 07-10) | 15-35% | 15-31% | 9.4-10.1 / 11.4-13.8 / 13.6-21.3 ms | 3.1-4.8 ms |
| PS VR2, the stick-run replay (7b) | 8-15% | 10-18% | 8.0-9.3 / 11.2-11.6 / 13.2-13.7 | 3.9-4.4 |
| Quest over Virtual Desktop, the same place (2026-12-06 23:29) | 5% | 6% | 7.1 / 11.0 / 12.4 | 2.6 |
| Quest over Steam Link, the same place (2026-12-06 23:40) | 8% | 3% | 7.7 / 10.2 / 11.9 | 3.1 |
| fake, no load (7) / `-GpuLoadMs 5` (7) | 0-1% / - | 0% / 8-14% | 4.3-4.7 / 8.1-8.4 | 2.2-2.5 / 4.1 |

- The PS VR2 costs about 2 ms more render work than the Quest at the same place, picture size and build, with about the same
  draws, most of it in the first eye; the GPU trails the CPU 4.6-5.8 ms (Quest 2.8-3.5). The owner felt it from the level's
  start; the replay shows it too (no need for his moves).
- Two of the eleven probes (#03, #04) fell inside a stretch where the owner was at the desktop (`OpenXR: controllers idle
  (session not focused)` 11:59:40 to 12:00:53): the first eye near everything (3,742-3,769 / p90 4,235-4,253), like the
  2026-12-06 capture. Those two are not gameplay; whether the 2026-12-06 capture was taken the same way is not known.

**Reprojection off: SteamVR 2.19.6 offers no way for an OpenXR app** (`pace-probe\20261208-131108-psvr2-reproj`,
`perf-regress\runs\20261208-131506-LE2-psvr2-throttle1`; SteamVR restarted per setting, the owner's `steamvr.vrsettings` put
back byte for byte):
- `steamvr.allowAsyncReprojection = false`, and with it `allowInterleavedReprojection` / `allowReprojection = false`: the probe
  at 11.5 ms of work still ran free at 83.9-84.1 fps (90.0 at 4 ms): the keys are ignored (default.vrsettings has only
  `motionSmoothing`).
- The per-game throttle (`steam.app.1328670.framesToThrottle = 1`): ME2 still 11.13 ms a frame in both throttled rounds; render
  work 8.38/7.64 and 8.43/6.43 against 8.33/7.93 and 9.29/7.33 unthrottled: no effect on an OpenXR app.
- So a late frame on a wired SteamVR headset runs free whatever SteamVR is set to; a test or a fix of the late-frame chain
  has to come from the mod.

**The frame wait and the query waits, live in one launch** (`perf-regress\runs\20261208-133612-LE2-psvr2-levers`, matrix in
its `matrix\`; the installed build, the owner's settings, Save 4, the stick run replayed with `-Inputs`, 3 rounds x 20 s,
alternated):

| combination | render work, median [rounds] | p90 | frames over the period | frame p99 | draws, median | GPU span |
|---|---|---|---|---|---|---|
| `earlyFrameWait=1` (the PS VR2's auto today) | 7.60 [7.31..8.35] | 11.29-11.34 | 12.0-12.4% | 13.7-14.7 ms | 3,394-3,752 | 6.2-6.4 |
| `earlyFrameWait=0` (the late wait, the streamed Quests') | 10.29 [9.99..10.31] | 21.0-21.4 | 20.6-23.9% | 22.9-23.3 | 2,763-3,394 | 6.0-6.3 |
| `earlyFrameWait=1; umbraQueryWait=0; ue3QueryWait=0` | **5.91 [5.58..5.93]** | **9.98-10.28** | **4.5-8.0%** | 12.8-14.0 | 3,165-3,573 | 6.1-6.3 |

- **The query waits are the PS VR2's extra 2 ms.** With them off the render work drops 1.7 ms (more than the spread of three
  rounds), the frames over the period fall from 12% to 4.5-8%, and the draws do not rise (research/94 measured 25-45% more on
  the fake). The render thread no longer spins for occlusion results the GPU, held 4.7-5 ms a frame by SteamVR's sync, has
  not produced yet.
- The late wait is worse on the PS VR2 (every third frame takes two periods): the early auto is right for it.
- **The owner's trial in the headset** (2026-12-08 13:50-14:00, the owner's Vanguard at Freedom's Progress, the waits switched live
  through `ASI\LE2MEVR.ini`, a probe a minute, `perf-regress\runs\20261208-134649-LE2-psvr2-play`, probes
  `perf\2026-12-08_1[34]-*-psvr2play-*`): the same mission played with the waits on, then restarted and played with them off.
  **The verdict: "much smoother" with them off, "a better starting point"; frame timing still has issues.** The probes in play
  (those overlapping a load, a menu or the desktop left out):

  | waits | where | late frames | render work, median / p90 | draws, median / p90 |
  |---|---|---|---|---|
  | off | the landing, the way in (#01, #02) | 2.0-2.3% | 5.3-8.6 / 7.7-9.7 ms | 3,100-5,200 / 4,500-5,600 |
  | on | the heavy mech fight, the warehouse (#04, #07) | 52-53% | 10.6-11.4 / 17.7-19.1 | 5,120-5,200 / 9,600-13,400 |
  | off | the same fight after the restart (#10) | 21.6% | 8.3 / 13.1 | 3,360 / 7,110 |

  - In the fight the frames still run late with the waits off (a fifth of them), and once frames run late the draws climb (the
    p90s above): unready results count as visible, so a late frame draws more and the next is later. A first-minute probe with
    the waits off (#03) ran away like the waits-on ones, but it overlapped the owner leaving the session; one probe per setting
    in the fight is thin.
  - The hands lag when frames are late (the owner): SteamVR's reprojection corrects the head, not the hands drawn in the frame.
- **The default since 2026-12-08** (the owner's yes, "wired SteamVR"): on ME2, a headset in SteamVR's own direct mode (the PS
  VR2, lighthouse, WMR through SteamVR: `vr::colour::WiredSteamVr`, unit-tested) runs with `umbraQueryWait = 0` and
  `ue3QueryWait = 0` when the file names neither (`kLayout.queryWaitsOffOnWiredSteamVr`, `plugin/RenderLevers` Tick; the log
  line ends `auto: a wired SteamVR headset`). Streamed headsets, ME1 and ME3 keep the waits; a key in the file still wins.
- Still open: the picture with the waits off (an occlusion result taken before it is ready; LE1's popping history, research/35
  attempt 37; the owner saw none in play), and the late-frame runaway in heavy fights (a fifth of frames late with the waits
  off; an unready result kept as last frame's once a frame runs late, rather than counted visible, is the next idea). Section
  7d replaces the runaway reading.

## 7d. What makes a fight's frames heavy: eye renders with no occlusion (2026-12-08)

The owner asked for the root cause of the heavy frames and the strategies, on ME2 and ME3. The data: the owner's fight probes
(7c), then three runs on the real PS VR2 with nobody wearing it, the installed build 6182f48c (`prep.ps1 -RealHeadset`):
ME2 at the owner's autosave (`perf-regress\runs\20261208-141736-LE2-heavy-fight`, `-142231-...`), ME3's Firebase Dagger fight
(`me3-combat.ps1` after Save 31: Cerberus troopers firing at a god-mode Shepard; `-142959-LE3-heavy-fight`,
`-143638-LE3-heavy-matrix`). Scratch scripts in the session's scratchpad: `heavy.py` (late frames, draws bands, runs),
`seq.py` (frame by frame), `trigger-vs-draws.py` (the recording's triggers against bursts), `lag-vs-burst.py`.

**1. A heavy frame is an eye render with a burst, and a burst draws what Umbra would hide.** Frame by frame (`seq.py`), an eye
render in a fight draws its usual count (ME2's warehouse about 1,500, ME3's Dagger about 2,600) or that plus a block: ME2
+3,500 to +7,500 (the owner's head moving), ME3 a ceiling of 7,600-7,970 every time. The render thread pays about 1.2 us a
draw (7b), so a burst eye costs 4-9 ms and its frame misses the period. `umbraNeverHide = 1` (Umbra's "hidden" answered
"visible") in the same fight puts every eye at that level: 13,078-13,248 draws a frame steady, 100% of frames late; with it
off the median is 7,867-8,202 and the p90 15,378-15,693 (`-143638-LE3-heavy-matrix`, two rounds each). So a burst is an eye
render whose occlusion culling dropped out: nearly everything in the frustum drawn.

**2. Bursts come from the fight, not from the player or the waits.**
- ME2 probe #04 had bursts at up to one an eye render while the owner never pulled a trigger (`trigger-vs-draws.py` on the
  13:50:39 recording): not the player's gunfire. The same autosave and the owner's fight spot with no enemies around: 0-2%
  late, no bursts, in both runs.
- They come one or two eye renders at a time, alternating with normal ones, not as a climb (the correlation of a frame's
  interval with the next frame's draws is -0.35 to -0.39 in the fight): 7c's "late frame draws more, the next is later"
  runaway is not what happens.
- ME3's shape: the second (right) eye bursts first, both eyes of the next frame burst, then normal; groups every 3-4 frames
  while the troopers fire, quiet stretches between.
- The query waits: on ME3 `umbraQueryWait = 0; ue3QueryWait = 0` changed nothing (7,906 / 15,693 draws, 55-59% late, against
  7,867-8,202 / 15,446-15,668, 53-61%). On ME2 the bursts grew with the GPU's lag with the waits on (#04: 13% of left eyes at
  2-4 ms lag, 51-62% at 6-10 ms) and not with them off (#10). So ME2's waits made bursts likelier (a result past the resolve's
  10 ms counts visible); they are not the cause.
- `show dynamicshadows`, `particles`, `skeletalmeshes`, `decals` (ME2, quiet), `lighting` (ME3, fight) off for 12 s each:
  no change in ME3's bursts (46-62% late with each off, 55-62% between). Camera shakes are already off in VR
  (docs/systems/hands-and-body.md).

**3. ME3 on the PS VR2** (the first measure on a wired headset): the Dagger fight 53-61% late, render work 11.4-12.0 ms median,
18.7-19.2 p90; its calm frames (about 5,200 draws) take 8.9-9.3 ms, so ME3 is near the period even without bursts. The slow
frames' stacks (`spike-stacks.txt`): the scene render +1.85 ms, Umbra's resolve +0.8, and the viewport end's present path
(`0x4812D0`, ME2's `0x475CE0`) +1.45 ms with ntdll's share doubling (1.4 -> 2.9 ms): the CPU also blocks on a GPU behind.

**4. What is not known yet: which fight event makes an eye render lose its occlusion.** Candidates, to test in this order:
1. Umbra's database changing under it: actors entering or leaving it in a fight (projectiles, impacts, ragdolls, a spawned
   trooper) invalidating its temporal visibility for a frame per eye. Check: the dev build's 10 s lever lines (the Umbra
   resolve's parts and visible instances per eye render, `tools/perf-levers-log.py`) and `mevr calltrace` on spawns and
   destroys, aligned to the probe's bursts. Needs a dev-build run (`prep.ps1` with the fake headset; the real-headset mode plays
   the installed build), so SteamVR must be stopped first.
2. Results for the burst eye missing rather than late: the queries issued under one view and read under another (each eye
   through its own view state, `perEyeViewStateDefault = 1`), so a primitive whose query belongs to the other eye counts
   visible. ME3's "right eye first, then both" fits a per-eye history that loses a frame. Check: the query reads that found no
   result, per eye, in the same 10 s lines.
3. A camera-cut test in UE3's occlusion (a big view jump resets the history): the head barely moves in these runs, so unlikely.
4. **The second eye's borrowed answers** (found under DLSS, 2026-12-09, research/78 "Umbra under DLSS"; untested in a fight):
   with `umbraShareResults = 1` (ME2's and ME3's default) an unready second-eye read takes the first eye's answer, and a
   borrowed "hidden" is answered "visible" (research/102's rule). Under DLSS's GPU load about 90 reads a frame went that way and
   the draws doubled; a fight's GPU lag makes the same reads unready, which fits ME2's bursts growing with the lag and ME3's
   second eye bursting first. Check: the fight A/B `umbraShareResults=1` against `umbraShareResults=0;flushFirstEye=1` (and the
   levers line's `answered visible instead of hidden`).
   **Refuted, 2026-12-09** (the fake headset, `psvr2` profile, the installed players' build 58c7226f, DLSS off, three rounds
   of 20 s alternated under perf-matrix's head turn): in a fight the second eye borrows only 6-14 answers a frame (5-12 raised),
   against about 100 under DLSS, and the bursts stay. ME2 at the owner's Freedom's Progress autosave, god on (session
   `20261209-083751-158-LE2-fight-le2`): borrowing 9.39% over budget [9.00..10.00], draws p90 6,679 [5,699..6,979]; own answers
   11.15% [8.87..11.19], 6,056 [5,473..6,405]: no difference past the spread. ME3 at Firebase Dagger (`me3-combat.ps1`,
   `20261209-084419-678-LE3-fight-le3`): draws p90 7,002 [6,938..7,008] against 6,982 [6,982..7,010], the bursts' ceiling
   unchanged; but with its own answers ME3's median render thread fell 5.80 [5.48..5.83] -> 4.89 [4.79..5.20] ms, its median
   draws 3,248 -> 2,590 and its GPU median 4.40 -> 3.95 ms (a lever for ME3's default, research/78 "Umbra under DLSS" step 6).
   This test bed's ME3 fight runs only 0.5-0.9% late (the PS VR2's 53-61%), so it reaches the bursts but not their lateness.
   Candidates 1 and 2 stand.

**5. Strategies** (what each would do for a burst; the first is built since, section 7e):
- **Hold-over visibility** (the direct cure): when an eye render's Umbra resolve hides nothing (or its visible count jumps
  past N times its last frames'), answer it with that eye's previous visible set instead; a primitive newly visible pops in a
  frame late, the cost LE1's attempt 37 weighed. Needs the visible-instance hook on the sequels (`umbraInstanceVerified`, off on
  ME2: "stands down" in the log) and is the strongest lever because it removes the 4-9 ms bursts outright.
- **The second eye borrows the first's visible set** (`umbraSharedVisibility = 1`, ME1's): cures the bursts that hit one eye
  only (ME2's single-eye bursts, ME3's first right-eye burst), not the both-eye ones. The same hook, not ported.
- **Fix the cause** once item 4 names it (for example keep Umbra's state across a database change, or issue each eye's queries
  where it reads them).
- **Cheaper frames, so a burst fits**: one-Draw (`sharePass 5`, ME1 only, halves the draws), a smaller render target (GPU only:
  does not help a draw-bound render thread).
- **Pacing that hides a late frame**: none from SteamVR (7c: 2.19.6 ignores reprojection settings for OpenXR apps); a
  mod-side 45 fps lock in fights would trade the stutter for half rate. Last resort.

## 7e. Held visibility: the burst cut back (2026-12-08)

The owner chose to build the fix rather than hunt the cause further ("we already know it's a real problem"). Two quick checks
first narrowed 7d's candidates, then the hold-over was built and measured. All on the real PS VR2 with nobody wearing it, ME3's
Dagger fight as in 7d.

**1. Not the per-eye view state, not the engine's own occlusion** (`perf-regress\runs\20261208-145609-LE3-heavy-pervs`, the
installed build 6182f48c, two rounds each): `perEyeViewState = 0` against its default 1: 50.5-54.3% of frames late against
55.3-59.6%, draws p90 15,090-15,513 against 15,373-15,450, and the right eye bursting in 37-45% of frames either way (the
left 18-23%). `toggleocclusion` (UE3's own occlusion off) changed nothing either (left 22% / right 44% against 21% / 43%). Candidate
2's per-eye state is out. What the dev build's lines show instead: in the fight the second eye's Umbra resolve reads 1,421
query results a frame and finds none for 1,036 of them (the first eye: 460 and 23), all "waited past" the first eye's count,
so umbraShareResults has nothing to lend; the right eye bursts about twice as often as the left, every capture. Where those
reads come from is still open; the lever below does not need the answer.

**2. The lever** (`[Performance] heldVisibility`, `core/vr/HeldVisibility`, unit-tested in `tests/HeldVisibilityTests.cpp`;
`plugin/RenderLevers` `InstanceVisibleHeld`, `BeginHeldVisibility`): at Umbra's visible-instance call (the marking shape only,
ME3's `a7 != 0 && a6 == 0`; the record's +0 is the FPrimitiveSceneInfo), each eye's render marks an instance visible only if
that eye's previous render marked it, or while fewer than a budget of instances new to it have passed (the larger of 300 and a
quarter of what it held). Umbra still decides: nothing it hides is drawn; a burst's flood of "visible" is cut back to last
frame's set plus the budget. Nothing is held on an eye's first render, after 250 ms without one (a load, a menu), after a view
jump (more than 150 UU or 37 degrees since that eye's last render), or for another view's resolve inside the eye's render (a
capture: counted as "calls of another view", 0 in the fight). 1 only counts what 2 would refuse. The hook is installed on ME2
and ME3 for it (`kLayout.heldVisibilityVerified`); there it does nothing else (minScreenRadiusPx and umbraSharedVisibility
still need `umbraInstanceVerified`). ME1 is untouched (a static_assert). Built with default 0; 2 since the owner's yes (item 5).

**3. ME3, the Dagger fight** (`perf-regress\runs\20261208-150823-LE3-held`, this worktree's build-trilogy deployed inside the
real-headset stretch and restored after, two rounds of 10 s each, no compilers):

| heldVisibility | frame median | render work median / p90 | late frames | GPU median / p90 | draws median / p90 | left / right eye bursts |
|---|---|---|---|---|---|---|
| 0 (the game's own) | 12.59 [12.22..12.96] | 11.85 [11.43..12.27] / 19.03 | 55.7% [52.8..58.6] | 8.42 / 16.13 | 8,280 / 15,607 | 21-25% / 41-49% |
| 1 (counts only) | 12.69 [12.65..12.73] | 11.96 [11.87..12.05] / 19.21 | 56.7% [56.5..56.9] | 8.38 / 16.45 | 7,913 / 15,616 | 21-22% / 42-45% |
| **2 (holds)** | **10.75 [10.65..10.84]** | **10.08 [10.07..10.09] / 16.25** | **38.1% [37.6..38.5]** | **7.41 / 12.03** | **6,382 / 10,206** | **5% / 13-19%** |

(A burst here: an eye drawing 2,500 more than the quieter eye's median, `lag-vs-burst.py`.) The lever's own counts (the dev
build's 10 s lines): an eye render reports 920-990 instances, 600-770 of them marked by that eye's last render; the instances
new to it are under 100 in about 70% of renders and 1,000-3,000 in 14-21% (the bursts). Under 2 a render refuses 121-269 on
average and at most 1,149; 1 costs nothing measurable. **The picture**: one snapshot per setting in the moving fight (the
pixels can't be diffed); under 2 nothing is missing in the left eye, as expected since only instances new to an eye in a
render past its budget are held back a frame. **The rest of the late frames** are the calm frames near the period (render
work 10.1 ms of 11.1) plus the bursts' remaining 300 new instances; a lower floor would cut the second, cheaper calm frames
the first.

**4. ME2** (`perf-regress\runs\20261208-151423-LE2-held`, Save 4 at Freedom's Progress, god mode, the level's three drone
factories activated every 5 s; the same deploy-inside-the-stretch): the drones never made a fight in view, so this run shows
the lever's safety and cost, not its gain. No bursts in any setting (draws 6,300 median, 6,466 p90, 2.3-3.7% late); an eye
render reports about 650 instances, 640-650 held; 0 calls of another view. Under 2, 10-40 renders in 10 s refused some (at
most 140, one render each) where 300-1,000 new instances came at once, yet each eye's draws (median, p99, max) were the same
as with 0: what it held back drew nothing (instances past their draw distance, which the game's own call drops after ours).
Cost: render work 8.89 [8.87..8.90] ms with 0, 9.00 with 1, 9.02 with 2, about 0.1 ms for the sets (halved to 128 KB each
after this run). Unexplained and untouched by the lever: 13% of frames draw about 3,500 more after the first eye's render
(between pass 0 and the present) at this quiet spot; not Umbra's instances. ME2's fight bursts (the owner's probes in 7c-7d)
are the same kind as ME3's, so the lever should act on them as on ME3's; a fight to measure it on ME2 is still wanted (the
owner's warehouse, or a fixture with hostiles in view).

**5. What it asks of the owner**: the default (`kLayout.heldVisibilityDefault`) and a headset look for anything appearing a
frame late in a fight (notes/headset-checklist.md section 6). The owner said yes the same day ("make it the default and I'll
check it"): 2 on both games since 2026-12-08, the headset look still to come.

## 7f. The cheap levers after held visibility (2026-12-08)

The owner's next ask: "start on the cheap levers" (one-Draw stays out for now: it "risks issues with shadows"). Three were
candidates; one was already settled.

**1. `minScreenRadiusPx` on the sequels: settled before, no.** research/sequel-render-levers.md (lanes PL and SP, 2026-11-16):
no measurable gain on either game, and at 8 px it removes the moon's glow and a tower's red beacon on ME2 and the lights' lens
flares on ME3 (bounding spheres under 8 px drawing something large). Not rerun.

**2. and 3. ME3's query waits off, and a smaller held-visibility budget** (`perf-regress\runs\20261208-154749-LE3-cheap`, the
Dagger fight as in 7e, the real PS VR2 with nobody wearing it, this worktree's build-trilogy deployed inside the stretch and
restored after, heldVisibility 2 under every row, two rounds of 10 s each, no compilers). The budget is two keys since this run:
`[Performance] heldVisibilityFloor` (default 300) and `heldVisibilitySharePct` (default 25), the budget the larger of the floor and
that share of what the eye render held.

| combination | render work median / p90 / p99 | late frames | draws median / p90 | GPU median / p90 | left / right eye bursts |
|---|---|---|---|---|---|
| the default (300, 25%) | 10.21 [10.19..10.24] / 15.80 / 18.28 | 35.9% [35.6..36.1] | 7,209 / 10,605 | 7.67 / 11.90 | 4% / 17-18% |
| query waits off | 10.84 [10.66..11.03] / 14.87 / 18.08 | 45.5% [42.3..48.6] | 7,452 / 10,978 | 8.16 / 11.83 | 5-8% / 8-12% |
| **budget 100, 10%** | **10.08 [10.06..10.10] / 14.68 / 17.25** | **33.4% [33.3..33.5]** | **6,635 / 8,960** | **7.20 / 11.41** | **1-2% / 2-3%** |
| both | 10.66 [10.50..10.81] / 13.70 / 16.20 | 41.0% [38.3..43.6] | 7,190 / 10,119 | 6.83 / 10.93 | 0-1% / 1% |

- **ME3 keeps its query waits** (its default; ME2's wired-SteamVR rule stays ME2's): off, the late frames rise from 36% to 45%,
  the draws by the waits' 25-45% (research/94) eat what the spin saved.
- **The smaller budget nearly ends the bursts** (the right eye's from 17-18% of frames to 2-3%) but the late frames only fall from
  36% to 33% and the render work's p90 and p99 by about 1 ms: what is left late is the calm frame, 10.1 ms of render work in an
  11.1 ms period (each eye's render about 5 ms: Umbra's resolve 1.7-1.8 ms, the rest its 3,000-3,700 draws).
- Its cost: the eye renders that refuse some new instances rise from 26-27% to 41-48%, new instances admitted per render from
  about 100 to about 50 (refused from 175-181 to 309-336). Refused instances stay new until a render admits them, so in a long
  burst something truly new can wait more than a frame. The still pictures (the headset on a table, one snapshot per combination,
  the default's against the smaller budget's, `perf-picture-diff.py`): 0.10% of pixels changed, all a swaying cable and a trooper
  who moved; nothing missing. Pop-in while turning needs the headset (notes/headset-checklist.md section 6).
- **The default stays 300, 25%** until the owner's look; `heldVisibilityFloor = 100`, `heldVisibilitySharePct = 10` in
  `[Performance.LE3]` (or `.LE2`) is the trial.

**What is left for the calm frame** (the CPU's floor in this fight): no cheap lever. One-Draw (the owner's "not now"), Depth mode,
or the draw count through visible trade-offs (LOD and draw distance through the mod's SystemSettings; `DynamicShadows`, ambient
occlusion and grass measured 0.1-0.3 ms in research/94).

## 7g. The owner's headset look, run by script (2026-12-08)

The owner, away from the machine: "Is it possible for you to trial run my headset?" Two stretches on the real PS VR2 with nobody
wearing it, the dev build of 58607749's tree deployed inside each and restored after.

**ME2, the drones at the landing** (`perf-regress\runs\20261208-162410-LE2-fight`; `smoke-owner-save.ps1 -God -Phases door,stairs`
on the owner's Freedom's Progress autosave of 2026-11-18, three drones attacking; the query waits off by ME2's wired-SteamVR auto):
not a heavy fight. Render work 5.8-6.0 ms, 3,090-3,100 draws, 0-0.3% late under heldVisibility 0, 2 and the smaller budget alike:
the drones add almost nothing to draw. ME2's heavy fight (the warehouse and the mech, 7c) has no fixture a script reaches, so
ME2's gain is still unmeasured; the lever is safe and costs nothing measurable there. (The smoke run needed a fix: it loaded
without `-RealHeadset`, which a real-headset stretch refuses; it now passes the open stretch's mode to load.ps1 and launch.ps1.)

**ME3, the Dagger fight under a turning head** (`perf-regress\runs\20261208-162901-LE3-turn`; perf-matrix's 10 s look turn
replayed through the mod's head, two rounds; the pop-in question 7f left open):

| combination | render work median / p90 / p99 | late frames | draws median / p90 | eye renders that burst, left / right |
|---|---|---|---|---|
| heldVisibility 0 | 9.46 [9.40..9.51] / 12.63 / 19.42 | 20.5% [20.1..20.8] | 4,484 / 9,502 | 73-78 / 126-127 of 872-879 |
| 2 (300, 25%) | 9.55 [9.42..9.69] / 12.34 / 17.14 | 19.5% [18.4..20.5] | 4,558 / 8,396 | 38-40 / 73-77 of 892-894 |
| 2 (100, 10%) | 9.62 [9.52..9.71] / 11.96 / 16.32 | 18.5% [18.3..18.8] | 4,512 / 7,705 | 18-24 / 19-26 of 894-897 |

- Turning, the fight is lighter than facing it (half the views look away), so the gain is in the tail: render p99 19.4 -> 16.3 ms,
  draws p90 9,500 -> 7,700, the bursts a fifth of the lever off's; late frames 20.5% -> 18.5%.
- **Pop-in, by the draws**: if the budget held back instances that should draw, each eye's calm frames (not a burst) would draw
  fewer than with the lever off. They draw no fewer: calm medians 1,830-1,870 an eye off, 2,030-2,110 with 300/25%, 2,110-2,260
  with 100/10%, p25 1,030-1,060 against 1,050-1,190 (`calm-draws.py` over the probes' frames). The snapshots under the turn
  show the scene whole (a trooper behind the crates included). The proxy can't see a few dozen instances a frame late; the
  owner's eye is the last word on that.

## 7h. Resolution, DLSS and what is left late in ME2's fight (2026-12-09)

The owner: "if we just dropped our native resolution to the actual quest native and then ran dlss ... see if there's [anything]
we could do about the frame time in general". The owner's Freedom's Progress fight autosave (`mevr god on`), the fake PS VR2
profile, the installed players' build 0c8229f4 (build-mono-ngx), perf-matrix's 10 s head turn, two rounds of 20 s, one launch per
setting (`perf-regress`-style stretch `20261209-101805-922-LE2-res-fight`; Halcyon's `RenderW/RenderH` and the `[Stereo]` DLSS keys
written before each launch). The 2064 row is the Quest 3 panel's width at ME2's 16:9 (the eye image came out 2304x1294).

| setting | frame p90 / p99 | late (over %) | render work med / p90 | GPU med / p90 | draws med / p90 |
|---|---|---|---|---|---|
| 5232 native | 17.27 / 22.27 | 6.58 [6.14..7.01] | 6.04 / 9.36 | 8.03 / 11.58 | 3,586 / 6,097 |
| 5232, DLSS Quality | 17.76 / 22.13 | 6.33 [6.06..6.60] | 6.05 / 8.62 | 9.90 / 13.06 | 3,536 / 5,328 |
| 2064 native | 11.45 / 22.34 | 4.42 [4.02..4.81] | 5.71 / 7.86 | 4.46 / 6.98 | 3,412 / 4,932 |
| 2064, DLSS Quality | 11.40 / 22.39 | 2.76 [2.45..3.08] | 5.91 / 7.85 | 4.60 / 6.84 | 3,318 / 4,754 |

- **Resolution moves the GPU-made misses, DLSS does not.** At 5232 the frames after which the next came over 12 ms (302 and 247 a
  round) are mostly ordinary ones (first render 1,960 draws, as calm frames) the GPU's tail made late; at 2064 those are gone
  (128 a round). DLSS at 5232 costs GPU (8.0 -> 9.9 ms median) and saves no late frames; at 2064 its GPU median is native's
  (4.5 ms: the input saved pays its own pass), and its lower over % comes from a separate launch of a moving fight (not
  alternated rounds): not claimed.
- **What is left late at 2064 is the CPU: the frame's first scene render bursting every other frame.** The late frames' first
  render (frame start to pass 0) draws 5,200 against 1,500 (7.5 ms of render work against 3.0); the second half is normal
  (3,300 / 3.2 ms). The heavy first renders come in clusters during one part of the turn, and the gap between two of them is
  always even (2, 4, 6 frames; never odd, 0 of 230): a strict two-frame alternation. Frame p99 22.3 ms (a doubled frame) in every
  setting is these.
- **Not the query waits** (`20261209-...-qw-fight`, one launch at 2064, three alternated rounds of 15 s): `umbraQueryWait` and
  `ue3QueryWait` 0 (ME2's wired-SteamVR auto) against 1 (a Quest's): heavy first renders 128 / 43 / 84 a round against 77 / 81 / 62,
  every gap even either way; over % 4.49 [3.41..8.57] against 6.27 [3.12..7.00], draws median 3,428 against 2,879 (the fight's
  drift is wider than either difference).
- **The hunt** (the owner: "Yes please hunt it down"; the same fight at 2064, the dev build of this worktree's build-trilogy,
  sessions `20261209-1113..1137-LE2-occ-fight`, `occ2-fight`, `flags-fight`, `stacks-fight`, `pev-fight`). The frame probe now
  records per frame the render levers' occlusion counters and the draws inside each scene render (docs/systems/performance.md
  "Frame timing"); scratch readers `occ-frames.py`, `occ-seq.py`, `occ-split.py`, `chain.py` in the session's scratchpad.
  - **Two things, not one.** (a) The alternation: on alternate frames **both** eye renders draw about 1,300 more (render 0
    2,600-3,100 against 1,100-1,400; render 1 likewise), with Umbra's query reads, hidden answers and marked instances the same
    as in the light frames (about 250 marked an eye either way). By itself it stays on time at 2064. (b) Floods: for a few
    frames at a time Umbra's visible set jumps (marks 170 -> 750, 1,100-1,600 query reads, about 1,200 of them "hidden");
    held visibility admits 300 new and refuses about 260 a render. **A late frame (22 ms) is a flood landing on an alternation's
    heavy frame**: the first half 5,800 draws against 4,200 (alternation alone) and 800-1,400 (neither).
  - **Not the cause of (a)**, each in one launch with alternated captures: `heldVisibility` 0 against 2 (the alternation either
    way; under 0 the floods also reach the second eye); `perEyeViewState` 0 against 1; the engine's own occlusion off
    (`toggleocclusion`: 0 engine query reads, the alternation unchanged); the query waits (above); `show dynamicshadows`,
    `decals`, `particles`, `skeletalmeshes` off (unchanged; whether the flags took is not checked).
  - **Where it is** (`perf-spike-stacks.py --first-draws 3000 --max-marks 400`, 158 heavy frames against 682): the heavy
    frames grow in `InitViews` -> Umbra's base pass `0x3F80C0` (ME1's `0x8BF8F0`, research/32: the world's opaque base pass over
    the visible set) -> its per-view body `0x3F7D20` -> `RenderBasePassView` `0x3491B0` -> `0x3497F0` -> `0x1CE440`: 1.77 ms a
    heavy frame against 0.95.
  - **Whose base pass: a scene capture's, not the eyes'** (the same capture's stacks split by caller, the scratch
    `capture-split.py`; this replaces this section's first reading, which blamed the commander's per-view flags `+0x34` /
    `+0x38` and called the commanders double-buffered: the flags exist, research/32, but the eyes' pass does not grow, and
    `0x175D288` is the commander index `SetUmbraCommander` `0x3FB390` writes, 1 around the capture loop and 0 for the eye).
    Under a capture probe's `CaptureScene` `0x6F9970` (a vtable slot, called through the capture loop's thunk `0x329B90` at the
    top of `RenderViewFamily` `0x34BF70`) the base pass takes 1.23 ms a heavy frame against 0.33; the eyes' own takes 0.53
    against 0.62. The whole capture: 3.65 ms a heavy frame against 1.38. A second, small capture `0x6F75C0` runs in about
    15% of frames (0.18 ms). **The game itself renders the world a third time into a capture in this place**; nothing of ours
    made one in these runs (the streamer view off, no scope), and the render levers' capture hooks are not installed on ME2
    (the table's note "nothing in ME2 makes a scene capture" is wrong for this level). One sampled capture; the sampler changes
    the rhythm (7 heavy frames to 1 light under it, 1 to 1 without), so the per-frame count of capture renders is [verify].
  - **Found and fixed (2026-12-09, research/128 section 9):** the capture is the Illusive Man's office floor reflection
    (`BioA_ProFre_500IlluMan`, rate 60), loaded 332 m from the fight; at 90 Hz its rate gate renders it every other frame.
    `game/CaptureHold` (`[Performance] captureHoldM`, off until the owner's yes) switches far planar reflections off: late
    frames 64 -> 0-2 a 12 s capture, p99 frame 22.2 -> 11.5 ms, the picture unchanged.
  - Was next: [research/128](128-me2-every-other-frame-fix-plan.md), the fix plan with its failure points: name the capture
    from the level's data, turn it off and on by console in one launch (the test of this reading), then hold it out of view,
    render it once a frame instead of once an eye, or give its commander held visibility, by what the runs show. The quiet
    spot's "13% of frames draw about 3,500 more after the first eye's render" (7e item 4) is likely the same [verify].

## 7i. ME3's Dagger fight at today's defaults on the fake headset (2026-12-09)

The owner: "squeeze the last bit of performance"; ME3's fights were the largest measured gap (7e-7f: 36-38% late on the real
PS VR2 after held visibility, 2026-12-08). Session `20261209-213147-015-LE3-dagger-probe`: Save 31 then `me3-combat.ps1`
(BioP_SPDish, Cerberus troopers, god on), the fake PS VR2 (`mevrfake`, `psvr2`, eye 3072x2216) with `-FakeGpuLoadMs 5` (the
driver measured 5.0 ms each 10 s), this worktree's development build at fdde7cf3's code, still head, two rounds of 15 s, then
`-SetGpuLoadMs 0` and two more. Scratch `dagger-probe.ps1`.

| GPU load | frame p90 / p99 | late (over %) | render work med / p90 / p99 | GPU med / p90 | draws med / p90 |
|---|---|---|---|---|---|
| 5 ms | 11.28 / 16.77 | 0.38 [0.15..0.61] | 8.18 / 9.02 / 10.29 | 6.30 / 8.22 | 6,810 / 6,956 |
| 0 | 11.25 / 21.43 | 0.38 [0.23..0.53] | 8.12 / 8.80 / 10.40 | 6.93 / 8.16 | 6,780 / 6,902 |

- **Not reproduced.** No bursts (draws p90 within 2% of the median; held visibility's fresh and refused counts 0 at the
  median), no unready second-eye reads (`#1 unrdy` 0: ME3's own answers since f74cf395), Umbra's second-eye resolve 0.09 ms
  against 1.7-1.8 ms an eye on the real PS VR2 in 7f, 0 scene captures (`mevr captures`). The slow frames' stacks (the top 35%)
  differ from the rest by 0.5 ms spread over the scene render: nothing stands out. The GPU load changed nothing.
- **What it says**: this bed's calm Dagger frame fits with 3 ms to spare; the real headset's 10.1 ms calm frame was most likely
  Umbra's resolve spinning on results the held GPU had not produced (7b: the real GPU runs 4.4-6.3 ms behind the CPU at the first
  eye, the fake with 5 ms 2.5-2.8), which the fake's load does not recreate for ME3. And 7e-7f's 36-38% predates ME3's own
  answers (the second eye waits for its own reads with the GPU kicked after the first eye, f74cf395), which moved exactly those
  reads. Whether it is still late needs the real PS VR2 at today's defaults (the 7e stretch: `prep.ps1 -RealHeadset`, nobody
  wearing it) or the owner's play with fpsVR (notes/headset-checklist.md B4).

## 7j. ME2's GPU time by stage at the owner's size (2026-12-09)

The owner: what is left to squeeze. ME2's fight at 5232 x 2944 an eye is the GPU's (7h: the GPU 8.0 ms median, 11.6 p90 in
Freedom's Progress), and the probe timed the GPU only at a frame's ends. **The tool**: the frame probe now takes a GPU
timestamp at each stage of every scene render (`vr::frame_probe::GpuStage`, `perf::GpuStage`, from the render levers' pass
hooks; columns `gst_<stage>_r<render>` in `-frames.csv`, the "GPU stages" table of `tools/perf-probe.py`). On ME2 four of
those hooks are sharePass's, which stands down there, so they install only with `[Performance] gpuStageHooks = 1` read at
attach (a development switch, off for players; with sharePass down they only time their pass). What each stage draws is
research/22's and research/32's (LE1's functions; ME2's matched instruction for instruction, `tools/ghidra/symbols-le2.csv`):
the hooks' "DPG pass" is the lights and their "DPG lights" the translucency.

Session `20261209-221136-973-LE2-gpu-stages`: the owner's Freedom's Progress fight autosave (god on), the fake PS VR2 at no
GPU hold, this worktree's development build, `[Performance] gpuStageHooks = 1`, the 10 s head turn, two rounds of 15 s per
setting; Hybrid stereo (`[Stereo] alternateFrameWarp = 5`, the owner's setting) in one launch, two full eyes (0) in a second
(the warp reads its setting once). DLSS off, as the owner plays ME2. Medians in ms, the two rounds:

| | two eyes, each | Hybrid: the full eye | Hybrid: the near render |
|---|---|---|---|
| whole scene render | 3.60-3.87 | 3.84-3.88 | 2.00-2.09 |
| opaque base pass | 0.51-0.53 | 0.50 | 0.22 |
| lights | 0.68-0.79 | 0.73 | 0.00-0.01 |
| translucency | 1.27-1.49 | 1.30-1.48 | 0.93-0.96 |
| post-process (the finish) | 0.77-0.96 | 0.76-0.77 | 0.60-0.61 |
| occlusion queries, foreground, the rest | about 0.2 | about 0.3 | about 0.2 |
| **the frame's GPU work** (p90) | **8.08-8.20 (9.79-10.16)** | **7.15-7.18 (9.26-9.44)** | |

- **Translucency is an eye's largest stage** (35-40%), then the post-process chain (about a quarter), the lights, the base
  pass. At this size the GPU's frame is the two eye renders and little else (0.3 ms outside them with two eyes; Hybrid's warp
  adds about 0.85 ms: copies and quads 1.10 against 0.27).
- **Hybrid saves 1.0 ms of the frame's 8.1 (0.7-0.9 at p90).** Its near render culls the world beyond 125 UU, so its base pass
  and lights almost vanish, but it still pays **0.95 ms of translucency and 0.6 ms of post-process** over the whole view:
  three quarters of its cost. The near render's translucency draws every effect in view, near or far (the near culling is
  Umbra's instances; particles and other dynamic primitives are not among them [verify]).
- **The levers this names**, largest first, none built: (1) in Hybrid's near render, only the effects within its range: most
  of 0.95 ms, and the same split the see-through effects fix needs (the owner's ammo glow lying flat: fixed 2026-12-09 by a
  black near render, research/78 "Effects that write no depth"); (2) the
  near render's post-process (0.6 ms), whose image Hybrid needs only within the range; (3) each full eye's post-process
  (0.8-0.96 ms) and translucency (1.3-1.5 ms) at 5232 x 2944: settings with a picture cost (bloom, depth of field, effect
  resolution), the owner's call after an A/B.
- 64 stamps a frame ran out in 15% of frames (their second render missing from the medians); 128 since.

## 8. Not in this plan

- Our own OpenXR runtime: full control of timing, but then the thing under test is our model of SteamVR, not SteamVR.
- `IVRVirtualDisplay` (the streamed path's other interface): no closer to a wired headset than driver direct mode.
- Room-scale steps moving Shepard (designed, not built: docs/systems/hands-and-body.md).
- The SteamVR logs in a bug report's zip (research/123 lists them as missing): its own follow-up; it would have given the
  Beyond's profile without asking.
