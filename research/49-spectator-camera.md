# 49: The spectator camera for promotional stills and video (2026-11-03)

**Question.** The user wants promotional stills and video of what it is like inside the headset. Until now the only
pictures were the test loop's per-eye snapshots (each eye's wide, asymmetric projection with our layers composited on the
CPU), and the game's desktop window shows Halcyon's one-eye mirror without any of our layers. How do VR games make that
material, and can LE1 do the same?

**Answer.** A spectator camera: a third scene render, mono, 16:9, at 80-90 degrees, from a smoothed head pose or from a
pose placed freely, with the UI composited in, shown in the desktop window so any recorder takes it. Built as
`[Spectator]` (off by default), HostServices v24. How-to: [docs/recording-promo.md](../docs/recording-promo.md).

## 1. Sources

- **Prior art (from general knowledge, no source in this repository):** Beat Saber's smoothed first-person camera and its
  third-person "camera plus" mods, Half-Life: Alyx's and Valve's SteamVR "spectator" window, LIV's mixed-reality capture,
  and the guidance VR studios give for trailers: record a mono render at 80-90 degrees horizontal, smooth the head's
  rotation over a quarter second or so (raw head motion is unwatchable on a flat screen), and never use the eye images'
  wide, off-centre projections. **No claim here is from a fetched page.**
- **The smoothing:** the critically damped spring of Game Programming Gems 4 ("Critically Damped Ease-In/Ease-Out
  Smoothing", Thomas Lowe), the form Unity ships as `SmoothDamp`: no overshoot, settles within a few smoothing times.
  `core/vr/Spectator` applies it per axis to the position and to the rotation vector from the target to the current
  orientation.
- **Our own code it builds on:** the scope capture (research/39: spawning a `SceneCapture2DActor`, the render target,
  `SetView` + `ForceUpdateComponents`, the D3D texture search, the pair-arm pose), research/47 (`bUpdateMatrices`, the
  formats `execCreate` takes, a capture nested in the eye's render command, the final post pass bound to its own target,
  the owner-chain experiments with `capturehide`), the test loop's layer parsing and location (`plugin/TestLoop`), and
  Halcyon's Present hook (`d3d_capture.cpp`: `[MIRRORTHROTTLE]`, `[ME2PORT v2]`'s backbuffer-dirty gate).
- **Ghidra was not available:** the project `LE1` was held by another session's GhidraMCP server (started 14:36). So how a
  capture's probe picks its view actor was not read; section 3 settles what matters by experiment.

## 2. What was built

**Mod (`game/Spectator`, hot-reloaded).** A `SceneCapture2DActor` (`Actor.Spawn` on the player controller, the default
object's `bStatic`/`bNoDelete` cleared for the call as the scope capture does) with a `TextureRenderTarget2D` of
`width` x `height` (1920x1080, up to 3840x2160; `format = float` FloatRGB by default, `rgba8` A8R8G8B8), the player's
post-process chain, `bUpdateMatrices` off, the update skips off. Each tick after the cockpit's tick it is pointed
(`SetView`, then `ForceUpdateComponents`: the full re-attach after `SetEnabled`, `SetCaptureParameters` or an owner change,
else the transform only) at:

- `camera = head`: the head pose the view was built for (`view_anchor::Current()->head`, tracking space, roll removed),
  through the critically damped follow (`smoothS`, 0.25 s; 0 = the raw head), then into the world through the same frame
  (`engine::ToWorld`, `OrientationToWorld`, `BasisRotation`). The smoothing runs in tracking space, so a stick or snap
  turn turns the picture with the world exactly as the headset shows it, and only the head's own motion is smoothed.
- `camera = free`, set from the console: `mevr spectator at X Y Z YAW PITCH` (world units, degrees; a fixed camera, no
  smoothing: the tracking space moves under it, the world doesn't; `at` alone freezes the current pose) or `mevr spectator
  follow RIGHT FORWARD UP [LOOKUP]` (metres from the pawn in its heading, looking at the pawn LOOKUP above its origin;
  smoothed). `mevr spectator head|on|off|loc|status`.
- **No head-tracked view** (menus, conversations, cutscenes: `view_anchor` has no frame): a fixed camera stays, the others
  film the game's own camera (`CameraCache.POV`), and the host composites no layers (they have no pose to be seen from).

The field is `fovDeg` (85) across; `SetCaptureParameters`' `NewFOV` is taken as the horizontal field (UE3's
`FPerspectiveMatrix(halfFOV, SizeX, SizeY, ...)`) [verify: a still's horizontal extent against the eye's]. Each tick
publishes a `vr::spectator::Frame` (state, the render target's `FTextureResource`, size, format, generation, the camera's
tracking pose and both half-angle tangents, flags: mirror, layers).

**Host (`plugin/Spectator`, needs a redeploy).**

- Each quad layer's swapchain image is copied (`CopyResource` into a typeless texture of ours) as it is released: Halcyon's
  through the test loop's wrapped `xrReleaseSwapchainImage`, ours through `OnImageWritten`. The runtime owns an image once
  released, so it is never read after. The eye swapchains are skipped; the reticle's static pixels are uploaded once.
  Nothing is copied while the mod isn't capturing.
- At `xrEndFrame` (the test loop's wrapper, before the snapshot's arming) the frame's quads are located exactly as the
  snapshots locate them (`LocateQuads`, shared), the capture's D3D11 texture is found behind its `FTextureResource` (the
  scope source's guarded search, now `scope_capture_source::FindTargetTexture`), drawn into a 16:9 FP16 picture in linear
  light with SDR white at 1 (a float capture times Halcyon's `floatWhiteScale`; an 8-bit one decoded), and every quad is
  drawn over it on the GPU as a perspective-correct textured quad seen from the pose the capture rendered from (the
  presented Draw's pair arm, `NoteDrawArm`, as research/39 section 5), blended in linear light (premultiplied or straight as
  the layer's flags say, opaque without blending), front faces only as `core/vr/LayerComposite`. The comfort vignette is
  left out; of the single-eye layers (the sights' dot, the scope's picture) only the right eye's are drawn.
- **The window:** one `[MEVR]` seam in Halcyon's `PresentHook`, right before the real Present and after
  `[MIRRORTHROTTLE]`: `MevrBridge::SpectatorMirror` clears the backbuffer and draws the picture letterboxed (sRGB-encoded for
  an 8-bit backbuffer, linear for an sRGB view, divided by the white scale for FP16). Our draw passes through Halcyon's draw
  hooks: they mark the backbuffer dirty for the pass-0 snapshot ([ME2PORT v2]), so the seam saves `g_sfrBbDirty` and puts it
  back. The UI redirect and the UI mirror ignore it (opaque blend). With `mirrorPresentEvery = 2` the window shows every
  other frame.
- **Stills:** a snapshot armed in a frame that made a picture stages it beside the layers and writes
  `<stamp>-spectator.png` (`tools/snapshot.ps1 -Spectator` turns the camera on first). Snapshot JSON: the mod's
  `"mod"."spectator"` (status, actor, owner, pose, ticks) and the host's `"spectator"` (state, sizes, formats, layers drawn).
- **Logs:** `spectator:` (settings, creation, render target, texture found, first picture, the backbuffer's format, every 10
  s the pictures made and mirrored and their CPU cost, the layers drawn; heartbeat line).

## 3. The view actor [verify]

A view leaves out a component with `bOwnerNoSee` when the view's actor is in its owner chain, and one with
`bOnlyOwnerSee` when it isn't (research/47). The eyes' view actor is the pawn: Halcyon hides Shepard's head meshes from
the eyes with `bOwnerNoSee` ([FPSHEAD], `game_camera.cpp`), and the cockpit's parts and the seated driver are
`bOnlyOwnerSee`, owned by the pawn. research/47 found a capture's view actor is neither the pawn, the controller, nor the
capture actor itself (`capturehide` 1 and 2). So, untreated, a head camera would sit inside the head, and the cockpit's
parts would vanish from it.

What is built: `viewActor = 1` writes the capture actor's `Owner` to the pawn (the field, journalled `Spectator.owner`, since
`SetOwner` through ProcessEvent does nothing: research/47), a test of whether the probe takes its view actor from its actor's
Owner; and `hideHead = 1` hides the pawn's head meshes (`PrimitiveComponent.SetHidden` on `m_oHeadMesh`, hair, head gear,
visor, face plate; restored when the camera leaves the head, the spectator goes off or the mod unloads) for the head
camera only. The eyes never show those meshes, so the only change in the headset is their shadow [verify]. The free camera
keeps the head: from outside it shows Shepard whole.

Results of the run: (to be filled in).

## 4. Cost [verify]

(to be measured with `tools/perf-probe.ps1` at the heavy Eden Prime cell, spectator off against on, 1080p and 4K.)

## 5. Open points

- 4K is wider than the per-eye render (2824 on the PS VR2), and the scene's render targets only grow: a 3840-wide capture
  makes them 3840 wide for the eyes too [verify the memory and that the eyes stay right].
- The world in the picture is the game's post-processed float output; whether its brightness matches the eyes'
  (`floatWhiteScale`) is checked by comparing a still with the eye snapshot of the same frame [verify].
- The sights for a left-eye aimer: only the right eye's single-eye layers are drawn.

## 2026-11-06, the first run in the game (the owner's 0.1.0 QA)

Turned on in the release build (`[Spectator] enabled = 1`, 1920x1080, head camera): the mod spawned the capture, owned it by
the pawn and hid the head meshes, but the host logged `no 1920x1080 D3D11 texture found behind the render target's resource
... in 240 frames; the desktop window keeps Halcyon's mirror` and went off. So the window showed Halcyon's one-eye mirror
(the left eye), which the owner recorded and found "strange" (the raw wide head view, not a 16:9 picture), while the game
paid for the third render. Turned off again for the release. Next, before any promo footage:
- find the render target's texture (the scope capture's search finds its own; compare the two targets' layouts);
- check that the picture carries the player's VRIK pose (arms on the controllers), not the animation's;
- then sections 3 and 4 (the view actor, the cost) and the hand angle the owner saw, with a real 16:9 recording.


## 2026-11-07, the picture found (ff47917)

Cause of the first run's failure: a capture target's texture sits behind an unaligned pointer that only the search's
known-class walk finds, and the class is learned by `scope_capture_source::NoteDevice`, which only the scope, the galaxy map,
the world UI's figure and the sights called. The spectator calls it itself now (and takes the game's device from the window's
swap chain before any quad is copied). On the fake headset (BIOA_PRO00, the release build plus the fix): `the render
target's D3D11 texture: 1920x1080 format 27, read as format 29 (found in 1 frames)`, the window showed the picture
letterboxed into the 2118x2160 backbuffer. Under a replay of the owner's PS VR2 recording (2026-11-06 22:40, controllers
tracked) the picture shows the VRIK arms where the eyes show them (both hands raised, open), so it does carry the player's
pose. Its 85 degrees across is narrower than an eye's view, so it frames tighter.

For recording: the window is the stereo target's size (2118x2160 at the owner's Performance mode), so a 16:9 picture always
has bars inside it; `width = 2118`, `height = 1192` fills its width pixel for pixel, and OBS's Crop/Pad filter takes 484 rows
off the top and 485 off the bottom (rows depend on the window's size: (H - 1192) / 2). The cost (section 4) and the view actor
(section 3) are still unmeasured.

## 2026-11-23, the streamer view: measured as it stood, then taken to every game

**Question (the owner).** Promotional and streaming footage: the desktop window shows one eye, "the culling is very
aggressive", and the omni-tool on the hand is missing in some shots. A view with the player's full field of view, without
the eyes' culling.

**What the window showed.** The backbuffer at Present is the second stereo pass, the **right** eye (pass 0 is the left,
`MetricStereo.cpp` `pass0Eye`; section "2026-11-06" above said left: the code says right), at the eye's render size, its own
off-centre frustum, with none of our quads. Under sharePass 5 that eye is a replay of the left eye's render: its visibility
and occlusion are the left eye's, so a mesh only in the right eye's outer wedge can stay culled (RenderLevers' own warning),
and `minScreenRadiusPx` (8) drops small things in both eyes. ME1's deploy presents it 1 frame in 2 (`mirrorPresentEvery`
2), ME2 and ME3 1 in 8 (their code default): 8-15 fps.

**The spectator as it stood (fake headset, Citadel Lower Wards, the PS VR2's 2824x2880 eye, render 2284x2448; session
`2026-11-23_18-04-10-spectator-base`, the release build at 86c304da).**

| | spectator off | spectator on (2118x1192, 85 degrees) |
|---|---|---|
| render thread's work (median) | 2.19 ms | 4.52 ms |
| draws a frame | 666 | 1601 |
| GPU, whole frame (at most) | 6.85 ms | 6.68 ms |
| game thread | 3.01 ms | 3.16 ms |

- The capture costs the render thread 2.3 ms: 935 more draws, because it renders with frustum culling only (no Umbra
  query, 913a7e56), so it draws everything in its frustum the eyes' occlusion would have dropped. The GPU barely moved at
  this light spot (the eyes' work dominates); a heavy spot is the measurement still owed.
- The window got 69 pictures a second (every second Present of the fake headset's free-running 138 fps).
- The view actor and the head hide worked: the capture was owned by the pawn, 4 head meshes hidden, no head in the shot.
- **85 degrees framed tighter than the eye**: the hands held at the chest and the ceiling above the door were outside the
  picture that the right eye showed.
- **A wrist screen sent it to the game's camera**: with the map on the omni-tool (game mode 7) the head camera's rule
  ("gameplay = modes 0 and 1") let go of the head, so the picture was the game's GUI camera, Shepard's back in third person,
  no omni-tool, no screen, no layers (`spectator: composing ... (no layers: no head-tracked view ...)`). This is the "no
  omni-tool on the hand" a streamer would see in every omni-tool moment.

**What changed (worktree `streamer-view`, step by step).**
1. `[Spectator] fovDeg = auto`, the default (an old file's 85 moves once, marker `fovAutoMoved`): the headset's whole
   horizontal field, the wider of the left eye's outer half and the right eye's, doubled (`vr::spectator::AutoFovDeg`,
   capped by `fovMaxDeg` 120; a number still sets it). The host notes both eyes' fields from every frame's projection layer
   (`spectator::NoteEndFrame`, test loop's wrapped xrEndFrame) and serves them to the mod (HostServices v47 `eyeFovs`).
2. The head camera films the player's view wherever the headset shows the world in first person: every mode the game
   doesn't give to a flat screen (`engine::adapter::IsFlatScreenMode`: the wheels too), a game screen of ours with Shepard's
   view held behind it (`world_ui::ScreenFootFrame`: the wrist's and the room's), a conversation or a scene in the world
   (`view_anchor::Held`, `conversation_world::InWorld`/`MomentViewOn`). Under a held frame the head pose is the host's live
   one (`host_view::Latest().head`), not the frame's frozen one. The 3D cinema screen and menus keep the game's camera.
3. The window's own pace: `[Spectator] presentHz` (60) while the picture owns the window, decided before the renderer's
   mirror throttle (`spectator::PresentDecision`, a credit per Present: two of three at 90 Hz; LE1's
   `MevrBridge::SpectatorPresent`, the sequels' `MevrSeams::SpectatorPresent`); 0 keeps the renderer's throttle.
4. Every game: `game/Spectator` with each game's reach (ScopeCapture's), the sequels' head mesh name
   (`engine::adapter::kBioPawnHeadMesh`), no post-process chain on the sequels (`kCapturePostProcess`); the host's
   composite and window in the LE2 and LE3 hosts (`MevrSeams::SpectatorMirror` in both PresentHooks, each renderer's
   per-Present backbuffer bookkeeping put back around our draw: ME2's `g_sfrBbDrawsThisPresent`, ME3's
   `g_sfrBbDrawnThisPresent`, as LE1's `g_sfrBbDirty`).
5. Our menu: Display > Streamer view (on/off) and Streamer field of view (Headset, 100, 90, 85).
6. `[Spectator] captureHz` (60): the capture is re-pointed at most that often and its `FrameRate` set to it, so the engine skips
   the renders between re-points (`mevr spectator` on the sequels' consoles too).

**After (the same pose and steps; sessions `2026-11-23_18-27-07-spectator-after` (ME1), `20261123-183935-662-LE2-spectator-LE2`,
and the ME3 stretch at Save 31, the CIC; fake headset, 90 Hz).**

| | ME1 off | ME1 on | ME2 off | ME2 on | ME3 off | ME3 on |
|---|---|---|---|---|---|---|
| render thread's work (median) | 2.13 ms | 4.49 ms | 6.66 ms | 13.55 ms | 10.77 ms | 13.76 ms |
| GPU, whole frame | 6.86 ms | 6.84 ms | 4.44 ms | 5.88 ms | 3.26 ms | 5.58 ms |
| draws a frame | 666 | about 1,650 | 3,546 | 5,194 | 7,414 | 6,348 |
| headset frame rate | 90 | 90 | 90 | 70 | 90 | 70 |

- The field: `the headset's field is 90.0 degrees across` (the null driver's eyes are 45 degrees out; a Quest 3 or a PS VR2 gives
  about 105-110).
- The window: 60.0 pictures a second shown on every game (`spectator: ... 59.9 a second shown in the window, 784 Presents held
  back`), in place of ME1's 69 (every second Present) and the sequels' 8-15.
- The wrist screen: the picture stays the player's view with the screen, the rail and the beam composited (`0 from the game's
  camera`; ME1, ME2's Omega map, ME3's CIC map: the snapshots `*-spectator.png` of each run).
- **The cost on the sequels**: one more scene render a frame takes 7 ms of ME2's render thread and 3 ms of ME3's (which was at
  97% of the 11.1 ms already), so both fall to about 70 fps on this CPU while it is on. captureHz didn't change that: at 60 of
  70 ticks re-pointed, most frames still render it, and any frame that renders it misses the 90 Hz deadline. ME1's 2.3 ms fits.
  Off, nothing changes (the off rows match the runs before the change).
- The sequels' captures run with Umbra's query (no capture-thunk skip there). Whether that disturbs the eyes' visibility (the
  2026-11-07 symptom above, seen in a cutscene) is not checked on the sequels yet [verify].
- Open: how the sequels' cost can come down (a cheaper capture, or the eye's own image reprojected), the owner's call.

### The sequels' cost: the occlusion waits, not the render (2026-11-23, later)

The owner asked whether a 30 fps capture would make the streamer view usable on ME2 and ME3. Measured on the fake headset at
one replayed pose (ME2 Save 4, ME3 Save 31; each a single launch, levers and `[Spectator]` keys changed live; frames a second
and the share of frame intervals past 16.7 ms from `perf\*-frames.csv`; sessions `*-rate-LE2`, `*-rate-LE3`, `*-verify-LE2`,
`*-verify-LE3` of that evening).

**A lower capture rate alone doesn't help.** ME2: off 89 fps; on at 60 captures a second 71; at 30, 80; at 20, 81. Every frame
that renders the capture still misses the deadline, so halving the renders only halves the misses' share until other costs win.

**ME2's 7 ms were the frame's occlusion waits.** With `[Performance] umbraQueryWait = 0` and `ue3QueryWait = 0` set live and
the capture at 60: 87 fps, 0.3% missed (the eyes alone with both at 0: 89, unchanged). With the capture's render in the frame,
the frame's occlusion reads spin for the GPU's results (the levers line: render #1's longest results read 7.1 ms). An unready
query counts as visible, so skipping the wait only ever draws more (3,546 draws off, 5,200 on with the waits, 6,500 without).

**Built: `[Spectator] queryWait`** (`vr::spectator::Settings::queryWait`; `kFlagNoQueryWait` in the published frame, no size
change; host `vr::spectator::NoQueryWaitNow`, `plugin/RenderLevers` `SpectatorSkipsQueryWait`): 0 skips both waits (Umbra's
resolve stamp and the second eye's `GetQueryData` wait, the two levers' own rules) while the capture runs, logged once
(`render levers: the streamer view is capturing: no occlusion query wait ...`). Never sent from ME1 (its capture has no Umbra
query, plugin/UiWorldFigure). Per-game defaults in `ReadSpectator`:

| | off | on, the game's waits, 60 | on, defaults |
|---|---|---|---|
| ME2 (queryWait 0, captureHz 60) | 89.3 fps, 0 missed; render thread 6.66 ms | 71.6 fps, 9.4% missed; 13.46 ms | **88.6 fps, 0 missed; 9.78 ms** |
| ME3 (queryWait 1, captureHz 30) | 85.0 fps, 1.9% missed; 10.74 ms | 69.7 fps, 13.8% missed; 13.67 ms | **76.1 fps, 15% missed** |

- ME3 without the waits is worse: 66.7 fps at 60 (9,300 draws against 6,400), 75.3 at 30. ME3's eyes alone take 10.7 of its
  11.1 ms, so any third render costs frames there; the 30 a second capture is the least bad of what was measured (the
  `perf-settings-per-game` rule: ME3's worst frames were worse with umbraQueryWait 0 before, 2026-11-16).
- ME3 still drops to about 75 fps while recording. What would remove it: the eye's own image reprojected into the picture
  (no third render), or a cheaper capture on ME3 (fewer draws: a shorter view distance, no dynamic objects far away) [not built].
- A pitfall on the way: `MEVR_WITH_HALCYON` is ME1's host only; the sequels define `MEVR_WITH_HALCYON_LE2`/`_LE3`. The first two
  builds of the check compiled to "never" on the sequels and measured nothing (B = C).

### 2026-12-12: Eye-view streamer mirror (the default)

During an ME2 headset session in the Skycar (`BioP_Exp1Lvl2`, `SFXVehicleHover_TaxiCab_1`), the owner tried Streamer desktop at
`90` degrees and reported two problems: it lost vertical dimension, and it wasn't even first person.

**Root causes (confirmed from session logs and snapshots):**
1. **Not first person in vehicles/cockpits:** `CalcViewDetour` places the headset eyes in the Skycar/Hammerhead cockpit at render
   time (`GetVehicleSeatPose`) without modifying `CameraCache.POV`. `game/Spectator` read `view_anchor::Current()` (built from
   `CameraCache.POV`), so `SceneCapture2D` filmed from ~7.1 m behind the Skycar in third person, missing the cockpit and
   post-processing (which ME2/ME3 captures also skip). Similar gaps affect Hammerhead `bOwnerNoSee`, ME1 Mako `bOnlyOwnerSee`
   cockpit parts, and ME3 vehicles/mounted guns.
2. **Vertical FOV crushed in rectilinear 16:9:** `90` degrees horizontal on 16:9 yields only `58.7` degrees vertical (`±29.4°`),
   whereas a Quest 3 eye spans `99°` vertical (`+44° / −55°`, biased downward toward hands/weapons/cockpit) — losing 41% of the
   vertical field and `25.6°` below eye level.

**Owner's decision:** replace the default `Streamer desktop` (`camera = head`) across ME1, ME2 and ME3 with a **GPU Eye-View
Streamer Mirror** (`[Spectator] source = eyes`, default): 16:9, capturing both eyes' horizontal FOV and vertical perspective,
with gentle border-free stabilization and zero third scene render. `SceneCapture2D` remains for external filming
(`mevr spectator at` / `follow` or `[Spectator] source = capture`).

**Design & implementation:**
- **Projection (`core/vr/Spectator` `PlanEyeView`):** computes the binocular horizontal envelope (`min(angleLeft)..max(angleRight)`)
  and vertical intersection, biases `yCenter` toward the headset's vertical midpoint (preserving the downward view of hands and
  cockpits), reserves stabilization margins, and maps vertical rays via a smooth cubic vertical extension
  `ty = yCenter + tanHalfY * (ndcY * (1 + k * ndcY^2))` (`k <= 0.40`). Unlike Panini (which shrinks center VFOV on 16:9 for a
  fixed horizontal span), cubic vertical extension keeps center slope strictly 1:1 (round faces, undistorted center) and vertical
  lines strictly straight while pulling ~88° vertical on Quest 3 (`~103° H × 88° V`) or ~76° vertical on a 90° headset into 16:9.
  Three presets in `[Spectator] view`: `full` (default, cubic vertical extension), `wide` (binocular rectilinear), `tight` (90°
  rectilinear).
- **Border-free stabilization (`LevelHorizon`, `StepEyeStabilizer`):** removes head roll about forward (clamped to `12°`/`18°`
  with zenith fade) and applies critically damped orientation smoothing (`0.08 s` gentle / `0.16 s` strong), then binary-searches
  16 perimeter rays of the output frame against the binocular eye envelope so stabilization NEVER introduces black borders.
- **Host GPU compositor (`plugin/Spectator` `ComposeEyeMirror`):**
  - Copies submitted OpenXR eye swapchains in `OnImageReleased` while `state == kEyeMirror` (supports `RGBA8`/`BGRA8`/`FP16`/
    `R10G10B10A2` and `Texture2DArray` slices; retains held swapchains across frames and prunes unused ones after 600 frames).
  - `PSEyeMirror`: uses right eye across center/right (zero stereo ghosting, exact single-eye sight alignment) and blends the
    left eye converged at `2.5 m` smoothly across the nasal edge (`smoothstep` over 7.6% width, only where the secondary eye has
    greater margin). Blended overlay projection layers (e.g. LE1 Galaxy Map Hologram) composite on top in submission order.
  - `VSQuadCurved`: `8×8` tessellated quad vertex shader (`384` verts) solving the exact inverse cubic (`SolveCubicV`) per grid
    vertex in stabilized camera space so HUD, sights, reticle, wheels and menus stay locked pixel-for-pixel to the world.
  - **Cinema / flat-screen passthrough:** when no world projection layer is submitted (3D cinema screen cutscenes/conversations,
    Bink videos, title screen, flat menus — skipping `CinemaBackdrop`'s `"backdrop"` layer), resets stabilization and composites
    the screen quad aspect-fitted with its `"hud"` overlay, `"mainmenu"`/`"menu"`, and `"fade"` straight through at full quality.
- **Mod & menu (`game/Spectator`, `HandCalibration`, `MenuSettings`, `MainMenuSettings`, `assets/menu/main.rml`):**
  - In `source = eyes` + `camera = head`, `game/Spectator::Tick` publishes `kEyeMirror` directly with no `SceneCapture2DActor`,
    no hidden head meshes, and no `player::Controller()` requirement (works on title screens and loads too).
  - Display menu rows updated to **Streamer desktop**, **Streamer desktop view** (`Full` / `Wide` / `Tight`), and **Streamer
    desktop stabilization** (`Off` / `Gentle` / `Strong`).

**Verified (2026-12-12, ME2 on `mevrfake` `quest3-steamvr` profile: asymmetric `54°/40° H`, `+44°/−55° V`; session
`20261212-153030-023-LE2-streamer-eye`):**
- On foot (Freedom's Progress, Save 4) and in the Skycar (`BioP_Exp1Lvl2`, `SFXVehicleHover_TaxiCab`): `view=full` rendered
  `1920×1080` at `103.0° × 88.3°` (`verticalCurve = 0.40`, `stabilize = gentle`), stitching both outer eyes seamlessly with
  straight verticals, round center, full upper/lower vertical perspective (rooflines/lights and gun/ammo/cockpit hull), and
  HUD/label quads locked in 3D; `view=wide` (`103.0° × 69.1°`) and `view=tight` (`90° × 58°`) switched live via console.
- Flat/squad/loading screens switched cleanly to `screen-passthrough: 1920x1080 (quad0)` and back to `eye-mirror`.
- Cost: `0.036 ms` total CPU per picture (`copies 0.012 ms`, `composite 0.013 ms`, `mirror 0.011 ms`), `60.0` window fps,
  `0` `SceneCapture2DActor`s created (down from `7.1 ms` / 71 fps on ME2 and 70 fps on ME3).
- Remaining physical headset check (`notes/headset-checklist.md`): live OBS capture on Quest 3 / PS VR2 verifying asymmetric
  nasal-edge blend in motion and stabilization feel.
