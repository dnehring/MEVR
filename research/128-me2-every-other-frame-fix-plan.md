<!-- SPDX-License-Identifier: MIT -->
# 128. ME2's every-other-frame bursts: the fix plan and where it can fail (2026-12-09)

**The ask.** The owner, 2026-12-09, after research/125 section 7h: "make a plan for how you would approach a fix and document
where you may anticipate failure points to better assist in future debugging."

**Status.** A plan. Nothing here is built. Section 1 is what the evidence says today (it corrects 7h's first reading); sections
2-6 are the steps in order, each with what it proves and what to do when it does not; section 7 lists the failure points in
one table, by symptom, for whoever debugs this later.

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

## Sources

- research/125 section 7h (the measurements, the sessions' names), research/32 and research/47 (ME1's Umbra pass and capture
  probes), research/sequel-render-levers.md (ME2's rows and layouts).
- The scratch readers used here (session scratchpad, not in the repository): `occ-split.py`, `occ-seq.py`, `chain.py`,
  `capture-split.py`; the captures in `%LOCALAPPDATA%\MEVR\perf\2026-12-09_11-3*`.
- Ghidra reads of `0x3F7D20`, `0x3F80C0`, `0x6F9970`, `0x6F75C0`, `0x34BF70`, `0x348BE0` (local only; nothing decompiled is in
  this note).
