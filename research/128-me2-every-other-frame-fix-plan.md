<!-- SPDX-License-Identifier: MIT -->
# 128. ME2's every-other-frame bursts: the fix plan and where it can fail (2026-12-09)

**The ask.** The owner, 2026-12-09, after research/125 section 7h: "make a plan for how you would approach a fix and document
where you may anticipate failure points to better assist in future debugging."

**Status.** Steps 1, 2 and 4 done the same day (section 9): the extra work is the Illusive Man's office floor reflection,
loaded 332 m from the fight and rendering at 60 a second; `game/CaptureHold` (`[Performance] captureHoldM`) switches it off
from far away and takes the fight's late frames from 64 to 0-2 a 12 s capture with no change to the picture. On by default
on ME2 and ME3 at 100 m (the owner's yes, 2026-12-09; ME3's prologue has the same problem, late frames 150 -> 1); off on ME1,
where it runs but finds nothing to take. The census of every planar reflection in the three games is in section 9. Section 1 is what the evidence said before the runs (it corrects 7h's
first reading); sections 2-6 are the steps in order, each with what it proves and what to do when it does not; section 7
lists the failure points in one table, by symptom, for whoever debugs this later.

## 1. What is known, and how well

The place: the owner's Freedom's Progress fight autosave (`John_32_Vanguard_261126_4c6fa39\AutoSave.pcsav`), ME2, the fake
headset's psvr2 profile at 90 Hz, 2064 px wide eyes, rendered stereo (Hybrid Stereo off in the measured runs: no `[AFW]` line
in `MELE2VR_Log.txt`; see failure point F12).

| # | Finding | Evidence | Confidence |
|---|---|---|---|
| K1 | On alternate frames the render thread draws about twice as much (about 7,000 draws against 3,000-3,500 a frame) | `occ-split.py` on every unsampled capture of 2026-12-09 (`pev-*`, `occ-*`): two frame kinds in strict alternation | measured, 7 captures |
| K2 | A late frame (22 ms) is an Umbra flood (marked instances 170 -> 750) landing on a heavy frame | research/125 7h, `occ-seq.py ... late` | measured |
| K3 | **The heavy frames' extra time is inside a scene capture of the game's**, not in the eyes' own renders. Function `0x6F9970` (a capture probe's `CaptureScene`: no direct caller, a vtable slot at `0x1179328`, reached through the capture loop's thunk `0x329B90` at the top of `RenderViewFamily` `0x34BF70`): 3.65 ms a heavy frame against 1.38 ms a light one | `capture-split.py` on the `stacks80` capture (158 heavy frames, 682 light) | measured, one sampled capture |
| K4 | The base pass's growth (1.77 against 0.95 ms, 7h) is all the capture's: under the capture 1.23 against 0.33 ms; the eyes' own base pass 0.53 against 0.62 ms (unchanged) | the same script, rows `cap base` and `main base` | measured, one sampled capture |
| K5 | A second, small capture `0x6F75C0` (vtable slot `0x1179238`) runs in about 15% of frames, 0.18 ms | the same | measured |
| K6 | The capture renders in every sampled frame; what alternates is how much it draws and in which eye's render | `capture-split.py`'s frame sequence | measured under the stack sampler only, which changes the rhythm (F9) |
| K7 | On the Umbra path the probe renders when its pending count (`+0x6C`) is above zero and counts it down; off the Umbra path it asks its own update check (vtable `+0x50`, ME1's `UpdateRequired` `0x501E10`) | Ghidra, `0x6F9970`, local only | read, not run |
| K8 | Not the cause: `heldVisibility` 0/2, `perEyeViewState` 0/1, the engine's own occlusion off, the query waits, four show flags | research/125 7h | measured, one launch each |
| K9 | Nothing of ours made a capture in these runs: the streamer view off (`spectator: settings: off`), no scope, no cockpit; the render levers' capture hooks are not installed on ME2 (`sharePass stands down on LE2`) | the run's `LE2MEVR.log` | read |

**The correction to 7h.** 7h said the eyes' base pass "runs about twice" because of the commander's per-view flags
(`+0x34`, `+0x38`). The flags are real (research/32: the resolve sets them, the base pass clears them) but K4 shows the eyes'
own base pass does not grow. The extra base pass is the capture's render of the world. `0x175D288` is not a double buffer
either: `SetUmbraCommander(byte)` `0x3FB390` writes it, 1 around the capture loop and 0 for the eye
(`0x34BF70`). 7h's bullet is rewritten in the same commit as this note.

**What is not known** (each is a step below): which object in the level owns the capture and what it shows (U1); why it is
heavy on alternate frames (U2); whether its picture is on screen during the fight (U3); whether it renders once a frame or
once an eye (U4); whether the Umbra floods are the capture's visible set leaking into the eyes' books (U5).

## 2. Step 1: name the capture, offline (no game, about 30 minutes)

1. Skill `game-data-census`: list every `SceneCapture*Component` (and any BioWare subclass) in Freedom's Progress's packages
   (the `BioP_ProFre*` / `BioD_ProFre*` files the autosave's level streams) with its class, owner actor, `FrameRate`,
   `TextureTarget` and its size, `MaxUpdateDist`, `bEnabled`, `bSkipUpdateIfOwnerOccluded`, `ViewMode`. Output: identifiers
   only, to the scratchpad.
2. Ghidra (skill `native-code`, headless `tools/ghidra/decompile.ps1 -Game LE2`): name the two probes by comparing with
   ME1's named ones (`tools/ghidra/symbols-le1.csv`: `FSceneCaptureProbe2D::CaptureScene` `0x4EE4B0`,
   `FSceneCaptureProbeReflect::CaptureScene` `0x4EFC00`): the vtable at `0x1178F28` holds both slots (`+0x310`, `+0x400`), so
   they are two classes' tables laid end to end; find each constructor (the function that stores the vtable) and who calls it
   (the component's `CreateSceneCaptureProbe`). Record names with `-Rename ... -Record`.
3. Find who raises the pending count `+0x6C` (ME1's counterpart: `UpdateUmbraCamera` `0x4FD550`, game thread, from
   `BeginRenderingViewFamily`): once a game frame, or once a view family (then twice a frame under two Draws).

**Proves:** U1 in part (class, owner, authored rate). **If the census finds nothing** (a capture spawned by Kismet or script):
step 2's runtime listing answers it instead; go on.

## 3. Step 2: one launch that settles cause and cost (mod only, hot reload, the lock held about 10 minutes)

No host change: everything here is reflection in the mod, so it hot-reloads inside one launch.

1. A console verb `mevr captures` in `src/game/ConsoleRequest.cpp` (next to `density` and `crowd`): walk the live objects of
   class `Engine.SceneCaptureComponent` and print each one's class, owner path, `bEnabled`, `FrameRate`, `MaxUpdateDist`, the
   target's name and size, and the distance from the player. `mevr captures off <n|all>` / `on` calls
   `Engine.SceneCaptureComponent.SetEnabled` (game thread, `ue3::runtime::Call`, the function and fields through
   `ue3::FunctionRef` / `FieldRef` with their `engine/ReflectCheck` rows; `game/Spectator.cpp` already has every one of them
   for ME2). `mevr captures rate <n> <fps>` calls `SetFrameRate`. Each call once, never per tick (F5).
2. Run: prep, launch, load the autosave, `mevr god on`, the 10 s look recording looped, **world not paused** (F8).
3. Captures in rounds, alternated, 12 s each, through `tools/perf-probe.ps1 -Tag`: captures as the game has them; all off; only
   the big one off; the big one at half and at a third of its rate. Two rounds each.
4. Read each with `occ-split.py` (heavy and light counts, draws per render) and `perf-probe.py` (late frames, over %, p99,
   render work).
5. A snapshot pair at the player's place, captures on and off (`tools/snapshot.ps1`), and `perf-picture-diff.py`: is the
   capture's picture on screen, and what does the surface show with it off (U3).

**Proves:** the cause, if "all off" removes the alternation (heavy frames from about half to about none) and the late frames
with it; U3. **If the alternation stays with every capture off**, K3 is not the whole story: go to section 6.

## 4. Step 3: why it alternates and how often it renders (host counters, one relaunch, only if step 2 says the capture is the cause)

Needed only to choose between the fixes in section 5, so skip it if step 2's rounds already choose.

1. A passive hook on the capture thunk for ME2: `row::kCaptureScene` (`0x329B90`) is in `engine/Addresses.hpp` and ME1's
   `CaptureSceneHook` (`plugin/RenderLevers.cpp`) shows the shape. Install only a counting hook under its own gate, not the
   capture group (its `sceneCaptureVerified` is still unread on ME2, F3). In it: SEH around everything, read only.
2. New frame-probe counters (`core/vr/FrameProbe.hpp` `OcclusionCounter`, as 589eafcb added the others): captures run, draws
   inside captures, and both split by the eye render they were nested in (`t_renderIndex`); marked instances split by
   commander index (`kCommanderIndex`), so a capture's marks stop counting as an eye's (U5).
3. Log once per distinct probe: its vtable, target size, `+0x70` (1 / FrameRate), `+0x6C`.
4. One capture of the fight. Read: captures a frame (1 or 2: U4), their draws on heavy and light frames (U2), and whether
   the floods' marks are commander 1's (U5).

## 5. Step 4: the fix, chosen by what steps 2 and 3 show

Each is a `[Performance]` lever with a per-game default in `plugin/RenderLeversTable.hpp`, built as a shared rule (a capture
is a capture on every game), measured by `tools/perf-matrix.ps1` in the fight at 2064 and at 5232, with a picture pair. A
default that changes what the player sees needs the owner's yes.

| If the runs show | Fix | Picture cost | Risk |
|---|---|---|---|
| The capture's surface is off screen or far away during the fight | Hold captures whose owner is out of view or beyond a distance (the engine's own `MaxUpdateDist` / owner-occluded switches first; our rule only if they are absent on ME2) | none while unseen; a stale picture for a frame on return | low |
| It renders once an eye and its picture does not depend on the eye (a 2D capture: a monitor, a hologram) | Once a frame: the second eye's call returns without rendering | none | low; needs step 3's count |
| It renders once an eye and depends on the eye (a reflection) | One render from the head's centre for both eyes | reflections lose stereo depth | owner's call |
| It is heavy on alternate frames because its visibility answers are unready every other frame (draws everything) | Give the capture's commander held visibility, as the eyes have (`core/vr/HeldVisibility`), or wait for its queries | none | medium: the eyes' version took three rounds (research/125 7d-7e) |
| None of the above removes enough | Lower its rate to a fixed share of the display's, and never start it on a frame already in a flood; smaller target; no dynamic shadows in the capture | a choppier or coarser picture on that surface | owner's call |

Verification for any of them: the fight's late frames a round (128 at 2064 now), over %, p99, the heavy-frame count from
`occ-split.py`; the picture pair; ME1 and ME3 unchanged by compiled code (the lever's default off there until measured);
`tools/build.ps1 -Tree build-trilogy -Test` and `-Tree build-mono`; docs/systems/performance.md and research/125 7h.

**After the fix**, measure what the floods alone still cost (K2). If U5 holds (the capture's marks in the eyes' books), the
commander split in step 3 fixes them too; if not, they are their own problem, parked with the numbers.

## 6. If the capture is not the cause (step 2 fails)

In order, cheapest first:

1. The frame's structure: for every hooked scene render, log its family's view count, target size, draws and whether it sat
   inside a capture. The unsampled runs show a light frame's first render drawing only about 340 (`pev-occ-base2`, frames 7 and
   9) while the sampled run shows 1,200: one of the two is not an eye's whole render, and nothing yet says which.
2. Halcyon's second Draw (`[SFR] Draw replay`, `src/halcyon/le2`): whether both Draws run every frame.
3. The commander's flags after all (7h's first reading): log `+0x34` / `+0x38` of commander 0 at the base pass's entry.

## 7. Failure points, for whoever debugs this later

| # | Symptom | Likely cause | Check | What to do |
|---|---|---|---|---|
| F1 | `mevr captures` lists nothing, yet `0x6F9970` still shows in the stacks | The capture is not a `SceneCaptureComponent` subclass the walk matched, or lives in a streamed level loaded later | Walk by `IsA` of the base class; rerun after the fight starts | Take the probe's owner from step 3's hook instead |
| F2 | The census and the runtime list disagree | Kismet toggles captures; the census reads authored values | Trust the runtime list | Note which sequence toggles it |
| F3 | The game freezes with no crash report after the host hook goes in | A fault inside a render-thread hook (gotcha `render-thread-fault-hangs-the-game`) | First-chance lines in `LE2MEVR.log`; `tools/game-watch.ps1` | SEH in the hook; never enable the whole capture group on ME2 before its final pass is read |
| F4 | A crash in script after `captures off` | `SetEnabled` called off the game thread, or through an LExSDKv2 wrapper | `process event: off the game thread:` in the log | Console verbs already run on the game thread; call only through `ue3::runtime::Call` |
| F5 | The rate change does nothing, or the capture renders every frame after we touch it | Each `SetEnabled` / `SetView` / `SetFrameRate` re-attaches the component and makes a new probe whose last render time is 0 (research/47 "Why FrameRate didn't throttle") | Step 3's per-probe log shows a new probe each time | Set once per component, and again only after a level change |
| F6 | The fix works until a door or a level change, then the bursts return | Streaming made new components | `mevr captures` after the change | Reapply on level change, as `game/Reflections` does its pass |
| F7 | A black, frozen or stretched surface in the level | A held capture's target keeps its last picture, or its clear colour if it never rendered | The snapshot pair of step 2 | Let it render once when it comes into view; never hold a capture that has not rendered yet |
| F8 | The capture costs nothing in a measurement | The world was paused: a rate-gated capture compares world time, which stands still | `mevr state`; the probe's draws per render | Measure unpaused, with `mevr god on` |
| F9 | Heavy and light frames come 7 to 1 instead of 1 to 1 | The stack sampler suspends the render thread and changes the rhythm | Compare with an unsampled capture of the same launch | Classify frames inside each capture only; never carry a sampled run's split to an unsampled one |
| F10 | A render's draws look too small, and "outside" draws too large | The per-render counters are booked when the render ends: a render that began before the first eye's capture shows there as "outside" | `occ-split.py seq` | Book at the render's start as well before relying on halves |
| F11 | Flood numbers move when captures are turned off | ME2's `instanceCallAlsoKeepsBooks` is unverified: every visible-instance call counts as a mark, the capture's commander's included | Step 3's split by commander index | Key held visibility on commander 0 only |
| F12 | The fix measures well and the owner sees no change | The owner's settings hold `[Stereo.LE2] alternateFrameWarp = 5` (Hybrid Stereo), which did not run in the measured fights; why it did not is unread. Hybrid renders one whole eye and a near pass each frame, so the capture's share differs | `[AFW] mode=` lines in `MELE2VR_Log.txt` | Find out which mode the owner plays in, and measure in that mode too |
| F13 | Rounds of one setting differ more than the settings do | The fight drifts (enemies die, the squad moves); a build or test ran during a capture; the fake headset fell to 31 fps with the GPU at its idle clock | `perf-matrix`'s spread and `compilers`; gotcha `fake-headset-thirty-fps-gpu-idle-clock` | Alternate rounds, reload the autosave between pairs, compare inside one stretch |
| F14 | The run will not finish or restore | fpsVR starts with Steam and starts SteamVR, which blocks `finish.ps1`; the lock's 30 minute cap | `tools/mevr-status.ps1` | Close fpsVR and SteamVR, run `finish.ps1` again; `run-lock.ps1 -Extend` only after a step just answered |
| F15 | cmake fails before compiling anything | PATH longer than 8,191 characters in this session's shell | the error names cmd.exe | Deduplicate PATH before `tools/build.ps1` |
| F16 | The capture is gone and the alternation is not | K3 was one sampled capture; the cause is elsewhere | Step 2's "all off" rounds | Section 6 |
| F17 | A lower rate makes the bursts rarer but as tall | A rate cap spreads the cost in time, it does not shrink a render | late frames a round stay proportional to the rate | Prefer the fixes that remove a render (out of view, once a frame) over the ones that space it |

## 8. Order, cost and stops

Step 1 (offline) and step 2 (one launch) come first and decide everything: about an hour together, one game run. Stop and
report after step 2 if the fix needs a picture trade (rows 3 and 5 of section 5): that is the owner's decision, with the
snapshot pair and the numbers. Steps 3 and 4 follow only on a cause confirmed in step 2.

## 9. What the runs found (2026-12-09)

All on the fake headset (mevrfake driver, PS VR2 profile, 90 Hz), the owner's Freedom's Progress fight autosave, `mevr god
on`, 2064 x 1160 an eye, no DLSS, the 10 s look recording looped, this worktree's `build-trilogy` (hot-reload host).

**Step 1 (offline census, `game-data-census` skill, scan kept in the scratchpad).** The levels the save streams hold two
scene captures. One is a `SceneCaptureReflectComponent` on a `SceneCaptureReflectActor` in `BioA_ProFre_500IlluMan` (the
Illusive Man's office, loaded during the whole mission for its holographic call): target the office floor's render target,
`FrameRate` 60, `bSkipUpdateIfTextureUsersOccluded` 1, `MaxUpdateDist` 0. The other is a `SceneCapture2DComponent` in
`BioD_ProFre_501Veetor` at rate 15 (Veetor's monitors). The reflect probe's CaptureScene (`0x6F9970`, vtable slot
`0x1179328`) is the function the stacks found nested in the eyes' renders.

**Step 2 (session `20261209-185043-697-LE2-cap-fight`).** A console verb, `mevr captures` (`game/ConsoleRequest`, ME2 and ME3:
list, `on|off <i|all>`, `rate`, `maxdist`, `skip owner|users`), listed both live captures with their owners' distance from the
player: the office floor 332 m away, Veetor's 554 m. Switched off by its own `SetEnabled(false)`, the office capture took
the heavy frames to none, draws from 3,250-3,700 a frame to about 2,600, the render thread's p99 work from
11.5 to 8.2 ms, and the late frames from 57 to 1 a 12 s capture. Veetor's capture made no measurable difference.
`MaxUpdateDist` 100 m written and re-attached through `SetFrameRate` changed nothing (ME2 ignores it, or the reattach does
not reach the render thread's copy; not followed further). So the cause is the office reflection at 60 a second: at 90 Hz
a frame comes 11.1 ms after the last, short of the gate's 16.7 ms, so it renders on every other frame (the strict
alternation), and a frame is late when an Umbra flood lands on a frame that also carries it. The 7 to 1 rhythm under the stack sampler is its rate gate at the sampler's slower
frames.

**Step 3 skipped**: step 2 named the cause and its cost; the host counters would only have restated it.

**Step 4: the fix, `game/CaptureHold`** (every game, the mod's tick, game thread). It finds the live
`SceneCaptureReflectComponent`s (a sliced walk of the object list every 3 s, class defaults and templates skipped, kept as
`ue3::Kept`), and four times a second measures the distance from each one's owner (the actor on the mirror) to the player's
camera and pawn, the nearer of the two. Past `[Performance] captureHoldM` metres it switches the capture off with
`SetEnabled(false)`; within 80% of that it switches it on again (the engine renders a re-attached capture at once). It only
ever switches on what it switched off. 2D, cube and portal captures are left alone: their owner is the camera, not the
surface that shows the picture, so their distance proves nothing. `mevr captures hold` prints the setting and each capture's
state. Session `20261209-190214-008-LE2-hold-fight`, `tools/perf-matrix.ps1` with `captureHoldM` 0 against 100, two rounds of
12 s each, alternated:

| | captureHoldM 0 (r1, r2) | captureHoldM 100 (r1, r2) |
|---|---|---|
| late frames a capture | 64, 64 (6.3%) | 2, 0 |
| frames over the period | 2.2%, 3.6% | 0.0%, 0.0% |
| frame interval p99 (matrix median) | 22.19 ms [22.15..22.23] | 11.51 ms [11.49..11.53] |
| render work median / p90 / p99 | 5.52 / 7.55 / 11.74 ms | 4.87 / 7.09 / 8.39 ms |
| GPU median / p90 | 4.35 / 7.14 ms | 4.01 / 5.97 ms |
| draws median a frame | 3,341 [2,908..3,774] | 2,891 [2,596..3,186] |
| scene renders a frame | 5.05 | 4.32 |

The module held and released the capture four times by the setting (`4 holds, 3 releases`, the last hold at the end of the
run), each within the 5 s the script allowed. **The picture**: with the world paused and the head held still (the same yaw
as the 18:53 snapshot), the left eye with the hold on, off and on again differ in 0.001% of pixels (mean difference 2.3 of
255, noise): the office floor is never seen from the fight. The black wedge in the 18:53 "on" snapshot did not appear at
this yaw in any of the three; it was near-camera geometry at another head angle, not the capture.

**The default** (the owner, 2026-12-09): 100 m on ME2; ME1 and ME3 stay at 0 (off) until a level of theirs is measured.

**Every planar reflection in the three games** (the scanner's class dumps of `SceneCaptureReflectComponent` and
`SceneCaptureReflectActor` over each game's BioGame, base and DLC; the outputs in the scratchpad). Distances are the captures'
own `MaxUpdateDist`, the designers' limit past which the engine is meant to stop updating them; "none" means unlimited.

| Game | Captures | Where, and their own limits |
|---|---|---|
| ME1 | 19 | the Citadel (STA20, STA30, STA60, STA70: floors, a hallway, a wall, a glass; 20-62.5 m), Noveria (ICE20, ICE50: a plaza and a lab's wet concrete; 30-40 m), the Normandy SR-1 (NOR10: four walls 20-25 m, a window with none but a 10 m view override), Eden Prime's pond (PRO10_01, 70 m), the Saren fight's floor (END70, off until its script turns it on, 45 m) |
| ME2 | 9 | the Illusive Man's office floor in four levels (Nor_600 50 m; ProNor_600, ProCer_350 and ProFre_500 none), the Normandy SR-2 (Nor_000: a glass 25 m, a cabin mirror 3.75 m and a second with none; Nor_105's conference table 15 m), Jack's mirror (JunCvL_210, 35 m) |
| ME3 | 12 | the Citadel apartment's five mirrors (CitApt, off until their script turns them on, 14-30 m), the Normandy's cabin mirror (3.75 m), fish tank (32.5 m) and conference table (22 m), Earth's hearing room floor (ProEar_200, none, 60 a second) and its ruined copy (ProEar_210, 50 m), Leviathan's dark room floor (Lev004_280, none) |

What it says:
- Every surface is a floor, wall, mirror, glass, table or pond of one room: none is near 100 m across, so a 100 m hold can
  never freeze a surface the player stands near. The risk raised before the default (a huge mirror whose centre is far while
  its edge is close) does not exist in these games.
- The hold matters where a capture has no limit of its own and its level stays loaded while the player is elsewhere: ME2's
  three office floors (ProFre_500 is the fight measured here; ProNor_600 and ProCer_350 are the prologue's), and on ME3
  Earth's hearing room floor (60 a second, the prologue) and Leviathan's dark room. Those two are ME3's candidates for a
  measured run.
- **ME1**: every capture but the SR-1's window has its designers' limit, all inside 100 m. If ME1's engine honours
  `MaxUpdateDist`, a 100 m hold changes nothing there; it matters only if the engine ignores it. The ME2 test cannot settle
  that (writing 100 m then re-attaching through `SetFrameRate` changed nothing, which may only mean the re-attach kept the
  old value [verify]). One ME1 run on the Citadel or the SR-1 settles it: `mevr captures` (on ME1 too since this change)
  lists each live capture with its distance; one rendering past its limit is the case for ME1's default. The module itself
  uses the same rows on ME1 (`engine/ReflectCheck`: the class, `bEnabled`, `Owner`, `SetEnabled` and its `bEnable`), so it
  should run as on ME2. That run follows.

**ME1, measured** (session `2026-12-09_19-48-24-hold-me1`: `tools/fake-headset-session.ps1` on the mevrfake PS VR2 profile,
this worktree's `build-mono`; John02_89, the Presidium, through the career's quicksave; perf-matrix `captureHoldM` 0 against
100, two rounds of 12 s under the look replay). Four reflections were live and on: STA70_00's two floors (607 and 639 m off)
and STA20's car and shop floors (160 and 125 m), each at a rate of 1000, not their packages' 60: Halcyon's own ME1 fix
(`src/halcyon/le1/pchud.cpp`, `kReflRateTarget`) raises every reflection capture to render every frame, as our
`game/Reflections` does when the host does not own VR. The module ran first time: at 100 m it held all four and gave them back
each round (`8 holds, 8 releases`). And it changed nothing that shows: draws a frame 3,095 [2,628..3,562] off against 3,070
[2,704..3,435] on, render work p99 11.46 against 11.05 ms, over the period 2.1% against 1.0%, no late frames in either; the
rounds swing by 900 draws whatever the setting (the look's phase through the Presidium). Every one of the four is past its
designers' `MaxUpdateDist` (40-62.5 m), and ME1's engine honours it: they were not rendering. So on ME1 the hold has nothing to
take at this place, and its default stays 0.

**ME3, measured** (renderer preview stretches on the mevrfake PS VR2 profile, this worktree's `build-trilogy`).
- Session `20261209-195320-714-LE3-hold-me3`: the citadel-gameplay fixture, then by console each map the census names.
  `open BioP_ProEar` stopped on its opening titles (no squad screen to finalize) and stayed in game mode 7, but its two
  reflections were live: the hearing room's floor (ProEar_200, rate 60, no limit) 162 m from the camera and its ruined copy
  (ProEar_210, rate 1000, limit 50 m) 168 m off. `open BioP_Lev004` streamed no reflection at its start (Leviathan's dark room
  is a later level; only a 2D capture, off), `open BioP_Nor` none (the cabin and the conference room stream later).
- Session `20261209-200111-889-LE3-hold-me3b`: the second career's Save_0001 (the prologue, Shepard on foot) loads with the hearing
  room's floor live, on, rate 60, 155 m off. perf-matrix `captureHoldM` 0 against 100, two rounds of 12 s under the look
  replay:

| | captureHoldM 0 (r1, r2) | captureHoldM 100 (r1, r2) |
|---|---|---|
| late frames a capture | 150, 123 (16.2%, 12.9%) | 1, 4 |
| frames over the period | 5.9%, 4.2% | 0.0%, 0.1% |
| frame interval p90 / p99 (matrix median) | 21.20 / 22.20 ms | 11.27 / 11.53 ms |
| render work median / p90 / p99 | 6.33 / 10.29 / 12.01 ms | 5.12 / 6.56 / 7.71 ms |
| GPU median / p90 | 5.20 / 9.64 ms | 4.31 / 5.89 ms |
| draws median / p90 a frame | 3,362 / 6,407 | 2,463 / 3,713 |

  The same mechanism as ME2's fight, larger: a floor with no limit of its own, at 60 a second, rendered every other frame
  from 155 m away.
- Session `20261209-200458-051-LE3-hold-me3c`, the picture: the same save, the world paused, the head held at yaw 0, 90, 180
  and -90; at each, the left eye with the hold on, off and on again. On against off differs in 0.002-0.012% of pixels (mean
  difference 2.6-3.0 of 255), on against on in 0.001-0.012% (2.6-2.9): the same noise. The hearing room's floor is not seen
  from where the save stands Shepard.

ME3's default: 100 m since the owner's yes the same day, as ME2's.
Leviathan's dark room and the Normandy's reflections were not live where their maps open, so they are not measured; the
hold only acts on them past 100 m, and they are rooms of their own.

**What is left.**
- The way back: the hold is released within 80% of the distance. While a capture is held the module checks every tick
  (four times a second otherwise), so when ME2 moves the player into the office for the Illusive Man's call (a 332 m jump in
  the same persistent world, F7) the capture is switched on in the tick the player arrives, and the engine renders a
  re-attached capture at once. At worst a frame or two of the floor shows its last picture, inside the call's own transition
  and on the cinema screen by default. Not run as its own test (it needs the fight finished, for a frame or two at most);
  notes/headset-checklist.md has it as a thing to notice in passing.
- Whether ME2's engine honours `MaxUpdateDist` at all: ME1's does (above), so ME2's runtime write probably did not reach the
  probe [verify]. If it does, the hold matters on ME2 only for the three office floors without a limit, which is where it was
  measured.
- U5 (the floods' own cost once the capture is gone): the remaining late frames are 0-2 a capture, below the noise of this
  run; not followed.

## Sources

- research/125 section 7h (the measurements, the sessions' names), research/32 and research/47 (ME1's Umbra pass and capture
  probes), research/sequel-render-levers.md (ME2's rows and layouts).
- The scratch readers used here (session scratchpad, not in the repository): `occ-split.py`, `occ-seq.py`, `chain.py`,
  `capture-split.py`; the captures in `%LOCALAPPDATA%\MEVR\perf\2026-12-09_11-3*`.
- Ghidra reads of `0x3F7D20`, `0x3F80C0`, `0x6F9970`, `0x6F75C0`, `0x34BF70`, `0x348BE0` (local only; nothing decompiled is in
  this note).
