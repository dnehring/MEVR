<!-- SPDX-License-Identifier: MIT -->
# Performance

The performance modes, how frame time is measured, and the render levers. Moved verbatim from CLAUDE.md on 2026-11-27 (its "Systems" table is the map of these files); keep it current when the system changes.

## Performance modes

- LE1 performance modes ([research/60](../../research/60-performance-modes.md), 2026-11-06, the owner: "better performance modes in
  our settings"; `core/vr/PerformanceModes`, unit-tested; `plugin/MainMenuSettings`): Display's **Performance** row, Quality /
  Balanced / Performance, each a bundle measured at Eden Prime's heavy cells: the render resolution (100%, 85%, 75% of the
  headset's eye on the Render resolution slider, any other step reads Custom since 2026-12-06; a restart applies it, the
  row's note says when one waits), `[Upscale] method`, `[Performance] minScreenRadiusPx`,
  `[SystemSettings] FoliageDrawRadiusMultiplier`, `DynamicShadows`, `AmbientOcclusion` (live within a second). **Balanced is
  the shipped defaults** (a fresh install reads as Balanced; keep the two in step when a default changes). Any bundled value
  set by hand shows **Custom** (a shown-only chip) with what differs from the nearest mode. Advanced > Performance has each
  lever as its own row, FSR sharpness (no mode's), and Halcyon's fixed sizes (the ladder, relabelled by width). Motion blur is
  never a mode's. A mode writes every bundled key; an old file's `minScreenRadiusTenths` (read first by RenderLevers) is
  emptied. Log `main menu: performance mode ...`; offline look `mevr-menu-preview`'s `section-display-perf-*.png`,
  `advanced-perf.png`. **Scripted menu tests:** `tools/make-menu-recording.py` writes a replay whose right ray clicks document
  points (open the menu with its key: the both-sticks hold counts only live controllers; wait a few seconds after a scroll,
  RmlUi's smooth scroll keeps moving; needs main's 303238d, else Halcyon's low-level hooks eat the desktop's input).

## Frame timing, measuring without a person, the render levers

- **Frame timing** ([research/22](../../research/22-performance-levers.md)): `tools/perf-probe.ps1 [-Seconds 20
  -Delay s -Tag x]` writes `perf.request` (or our menu's Diagnostics, or the VR hands tab: "Measure frame
  timing"); `plugin/PerfProbe`
  records each frame's steps on the render thread (time, busy time, draws, GPU timestamps mapped onto the
  CPU clock, access violations) and each game-thread tick into `perf\<stamp>-frames.csv`, `-ticks.csv` and
  `-probe.json`, then `python tools/perf-probe.py [--latest]` says whether the render thread, the GPU or
  the game thread sets the pace. Since 2026-12-09 each frame row also carries the render levers' occlusion counters from the
  frame's start to the first eye's capture and to Present (`occ_<name>_pass0` / `_present`: Umbra's query reads, unready and
  hidden answers, the engine's own reads, held visibility's marks, new and refused instances, and the draws inside scene render
  0, 1 and any other; `core/vr/FrameProbe` `OcclusionCounter`, `render_levers::ProbeCounters`; research/125 7h), and
  `tools/perf-spike-stacks.py --first-draws N [--max-marks M]` splits the stacks by the first half's draws instead of the
  render work. Since 2026-12-09 (research/125 7j) each frame row also carries **the GPU time of each scene render's stages**
  (`gst_<stage>_r<render>`: the whole render, the opaque base pass, the engine's occlusion queries, the lights, the
  translucency, the foreground pass, the post-process finish, sharePass 5's second-eye replay; render 0 and 1 the frame's
  first and second, 2 a capture's), from GPU timestamps the render levers' pass hooks take while a capture runs
  (`vr::frame_probe::GpuStage`, `perf::GpuStage`); `tools/perf-probe.py` prints them as "GPU stages". Where sharePass stands
  down (ME2, ME3) only the foreground and finish hooks exist unless `[Performance] gpuStageHooks = 1` is in the file at the
  game's start (a development switch, off for players: the other four as timing-only hooks). Its "poses -> submit, wall" row is what fpsVR / SteamVR call the CPU frametime
  (xrWaitFrame's return to xrEndFrame, wall time: holds and idles count; research/35 attempt 41); `tools/fpsvr-session.py`
  reads fpsVR's own per-session records (`%LOCALAPPDATA%psVR`) of what the player's headset sessions showed. Seams: `MevrBridge::PerfPresentScope` / `PerfPass0Captured` /
  `g_perfDraws` and the wrapped `xrWaitFrame` / `xrBeginFrame` / `xrEndFrame`. `tools/perf-monitor.ps1`
  adds whole-GPU load; `tools/sample-render-thread.ps1` samples the render thread's stack from outside
  (`mevr-stack-sampler`): where its time goes by module and function, no redeploy.
  **Measuring without a person** (research/35 attempts 40-43): `tools/fake-headset.ps1 -On` (SteamVR's null driver; `-Off`
  gives the real headset back; it also registers the null driver's chaperone universe "2", else vrmonitor launches room setup
  after every SteamVR start and vrserver kills the game at the title 5 s later, silently: research/35 "Setup for measuring"; **it also
  pins the game's OpenXR runtime to SteamVR's manifest** through `[Debug] openxrRuntime` in the deployed `LE1MEVR.ini`, which the
  host's static loader takes as `XR_RUNTIME_JSON` (`plugin/HalcyonBridge`): the machine's active runtime is Virtual Desktop's or Meta's
  while the owner tests a Quest, and the null driver lives in SteamVR (xrGetSystem -35, 2026-11-09); `-Off` removes the key), `tools/launch-game.ps1` (EA's Link2EA from a scheduled task, PLAY and the title's Enter by
  keyboard from a foreground shell; never start the game from this shell: the harness's job object breaks the EA app;
  **`-Steam`** asks the running Steam instead, which works while the EA app sits in a job: research/50),
  `tools/console.ps1 "mevr density 2000"` (the densest mesh cells), `"mevr crowd 1000"` (where the characters stand),
  `"mevr stream list"` / `"mevr stream touch <BioTriggerStream_N>"` (a hub's streaming volumes: touching one streams its area
  in as the player's walk would; the Citadel's Wards, Presidium, C-Sec: research/50), `"god" "ghost"` then `"set SFXPawn_Player Location
  (X=..,Y=..,Z=..)"` to move Shepard (Actor.SetLocation through ProcessEvent did nothing until 2026-11-03: the gotcha in CLAUDE.md), `tools/spot-survey.ps1`
  (each thread's work, the GPU's, draws and characters near per spot under a replayed head recording; a spot's fourth word
  is a volume to touch first; `tools/make-look-recording.py` writes a head turning a full circle, so every direction counts), `tools/measure-levers.ps1 -Key k -Values 0,1 [-Inputs]`
  (an A/B under the replay; `-Inputs` walks and shoots as recorded), `tools/fpsvr-session.py` (what fpsVR recorded).
  Eden Prime's heaviest cells: (-31000, 145000, 900) and (-33000, 147000, 400), 4,100 draws. The Citadel (John's Save 96,
  research/50): crowds are cheap (skinned meshes 1.0-1.15 ms of render thread), the Presidium's 3,200 draws its peak.
  LE1's menus take real input (`keybd_event`, a click) with the game window in front; posted keys reach them only as Enter. Live render levers
  (`plugin/RenderLevers`, [research/32](../../research/32-ue3-vr-performance.md)) in `[Performance]` of `ASI\LE1MEVR.ini`:
  `sharePass` (**default 5 since 2026-11-05**, the owner: "the dev settings should be default"; 1: the second eye renders
  on the first's scene renderer, no second visibility; 2: as 1
  but the second eye is a replay of the first's recorded D3D11 calls with the view's bytes substituted,
  `plugin/DrawReplay`; **3** ([research/37](../../research/37-single-pass-stereo.md), 2026-10-25): the second render keeps
  its Umbra resolve (two Draws with one resolve deadlock the game thread in Umbra's command ring) but its pass
  functions return at once and its finish replays the first eye's tail with the translated view-projection replaced
  whole by `T(pvt2 - pvt1) x TVP2` (the eye lives in every draw's LocalToWorld, not in the per-view matrix); a correct
  second eye at 10.9 ms against 11.4 with both engine renders at the heaviest cell: the recording costs what the
  replay saves (the recorder holds references in a generation set, holds none for samplers, shaders and state objects,
  and records from the tail mark, 2026-10-26; the probe's "before the wait" step counted the present path twice under
  the early frame wait until the same day); **5**: one FViewportClient::Draw a frame (Halcyon's second Draw skipped through `g_oneDrawStereo`,
  pass 0 recording what pass 1's view would be, `MevrBridge::RecordPass1View`), the first render recorded and replayed
  in its own finish hook with the second view synthesised in the host (a scene render into another target than the eye renders', a
  SceneCapture2D's, takes no eye index and runs untouched, counted as a capture in the levers line, 2026-10-27): the
  engine's own right eye to within temporal noise, 9.1 ms against 11.4 (20%) at the heaviest cell, `replayInverse = 0` drops the inverse-matrix pair; **each eye
  renders on its own frustum** (`oneDrawWindow = 0`, the default since 2026-11-07: on the symmetric window, mode 1, the
  owner's QA saw whole meshes drop out frame by frame in both eyes, a floor piece at Eden Prime's fires and the arms and gun
  after a look up and back, gone with the eye's own frustum, research/37's 2026-11-06 section); `oneDrawWindow = 1` is the
  symmetric window (an object only in the other eye's outer wedge then stays visible, 24% of each eye's rendered columns
  never shown); **`otherEyeWedge`** (1 from 2026-12-01, 2 since 2026-12-04; the player's to try with `oneDrawWindow` and
  `earlyFrameWait` in Advanced > Performance > Experiments since 2026-12-06, research/111 issue 7; research/37 "The other eye's wedge": with each eye on its
  own frustum the frame's only render is the left eye's, and an occlusion box only the right eye's outer wedge holds, 40-54
  degrees right on a Quest 3, rasterises nothing against the left eye's depth, so objects entering the right edge while the
  head turns right appeared late; the engine's query boxes (`FD3D11DynamicRHI::EndDrawIndexedPrimitiveUP` inside the
  before-lights pass and Umbra's `IssueOcclusionQueries`) are tested against both eyes' frusta, `core/vr/OtherEyeWedge`, and
  a query whose box only the other eye holds reads "visible"; the levers line's `the other eye's wedge` counts; in busy
  places like the Presidium that forced 10-15 objects a frame visible and was 0.5.0's head-turn stutter, research/111 "The
  wedge in the owner's headset"; **`otherEyeWedge = 2`** (the default since 2026-12-04, the owner's yes, "tune it back if it's
  too aggressive": 1 is the fallback; research/111 "The wedge without its cost"): the second
  eye's replay, which already redraws the engine's before-lights boxes with its own matrix against its own depth, begins
  and ends a query of ours around each marked one (`draw_replay::SetQueryTap`), and the engine's read answers with its
  count when the GPU has it, "visible" when not yet; Umbra's boxes aren't replayed and stay "visible"; the levers line's
  `the second eye's wedge test` counts);
  **`replayElide`** (ME1, **default 1 since 2026-12-06**, the owner; research/118 stage 2, 2026-12-04): one Draw's recording of the first eye's tail
  leaves out every state set (a stage's constant buffers, shader resources, samplers or shader, the input layout, vertex
  and index buffers, topology, blend and depth-stencil states) that repeats what the recording itself set since the tail
  mark; the first eye's calls still all reach the driver, only the replay's copy is shorter (stage 0 counted 75% of the
  tail's state sets as repeats at the Presidium). Rasterizer states, viewports, scissor rects and targets are always kept
  (the replay rewrites them per eye). The levers line's `repeated state sets left out of each recording`; the tail census's
  dry run then counts the repeats still recorded (near 0 with it on, but for `RSSetState`, which is never left out). Measured
  2026-12-04 at the Presidium: 43-58% of the replayed calls left out, pictures unchanged, about 0.4 ms of the render thread
  by stacks (research/118 "Results: stage 2"); 0 keeps every state set;
  **`gameplayExactTag`** (ME1, default 1 since 2026-12-03, research/111: a player's microstutter on head turns, stick turns
  smooth): a gameplay frame goes to the headset tagged with the head pose it was drawn with (its pair's own arm, as
  conversations' `[POSEEXACT]`), not Halcyon's dialled `poseTagDelayFrames` (2), which is a present of head motion off on every
  frame drawn one present back instead (most of them on the fake headset, more under CPU load); 0 gives the dialled delay
  back, live; `[MEVR-TAGDEPTH]` in `MELEVR_Log.txt` every 10 s: how many presents back the pairs were drawn and how far each
  tag is off while the head turns; `eyeScissor = 1` (2026-10-26, off by default) scissors each eye's scene draws to the columns it shows with
  the occlusion queries exempt, through scissor-on clones of the engine's rasterizer states, which keep scissoring off:
  worth 1% of GPU at the heavy cell, since the one render's visibility needs depth over the whole window and the cell
  is draw-bound; research/37's 2026-10-26 section, with the vtable re-entrancy lesson); while no record of
  pass 1's view matches the rendered one for 3 frames (the intro's cine camera after a level load: a view edited after
  pass 0 recorded it) the host clears `g_oneDrawStereo` and Halcyon's second Draw resumes until 30 frames match again
  (log `one Draw: ... Halcyon's second Draw resumes`, the levers line's `its health:`); **the second eye's screen-space
  matrices** (research/37 "the right eye's shadows slide with the head", 2026-11-11; `replayScreenMatrices`, default 1):
  `ScreenToShadowMatrix` and `ScreenToWorld` are CPU-built from the first eye's view (`S x Inv(TVP) x R`), so every pixel
  shader the game creates is read for them (its RDEF, `core/d3d11/ShaderReflect`; `[MEVR]` seam in Halcyon's
  CreatePixelShader hook, `MevrBridge::NotePixelShaderCreated`) and the replay rewrites them before such a draw with
  `C x M1` (`core/vr/ScreenMatrix`, unit-tested, and a WARP replay test), the first eye's bytes put back after; the levers
  line's `screen-space matrices:` counts and its ScreenToWorld self-check; **the engine's 4 MB dynamic
  vertex and index rings wrap (a DISCARD map) inside the recorded tail** on 4-5% of quiet frames and far more in combat,
  and the draws before the wrap would read the post-wrap contents in the replay (the strobing right eye of the first
  headset session: the fog quad drawn from garbage): the recorder copies such a buffer on the GPU into a shadow just
  before the discard and the replay binds the shadow for those draws (`large buffers discarded inside the tail: N frames
  (M discards, K shadowed)` in the levers line; an unshadowed one blocks the frame); the recording's 1.1 ms
  is 33,000 hook entries a frame, not copies (its maps are 17 KB a frame; the 7.7 MB are UpdateSubresource's). **d3d11
  keeps a vtable per context and swaps its draw, clear, copy and dispatch entries between variants of each method as
  the context's state changes**, so a hook in that vtable or on one variant's body misses calls: the recorder hears
  the draws through `[MEVR]` seams in Halcyon's own hooks (`MevrBridge::Record*`) and hooks the other entries inline
  per variant. **A fault on the render thread inside a hook ends that thread behind the engine's own handler and the
  game thread then waits forever** (no crash, no log line but the first-chance one `CrashBreadcrumbs` now writes, three
  per address): after `FSceneRenderer::Render` returns, the renderer's views are freed, so read them inside the render
  (a pass or finish hook) or at the deleter, and wrap render-thread work in SEH), `umbraQueryWait` (0: the Umbra resolve never spins for a query result), `pCoresOnly`,
  `perEyeOcclusion` (**default 0** since 2026-10-24, research/35 attempts 34-37: the frame's second scene render gets its
  own copy of the engine's per-primitive occlusion history, a 0x48-byte TSet at the view state's +0xD10, swapped in
  around it; it removed the second eye's 4-5 ms spin for the first eye's queries, but in the headset every ~10th frame
  then drew three times the meshes, and the wait only moved into Umbra's own result reads), **`umbraEyeMatrix`**
  (default 1, attempt 36: Umbra's occlusion queries are drawn with the eye's matrix (+0x1D0's world-space equivalent put
  into +0x260 around `UmbraCommander::IssueOcclusionQueries`), which fixed the objects popping with head motion in the
  life-size stereo's mode 2; the engine's own occlusion boxes already used +0x1D0), **`scissorToEye`** (LE2 and LE3,
  default 1 since 2026-11-30, research/102 section 5d: the engine's scissor rects, its lights' and projected shadows'
  screen bounds worked out on the CPU's symmetric window, are widened to hold their place in each eye's own image; without
  it a light is cut short in one eye, an unlit band with a straight edge, the mirror image in the other eye; an inline hook
  on the real `RSSetScissorRects`, `core/vr/WindowRect`; 0 the engine's own rects; gotchas/cpu-window-off-the-eyes-frustum),
  `umbraNeverHide` (default 0: in a stereo frame an Umbra query result of 0 counts as visible in both eyes; built for the
  same report on a wrong reading, kept as a test lever), **`keepBoundShaderStates`** (default 1 since
  2026-10-24, research/35 attempts 42-43: the D3D11 bound shader states the dynamic-mesh drawing policies rebuild every draw
  (ID3D11Device::CreateInputLayout each time, 300 a frame at a heavy spot) are kept alive by one extra reference through the
  RHI's own AddRef once their key (declaration, VS, PS) is constructed a second time; 15.8-16.5 -> 10.5-11.1 ms at the
  heaviest Eden Prime spot in a fresh session, ~1 ms warm; the kept set plateaus near 5,000 and memory stays flat; hazard
  noted there: a kept state outliving its vertex declaration), `minScreenRadiusPx` (**default 4 since 2026-12-06**, the
  owner's own value; 8 from 2026-11-04; 0 measures only; attempt 45: Umbra's visible
  instances whose bounding sphere projects below that radius in pixels of a 2160-high eye are not marked visible; the levers
  line carries the size distribution; 8 px is invisible and worth 0.3 ms at the heavy spot, 32 px 0.8 ms with pop-in),
  `umbraSharedVisibility` (default 0, attempt 46: three failed forms of "Umbra's resolve once a frame", kept as the record
  of Umbra's query pipeline, which runs across consecutive resolves regardless of eye; never set it); log
  `render levers:` (scene renders per frame, each one's time with its Umbra resolve's parts, the draw replay's counts);
  `tools/perf-ab.ps1 -Key <key> -Values a,b` alternates one and captures each; `tools/eye-diff.ps1` compares one
  frame's two eyes call by call (run it first: it says whether the replay's substitution covers the eye's constants).
  There is no depth pre-pass to skip: `0x76C1D0` is the base pass (research/32).
- **Video memory in the log** (`core/d3d11/VideoMemory`, all three games, 2026-12-08; research/78 "The second of them
  crashed": ME2 died of heap corruption 11 ms after the mod failed to make a plain 27 MB texture with DLSS on, and no line said
  whether the card was full). Windows' own figures for this process (`IDXGIAdapter3::QueryVideoMemoryInfo`, read every 250 ms
  from the renderer's Present through the perf seam): `video memory: <GPU>, N GB dedicated; this process may use B of it now`
  once; `video memory: local A used of a B budget (P%), shared ...; over the last N readings: peak, least headroom` every
  10 s (the budget is what is left after every other program on the GPU, the headset's streamer included; negative headroom
  means over it); `video memory: over budget: ...` (warn) the first time a 10 s window goes over; `video memory: <what>
  failed: <reading>; the device ...` (error) when a blit's copy texture, a depth-layer copy or the DLSS session could not be
  made. The session judge flags the last two (`video-memory-over-budget`, `video-memory-creation-failed`).

## The sequels' frame at their heavy places

- [research/94](../../research/94-sequel-performance-pass.md) (lane BETA11, 2026-11-28): ME2's Lazarus (fixtures by level
  state), Freedom's Progress and the Normandy, ME3's CIC, Firebase Dagger (`me3-combat.ps1`) and Earth's prologue (`open
  BioP_ProEar`). The render thread sets the pace; each eye's visibility step (`InitViews`: Umbra and the engine's occlusion
  reads) is 64-81% of its render. **With the sequels' late frame wait the GPU runs a frame a whole runtime period after the
  CPU issued it**, so the next frame's occlusion reads spin: `[Performance] earlyFrameWait = 1` halves the render thread
  (Earth 31.6 -> 7.3 ms) with no picture change. **The sequels' auto is ME1's since 2026-11-28** (the owner's answer to
  docs/trilogy-plan.md question 21; `plugin/HalcyonSequelBridge.cpp` `EarlyFrameWait(true)`): early for every headset but a
  streamed Meta one (a Quest over Link, Air Link, Steam Link, Virtual Desktop or ALVR), which keeps the late wait until the
  owner's Quest run. `umbraQueryWait`/`ue3QueryWait = 0` trade the waits for 25-45% more draws;
  **on ME2 they are 0 by default on a headset in SteamVR's own direct mode since 2026-12-08** (the PS VR2, lighthouse
  headsets, WMR through SteamVR: `vr::colour::WiredSteamVr`, ME2's `kLayout.queryWaitsOffOnWiredSteamVr`; a key in the file
  still wins, the log says `auto: a wired SteamVR headset`). SteamVR holds the GPU there for 4-5 ms after xrEndFrame and the
  waits spin through it: about 2 ms of render work a Quest doesn't pay, and the owner's PS VR2 fight had half the late
  frames with them off ("much smoother"; research/125 section 7c). Streamed headsets and ME1/ME3 keep the waits;
  `[Stereo] windowEyes` saves nothing; **FSR never runs on ME2** (`plugin/EyeCopy` upscales only a picture smaller than the
  eye images in both axes, and ME2's is at least 16:9).
- **`[Performance] heldVisibility`** (ME2 and ME3, default 2 since 2026-12-08 on the owner's yes, research/125 sections 7d-7e,
  `core/vr/HeldVisibility`): in a
  fight an eye render now and then loses its occlusion and draws everything in its frustum (ME3 7,650 draws an eye against
  2,600). 2 marks visible only the Umbra instances that eye's previous render marked plus a budget of new ones (300, or a
  quarter of what it held); nothing is held after a view jump (150 UU or 37 degrees), a stale eye (250 ms) or the first
  render; 1 counts only. ME3's Dagger fight on the PS VR2: late frames 56% -> 38%, render work 11.9 -> 10.1 ms median, draws
  p90 15.6k -> 10.2k; about 0.1 ms where nothing bursts. The hook (`UmbraCommander::InstanceVisible`) is in on both sequels
  for it (`kLayout.heldVisibilityVerified`) and does nothing else there. The levers' 10 s line carries its counts
  (`held visibility:`). The budget is `heldVisibilityFloor` (300) and `heldVisibilitySharePct` (25); 100 and 10 nearly end
  ME3's bursts (the right eye's 17% of frames to 2-3%) but cut its late frames only from 36% to 33% and hold back twice as
  many new instances (research/125 section 7f): a trial, not the default. Players choose in our menu since 2026-12-08 (the
  owner: "so others can get it how they want"): Advanced > Performance > Experiments, **Draw burst limit** Off / Standard
  (2 at 300, 25%) / Strict (2 at 100, 10%), each game's own; under a turning head on ME3 neither budget drew less in calm
  frames than the lever off (research/125 section 7g). ME3's query waits stay on: off, its late frames
  rose from 36% to 45%.
- **`[Performance] captureHoldM`** (metres, every game, per game; 0 = off; default 100 on ME2 and ME3 since 2026-12-09 on
  the owner's yes, 0 on ME1, where it finds nothing to take; `game/CaptureHold`, research/128): a level can keep a planar
  reflection rendering far from the player. ME2's Freedom's
  Progress keeps the Illusive Man's office loaded 332 m from the fight, its floor's `SceneCaptureReflectComponent` at 60 a
  second, so at 90 Hz every other frame drew about 1,300 more. The mod switches a reflection capture whose owner is farther
  than this from the player's camera and pawn off with its own `SetEnabled`, and on again within 80% of it; it never switches
  on a capture it did not switch off, and leaves 2D, cube and portal captures alone (their owner is the camera, not the
  mirror). At 100 in that fight: late frames 64 -> 0-2 a 12 s capture, p99 frame 22.2 -> 11.5 ms, render work p99 11.7 ->
  8.4 ms, the paused picture the same to 0.001% of pixels. `mevr captures` lists every live scene capture with its owner's
  distance (`on|off <i|all>`, `rate`, `maxdist`, `skip owner|users` to try one), `mevr captures hold` the module's state; the
  log says `capture hold:` at each hold and release. The engine's own `MaxUpdateDist` did nothing on ME2. Every planar
  reflection in the three games (19 on ME1, 9 on ME2, 12 on ME3) is one room's floor, wall, mirror, table or pond, listed with
  its own limit in research/128 section 9. ME1 (the Presidium, 2026-12-09): the module held all four far reflections and gave
  them back, and nothing changed beyond the rounds' spread: each has its designers' `MaxUpdateDist` (40-62.5 m), which ME1's
  engine honours (Halcyon's ME1 raises every reflection to 1000 a second, `src/halcyon/le1/pchud.cpp`). ME3's prologue (the
  second career's Save_0001): the hearing room's floor (no limit, 60 a second) renders from 155 m away; at 100 m late frames
  150 and 123 -> 1 and 4 a 12 s capture, p90 frame 21.2 -> 11.3 ms, draws p90 6,407 -> 3,713, the paused picture the same at
  four yaws.
- **`[Performance] planarReflections`** (per game; **0 on ME1** since 2026-12-11, the owner: "kill reflections for me1"; 1 on ME2
  and ME3; `game/CaptureHold`): a reflection capture renders once a frame from the one eye's view the frame's single scene
  render has (sharePass 5), and both eyes' floors sample that picture at their own screen positions, so the Citadel's
  reflective floors showed each eye a different reflection, as the shadows did. At 0 every `SceneCaptureReflectComponent` the
  object passes find (within 3 s of a level or chunk streaming in) gets a black clear colour (the game's alpha kept; its
  render target's `ClearColor` black too), a view distance of 1 cm and no `MaxUpdateDist`, and stays on: it renders an empty
  black picture whenever its floor is drawn (the engine's own skip; cheaper than the reflection it replaces). It is never
  switched off: the first version switched captures off a quarter second after the black look, and one whose floor was out
  of view had not rendered by then, so its floor kept the render target's first clear, UE3's default green (the Presidium,
  2026-12-11); a lower rate would not hold either, as Halcyon's REFLRATE puts every reflection capture back to 1000 a
  second. At 1 the game's look and on/off state come back (a re-attach: it renders the world at once). The distance hold
  leaves a blanked capture alone. Log `capture hold: ... renders black`; `mevr captures hold` shows each capture's state
  (`black`), `mevr captures` each capture's place (`at X Y Z`).
- **On the fake headset with nobody at the machine** the null driver sits at about 31 fps and the GPU at its P3 clock
  (705 MHz, `nvidia-smi`): compare render work, draws and `over %`, never the frame rate; GPU spans only within one stretch.
- A sequel's renderer preview (ME3) takes one launch per stretch: `launch.ps1 -Kill` refuses a relaunch ("Preview
  configuration changed since prep"), so a size or a start-time switch (`stereo.measure`) is a stretch of its own.
