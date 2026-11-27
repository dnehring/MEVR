# 22: LE1 VR performance: where the frame goes, and what could speed it up (2026-10-22)

**Question (user, 2026-10-22).** LE1 is heavy in VR: even the RTX 4090 barely keeps up, though
the game runs fine flat. What can make it faster?

This builds on [16](16-performance.md) (2026-10-08, Quest over Steam Link), which found that
neither the GPU nor the game thread looked like the limit and blamed the focused-session stall,
Halcyon's depth capture and the cutscene cap. Those three are dealt with (`mirrorPresentEvery =
2`, depth pop off, `depthPopKeyEnabled = 0`); the game is still slow. Sources: today's and
yesterday's logs (Halcyon's, ours, SteamVR's), the deployed ini files, Halcyon's and our source.
Web sources are at the end and in [sources.md](sources.md). **[inference]** marks our reasoning,
**[verify]** what one measurement would settle.

## Summary

1. **The 45 fps is a lock, not the game's speed.** Today (PS VR2, 90 Hz) VR gameplay sat at
   45.0 fps for four minutes, and SteamVR's own stats say 57% of its frames were reprojections.
   Yesterday (Quest 3 over Steam Link, 72 Hz) it sat at about 37, again half the refresh. When
   the game misses frames, SteamVR halves its frame rate and reprojects (Valve's design: a steady
   45 judders less than an uneven 65). So the game's real speed is somewhere between 45 and 90
   (and below 72 yesterday); nobody has measured it, because the lock hides it. SteamVR's
   per-application "Throttling Behavior" setting can lift the lock for a measurement, and the
   PS VR2 at 120 Hz would make the same lock 60 fps.
2. **Two full renders sit near the 11.1 ms budget.** On 2026-10-08 the same Stereo 2 setup held
   90.0 fps for whole minutes in lighter scenes and 64-76 in heavier ones; today's level is the
   Normandy (`BIOA_PRO00`). Stereo 2 renders the whole scene twice: the second render costs only
   about 0.5 ms on the game thread, so the doubling lands on the render thread (1,400-3,900 draws
   per frame on the eye-sized targets alone) and the GPU.
3. **Most likely limit: the render thread (CPU), [verify].** UE3 on D3D11 is draw-call bound,
   the draw count doubles, Halcyon's hooks run on every draw, and on 2026-10-08 one thread that
   only becomes the busiest in VR ran at 95.6% of a core, while the GPU was at 53%.
4. **Nothing measures the frame's parts yet.** Halcyon's `[GPU] avgMs` is the interval between
   presents, SteamVR's "application GPU time" only sees the copy after `xrWaitFrame` (1.0 ms
   today), and our heartbeat only counts frames. One short instrumented session would say which
   of game thread, render thread, GPU or the wait in `xrWaitFrame` sets the pace, and so which of
   the levers below can pay off.
5. **Small, certain losses found in the code:** a blocking GPU readback every 120 frames
   (Halcyon's `[BANDPROBE]` diagnostic); a storm of caught access violations from Halcyon's
   guarded memory probes; our HUD panel seam's per-draw COM queries in the second pass.
6. **The frame loop waits late.** Halcyon renders both eyes first and calls `xrWaitFrame`,
   `xrBeginFrame` and `xrEndFrame` back to back in Present. One other app that did this reported
   being "gummed" to 45 fps; REFramework (MIT) offers the same placement as its "Very Late" mode
   and defaults to waiting early. Whether it costs us frames is one of the things the frame
   breakdown has to show (finding 9).
7. **FSR 1 is practical, DLSS isn't (yet).** A spatial upscaler fits where Halcyon already
   stretches each eye image into SteamVR's swapchain; DLSS and FSR 2/3 need jitter and motion
   vectors this renderer doesn't make. Both only help if the GPU is the limit.
8. **Update (2026-10-23): half of the render thread is visibility, twice.** With the early wait
   (90 fps, render thread the limit), Ghidra on the sampled call sites shows UE3's `InitViews`
   taking ~50% of the render thread: the game's built-in **Umbra Occlusion Booster 2.6.1** resolve
   (~23%) and a depth pre-pass of everything visible (~25-29%), once per eye. The world's base pass is
   ~11%. That's why the settings A/B barely moved it. See "Half of the render thread is visibility".
   Turning Umbra's occlusion culling off doesn't help (+81% draws, the resolve no cheaper); see "Umbra's
   switches, measured".

## The numbers

| Session | Headset, refresh | VR gameplay fps | SteamVR: frames reprojected | Flat panel (one render) |
|---|---|---|---|---|
| 2026-10-22 19:52 | PS VR2, 90 Hz | 45.1 (139 samples, flat 45.0 for minutes) | 15,373 of 26,830 (57%) | 89.5 |
| 2026-10-21 21:06 | Quest 3, Steam Link, 72 Hz | 37.0-37.6 | 12,322 of 28,717 (43%) | 72.0 |
| 2026-10-08 20:47 | Quest, SteamVR, 90 Hz | 45.0-46.5 (cutscenes 45.0) | 24,685 of 47,875 (52%) | 47-50 |
| 2026-10-08 15:47-15:58 | Quest 3, Steam Link, 90 Hz | 64-76, or 88-90 in light scenes | not logged | 89.5-90 |

- The 2026-10-08 20:47 session ran on SteamVR's OpenXR runtime (`[XRRUNTIME] name='SteamVR/OpenXR'`),
  not Oculus as [16](16-performance.md)'s last section assumed: its 45 fps is the same SteamVR lock,
  not ASW.
- "Flat panel" is Halcyon's `[VRSTATE] FLAT panel`: menus and movies shown on a panel in the
  headset (Stereo 2's second render never runs there). Today's were movies, so they say nothing
  about what one 3D render costs.
- Fps from `tools/perf-summary.py` (Halcyon's `[PRESENTHZ]`). Reprojection counts from SteamVR's
  `Steam\logs\vrcompositor.txt` ("Cumulative stats for pid ..."), which also gives, today,
  "ApplicationTime CPU: 20.291ms / GPU: 1.003ms" and compositor 0.98 / 0.44 ms.
- SteamVR's numbers for this app are not frame costs. Halcyon renders first and calls
  `xrWaitFrame` / `xrBeginFrame` / `xrEndFrame` back to back inside Present
  (`xr_session.cpp:3898-3922`, `:5955`), so SteamVR's "GPU" window holds only the copy into the
  swapchains, and its "CPU" time is roughly the whole frame interval.
- Today's game-thread cost of the second render (`[SFR] ... pass1Us=`, every 600 frames):
  0.22-0.85 ms.
- Draws per frame on the three eye-sized (3072x3188) render targets (`[REFLCEN]`, both passes):
  1,412-3,879. Shadow depths, post-processing chains and the UI are on other targets, so the total
  is higher.
- Settings that cost twice per frame in Stereo 2 (`GamerSettings.ini`, and `BIOEngine.ini` for
  anisotropy and detail mode): `AmbientOcclusion=True`,
  `DepthOfField=True` (Halcyon re-enables it at each launch, `disableDof = 0`),
  `LightEnvironmentShadows=True` (each character's shadow map, rendered again for each pass),
  `MaxAnisotropy=4`, `DetailMode=2`. Already off: dynamic shadows, motion blur, film grain, AA,
  VSync, quality bloom.

## How a Stereo 2 frame is made

**[inference]** from Halcyon's source and the logs:

1. **Game thread** (`UGameEngine::Tick`, hooked by us in `plugin/Entry.cpp`): the game's tick,
   our mod's handlers (ProcessEvent, arm IK through `UpdateSkelPose`, weapon, holsters,
   grenades, squad, sights), then `FViewportClient::Draw` twice
   (`render_hook.cpp:2597`: pass 0 = left eye, then the replay with the right eye's offset). Each
   Draw builds a view family and queues a whole scene render for the render thread.
   `OneFrameThreadLag=True`: the game thread runs at most one frame ahead.
2. **Render thread:** both scene renders in full (visibility and occlusion, shadow depths, depth,
   base pass, lights, translucency, AO, DOF, bloom, tone mapping), each eye captured into a bank
   texture as it completes (`[PASSCAP]`), then the UI. Every draw goes through Halcyon's
   D3D11 hooks (`d3d_capture.cpp:5419-5580`).
3. **Present (still the render thread):** pacing holds if configured (none in gameplay),
   `xrWaitFrame` (blocks until SteamVR wants the next frame), `xrBeginFrame`, our controllers
   (`MevrBridge::OnFrameBegun`: `xrSyncActions`, 14 action reads, 5 `xrLocateSpace`), the menu and
   overlays, the copies into 4164x4244 swapchains, `xrEndFrame`, the desktop mirror on every
   second frame.
4. **GPU:** two 3072x3188 scenes (9.8 MP each) plus post-processing, the copies, SteamVR's
   compositor.

So the frame holds 90 Hz only if each of the game thread, the render thread and the GPU fits in
11.1 ms. Two full renders did in lighter scenes on 2026-10-08, and don't on the Normandy today.

## Findings

### 1. SteamVR's half-rate lock

- With motion smoothing off (`steamvr.vrsettings` `motionSmoothing: false`), SteamVR answers
  missed frames by throttling the app to half the refresh and reprojecting every other frame.
  That is the flat 45.0 today and the ~37 at 72 Hz yesterday. Valve's reasoning: an intermediate
  rate such as 65 Hz "is a worse artifact" than a steady 45 (GDC 2016).
- `steamvr.vrsettings` has no section for the game, so it gets the default, automatic throttling.
- SteamVR's per-application overrides (since 1.16.1; SteamVR > Settings > Video > Per-Application
  Video Settings, pick the game once it has run) control this:
  - **Throttling Behavior:** Auto, or Fixed with a slider of whole divisors of the refresh rate
    (stored as `framesToThrottle`; rate = refresh / (framesToThrottle + 1)). Fixed at the full
    rate lets the game free-run (60-85, say) with asynchronous reprojection filling the gaps:
    the true speed shows, at the price of uneven motion. Fixed at half is a steady 45.
  - **Motion Smoothing** override: 45 plus synthesized frames in between.
  - **Legacy Reprojection Mode** and **Additional prediction** sit next to them.
  - These apply to OpenXR apps too (MSFS players use "Fixed 45" through SteamVR).
- **PS VR2 at 120 Hz** (Sony's PC app offers 90 and 120): the same automatic lock would then hold
  the game at 60 instead of 45, if it manages 60. Halcyon was tuned on a 120 Hz headset, which is
  why its cutscene cap gives 60 there and 45 at 90 **[verify: that the game holds 60]**.
- On 2026-10-08 the "FOCUSED vs VISIBLE" gap of [16](16-performance.md) fits the same
  explanation **[inference]**: with the SteamVR dashboard up (VISIBLE), the same frozen scene ran
  at 81-90; with the game focused it dropped to 47-51 or 72. The rendering work is the same in
  both states; the throttling is not.
- So the first payoff of any speed-up is getting out of the lock: a game that can do 80 fps
  shows 45 today.

### 2. The render thread carries the doubling

- The second `FViewportClient::Draw` costs the game thread under 1 ms; the scene work it queues
  runs on the render thread and the GPU.
- UE3's render thread issues every draw on one D3D11 immediate context. At a few µs per draw with
  state changes **[inference]**, 3,000-5,000 draws per frame is 10 ms or more on that thread
  alone.
- 2026-10-08 (perf-monitor): in FOCUSED VR at ~72 fps the busiest thread (tid 33172) used 95.6%
  of a core, about 13.2 ms per frame; it only becomes the busiest thread once VR starts. Its
  identity was never checked. It matches the render thread if Halcyon's startup thread check
  (`[SFR] threadcheck ... present=`) caught the startup movie's thread rather than the render
  thread **[verify]**.
- GPU use was 53% (FOCUSED) and 62% (VISIBLE at 90 fps) that day.

### 3. Rendering pixels the headset never shows

- Halcyon renders both eyes symmetrically: `[RENDER_FOV_MATCH] applied halfH=1.073377
  halfV=0.925725`. The PS VR2's eye frustum is asymmetric: left eye
  `fov=(-1.073, 0.758, 0.926, -0.926)` (`[XRSUBMIT]`), the mirror for the right eye.
- Horizontally each eye needs 1.831 of the 2.147 tangent units rendered: **15% of the rendered
  pixels fall outside the eye's view** (34% on the Quest 3, [16](16-performance.md)). Culling
  uses the wider frustum too, so the draws for objects in that strip are also wasted.
- Halcyon sets the projection per pass already (`ApplyTargetFovOverrideRawSEH`,
  `render_hook.cpp`, writes `proj[0]` / `proj[5]` and rebuilds the view-projections), so an
  off-centre term per eye is a small edit in code. The risk is elsewhere: Halcyon tried an off-axis
  shift per pass for convergence and backed it out (`[SFRCONV 2026-07-20 FINAL]`,
  `render_hook.cpp:2311`), because ME1 places its world-anchored HUD in each pass from the CPU
  matrices and the copies split apart. An asymmetric frustum has to keep the CPU and GPU matrices
  consistent per eye, and the submit has to map each eye's image with its own field of view.

### 4. Resolution is set by the game, not SteamVR

- Halcyon renders at the game's backbuffer size (3072x3188, the "Performance" preset of its
  installer; it recommends Balanced 4096x4250) and creates the eye swapchains at SteamVR's
  recommended size, upscaling into them.
- That size, 4164x4244 today, is SteamVR's automatic 150% (`gpuSpeedRenderTargetScale 1.5`) of
  the PS VR2's 100%, 3400x3468 (a forum figure). `supersampleScale 1.28` is dormant: there is no
  `supersampleManualOverride`.
- So the game renders **83% of the pixels of SteamVR's 100%** for this headset. It isn't asking
  the 4090 for an unusual resolution.
- Raising or lowering SteamVR's resolution slider therefore barely changes the game's cost; it
  changes the swapchain, the upscale copy and the compositor (0.44 ms GPU today).
- Halcyon's `dynResFraction` (`render_hook.cpp:655`) writes the engine's own
  `ULocalPlayer::DynamicResolutionFraction`, which scales the scene's internal render size and
  leaves the backbuffer (and the UI) at full size. Below 1.0 it is a ready GPU lever. It is read
  from `MELEVR.ini` at launch and isn't in Halcyon's menu, so each value costs a restart; it is
  applied every frame, so a menu slider would make it live **[verify: that Stereo 2 honours it,
  and how soft 0.8 looks]**.

### 5. Halcyon's per-draw hooks and our HUD seam

- Every `DrawIndexed`, `Draw`, `DrawIndexedInstanced` and `DrawInstanced` runs Halcyon's checks
  before the real call: the pass-0 dirty gate, the render-target census (`[REFLCEN]`), the cine
  capture trigger, the UI duplication and mirror tests, `UberPostTrace`, the scissor and post-quad
  fixes. Most return after reading a cached value; they cost a little each, on thousands of draws.
- **Our seam `MevrHudPanelDraw`** (`d3d_capture.cpp:4449`) is the expensive one: during the
  second pass and the UI it calls `RSGetViewports` on every draw, and for each full-viewport draw
  (most scene draws) `OMGetRenderTargets`, the RTV's and texture's `GetDesc`, `GetResource`,
  `QueryInterface` and three `Release`s. [16](16-performance.md) estimated 0.5-2 ms per frame.
  Scene draws go to the FP16 scene target (`fmt=10`) or other non-backbuffer targets, so a
  prefilter on Halcyon's cached `g_currentRtvFormat` / `g_currentRtvWidth` (as `IsUiDrawNow`
  already does) would skip nearly all of them before any COM call.
- Correction to [16](16-performance.md): stripping `D3D11_CREATE_DEVICE_SINGLETHREADED`
  (`[SVRFIX]`) makes the *device* thread-safe, not the immediate context. Microsoft: context
  calls take a lock only if `ID3D11Multithread::SetMultithreadProtected(TRUE)` is called, and
  that protection is off by default. So these Get calls don't take a lock each; they are just
  calls into the runtime.

### 6. A blocking GPU readback every 120 frames

- Halcyon's `[BANDPROBE]` (`xr_session.cpp:1986`, a "dark-panel hunt" diagnostic from
  2026-07-12) copies two pixel columns of the backbuffer to a staging texture and `Map`s it with no
  `DO_NOT_WAIT` flag, every 120 presents. A blocking `Map` waits until the GPU has finished all
  queued work: the render thread stalls for up to a frame, once every 2.7 s at 45 fps.
- It logs every time (112 lines today). It is a diagnostic, not a feature: it can go, or move
  to a non-blocking read two frames later.

### 7. Caught access violations

- At session start Halcyon's first-chance logger recorded 200 access violations in 0.56 s
  (19:52:58.077-58.638) and then stopped logging (its cap is 200). 173 came from
  `head_aim.cpp:105` (`ReadObjectSlotSEH`), 27 from `pchud.cpp:845` (`ReadPtrAtSEH`):
  guarded probes that read through stale or invalid pointers on purpose.
- Each one is a kernel trap, a vectored-handler call and an SEH unwind: microseconds each. At
  hundreds a second that is under 1% of a frame, but the steady rate after the cap is unknown.
  A counter in the vectored handler would settle it **[verify]**.

### 8. Stereo 2 is the brute-force way to render two eyes

- Valve's GDC 2015 talk ranks the ways to render stereo: running the CPU code twice is "BAD",
  resubmitting the command buffer "GOOD", instancing "BETTER. Half the API calls". Calling the
  engine's Draw twice is the first. UE4 later added Instanced Stereo for exactly this cost.
- UE3's own split-screen guide counts render-thread cost as processed primitives plus mesh draw
  calls: the two numbers Stereo 2 doubles.
- Whether UE3 shares shadow depths and visibility between the views of one view family (Halcyon's
  older SBS mode) is not published; Ghidra would answer it.

### 9. The wait comes after the rendering

- OpenXR expects: `xrWaitFrame` (the runtime says when to start and for which display time),
  then render with poses for that time, then `xrEndFrame`. Halcyon renders first and runs wait,
  begin and end back to back inside Present (`xr_session.cpp:3898-3922`, `:5955`).
- What that does **[inference]**: each frame is rendered with the pose from the previous wait and
  displayed at least one period later than predicted (reprojection corrects the rotation, at
  some latency); the runtime sees almost no work between wait and end, so its timing feedback
  learns nothing; and render, copy and wait run in series on one thread.
- One app on the Khronos forum that called wait/begin/end back to back reported its frame rate
  "gummed" down to 45 from its 60 target. A SteamVR user reports that SteamVR blocks in
  `xrBeginFrame` rather than `xrWaitFrame`, against the spec's advice.
- The spec allows a fix: `xrWaitFrame` "must be callable from any thread, including a different
  thread than xrBeginFrame/xrEndFrame", and a wait for the next frame may return once the
  previous one has begun. REFramework (MIT, so we may copy it) has Early / Late / Very Late sync
  modes and defaults to Early; Very Late is Halcyon's placement.
- This is Halcyon's core frame loop, so it is only worth touching if the measurement shows time
  lost in the wait while the threads and the GPU have room.

### 10. What we know is not the problem

- Halcyon's depth capture: off (no `[RELIEF]` lines).
- Planar reflections boosted to every frame (`[REFLRATE]`): none in today's level (no `boosted`
  lines).
- Our scope copy (`SightLayers.cpp:432`): only while looking through a scope.
- The test loop's copies and readbacks: only while a snapshot or recording is armed.
- The cutscene cap (`cineFpsCap = 1`): cutscenes only.

## Levers

Grouped by what they need. Expected gains are **[inference]** until the measurement in the next
section says where the time goes.

### No code: settings to try in one session

| Lever | How | Helps if | Cost |
|---|---|---|---|
| See the true speed | SteamVR per-app Throttling Behavior: Fixed, full rate (finding 1) | Always: for measuring | Uneven motion while it's on |
| A steady 60 instead of 45 | PS VR2 at 120 Hz in Sony's PC app; throttling on Auto | The game holds 60 | Drops to 40 where it can't |
| Smoother 45 | SteamVR per-app Motion Smoothing on | The game holds 45 | Warping artifacts at edges |
| Scene render scale | `dynResFraction = 0.8` in `MELEVR.ini` (0.64x the pixels) | GPU-bound | Softer image; UI stays sharp |
| Lower backbuffer | `tools/vr-game-settings.ps1 -Quality Low` (2048x2124) | GPU-bound | Softer image, UI too; restart |
| AO off | `AmbientOcclusion=False` | GPU-bound | Flatter lighting |
| DOF off | `disableDof = 1` in `MELEVR.ini` | GPU-bound, conversations | None in VR (DOF blurs what you look at) |
| Character shadows off | `LightEnvironmentShadows=False` | Render thread or GPU | No character shadows |
| Fewer draws | `DetailMode=1`, `SkeletalMeshLODBias=1`, `ParticleLODBias=1` | Render thread | Less detail |
| SteamVR resolution to 100% | SteamVR video settings | Never much (see finding 4) | None: saves VRAM and the upscale |

The A/B that tells GPU from CPU without new code: `dynResFraction` 1.0 vs 0.6 in the same spot
(one restart each), with `tools/perf-monitor.ps1` running (GPU use, and the busiest game thread as
% of a core). If fps moves, the GPU matters; if not, it's the CPU side or the wait. The SteamVR
lock has to be off for this (or the frame rate only reads 45 or 90).

### Measure first: a frame breakdown in the test loop

**Built (2026-10-22):** `plugin/PerfProbe` with `core/vr/FrameProbe`, `tools/perf-probe.ps1` and
`tools/perf-probe.py` (CLAUDE.md, "Test loop"). It can't time the GPU's own work while the CPU sets the
pace (timestamps only say when the GPU finished, and an idle GPU finishes as soon as the CPU issues);
then it reports how far the GPU lags behind the CPU instead, and `tools/perf-monitor.ps1` gives the
GPU's load. Built at the same time: the `MevrHudPanelDraw` prefilter (a copy of the immediate context's
bound target, with one live check in 256 that turns it off on a disagreement) and the non-blocking
`[BANDPROBE]` read (findings 5 and 6).

What one short session should record, per frame, into `%LOCALAPPDATA%\MEVR\perf\`:
- **Render thread** (QPC, plus `QueryThreadCycleTime` for busy time): Present entry, pass 0 and
  pass 1 captured, the time inside `xrWaitFrame`, our controller sync, the copies, `xrEndFrame`,
  the mirror present.
- **GPU** (D3D11 timestamps, read back with `DONOTFLUSH` like Halcyon's `[GPU]`): pass 0, pass 1,
  UI, the copies.
- **Game thread** (our `UGameEngine::Tick` hook): tick duration and busy cycles, so waiting on
  the render thread separates from work.
- **Counters:** draws per pass, caught exceptions.

A `tools/perf-probe.ps1` request (like `snapshot.ps1`) and a summary script would print medians
and the 95th percentile per segment, and say which thread or the GPU sets the pace.

### Code, by what the measurement finds

| If the limit is | Lever | Expected gain | Effort, risk |
|---|---|---|---|
| Any | Prefilter in `MevrHudPanelDraw` (our seam) | 0.5-2 ms render thread | Small, low |
| Any | `[BANDPROBE]` off or non-blocking | One stall every 120 frames | Tiny (Halcyon bug fix) |
| Any | Stop the probe AV storm at its source | Unknown, small | Small |
| GPU and render thread | Asymmetric per-eye frustum matching the runtime's FOV | ~15% of pixels (PS VR2), plus culling | Medium-high: Halcyon's projection and submit; the per-pass HUD broke the last time (finding 3) |
| GPU | Fixed foveated rendering through NVIDIA VRS on the scene targets (vrperfkit's and OpenXR Toolkit's approach, both MIT; NVAPI is MIT) | 15-20% fps in MSFS (anecdotal), more with heavy pixel shaders | Medium: target heuristics, the UI and post passes must stay full rate |
| GPU | FSR 1 in place of Halcyon's upscale into the swapchain, with a lower render resolution (see "Upscaling") | Up to ~40% fewer pixels shaded at 0.77 per axis | Medium, mostly our seam |
| Frame loop | `xrWaitFrame` early, or on its own thread (finding 9; REFramework's sync modes, MIT) | Whatever the late wait costs | Medium: Halcyon's core |
| GPU | `dynResFraction` driven by frame time (dynamic resolution) | Holds 90 in heavy scenes | Small once the A/B works |
| Render thread | Halcyon's diagnostic hooks off in gameplay (census, traces) | Small per draw, many draws | Small, but in Halcyon's core |
| Render thread | `xrSyncActions` and the locates off the render thread | Its measured time | Small |
| Render thread | Share work across the eyes: one view family with two views (UE3's split-screen path; Halcyon's older SBS "Stereo" mode) shares visibility, occlusion and shadow depths | Large | Large: Halcyon left that mode for image defects |
| Game thread | Time our mod's handlers per tick and trim | Its measured time | Small |

### Upscaling: FSR 1, NIS, DLSS

- **Spatial upscalers (FSR 1, NVIDIA's NIS, CAS sharpening): practical.** They need only the
  finished image, so the engine's age doesn't matter. Halcyon already resamples each eye's
  3072x3188 image into SteamVR's 4164x4244 swapchain at submit; FSR 1 (EASU upscale, then RCAS
  sharpen) would replace that filter, and the game would render at less, e.g. 0.77 per axis
  (AMD's "Ultra Quality", 59% of the pixels) through `dynResFraction` or a smaller backbuffer.
  Our HUD sits on its own panel and stays sharp. The order is right for these filters: NVIDIA
  asks for NIS after tone mapping, bloom and motion blur, which is where an injector sits. FSR 1,
  NIS and CAS are MIT, and this is what vrperfkit and openvr_fsr do for VR games.
- Limits: they don't anti-alias (the game's AA is off), the upscaler's own cost grows with the
  output size (4164x4244 here), and Valve warns that text gets hard to read below about 0.8.
- **Temporal upscalers (DLSS 2+, FSR 2/3, XeSS): a big, risky job.** They need a sub-pixel camera
  jitter every frame, motion vectors, depth, and to run before bloom, DOF and tone mapping. ME LE's
  UE3 has no temporal AA, so it makes neither jitter nor full motion vectors. We would jitter the
  projection per eye (Halcyon rewrites it per pass already), build camera motion from depth
  (moving characters would still smear), and find a hook point inside UE3's post-processing, for
  each eye. Shimmer and ghosting show more in a headset. FSR 2/3 is MIT; DLSS ships under NVIDIA's
  own license, and whether that can sit next to GPL-3.0 code is unchecked **[verify]**.
  The FSR 2/3 route in detail (no D3D11 backend in AMD's SDK, AMD's FSR 2.2.1 DX11 patch, jitter per eye, camera motion
  vectors, cost, verdict "go later"): [research/83](83-fsr3-temporal-upscale.md).
- **Frame generation** (DLSS 3, FSR 3) doesn't apply to VR; SteamVR's Motion Smoothing is the
  VR equivalent.
- All of this cuts GPU pixel work only. If the render thread is the limit, none of it raises the
  frame rate; the `dynResFraction` A/B decides.

## First measurement: the throttle holds the GPU (2026-10-22 21:39)

The frame-breakdown probe's baseline (`perf\2026-10-22_21-39-02-baseline-*`), 20 s of Stereo 2 gameplay
on the PS VR2 at 90 Hz, standing on foot; `tools/perf-monitor.ps1` alongside. Read with
`tools/perf-probe.py`:

- **SteamVR throttles the game:** `xrWaitFrame` reports a 22.22 ms display period (2 x 11.11) on 883 of
  905 frames; frames come every 22.18 ms (45.1 fps).
- **The throttle works through the GPU, not the CPU.** `xrWaitFrame` returns in 0.02 ms and
  `xrBeginFrame` in 0.01 ms. Instead the GPU is held a median **13.5 ms after each `xrEndFrame`**
  (the same on frames with and without the mirror's present), and reaches the next frame's start
  14.9 ms after the CPU issued it.
- **The render thread spins while the GPU is held.** It is busy 97% of the time (21.1 ms a frame), but
  its busy time doesn't follow the work: 18.6 ms + 0.5 µs per draw (r² 0.01; 1,500 draws: 19.1 ms,
  3,200 draws: 19.9 ms). Most of it is waiting for the held GPU, either in the driver (its limit on
  queued frames) or in UE3's occlusion-query readback **[verify which]**.
- **What the frame costs, at most:** GPU 8.7 ms (median, all work between frame start and
  `xrEndFrame`; it catches up to within 2.3-2.6 ms of the CPU); game thread 8.2 ms busy (the engine
  8.0, ours 0.2); render thread: its real issuing work is the 21.1 ms minus the wait, about 7 ms if
  the wait covers the hold **[inference]**. All three fit in 11.1 ms.
- Our own steps cost little: controllers 0.18 ms, quads 0.07 ms, Halcyon's copies 0.34 ms,
  `xrEndFrame` 0.37 ms. No access violations during the capture (the startup storm, finding 7, is
  over by then). The capture's first eye is taken 4 times a frame, so its "left eye" split isn't the
  boundary between the eyes.
- perf-monitor: GPU 78% (the whole GPU, the compositor included; whether a held queue counts as busy
  is unclear), busiest game thread 92% of a core.
- This matches 2026-10-08: with the SteamVR dashboard up (VISIBLE, no throttle) the same scene ran at
  90 fps with the busiest thread at 69% (7.7 ms a frame).

**The likely loop [inference]:** once SteamVR throttles (a load hitch is enough), it holds the GPU; the
render thread then spins until the GPU is free, so the game looks CPU-bound at ~20 ms a frame (SteamVR's
own log: "ApplicationTime CPU: 20.291ms"), so SteamVR keeps throttling. Halcyon's late wait (finding 9)
may feed it: the game never waits in `xrWaitFrame`, so SteamVR never sees idle time.

**Next:** lift the throttle (Throttling Behavior: Fixed, full rate) and measure again. If the frame
rate rises toward 90 and holds, the fix is that setting (and possibly an early `xrWaitFrame` so the
automatic mode recovers by itself). If SteamVR still halves it, the frame loop is next.

## The settings didn't free it; the early wait did (2026-10-22, 23:20-23:51)

| Capture | Setting | fps | GPU held after `xrEndFrame` | GPU work | Game thread | Render thread busy |
|---|---|---|---|---|---|---|
| 21:39 baseline | Auto throttling | 45.1 | 13.5 ms | ≤ 8.7 ms | 8.2 ms | 21.1 ms |
| 23:20 unthrottled | Throttling Fixed, full rate (`framesToThrottle 0`); SteamVR at 46% | 45.2 | 14.8 ms | ≤ 7.2 ms | 6.1 ms | 21.6 ms |
| 23:25 reprojection | + Legacy Reprojection Mode off (no key seen in the file) | 45.5 | 15.7 ms | ≤ 6.3 ms | 4.6 ms | 21.3 ms |
| **23:50 earlywait** | **`[Performance] earlyFrameWait = 1`** (b73e360) | **89.7** | 4.9 ms | ≤ 6.2 ms | 4.8 ms | 10.6 ms |

- SteamVR's per-application settings changed nothing; lighter work only lengthened the hold.
- **The cause was Halcyon's late wait** (finding 9). RunFrame now calls `xrWaitFrame` for the next
  frame right after `xrEndFrame` (before the game renders it) and begins that frame at the next
  Present. SteamVR then paces the game at the full 90 Hz: the median frame is 11.15 ms (p90 12.06).
  `xrWaitFrame` itself still returns at once (0.02 ms); what changed is what SteamVR sees.
- **Headroom is thin:** the render thread is busy 10.6 ms of 11.1 (p90 11.5); part of that is still
  waiting for the GPU (held 4.9 ms after each frame, busy time not following the draws), so its real
  work is less. GPU work ≤ 6.2 ms, game thread 4.8 ms. Heavier scenes (combat, effects) can miss
  frames; the probe in those is the next measurement.
- Switch: `[Performance] earlyFrameWait` in `ASI\LE1MEVR.ini`, live; 0 = upstream's order (45).
  Not yet checked in the headset: head-pose latency and judder with the new order **[verify]**.

## At 90 fps the render thread is the limit, and it is real work (2026-10-23 00:01)

- With the early wait: median frame 11.13 ms, p90 12.5 ms; the render thread busy 10.6 ms of 11.1, so
  heavier moments miss (fpsVR: 14-16% reprojected, 60s-70s fps in busy spots). NVIDIA's "Virtual
  Reality pre-rendered frames" 1 -> 2 changed little.
- **Correction:** the probe's "spinning" reading (busy time not following the draws) was wrong at 90
  fps. An external stack sampler (`tools/sample-render-thread.ps1`, `mevr-stack-sampler`: 4,855
  samples of the render thread over 8 s) puts the top frame in the game's exe 44%, d3d11 18%, ntdll
  (heap, locks, timers) 15%, the NVIDIA driver 11%, our ASI 3%; waiting (`NtWaitForSingleObject`) only
  3%. On the stack: Halcyon's Present work 11% (1.2 ms, the XR frame included), SteamVR's runtime 6%.
  The d3d11/ntdll names are the nearest exports (no Microsoft symbols downloaded).
- Found there: file-system calls on the render thread (~2.4%): Halcyon's `IsOpenXrDisabledForBoundary`
  stats a marker file twice per Present, uncached. Now cached for a second. Halcyon's render-target
  census (`[REFLCEN]`, every draw of every Stereo 2 frame) now counts only around the presents it
  logs. The other per-draw diagnostics are already off by default.
- Next: the settings A/B (`DetailMode=1`, `LightEnvironmentShadows=False`, `AmbientOcclusion=False`)
  to price the scene's draws; then, if needed, sharing the eyes' CPU work (one view family).

## The settings A/B barely moves it (2026-10-23 00:11-00:17)

Same session, early wait on, 20 s each; the player couldn't hold one spot (the third was in combat):

| Capture | Change (GamerSettings.ini, restart) | fps | Game busy, both eyes + UI: median / p90 | Draws, median |
|---|---|---|---|---|
| 00:11 ab-baseline | none | 86.8 | 10.03 / 11.81 ms | 2,038 |
| 00:14 ab-detail1 | `DetailMode=1` | 89.4 | 10.05 / 11.09 ms | 2,524 |
| 00:17 combat-noshadows | + `LightEnvironmentShadows=False` | 89.5 | 9.94 / 11.03 ms | (combat) |

The medians are within 0.1 ms; only the p90 dropped (~0.7 ms), inside the noise of different spots.
In every capture the busy time hardly follows the draws (about 7.5 ms + 1 µs per draw, r² ≤ 0.07): the
cost is per frame and per view, not per draw. The next section says what it is.

## Half of the render thread is visibility (2026-10-23, Ghidra)

The sampler's inclusive list (00:01, 4,855 and 5,940 samples) is per *return address*. Mapped to
their call sites (`.pdata`, then `tools/ghidra/decompile.ps1`; names now in `symbols-le1.csv`, `_guess`
where inferred):

| Share of render-thread samples | Return address | What |
|---|---|---|
| 71-73% | `0x767913` | the scene render (Halcyon's `SceneRenderB` = `FSceneRenderer::Render`), both eyes |
| **47.5-51.9%** | `0x76F0CE` | **`InitViews`** (`0x768090`), the per-view visibility |
| 22.8% | `0x7699D8` | Umbra's resolve per view (`UmbraResolveViews` `0x8BFBB0` → Umbra's `resolveVisibility` `0xD41240` → BioWare's commander `0x8C34C0`) |
| 24.5-28.6% | `0x7699ED` → `0x8BF11B` | the depth pre-pass of the visible set (`0x8BF8F0` → `0x8BEDB0` → `RenderPrePass` `0x76C1D0`: static draw lists 13.6%, dynamic primitives 10.8%) |
| 11.3% | `0x76F104` | world DPG, first pass (`0x76D650`, base pass **[verify]**) |
| 9.0% | `0x76F119` | world DPG, second pass (`0x76D0A0`, lights/translucency **[verify]**) |
| 10.9% | `0x9B1BD9` | `RHIEndDrawingViewport` (`0x9B1390`): the swap-chain Present, i.e. Halcyon's `PresentHook` and the XR frame |
| 11.8% | `0x80B91E` | `DrawMesh` (`0x80B7E0`): the RHI draw calls, from every pass |

At ~10.6 ms of render-thread work a frame: `InitViews` ~5.0-5.5 ms (two eyes), of which Umbra
~2.4 ms and the pre-pass ~2.6-3.0 ms, against ~1.2 ms for the world's base pass. A function's
share is the sum of its call sites' (the sampler printed them separately).

- **The game links Umbra Occlusion Booster 2.6.1** (`m:\metr\shared\development\external\umbra-ob-2.6.1\...`
  paths and "2006-2009 Umbra Software Ltd." in the exe; LE's own build tree). `InitViews` ends
  (`0x7699D3`-`0x7699E8`) with `UmbraResolveViews`, `0x77BE00`, `RenderUmbraDepthPrepass`. Each view has
  an Umbra camera (`FSceneView +0x4D4`) that `BeginRenderingViewFamily` (`0x7655A0`, called by
  `FViewportClient::Draw`) updates on the game thread. Halcyon's Stereo 2 calls `FViewportClient::Draw`
  twice, so Umbra resolves twice a frame and the pre-pass runs twice. Whether the two eyes share one
  Umbra camera (its frame-to-frame coherence then sees a 6 cm jump every pass) is **[verify]**.
- The pre-pass call that costs is the unconditional one (`0x8BF116`); the two calls that draw Umbra's
  pending occluder batches (`0x8BEEF5`, `0x8BEF8D`, only when `0x1795288` is set) don't show up.
- **Console switches** (`UEngine::Exec` part, `0x4C99D0`): `UMBRA` alone lists them, `UMBRA <name>`
  toggles one: `CULLING` (`0x1680D60`), `OCCLUSIONCULLING` (`0x1680D61`), `HOAX` (`0x1680D62`), and the
  debug views `VOXELS`, `CAMERAFRUSTUM`, `FREEZECAMERA`, `FREEZEOCCLUSION`, `OBJECTBOUNDS`, `OBJECTOBBS`,
  `OCCLUSIONQUERIES`, `MISC` (`0x1795D30`-`37`). With `OCCLUSIONCULLING` off the camera does frustum
  culling only (`UpdateUmbraCamera` `0x4FD550`: properties `1|4` instead of `3|4`). `TOGGLEOCCLUSION`
  flips `GIgnoreAllOcclusionQueries` (`0x1787798`, read by `InitViews`). The first three are non-zero
  in the file, so on by default **[verify]** in the running game.

### Levers, by what they could save

1. ~~**Umbra occlusion off, measured in place**~~ (`UMBRA OCCLUSIONCULLING`): measured below; it costs
   more than it saves.
2. ~~**No depth pre-pass in one eye or both:** up to ~1.3-1.5 ms of render thread per eye.~~ **Wrong name
   (2026-10-23, research/32 "The commander, read"):** `0x8BF8F0` → `0x8BEDB0` → `0x76C1D0` is the world's opaque
   **base pass** (colour writes on, the base-pass draw lists), not a depth pre-pass; skipping it removes the world
   from that eye. The real depth pre-pass is the commander's occluder flush inside the resolve (`0x8B5FF0` →
   `0x76D820`, ~5% flat), which Umbra's queries need. The `depthPrepass` switch is removed; it never ran in game.
   Likewise `0x76D650` is the lights pass and `0x76D0A0` translucency, not "base pass" and "lights".
3. **One visibility for both eyes:** resolve once with a frustum covering both eyes and let the second
   pass reuse it (no second Umbra resolve, ~1.2 ms). The deepest change (the commander's per-view visible
   lists, `0x8BE0B0`), so last.

Tooling for the next profile: the sampler now walks 64 frames (24 cut off the outer callers) and
writes the raw stacks; `tools/stack-functions.py` groups them by the exe's functions and `--under
0x768090` breaks one down by callee.

## Umbra's switches, measured: occlusion culling pays for itself (2026-10-23 07:57-08:02)

Flat (headset off: `xrGetSystem` -35, no session, so one render per frame and no Halcyon pass), in the
user's save (Eden Prime, `BIOA_PRO00`, combat) frozen with the console's `pause` one second after it
loaded, the camera still. Switches flipped live with `tools/console.ps1` (new: `game/ConsoleRequest`) and
read back from memory each time; each state a 10 s frame capture, then an 8 s stack sample. The game caps
itself at 240 fps here, so the render thread's work per frame is the measure, not fps.

| Run | Switches (CULLING / OCCLUSIONCULLING / HOAX) | Draws | Render thread busy, median / p90 | InitViews / Umbra resolve / pre-pass, % of samples |
|---|---|---|---|---|
| on-1 | 1 / 1 / 1 | 652 | 2.21 / 2.73 ms | 52 / 21 / 31 |
| off-1 | 1 / **0** / 1 | 1,183 | 3.06 / 3.65 ms (a 25 ms hitch) | 57 / 21 / 36 |
| on-2 | 1 / 1 / 1 | 652 | 2.23 / 2.65 ms | 53 / 22 / 31 |
| off-2 | 1 / **0** / 1 | 1,183 | 2.36 / 2.79 ms | 57 / 20 / 37 |
| on-3 | 1 / 1 / 1 | 652 | 1.78 / 2.15 ms | 40 / 15 / 24 |
| culling-off | **0** / 1 / 1 | 664 | 1.89 / 2.32 ms | 9 / - / - (UE3's own path) |
| hoax-off | 1 / 1 / **0** | 652 | 1.87 / 2.25 ms | 45 / 16 / 29 |
| on-4 | 1 / 1 / 1 | 652 | 2.01 / 2.38 ms | 49 / 19 / 30 |

- **Defaults (verified in memory):** CULLING, OCCLUSIONCULLING and HOAX are 1 at run time (the file's
  bytes are scrambled like `.text`); the debug views are 0; `GIgnoreAllOcclusionQueries` is 0.
- **Occlusion culling off doesn't make Umbra cheaper:** the resolve stays ~21% of the samples. Its cost is
  the scene walk and the commander's per-object callbacks, not the occlusion tests. What it hid gets drawn:
  +81% draws, the pre-pass grows (31 → 36%), the frame costs +0.1-0.8 ms. Lever 1 is dead; keep it on.
- **Umbra off altogether (`CULLING`):** `SceneRenderB` takes its other branch (`0x76BC00`, `+0x5C` = 0):
  UE3's own visibility (InitViews 9%) with the pre-pass in the DPG loop (`0x76BDC0`). It culls nearly as
  well (664 draws) and costs the same in all. UE3's occlusion results are a frame late per view state, which
  two passes per frame may confuse **[verify]** in VR; not a lever unless that's worth a look.
- **`HOAX` off:** no measurable change.
- Run-to-run spread of the baseline in a frozen scene: 1.78-2.23 ms. Differences below ~0.3 ms need more runs.
- **Per draw:** the hottest single function is the D3D11 RHI's constant-buffer commit (`0x99B4F0` →
  `0x99B420`, 8.5% of samples, half of it inside the driver): before each draw it walks every stage's
  buffers and calls `UpdateSubresource` (context vtable +0x180) on each dirty one, then `*SetConstantBuffers`.
  In VR every such call also passes Halcyon's `UpdateSubresource` hook (5.9% of the VR samples).
- `pause` (console) freezes the world but keeps rendering: the game thread's tick fell 1.92 → 0.62 ms. A
  good way to hold a scene still for an A/B. `open <map>` works too, but skips the save's streaming (the
  Normandy loaded at 316 draws).

What's left on the CPU side, per eye: the second pass's Umbra resolve (lever 3: its culling inputs are the
first pass's exactly, research/30), the visible-set pre-pass (lever 2, a GPU trade), and the per-draw
constant-buffer path.

## The GPU misses too at p90: the target was bigger than the eye (2026-10-23)

The 00:11 VR baseline, re-read for its spread rather than its medians: the render thread's busy p90 is 12.7 ms
(max 17.5) and the GPU's whole-frame span p90 12.6 ms (median 9.3), both over the 11.1 ms budget, so about one
frame in ten missed even in that ordinary spot, from either side. SteamVR's Auto throttling then flips between
90 and 45, which is what reprojection feels like. The game rendered its stereo target at 3072x3188 per eye
(Halcyon's "Performance" rung) while the runtime's recommended eye size, and the swapchain the image is copied
into, is 2824x2880: 18% more pixels than are displayed. Set to match (`tools/vr-game-settings.ps1 -Game LE1
-ResX 2824 -ResY 2880`; GamerSettings.ini ResX/ResY and MELEVR.ini sfr2ResX/Y, expectedResX/Y; the Oct 7
backup still restores the original). To check next session: Halcyon's `[TARGETCHK] Stereo 2 target OK`, and the
probe's GPU span at p90. The rest of the reprojection advice (fixed throttling, 120 Hz at half rate, legacy
reprojection per taste, a depth layer for Meta runtimes) is in research/32's levers table.

## Next session: the no-code checks (about 15 minutes)

Same spot each time (e.g. the Normandy's CIC, standing still, same direction), 30 s per step:
1. Start the monitor before the game and leave it running:
   `powershell -ExecutionPolicy Bypass -File "H:\ME VR Attempt\tools\perf-monitor.ps1"`. At each step
   below, after 10 s in place, take a frame breakdown: the VR hands tab's "Measure frame timing", or
   Claude runs `tools/perf-probe.ps1 -Tag <step>`.
2. SteamVR > Settings > Video > Per-Application Video Settings > the game: Throttling Behavior
   Fixed, at the full refresh rate. Baseline: note the fps, or let Claude read
   `tools/perf-summary.py` and the perf CSV afterwards.
3. `dynResFraction = 0.6` (restart): GPU-bound if the fps rises clearly.
4. Back to 1.0; `AmbientOcclusion=False`, `LightEnvironmentShadows=False` (restart): the cost of
   the two most expensive per-eye settings.
5. Controllers down until they sleep (session still focused): if fps jumps, the input path costs.
6. Optional: PS VR2 at 120 Hz, throttling back on Auto: does it hold a steady 60?

## The levers as menu modes (2026-11-06)

The levers that survived (the render size with FSR, the small-object cull, the grass radius, ambient occlusion) are now the
menu's Performance modes, Quality / Balanced / Performance, each measured at Eden Prime's heavy cells and in a fight with
one Draw a frame: [research/60](60-performance-modes.md).

## Other options noted

- **Eye-tracked foveated rendering on the PS VR2.** Sony's PC adapter has no eye tracking, but
  the community driver PSVR2Toolkit (MIT; its eye data carries a non-commercial clause) exposes
  it to OpenXR apps through SteamVR since v0.1.3. The foveation itself would still be ours (VRS
  with a moving centre).
- **NVIDIA driver settings:** Low Latency Mode "Ultra" is for GPU-bound DX11 games at 60-100 fps;
  hardware-accelerated GPU scheduling has mixed VR reports; nothing authoritative on VR. A driver
  frame cap would also cap the headset, because the XR submit runs inside the game's Present.

## Sources

- Local: `%LOCALAPPDATA%\MELEVR\MELEVR_Log.txt` (sessions of 2026-10-08, -21, -22),
  `<Win64>\Logs\LE1MEVR.log`, `Steam\logs\vrcompositor*.txt` and `vrserver.txt`,
  `Steam\config\steamvr.vrsettings`, `BioGame\Config\GamerSettings.ini` and `BIOEngine.ini`,
  `ASI\MELEVR.ini`; Halcyon's `xr_session.cpp`, `d3d_capture.cpp`, `render_hook.cpp`,
  `head_aim.cpp`, `pchud.cpp`; `reference/MassEffect1-VR/release/MELE-VR.bat`.
- The access-violation addresses were resolved with the deployed `LE1MEVR.pdb` (dbghelp
  `SymGetLineFromAddrW64`).
- SteamVR throttling and reprojection: [Aaron Leiby (Valve) on half-time mode](https://steamcommunity.com/app/358720/discussions/0/385429254937377076),
  [Valve GDC 2016, Advanced VR Rendering Performance](https://media.steampowered.com/apps/valve/2016/Alex_Vlachos_Advanced_VR_Rendering_Performance_GDC2016.pdf),
  [SteamVR 1.16.1 notes (per-app throttling)](https://forum.il2sturmovik.com/topic/68744-steam-vr-beta-update-jan-14th/),
  [per-app UI described](https://forums.flightsimulator.com/t/steamvr-1-16-1-and-valve-index-observation/351754/11),
  [an MSFS setup using it](https://forums.flightsimulator.com/t/msfs-vr-experience-and-setup-tips-steamvr/614218),
  [openvr.h (setting keys, frame-timing flags)](https://github.com/ValveSoftware/openvr/blob/master/headers/openvr.h),
  [per-app keys in steamvr.vrsettings](https://steamcommunity.com/sharedfiles/filedetails/?id=2805545613),
  [Road to VR on Motion Smoothing](https://roadtovr.com/steamvr-motion-smoothing-asw-alex-vlachos/).
- PS VR2 on PC: [UploadVR, 90/120 Hz](https://www.uploadvr.com/sony-fixes-playstation-vr2-on-pc-distortion-issue/),
  [Mixed, adapter limits](https://mixed-news.com/en/playstation-vr-2-to-become-pc-vr-headset-via-adapter-in-august-but-without-eye-tracking/),
  [PSVR2Toolkit](https://github.com/BnuuySolutions/PSVR2Toolkit),
  [SteamVR 100% = 3400x3468 (forum)](https://forums.flightsimulator.com/t/psvr2-is-coming-to-pc/631379?page=2).
- OpenXR frame loop: [xrWaitFrame](https://registry.khronos.org/OpenXR/specs/1.0/man/html/xrWaitFrame.html),
  [xrBeginFrame](https://registry.khronos.org/OpenXR/specs/1.0/man/html/xrBeginFrame.html),
  [Khronos forum: runtimes tune the wait](https://community.khronos.org/t/disabling-automatic-xrwaitframe-delay/108147),
  [Khronos forum: SteamVR blocks in xrBeginFrame](https://community.khronos.org/t/need-help-retrieving-frame-timings-from-openxr/110914),
  [Khronos forum: back-to-back calls gummed to 45](https://community.khronos.org/t/speeding-up-xrwaitframe/108028),
  [REFramework VR.cpp (sync modes)](https://github.com/praydog/REFramework/blob/master/src/mods/VR.cpp),
  [Valve GDC 2015, Advanced VR Rendering](https://media.steampowered.com/apps/valve/2015/Alex_Vlachos_Advanced_VR_Rendering_GDC2015.pdf).
- VRS and upscaling: [vrperfkit](https://github.com/fholger/vrperfkit) (`src/d3d11/d3d11_variable_rate_shading.cpp`),
  [OpenXR Toolkit foveated rendering](https://github.com/mbucchia/OpenXR-Toolkit/blob/gh-pages/fr.md),
  [NVIDIA: Turing VRS](https://developer.nvidia.com/blog/turing-variable-rate-shading-vrworks),
  [NVAPI (MIT)](https://github.com/NVIDIA/nvapi),
  [Varjo: 20% with OpenXR Toolkit](https://varjo.com/blog/dynamic-foveated-variable-shader-rate-with-openxr-toolkit-and-aero-a-k-a-foveated-rendering),
  [FSR 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR/releases/tag/v1.0.2),
  [NIS](https://github.com/NVIDIAGameWorks/NVIDIAImageScaling),
  [CAS](https://github.com/GPUOpen-Effects/FidelityFX-CAS),
  [openvr_fsr](https://github.com/fholger/openvr_fsr).
- Engines: [UE3 split-screen optimization](https://docs.unrealengine.com/udk/Three/OptimizingForSplitscreen.html)
  (search snippets only), [UE XR performance features](https://dev.epicgames.com/documentation/unreal-engine/xr-performance-features-in-unreal-engine).
- D3D11 and drivers: [D3D11_CREATE_DEVICE_FLAG](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/ne-d3d11-d3d11_create_device_flag),
  [D3D11 multithreading](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-render-multi-thread-intro),
  [ID3D11Multithread](https://learn.microsoft.com/en-us/windows/win32/api/d3d11_4/nn-d3d11_4-id3d11multithread),
  [NVIDIA Low Latency Mode](https://www.nvidia.com/en-us/geforce/news/gamescom-2019-game-ready-driver/),
  [hardware-accelerated GPU scheduling](https://devblogs.microsoft.com/directx/hardware-accelerated-gpu-scheduling/).
- Not found: published millisecond costs of FSR 1 at VR resolutions; what SteamVR's
  `motionSmoothingOverride` values mean; whether UE3 shares shadow or visibility work across the
  views of one view family; the DLSS SDK license's compatibility with GPL-3.0 (not searched).

## A Quest stuck at half rate after a load: the early wait, per headset since 2026-11-07

The owner's QA on a Quest 3 (Steam Link and Quest Link): every loading screen dropped the headset to half rate (fpsVR 40-45,
more than half the frames reprojected) and it never recovered until the level was left and entered again. The game kept
handing the runtime a frame every 13.89 ms (72.0 fps, the probe's `2026-11-07_02-5x-quest-dropped`), its work light (render
thread 3.5 ms, GPU 1.7 ms), but with `earlyFrameWait = 1` SteamVR's CPU frame time (xrWaitFrame's return to xrEndFrame) read
13.76 of 13.89 ms. Switched live to the late wait (`earlyFrameWait = 0`): the CPU frame time read 10.92 ms and fpsVR climbed back
to 72 at once; a later load dropped it and it recovered by itself. So `[Performance] earlyFrameWait = auto` (the default, or the
key absent) is the late wait for a streamed Meta headset (`colour::StreamedHeadset`: a Quest by name, SteamVR's `oculus` tracking
system, Virtual Desktop) and the early wait otherwise (the PS VR2 needed it for 90 here in October); `0`/`1` force either.
Codex's read of the mechanism (research only): the runtimes adjust their prediction and throttling from submission feedback,
and a frame waited for before a stall goes stale while the clock runs; neither runtime publishes its recovery rule.
**[verify]** the PS VR2 with the early wait still at 90 on today's lighter frame (one Draw), and whether the late wait would now
do as well there.

## Quest cadence detection and app-side recovery experiment (2026-11-07, quest-pacing)

**Later owner measurement supersedes the earlier recovery claim above:** on both Meta's OpenXR runtime and SteamVR
over Quest Link, post-load Presents stayed around 37-56/s at 72 Hz with ~3 ms render work and ~2 ms GPU work. Two scene
Draws temporarily returned after loading; one Draw later resumed without restoring cadence. A FOCUSED -> VISIBLE ->
FOCUSED transition correlated with full-rate recovery. We act on a latched Meta scheduling/ASW hypothesis; the mod's
timestamps alone do not establish the internal compositor decision. Players never need to change runtime/Link settings.

### What the public APIs actually offer

- [Meta's PC performance statistics](https://developers.meta.com/vr/documentation/native/pc/dg-performance-stats/)
  describe ASW engaging when native frame rate cannot be met. They provide no app-side OpenXR ASW reset command.
- [XR_FB_display_refresh_rate](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/fb/fb_display_refresh_rate.adoc)
  offers enumeration, current-rate query and a **request**, not a guaranteed mode switch or ASW reset. The
  [request reference](https://registry.khronos.org/OpenXR/specs/1.0/man/html/xrRequestDisplayRefreshRateFB.html)
  requires an enumerated rate (or zero); we use only enumerated, nonzero rates. Re-request current first; if cadence
  stays bad through the cooldown, request the nearest other listed rate for 0.5 s, then request the original back.
  Restoration is queried and retried once a second until confirmed. A single-rate list cannot do a cycle.
- [Khronos' runtime inventory](https://github.khronos.org/OpenXR-Inventory/runtime_extension_support.html)
  lists refresh control and `XR_META_performance_metrics` for Meta PC, but **not** `XR_EXT_performance_settings`.
  This is a support snapshot, not our capability gate: enumerate the live runtime before enabling extensions.
  Every advertised extension is logged at startup. Meta PC support must not be inferred from Quest Android docs.
- [XR_EXT_performance_settings](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/ext/ext_performance_settings.adoc)
  supplies CPU/GPU **hints**. If actually listed/enabled, the last action pulses BOOST for 0.5 s and returns each
  accepted domain to SUSTAINED_HIGH (the specified default). An ignored hint may do nothing; this is not an ASW API.
- [XR_META_performance_metrics](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/meta/meta_performance_metrics.adoc)
  is telemetry, not a scheduling actuator. [XR_FB_space_warp](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/extensions/fb/fb_space_warp.adoc) supplies application
  motion/depth data for Application SpaceWarp, not a PC ASW disable/reset. Neither is enabled as a recovery action.
  No private `XR_OCULUS_ovrsession_handle` route: [Meta's own response](https://communityforums.atmeta.com/discussions/dev-openxr/cannot-find-documentation-for-oculus-xr-extensions/822121/replies/999853)
  says that interface is undocumented and intended for removal. No runtime configuration files or debug tools touched.
- [OpenXR rendering rules](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/rendering.adoc)
  recommend beginning before graphics work; they do not promise that `xrEndFrame` returns immediately.
  No focus-forcing API or legal arbitrary `xrEndSession` reset is supplied by the
  [session lifecycle](https://github.com/KhronosGroup/OpenXR-Docs/blob/main/specification/sources/chapters/session.adoc).

### Implementation and settings (ASI/LE1MEVR.ini, live-read once a second)

```ini
[Performance]
pacingRecovery = auto
pacingRecoveryTries = 3
frameLoop = halcyon
; explicit comma-separated list: refresh,refresh-cycle,performance (order preserved)
; pacingRecovery = off disables automatic detection/actions
; frameLoop = full overrides earlyFrameWait; halcyon preserves that existing setting
[Debug]
pacingRecoveryRequest = 0
; increment to a positive new number to force one recovery attempt, including without XR
```

`auto` enables the ordered list only for `colour::StreamedHeadset()`; PS VR2 keeps its existing early-wait policy,
with no automatic actions or new per-frame cycle measurement. Invalid list tokens fail closed. Tries clamp to 0-16;
zero allows diagnostic detection but no actions. Explicit Debug force bypasses eligibility/auto selection, **not** the
cooldown, attempt budget or capability checks; no XR produces a logged refusal. Force uses refresh if no list is enabled.

The pure core detector consumes Present-to-Present timestamps, useful render-thread CPU cycles divided by the same
TSC-frequency estimate as the probe, and the display period. CPU cycles inside wait/begin/end/swapchain wait are removed;
sleeping is absent from the cycle counter. Display period comes from the live refresh query, otherwise the shortest valid
prediction observed this session (prediction periods may themselves reflect throttling). That fallback is less certain.
After >=3 s of focused, uncapped, valid samples, delivered/display rate <=0.6 and useful-work p90 <=0.5 periods enters Stuck.
Any interval >250 ms, invalid reading, unfocused frame, missing world/pawn, menu, flat/cine/game-mode cap or deliberate
stereo hold clears the evidence window. Recovery requires a three-second window >=0.85 rate sustained for another second.
Each action is >=10 s after the preceding one, including across loads; attempts reset only on a new nonzero WorldInfo
identity. Unknown worlds and ordinary stalls do not replenish the budget. Reused world addresses conservatively retain it.
`quest pacing:` entering/recovering/recovered/gave-up messages, API results and a ten-second cumulative heartbeat accompany
a `questPacing` snapshot JSON block. Recovery means cadence improved, not proof of which API caused it.

`full` caches a waited **and begun** N+1 ticket at N's tail, with its original XrFrameState. Both one-Draw and two-Draw
paths render after it. Bootstrap begins at the first Present. A failed begin retains its waited ticket; a failed end
is logged and retired after the paired end attempt, as the rendering specification recommends, rather than resubmitted.
A load finishes the original begun prediction (logs age >250 ms), then gets a fresh
one; it never inserts a replacement begin or a blank submission. STOPPING clears the slot after the session ends.
Visible/focused transitions keep pairing. Live loop switches finish existing tickets. Cine/stereo pacing holds remain.
Controller OnFrameBegun moves with begin in full mode; Halcyon's exact render-pose tagging remains in place.
Probe `next_wait_*`, `next_begin_*`, `next_input_*` and `next_frame_begun_end` distinguish N+1 from N; `frame_prepared`
ends pre-wait pacing and `frame_ready` starts copies/layers even with cached begin. The analyzer understands both schemas
and excludes end-call CPU busy time from useful work; its per-second work previously included end-call wall time.

### Verification and limits

- Offline: `QuestPacingTests` covers the 3 s gate, rate/work rejection, p90, stalls/focus/mode exclusion, hysteresis,
  10 s cooldown, per-world budget, force and cached-ticket ownership. The separate `mevr-quest-pacing-host-tests`
  drives the actual host dispatcher with fake XR functions: no headset, unsupported refresh/performance extensions,
  same-rate request, alternate-rate cycle and restoration, single-rate refusal, request rejection, STOPPING restoration,
  BOOST/HIGH pairing, and PS VR2 auto-off. Each case gets its own process/settings under `tests::TempRoot()`.
  Run `mevr-tests` (also builds the host tests) and the full CTest suite on build. `PerfProbeTests.py` checks synthetic
  old/new capture rows, including bootstrap's two waits, copy/mirror attribution and XR CPU-wait exclusion.
- Fake headset: increment Debug request; expect entering/recovering and either extension results or an unavailable
  reason. With API validation, A/B early/late/full through loads, both Draw paths, menu/cine, focus, STOPPING/restart and
  live option switches. Check exactly one wait/begin/end per submitted ticket, original prediction ownership and layers.
  Simulate single/multiple-rate lists, asynchronous changes, rejected requests and restoration failures. Fake success
  validates dispatch/pairing only; it cannot validate Meta ASW recovery. These live-runtime checks remain unrun here.
- Owner Quest: same save/location and repeated loads on **each** Meta OpenXR and SteamVR, halcyon then full, 30 s probes
  spanning the stuck interval and action outcome. Confirm sustained near-72 cadence, actual original refresh restored,
  no blank flashes or tracking/tag regressions, and preserved cinema/menu caps. Recheck PS VR2 defaults separately.
- Risks: listed APIs can be ignored or list only the current rate; cycling may visibly flicker; a begun prediction ages
  during loading/cine holds; runtime error paths need validation; CPU cycle conversion is an estimate, not GPU
  headroom measurement. Temporary hints/rates can only be restored when the runtime accepts calls; focus/off/STOPPING
  expedite restoration, pending changes retry while a session remains available. No guarantee of a compositor reset.
- Sandbox verification: normal CMake regeneration succeeded, but MSBuild SDK discovery was denied access to the user
  SDK directory before compiling. Direct MSVC checks passed: detector tests and all ten host-dispatch cases at /W4 /WX;
  the changed host/probe translation units at /W4 /WX; Halcyon's changed units at its existing /W3 policy. Both analyzer
  tests, SPDX and three CTest checks (analyzer, RVA table, OKF) passed. A complete linked ASI, full CTest and hardware
  checks remain separate gates.

## Frame pacing on the sequels (2026-11-27, lane BETA2; T10, ledger R24)

ME1's module now runs in the ME2 and ME3 hosts too: one `plugin/QuestPacing` (its MevrBridge bodies moved into
`mevr::host::quest_pacing::Init`, `FullFrameLoop`, `Enabled`, `Frame`, `Stopped` and `EarlyFrameWait(autoEarlyElsewhere)`),
LE1 still reaching it through `MELEVR::MevrBridge::EarlyFrameWait`, `FullFrameLoop` and `QuestPacing*`, the sequels through
`MevrSeams` group 7 of the same names (`src/halcyon/MevrSeams.h`, implemented in `plugin/HalcyonSequelBridge.cpp`), the
waited/begun frame's ownership ME1's `vr::quest_pacing::FrameSlot`. Built, unit-tested, **not run** (another lane held the game).

**What each sequel renderer does now (`[MEVR]` in `src/halcyon/le2/me2_xr.cpp` and `le3/me2_xr.cpp`):**
1. After the refresh-rate function is resolved: `QuestPacingInit(instance, xrGetInstanceProcAddr, XR_FB_display_refresh_rate
   enabled, false)`. The sequels' instances don't enable `XR_EXT_performance_settings` (Meta's PC runtime doesn't list it
   either), so the `performance` action logs `unavailable` and the cycle moves on; the refresh actions work as on LE1.
2. `RunFrame`: a frame the previous `RunFrame` waited for (the early wait) or waited for and began (`frameLoop = full`) is this
   frame, with its own `XrFrameState`; no second `xrWaitFrame` over it, no second `xrBeginFrame` over a begun one (ME3 keeps a
   waited one through a failed begin, ME1's rule; ME2 goes on after a failed begin as upstream always did).
3. After `xrEndFrame`: `QuestPacingFrame` with the session state, the frame's prediction and period, the layer count and the
   end's result, the world's identity (`EngineProbe::ReadWorldIdentitySEH`: the player controller's WorldInfo, read only while
   the watch runs) and `capped` for everything that isn't the player's world at full rate: the display lock's deliberate half
   rate (the cinema screen's, or `FullRefreshPacing` off), a flat panel or the 3D screen, any game mode but 0 (gameplay) and 4
   (the vehicle), Halcyon's own menu, our menu (the module's own check), no world, no pawn.
4. Then, only with `EarlyFrameWait()` or `FullFrameLoop()`: the next frame's `xrWaitFrame` (and `xrBeginFrame` with the full
   loop, publishing the controllers then) between `QuestPacingNextFrame(true)` and `(false)`, as LE1's tail.
5. STOPPING: `QuestPacingStopped()` before `xrEndSession` (a temporary refresh rate put back), the slot cleared after.
6. The Present seam (`MevrSeams::PerfPresentBegin/End`) calls `quest_pacing::PresentBegin/End` first, as LE1's; the probe's
   adapter on the sequels takes the module's `RuntimeCall` and `NextFramePhase` (they were stubs).
7. **What replaced what:** upstream's display lock (`PaceDisplayLockedAer` on ME2, `PaceDisplayLocked` on ME3: a sleep before
   `xrWaitFrame` to one display period with `StereoFramePacing` and `FullRefreshPacing` on, their defaults) stands down at one
   period for a frame the early wait or the full loop already waited for (the runtime's `xrWaitFrame` paced it; the sleep would
   sit between that wait and its begin). Its half rate (two periods) still holds and is reported as `capped`. With the late wait
   (the sequels' default) no frame is ever in the slot, so the lock runs exactly as before.

**The defaults:** `[Performance] pacingRecovery = auto` (the actions only for a streamed Meta headset,
`colour::StreamedHeadset`; never on Virtual Desktop's runtime under auto), `pacingRecoveryTries = 3`, `frameLoop = halcyon`:
ME1's. `earlyFrameWait = auto` keeps each sequel's late wait **for every headset**: for a streamed Meta headset that is ME1's
auto too (the late wait recovered the Quest at half rate, above); for any other headset ME1's auto waits early (the PS VR2
needed it for 90 Hz in October), which on the sequels is an owner question until a fake-headset A/B
(`tools/perf-ab.ps1 -Key earlyFrameWait -Values 0,1` on ME2's Save 4 and ME3's Save 31) shows the early wait at least as good
there. `earlyFrameWait = 1` forces it on any game. The rule is `vr::quest_pacing::EarlyWait` (unit-tested for both policies).
The keys are per game (`[Performance.LE2]`, `[Performance.LE3]`; core/vr/SettingsKeys).

**On a headset that isn't a streamed Meta one (the fake headset is SteamVR's null driver):** `earlyFrameWait` auto answers the
late wait, so the tail never waits and the slot stays empty: the wait, the begin and the display lock run as before; with no
actions `QuestPacingEnabled()` is false, so no world is read and the detector only suspends. New log lines, once each and
then every 10 s: `quest pacing: pacingRecovery=auto effectiveActions=0 maxTriesPerLevel=3 (10 s cooldown)`, `frame loop:
xrWaitFrame at Present, after the game rendered the frame (upstream) ([Performance] earlyFrameWait = auto: not a streamed Meta
headset; this game keeps its renderer's late wait until the early one is measured)` and the heartbeat `quest pacing:
heartbeat frames=... snapshot={...}`; snapshots carry a `questPacing` block on the sequels too.

**ME1 unchanged:** LE1's tree is untouched (`xr_session.obj` and `d3d_capture.obj` disassemble identically before and after);
`PerfProbe.obj`, `TestLoop.obj`, `HalcyonBridge.obj` differ only in debug info; in `QuestPacing.cpp.obj` every function is the
same code except `MevrBridge::QuestPacingFrame` (the same expression, its last branch laid out differently) and an alignment
`nop` in `FullFrameLoop`; `MevrBridge::EarlyFrameWait` is now a jump into the shared function with ME1's policy, whose rule and
log line the tests pin (`mevr-quest-pacing-early-auto-le1` checks the line word for word).

**To check:** a streamed Quest (Link, and Virtual Desktop) holding full rate after loads on each sequel, fpsVR and the log's
`quest pacing:` lines (notes/headset-checklist.md section 8); the fake headset's log lines above on one run per sequel.
