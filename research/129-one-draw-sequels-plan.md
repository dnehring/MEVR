<!-- SPDX-License-Identifier: MIT -->
# 129. One Draw a frame on ME2 and ME3: the plan, its weak points and how each is measured (2026-12-10)

The owner (2026-12-10): "make a plan for how you would attempt the drawing both eyes in a single pass. Ideally this would be
another graphic setting option. I want you to include where it will likely struggle in your plan and how you'll measure the
weak points."

**Parked (the owner, 2026-12-10): "Let's not worry about one draw for now. I think we'll just go all in on our hybrid
rendering."** The sequels' frame-time work goes to the Hybrid (research/78-afw-trilogy-feasibility); this plan stays as the
record and is not started.

Nothing here is built. This note is the plan, written so that someone else could carry it out. It builds on:

- [research/37](37-single-pass-stereo.md): ME1's one-Draw design (`[Performance] sharePass = 5`) and every defect the
  owner found in it.
- [research/sequel-render-levers.md](sequel-render-levers.md): the sequels' addresses and layouts, and the 2026-11-16
  design "One Draw a frame on the sequels" with its recommendation "not now".
- [research/78](78-metric-stereo-multiview.md): the doorway test, Hybrid stereo, DLSS.
- [research/125](125-fake-headset-driver.md) sections 7d-7j: what the sequels' frames cost today.

## 1. What it is, and what it can and cannot buy

**Today on ME2 and ME3** the game thread calls `FViewportClient::Draw` twice a frame (Halcyon's "SFR": pass 0, then the
"replay" Draw). Each is a whole engine frame from its own eye: its own visibility, its own Umbra resolve, its own draw calls.

**One Draw** is what ME1 ships:

1. The game thread makes one Draw.
2. The host records that render's D3D11 calls from the "tail mark" (just after the Umbra resolve) to the render's finish.
3. In the finish hook the host builds the second eye's view from the first (`SynthesiseSecondView`) and re-issues the
   recorded calls with the second eye's matrices substituted (`plugin/DrawReplay`).

Both eyes are still rasterized by the GPU every frame. What goes away is the CPU work of the second engine render and the
game thread's second Draw.

**What it buys: render-thread time only.**

| | Today | Estimate with one Draw | Basis |
|---|---|---|---|
| ME1, Eden Prime's heavy cell (measured, research/37) | 11.40 ms a frame | 9.08 ms (-2.3 ms, 20%) | recording 1.1 ms, replay 1.4 ms of a 4.6 ms render |
| ME3, the Dagger fight's calm frame on the real PS VR2 | 10.1 ms of render work, about 5 ms an eye | about 8 ms (-1.5 to -2.5 ms) **[estimate]** | ME1's ratios: recording 25% and replay 30% of one render |
| ME2, Freedom's Progress, second eye's own render about 2.0 ms | 6.0 ms median | -0.6 to -1.5 ms **[estimate]** | sequel-render-levers.md "the estimates now" |

**What it does not buy:**

- **No GPU time.** At the owner's 5232 x 2944 on ME2 the GPU frame is 8.1 ms (research/125 7j) and one Draw leaves it
  there. It helps where the CPU is the limit: ME3's fights, and 120 Hz on any game.
- **Less than Hybrid on ME2.** Hybrid already takes ME2's draws from 6,000-6,500 to 3,742 a frame (research/78 "Cost on
  the PS VR2") and saves GPU as well.
  One Draw's case on ME2 is a picture with both eyes truly rendered every frame, at a smaller saving.
- **ME3 is where it pays**: its calm fight frame sits at 10.1 ms of an 11.1 ms period on the real PS VR2 (7f), and ME3 has
  no Hybrid.

## 2. What exists today

**In place (shared, compiled into all three hosts):**

- `plugin/RenderLevers` mode 5, `plugin/DrawReplay` (the recorder and replay), `core/vr/ScreenMatrix`,
  `core/d3d11/ShaderReflect`, `core/vr/OtherEyeWedge`.
- Every native address of the `sharePass` group in ME2's and ME3's tables (`engine/Addresses.hpp`, lanes R2 and R3). The
  FViewInfo stride is `0x11A0` on ME2 and `0x11B0` on ME3.
- Four of the pass hooks ran on ME2 on 2026-12-09 for the GPU stage timing (`[Performance] gpuStageHooks = 1`). They only
  timed their pass, but they prove the hook sites and signatures in the running game.
- Each eye's own off-centre frustum on the sequels (ledger R06, `MevrMetricView::ApplyEyeFrustum`). The 2026-11-16 design
  named this as one Draw's precondition; it is met.
- `LightEnvironmentShadows False` already follows the host's word that the second eye is a replay (ledger R11,
  HostServices `secondEyeIsReplay`).

**Missing:**

- `kLayout.sharePassVerified` is false on ME2 and ME3 (`plugin/RenderLeversTable.hpp`), so mode 5 stands down.
- `renderer::Capabilities().oneDraw` is false; no sequel tree has the seams (`src/halcyon/MevrSeams.h` keeps a note "Room
  left for one-Draw stereo").
- The view's plain byte ranges (`kViewPlainRanges`, `kViewCaptureRanges`) are ME1's. They must be read in each sequel's
  `FSceneView` copy constructor.
- `otherEyeWedgeVerified` is false on the sequels: its four RHI rows were read on ME1 only.

## 3. The setting

**Proposed, the owner's call:** one row in our menu, Display, replacing the Hybrid toggle:

| Stereo rendering | What it writes | Notes |
|---|---|---|
| Two renders (default) | `sharePass = 0`, `alternateFrameWarp = 0` | today's picture |
| Hybrid | `[Stereo] alternateFrameWarp = 5` | ME2 today |
| Single pass (experimental) | `[Performance] sharePass = 5` | this plan |

- **One row, three values**, because Hybrid and Single pass cannot run together: each replaces the second Draw.
- **Per game** (`[Performance.LE2]`, `[Performance.LE3]`), read at launch like Hybrid: the row says "after restart".
- **Off by default.** A default needs measurement and the owner's yes.
- **What the mode carries with it** until measured correct (section 5, weak point 2):
  - character shadows off (`LightEnvironmentShadows False`, automatic);
  - `DynamicShadows` off, by the owner's rule of 2026-11-16: an option that breaks dynamic shadows in an eye turns them off.
- **What the menu refuses at first:** Single pass with DLSS (weak point 7). The row says why, as Hybrid's does with fixed
  foveation.
- **The fallback** is ME1's: on any fault inside the replay, or three frames without a matching pass-1 record, the session
  goes back to two renders and the log says so.

## 4. The steps, each with its gate

A step's gate must pass before the next step starts. Every game run is one run-lock stretch, capped at 30 minutes.

### Step 0. Price it before building (one stretch per game)

1. **The second render's CPU today.** At each fixture (section 6), `tools/perf-matrix.ps1` under the 10 s head turn, two
   rounds. Read the frame probe's per-render columns (`#0 ms`, `#1 ms`, each render's draws) and Umbra's resolve per eye
   from `tools/perf-levers-log.py`.
2. **The ceiling, by skipping the second Draw.** Build seam 1 of step 1 alone behind a development key
   (`[Performance] skipSecondDraw = 1`): the second Draw is not made, the right eye shows the left eye's image. Measure
   the render thread again. This is the most one Draw could ever save, and it proves the game survives one Draw a frame.
   On ME1 a Draw without its Umbra resolve deadlocked, so the Draw is skipped whole, never half.
3. **Expected net** = ceiling minus recording (25% of one render) minus replay (30%).

**Gate:** the expected net is at least 1.0 ms at the fixture's median on at least one game (three times the 0.3 ms spread
of two rounds). If neither game passes, stop and record the numbers. Build first on the game that passes; if both pass,
ME2 first (its test loop is faster), ME3 straight after.

### Step 1. The seams in Halcyon's tree (host code: each change needs a relaunch)

All marked `[MEVR]`, declared once as `MevrSeams::X` in `src/halcyon/MevrSeams.h` (LE1's names moved there unchanged),
capability `oneDraw` in `plugin/Renderer.hpp`. Line numbers are the 2026-12-10 tree's; find the sites by name.

1. **Skip the second Draw.** `calcview_hook.cpp` `DrawDetour` (le2 about line 1239, le3 about 1280): while
   `g_oneDrawStereo` is set, `SfrReplayDrawSEH` is not called, nor ME2's `[NOOPRETRY]` retry (about line 1274).
   - Still count the frame as delivered: `g_sfrReplays` up, `g_sfrSkipStreak` and `g_sfrNoopReplays` to 0. Otherwise
     `me2_xr.cpp`'s `[STEREODEAD]` watchdog reports a dead second eye.
   - The Hybrid branch (`afwDraw`, le2 about line 1183) is the precedent for changing what the second Draw is.
2. **Record pass 1's view.** In `CalcViewDetour`'s SFR branch for pass 0, after `ApplyEyeOffset`, `ApplyHeadLook`,
   `ApplyFov` and the eye frustum: `RecordPass1View({final view origin, forward, delta, pass 1's off-centre frustum terms,
   mode 2})`.
   - `delta` is pass 1's camera minus pass 0's: twice the half eye distance along the view's right axis as
     `ApplyEyeOffset` used it, the floor lock's height term (`t_mevrEyeWorldZ`, research/78 "The floor lock") included.
   - A view whose CPU window cannot hold both eyes' frusta renders on the symmetric window today (research/30 9.4):
     record mode 1 there.
3. **`StereoFrameActive()`** = `DrawDetour`'s own `sfrGameplay` condition. Conversations and cutscenes on the cinema
   screen are not `sfrGameplay`, so they keep two renders.
4. **The recorder's ear.** One `Record*` call at the start of each matching hook in `d3d_capture.cpp` (`DrawIndexed`,
   `Draw`, `DrawIndexedInstanced`, `DrawInstanced`, `DrawAuto`, `ClearDepthStencilView`, `UpdateSubresource`), and
   `NotePixelShaderCreated` in the `CreatePixelShader` hook. A hook the file lacks is added.
5. **The pass-0 capture.** `SfrMaybeCapturePass0AtClear` (le2 `d3d_capture.cpp` about line 2256, le3 about 2719) copies
   the left eye at a scene-sized depth clear. With one Draw the replay must re-issue that clear, or the capture needs a
   seam the replay calls ("pass 0 is complete: copy now"). This is weak point 1.

**Gate:** both trees build (`tools/build.ps1 -Tree build-trilogy -Test`, `-Tree build-mono`); with the key off, ME1's
compiled code is unchanged and a same-pose pair on the sequel is today's.

### Step 2. The table (no game)

1. Read each sequel's `FSceneView` copy constructor in Ghidra (skill `native-code`) for the view's plain byte ranges; fill
   `kViewPlainRanges` and `kViewCaptureRanges` for strides `0x11A0` and `0x11B0`.
2. Re-read each pass function's signature in the sequel's own code (never assumed from ME1).
3. Read the four RHI rows of `otherEyeWedge` on each sequel (ME1's are `0x99A000`, `0x99DEB0`, `0x99E060`, `0x9A03F0`);
   each gets a pattern in `engine/Addresses.hpp` (`tools/rva-patterns.py`).
4. `sharePassVerified` is set only in the try build (`-DMEVR_RENDER_LEVERS_TRY=ON`) until step 5 passes.

### Step 3. The first frames (fake headset, PS VR2 profile)

1. Launch with `sharePass = 5`. Read the levers' 10 s line: second eyes replayed, records matched, "second renders Halcyon
   still made" 0, faults 0.
2. One snapshot (`tools/snapshot.ps1`): the left eye is pass 0, the right eye is the replay, and they are a stereo pair
   (`tools/stereo-check.py`: far scenery's disparity within 2 px of the two-render pair's at the same pose).
3. The world paused, the head held: the replayed right eye against the two-render right eye (`tools/eye-diff.ps1`,
   `tools/perf-picture-diff.py`), against the difference of two two-render shots (the scene's own noise).

**Gate:** a correct stereo pair for 10 minutes under the stick-run replay with no hang, fault or fallback
(`tools/game-watch.ps1 -Watch -AlertsOnly`).

### Step 4. The picture's weak points, one class at a time (section 5)

Each gets its fixture, its number and its stop condition. A defect that cannot be corrected is switched off with the mode
(as ME1's character shadows are) and shown to the owner as a snapshot pair.

### Step 5. Timing, three ways

At each fixture, `perf-matrix` alternating **two renders, Hybrid (ME2), single pass**, three rounds of 20 s under the head
turn, then the stick-run replay.

- First on the fake headset (CPU work, draws).
- Then on the real PS VR2 on the desk (`prep.ps1 -RealHeadset`). The fake does not reproduce ME3's lateness (research/125
  7i), so late frames are judged only there.

**Gate (all three):** the net render-thread saving exceeds the rounds' spread at the median and at p90; late frames are
not worse; the GPU span is not worse by more than the spread.

### Step 6. The other game

The same seams in the other tree, its own table, steps 3-5 again. ME3 adds its flare correction
([research/le3-flares-and-window](le3-flares-and-window.md)) to weak point 4.

### Step 7. The option

The menu row, `docs/systems/performance.md` and `stereo-and-image.md`, the trilogy plan's T08 and the ledger's R02-R05,
a line in `notes/headset-checklist.md`. `sharePassVerified` set for good. Default stays two renders until the owner's look.

## 5. Where it will likely struggle

Ranked by how likely each is to decide the outcome. "ME1" cites what already happened there.

### Weak point 1. The eye images never separate (the pass-0 capture)

- **Why.** ME2's rule is stricter than ME1's: a pass opening is two scene-sized depth clears, and the left eye is copied
  at exactly the second opening of a present (`g_pass0Anchor`, `g_sfrClearRunLen`, `g_sfrPassOpens`). If one of those
  clears is issued before the tail mark, the replay has only one and the copy never fires. ME2 also has its own HDR
  float swap chain.
- **Symptom.** Both eyes identical (`[STEREODEAD]`), or the right eye stale.
- **Measure.** With `[CLEARMAP]` diagnostics on, log where the tail mark falls among a pass's clears, before writing the
  capture. Then step 3's snapshot pair, and `tools/eye-burst.ps1 -Count 8` for eight consecutive frames (a capture that
  fires on some frames only).
- **If it fails.** Start the tail earlier on that game, or give the capture its own seam. If neither works, stop: no
  second eye, no feature.

### Weak point 2. Shadows in the replayed eye (the owner's stated worry)

- **Why.** UE3 rebuilds positions from the depth buffer through CPU-made matrices (`ScreenToShadowMatrix`,
  `ScreenToWorld`). The replay's matrix substitution does not match those products.
  - ME1: the right eye's character shadows slid with the head (2026-11-11).
  - ME1: the correction (`core/vr/ScreenMatrix`) did not reach them in the game: 0.2 draws a replay corrected, the
    self-check failing (2026-11-13). They are off under replay to this day, and the cause was never found.
  - The sequels show both kinds of shadow correctly today, because each eye is a full render. So this is a visible loss
    unless fixed.
- **Measure, in this order:**
  1. Whether the sequels' shaders take those constants at all (ledger R04, never determined): the levers line's
     `screen-space matrices: N pixel shaders take one`, at a lit place.
  2. A fixture with a character's shadow on a lit floor, the world paused, the head held at three lateral offsets
     (0, 3, 9 cm; `make-look-recording.py` with the headset's `--eye-fovs`). For each eye: the screen distance from the
     shadow's contact point to the caster's feet. In a correct eye it is the same at every offset. Compare two renders
     against single pass, shadows on in both.
  3. `perf-picture-diff.py` on the right eye, single pass against two renders, cropped to the shadow, against two
     two-render shots' noise.
- **The fix to try.** The per-draw comparison research/78 proposed and nobody ran: find the draw that first darkens a
  receiver patch, compare its constants in two renders and in the replay. A fix here would also give ME1 its shadows back.
- **If it fails.** The mode ships with those shadows off. The owner sees the pair with and without before deciding.

### Weak point 3. Things only the second eye should see

- **Why.** The first eye's visibility decides what both eyes draw.
  - **The outer wedge.** The second eye's outer band is outside the first eye's frustum: 26% of a Quest 3 eye, a third
    of a PS VR2 eye. ME1 players saw "aggressive culling" turning right until `otherEyeWedge` (2026-12-01).
  - **A doorway's edge.** Something hidden from the first eye but visible 6.3 cm to the side. ME1's lamp-behind-a-doorway
    test found no missing draw (research/78, 2026-12-05). That is one fixture, on ME1.
  - **The sequels' Umbra answers** arrive later than ME1's on a wired headset (research/125 7b), so more reads are unready.
- **Measure.**
  - Six still-head yaws 60 degrees apart with the PS VR2's and the Quest 3's frusta, the world paused: the right eye's
    outer strip, single pass against two renders, as mean absolute difference against the two-render pair's own noise
    (ME1's method, research/37 "the other eye's wedge").
  - The doorway runbook of research/78 on one sequel doorway: three held lateral poses (both eyes blocked, right eye just
    clear, both clear), the exposed width in pixels.
  - The levers line's wedge counts (queries marked, reads answered visible).
- **If it fails.** Port `otherEyeWedge` (step 2 item 3). A missing draw inside both frusta that the query hook cannot
  reach is the end of the query-only route (research/78 says so); report it with its fixture.

### Weak point 4. Screen-space work done for the first eye

- **Why.** Anything the CPU places on screen for one eye is replayed verbatim.
  - Lights' scissor rects. ME1's Eden Prime fire flickered (fixed by whole-viewport rects); the sequels have their own
    per-eye scissor fix (`scissorToEye`, research/102), which the replay must not undo.
  - Lens flares and sun sprites. ME3's per-eye frustum relies on a flare correction.
  - Camera-facing particle quads and the translucency sort order.
  - Fog, reflections and larger constant buffers that stay the first eye's.
- **Measure.** One paused pair per family, right eye against the two-render right eye:
  - a light through a doorway (research/102's oracle save);
  - a flare (ME3);
  - a fire or biotic effect 5 m away;
  - the Incendiary Ammo flames at the gun (yesterday's Hybrid fixture). Near effects are the sensitive case: a
    camera-facing quad 40 cm away, drawn for an eye 6.3 cm to the side.
- **If it fails.** Each family is fixed in the replay (as ME1's scissors were) or listed as a known difference with its
  snapshot.

### Weak point 5. One view state for both eyes (temporal effects)

- **Why.** The sequels give each pass its own `FSceneViewState`, so motion blur, eye adaptation and occlusion history do
  not mix between eyes. With one render there is one state, and the second eye replays the first eye's post-processing
  with the first eye's history. Motion blur already bit this project three times under three names
  (gotchas/motion-blur-in-stereo).
- **Measure.** Under the 10 s head turn and under a fast +-30 degree sweep, `eye-burst.ps1 -Count 8`, then a small script
  over the burst's images: each eye's sharpness (gradient energy) as a ratio right over left. It must match the
  two-render ratio within its noise. A smear
  in the right eye only shows as a lower ratio while turning and an equal one while still.
- **If it fails.** The offending effect is off under the mode (the game's motion blur is already off in VR).

### Weak point 6. The recorder costs more than it saves

- **Why.** Recording copied 7 MB of per-draw constants a frame on ME1 (19,000 entries). ME3's fight draws 3,000-3,700 an
  eye and bursts to 7,600. The dynamic buffer rings can wrap inside the tail at that size (ledger R05). And the replay
  runs inside the finish hook, so a burst frame pays its burst twice in one place.
- **Measure.** The levers line's recorder counts (entries, bytes, ring wraps), `tools/sample-render-thread.ps1 -Under
  <the finish hook>` for the recording and replay shares, `tools/perf-spike-stacks.ps1` for the slow frames. Then step 5's
  gate at p90 and p99, not only the median. `replayElide` (research/118) is already on by default, so there is no easy
  second lever on the recorder.
- **If it fails.** Step 5's gate fails; the work is shelved with its numbers.

### Weak point 7. Everything else that lives in a frame

- **Scene captures.** Mirrors and reflections, the scope's capture, Veetor's monitors: a scene render that is not an eye
  render must take no eye index and must not be replayed (ME1 needed a fix for the scope, 2026-10-27). Measure: a mirror
  in view (`mevr captures` lists them), the sniper's scope (`sights.ps1`), the levers line's render counts.
- **DLSS.** It wants each eye's jitter, depth and motion guides from that eye's own render. Refused in the menu at first;
  a later step of its own.
- **Held visibility** keeps its sets per render index. With one render it has one set, which is its simple case, but the
  budget then governs both eyes' draws at once: re-measure the Dagger fight's bursts.
- **The depth layer, the HUD panel, the UI mirrored into pass 0's image, our quads**: each checked once in step 3's
  snapshot (the HUD pixel-identical in both eyes, as today).
- **Runtimes.** Virtual Desktop draws on its own device; Halcyon's context hooks now leave it alone (research/78), and
  the recorder's ear sits in the same hooks: a Virtual Desktop session is part of the owner's look.

### Weak point 8. Stability

- **Why.** A fault on the render thread is silent: the engine's guard ends the thread and the game hangs with no report
  (gotchas/render-thread-fault-hangs-the-game). ME1's first one-Draw runs hung three times from one bug: reading the
  renderer's views after `Render` returned. A Draw without its resolve deadlocks Umbra's command ring. ME3's renderer is
  the newer host.
- **Measure.** The 10-minute soak of step 3, then 30 minutes in each fixture before the option is offered. First-chance
  lines and fallbacks counted in the log; `crash-triage` on any hang.
- **Guard.** The replay runs inside the first render's finish hook, wrapped in SEH that turns the mode off for the
  session.

## 6. The measuring bed

**Timing fixtures (scripted, existing):**

| Game | Fixture | How |
|---|---|---|
| ME2 | the owner's Freedom's Progress fight autosave, god on | `load.ps1`, `mevr god on` |
| ME2 | Save 4, the pistol drawn (Hybrid's fixture) | `load.ps1` default |
| ME3 | Firebase Dagger's fight | Save 31, then `me3-combat.ps1` |
| ME3 | Earth's prologue | the second career's Save_0001 |

**Picture fixtures (to make, step 4):** a lit floor with a character's shadow, a doorway with a lit object behind it, a
mirror, a flare, a fire. Each is a save plus a pose recording, kept under `%LOCALAPPDATA%\MEVR` (game data, never committed).

**Headsets:**

| Bed | Good for | Not for |
|---|---|---|
| The fake headset, `mevrfake`, profiles `psvr2` and `quest3-steamvr` | every picture comparison (paused world, held poses); render-thread work; draws | late frames on ME3 (not reproduced, 7i) |
| The real PS VR2 on the desk, nobody wearing it (`prep.ps1 -RealHeadset`) | late frames, the GPU hold, the final timing gate | motion judgement |
| The owner in the headset | pop-in and shadows while turning; comfort | numbers |

**Tools:** `perf-matrix.ps1` (rounds and spread), `perf-probe.py` (per-render draws, GPU stages), `perf-levers-log.py`
(the levers' counts), `snapshot.ps1`, `eye-diff.ps1`, `eye-burst.ps1`, `stereo-check.py`, `perf-picture-diff.py`,
`sample-render-thread.ps1`, `perf-spike-stacks.ps1`, `game-watch.ps1`.

**What the owner would be asked to look at** (after step 5 passes): a fight while turning (anything appearing late at the
right edge), a lit room with people (shadows in both eyes), a doorway while leaning, effects at the gun, the scope.

## 7. Failure points, for whoever debugs this later

1. **No second eye replayed, "N frames without pass 1's record".** The renderer's copy of the view is not byte-identical
   to the game thread's: match the newest record within 50 UU, never by float equality (ME1, 2026-10-25).
2. **A hang within seconds of the replay starting, no crash report.** A render-thread fault: look for first-chance lines
   in the mod's log. ME1's was `SynthesiseSecondView` reading the freed view array after `Render` returned; the replay
   must run inside the finish hook.
3. **The game thread blocked in Umbra's command-ring writer.** A Draw ran without its resolve. Skip the second Draw
   whole.
4. **`[STEREODEAD]` in Halcyon's log.** The counters of step 1 item 1 were not fed, or the pass-0 capture never fired.
5. **A black or sheared right eye for one frame at a pose jump.** Seen once on ME1, never chased; watch for it in
   `eye-burst`.
6. **A second scene render "Halcyon still made".** The flag was read late or a capture took an eye index.
7. **Shadows right in a still pair, wrong when the head moves.** A still pair cannot show a screen-space matrix error
   along the view axis: use the three lateral offsets.
8. **A lever that "changed nothing".** `[Stereo]` keys are read once at launch (`depth_layer::LoadSettings`); ME3's preview
   stretch protects its mod ini, so one launch per setting there.
9. **`make-look-recording.py --eye-fovs=...` with `=`** writes the symmetric default silently; the value goes after a
   space. The `[MEVR-STEREO]` plan line's `runtime FOV` says which eyes the replay had.
10. **Numbers from the fake headset's ME3 fight** say nothing about lateness; only the real headset does.

## 8. Order, cost and stops

| Step | What | Rough size | Stop if |
|---|---|---|---|
| 0 | price it; the skip seam | one working session, a stretch per game | expected net under 1.0 ms on both games |
| 1-2 | the seams and the table, first game | the largest part: two to three sessions | the trees cannot keep ME1 unchanged |
| 3 | first frames | one session | no separate eye images (weak point 1) |
| 4 | the picture, by class | open-ended; budget one session a class | a class has no fix: off with the mode, the owner decides |
| 5 | timing, three ways, fake then real PS VR2 | one session | the gate fails: shelved with its numbers |
| 6 | the other game | about half of steps 1-5 | as above |
| 7 | the option and its docs | half a session | |

## 9. Questions for the owner

1. **The menu row**: one "Stereo rendering" row with Two renders / Hybrid / Single pass, replacing the Hybrid toggle?
2. **Shadows**: if the replayed eye's character and dynamic shadows cannot be corrected, is the mode worth offering with
   them off, as on ME1? The snapshot pair would come first.
3. **Which game first**: step 0 decides by the numbers; with both passing I would build on ME2 and move to ME3 at once,
   since ME3 is where it pays.

## Sources

- research/37 (the one-Draw design; 2026-11-06, 11-11, 11-13 and 12-01 QA), research/35 attempts 44-48.
- research/sequel-render-levers.md: "8. One-Draw stereo", "One Draw a frame on the sequels: the design",
  "the recommendation", "Per-eye frustum and one Draw: the estimates now".
- research/78: "What MEVR already buys with One Draw", "December 5 doorway and AFW results", "Cost on the PS VR2".
- research/125 sections 7b, 7d-7j; research/118 (recorder census); research/102 (lights' scissor rects).
- docs/trilogy-parity-ledger.md rows R02-R06, R11; docs/trilogy-plan.md T08.
